/* pads.c — game controllers for Android games (pads.h). */
#include "pads.h"
#include "../inputkind.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#define LONG_BITS (8 * sizeof(long))
#define NL(n) (((n) + LONG_BITS - 1) / LONG_BITS)
#define CTL "/run/lordos-android/%u/ctl.sock"
#define CTL_MS 5000                     /* lord-droid's answer to `pads` */
#define FAKE_FD INT_MAX                 /* the tests' controller: no device behind it */

typedef struct {
    int fd;                             /* -1: free */
    PadAdd d;
    uint8_t now[PAD_KEY_BYTES], mute[PAD_KEY_BYTES], sent[PAD_KEY_BYTES];
    int32_t ax[PAD_AXES], axsent[PAD_AXES], axseen[PAD_AXES];
    int told;                           /* Android knows it */
    int dropped;                        /* the kernel's queue overflowed: read again at the next report */
    int effect;                         /* the uploaded rumble, -1 none */
    double rumble_end;                  /* 0: still */
} Pad;

static struct {
    PadsHost h;
    int on, open, asked;                /* on: the person's switch, told at the desktop's start (sdk/androidsys.js) */
    Pad p[PAD_MAX];
    int ctl, lis, link, hello;          /* the control socket's question, lord-droid's listener, Android's reader */
    double ctl_end, next_try, rate_t0, accept_after;
    int rate_n;
    int stop_due;                       /* slots whose stop came over the rate */
    uint32_t swap[PADS_SWAPS];
    int nswap;
} S = { .ctl = -1, .lis = -1, .link = -1, .p = { { .fd = -1 }, { .fd = -1 }, { .fd = -1 }, { .fd = -1 } } };

#ifdef PADS_TEST
int pads_test_rumbles, pads_test_strong, pads_test_weak, pads_test_ms;
static struct { uint8_t keys[PAD_KEY_BYTES]; int32_t ax[PAD_AXES]; } fake[PAD_MAX];
#endif

/* ---- pure ---- */

const char *pads_model(unsigned v, unsigned p) {
    static const struct { uint16_t v, p; const char *n; } m[] = {
        { 0x054c, 0x0ce6, "DualSense Wireless Controller" }, { 0x054c, 0x0df2, "DualSense Edge Wireless Controller" },
        { 0x054c, 0x05c4, "DUALSHOCK 4 Wireless Controller" }, { 0x054c, 0x09cc, "DUALSHOCK 4 Wireless Controller" },
        { 0x054c, 0x0268, "PLAYSTATION(R)3 Controller" }, { 0x057e, 0x2009, "Pro Controller" },
        { 0x057e, 0x2006, "Joy-Con (L)" }, { 0x057e, 0x2007, "Joy-Con (R)" },
    };
    for (size_t i = 0; i < sizeof m / sizeof m[0]; i++) if (m[i].v == v && m[i].p == p) return m[i].n;
    return v == 0x045e ? "Xbox Controller" : "Game controller";
}

/* A stick rests in the middle and a trigger at its start. The kernel doesn't say which is which: with a right stick on
 * RX and RY, Z and RZ are the triggers (Xbox, PlayStation); without one they are the right stick. */
int pads_neutral(const PadAdd *a, int i) {
    if (i < 0 || i >= PAD_AXES) return 0;
    int c = pad_axis_code(i), lo = a->axis[i].min, hi = a->axis[i].max;
    int right = (a->axes >> ABS_RX & 1) && (a->axes >> ABS_RY & 1);
    if (c == ABS_THROTTLE || c == ABS_GAS || c == ABS_BRAKE || (right && (c == ABS_Z || c == ABS_RZ))) return lo;
    if (lo < 0 && hi > 0) return 0;
    return (int)(((long long)lo + hi + 1) / 2);
}

