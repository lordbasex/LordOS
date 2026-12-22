/* wlfds_client.c — a client that tries to take lord-server's open files (src/wl/wlfds.h). Every file a client sends
 * is one of lord-server's from the moment its socket is read, and every file lord-server sends stays one of its own
 * until the client reads. This client sends, or asks for, as many as it can and never reads; meanwhile it counts
 * lord-server's open files (/proc/<pid>/fd), and at the end, still connected if lord-server let it be, a second
 * connection opens a window the way an app does: connect, a shm pool (a file sent), a keyboard (its keymap, a file
 * received and read), an xdg_toplevel with a buffer.
 *
 * Usage: wlfds-client <mode> <lord-server's pid> [count [files per connection]]
 *   park       28 files with every byte of a request that never ends: nothing ever takes them
 *   sync       28 files with every wl_display.sync, a request that takes none
 *   dmabuf     linux-dmabuf parameter sets, a plane (a file) added to each, none ever made a buffer or destroyed;
 *              lord-server is waited for every PACE of them, so that each file is in a parameter set, not on its way
 *   keymap     wl_seat.get_keyboard over and over: a keymap (a file) is sent for each, and never read
 *   feedback   zwp_linux_dmabuf_v1.get_default_feedback over and over: a format table (a file) for each, never read
 *   selection  a new selection over and over: lord-server asks each for its text with a pipe, never read
 *   pools      wl_shm pools that are kept, waited for in the same way: lord-server maps each and closes the file, so
 *              its open files stay as they were, but a process has only so many mappings
 *   burst      count wl_shm pools sent at once while lord-server is stopped (SIGSTOP, then SIGCONT: an app that went
 *              on while its compositor was stalled). Their files reach lord-server before their requests do; under
 *              the bound, that client must stay
 *   crowd      count connections that each park as many files as one client may (the third number), all kept: no
 *              single one is over its bound, together they are more than lord-server may open. Its last numbers must
 *              stay free for lord-server itself ("top": the most files it had open); the window is opened once the
 *              crowd has left, since nobody can connect while it holds the table
 *   poolcrowd  count connections that each keep as many shm pools as the third number (under one client's bound;
 *              together more than all clients may have), twice over. "held": how many were still connected at the end
 *              of each round (the same both times: nothing is left counted from the first); "maps": lord-server's
 *              mappings at the most, after each round's connections have left, and before. The window is opened in
 *              the second round with the crowd still there
 *   writers    one app copies a text and pastes it into a pipe it reads only at the end; meanwhile another app with
 *              the keyboard sets count selections it never answers and pastes count times into pipes it never reads:
 *              the first app's paste must come whole ("paste <bytes> <of>"; each app's own share, wl.c WRITERS_EACH)
 *   ctrunc     count connections, each sending 253 files with one message (more than libwayland has room for) and
 *              kept: only the 28 that fit reach lord-server, and none stays open once they have gone
 *   window     only the window
 * count: how many times at most (default: enough for 65536 files). No clock: a flood ends when the connection is
 * gone or at the count. (An alarm ends a client that hangs, which is a failure: a lord-server with no file left
 * accepts no connection and answers nothing.) The pid is the headless server tests/wlfds_headless.sh started, never a
 * session's.
 * Prints "peak <n>" (lord-server's open files over what it had), "closed <0|1>" and "window <0|1>"; exit 0 when the
 * window worked (and, for burst, the client is still connected), 1 otherwise, 77 if the server has no such protocol. */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <wayland-client.h>
#include "client/xdg-shell-client-protocol.h"
#include "inflight.h"
#include "client/linux-dmabuf-v1-client-protocol.h"

#define SIDE 64
#define HANG_S 300              /* for the flood, and again for the window: only ever reached on a failure */
#define PACE 32                 /* requests between two waits for lord-server (dmabuf, pools) */
#define PER_MSG 28              /* libwayland's own most per message; the kernel takes up to 253 */

typedef struct {
    struct wl_display *dpy;
    struct wl_compositor *comp;
    struct wl_shm *shm;
    struct wl_seat *seat;
    struct xdg_wm_base *wm;
    struct zwp_linux_dmabuf_v1 *dmabuf;
    struct wl_data_device_manager *ddm;
    int configured, keymap_ok, focused;
    /* the clipboard as offered to it (paste): the newest selection, whether it has plain text, and how many came */
    struct wl_data_offer *offer;
    int offer_text, selections;
} Conn;

static long server_pid;
static int base_files, peak_files;

