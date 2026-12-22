/* guestwin_client.c — apps mode's guest side against a headless lord-server (tests/guestwin_headless.sh).
 *
 *   guestwin-client --direct PATH   connects to lord-server's endpoint (js_guestwin.c) like lordos-guest does
 *   guestwin-client --host PATH     listens on PATH as the host's end of org.lordos.agent would be, for lordos-guest
 *                                   started with --port PATH (the relay, tools/guest/lordos-guest.c)
 *   guestwin-client --clip LORDOS_GUEST LINK   the clipboard of a LordOS guest (tools 8): a pseudo-terminal plays the
 *                                   agent port (LINK, a symlink to its other end, is what lord-server was told the port
 *                                   is: LORD_GUESTWIN_PORT); lordos-guest is started on it twice. The host's text goes in
 *                                   through lordos-guest to lord-server's clipboard, and the next lordos-guest hands it
 *                                   back; a peer that doesn't hold the port gets no clipboard (--direct, at its end)
 * Then: the hello says "windows", the app list and the window list arrive; launching a token that isn't listed opens
 * nothing; launching a listed app opens its window; apps mode goes on, as the host has it before it moves anything, and
 * each move puts the content exactly where asked and leaves it there, under where the guest's own bars were too; an
 * action on an id that isn't listed changes nothing; close takes it away. Exit 0 when all of it held. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "../src/vm/vmagent.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

static int fd = -1, fails, pty_mode;
static uint8_t buf[AG_HEAD + LAG_APPLIST_BYTES + 4096];
static size_t have;
static int hello_windows;
static LagWinList wl;
static int have_list;
static LagAppList al;
static int have_apps, icons;
static int clip_in, hello_clip;            /* an AGK_CLIP arrived (its text in clip_text); a hello said "clipboard" without
                                             * "clipx": lordos-guest uses lord-server's clipboard */
static char clip_text[256];

#define CHECK(c, ...) do { if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } else { printf("ok: "); printf(__VA_ARGS__); putchar('\n'); } } while (0)

static long long now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000; }

static void send_frame(uint16_t kind, const uint8_t *p, size_t n) {
    uint8_t h[AG_HEAD];
    ag_frame_head(h, kind, 0, (uint32_t)n);
    if (write(fd, h, AG_HEAD) != AG_HEAD || (n && write(fd, p, n) != (ssize_t)n)) { fprintf(stderr, "write failed\n"); exit(1); }
}

static void note_place(void);

/* reads frames for up to ms; returns early once done() says so */
static int pump(int ms, int (*done)(void)) {
    long long end = now_ms() + ms;
    for (;;) {
        if (done && done()) return 1;
        long long left = end - now_ms();
        if (left <= 0) return done ? done() : 0;
        struct pollfd p = { fd, POLLIN, 0 };
        if (poll(&p, 1, (int)left) <= 0) continue;
        ssize_t r = read(fd, buf + have, sizeof buf - have);
        /* --clip: a pseudo-terminal's master reads EIO while no lordos-guest has the other end open (between two runs) */
        if (r < 0 && errno == EIO && pty_mode) { usleep(50000); continue; }
        if (r <= 0) { fprintf(stderr, "the peer went away\n"); exit(1); }
        have += (size_t)r;
        for (;;) {
            AgFrame f;
            int k = ag_frame_next(buf, have, &f);
            if (k < 0) { fprintf(stderr, "bad frame\n"); exit(1); }
            if (!k) break;
            if (f.kind == AGK_HELLO) { hello_windows = memmem(f.data, f.len, " windows", 8) != NULL; hello_clip = (ag_hello_caps(f.data, f.len) & AG_HELLO_CLIPBOARD) && !(ag_hello_caps(f.data, f.len) & AG_HELLO_CLIPX); }
            else if (f.kind == AGK_CLIP) { clip_in = 1; snprintf(clip_text, sizeof clip_text, "%.*s", (int)(f.len < 255 ? f.len : 255), (const char *)f.data); }
            else if (f.kind == LAG_WINDOWS) { if (lag_winlist_read(f.data, f.len, &wl)) { fprintf(stderr, "a window list that doesn't parse\n"); fails++; } else { have_list = 1; note_place(); } }
            else if (f.kind == LAG_APPLIST) { if (lag_applist_read(f.data, f.len, &al)) { fprintf(stderr, "an app list that doesn't parse\n"); fails++; } else have_apps = 1; }
            else if (f.kind == LAG_WINICON) { uint32_t id; uint16_t w, h; const uint8_t *px; if (lag_winicon_parse(f.data, f.len, &id, &w, &h, &px)) fails++; else icons++; }
            memmove(buf, buf + k, have - (size_t)k);
            have -= (size_t)k;
        }
    }
}

