/* otplend_vm.c — pid 1 of a throwaway virtual machine: lord-sessiond's lending (src/remote/monitor.c), the kernel's own hidraw, and lord-vault's frames inside its own
 * sandbox (src/vault/otpkey.c, src/sec/sandbox.c), with a YubiKey in software behind /dev/uhid. tests/otplend_vm.sh builds it, starts it with no USB, no network and no disk,
 * and reads what it says. It does nothing outside a machine: it stops unless it is process 1. */
#include "../src/remote/monitor.c"
#include "../src/vault/otpkey.h"
#include "../src/sec/sandbox.h"
#include "otpsoft.h"

#include <linux/hidraw.h>
#include <linux/uhid.h>
#include <poll.h>
#include <stdarg.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/syscall.h>
#include <sys/wait.h>

void sd_log(const char *f, ...) { va_list a; va_start(a, f); printf("  [log] "); vprintf(f, a); printf("\n"); va_end(a); }
static double skew;
double rd_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9 + skew; }
uint32_t black_fb(int c, uint32_t w, uint32_t h) { (void)c; (void)w; (void)h; return 0; }

static int fails, total;
#define check(c, w) do { total++; int r_ = !!(c); if (!r_) fails++; printf("%s: %s\n", r_ ? "ok  " : "FAIL", w); } while (0)

static const uint8_t KB[] = { 5,1, 9,6, 0xa1,1, 5,7, 0x19,0xe0, 0x29,0xe7, 0x15,0, 0x25,1, 0x75,1, 0x95,8, 0x81,2, 0x95,1, 0x75,8, 0x81,1, 0x95,5, 0x75,1, 5,8, 0x19,1, 0x29,5, 0x91,2,
                              0x95,1, 0x75,3, 0x91,1, 0x95,6, 0x75,8, 0x15,0, 0x25,0x65, 5,7, 0x19,0, 0x29,0x65, 0x81,0, 9,3, 0x75,8, 0x95,8, 0xb1,2, 0xc0 };
static const uint8_t FIDO[] = { 6,0xd0,0xf1, 9,1, 0xa1,1, 9,0x20, 0x15,0, 0x26,0xff,0, 0x75,8, 0x95,0x40, 0x81,2, 9,0x21, 0x15,0, 0x26,0xff,0, 0x75,8, 0x95,0x40, 0x91,2, 0xc0 };
typedef struct { int fd; OtpSoft k; int is_key; volatile int reports; } Dev;
static double t0;
static void *serve(void *arg) {
    Dev *d = arg;
    struct uhid_event e, o;
    uint8_t r[9];
    for (;;) {
        if (read(d->fd, &e, sizeof e) <= 0) return NULL;
        d->k.t = (rd_now() - t0) * 1000;
        memset(&o, 0, sizeof o);
        if (e.type == UHID_SET_REPORT) {
            d->reports++;
            size_t n = e.u.set_report.size;
            memset(r, 0, 9);
            if (n == 9) memcpy(r, e.u.set_report.data, 9); else if (n == 8) memcpy(r + 1, e.u.set_report.data, 8);
            else d->k.extra++;
            o.type = UHID_SET_REPORT_REPLY;
            o.u.set_report_reply.id = e.u.set_report.id;
            o.u.set_report_reply.err = d->is_key && !otpsoft_set(&d->k, r) ? 0 : 5;
            if (write(d->fd, &o, sizeof o) < 0) return NULL;
        } else if (e.type == UHID_GET_REPORT) {
            d->reports++;
            o.type = UHID_GET_REPORT_REPLY;
            o.u.get_report_reply.id = e.u.get_report.id;
            o.u.get_report_reply.err = d->is_key && !otpsoft_get(&d->k, r) ? 0 : 5;
            o.u.get_report_reply.size = 9;
            memcpy(o.u.get_report_reply.data, r, 9);
            if (write(d->fd, &o, sizeof o) < 0) return NULL;
        } else if (e.type == UHID_OUTPUT) d->k.extra++;
    }
}
static void plug_in(Dev *d, unsigned pid, const uint8_t *rd, size_t n, int is_key) {
    struct uhid_event e;
    pthread_t t;
    memset(&e, 0, sizeof e);
    e.type = UHID_CREATE2;
    strcpy((char *)e.u.create2.name, "Key of the test");
    memcpy(e.u.create2.rd_data, rd, n);
    e.u.create2.rd_size = (uint16_t)n;
    e.u.create2.bus = 3;
    e.u.create2.vendor = 0x1050;
    e.u.create2.product = pid;
    d->is_key = is_key;
    d->fd = open("/dev/uhid", O_RDWR | O_CLOEXEC);
    if (write(d->fd, &e, sizeof e) < 0) printf("uhid: %s\n", strerror(errno));
    pthread_create(&t, NULL, serve, d);
    usleep(300000);
}
static void plug_out(Dev *d) { struct uhid_event e = { .type = UHID_DESTROY }; if (write(d->fd, &e, sizeof e) < 0) { } usleep(200000); }