static int server_files(void) {
    char p[64];
    snprintf(p, sizeof p, "/proc/%ld/fd", server_pid);
    DIR *d = opendir(p);
    if (!d) return -1;
    int n = 0;
    struct dirent *e;
    while ((e = readdir(d))) if (e->d_name[0] != '.') n++;
    closedir(d);
    return n;
}
static int server_maps(void) {
    char p[64], line[512];
    snprintf(p, sizeof p, "/proc/%ld/maps", server_pid);
    FILE *f = fopen(p, "r");
    if (!f) return -1;
    int n = 0;
    while (fgets(line, sizeof line, f)) n += strchr(line, '\n') != NULL;
    fclose(f);
    return n;
}
static void sample(void) {
    int n = server_files();
    if (n > peak_files) peak_files = n;
}

static void ping(void *d, struct xdg_wm_base *b, uint32_t serial) { (void)d; xdg_wm_base_pong(b, serial); }
static const struct xdg_wm_base_listener wm_l = { ping };
static void reg_global(void *d, struct wl_registry *r, uint32_t name, const char *iface, uint32_t ver) {
    Conn *c = d;
    if (!strcmp(iface, wl_compositor_interface.name)) c->comp = wl_registry_bind(r, name, &wl_compositor_interface, 4);
    else if (!strcmp(iface, wl_shm_interface.name)) c->shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
    else if (!strcmp(iface, wl_seat_interface.name)) c->seat = wl_registry_bind(r, name, &wl_seat_interface, ver < 5 ? ver : 5);
    else if (!strcmp(iface, wl_data_device_manager_interface.name)) c->ddm = wl_registry_bind(r, name, &wl_data_device_manager_interface, 1);
    else if (!strcmp(iface, zwp_linux_dmabuf_v1_interface.name) && ver >= 4) c->dmabuf = wl_registry_bind(r, name, &zwp_linux_dmabuf_v1_interface, 4);
    else if (!strcmp(iface, xdg_wm_base_interface.name)) {
        c->wm = wl_registry_bind(r, name, &xdg_wm_base_interface, 1);
        xdg_wm_base_add_listener(c->wm, &wm_l, NULL);
    }
}
static void reg_remove(void *d, struct wl_registry *r, uint32_t name) { (void)d; (void)r; (void)name; }
static const struct wl_registry_listener reg_l = { reg_global, reg_remove };

static int conn_open(Conn *c) {
    memset(c, 0, sizeof *c);
    c->dpy = wl_display_connect(NULL);
    if (!c->dpy) return -1;
    struct wl_registry *reg = wl_display_get_registry(c->dpy);
    wl_registry_add_listener(reg, &reg_l, c);
    if (wl_display_roundtrip(c->dpy) < 0 || !c->comp || !c->shm || !c->wm || !c->seat) { wl_display_disconnect(c->dpy); c->dpy = NULL; return -1; }
    return 0;
}

/* Everything written, nothing read. -1 once the connection is gone. */
static int flush_only(struct wl_display *d) {
    for (;;) {
        if (wl_display_flush(d) >= 0) return 0;
        if (errno != EAGAIN) return -1;
        struct pollfd p = { wl_display_get_fd(d), POLLOUT, 0 };
        if (poll(&p, 1, -1) < 0 && errno != EINTR) return -1;
        if (p.revents & (POLLERR | POLLHUP)) return -1;
    }
}

/* ---- the window an app opens ---- */

static void kb_keymap(void *d, struct wl_keyboard *k, uint32_t format, int32_t fd, uint32_t size) {
    (void)k; (void)format;
    Conn *c = d;
    struct stat st;
    c->keymap_ok = fd >= 0 && size > 0 && !fstat(fd, &st) && (uint64_t)st.st_size >= size;
    if (c->keymap_ok) {
        char *m = mmap(NULL, size, PROT_READ, MAP_PRIVATE, fd, 0);
        c->keymap_ok = m != MAP_FAILED && !memchr(m, 0, size - 1) && strstr(m, "xkb_keymap");
        if (m != MAP_FAILED) munmap(m, size);
    }
    if (fd >= 0) close(fd);
}
static void kb_enter(void *d, struct wl_keyboard *k, uint32_t serial, struct wl_surface *s, struct wl_array *keys) { (void)k; (void)serial; (void)s; (void)keys; ((Conn *)d)->focused = 1; }
static void kb_leave(void *d, struct wl_keyboard *k, uint32_t serial, struct wl_surface *s) { (void)k; (void)serial; (void)s; ((Conn *)d)->focused = 0; }
static void kb_key(void *d, struct wl_keyboard *k, uint32_t serial, uint32_t t, uint32_t key, uint32_t st) { (void)d; (void)k; (void)serial; (void)t; (void)key; (void)st; }
static void kb_mods(void *d, struct wl_keyboard *k, uint32_t serial, uint32_t a, uint32_t b, uint32_t c, uint32_t g) { (void)d; (void)k; (void)serial; (void)a; (void)b; (void)c; (void)g; }
static void kb_repeat(void *d, struct wl_keyboard *k, int32_t rate, int32_t delay) { (void)d; (void)k; (void)rate; (void)delay; }
static const struct wl_keyboard_listener kb_l = { kb_keymap, kb_enter, kb_leave, kb_key, kb_mods, kb_repeat };
static void xs_configure(void *d, struct xdg_surface *xs, uint32_t serial) { Conn *c = d; xdg_surface_ack_configure(xs, serial); c->configured = 1; }
static const struct xdg_surface_listener xs_l = { xs_configure };
static void top_configure(void *d, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *st) { (void)d; (void)t; (void)w; (void)h; (void)st; }
static void top_close(void *d, struct xdg_toplevel *t) { (void)d; (void)t; }
static const struct xdg_toplevel_listener top_l = { .configure = top_configure, .close = top_close };

