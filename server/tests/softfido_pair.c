/* softfido_pair.c — the software security key (../tests/fido-soft/softfido.c, unchanged) at the other end of a socket instead of
 * /dev/uhid, so a test without root can hand it to lord-vault: 64-byte reports both ways, as a hidraw device's.
 *   int softfido_pair(const char *pin, const char *seed, pid_t pid[2])   the client's end, or -1 */
#include <errno.h>
#include <fcntl.h>
#include <linux/uhid.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

static int uhid_end = -1;
static int soft_open(const char *path, int flags) { (void)path; (void)flags; return uhid_end; }
#define open soft_open
#define main softfido_main
#include "../../tests/fido-soft/softfido.c"
#undef main
#undef open

/* what the kernel's uhid does: events on one side, reports on the other */
static void relay(int uhid, int hid) {
    for (;;) {
        struct pollfd p[2] = { { uhid, POLLIN, 0 }, { hid, POLLIN, 0 } };
        if (poll(p, 2, -1) < 0) continue;
        if (p[1].revents) {
            struct uhid_event ev;
            memset(&ev, 0, sizeof ev);
            ssize_t r = read(hid, ev.u.output.data, 65);
            if (r <= 0) _exit(0);                    /* the client let go of it: unplugged */
            ev.type = UHID_OUTPUT;
            ev.u.output.size = (uint16_t)r;
            if (write(uhid, &ev, sizeof ev) < 0) _exit(0);
        }
        if (p[0].revents) {
            struct uhid_event ev;
            ssize_t r = read(uhid, &ev, sizeof ev);
            if (r <= 0) _exit(0);
            if (ev.type == UHID_INPUT2 && write(hid, ev.u.input2.data, 64) < 0) _exit(0);
        }
    }
}

int softfido_pair(const char *pin_, const char *seed, pid_t pid[2]) {
    int u[2], h[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, u) || socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, h)) return -1;
    fflush(NULL);
    if (!(pid[0] = fork())) {
        prctl(PR_SET_PDEATHSIG, SIGKILL);
        close(u[1]); close(h[0]); close(h[1]);
        uhid_end = u[0];
        char *a[8] = { (char *)"softfido", (char *)"--touches", (char *)"1" };
        int n = 3;
        if (pin_) { a[n++] = (char *)"--pin"; a[n++] = (char *)(uintptr_t)pin_; }
        if (seed) { a[n++] = (char *)"--seed"; a[n++] = (char *)(uintptr_t)seed; }
        if (!freopen("/dev/null", "w", stderr)) _exit(1);
        _exit(softfido_main(n, a));
    }
    if (!(pid[1] = fork())) {
        prctl(PR_SET_PDEATHSIG, SIGKILL);
        close(u[0]); close(h[0]);
        relay(u[1], h[1]);
    }
    close(u[0]); close(u[1]); close(h[1]);
    fcntl(h[0], F_SETFL, O_NONBLOCK);
    return h[0];
}
