/* brokerotp_test.c — when a YubiKey's keyboard interface is asked for, and for whom (src/sec/brokerotp.c), and which node it is (src/vault/otpdev.c), over a /sys of the
 * test's own. No device of this computer is looked at. */
#include "sec/brokerotp.h"
#include "sec/broker_int.h"
#include "sec/brokervaults.h"
#include "sec/restrict.h"
#include "fw/rules.h"
#include "vault/otpdev.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int fails, total;
#define check(c, w) do { total++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, w); } } while (0)

/* ---- the broker ---- */
static const char *app0 = "passwords";
static int sys0 = 1, vault0 = 1, has7 = 1, restricted, perm;
static void (*prompt)(int);
static int prompts;
const char *brokersrv_conn_app(int c) { return c == 3 ? app0 : c == 5 ? "notes" : NULL; }
int brokersrv_conn_system(int c) { return c == 3 ? sys0 : c == 5; }
int brokersrv_conn_vault(int c) { return c == 3 && vault0; }
int brokersrv_conn_pid(int c) { return c == 3 ? 4242 : 77; }
int brokervaults_has(int c, unsigned no, unsigned *t) { (void)t; return c == 3 && no == 7 && has7; }
int restrict_blocks_pkg(const char *id, uint32_t f) { return !strcmp(id, "passwords") && f == FW_R_NO_USB && restricted; }
PermState perm_get(const char *id, Perm p) { check(!strcmp(id, "passwords") && p == PERM_USB, "its own permission"); return (PermState)perm; }
int brokersrv_ask_perm(int c, Perm p, void (*fn)(int)) { check(c == 3 && p == PERM_USB, "the prompt is Passwords'"); prompt = fn; prompts++; return 0; }

/* ---- the rest of lord-server ---- */
static int front_pid = 4242, here = 1, plugged = 1, lend_fails;
static double t = 1000;
static struct { unsigned seq; int on, n; } lent;
static struct { unsigned no, n; int fd, times; char why[16]; } got;
static int front(int pid) { return pid == front_pid; }
static int person(void) { return here; }
static int present(void) { return plugged; }
static int lend(unsigned seq, int on) { if (on && lend_fails) return -1; lent.seq = seq; lent.on = on; lent.n++; return 0; }
static void give(unsigned no, unsigned n, int fd, const char *why) { got.no = no; got.n = n; got.fd = fd; got.times++; snprintf(got.why, sizeof got.why, "%s", why); if (fd >= 0) close(fd); }
static double now(void) { return t; }
static const BrokerOtpHost host = { front, person, present, lend, give, now };
static void ev(unsigned no, const char *what, unsigned n) { char j[64]; snprintf(j, sizeof j, "{\"ev\":\"%s\",\"n\":%u}", what, n); brokerotp_event(no, j); brokerotp_tick(); }
static int refused(const char *why) { static unsigned n = 100; memset(&got, 0, sizeof got); memset(&lent, 0, sizeof lent); ev(0, "otp-want", ++n); return got.times == 1 && got.fd == -1 && got.n == n && !strcmp(got.why, why) && !lent.n; }
static int null_fd(void) { return open("/dev/null", O_WRONLY | O_CLOEXEC); }

/* ---- a /sys ---- */
static char sysd[64];
static void put(const char *dev, const char *f, const void *b, size_t n) {
    char p[300];
    snprintf(p, sizeof p, "%s/%s", sysd, dev); mkdir(p, 0700);
    snprintf(p, sizeof p, "%s/%s/device", sysd, dev); mkdir(p, 0700);
    snprintf(p, sizeof p, "%s/%s/device/%s", sysd, dev, f);
    int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0 || write(fd, b, n) != (ssize_t)n) exit(2);
    close(fd);
}
/* the keyboard interface of a YubiKey, as its public descriptor is: 8 keys of state, the LEDs, 6 codes, and a feature report of 8 bytes */
static const uint8_t KB[] = { 5,1, 9,6, 0xa1,1, 5,7, 0x19,0xe0, 0x29,0xe7, 0x15,0, 0x25,1, 0x75,1, 0x95,8, 0x81,2, 0x95,1, 0x75,8, 0x81,1, 0x95,5, 0x75,1, 5,8, 0x19,1, 0x29,5, 0x91,2,
                              0x95,1, 0x75,3, 0x91,1, 0x95,6, 0x75,8, 0x15,0, 0x25,0x65, 5,7, 0x19,0, 0x29,0x65, 0x81,0, 9,3, 0x75,8, 0x95,8, 0xb1,2, 0xc0 };
static const uint8_t FIDO[] = { 6,0xd0,0xf1, 9,1, 0xa1,1, 9,0x20, 0x15,0, 0x26,0xff,0, 0x75,8, 0x95,0x40, 0x81,2, 9,0x21, 0x15,0, 0x26,0xff,0, 0x75,8, 0x95,0x40, 0x91,2, 0xc0 };
static void dev(int i, const char *id, const uint8_t *d, size_t n) {
    char name[16], u[200];
    snprintf(name, sizeof name, "hidraw%d", i);
    snprintf(u, sizeof u, "DRIVER=hid-generic\nHID_ID=%s\nHID_NAME=A key\n", id);
    put(name, "uevent", u, strlen(u));
    put(name, "report_descriptor", d, n);
}