/* on c (open): a keyboard, a toplevel with a buffer. 1 when it is shown and the keymap came. */
static int map_window(Conn *cp) {
#define c (*cp)
    int ok = 0, fd = memfd_create("wlfds-window", MFD_CLOEXEC);
    size_t size = SIDE * SIDE * 4;
    if (fd < 0 || ftruncate(fd, (off_t)size)) { printf("window: no memory file\n"); goto out; }
    struct wl_keyboard *kb = wl_seat_get_keyboard(c.seat);
    wl_keyboard_add_listener(kb, &kb_l, &c);
    struct wl_shm_pool *pool = wl_shm_create_pool(c.shm, fd, (int32_t)size);
    struct wl_buffer *buf = wl_shm_pool_create_buffer(pool, 0, SIDE, SIDE, SIDE * 4, WL_SHM_FORMAT_XRGB8888);
    struct wl_surface *surf = wl_compositor_create_surface(c.comp);
    struct xdg_surface *xs = xdg_wm_base_get_xdg_surface(c.wm, surf);
    xdg_surface_add_listener(xs, &xs_l, &c);
    struct xdg_toplevel *top = xdg_surface_get_toplevel(xs);
    xdg_toplevel_add_listener(top, &top_l, NULL);
    xdg_toplevel_set_title(top, "wlfds");
    wl_surface_commit(surf);
    for (int i = 0; i < 50 && !c.configured; i++) if (wl_display_roundtrip(c.dpy) < 0) break;
    if (!c.configured) { printf("window: never configured (%s)\n", strerror(wl_display_get_error(c.dpy))); goto out; }
    wl_surface_attach(surf, buf, 0, 0);
    wl_surface_damage(surf, 0, 0, SIDE, SIDE);
    wl_surface_commit(surf);
    if (wl_display_roundtrip(c.dpy) < 0 || wl_display_roundtrip(c.dpy) < 0) { printf("window: closed after its buffer (%s)\n", strerror(wl_display_get_error(c.dpy))); goto out; }
    if (!c.keymap_ok) { printf("window: no keymap arrived\n"); goto out; }
    ok = 1;
out:
    if (fd >= 0) close(fd);
    return ok;
#undef c
}
static int window(void) {
    Conn c;
    if (conn_open(&c)) { printf("window: no connection (%s)\n", strerror(errno)); return 0; }
    int ok = map_window(&c);
    wl_display_disconnect(c.dpy);
    return ok;
}

/* ---- the floods ---- */

/* The socket itself: libwayland-client sends a file only as a request's argument. */
static int raw_connect(void) {
    const char *dir = getenv("XDG_RUNTIME_DIR"), *name = getenv("WAYLAND_DISPLAY");
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    if (!dir || !name || snprintf(a.sun_path, sizeof a.sun_path, "%s/%s", dir, name) >= (int)sizeof a.sun_path) return -1;
    int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (s >= 0 && connect(s, (struct sockaddr *)&a, sizeof a)) { close(s); s = -1; }
    return s;
}
static int raw_send(int s, const void *data, size_t len, int file, int files) {
    char cbuf[CMSG_SPACE(sizeof(int) * PER_MSG)];
    struct iovec io = { (void *)(uintptr_t)data, len };
    struct msghdr h = { .msg_iov = &io, .msg_iovlen = 1 };
    if (files) {
        memset(cbuf, 0, sizeof cbuf);
        h.msg_control = cbuf;
        h.msg_controllen = CMSG_SPACE(sizeof(int) * (size_t)files);
        struct cmsghdr *cm = CMSG_FIRSTHDR(&h);
        cm->cmsg_level = SOL_SOCKET;
        cm->cmsg_type = SCM_RIGHTS;
        cm->cmsg_len = CMSG_LEN(sizeof(int) * (size_t)files);
        for (int i = 0; i < files; i++) memcpy(CMSG_DATA(cm) + (size_t)i * sizeof file, &file, sizeof file);
    }
    for (;;) {
        ssize_t n = sendmsg(s, &h, MSG_NOSIGNAL);
        if (n >= 0) return 0;
        if (errno != EINTR) return -1;
    }
}
/* park: the header of a wl_display request 65528 bytes long, then its bytes one at a time, 28 files with each.
 * sync: whole wl_display.sync requests (their new ids only have to go up), 28 files with each. */