int pads_describe(const unsigned long *keys, const unsigned long *abs, const struct input_absinfo *ai, const struct input_id *id, int rumble, int slot, PadAdd *a) {
    memset(a, 0, sizeof *a);
    a->type = PAD_ADD;
    a->slot = (uint8_t)slot;
    a->rumble = rumble != 0;
    a->bus = id->bustype;
    a->vendor = id->vendor;
    a->product = id->product;
    a->version = id->version;
    snprintf(a->name, sizeof a->name, "%s", pads_model(id->vendor, id->product));
    for (int i = 0; i < PAD_KEYS; i++) if (IK_BIT(keys, pad_key_code(i))) a->keys[i / 8] |= (uint8_t)(1u << (i % 8));
    for (int i = 0; i < PAD_AXES; i++) {
        int c = pad_axis_code(i);
        if (!IK_BIT(abs, c) || ai[c].minimum >= ai[c].maximum) continue;
        a->axes |= 1u << i;
        a->axis[i] = (PadAxis){ ai[c].minimum, ai[c].maximum, ai[c].fuzz, ai[c].flat, ai[c].resolution };
    }
    PadAdd t;
    return pad_add_ok(a, sizeof *a, &t) ? 0 : -1;
}

/* lord-droid's map: a million users from 0x40000000 for each person's uid from 1000 (LordOS-bridge plan.c droid_map_base) */
uid_t pads_android_uid(uid_t u) {
    return u >= 1000 && u <= 2023 ? 0x40000000u + (u - 1000) * 0x100000u + 1000 : (uid_t)-1;
}

int pads_present(const char *sys, PadSeen *out, int max) {
    char d[300], p[640], v[1200];
    snprintf(d, sizeof d, "%s/class/input", sys);
    DIR *dp = opendir(d);
    int n = 0;
    for (struct dirent *e; dp && n < max && (e = readdir(dp));) {
        if (strncmp(e->d_name, "input", 5) || strlen(e->d_name) > 12) continue;
        snprintf(p, sizeof p, "%s/%s", d, e->d_name);
        ssize_t l = readlink(p, v, sizeof v - 1);
        if (l <= 0) continue;
        v[l] = 0;
        if (strstr(v, "/devices/virtual/input/")) continue;             /* made with uinput: never lent */
        unsigned long bits[4][NL(KEY_CNT)] = {{0}};
        static const char *const f[4] = { "capabilities/ev", "capabilities/abs", "capabilities/key", "properties" };
        unsigned id[2] = { 0, 0 };
        for (int i = 0; i < 6; i++) {
            snprintf(p, sizeof p, "%s/%s/%s", d, e->d_name, i < 4 ? f[i] : i == 4 ? "id/vendor" : "id/product");
            int fd = open(p, O_RDONLY | O_CLOEXEC);
            l = fd >= 0 ? read(fd, v, sizeof v - 1) : -1;
            if (fd >= 0) close(fd);
            v[l > 0 ? l : 0] = 0;
            if (i >= 4) { id[i - 4] = (unsigned)strtoul(v, NULL, 16); continue; }
            /* words in hexadecimal, the highest first */
            size_t w = 0;
            for (char *end = v + strcspn(v, "\n"); end > v && w < NL(KEY_CNT); w++) {
                *end = 0;
                char *s = end;
                while (s > v && s[-1] != ' ') s--;
                bits[i][w] = strtoul(s, NULL, 16);
                end = s > v ? s - 1 : v;
            }
        }
        if (!input_is_gamepad(bits[0], bits[1], bits[2], bits[3])) continue;
        int dup = 0;
        for (int i = 0; i < n; i++) dup |= out[i].vendor == id[0] && out[i].product == id[1];
        if (!dup) out[n++] = (PadSeen){ (uint16_t)id[0], (uint16_t)id[1], pads_model(id[0], id[1]) };
    }
    if (dp) closedir(dp);
    return n;
}

/* ---- the device ---- */

static void clear(Pad *p) { memset(p, 0, sizeof *p); p->fd = -1; p->effect = -1; }

