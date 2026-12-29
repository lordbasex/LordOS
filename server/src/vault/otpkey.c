/* otpkey.c — see otpkey.h. */
#include "otpkey.h"
#include "smem.h"

#include <errno.h>
#include <linux/hidraw.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>

/* the last byte of a report */
#define F_WRITE 0x80                         /* ours: part of a frame. From the key: it hasn't taken the last one yet */
#define F_ANSWER 0x40                        /* part of the answer, and which one in the low bits */
#define F_TOUCH 0x20                         /* it waits for a finger */
#define F_SEQ 0x1f
#define F_GIVE_UP 0xff

#define FRAME 70                             /* 64 of payload, the command, its CRC, three zeros: ten reports of 7 */
#define PARTS 10
#define CRC_OK 0xf0b8
#define STEP_MS 20
#define TAKE_MS 1500                         /* for the key to take one report */
#define WORK_MS 3000                         /* for an answer that needs no finger */

static uint16_t crc16(const uint8_t *p, size_t n) {
    uint16_t c = 0xffff;
    while (n--) {
        c ^= *p++;
        for (int i = 0; i < 8; i++) c = (uint16_t)(c & 1 ? (c >> 1) ^ 0x8408 : c >> 1);
    }
    return c;
}

/* THE frame: every byte that a key is sent, but for give_up's, comes from here */
static void frame(uint8_t f[FRAME], OtpSlot slot, const uint8_t challenge[OTPKEY_CHALLENGE]) {
    memcpy(f, challenge, OTPKEY_CHALLENGE);
    memset(f + OTPKEY_CHALLENGE, 64 - OTPKEY_CHALLENGE, 64 - OTPKEY_CHALLENGE);
    f[64] = slot == OTPKEY_SLOT_1 ? 0x30 : 0x38;
    uint16_t c = crc16(f, 64);
    f[65] = (uint8_t)c;
    f[66] = (uint8_t)(c >> 8);
    f[67] = f[68] = f[69] = 0;
}

static void give_up(const OtpIo *io) {
    uint8_t r[OTPKEY_REPORT] = { 0 };
    r[8] = F_GIVE_UP;
    io->set(io->ud, r);
}

/* until it has taken the report of before */
static int ready(const OtpIo *io, uint8_t r[OTPKEY_REPORT]) {
    for (double t0 = io->now(io->ud);; io->nap(io->ud, STEP_MS)) {
        if (io->stop(io->ud)) return OTPKEY_STOPPED;
        if (io->get(io->ud, r)) return OTPKEY_GONE;
        if (!(r[8] & F_WRITE)) return OTPKEY_OK;
        if (io->now(io->ud) - t0 > TAKE_MS) return OTPKEY_BAD;
    }
}

int otpkey_status(const OtpIo *io, OtpStatus *s) {
    uint8_t r[OTPKEY_REPORT];
    memset(s, 0, sizeof *s);
    int e = ready(io, r);
    /* something another program asked is still there, or waits for a finger: not ours to read */
    if (!e && r[8]) { give_up(io); io->nap(io->ud, STEP_MS); e = ready(io, r); }
    if (!e && r[8]) e = OTPKEY_BAD;
    if (!e) { memcpy(s->version, r + 2, 3); s->slots = r[6] & 3; }
    sm_wipe(r, sizeof r);
    return e;
}