static int flood_raw(int whole, int count, int *closed) {
    int s = raw_connect(), file = open("/dev/null", O_RDONLY | O_CLOEXEC);
    if (s < 0 || file < 0) { if (s >= 0) close(s); if (file >= 0) close(file); return -1; }
    uint32_t head[2] = { 1, (65528u << 16) | 0 };
    if (!whole && raw_send(s, head, sizeof head, -1, 0)) *closed = 1;
    if (!whole && count > 65000) count = 65000;
    for (int i = 0; i < count && !*closed; i++) {
        uint32_t req[3] = { 1, (12u << 16) | 0, (uint32_t)(2 + i) };
        if (whole ? raw_send(s, req, sizeof req, file, PER_MSG) : raw_send(s, "", 1, file, PER_MSG)) *closed = 1;
        if (i % 8 == 7) sample();
    }
    close(file);
    return s;
}

static void src_target(void *d, struct wl_data_source *s, const char *m) { (void)d; (void)s; (void)m; }
static void src_send(void *d, struct wl_data_source *s, const char *m, int32_t fd) { (void)d; (void)s; (void)m; close(fd); }
static void src_cancelled(void *d, struct wl_data_source *s) { (void)d; (void)s; }
static const struct wl_data_source_listener src_l = { .target = src_target, .send = src_send, .cancelled = src_cancelled };

static int flood_objects(Conn *c, const char *mode, int count, int *closed) {
    int file = memfd_create("wlfds", MFD_CLOEXEC);
    if (file < 0 || ftruncate(file, 4096)) return -1;
    struct wl_data_device *dev = NULL;
    if (!strcmp(mode, "selection")) {
        if (!c->ddm) return 77;
        dev = wl_data_device_manager_get_data_device(c->ddm, c->seat);
    }
    if ((!strcmp(mode, "dmabuf") || !strcmp(mode, "feedback")) && !c->dmabuf) return 77;
    int burst = !strcmp(mode, "burst"), paced = !strcmp(mode, "dmabuf") || !strcmp(mode, "pools");
    if (burst && kill((pid_t)server_pid, SIGSTOP)) return -1;
    for (int i = 0; i < count && !*closed; i++) {
        if (!strcmp(mode, "dmabuf")) {
            struct zwp_linux_buffer_params_v1 *p = zwp_linux_dmabuf_v1_create_params(c->dmabuf);
            zwp_linux_buffer_params_v1_add(p, file, 0, 0, SIDE * 4, 0, 0);
        } else if (!strcmp(mode, "keymap")) {
            wl_seat_get_keyboard(c->seat);
        } else if (!strcmp(mode, "feedback")) {
            zwp_linux_dmabuf_v1_get_default_feedback(c->dmabuf);
        } else if (!strcmp(mode, "selection")) {
            struct wl_data_source *s = wl_data_device_manager_create_data_source(c->ddm);
            if (i % 2) { wl_data_source_offer(s, "text/plain"); wl_data_source_offer(s, "text/uri-list"); }
            wl_data_source_add_listener(s, &src_l, NULL);
            wl_data_source_offer(s, "text/plain;charset=utf-8");
            wl_data_source_offer(s, "text/html");
            wl_data_device_set_selection(dev, s, 0);
        } else {
            /* every other pool is let go of at once, with a buffer made from it: that one stays mapped too */
            struct wl_shm_pool *p = wl_shm_create_pool(c->shm, file, 4096);
            if (!burst && i % 2) { wl_shm_pool_create_buffer(p, 0, 1, 1, 4, WL_SHM_FORMAT_XRGB8888); wl_shm_pool_destroy(p); }
        }
        if (burst) continue;
        /* the two that ask for nothing back wait for lord-server now and then, as an app does: the files of requests
         * it has not come to yet count against the client like any others */
        if (paced && i % PACE == PACE - 1) { if (wl_display_roundtrip(c->dpy) < 0) *closed = 1; }
        else if (flush_only(c->dpy)) *closed = 1;
        if (i % 8 == 7) sample();
    }
    if (burst) {
        /* as much as the socket takes with lord-server stopped; the rest once it runs again */
        if (wl_display_flush(c->dpy) < 0 && errno != EAGAIN) *closed = 1;
        kill((pid_t)server_pid, SIGCONT);
        if (!*closed && flush_only(c->dpy)) *closed = 1;
    }
    close(file);
    return 0;
}