/* what is down and where every axis is, from the device itself; events still queued are older and are dropped */
static int read_state(Pad *p) {
#ifdef PADS_TEST
    if (p->fd == FAKE_FD) { memcpy(p->now, fake[p - S.p].keys, sizeof p->now); memcpy(p->ax, fake[p - S.p].ax, sizeof p->ax); return 0; }
#endif
    struct input_event ev[64];
    for (int i = 0; i < 64 && read(p->fd, ev, sizeof ev) > 0; i++) { }
    unsigned long k[NL(KEY_CNT)] = {0};
    if (ioctl(p->fd, EVIOCGKEY(sizeof k), k) < 0) return -1;
    memset(p->now, 0, sizeof p->now);
    for (int i = 0; i < PAD_KEYS; i++) if (pad_bit(p->d.keys, i) && IK_BIT(k, pad_key_code(i))) p->now[i / 8] |= (uint8_t)(1u << (i % 8));
    for (int i = 0; i < PAD_AXES; i++) {
        struct input_absinfo ai;
        if (p->d.axes >> i & 1 && !ioctl(p->fd, EVIOCGABS(pad_axis_code(i)), &ai)) p->ax[i] = ai.value;
    }
    return 0;
}

static void rumble(Pad *p, int strong, int weak, int ms, double now) {
    if (!p->d.rumble || p->fd < 0) return;
    int on = ms > 0 && (strong || weak);
    if (!on && p->rumble_end == 0) return;
    p->rumble_end = on ? now + ms : 0;
#ifdef PADS_TEST
    if (p->fd == FAKE_FD) { pads_test_rumbles++; pads_test_strong = on ? strong : 0; pads_test_weak = on ? weak : 0; pads_test_ms = on ? ms : 0; return; }
#endif
    if (on) {
        struct ff_effect e;
        memset(&e, 0, sizeof e);
        e.type = FF_RUMBLE;
        e.id = (int16_t)p->effect;
        e.u.rumble.strong_magnitude = (uint16_t)strong;
        e.u.rumble.weak_magnitude = (uint16_t)weak;
        e.replay.length = (uint16_t)ms;
        if (ioctl(p->fd, EVIOCSFF, &e) < 0) { p->rumble_end = 0; return; }
        p->effect = e.id;
    }
    if (p->effect < 0) return;
    struct input_event ev = { .type = EV_FF, .code = (uint16_t)p->effect, .value = on };
    if (write(p->fd, &ev, sizeof ev) < 0) p->rumble_end = 0;    /* revoked or gone: the kernel stopped it */
}

/* ---- to Android ---- */

static void unlink_android(void) {
    if (S.link >= 0) { close(S.link); fprintf(stderr, "pads: Android's input reader left\n"); }
    S.link = -1;
    S.hello = 0;
    for (int i = 0; i < PAD_MAX; i++) S.p[i].told = 0;
}
/* 1 sent, 0 its queue is full (tried again), -1 it is gone */
static int put(const void *m, size_t n) {
    if (S.link < 0) return -1;
    if (send(S.link, m, n, MSG_DONTWAIT | MSG_NOSIGNAL) == (ssize_t)n) return 1;
    if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR || errno == ENOBUFS) return 0;
    unlink_android();
    return -1;
}
static uint64_t mono_us(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u;
}
static int far(const Pad *p, int i, int v, int from) {
    return llabs((long long)v - from) * 8 > (long long)p->d.axis[i].max - p->d.axis[i].min;
}

/* which button of the controller answers for button i: another one when the person swapped A/B and X/Y for its model */
static int source_of(const PadAdd *d, int i) {
    static const int pair[4][2] = { { BTN_SOUTH, BTN_EAST }, { BTN_EAST, BTN_SOUTH }, { BTN_NORTH, BTN_WEST }, { BTN_WEST, BTN_NORTH } };
    for (int k = 0; k < S.nswap; k++) {
        if (S.swap[k] != ((uint32_t)d->vendor << 16 | d->product)) continue;
        for (int j = 0; j < 4; j++) if (pad_key_code(i) == pair[j][0] && pad_bit(d->keys, pad_key_index(pair[j][1]))) return pad_key_index(pair[j][1]);
    }
    return i;
}