/* the session's end: what lord-sessiond sent. fd or -1; *why, *n */
static int session = -1;
static __attribute__((unused)) int receive(unsigned *n, int *why) {
    unsigned char b[64];
    char cb[CMSG_SPACE(sizeof(int) * 4)];
    struct iovec v = { b, sizeof b };
    struct msghdr m = { .msg_iov = &v, .msg_iovlen = 1, .msg_control = cb, .msg_controllen = sizeof cb };
    struct pollfd p = { session, POLLIN, 0 };
    int fd = -1;
    *why = -1;
    *n = 0;
    if (poll(&p, 1, 0) < 1) return -1;
    ssize_t r = recvmsg(session, &m, MSG_CMSG_CLOEXEC);
    struct cmsghdr *c = CMSG_FIRSTHDR(&m);
    if (c && c->cmsg_type == SCM_RIGHTS) memcpy(&fd, CMSG_DATA(c), sizeof fd);
    if (r != 10 || b[4] != RP_OTP_KEY) { printf("  an odd message: %zd bytes, type %d\n", r, b[4]); return fd; }
    memcpy(n, b + 5, 4);
    *why = b[9];
    return fd;
}

/* lord-vault's part, in a process of the person's with its sandbox: it asks, and then tries what it mustn't do. Its answer in out */
typedef struct { int r, st, again, rd, wr, open, other; OtpStatus s; uint8_t a[20]; } Said;
static int no_stop(void *u) { (void)u; return 0; }
static void touched(void *u) { (void)u; }
static __attribute__((unused)) Said as_vault(int fd, const uint8_t chal[32], int hold_ms) {
    static Said *s;
    if (!s) s = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    memset(s, 0, sizeof *s);
    fflush(stdout);
    pid_t p = fork();
    if (!p) {
        if (setgid(1000) || setuid(1000)) _exit(1);
        static const int sys[] = { SYS_flock, -1 };
        static const char *ro[] = { NULL };
        int none[] = { -1 };
        sandbox_apply_helper(&(SandboxHelperCfg){ .name = NULL, .ro_paths = ro, .extra_syscalls = sys, .rw_dir_fds = none, .allow_ioctl_classes = SANDBOX_IOCTL_OTPKEY });
        OtpIo io;
        char b[64];
        otpkey_fd_io(&io, &fd);
        io.stop = no_stop;
        io.touch = touched;
        s->st = otpkey_status(&io, &s->s);
        s->r = otpkey_ask(&io, OTPKEY_SLOT_2, chal, s->a);
        s->rd = read(fd, b, sizeof b) < 0 ? errno : 0;
        s->open = open("/dev/hidraw0", O_RDWR | O_NONBLOCK) < 0 ? errno : 0;
        s->other = ioctl(fd, HIDIOCGRAWINFO, b) < 0 ? errno : 0;
        fcntl(fd, F_SETFL, O_RDWR);
        s->wr = read(fd, b, sizeof b) < 0 ? errno : 0;
        if (hold_ms) { struct timespec w = { hold_ms / 1000, (hold_ms % 1000) * 1000000L }; nanosleep(&w, NULL); s->again = otpkey_ask(&io, OTPKEY_SLOT_2, chal, (uint8_t *)b); }
        _exit(0);
    }
    if (hold_ms) { usleep((unsigned)(hold_ms * 600)); return *s; }      /* its end is another's to see */
    int st = 0;
    waitpid(p, &st, 0);
    if (!WIFEXITED(st)) printf("  it ended with signal %d\n", WTERMSIG(st));
    return *s;
}