/* ---- paste: an app's paste is not cut short by another app that floods ---- */

static void offer_mime(void *d, struct wl_data_offer *o, const char *m) {
    Conn *c = d;
    if (o == c->offer && !strcmp(m, "text/plain;charset=utf-8")) c->offer_text = 1;
}
static const struct wl_data_offer_listener offer_l = { .offer = offer_mime };
static void dd_offer(void *d, struct wl_data_device *dev, struct wl_data_offer *o) {
    (void)dev;
    Conn *c = d;
    if (c->offer) wl_data_offer_destroy(c->offer);
    c->offer = o;
    c->offer_text = 0;
    wl_data_offer_add_listener(o, &offer_l, c);
}
static void dd_enter(void *d, struct wl_data_device *dev, uint32_t serial, struct wl_surface *s, wl_fixed_t x, wl_fixed_t y, struct wl_data_offer *o) { (void)d; (void)dev; (void)serial; (void)s; (void)x; (void)y; (void)o; }
static void dd_leave(void *d, struct wl_data_device *dev) { (void)d; (void)dev; }
static void dd_motion(void *d, struct wl_data_device *dev, uint32_t t, wl_fixed_t x, wl_fixed_t y) { (void)d; (void)dev; (void)t; (void)x; (void)y; }
static void dd_drop(void *d, struct wl_data_device *dev) { (void)d; (void)dev; }
static void dd_selection(void *d, struct wl_data_device *dev, struct wl_data_offer *o) {
    (void)dev;
    Conn *c = d;
    if (!o && c->offer) { wl_data_offer_destroy(c->offer); c->offer = NULL; c->offer_text = 0; }
    c->selections++;
}
static const struct wl_data_device_listener dd_l = { dd_offer, dd_enter, dd_leave, dd_motion, dd_drop, dd_selection };

#define PASTE_LEN 16384
static char paste_text[PASTE_LEN];
/* the text the pasting app copies: written whole when lord-server asks (a pipe holds 64 KiB) */
static void psrc_send(void *d, struct wl_data_source *s, const char *m, int32_t fd) {
    (void)d; (void)s; (void)m;
    size_t off = 0;
    while (off < PASTE_LEN) { ssize_t n = write(fd, paste_text + off, PASTE_LEN - off); if (n <= 0) break; off += (size_t)n; }
    close(fd);
}
static const struct wl_data_source_listener psrc_l = { .target = src_target, .send = psrc_send, .cancelled = src_cancelled };
/* the flooder's selections: asked for, never answered, the pipe kept open (lord-server's read waits for good) */
static int held_fds[512], nheld;
static void hsrc_send(void *d, struct wl_data_source *s, const char *m, int32_t fd) {
    (void)d; (void)s; (void)m;
    if (nheld < (int)(sizeof held_fds / sizeof *held_fds)) held_fds[nheld++] = fd;
    else close(fd);
}
static const struct wl_data_source_listener hsrc_l = { .target = src_target, .send = hsrc_send, .cancelled = src_cancelled };

/* until c has the keyboard and a selection with plain text newer than the count seen */
static int wait_for(Conn *c, int focus, int after) {
    for (int i = 0; i < 100; i++) {
        if ((!focus || c->focused) && (after < 0 || (c->selections > after && c->offer && c->offer_text))) return 1;
        if (wl_display_roundtrip(c->dpy) < 0) return 0;
    }
    return 0;
}
/* a pipe that holds 4096 bytes: what lord-server writes into it waits there until it is read */
static int small_pipe(int p[2]) {
    if (pipe2(p, O_CLOEXEC)) return -1;
    fcntl(p[1], F_SETPIPE_SZ, 4096);
    return 0;
}

/* B copies PASTE_LEN bytes, LordOS's clipboard takes them, and B pastes them back into a pipe it does not read yet
 * (lord-server's write to it waits). Then A, a child process (one app's share is its process's), takes the keyboard
 * and floods: count selections it never answers (reads
 * that wait) and count pastes into pipes it never reads (writes that wait). Then B reads its paste: every byte must be
 * there. Prints "focus <0|1>" (each got the keyboard), "paste <bytes> <of>", "peak", and the window line. */