/* Android is told the difference between what it knows and what it may know now: the controller's state with the gate
 * open, nothing pressed with it closed. A full queue changes nothing here, so the next try carries it all. */
static int tell(int slot) {
    Pad *p = &S.p[slot];
    if (p->fd < 0) return 1;
    if (S.link < 0 || !S.hello) return 1;
    if (!p->told) {
        int r = put(&p->d, sizeof p->d);
        if (r <= 0) return r;
        p->told = 1;
        memset(p->sent, 0, sizeof p->sent);
        for (int i = 0; i < PAD_AXES; i++) p->axsent[i] = p->axseen[i] = pads_neutral(&p->d, i);
    }
    PadFrame f;
    memset(&f, 0, sizeof f);
    f.type = PAD_FRAME;
    f.slot = (uint8_t)slot;
    f.time_us = mono_us();
    int used = 0;
    for (int i = 0; i < PAD_KEYS; i++) {
        if (!pad_bit(p->d.keys, i)) continue;
        int src = source_of(&p->d, i), v = S.open && pad_bit(p->now, src) && !pad_bit(p->mute, src);
        if (v == pad_bit(p->sent, i)) continue;
        used |= v;
        f.c[f.n++] = (PadChange){ EV_KEY, (uint8_t)i, 0, v };
    }
    for (int i = 0; i < PAD_AXES; i++) {
        if (!(p->d.axes >> i & 1)) continue;
        int v = S.open ? p->ax[i] : pads_neutral(&p->d, i);
        if (v < p->d.axis[i].min) v = p->d.axis[i].min;
        if (v > p->d.axis[i].max) v = p->d.axis[i].max;
        if (v == p->axsent[i]) continue;
        if (S.open && far(p, i, v, p->axseen[i])) { used = 1; p->axseen[i] = v; }   /* a stick that trembles is nobody */
        f.c[f.n++] = (PadChange){ EV_ABS, (uint8_t)i, 0, v };
    }
    if (!f.n) return 1;
    int r = put(&f, PAD_FRAME_SIZE(f.n));
    if (r <= 0) return r;
    for (int i = 0; i < f.n; i++) {
        const PadChange *c = &f.c[i];
        if (c->kind == EV_ABS) p->axsent[c->index] = c->value;
        else if (c->value) p->sent[c->index / 8] |= (uint8_t)(1u << (c->index % 8));
        else p->sent[c->index / 8] &= (uint8_t)~(1u << (c->index % 8));
    }
    if (used && S.open && S.h.active) S.h.active();
    return 1;
}

static void drop(int slot) {
    Pad *p = &S.p[slot];
    if (p->fd < 0) return;
    if (p->fd != FAKE_FD) close(p->fd);
    PadGone g = { PAD_GONE, (uint8_t)slot, { 0, 0 } };
    /* a full queue: the line is closed instead, so Android never keeps a controller that isn't there */
    if (p->told && put(&g, sizeof g) == 0) unlink_android();
    fprintf(stderr, "pads: controller %d gone\n", slot + 1);
    clear(p);
}

static void one_event(Pad *p, int type, int code, int value) {
    int i;
    if (type == EV_SYN && code == SYN_DROPPED) p->dropped = 1;
    else if (type == EV_SYN && code == SYN_REPORT) {
        if (p->dropped) { p->dropped = 0; read_state(p); }
        for (int b = 0; b < PAD_KEY_BYTES; b++) p->mute[b] &= p->now[b];      /* let go: it counts again */
        tell((int)(p - S.p));
    } else if (p->dropped) return;
    else if (type == EV_KEY && (i = pad_key_index(code)) >= 0 && pad_bit(p->d.keys, i) && value != 2) {
        if (value) p->now[i / 8] |= (uint8_t)(1u << (i % 8));
        else p->now[i / 8] &= (uint8_t)~(1u << (i % 8));
    } else if (type == EV_ABS && (i = pad_axis_index(code)) >= 0 && p->d.axes >> i & 1) p->ax[i] = value;
}

