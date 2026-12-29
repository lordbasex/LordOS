/* otpkey_box_test.c — lord-vault's filter for a YubiKey's challenge-response (sec/sandbox.h SANDBOX_IOCTL_OTPKEY): of every ioctl there is, two whole numbers go through. */
#include "../src/sec/sandbox.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/hidraw.h>
#include <linux/input.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

/* what the filter lets through fails in /dev/null itself, with ENOTTY; what it stops, with EPERM */
static int through(int fd, unsigned long req) {
    char b[8192];
    long r = syscall(SYS_ioctl, fd, req, b);
    return !(r < 0 && errno == EPERM);
}
int main(void) {
    int fd = open("/dev/null", O_RDWR);
    pid_t p = fork();
    if (p) {
        int st = 0;
        if (waitpid(p, &st, 0) != p || !WIFEXITED(st)) { printf("the box killed it\n"); return 1; }
        return WEXITSTATUS(st);
    }
    long n = 0, bad = 0;
    for (unsigned d = 0; d < 4; d++) for (unsigned nr = 0; nr < 256; nr++) for (unsigned s = 0; s < 4; s++) if (!through(fd, _IOC(d, 'H', nr, s))) bad++;
    if (bad) { printf("refused before the box: not a test\n"); _exit(1); }
    static const int sys[] = { SYS_flock, -1 };
    int none[] = { -1 };
    static const char *ro[] = { NULL };
    sandbox_apply_helper(&(SandboxHelperCfg){ .name = NULL, .ro_paths = ro, .extra_syscalls = sys, .mem_max_mb = 0, .rw_dir_fds = none, .allow_ioctl_classes = SANDBOX_IOCTL_OTPKEY });
    if (!through(fd, HIDIOCSFEATURE(9)) || !through(fd, HIDIOCGFEATURE(9))) { bad++; printf("one of the two is refused\n"); }
    /* all of 'H', with every direction and size up to 80, and then every type and number with the sizes of the two */
    for (unsigned d = 0; d < 4; d++) for (unsigned t = 0; t < 256; t++) for (unsigned nr = 0; nr < 256; nr++) for (unsigned s = 0; s < (t == 'H' ? 80u : 10u); s += t == 'H' ? 1 : 9) {
        unsigned req = _IOC(d, t, nr, s);
        if (req == HIDIOCSFEATURE(9) || req == HIDIOCGFEATURE(9)) continue;
        n++;
        if (through(fd, req)) { if (++bad < 5) printf("let through: %08x\n", req); }
    }
    unsigned long more[] = { TIOCSTI, TCGETS, TIOCLINUX, FIONREAD, FIONBIO, FIOCLEX, FIOASYNC, EVIOCGRAB, EVIOCREVOKE, HIDIOCSFEATURE(8), HIDIOCGFEATURE(65), HIDIOCGRDESC, HIDIOCGINPUT(9), HIDIOCSOUTPUT(9) };
    for (unsigned i = 0; i < sizeof more / sizeof *more; i++, n++) if (through(fd, more[i])) { bad++; printf("let through: %08lx\n", more[i]); }
    printf("%ld ioctls refused, 2 let through: %s\n", n, bad ? "FAILED" : "ok");
    fflush(stdout);
    _exit(bad != 0);
}