static int paste_flood(int count) {
    for (int i = 0; i < PASTE_LEN; i++) paste_text[i] = (char)('a' + i % 26);
    Conn b, a;
    if (conn_open(&b) || !b.ddm) { printf("no connection, or no data device manager\n"); return 77; }
    if (!map_window(&b) || !wait_for(&b, 1, -1)) { printf("focus 0\n"); return 1; }
    struct wl_data_device *bdev = wl_data_device_manager_get_data_device(b.ddm, b.seat);
    wl_data_device_add_listener(bdev, &dd_l, &b);
    struct wl_data_source *src = wl_data_device_manager_create_data_source(b.ddm);
    wl_data_source_add_listener(src, &psrc_l, NULL);
    wl_data_source_offer(src, "text/plain;charset=utf-8");
    wl_data_device_set_selection(bdev, src, 0);
    for (int i = 0; i < 6; i++) wl_display_roundtrip(b.dpy);      /* asked, answered, read */
    int seen = b.selections;
    wl_data_device_set_selection(bdev, NULL, 0);                   /* LordOS's clipboard is offered now: B's text */
    if (!wait_for(&b, 0, seen)) { printf("paste: no clipboard offered back\n"); return 1; }
    int bp[2];
    if (small_pipe(bp)) return 1;
    wl_data_offer_receive(b.offer, "text/plain;charset=utf-8", bp[1]);
    close(bp[1]);
    wl_display_roundtrip(b.dpy);
    sample();
    /* A, another process (an app's share is per process: fifo_key), floods while B's paste waits */
    int st[2], go[2];
    if (pipe2(st, O_CLOEXEC) || pipe2(go, O_CLOEXEC)) return 1;
    pid_t kid = fork();
    if (kid < 0) return 1;
    if (kid == 0) {
        close(st[0]);
        close(go[1]);
        char r = 'F';
        if (!conn_open(&a) && map_window(&a) && wait_for(&a, 1, -1)) {
            struct wl_data_device *adev = wl_data_device_manager_get_data_device(a.ddm, a.seat);
            wl_data_device_add_listener(adev, &dd_l, &a);
            for (int i = 0; i < count; i++) {
                struct wl_data_source *s = wl_data_device_manager_create_data_source(a.ddm);
                wl_data_source_add_listener(s, &hsrc_l, NULL);
                wl_data_source_offer(s, "text/plain;charset=utf-8");
                wl_data_device_set_selection(adev, s, 0);
                if (wl_display_roundtrip(a.dpy) < 0) break;
            }
            int seen2 = a.selections;
            wl_data_device_set_selection(adev, NULL, 0);
            r = 'O';
            if (!wait_for(&a, 0, seen2)) r = 'N';
            for (int i = 0; r == 'O' && i < count; i++) {
                int p[2];
                if (small_pipe(p)) break;
                wl_data_offer_receive(a.offer, "text/plain;charset=utf-8", p[1]);
                close(p[1]);                    /* the read end stays open, never read, until this process ends */
                if (wl_display_roundtrip(a.dpy) < 0) break;
            }
        }
        if (write(st[1], &r, 1) != 1) _exit(1);
        char x;
        while (read(go[0], &x, 1) > 0) {}       /* connected, its pipes open, until B is done */
        _exit(0);
    }
    close(st[1]);
    close(go[0]);
    char r = 0;
    for (;;) {
        struct pollfd pf = { st[0], POLLIN, 0 };
        int k = poll(&pf, 1, 200);
        sample();
        if (k > 0) { if (read(st[0], &r, 1) != 1) r = 0; break; }
        if (k < 0 && errno != EINTR) break;
    }
    close(st[0]);
    if (r != 'O') {
        printf(r == 'F' ? "focus 0\n" : r == 'N' ? "paste: A got no clipboard offer\n" : "paste: A ended\n");
        close(go[1]);
        waitpid(kid, NULL, 0);
        return 1;
    }
    sample();
    /* B reads its paste now */
    char buf[4096];
    size_t got = 0;
    int same = 1;
    for (;;) {
        struct pollfd pf = { bp[0], POLLIN, 0 };
        if (poll(&pf, 1, 5000) <= 0) break;
        ssize_t n = read(bp[0], buf, sizeof buf);
        if (n <= 0) break;
        for (ssize_t k = 0; k < n; k++) if (got + (size_t)k >= PASTE_LEN || buf[k] != paste_text[got + (size_t)k]) same = 0;
        got += (size_t)n;
    }
    close(bp[0]);
    printf("focus 1\npaste %zu %d%s\n", got, PASTE_LEN, same ? "" : " (not the text copied)");
    int w = window();
    sample();
    printf("peak %d\nclosed 0\nwindow %d\n", peak_files - base_files, w);
    close(go[1]);
    waitpid(kid, NULL, 0);
    wl_display_disconnect(b.dpy);
    return w && got == PASTE_LEN && same ? 0 : 1;
}

/* ---- ctrunc: more files in one message than libwayland has room for ---- */