static void set_open(int on, double now) {
    if (on == S.open) return;
    S.open = on;
    for (int i = 0; i < PAD_MAX; i++) {
        Pad *p = &S.p[i];
        if (p->fd < 0) continue;
        if (on) {
            if (read_state(p)) { drop(i); continue; }
            memcpy(p->mute, p->now, sizeof p->mute);
            p->dropped = 0;
        } else rumble(p, 0, 0, 0, now);
        tell(i);
    }
    if (!on) S.stop_due = 0;
}

static void from_android(double now) {
    unsigned char b[64];
    for (int i = 0; i < 64 && S.link >= 0; i++) {
        ssize_t n = recv(S.link, b, sizeof b, MSG_DONTWAIT | MSG_TRUNC);       /* no descriptor is ever taken: no control buffer */
        if (n < 0 && (errno == EAGAIN || errno == EINTR)) return;
        if (n <= 0) { unlink_android(); return; }
        PadRumble r;
        if (now - S.rate_t0 >= 1000 || now < S.rate_t0) { S.rate_t0 = now; S.rate_n = 0; }
        if ((size_t)n > sizeof b || !pad_rumble_ok(b, (size_t)n, &r)) { S.rate_n++; r.type = 0; }
        if (S.rate_n > PADS_FLOOD) { fprintf(stderr, "pads: Android's input reader sent too much\n"); unlink_android(); return; }
        int stop = r.type && (!r.ms || (!r.strong && !r.weak));
        if (r.type) S.rate_n++;
        if (S.rate_n > PADS_RATE) {                       /* dropped; a stop is only late */
            if (r.type && stop) S.stop_due |= 1 << r.slot;
            continue;
        }
        if (!r.type || !S.open) continue;
        S.stop_due &= ~(1 << r.slot);
        rumble(&S.p[r.slot], r.strong, r.weak, stop ? 0 : r.ms, now);
    }
}

/* ---- the line: `pads` on the control socket gives lord-droid's listener; Android's reader connects to it ---- */