static void ins_mod(const char *p) { int f = open(p, O_RDONLY); if (syscall(SYS_finit_module, f, "", 0) && errno != EEXIST) printf("%s: %s\n", p, strerror(errno)); close(f); }
/* a machine's first process, and the key's kernel side */
static void machine(void) {
    if (getpid() != 1) { fprintf(stderr, "only as process 1 of a virtual machine\n"); exit(2); }
    setvbuf(stdout, NULL, _IONBF, 0);
    mkdir("/proc", 0755); mkdir("/sys", 0755); mkdir("/dev", 0755);
    mount("p", "/proc", "proc", 0, 0); mount("s", "/sys", "sysfs", 0, 0); mount("d", "/dev", "devtmpfs", 0, 0);
    int con = open("/dev/console", O_RDWR);
    if (con >= 0) { dup2(con, 0); dup2(con, 1); dup2(con, 2); }
    ins_mod("/hid.ko"); ins_mod("/hid-generic.ko"); ins_mod("/uhid.ko");
    t0 = rd_now();
}
static void machine_ends(const char *who) {
    printf("%s: %d/%d\n", who, total - fails, total);
    sync();
    reboot(RB_POWER_OFF);
    for (;;) pause();
}
#ifndef OTP_FULL                                             /* tests/otpfull_vm.c has a main of its own */
int main(void) {
    machine();
    int sp[2], why;
    unsigned n;
    uint8_t chal[32], want[20];
    for (int i = 0; i < 32; i++) chal[i] = (uint8_t)(i * 7 + 1);

    sd_mon_otp(1, 1);
    check(otp_fd < 0, "no session on the monitor: nothing is lent");
    socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sp);
    conn = sp[0];
    session = sp[1];
    drm = open("/dev/null", O_RDWR | O_CLOEXEC);
    sd_mon_otp(2, 1);
    check(receive(&n, &why) < 0 && n == 2 && why == 1, "no key: it is said");

    static Dev fido, key;
    plug_in(&fido, 0x0407, FIDO, sizeof FIDO, 0);
    sd_mon_otp(3, 1);
    check(receive(&n, &why) < 0 && why == 1 && !fido.reports, "a key's FIDO interface: not lent, and nothing is sent to it");
    key.k.kind[1] = SOFT_HMAC_LT64;
    key.k.touch[1] = 1;
    key.k.touch_ms = 700;
    memcpy(key.k.secret[1], "twenty bytes, secret", 20);
    otpsoft_answer(SOFT_HMAC_LT64, key.k.secret[1], chal, want);
    plug_in(&key, 0x0407, KB, sizeof KB, 1);
    sd_mon_otp(4, 1);
    int fd = receive(&n, &why);
    check(fd >= 0 && n == 4 && why == 0 && otp_fd >= 0, "its keyboard interface is lent");
    check((fcntl(fd, F_GETFL) & O_ACCMODE) == O_WRONLY, "only to write");
    check(!key.reports, "opening it sends nothing to it");
    sd_mon_otp(5, 1);
    check(receive(&n, &why) < 0 && n == 5 && why == 2, "one at a time");
    Said s = as_vault(fd, chal, 0);
    check(!s.st && s.s.slots == 2 && s.s.version[0] == 5, "lord-vault, in its sandbox, reads the key's status");
    check(s.r == OTPKEY_OK && !memcmp(s.a, want, 20), "and has its answer, after the touch");
    check(s.rd == EBADF && s.wr == EBADF, "what is typed can't be read through it");
    check(s.open != 0 && s.other == EPERM, "nor can it open the key itself, nor use another ioctl");
    int cmds = 0;
    for (int i = 0; i < 256; i++) if (i != 0x38) cmds += key.k.cmds[i];
    check(key.k.cmds[0x38] == 1 && !cmds && !key.k.extra, "the key was given that one command");

    /* it is over: a copy that somebody kept doesn't work any more */
    key.k.touch[1] = 0;
    s = as_vault(fd, chal, 2000);
    check(s.r == OTPKEY_OK, "asked again while it is lent");
    sd_mon_otp(99, 0);
    check(otp_fd >= 0, "the end of another one isn't its end");
    sd_mon_otp(4, 0);
    int before = key.reports;
    check(otp_fd < 0, "taken back");
    while (wait(NULL) > 0) { }
    check(key.reports == before, "the process that kept it reaches the key no more");
    uint8_t b[9] = { 0 };
    check(ioctl(fd, HIDIOCGFEATURE(9), b) < 0 && errno == ENODEV, "nor does any other copy");
    close(fd);

    sd_mon_otp(6, 1);
    fd = receive(&n, &why);
    check(fd >= 0, "lent again");
    skew += OTP_LEND_S - 1;
    sd_mon_otp_tick();
    check(otp_fd >= 0, "its time isn't over");
    skew += 2;
    sd_mon_otp_tick();
    check(otp_fd < 0 && ioctl(fd, HIDIOCGFEATURE(9), b) < 0, "it is: taken back");
    close(fd);
    skew += OTP_WINDOW_S + 1;
    int given = 0;
    for (int i = 0; i < 20; i++) { sd_mon_otp(100 + (unsigned)i, 1); fd = receive(&n, &why); if (fd >= 0) { given++; close(fd); } sd_mon_otp(100 + (unsigned)i, 0); }
    check(given == OTP_LENDS && why == 2, "a limited number of times in a minute");
    skew += OTP_WINDOW_S + 1;
    sd_mon_otp(200, 1);
    fd = receive(&n, &why);
    check(fd >= 0, "and later again");
    close(drm);
    drm = -1;
    take_back();
    check(otp_fd < 0 && ioctl(fd, HIDIOCGFEATURE(9), b) < 0, "the screen is locked: taken back with the monitor");
    close(fd);

    /* taken out while it is lent */
    socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sp);
    conn = sp[0];
    session = sp[1];
    drm = open("/dev/null", O_RDWR | O_CLOEXEC);
    skew += OTP_WINDOW_S + 1;
    sd_mon_otp(300, 1);
    fd = receive(&n, &why);
    plug_out(&key);
    s = as_vault(fd, chal, 0);
    check(s.st == OTPKEY_GONE && s.r == OTPKEY_GONE, "taken out of the computer: gone");
    sd_mon_otp(300, 0);
    check(otp_fd < 0, "and there is nothing left of it");
    machine_ends("otplend-vm");
}
#endif