/* count connections, each sending one wl_display.sync with SCM_MAX_FD (253) files and kept open: the kernel puts the
 * 28 that fit in libwayland's control buffer, closes the rest and says MSG_CTRUNC (libwayland does not look; the
 * request is answered and the 28 wait with the connection, counted by wlfds.c). None of the 225 others may reach
 * lord-server, and once the connections close none of the 28 stays open. Prints "answered <n>" (of count), "peak",
 * "after" (lord-server's files over what it had, all connections gone) and "closed <n>" (connections lord-server ended). */
static int ctrunc_flood(int count) {
    int file = open("/dev/null", O_RDONLY | O_CLOEXEC), answered = 0, ended = 0;
    int *conn = calloc((size_t)(count > 0 ? count : 1), sizeof *conn);
    if (file < 0 || !conn) return 1;
    enum { N = 253 };
    char cbuf[CMSG_SPACE(sizeof(int) * N)];
    for (int i = 0; i < count; i++) {
        int s = conn[i] = raw_connect();
        if (s < 0) { printf("no connection\n"); return 1; }
        uint32_t req[3] = { 1, (12u << 16) | 0, 2 };
        struct iovec io = { req, sizeof req };
        struct msghdr h = { .msg_iov = &io, .msg_iovlen = 1, .msg_control = cbuf, .msg_controllen = sizeof cbuf };
        memset(cbuf, 0, sizeof cbuf);
        struct cmsghdr *cm = CMSG_FIRSTHDR(&h);
        cm->cmsg_level = SOL_SOCKET;
        cm->cmsg_type = SCM_RIGHTS;
        cm->cmsg_len = CMSG_LEN(sizeof(int) * N);
        for (int k = 0; k < N; k++) memcpy(CMSG_DATA(cm) + (size_t)k * sizeof file, &file, sizeof file);
        if (sendmsg(s, &h, MSG_NOSIGNAL) < 0) { ended++; continue; }
        /* the answer to the sync (wl_callback.done and wl_display.delete_id), or the end of the connection */
        struct pollfd p = { s, POLLIN, 0 };
        if (poll(&p, 1, 30000) > 0) {
            char b[256];
            ssize_t n = (p.revents & POLLIN) ? read(s, b, sizeof b) : 0;
            if (n > 0) answered++;
            else ended++;
        }
        sample();
    }
    close(file);
    for (int i = 0; i < count; i++) if (conn[i] >= 0) close(conn[i]);
    free(conn);
    /* lord-server has seen them all go once it answers a connection made after */
    Conn ask;
    if (conn_open(&ask) || wl_display_roundtrip(ask.dpy) < 0 || wl_display_roundtrip(ask.dpy) < 0) { printf("lord-server stopped answering\n"); return 1; }
    int after = server_files() - base_files;
    wl_display_disconnect(ask.dpy);
    printf("ctrunc: %d connections of %d files each\nanswered %d\nafter %d\n", count, N, answered, after);
    int w = window();
    sample();
    printf("peak %d\nclosed %d\nwindow %d\n", peak_files - base_files, ended, w);
    return !w;
}