static int ready(void) { return hello_windows && have_list && have_apps; }
static int base_n;
static uint32_t new_id;
/* every place the watched window was seen at since the last move was asked, for a failure's report: a window that never
 * got there, one that got there and left, and one that came late are three different faults */
static struct { long long t; int x, y, w, h; } seen[24];
static int nseen;
static long long asked;
static void note_place(void) {
    if (!new_id || !asked) return;
    for (int i = 0; i < wl.n; i++) {
        const LagWinEntry *w = &wl.w[i];
        if (w->id != new_id) continue;
        const int k = nseen - 1;
        if (k >= 0 && seen[k].x == w->x && seen[k].y == w->y && seen[k].w == w->w && seen[k].h == w->h) return;
        if (nseen == (int)(sizeof seen / sizeof *seen)) return;
        seen[nseen].t = now_ms() - asked;
        seen[nseen].x = w->x; seen[nseen].y = w->y; seen[nseen].w = w->w; seen[nseen].h = w->h;
        nseen++;
    }
}
static int grew(void) {
    if (wl.n <= base_n) return 0;
    for (int i = 0; i < wl.n; i++) if (wl.w[i].flags & LAGW_FOCUSED) { new_id = wl.w[i].id; return 1; }
    new_id = wl.w[0].id;
    return 1;
}
static const LagWinEntry *find(uint32_t id) { for (int i = 0; i < wl.n; i++) if (wl.w[i].id == id) return &wl.w[i]; return NULL; }
static int tx, ty, tw, th;          /* where the move puts the content */
/* exact at 100 %, what the test runs at: the host draws its window over these very pixels */
static int moved(void) { const LagWinEntry *w = find(new_id); return w && w->x == tx && w->y == ty && w->w == tw && w->h == th; }
static int gone(void) { return !find(new_id); }

static void launch(const char *tok) { uint8_t b[LAG_TOKEN_MAX + 2]; size_t n = lag_launch_write(tok, b, sizeof b); send_frame(LAG_LAUNCH, b, n); }
static void act(uint32_t id, int action, int x, int y, int w, int h) {
    LagAct a = { id, action, x, y, w, h };
    uint8_t b[32];
    size_t n = lag_act_write(&a, b, sizeof b);
    send_frame(LAG_WINACT, b, n);
}

static const char *want_clip;
static int got_clip(void) { return clip_in && !strcmp(clip_text, want_clip); }
static int clip_hello(void) { return hello_clip; }
static pid_t spawn_guest(const char *bin, const char *port) {
    pid_t p = fork();
    if (!p) {
        /* never this computer's own session: no display to find (lordos-guest asks systemd for one when these are
         * missing), so its clipboard tools can't reach the real clipboard */
        setenv("DISPLAY", ":999", 1); setenv("WAYLAND_DISPLAY", "lordos-test-none", 1); setenv("XDG_CURRENT_DESKTOP", "test", 1);
        prctl(PR_SET_PDEATHSIG, SIGTERM); execl(bin, bin, "--port", port, (char *)NULL); _exit(127); }
    return p;
}