int otpkey_ask(const OtpIo *io, OtpSlot slot, const uint8_t challenge[OTPKEY_CHALLENGE], uint8_t answer[OTPKEY_ANSWER]) {
    uint8_t f[FRAME], r[OTPKEY_REPORT], got[28];      /* four parts of 7: the answer's 20 bytes, its CRC, and six that aren't anything */
    OtpStatus st;
    int part = 0, touched = 0, sent = 0, quiet = 0, e;
    memset(answer, 0, OTPKEY_ANSWER);
    if (slot != OTPKEY_SLOT_1 && slot != OTPKEY_SLOT_2) return OTPKEY_BAD;
    if ((e = otpkey_status(io, &st))) return e;
    if (!(st.slots & (slot == OTPKEY_SLOT_1 ? 1 : 2))) return OTPKEY_EMPTY;
    memset(got, 0, sizeof got);
    frame(f, slot, challenge);
    for (int i = 0; i < PARTS && !e; i++) {
        int any = 0;
        for (int k = 0; k < 7; k++) any |= f[7 * i + k];
        if (!any && i && i != PARTS - 1) continue;   /* one that is all zeros is left out: the key has them so */
        if ((e = ready(io, r))) break;
        r[0] = 0;
        memcpy(r + 1, f + 7 * i, 7);
        r[8] = (uint8_t)(F_WRITE | i);
        if (io->set(io->ud, r)) e = OTPKEY_GONE; else sent = 1;
    }
    for (double t0 = io->now(io->ud); !e; ) {
        if (io->stop(io->ud)) { e = OTPKEY_STOPPED; break; }
        if (io->now(io->ud) - t0 > (touched ? OTPKEY_TOUCH_MS : WORK_MS)) { e = touched ? OTPKEY_TIMEOUT : OTPKEY_BAD; break; }
        if (io->get(io->ud, r)) { e = OTPKEY_GONE; break; }
        uint8_t b = r[8];
        if (b & F_WRITE) { io->nap(io->ud, STEP_MS); continue; }
        if (b & F_ANSWER) {
            int q = b & F_SEQ;
            if (q == part && part < 4) { memcpy(got + 7 * part++, r + 1, 7); if (part == 4) break; continue; }
            if (q == part - 1) { io->nap(io->ud, 1); continue; }      /* the same one again */
            e = OTPKEY_BAD;
            break;
        }
        if (b & F_TOUCH) {
            if (!touched) { touched = 1; t0 = io->now(io->ud); io->touch(io->ud); }
            io->nap(io->ud, 5 * STEP_MS);
            continue;
        }
        if (!part && !touched && ++quiet < 4) { io->nap(io->ud, STEP_MS); continue; }      /* it may not have begun */
        e = part ? OTPKEY_BAD : touched ? OTPKEY_TIMEOUT : OTPKEY_REFUSED;      /* its status again, and no answer */
    }
    if (!e && crc16(got, OTPKEY_ANSWER + 2) != CRC_OK) e = OTPKEY_BAD;
    if (!e) memcpy(answer, got, OTPKEY_ANSWER);
    if (sent && e != OTPKEY_GONE) give_up(io);       /* it stops blinking, and the answer isn't left there for another program */
    sm_wipe(f, sizeof f);
    sm_wipe(r, sizeof r);
    sm_wipe(got, sizeof got);
    return e;
}

static int fd_set(void *ud, const uint8_t r[OTPKEY_REPORT]) {
    uint8_t b[OTPKEY_REPORT];
    int n, t = 0;
    do { memcpy(b, r, sizeof b); n = ioctl(*(int *)ud, HIDIOCSFEATURE(OTPKEY_REPORT), b); } while (n < 0 && (errno == EINTR || errno == EPIPE) && ++t < 3);
    sm_wipe(b, sizeof b);
    return n == OTPKEY_REPORT ? 0 : -1;
}
static int fd_get(void *ud, uint8_t r[OTPKEY_REPORT]) {
    int n, t = 0;
    do { memset(r, 0, OTPKEY_REPORT); n = ioctl(*(int *)ud, HIDIOCGFEATURE(OTPKEY_REPORT), r); } while (n < 0 && (errno == EINTR || errno == EPIPE) && ++t < 3);
    return n == OTPKEY_REPORT ? 0 : -1;
}
static double fd_now(void *ud) { (void)ud; struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6; }
static void fd_nap(void *ud, int ms) { (void)ud; nanosleep(&(struct timespec){ 0, ms * 1000000L }, NULL); }
void otpkey_fd_io(OtpIo *io, int *fd) { io->set = fd_set; io->get = fd_get; io->now = fd_now; io->nap = fd_nap; io->ud = fd; }