int main(int argc, char **argv) {
    inflight_raise();
    if (argc < 2) { fprintf(stderr, "usage: wlfds-client <mode> <lord-server's pid> [count]\n"); return 2; }
    const char *mode = argv[1];
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (!strcmp(mode, "window")) { alarm(HANG_S); int w = window(); printf("window %d\n", w); return !w; }
    if (argc < 3 || (server_pid = atol(argv[2])) <= 1) { fprintf(stderr, "wlfds-client: lord-server's pid\n"); return 2; }
    int count = argc > 3 ? atoi(argv[3]) : 0;
    alarm(HANG_S);
    base_files = peak_files = server_files();
    if (base_files < 0) { printf("lord-server's open files can't be counted (/proc/%ld/fd)\n", server_pid); return 77; }
    int closed = 0, raw = -1, burst = !strcmp(mode, "burst"), pools = burst || !strcmp(mode, "pools");
    Conn c = { 0 };
    if (!strcmp(mode, "poolcrowd")) {
        int each = argc > 4 ? atoi(argv[4]) : 1, held[2] = { 0, 0 }, after[2] = { 0, 0 }, most = 0, w = 0;
        int base = server_maps(), file = memfd_create("wlfds", MFD_CLOEXEC);
        Conn *cs = calloc((size_t)(count > 0 ? count : 1), sizeof *cs), ask;
        if (base < 0) { printf("lord-server's mappings can't be counted\n"); return 77; }
        if (!cs || file < 0 || ftruncate(file, 4096) || conn_open(&ask)) { printf("no connection\n"); return 1; }
        for (int round = 0; round < 2; round++) {
            for (int i = 0; i < count; i++) {
                if (conn_open(&cs[i])) continue;
                for (int k = 0; k < each; k++) {
                    wl_shm_create_pool(cs[i].shm, file, 4096);
                    if (k % PACE == PACE - 1 && wl_display_roundtrip(cs[i].dpy) < 0) break;
                }
                wl_display_roundtrip(cs[i].dpy);
                int n = server_maps();
                if (n > most) most = n;
                alarm(HANG_S);
            }
            /* an app opens a window with the crowd still there */
            if (round) w = window();
            for (int i = 0; i < count; i++) {
                if (!cs[i].dpy) continue;
                held[round] += wl_display_roundtrip(cs[i].dpy) >= 0;
                wl_display_disconnect(cs[i].dpy);
                cs[i].dpy = NULL;
            }
            if (wl_display_roundtrip(ask.dpy) < 0 || wl_display_roundtrip(ask.dpy) < 0) { printf("lord-server stopped answering\n"); return 1; }
            after[round] = server_maps();
        }
        printf("held %d %d\nmaps %d %d %d %d\nwindow %d\n", held[0], held[1], most - base, after[0] - base, after[1] - base, base, w);
        return !w;
    }
    if (!strcmp(mode, "writers")) return paste_flood(count > 0 ? count : 40);
    if (!strcmp(mode, "ctrunc")) return ctrunc_flood(count > 0 ? count : 32);
    if (!strcmp(mode, "crowd")) {
        /* a connection that lord-server refuses or closes is what should happen once the table is nearly full */
        int each = argc > 4 ? atoi(argv[4]) / PER_MSG : 1, made = 0, shut = 0;
        int *conn = calloc((size_t)(count > 0 ? count : 1), sizeof *conn);
        /* one more connection, made first, that only asks lord-server for an answer: what was sent before the question
         * has been read by the time the answer is here (twice: lord-server takes its sockets a batch at a time) */
        Conn ask;
        if (!conn || conn_open(&ask)) { printf("no connection\n"); return 1; }
        for (int i = 0; i < count; i++) {
            int gone = 0;
            conn[i] = flood_raw(0, each, &gone);
            made += conn[i] >= 0;
            if (wl_display_roundtrip(ask.dpy) < 0 || wl_display_roundtrip(ask.dpy) < 0) { printf("lord-server stopped answering\n"); return 1; }
            sample();
            if (conn[i] >= 0 && !gone) {
                struct pollfd p = { conn[i], POLLIN, 0 };
                gone = poll(&p, 1, 0) > 0 && (p.revents & (POLLHUP | POLLERR));
            }
            shut += conn[i] < 0 || gone;
        }
        wl_display_disconnect(ask.dpy);
        printf("crowd: %d connections of %d files, %d refused or closed\n", made, each * PER_MSG, shut);
        printf("top %d\n", peak_files);
        for (int i = 0; i < count; i++) if (conn[i] >= 0) close(conn[i]);
        free(conn);
        alarm(HANG_S);
        int w = window();
        printf("window %d\n", w);
        return !w;
    }
    if (!strcmp(mode, "park") || !strcmp(mode, "sync")) {
        raw = flood_raw(mode[0] == 's', count > 0 ? count : 70000 / PER_MSG, &closed);
        if (raw < 0) { printf("no connection\n"); return 1; }
    } else if (!strcmp(mode, "dmabuf") || !strcmp(mode, "keymap") || !strcmp(mode, "feedback") || !strcmp(mode, "selection") || pools) {
        if (conn_open(&c)) { printf("no connection\n"); return 1; }
        int r = flood_objects(&c, mode, count > 0 ? count : 70000, &closed);
        if (r) return r < 0 ? 1 : r;
    } else { fprintf(stderr, "wlfds-client: unknown mode %s\n", mode); return 2; }
    sample();
    printf("flood over: peak %d, closed %d\n", peak_files - base_files, closed);
    alarm(HANG_S);
    /* an app opens a window now, with the flooding client still connected if lord-server has not closed it */
    int w = window();
    sample();
    int alive = 1;
    if (pools) alive = !closed && wl_display_roundtrip(c.dpy) >= 0;
    else if (!closed && raw >= 0) {
        /* closed without our noticing in a write? One more byte tells. */
        struct pollfd p = { raw, POLLIN, 0 };
        closed = poll(&p, 1, 0) > 0 && (p.revents & (POLLHUP | POLLERR));
    } else if (!closed) closed = flush_only(c.dpy) < 0 || wl_display_roundtrip(c.dpy) < 0;
    printf("peak %d\nclosed %d\nwindow %d\n", peak_files - base_files, pools ? !alive : closed, w);
    if (raw >= 0) close(raw);
    if (c.dpy) wl_display_disconnect(c.dpy);
    return w && (alive || !burst) ? 0 : 1;
}
