#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
/* padreader.c — stands in for Android's input reader while the image doesn't have it (docs/ANDROID-CONTROLLERS.md): run inside
 * Android's container on a test machine, it connects to /run/pads/sock as Android's `system` user, reads the controllers with
 * the same checks (padproto.h) and prints what a game would get. BTN_START asks for a rumble. Not part of any package.
 *   padreader [socket] [uid]        uid 0 or another: to see it refused */
#include "../src/droid/padproto.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>
int main(int c, char **v) {
    uid_t u = c > 2 ? (uid_t)atoi(v[2]) : 1000;
    setvbuf(stdout, NULL, _IOLBF, 0);
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    snprintf(a.sun_path, sizeof a.sun_path, "%s", c > 1 ? v[1] : "/run/pads/sock");
    if (geteuid() == 0 && (setresgid(u, u, u) || setresuid(u, u, u))) { perror("uid"); return 1; }
    int s = socket(AF_UNIX, SOCK_SEQPACKET, 0);
    if (connect(s, (struct sockaddr *)&a, sizeof a)) { perror("connect"); return 1; }
    static PadAdd d[PAD_MAX];
    static unsigned char b[4096];
    ssize_t n;
    while ((n = recv(s, b, sizeof b, 0)) > 0) {
        struct timespec t;
        clock_gettime(CLOCK_MONOTONIC, &t);
        uint64_t now = (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u;
        PadAdd x; PadFrame f; int slot;
        if (pad_hello_ok(b, (size_t)n)) printf("hello\n");
        else if (pad_add_ok(b, (size_t)n, &x)) {
            int k = 0, ax = 0;
            for (int i = 0; i < PAD_KEYS; i++) k += pad_bit(x.keys, i);
            for (int i = 0; i < PAD_AXES; i++) ax += x.axes >> i & 1;
            d[x.slot] = x;
            printf("pad %d here: %s %04x:%04x bus %d, %d buttons, %d axes%s\n", x.slot + 1, x.name, x.vendor, x.product, x.bus, k, ax, x.rumble ? ", rumble" : "");
        } else if (pad_gone_ok(b, (size_t)n, &slot)) { d[slot].type = 0; printf("pad %d gone\n", slot + 1); }
        else if (n > 1 && b[1] < PAD_MAX && pad_frame_ok(b, (size_t)n, &d[b[1]], &f)) {
            printf("pad %d", f.slot + 1);
            for (int i = 0; i < f.n; i++) {
                int code = f.c[i].kind == EV_KEY ? pad_key_code(f.c[i].index) : pad_axis_code(f.c[i].index);
                printf(" %s%x=%d", f.c[i].kind == EV_KEY ? "btn" : "abs", code, f.c[i].value);
                if (code == BTN_START && f.c[i].kind == EV_KEY && f.c[i].value) { PadRumble r = { PAD_RUMBLE, f.slot, 0x8000, 0x4000, 400 }; send(s, &r, sizeof r, 0); printf(" (rumble asked)"); }
            }
            printf(" [%llu us]\n", (unsigned long long)(now - f.time_us));
        } else printf("REFUSED a message of %zd bytes\n", n);
    }
    printf("closed\n");
    return 0;
}