static void test_dev(void) {
    char name[16];
    uint8_t b[sizeof KB + 8];
    strcpy(sysd, "/tmp/otpdev-XXXXXX");
    if (!mkdtemp(sysd)) exit(2);
    otpdev_roots(sysd, sysd);
    check(otpdev_find(name, 0) == -1 && !name[0], "nothing is plugged in");
    dev(0, "0003:00001050:00000407", FIDO, sizeof FIDO);
    check(otpdev_find(name, 0) == -1, "the FIDO interface of the same key isn't it");
    dev(1, "0003:0000046D:0000C31C", KB, sizeof KB);
    check(otpdev_find(name, 0) == -1, "nor somebody else's keyboard");
    dev(2, "0003:00001050:00000402", KB, sizeof KB);
    dev(3, "0003:00001050:00000120", KB, sizeof KB);
    dev(4, "0005:00001050:00000407", KB, sizeof KB);
    check(otpdev_find(name, 0) == -1, "nor a key without OTP, nor one that isn't on USB");
    dev(11, "0003:00001050:00000407", KB, sizeof KB);
    check(otpdev_find(name, 0) == 11 && !strcmp(name, "hidraw11"), "this one is");
    check(otpdev_find(name, 12) == -1, "and there is no other");
    check(otpdev_open("hidraw11") == -1, "a file isn't opened as if it were a key");
    char l[300];
    snprintf(l, sizeof l, "%s/hidraw9", sysd);
    if (symlink("/dev/null", l)) exit(2);
    check(otpdev_open("hidraw9") == -1, "nor a link");
    static const char *const bad[] = { "", "hidraw", "hidraw1x", "../hidraw1", "null", "hidraw1/../../x", "hidraw123456", "tty1" };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) check(otpdev_open(bad[i]) == -1, "only that kind of name");
    /* the closed list, all of it */
    int n = 0;
    for (unsigned p = 0; p < 0x10000; p++) n += otpdev_id(0x1050, p);
    check(n == 10 && !otpdev_id(0x1d50, 0x60fc) && !otpdev_id(0x1050, 0x10407), "ten, all of one maker");
    static const unsigned no[] = { 0x0112, 0x0113, 0x0115, 0x0120, 0x0402, 0x0404, 0x0406 };
    for (size_t i = 0; i < sizeof no / sizeof *no; i++) check(!otpdev_id(0x1050, no[i]), "not the ones without OTP");
    /* the descriptor, cut and changed anywhere */
    check(otpdev_desc(KB, sizeof KB), "whole");
    for (size_t i = 0; i < sizeof KB; i++) check(!otpdev_desc(KB, i), "cut");
    memcpy(b, KB, sizeof KB); memmove(b + 8, b + 6, sizeof KB - 6); b[6] = 0x85; b[7] = 1;
    check(!otpdev_desc(b, sizeof KB + 2), "with report numbers");
    memcpy(b, KB, sizeof KB); b[sizeof KB - 4] = 7;
    check(!otpdev_desc(b, sizeof KB), "a report of another size");
    memcpy(b, KB, sizeof KB); b[3] = 2;
    check(!otpdev_desc(b, sizeof KB), "a mouse");
    uint8_t two[2 * sizeof KB];
    memcpy(two, KB, sizeof KB); memcpy(two + sizeof KB, KB, sizeof KB);
    check(!otpdev_desc(two, sizeof two), "two of them");
    uint32_t x = 1;
    int taken = 0;
    for (int i = 0; i < 400000; i++) {
        uint8_t *h = malloc(sizeof KB);                  /* its end is watched */
        memcpy(h, KB, sizeof KB);
        size_t len = sizeof KB;
        for (int k = 0; k < 1 + i % 4; k++) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; h[x % sizeof KB] = (uint8_t)(x >> 16); }
        if (i % 7 == 0) len = x % sizeof KB;
        taken += otpdev_desc(h, len);
        free(h);
    }
    check(taken < 400000, "changed anywhere, it ends");
    char c[120];
    snprintf(c, sizeof c, "rm -r '%s'", sysd);
    if (system(c)) { }
}