/* --clip: the host's end of the port is the pty's master; lordos-guest opens LINK (the slave) */
static int clip_test(const char *bin, const char *link) {
    int m = posix_openpt(O_RDWR | O_NOCTTY | O_CLOEXEC);
    if (m < 0 || grantpt(m) || unlockpt(m)) { perror("pty"); return 1; }
    struct termios t;
    if (tcgetattr(m, &t)) { perror("tcgetattr"); return 1; }
    cfmakeraw(&t);
    tcsetattr(m, TCSANOW, &t);
    unlink(link);
    if (symlink(ptsname(m), link)) { perror("symlink"); return 1; }
    fd = m;
    pty_mode = 1;
    static const char host_hello[] = "lord-vm 2 clipboard";
    pid_t g = spawn_guest(bin, link);
    CHECK(pump(10000, clip_hello), "lordos-guest says hello with \"clipboard\" through lord-server (its clipboard, no tool)");
    /* the helper is non-dumpable: another program of the same person can't open its descriptors (nor attach to it) */
    char pfd[64];
    snprintf(pfd, sizeof pfd, "/proc/%d/fd", (int)g);
    DIR *pd = opendir(pfd);
    CHECK(!pd && errno == EACCES, "lordos-guest is non-dumpable: its /proc fd folder is closed to its own user (%s)", pd ? "open" : strerror(errno));
    if (pd) closedir(pd);
    send_frame(AGK_HELLO, (const uint8_t *)host_hello, sizeof host_hello - 1);
    pump(1500, NULL);           /* what lord-server had first comes through: not checked */
    static const char text[] = "from the host: añadido \xe2\x9c\x93 42";
    send_frame(AGK_CLIP, (const uint8_t *)text, sizeof text - 1);
    pump(1500, NULL);
    kill(g, SIGTERM); waitpid(g, NULL, 0);
    clip_in = 0; hello_clip = 0; have = 0;
    usleep(300000);
    g = spawn_guest(bin, link);
    CHECK(pump(10000, clip_hello), "a new lordos-guest says hello again");
    send_frame(AGK_HELLO, (const uint8_t *)host_hello, sizeof host_hello - 1);
    want_clip = text;
    CHECK(pump(8000, got_clip), "lord-server kept the host's text and hands it to the next lordos-guest (\"%s\")", clip_text);
    kill(g, SIGTERM); waitpid(g, NULL, 0);
    unlink(link);
    close(m);
    fd = -1;
    return 0;
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IOLBF, 0);       /* in order with the failures (stderr), into a file too */
    if (argc == 4 && !strcmp(argv[1], "--clip")) { clip_test(argv[2], argv[3]); printf("guestwin-client --clip: %d failed\n", fails); return fails ? 1 : 0; }
    if (argc != 3) { fprintf(stderr, "usage: guestwin-client --direct|--host PATH\n"); return 2; }
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    snprintf(a.sun_path, sizeof a.sun_path, "%s", argv[2]);
    if (!strcmp(argv[1], "--direct")) {
        for (int i = 0; i < 160 && fd < 0; i++) {
            fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
            if (connect(fd, (struct sockaddr *)&a, sizeof a)) { close(fd); fd = -1; usleep(250000); }
        }
        if (fd < 0) { fprintf(stderr, "no endpoint at %s\n", argv[2]); return 1; }
    } else {
        int l = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        unlink(argv[2]);
        if (bind(l, (struct sockaddr *)&a, sizeof a) || listen(l, 1)) { perror("listen"); return 1; }
        struct pollfd p = { l, POLLIN, 0 };
        if (poll(&p, 1, 20000) <= 0 || (fd = accept(l, NULL, NULL)) < 0) { fprintf(stderr, "lordos-guest didn't connect\n"); return 1; }
        close(l);
    }
    CHECK(pump(20000, ready), "hello with \"windows\", the app list (%d apps) and the window list (%d windows)", al.n, wl.n);
    if (!ready()) return 1;
    const char *tok = lag_applist_has(&al, "calculator") ? "calculator" : NULL;
    CHECK(tok != NULL, "the launcher lists Calculator");
    if (!tok) return 1;
    base_n = wl.n;
    launch("not-listed-app");
    CHECK(!pump(1500, grew), "a token that isn't listed opens nothing");
    launch(tok);
    CHECK(pump(10000, grew), "launching a listed app opens its window (id %u, %d windows)", new_id, wl.n);
    const LagWinEntry *w = find(new_id);
    if (w) printf("  window: \"%s\" (%s) %d,%d %dx%d flags %u\n", w->title, w->app, w->x, w->y, w->w, w->h, w->flags);
    pump(500, NULL);                        /* where the desktop's own placing leaves it (a tile) */
    w = find(new_id);
    if (w) printf("  settled: %d,%d %dx%d\n", w->x, w->y, w->w, w->h);
    uint8_t on = 1;
    send_frame(LAG_APPS, &on, 1);
    pump(500, NULL);
    /* the second one puts the title bar where the desktop's own top bar was; the third only moves, its size kept */
    static const int to[2][3][4] = { { { 100, 140, 420, 300 }, { 60, 66, 420, 320 }, { 330, 90, 420, 320 } },
                                     { { 230, 210, 480, 360 }, { 40, 70, 480, 340 }, { 300, 96, 480, 340 } } };
    const int via = strcmp(argv[1], "--direct") != 0;
    for (int i = 0; i < 3; i++) {
        tx = to[via][i][0]; ty = to[via][i][1]; tw = to[via][i][2]; th = to[via][i][3];
        nseen = 0;
        asked = now_ms();
        note_place();                       /* where it was */
        act(new_id, LAGA_MOVE, tx, ty, tw, th);
        int there = pump(5000, moved);
        const long long took = now_ms() - asked;
        pump(400, NULL);                    /* and stays: the desktop's own placing would answer a moment later */
        w = find(new_id);
        CHECK(there && moved(), "a move puts the content at %d,%d %dx%d and it stays (now %d,%d %dx%d)", tx, ty, tw, th,
              w ? w->x : -1, w ? w->y : -1, w ? w->w : 0, w ? w->h : 0);
        if (there && moved()) continue;
        printf("FAIL  %s; where it was seen:", there ? "it got there and left" : w ? "it never got there" : "the window is gone");
        if (there) printf(" (there after %lld ms)", took);
        for (int k = 0; k < nseen; k++) printf(" %lld ms %d,%d %dx%d;", seen[k].t, seen[k].x, seen[k].y, seen[k].w, seen[k].h);
        printf("\n");
    }
    asked = 0;
    int before = wl.n;
    act(424242, LAGA_CLOSE, 0, 0, 0, 0);
    pump(800, NULL);
    CHECK(wl.n == before, "an action on an id that isn't listed changes nothing");
    act(new_id, LAGA_CLOSE, 0, 0, 0, 0);
    CHECK(pump(5000, gone), "close takes the window away");
    on = 0;
    send_frame(LAG_APPS, &on, 1);
    pump(300, NULL);
    if (!strcmp(argv[1], "--direct")) {
        /* a program that doesn't hold the agent port asks for the clipboard: nothing comes */
        static const char me[] = "someone 1 clipboard";
        clip_in = 0;
        send_frame(AGK_HELLO, (const uint8_t *)me, sizeof me - 1);
        /* and with another character device passed as if it were the port (SCM_RIGHTS): refused too */
        {
            uint8_t h[AG_HEAD];
            ag_frame_head(h, AGK_HELLO, 0, (uint32_t)(sizeof me - 1));
            struct iovec io[2] = { { h, AG_HEAD }, { (void *)me, sizeof me - 1 } };
            int nul = open("/dev/null", O_RDWR | O_CLOEXEC);
            union { struct cmsghdr c; char b[CMSG_SPACE(sizeof(int))]; } u;
            memset(&u, 0, sizeof u);
            struct msghdr m = { .msg_iov = io, .msg_iovlen = 2, .msg_control = u.b, .msg_controllen = sizeof u.b };
            struct cmsghdr *c = CMSG_FIRSTHDR(&m);
            c->cmsg_level = SOL_SOCKET; c->cmsg_type = SCM_RIGHTS; c->cmsg_len = CMSG_LEN(sizeof(int));
            memcpy(CMSG_DATA(c), &nul, sizeof nul);
            if (sendmsg(fd, &m, 0) < 0) perror("sendmsg");
            close(nul);
        }
        static const char t2[] = "not for you";
        send_frame(AGK_CLIP, (const uint8_t *)t2, sizeof t2 - 1);
        pump(1500, NULL);
        CHECK(!clip_in, "a peer that doesn't hold the agent port gets no clipboard (none passed, or /dev/null passed as the port)");
    }
    printf("guestwin-client: %d icons seen, %d failed\n", icons, fails);
    return fails ? 1 : 0;
}