static void ctl_close(void) { if (S.ctl >= 0) close(S.ctl); S.ctl = -1; }
static void ctl_ask(double now) {
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    snprintf(a.sun_path, sizeof a.sun_path, CTL, (unsigned)getuid());
    S.next_try = now + PADS_RETRY_MS;
    S.ctl = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    struct ucred u;
    socklen_t ul = sizeof u;
    /* a Unix socket connects at once or not at all; only root's lord-droid is asked */
    if (S.ctl < 0 || connect(S.ctl, (struct sockaddr *)&a, sizeof a) || getsockopt(S.ctl, SOL_SOCKET, SO_PEERCRED, &u, &ul) ||
        u.uid != 0 || send(S.ctl, "pads\n", 5, MSG_NOSIGNAL) != 5) { ctl_close(); return; }
    S.ctl_end = now + CTL_MS;
}
static int listener_ok(int fd) {
    int v = 0;
    socklen_t l = sizeof v;
    if (getsockopt(fd, SOL_SOCKET, SO_DOMAIN, &v, &l) || v != AF_UNIX) return 0;
    l = sizeof v;
    if (getsockopt(fd, SOL_SOCKET, SO_TYPE, &v, &l) || v != SOCK_SEQPACKET) return 0;
    l = sizeof v;
    return !getsockopt(fd, SOL_SOCKET, SO_ACCEPTCONN, &v, &l) && v == 1;
}
static void ctl_answer(void) {
    char b[64];
    union { char c[CMSG_SPACE(4 * sizeof(int))]; struct cmsghdr h; } u;
    struct iovec io = { b, sizeof b };
    struct msghdr m = { .msg_iov = &io, .msg_iovlen = 1, .msg_control = u.c, .msg_controllen = sizeof u.c };
    ssize_t n = recvmsg(S.ctl, &m, MSG_DONTWAIT | MSG_CMSG_CLOEXEC);
    if (n < 0 && (errno == EAGAIN || errno == EINTR)) return;
    int fds[4], nf = 0;
    if (n >= 0)
        for (struct cmsghdr *c = CMSG_FIRSTHDR(&m); c; c = CMSG_NXTHDR(&m, c))
            if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS) {
                int k = (int)((c->cmsg_len - CMSG_LEN(0)) / sizeof(int));
                if (k > 4 - nf) k = 4 - nf;
                memcpy(fds + nf, CMSG_DATA(c), sizeof(int) * (size_t)k);
                nf += k;
            }
    ctl_close();
    int good = n == 5 && !memcmp(b, "ok 0\n", 5) && nf == 1 && !(m.msg_flags & MSG_CTRUNC) && listener_ok(fds[0]);
    if (good && S.lis < 0) { S.lis = fds[0]; fcntl(S.lis, F_SETFL, fcntl(S.lis, F_GETFL) | O_NONBLOCK); return; }
    for (int i = 0; i < nf; i++) close(fds[i]);
}
static void line_up(int fd) {
    S.link = fd;
    PadHello h = { PAD_HELLO, PAD_VERSION, { 0, 0 } };
    S.hello = put(&h, sizeof h) == 1;
    if (!S.hello) { unlink_android(); return; }
    fprintf(stderr, "pads: Android's input reader is here\n");
}
static void take_android(uid_t android) {
    int fd = accept4(S.lis, NULL, NULL, SOCK_CLOEXEC | SOCK_NONBLOCK);
    if (fd < 0) return;
    struct ucred u;
    socklen_t l = sizeof u;
    if (S.link >= 0 || android == (uid_t)-1 || getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &u, &l) || u.uid != android) { close(fd); return; }
    line_up(fd);
    for (int i = 0; i < PAD_MAX; i++) tell(i);
}

/* ---- main.c ---- */

void pads_init(const PadsHost *h) { S.h = *h; }
void pads_enable(int on) { S.on = on != 0; }
int  pads_enabled(void) { return S.on; }
void pads_swap(const uint32_t *ids, int n) { S.nswap = n < 0 ? 0 : n > PADS_SWAPS ? PADS_SWAPS : n; if (S.nswap) memcpy(S.swap, ids, sizeof *ids * (size_t)S.nswap); }
int  pads_count(void) { int n = 0; for (int i = 0; i < PAD_MAX; i++) n += S.p[i].fd >= 0; return n; }