int main(void) {
    test_dev();
    brokerotp_init(&host);
    perm = PERM_ALLOW;
    ev(0, "otp-want", 5);
    check(lent.on == 1 && !got.times && !prompts, "with the permission given: asked for, and nothing is shown");
    struct pollfd p = { brokerotp_pollfd(), POLLIN, 0 };
    check(poll(&p, 1, 0) == 0, "the loop sleeps");
    unsigned s = lent.seq;
    brokerotp_lent(s + 1, null_fd(), 0);
    check(!got.times, "one of another time is closed");
    brokerotp_lent(s, null_fd(), 0);
    check(got.times == 1 && got.fd >= 0 && got.no == 0 && got.n == 5 && !got.why[0], "it goes to that lord-vault, for that request");
    memset(&got, 0, sizeof got);
    ev(7, "otp-want", 9);
    check(got.times == 1 && got.no == 7 && got.fd == -1 && !strcmp(got.why, "busy"), "one at a time");
    ev(7, "otp-done", 5);
    ev(0, "otp-done", 4);
    check(lent.on == 1, "somebody else's end isn't its end");
    ev(0, "otp-done", 5);
    check(lent.on == 0 && lent.seq == s, "it is over: taken back");
    ev(7, "otp-want", 9);
    check(lent.on == 1 && lent.seq != s, "and another vault's turn");
    s = lent.seq;
    memset(&got, 0, sizeof got);
    brokerotp_lent(s, -1, 1);
    check(got.no == 7 && got.fd == -1 && !strcmp(got.why, "none"), "lord-sessiond found none");
    has7 = 0;
    memset(&got, 0, sizeof got); memset(&lent, 0, sizeof lent);
    ev(7, "otp-want", 10);
    check(!lent.n && !strcmp(got.why, "away"), "a vault whose channel Passwords doesn't have");

    here = 0; check(refused("away"), "an agent has the input, or somebody looks from another computer"); here = 1;
    front_pid = 77; check(refused("away"), "another app is in front"); front_pid = 0; check(refused("away"), "or none"); front_pid = 4242;
    app0 = "notes"; check(refused("away"), "it isn't Passwords"); app0 = "passwords";
    sys0 = 0; check(refused("away"), "nor something else with its name"); sys0 = 1;
    vault0 = 0; check(refused("away"), "without the channel"); vault0 = 1;
    restricted = 1; check(refused("restricted"), "restricted, with the permission given"); restricted = 0;
    plugged = 0; check(refused("none"), "no such key"); perm = PERM_ASK; check(refused("none") && !prompts, "and then nothing is asked of the person"); plugged = 1;
    perm = PERM_DENY; check(refused("denied") && !prompts, "denied before");
    perm = PERM_ALLOW;
    lend_fails = 1; memset(&got, 0, sizeof got); ev(0, "otp-want", 20); check(got.times == 1 && !strcmp(got.why, "none"), "without lord-sessiond there is none"); lend_fails = 0;

    perm = PERM_ASK;
    memset(&got, 0, sizeof got); memset(&lent, 0, sizeof lent);
    ev(0, "otp-want", 30);
    check(prompts == 1 && !lent.n && !got.times, "never answered: the prompt of always, first");
    prompt(0);
    check(!lent.n && !strcmp(got.why, "denied"), "no");
    ev(0, "otp-want", 31);
    here = 0; prompt(1); here = 1;
    check(!lent.n && !strcmp(got.why, "away"), "yes, but nobody is here");
    ev(0, "otp-want", 32);
    prompt(1);
    check(lent.on == 1, "yes");
    prompt(1);
    check(lent.n == 1, "once");
    memset(&got, 0, sizeof got);
    t += 5001; brokerotp_tick();
    check(lent.on == 0 && got.fd == -1 && !strcmp(got.why, "none"), "lord-sessiond never answers");
    ev(0, "otp-want", 33); prompt(1); brokerotp_lent(lent.seq, null_fd(), 0);
    memset(&got, 0, sizeof got);
    brokerotp_away();
    check(lent.on == 0 && !got.times, "locked: taken back");
    ev(0, "otp-want", 34); prompt(1); brokerotp_lent(lent.seq, null_fd(), 0);
    t += 90001; brokerotp_tick();
    check(lent.on == 0, "lord-vault never says it is over: taken back too");
    ev(0, "otp-want", 35);
    ev(0, "otp-done", 35);
    memset(&lent, 0, sizeof lent);
    prompt(1);
    check(!lent.n, "given up while the person was being asked");
    ev(0, "otp-want", 36); prompt(1);
    here = 0; memset(&got, 0, sizeof got); brokerotp_lent(lent.seq, null_fd(), 0); here = 1;
    check(got.fd == -1 && !strcmp(got.why, "away") && lent.on == 0, "an agent took the input meanwhile");
    /* what isn't one of the two */
    memset(&got, 0, sizeof got); memset(&lent, 0, sizeof lent);
    static const char *const odd[] = { "", "{}", "{\"ev\":\"otp-want\"}", "{\"ev\":\"otp-want\",\"n\":}", "{\"ev\":\"otp-wanted\",\"n\":1}", "{\"n\":1,\"ev\":\"otp-want\"}" };
    for (size_t i = 0; i < sizeof odd / sizeof *odd; i++) { brokerotp_event(0, odd[i]); brokerotp_tick(); }
    check(!got.times && !lent.n, "nothing else is heard");
    for (int i = 0; i < 40; i++) { char j[64]; snprintf(j, sizeof j, "{\"ev\":\"otp-want\",\"n\":%d}", 500 + i); brokerotp_event(0, j); }
    brokerotp_tick();
    check(got.times == 15, "a flood: one is served, and the ones there is room for are told no");
    printf("brokerotp-test: %d/%d\n", total - fails, total);
    return fails != 0;
}