void pads_add_fds(const int *fds, int n) {
    for (int k = 0; k < n; k++) {
        int fd = fds[k], slot = -1;
        struct stat st;
        for (int i = PAD_MAX - 1; i >= 0; i--) if (S.p[i].fd < 0) slot = i;
        unsigned long ev[NL(EV_CNT)] = {0}, keys[NL(KEY_CNT)] = {0}, abs[NL(ABS_CNT)] = {0}, props[NL(INPUT_PROP_CNT)] = {0}, ff[NL(FF_CNT)] = {0};
        struct input_absinfo ai[ABS_CNT];
        struct input_id id;
        PadAdd d;
        memset(ai, 0, sizeof ai);
        int ok = S.asked && slot >= 0 && !fstat(fd, &st) && S_ISCHR(st.st_mode) && !input_is_made_up("/sys", major(st.st_rdev), minor(st.st_rdev)) &&
                 ioctl(fd, EVIOCGBIT(0, sizeof ev), ev) >= 0 && ioctl(fd, EVIOCGBIT(EV_KEY, sizeof keys), keys) >= 0 &&
                 ioctl(fd, EVIOCGBIT(EV_ABS, sizeof abs), abs) >= 0 && ioctl(fd, EVIOCGPROP(sizeof props), props) >= 0 &&
                 ioctl(fd, EVIOCGID, &id) >= 0 && input_is_gamepad(ev, abs, keys, props);
        for (int i = 0; ok && i < PAD_AXES; i++) if (IK_BIT(abs, pad_axis_code(i))) ioctl(fd, EVIOCGABS(pad_axis_code(i)), &ai[pad_axis_code(i)]);
        if (ok && IK_BIT(ev, EV_FF)) ioctl(fd, EVIOCGBIT(EV_FF, sizeof ff), ff);
        if (!ok || pads_describe(keys, abs, ai, &id, IK_BIT(ff, FF_RUMBLE), slot, &d)) { close(fd); continue; }
        Pad *p = &S.p[slot];
        clear(p);
        p->fd = fd;
        p->d = d;
        fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
        if (read_state(p)) { close(fd); clear(p); continue; }
        memcpy(p->mute, p->now, sizeof p->mute);
        fprintf(stderr, "pads: controller %d: %s (%04x:%04x)\n", slot + 1, d.name, d.vendor, d.product);
        tell(slot);
    }
}

void pads_gone(void) {
    set_open(0, 0);
    for (int i = 0; i < PAD_MAX; i++) drop(i);
    S.asked = 0;
}

void pads_stop(void) {
    pads_gone();
    ctl_close();
    unlink_android();
    if (S.lis >= 0) close(S.lis);
    S.lis = -1;
}

double pads_tick(double now, int want, int gate) {
    want = want && S.on;
    if (S.accept_after && now >= S.accept_after) S.accept_after = 0;
    if (!want) {
        if (S.asked && S.h.ask) S.h.ask(0);
        if (S.asked || pads_count()) pads_gone();
        if (!S.on && (S.lis >= 0 || S.link >= 0)) pads_stop();
        return S.accept_after ? S.accept_after - now : -1;
    }
    double wait = S.accept_after ? S.accept_after - now : -1;
    #define SOONER(ms) do { double w_ = (ms); if (w_ < 0) w_ = 0; if (wait < 0 || w_ < wait) wait = w_; } while (0)
    if (S.ctl >= 0) { if (now >= S.ctl_end) ctl_close(); else SOONER(S.ctl_end - now); }
    if (S.lis < 0 && S.ctl < 0) {
        if (now >= S.next_try) {
            S.next_try = now + PADS_RETRY_MS;
            if (!S.h.supported || S.h.supported()) ctl_ask(now); else S.next_try = now + 60000;      /* an older lord-droid */
        }
        SOONER(S.next_try - now);
    }
    /* the controllers are asked for only when there is someone to tell: until then a virtual machine may have them */
    if (S.link >= 0 && !S.asked && S.h.ask) { S.asked = 1; S.h.ask(1); }
    if (S.link < 0 && S.asked) { if (S.h.ask) S.h.ask(0); pads_gone(); }
    set_open(gate && S.link >= 0, now);
    for (int i = 0; i < PAD_MAX; i++) {
        Pad *p = &S.p[i];
        if (p->fd < 0) continue;
        if (p->rumble_end > 0 && now >= p->rumble_end) rumble(p, 0, 0, 0, now);
        if (p->rumble_end > 0) SOONER(p->rumble_end - now);
        if (S.stop_due >> i & 1) {
            if (now - S.rate_t0 >= 1000) { S.stop_due &= ~(1 << i); rumble(p, 0, 0, 0, now); } else SOONER(S.rate_t0 + 1000 - now);
        }
        if (tell(i) == 0) SOONER(10);
    }
    return wait;
}

int pads_pollfds(struct pollfd *f, int max) {
    int n = 0;
    if (S.ctl >= 0 && n < max) f[n++] = (struct pollfd){ S.ctl, POLLIN, 0 };
    if (S.lis >= 0 && !S.accept_after && n < max) f[n++] = (struct pollfd){ S.lis, POLLIN, 0 };
    if (S.link >= 0 && n < max) f[n++] = (struct pollfd){ S.link, POLLIN, 0 };
    /* with the gate closed a controller isn't read at all, only watched for being unplugged */
    for (int i = 0; i < PAD_MAX && n < max; i++) if (S.p[i].fd >= 0 && S.p[i].fd != FAKE_FD) f[n++] = (struct pollfd){ S.p[i].fd, S.open ? POLLIN : 0, 0 };
    return n;
}

void pads_dispatch(const struct pollfd *f, int n, double now) {
    for (int k = 0; k < n; k++) {
        if (!f[k].revents) continue;
        if (f[k].fd == S.ctl) ctl_answer();
        else if (f[k].fd == S.lis) {
            if (f[k].revents & (POLLERR | POLLHUP | POLLNVAL)) { close(S.lis); S.lis = -1; } else { take_android(pads_android_uid(getuid())); S.accept_after = now + PADS_ACCEPT_MS; }
        } else if (f[k].fd == S.link) from_android(now);
        else for (int i = 0; i < PAD_MAX; i++) {
            Pad *p = &S.p[i];
            if (p->fd != f[k].fd || p->fd < 0) continue;
            struct input_event ev[64];
            ssize_t r = -1;
            for (int t = 0; S.open && t < 4 && p->fd >= 0 && (r = read(p->fd, ev, sizeof ev)) > 0; t++)
                for (size_t j = 0; j < (size_t)r / sizeof ev[0]; j++) one_event(p, ev[j].type, ev[j].code, ev[j].value);
            if (f[k].revents & (POLLERR | POLLHUP | POLLNVAL) || (S.open && r < 0 && errno == ENODEV)) drop(i);
            break;
        }
    }
}

#ifdef PADS_TEST
int pads_test_add(const struct input_absinfo *ai, const unsigned long *keys, const unsigned long *abs, const struct input_id *id, int ru) {
    int slot = -1;
    for (int i = PAD_MAX - 1; i >= 0; i--) if (S.p[i].fd < 0) slot = i;
    PadAdd d;
    if (slot < 0 || pads_describe(keys, abs, ai, id, ru, slot, &d)) return -1;
    Pad *p = &S.p[slot];
    clear(p);
    p->fd = FAKE_FD;
    p->d = d;
    memset(&fake[slot], 0, sizeof fake[slot]);
    for (int i = 0; i < PAD_AXES; i++) fake[slot].ax[i] = p->ax[i] = pads_neutral(&d, i);
    tell(slot);
    return slot;
}
void pads_test_state(int slot, int code, int down, int axis, int value) {
    int i = pad_key_index(code), a = pad_axis_index(axis);
    if (code && i >= 0) { if (down) fake[slot].keys[i / 8] |= (uint8_t)(1u << (i % 8)); else fake[slot].keys[i / 8] &= (uint8_t)~(1u << (i % 8)); }
    if (axis >= 0 && a >= 0) fake[slot].ax[a] = value;
}
void pads_test_event(int slot, int type, int code, int value) {
    if (type == EV_KEY) pads_test_state(slot, code, value, -1, 0);
    if (type == EV_ABS) pads_test_state(slot, 0, 0, code, value);
    if (S.open && S.p[slot].fd >= 0) one_event(&S.p[slot], type, code, value);
}
void pads_test_link(int fd) { unlink_android(); if (fd >= 0) { line_up(fd); for (int i = 0; i < PAD_MAX; i++) tell(i); } }
int  pads_test_listener(int fd) { if (!listener_ok(fd)) return -1; if (S.lis >= 0) close(S.lis); S.lis = fd; return 0; }
int  pads_test_accept(uid_t a) { take_android(a); return S.link >= 0; }
#endif
