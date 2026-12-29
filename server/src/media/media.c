/* media.c — the lord-media helpers from lord-server (see media.h and docs/MEDIA.md).
 *
 * Rules:
 *   - lord-media is launched only from here, with the fixed path <lord-server folder>/lord-media,
 *     no arguments and a minimal environment. The binary has to be owned by the user or by root and not
 *     writable by others.
 *   - It never receives a path: lord-server validates each path (home folder or the user's
 *     mounts, like lord.fs), opens the file and passes it the fd. Outputs are created as
 *     temporaries next to the destination and renamed when they finish well, without overwriting anything.
 *   - The socket is a non-blocking SOCK_SEQPACKET: lord-server never waits for the helper. If the
 *     helper crashes or hangs, it's killed and only that window finds out ("closed" event).
 *   - The shared memory the helper sends has to come sealed against shrinking
 *     (F_SEAL_SHRINK): otherwise, a compromised helper could bring down lord-server with
 *     SIGBUS by truncating it. */
#include "../safe/safelist.h"
#include "media_int.h"
#include "../sec/capgate.h"
#include "hwdec.h"
#include "svgicon.h"
#include "droidicon.h"
#include "../fsops.h"
#include "../fsasync.h"
#include "../pkg/crypto.h"
#include "../ui/ui.h"
#include "../gpu/gpu.h"
#include "../ui/js_sys.h"
#include "../errcode.h"
#include "../sec/json.h"
#include "streamurl.h"
#include "mstudio.h"
#include "mdroidcam.h"
#include "droidcamhub.h"
#include "../stt/dictate.h"
#include "../vm/vmpixel.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/videodev2.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <math.h>
#include <time.h>
#include <unistd.h>

static MediaSrc srcs[MEDIA_MAX_SRC];
static int next_id = 1;
static char payload[MP_PAYLOAD_MAX + 1];

static double now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

const char *media_home(void) {
    const char *h = getenv("HOME");
    return h ? h : "/";
}

/* ---- events for JS ---- */

typedef struct { int id; char type[16]; char *json; } Ev;
static Ev *evq;
static int nev, evcap;

void media_json_str(char *out, size_t n, const char *s) {
    size_t o = 0;
    if (n < 3) { if (n) out[0] = 0; return; }
    out[o++] = '"';
    for (; s && *s && o + 8 < n; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') { out[o++] = '\\'; out[o++] = (char)c; }
        else if (c == '\n') { out[o++] = '\\'; out[o++] = 'n'; }
        else if (c < 0x20) o += (size_t)snprintf(out + o, n - o, "\\u%04x", c);
        else out[o++] = (char)c;
    }
    out[o++] = '"';
    out[o] = 0;
}

void media_event(int id, const char *type, const char *fmt, ...) {
    if (nev >= 2048) return;                         /* JS isn't listening: they're lost (doesn't grow without bound) */
    if (nev == evcap) {
        int cap = evcap ? evcap * 2 : 64;
        Ev *q = realloc(evq, (size_t)cap * sizeof *q);
        if (!q) return;
        evq = q;
        evcap = cap;
    }
    va_list ap;
    va_start(ap, fmt);
    char *j = NULL;
    if (vasprintf(&j, fmt, ap) < 0) j = NULL;
    va_end(ap);
    if (!j) return;
    Ev *e = &evq[nev++];
    e->id = id;
    snprintf(e->type, sizeof e->type, "%s", type);
    e->json = j;
}

void media_events(MediaEventFn fn) {
    /* fn can generate more events (JS calls lord.media): they're processed in the next round */
    int n = nev;
    Ev *q = evq;
    evq = NULL;
    nev = evcap = 0;
    for (int i = 0; i < n; i++) { if (fn) fn(q[i].id, q[i].type, q[i].json); free(q[i].json); }
    free(q);
}

/* ---- launching the helper ---- */

static int helper_path_of(const char *bin, char *out, size_t n) {
    char self[PATH_MAX];
    ssize_t l = readlink("/proc/self/exe", self, sizeof self - 1);
    if (l <= 0) return -1;
    self[l] = 0;
    char *slash = strrchr(self, '/');
    if (!slash) return -1;
    *slash = 0;
    if ((size_t)snprintf(out, n, "%.*s/%s", (int)(n > 24 ? n - 24 : 0), self, bin) >= n) return -1;
    struct stat st;
    if (stat(out, &st) || !S_ISREG(st.st_mode) || !(st.st_mode & S_IXUSR)) return -1;
    /* owned by the user or by root, and nobody else can change it */
    if ((st.st_uid != 0 && st.st_uid != getuid()) || (st.st_mode & (S_IWGRP | S_IWOTH))) {
        fprintf(stderr, "media: %s is not trusted (owner or permissions)\n", out);
        return -1;
    }
    return 0;
}

static int spawn_bin(const char *bin, const char *path, int kind, const char *params, const int *fds, int nfds, pid_t *pid);
int media_spawn(int kind, const char *params, const int *fds, int nfds, pid_t *pid) {
    static char path[PATH_MAX];
    static int checked;
    if (!checked) { checked = helper_path_of("lord-media", path, sizeof path) ? -1 : 1; if (checked < 0) fprintf(stderr, "media: lord-media is missing (no video, music or camera)\n"); }
    if (checked < 0) return -1;
    return spawn_bin("lord-media", path, kind, params, fds, nfds, pid);
}
/* lord-stream: only for MK_PLAY with an address and MK_M3U (it refuses the rest itself) */
int media_spawn_stream(int kind, const char *params, const int *fds, int nfds, pid_t *pid) {
    static char path[PATH_MAX];
    static int checked;
    if (kind != MK_PLAY && kind != MK_M3U) return -1;
    if (!checked) { checked = helper_path_of("lord-stream", path, sizeof path) ? -1 : 1; if (checked < 0) fprintf(stderr, "media: lord-stream is missing (no cameras or IPTV)\n"); }
    if (checked < 0) return -1;
    return spawn_bin("lord-stream", path, kind, params, fds, nfds, pid);
}
/* lord-studio (LordOS Studio, mstudio.c): the camera job only */
int media_spawn_studio(const char *params, const int *fds, int nfds, pid_t *pid) {
    static char path[PATH_MAX];
    static int checked;
    if (!checked) { checked = helper_path_of("lord-studio", path, sizeof path) ? -1 : 1; if (checked < 0) fprintf(stderr, "media: lord-studio is missing (no LordOS Studio)\n"); }
    if (checked < 0) return -1;
    return spawn_bin("lord-studio", path, MK_CAMERA, params, fds, nfds, pid);
}
int media_has_studio(void) {
    char path[PATH_MAX];
    return helper_path_of("lord-studio", path, sizeof path) == 0;
}
static int spawn_bin(const char *bin, const char *path, int kind, const char *params, const int *fds, int nfds, pid_t *pid) {
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv)) return -1;
    /* roomy buffers: messages are small, but frame notifications must not get stuck */
    int sz = 1 << 18;
    setsockopt(sv[0], SOL_SOCKET, SO_SNDBUF, &sz, sizeof sz);
    setsockopt(sv[0], SOL_SOCKET, SO_RCVBUF, &sz, sizeof sz);
    pid_t p = fork();
    if (p < 0) { close(sv[0]); close(sv[1]); return -1; }
    if (p == 0) {
        sigset_t all;
        sigemptyset(&all);
        sigprocmask(SIG_SETMASK, &all, NULL);        /* lord-server blocks SIGTERM/SIGINT (signalfd) */
        for (int sig = 1; sig < 32; sig++) if (sig != SIGKILL && sig != SIGSTOP) signal(sig, SIG_DFL);
        if (dup2(sv[1], 3) < 0) _exit(127);
#ifdef SYS_close_range
        syscall(SYS_close_range, 4U, ~0U, 0);
#endif
        char *const argv[] = { (char *)bin, NULL };
        static char lang[64], dbg[32], va[96];
        char *env[5];
        int ne = 0;
        snprintf(lang, sizeof lang, "LANG=C.UTF-8");
        env[ne++] = lang;
        if (getenv("LORD_MEDIA_DEBUG")) { snprintf(dbg, sizeof dbg, "LORD_MEDIA_DEBUG=1"); env[ne++] = dbg; }
        if (getenv("LIBVA_DRIVER_NAME")) { snprintf(va, sizeof va, "LIBVA_DRIVER_NAME=%.60s", getenv("LIBVA_DRIVER_NAME")); env[ne++] = va; }
        env[ne] = NULL;
        execve(path, argv, env);
        _exit(127);
    }
    close(sv[1]);
    fcntl(sv[0], F_SETFL, fcntl(sv[0], F_GETFL) | O_NONBLOCK);
    int64_t v[6] = { kind, 0, 0, 0, 0, 0 };
    if (mp_send(sv[0], MM_JOB, 0, v, params, params ? strlen(params) : 0, fds, nfds)) {
        kill(p, SIGKILL);
        waitpid(p, NULL, 0);
        close(sv[0]);
        return -1;
    }
    *pid = p;
    return sv[0];
}

/* Processes that no longer have a socket: they're waited for (and killed if they take too long). */
typedef struct { pid_t pid; double deadline; } Zombie;
static Zombie zombies[64];
static int nzombies;

static void bury(pid_t pid, double grace_ms) {
    if (pid <= 0) return;
    if (waitpid(pid, NULL, WNOHANG) == pid) return;
    if (nzombies < 64) zombies[nzombies++] = (Zombie){ pid, now_ms() + grace_ms };
    else { kill(pid, SIGKILL); waitpid(pid, NULL, 0); }
}

static void reap(void) {
    double t = now_ms();
    int k = 0;
    for (int i = 0; i < nzombies; i++) {
        if (waitpid(zombies[i].pid, NULL, WNOHANG) == zombies[i].pid) continue;
        if (t > zombies[i].deadline) { kill(zombies[i].pid, SIGKILL); if (waitpid(zombies[i].pid, NULL, WNOHANG) == zombies[i].pid) continue; zombies[i].deadline = t + 1000; }
        zombies[k++] = zombies[i];
    }
    nzombies = k;
}

/* ---- descriptors that are passed ---- */

int media_pulse_fd(void) {
    char path[sizeof ((struct sockaddr_un *)0)->sun_path];
    const char *ps = getenv("PULSE_SERVER"), *rt = getenv("XDG_RUNTIME_DIR");
    char def[64];
    if (ps && !strncmp(ps, "unix:", 5)) snprintf(path, sizeof path, "%s", ps + 5);
    else {
        if (!rt || !*rt) { snprintf(def, sizeof def, "/run/user/%u", (unsigned)getuid()); rt = def; }
        snprintf(path, sizeof path, "%s/pulse/native", rt);
    }
    struct stat st;
    if (stat(path, &st) || !S_ISSOCK(st.st_mode) || st.st_uid != getuid()) return -1;
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    snprintf(a.sun_path, sizeof a.sun_path, "%s", path);
    if (connect(fd, (struct sockaddr *)&a, sizeof a)) { close(fd); return -1; }
    return fd;
}

const char *media_hwaccel(void) {
    const char *e = getenv("LORD_MEDIA_HWACCEL");
    if (e && (!strcmp(e, "vaapi") || !strcmp(e, "v4l2request") || !strcmp(e, "none"))) return e;
    if (getenv("LORD_MEDIA_HW") && !strcmp(getenv("LORD_MEDIA_HW"), "0")) return "none";
    /* the Pi 5: no VA-API, a stateless HEVC decoder */
    static int pi = -1;
    if (pi < 0) {
        pi = 0;
        for (int i = 0; i < 32 && !pi; i++) {
            char p[64], name[32] = "";
            snprintf(p, sizeof p, "/sys/class/video4linux/video%d/name", i);
            FILE *f = fopen(p, "r");
            if (!f) continue;
            if (fgets(name, sizeof name, f) && !strncmp(name, "rpi-hevc-dec", 12)) pi = 1;
            fclose(f);
        }
    }
    return pi ? "v4l2request" : "vaapi";
}

/* The render nodes lord-media may use, opened here (it gets fds, never paths): first the one the
 * compositor renders on (gpu_device), then the others by number. The first node is not always the GPU: on
 * a PC with an Intel iGPU and an AMD card, renderD128 can be the iGPU with no VA driver installed, and the
 * card that composes (and encodes) is renderD129. Without the GPU path (headless, LORD_GPU=0) the order is
 * the nodes' own; the remote desktop's encoder then tries each one it gets (lm_stream.c). */
int media_render_fds(int *out, int max) {
    int n = 0, own = -1;
    if (max <= 0 || !strcmp(media_hwaccel(), "none")) return 0;
    dev_t dev = 0;
    if (gpu_active() && !gpu_device(&dev))
        for (int i = 128; i < 136 && own < 0; i++) {
            char p[32];
            struct stat st;
            snprintf(p, sizeof p, "/dev/dri/renderD%d", i);
            if (stat(p, &st) || !S_ISCHR(st.st_mode) || st.st_rdev != dev) continue;
            int fd = open(p, O_RDWR | O_CLOEXEC);
            if (fd >= 0) { out[n++] = fd; own = i; }
        }
    for (int i = 128; i < 136 && n < max; i++) {
        if (i == own) continue;
        char p[32];
        snprintf(p, sizeof p, "/dev/dri/renderD%d", i);
        int fd = open(p, O_RDWR | O_CLOEXEC);
        if (fd >= 0) out[n++] = fd;
    }
    return n;
}

int media_render_fd(void) {
    int fd = -1;
    return media_render_fds(&fd, 1) ? fd : -1;
}

/* ---- paths ---- */

int media_open_input(const char *path, char *real, size_t n) {
    char full[PATH_MAX * 2], r[PATH_MAX];
    if (!path || !*path || strlen(path) >= PATH_MAX) return -1;
    if (path[0] == '/') snprintf(full, sizeof full, "%s", path);
    else snprintf(full, sizeof full, "%s/%s", media_home(), path);
    if (!fsfar_realpath(full, r)) return -1;
    /* the system's moving wallpapers are readable by anyone, the login screen too (docs/WALLPAPERS.md) */
    if (strncmp(r, "/var/lib/lordos/wallpapers/", 27) && strncmp(r, "/usr/share/backgrounds/lordos/motion/", 37) && !fsops_allowed(r)) return -1;
    int fd = fsfar_open(r, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    struct stat st;
    if (fd < 0 || fsfar_fstat(fd, &st) || !S_ISREG(st.st_mode)) { if (fd >= 0) fsfar_close(fd); return -1; }
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) & ~O_NONBLOCK);
    if (real) snprintf(real, n, "%s", r);
    return fd;
}

int media_open_output(const char *path, char *tmp, size_t tn, char *dst, size_t dn) {
    if (!path || js_sys_resolve_target(path, dst, dn)) return -1;
    struct stat st;
    if (!fsfar_lstat(dst, &st)) { errno = EEXIST; return -2; }          /* a file is never overwritten */
    if (!fsfar_nothing_there()) return -1;                              /* and no answer isn't a free name */
    char dir[PATH_MAX];
    snprintf(dir, sizeof dir, "%s", dst);
    char *slash = strrchr(dir, '/');
    if (!slash) return -1;
    *slash = 0;
    static unsigned seq;
    for (int i = 0; i < 20; i++) {
        snprintf(tmp, tn, "%s/.lordos-media-%d-%u.part", dir, (int)getpid(), ++seq);
        int fd = fsfar_open(tmp, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0644);
        if (fd >= 0) return fd;
        if (errno != EEXIST) return -1;
    }
    return -1;
}

typedef struct { int ok, r; char tmp[PATH_MAX + 64], dst[PATH_MAX]; } Finish;
static int finish(const char *tmp, const char *dst, int ok);
static void finish_far(void *arg) { Finish *f = arg; f->r = finish(f->tmp, f->dst, f->ok); }
int media_finish_output(const char *tmp, const char *dst, int ok) {
    if (!tmp || !tmp[0]) return -1;
    if (!fsfar_mount(tmp, NULL, 0)) return finish(tmp, dst, ok);
    Finish *f = calloc(1, sizeof *f);
    if (!f) return -1;
    f->ok = ok;
    snprintf(f->tmp, sizeof f->tmp, "%s", tmp);
    snprintf(f->dst, sizeof f->dst, "%s", dst ? dst : "");
    if (fsfar_call(tmp, finish_far, f, free)) return -1;
    int r = f->r;
    free(f);
    return r;
}
static int finish(const char *tmp, const char *dst, int ok) {
    if (!ok || fsfar_given_up()) { unlink(tmp); return -1; }
    if (syscall(SYS_renameat2, AT_FDCWD, tmp, AT_FDCWD, dst, 1 /* RENAME_NOREPLACE */)) {
        if (errno == EINVAL && link(tmp, dst) == 0) { unlink(tmp); return 0; }     /* fs without renameat2 */
        unlink(tmp);
        return -1;
    }
    return 0;
}

/* ---- sources ---- */

MediaSrc *media_src_new(int kind, const char *app) {
    for (int i = 0; i < MEDIA_MAX_SRC; i++) {
        MediaSrc *s = &srcs[i];
        if (s->used) continue;
        memset(s, 0, sizeof *s);
        s->used = 1;
        s->id = next_id++;
        s->kind = kind;
        s->sock = s->in_fd = -1;
        s->cur_slot = -1;
        s->nv_slot = -1;
        snprintf(s->app, sizeof s->app, "%s", app ? app : "");
        media_view_reset(s);
        return s;
    }
    return NULL;
}

MediaSrc *media_src_at(int i) { return i >= 0 && i < MEDIA_MAX_SRC && srcs[i].used ? &srcs[i] : NULL; }

MediaSrc *media_src_get(int id) {
    for (int i = 0; i < MEDIA_MAX_SRC; i++) if (srcs[i].used && srcs[i].id == id) return &srcs[i];
    return NULL;
}

/* the nodes that show a source, their damage and present: mviews.c */

/* ---- pictures that are GPU textures (Machines: docs/MACHINES-GPU.md, "A vGPU's picture without a readback") ---- */

struct GpuTex *media_gpu_tex(int id, int *flip) {
    MediaSrc *s = media_src_get(id);
    if (!s || !s->gtex || !gpu_tex_current(s->gtex)) return NULL;
    if (flip) *flip = s->gtex_flip;
    return s->gtex;
}

uint32_t media_gpu_backing(int id) {
    MediaSrc *s = media_src_get(id);
    return s ? vmpix_backing(s->xrgb, s->gtex && gpu_tex_current(s->gtex)) : 0;
}

int media_src_tex_rect(MediaSrc *s, int x, int y, int w, int h) {
    if (!s || !s->tex_px || !s->px || !s->ptex || s->gtex != s->ptex || !gpu_tex_current(s->ptex) || !gpu_active()) return 0;
    if (x < 0 || y < 0 || w <= 0 || h <= 0 || x > s->w - w || y > s->h - h) return 0;
    GpuTex *t = gpu_tex_pixels_rect(s->ptex, s->px, s->w, s->h, 1, (Rect){ x, y, x + w, y + h });
    if (!t) { s->ptex = NULL; s->gtex = NULL; s->gpu_drawn = 0; return 0; }
    s->ptex = s->gtex = t;
    return 1;
}

void media_src_tex_off(MediaSrc *s) {
    if (!s) return;
    s->tex_px = 0;
    if (s->ptex && s->gtex == s->ptex) { s->gtex = NULL; s->gpu_drawn = 0; }
}

void media_src_tex_fresh(MediaSrc *s) {
    if (!s || !s->tex_px || !s->px || s->w <= 0 || s->h <= 0 || s->cpu_stale || !gpu_active()) return;
    if (s->gtex && s->gtex != s->ptex) return;              /* another texture is the picture (a 3D machine's) */
    if (s->ptex && s->gtex == s->ptex && gpu_tex_current(s->ptex)) return;
    GpuTex *t = gpu_tex_pixels(s->ptex, s->px, s->w, s->h, 1);
    s->ptex = t;
    s->gtex = t;
    s->gtex_flip = 0;
    if (!t) s->gpu_drawn = 0;
}

void media_src_need_cpu(MediaSrc *s) {
    if (!s || !s->cpu_stale || !s->cpu_read) return;
    if (!s->cpu_read(s->id)) s->cpu_stale = 0;
}

/* ---- a source's own pointer (Machines: the guest's CursorDefine) ---- */

static unsigned cursor_serial;
void media_cursor_touch(void) { cursor_serial++; }
unsigned media_cursor_serial(void) { return cursor_serial; }

static void cursor_drop(MediaSrc *s) {
    mcur_free(&s->cur);
    mcur_free(&s->cur_shown);
    s->cur_shown_f = 0;
    s->cur_mode = 0;
}

void media_src_cursor(int id, const uint8_t *bgra, int w, int h, int hx, int hy) {
    MediaSrc *s = media_src_get(id);
    if (!s) return;
    cursor_drop(s);
    if (bgra) {
        int r = mcur_prepare(bgra, w, h, hx, hy, &s->cur);
        s->cur_mode = r == 0 ? 1 : r == 1 ? 2 : 0;      /* nothing visible: the guest hides its pointer */
    }
    cursor_serial++;
}

void media_src_cursor_visible(int id, int on) {
    MediaSrc *s = media_src_get(id);
    if (!s || s->cur_off == !on) return;
    s->cur_off = !on;
    cursor_serial++;
}

void media_src_cursor_guest_draws(int id, int on) {
    MediaSrc *s = media_src_get(id);
    if (!s || s->guest_draws == !!on) return;
    s->guest_draws = !!on;
    cursor_serial++;
}

int media_node_cursor(int id, const uint32_t **px, int *w, int *h, int *hx, int *hy, unsigned *gen) {
    MediaSrc *s = media_src_get(id);
    /* a guest that draws its own pointer into the picture and never handed one over: no second arrow */
    if (s && !s->cur_mode && s->guest_draws) { *gen = 0xe0000000u + (cursor_serial & 0x0fffffffu); return 2; }
    /* the guest turned its pointer off (its cursor plane: a text console, or X just quit): the host's arrow, so
     * there's always a pointer to aim with; a fully transparent image is an app hiding it on purpose */
    if (!s || !s->cur_mode || s->cur_off) return 0;
    *gen = 0xe0000000u + (cursor_serial & 0x0fffffffu);
    if (s->cur_mode == 2) return 2;
    float f = mcur_fit_scale(s->cur.w, s->cur.h, s->shown_scale > 0 ? s->shown_scale : 1, MCUR_MAX_OUT);
    if (!s->cur_shown.px || s->cur_shown_f != f) {
        mcur_free(&s->cur_shown);
        if (mcur_scale(&s->cur, f, &s->cur_shown)) return 0;
        s->cur_shown_f = f;
    }
    *px = s->cur_shown.px; *w = s->cur_shown.w; *h = s->cur_shown.h; *hx = s->cur_shown.hx; *hy = s->cur_shown.hy;
    return 1;
}

static void unmap_pixels(MediaSrc *s) {
    media_nv_free(s);
    if (s->map) munmap(s->map, s->map_len);
    s->map = NULL;
    s->map_len = 0;
    if (s->kind == SK_CAPTURE) free(s->px);
    s->px = NULL;
    free(s->cache);
    s->cache = NULL;
    s->cache_w = s->cache_h = 0;
    for (int i = 0; i < s->nmip; i++) free(s->mip[i]);
    s->nmip = 0;
    if (s->gtex == s->ptex) { s->gtex = NULL; s->gpu_drawn = 0; }
    gpu_tex_free(s->ptex);
    s->ptex = NULL;
    s->tex_px = 0;
}

/* ---- the end of a file a helper wrote ----
 * Its rename, or its deletion, waits for the disk as its making does (tens of seconds while another program fills an ext4 disk): on
 * fsasync.c's worker, and what comes after it (an event) once it is done. Where that can't be asked, here. */
typedef struct { void (*then)(int ok, int id, int64_t v, const char *dst, const char *res); int id; int64_t v; char *dst, *res; } Kept;

static void kept(void *ud, FsaResult *r) {
    Kept *k = ud;
    int ok = !strncmp(r->json, "{\"ok\"", 5);
    if (!ok) fprintf(stderr, "media: a file couldn't be put in its place: %s\n", r->json);
    k->then(ok, k->id, k->v, k->dst, k->res);
    free(k->dst);
    free(k->res);
    free(k);
}

static void keep(const char *tmp, const char *dst, const char *res, int id, int64_t v, void (*then)(int, int, int64_t, const char *, const char *)) {
    char err[256];
    Kept *k = calloc(1, sizeof *k);
    if (k) {
        *k = (Kept){ then, id, v, strdup(dst), strdup(res ? res : "") };
        if (k->dst && k->res && fsasync_submit_keep(tmp, dst, 1, 0, kept, k, err, sizeof err) >= 0) return;
        free(k->dst);
        free(k->res);
        free(k);
    }
    then(!media_finish_output(tmp, dst, 1), id, v, dst, res ? res : "");
}

static int ending;                      /* media_shutdown */

static void nothing(void *ud, FsaResult *r) { (void)ud; (void)r; }

void media_put_away(const char *tmp, const char *dst) {
    char err[256];
    if (tmp && tmp[0] && fsasync_submit_keep(tmp, dst, 0, 0, nothing, NULL, err, sizeof err) < 0) media_finish_output(tmp, dst, 0);
}

static void drop_helper(MediaSrc *s, int grace) {
    if (s->sock >= 0) { mp_sendv(s->sock, MM_STOP, 0, 0, 0, 0, 0); close(s->sock); }
    s->sock = -1;
    bury(s->pid, grace);
    s->pid = 0;
}

void media_helper_stop(MediaSrc *s) { drop_helper(s, 2000); }

void media_src_close(MediaSrc *s) {
    if (!s || !s->used) return;
    /* a recording in progress is closed properly: it's asked to finish and the end is waited for */
    if ((s->kind == SK_SCREENREC || s->kind == SK_AUDIOREC) && s->sock >= 0 && s->state == MS_RECORDING) {
        mp_sendv(s->sock, MM_STOP, 0, 0, 0, 0, 0);
        s->closing = 1;
        return;
    }
    if (s->kind == SK_SCREENREC) media_capture_src_closed(s);
    if (s->kind == SK_PLAYER && s->stats[0])
        fprintf(stderr, "media: playback (%s): %lld frames decoded, %lld shown, %lld dropped, %s, average A/V offset %.2f ms (max. %lld)\n",
                s->app, (long long)s->stats[0], (long long)s->stats[1], (long long)s->stats[2], s->stats[3] ? "VA-API" : "software",
                s->stats[4] / 100.0, (long long)s->stats[5]);
    drop_helper(s, 2000);
    if (s->tmp[0]) { if (ending) media_finish_output(s->tmp, s->dst, 0); else media_put_away(s->tmp, s->dst); }
    unmap_pixels(s);
    if (s->cur_mode) { cursor_drop(s); cursor_serial++; }
    if (s->in_map) munmap(s->in_map, s->in_len);
    if (s->in_fd >= 0) close(s->in_fd);
    maudio_close(s->audio);
    maudio_close(s->mic);
    s->audio = s->mic = NULL;
    media_src_damage(s);
    s->used = 0;
}

static const char *state_name(int st) {
    static const char *const n[] = { "loading", "playing", "paused", "ended", "recording", "done", "failed" };
    return st >= 0 && st <= MS_FAILED ? n[st] : "?";
}

/* Helper's shared memory: it has to be sealed against shrinking and be large enough. */
uint8_t *media_map_sealed(int fd, size_t need) {
    struct stat st;
    int seals = fcntl(fd, F_GET_SEALS);
    if (need == 0 || fstat(fd, &st) || (size_t)st.st_size < need || seals < 0 || !(seals & F_SEAL_SHRINK)) {
        fprintf(stderr, "media: invalid shared memory (unsealed or too small)\n");
        return NULL;
    }
    void *m = mmap(NULL, need, PROT_READ, MAP_SHARED, fd, 0);
    return m == MAP_FAILED ? NULL : m;
}

/* lord-stream's channel list, read again here: every entry rebuilt from checked strings (an address stream_url_ok()
 * accepts, an http(s) logo or none, names cut); nothing of the helper's text goes to JS as it came. */
static void m3u_result(MediaSrc *s, const MediaMsg *m, const char *payload) {
    if (m->v[0] != 0) {
        char code[64];
        snprintf(code, sizeof code, "%.60s", m->len ? payload : "media.streamCannotOpen");
        for (char *p = code; *p; p++) if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || *p == '.')) { *p = 0; break; }
        char esc[160];
        media_json_str(esc, sizeof esc, code);
        media_event(s->id, "m3u", "{\"ok\":false,\"code\":%s}", esc);
        return;
    }
    JDoc d;
    if (!m->len || json_parse(payload, m->len, &d, NULL, 0)) {
        media_event(s->id, "m3u", "{\"ok\":false,\"code\":\"media.streamNoChannels\"}");
        return;
    }
    if (!d.root || d.root->type != J_ARR) {      /* parsed but not a list: the document is freed all the same */
        json_free(&d);
        media_event(s->id, "m3u", "{\"ok\":false,\"code\":\"media.streamNoChannels\"}");
        return;
    }
    size_t cap = (size_t)m->len * 2 + 64, o = 0;
    char *out = malloc(cap);
    if (!out) { json_free(&d); return; }
    o += (size_t)snprintf(out + o, cap - o, "{\"ok\":true,\"more\":%s,\"items\":[", m->v[1] ? "true" : "false");
    int first = 1;
    for (const JVal *e = d.root->kid; e; e = e->next) {
        const char *url = json_str(e, "url"), *name = json_str(e, "name"), *group = json_str(e, "group"), *logo = json_str(e, "logo");
        if (!url || !stream_url_ok(url) || !name) continue;
        char n1[STREAM_NAME_MAX + 1], g1[STREAM_NAME_MAX + 1];
        snprintf(n1, sizeof n1, "%s", name);
        snprintf(g1, sizeof g1, "%s", group ? group : "");
        char eu[STREAM_URL_MAX * 2 + 8], en[STREAM_NAME_MAX * 6 + 8], eg[STREAM_NAME_MAX * 6 + 8], el[1100];
        media_json_str(eu, sizeof eu, url);
        media_json_str(en, sizeof en, n1);
        media_json_str(eg, sizeof eg, g1);
        media_json_str(el, sizeof el, logo && stream_m3u_url_ok(logo) && strlen(logo) < 512 ? logo : "");
        size_t need = strlen(eu) + strlen(en) + strlen(eg) + strlen(el) + 48;
        if (o + need + 4 > cap) break;
        o += (size_t)snprintf(out + o, cap - o, "%s{\"name\":%s,\"group\":%s,\"logo\":%s,\"url\":%s}", first ? "" : ",", en, eg, el, eu);
        first = 0;
    }
    snprintf(out + o, cap - o, "]}");
    media_event(s->id, "m3u", "%s", out);
    free(out);
    json_free(&d);
}

/* a recording's file is in its place, or isn't: what waited for it */
static void record_done(int ok, int id, int64_t ms, const char *dst, const char *res) {
    (void)res;
    char esc[PATH_MAX * 2 + 8];
    media_json_str(esc, sizeof esc, ok ? dst : "");
    media_event(id, "done", "{\"ok\":%s,\"path\":%s,\"duration\":%lld}", ok ? "true" : "false", esc, (long long)ms);
    MediaSrc *s = media_src_get(id);
    if (!s || !s->keeping) return;
    s->keeping = 0;
    if (s->closing) { s->closing = 0; s->state = MS_DONE; media_src_close(s); return; }
    media_event(id, "state", "{\"state\":\"%s\"}", state_name(s->state));
    if (s->ended) media_event(id, "closed", "{\"crashed\":%s}", s->ended > 1 ? "true" : "false");
}

static void shot_done(int ok, int id, int64_t photo, const char *dst, const char *res) {
    (void)res;
    char esc[PATH_MAX * 2 + 8];
    media_json_str(esc, sizeof esc, ok ? dst : "");
    media_event(id, photo ? "photo" : "video", "{\"ok\":%s,\"path\":%s}", ok ? "true" : "false", esc);
}

static void on_src_msg(MediaSrc *s, const MediaMsg *m, int *fds) {
    char esc[MP_PAYLOAD_MAX * 2 + 16];
    if (s->bk_msg && s->bk_msg(s, m, payload, fds)) return;    /* camera of an isolated app (brokercam.c) */
    switch (m->type) {
    case MM_INFO:
        if (m->len && payload[0] == '{') media_event(s->id, "info", "%s", payload);
        break;
    case MM_RING: {
        int64_t w = m->v[1], h = m->v[2], slots = m->v[3];
        /* NV12 (mambient.c): only from a lord-media player; the layout from proto.c's rules, never the helper's sizes */
        if (m->v[4] != MF_BGRA) { if (s->nv_capable) media_nv_ring(s, m, fds[0]); break; }
        if (m->v[5] != 0) break;
        if (fds[0] < 0 || w < 1 || h < 1 || w > MP_MAX_DIM || h > MP_MAX_DIM || slots < 1 || slots > MP_RING_SLOTS) break;
        if (s->nv) media_nv_reset(s);
        size_t need = (size_t)w * (size_t)h * 4 * (size_t)slots;
        uint8_t *map = media_map_sealed(fds[0], need);
        if (!map) break;
        if (s->map) munmap(s->map, s->map_len);
        s->map = map;
        s->map_len = need;
        s->ring_gen = (int)m->v[0];
        s->ring_w = (int)w;
        s->ring_h = (int)h;
        s->ring_slots = (int)slots;
        s->cur_slot = -1;
        break;
    }
    case MM_FRAME: {
        int gen = (int)(m->id >> 8), slot = (int)(m->id & 0xff);
        if (s->nv_map && gen == s->ring_gen) {
            if (slot >= s->nv_ring.slots) break;
            mp_sendv(s->sock, MM_ACK, m->id, 0, 0, 0, 0);
            media_nv_frame(s, slot, m->v[0]);
            break;
        }
        if (!s->map || gen != s->ring_gen || slot >= s->ring_slots) break;
        s->cur_slot = slot;
        s->w = s->ring_w;
        s->h = s->ring_h;
        s->frame_seq++;
        s->pos = m->v[0];
        mp_sendv(s->sock, MM_ACK, m->id, 0, 0, 0, 0);
        if (s->nv_capable) media_src_format_check(s);      /* the GPU came (back): NV12 from the next frame */
        media_src_damage(s);
        break;
    }
    case MM_DMAFRAME:
        if (s->nv_capable) media_dma_frame(s, m, payload, fds);
        break;
    case MM_POS:
        s->pos = m->v[0];
        s->dur = m->v[1];
        s->playing = (int)m->v[2];
        media_event(s->id, "pos", "{\"pos\":%lld,\"duration\":%lld,\"playing\":%s}", (long long)s->pos, (long long)s->dur, s->playing ? "true" : "false");
        break;
    case MM_AUDIO:
        maudio_service(s->audio);
        break;
    case MM_STATE:
        s->state = (int)m->v[0];
        if (s->audio) maudio_playing(s->audio, s->state == MS_PLAYING);
        if (s->state == MS_DONE || s->state == MS_FAILED) {
            if (s->kind == SK_SCREENREC || s->kind == SK_AUDIOREC) {
                int ok = s->state == MS_DONE && s->tmp[0];
                if (s->kind == SK_SCREENREC) media_capture_src_closed(s);
                s->keeping = 1;                         /* its "done", "state" and "closed" come when the file is in its place */
                if (ok) keep(s->tmp, s->dst, NULL, s->id, m->v[1], record_done);
                else media_put_away(s->tmp, s->dst);
                s->tmp[0] = 0;
                if (!ok) record_done(0, s->id, m->v[1], "", "");
                break;
            }
        }
        media_event(s->id, "state", "{\"state\":\"%s\"}", state_name(s->state));
        break;
    case MM_SUB:
        media_json_str(esc, sizeof esc, payload);
        media_event(s->id, "sub", "{\"start\":%lld,\"end\":%lld,\"text\":%s}", (long long)m->v[0], (long long)m->v[1], esc);
        break;
    case MM_LEVEL:
        media_event(s->id, "level", "{\"level\":%lld,\"ms\":%lld,\"a\":%lld,\"b\":%lld}", (long long)m->v[0], (long long)m->v[1],
                    (long long)m->v[2], (long long)m->v[3]);
        break;
    case MM_STUDIO_STATS:
        if (s->studio == STUDIO_SRC_OWN || s->studio == STUDIO_SRC_HUB) mstudio_stats(s->id, m->v);
        break;
    case MM_STUDIO_READERS:
        if (s->studio == STUDIO_SRC_HUB) mstudio_readers(s->id, m->v[0], m->v[1], m->v[2]);
        else if (s->studio == DROIDCAM_SRC) mdroidcam_readers(s->id, m->v);
        break;
    case MM_STATS:
        memcpy(s->stats, m->v, sizeof s->stats);
        media_event(s->id, "stats", "{\"decoded\":%lld,\"shown\":%lld,\"dropped\":%lld,\"hw\":%s,\"underruns\":%lld}", (long long)m->v[0],
                    (long long)m->v[1], (long long)m->v[2], m->v[3] ? "true" : "false", (long long)m->v[5]);
        break;
    case MM_SLOTFREE:
        if (m->id < 4) s->in_busy[m->id] = 0;
        break;
    case MM_RESULT: {
        if (s->kind == SK_M3U) { m3u_result(s, m, payload); break; }
        /* camera: photo or video finished (id = 1 photo, 2 video) */
        if (s->kind == SK_CAMERA) {
            char *tmp = m->id == 1 ? s->tmp : s->tmp + 2048, *dst = m->id == 1 ? s->dst : s->dst + 2048;
            if (m->v[0] == 0 && tmp[0]) keep(tmp, dst, NULL, s->id, m->id == 1, shot_done);
            else { media_put_away(tmp, dst); shot_done(0, s->id, m->id == 1, "", ""); }
            tmp[0] = 0;
        }
        break;
    }
    case MM_ERROR:
        media_json_str(esc, sizeof esc, payload);
        media_event(s->id, "error", "{\"message\":%s}", esc);
        break;
    default: break;
    }
}

static void src_dispatch(MediaSrc *s) {
    for (int k = 0; k < 64 && s->sock >= 0; k++) {
        MediaMsg m;
        int fds[MP_MAX_FDS];
        int r = mp_recv(s->sock, &m, payload, sizeof payload, fds, 0);
        if (r < 0) break;
        if (r == 0) {
            int crashed = s->state != MS_DONE && s->state != MS_ENDED && !s->closing;
            int pid = s->pid;
            close(s->sock);
            s->sock = -1;
            int st = 0;
            if (pid > 0 && waitpid(pid, &st, WNOHANG) == pid) { s->pid = 0; if (WIFSIGNALED(st)) crashed = 1; }
            else bury(pid, 500), s->pid = 0;
            if (s->tmp[0]) { media_put_away(s->tmp, s->dst); s->tmp[0] = 0; }
            if (s->kind == SK_SCREENREC) media_capture_src_closed(s);
            if (crashed) fprintf(stderr, "media: lord-media (%s) terminated abruptly; the window stays\n", s->app);
            if (s->keeping) { s->ended = 1 + crashed; return; }     /* record_done says it */
            media_event(s->id, "closed", "{\"crashed\":%s}", crashed ? "true" : "false");
            if (s->closing) { s->closing = 0; s->state = MS_DONE; media_src_close(s); }
            return;
        }
        on_src_msg(s, &m, fds);
        for (int i = 0; i < MP_MAX_FDS; i++) if (fds[i] >= 0) close(fds[i]);
        if (!s->used) return;
    }
}

/* ---- workers: short queued jobs ---- */

typedef struct Job {
    int id, bg, kind, purpose, src, nfds;
    int fds[MP_MAX_FDS];
    int64_t a, b;
    char *params, *tmp, *dst;
    struct Job *next;
} Job;

/* deadline: when the job being done must have ended (SVG icons and Android app icons, SVG_JOB_MS), 0 for none */
typedef struct { int sock; pid_t pid; Job *cur; double idle_since, deadline; } Worker;
static Worker workers[2] = { { -1, 0, NULL, 0, 0 }, { -1, 0, NULL, 0, 0 } };
/* An SVG icon that takes longer than this is a hostile file (helper/lm_svg.h) or a computer too busy to answer: the worker
 * is killed, the next job starts a new one, and the icon is asked for again later, with limits (svgicon.c). A real icon
 * takes a few milliseconds. */
#define SVG_JOB_MS 3000
static Job *queue[2], *queue_tail[2];
static int queued[2];
static int next_job = 1;

/* pixels ready for lord.media.take (posters) */
typedef struct { int job, w, h; uint8_t *rgba; double at; } Pixels;
static Pixels pix[16];

static void job_free(Job *j) {
    for (int i = 0; i < j->nfds; i++) fsfar_close(j->fds[i]);
    free(j->params);
    free(j->tmp);
    free(j->dst);
    free(j);
}

static void thumb_done(const char *key, int ok);

void (*media_portal_saved)(int tag, int ok, const char *path);

static void file_done(int ok, int id, int64_t v, const char *dst, const char *res) {
    (void)v;
    char esc[PATH_MAX * 2 + 8];
    media_json_str(esc, sizeof esc, ok ? dst : "");
    media_event(0, "job", "{\"id\":%d,\"ok\":%s,\"path\":%s,\"result\":%s}", id, ok ? "true" : "false", esc, ok ? res : "null");
}

static void portal_done(int ok, int tag, int64_t v, const char *dst, const char *res) {
    (void)v; (void)res;
    if (media_portal_saved) media_portal_saved(tag, ok, ok ? dst : NULL);
}

/* status: the helper's, 0 is good; NO_ANSWER when it gave none */
#define NO_ANSWER (-2)
static void job_finish(Job *j, int status, int fd) {
    char esc[PATH_MAX * 2 + 8], res[MP_PAYLOAD_MAX * 2 + 8];
    int ok = status == 0;
    switch (j->purpose) {
    case JP_THUMB: {
        ok = ok && !media_finish_output(j->tmp, j->dst, 1);
        if (!ok && j->tmp) unlink(j->tmp);
        thumb_done(j->dst, ok);
        media_json_str(esc, sizeof esc, j->params ? j->params : "");
        media_json_str(res, sizeof res, ok ? j->dst : "");
        media_event(0, "thumb", "{\"src\":%s,\"thumb\":%s}", esc, res);
        break;
    }
    case JP_FILE:
        if (ok) keep(j->tmp, j->dst, payload[0] == '{' ? payload : "null", j->id, 0, file_done);
        else { media_put_away(j->tmp, j->dst); file_done(0, j->id, 0, "", "null"); }
        break;
    case JP_PORTAL:
        if (ok) keep(j->tmp, j->dst, NULL, j->src, 0, portal_done);
        else { media_put_away(j->tmp, j->dst); portal_done(0, j->src, 0, "", ""); }
        break;
    case JP_CLIP: {
        ok = ok && !media_finish_output(j->tmp, j->dst, 1);
        extern int wl_clip_use_image(const char *path);
        if (ok) ok = wl_clip_use_image(j->dst) == 0;
        if (j->dst) unlink(j->dst);
        media_event(0, "job", "{\"id\":%d,\"ok\":%s}", j->id, ok ? "true" : "false");
        break;
    }
    case JP_IMAGE: {
        MediaSrc *s = media_src_get(j->src);
        /* s->job is still 0 when the job fails inside media_job itself (no lord-media): the picture must still get its
         * error, or Photos stays black with nothing said (GitHub #90) */
        if (s && s->kind == SK_IMAGE && (s->job == j->id || s->job == 0)) {
            int w = 0, h = 0;
            sscanf(payload, "{\"width\":%d,\"height\":%d", &w, &h);
            uint8_t *map = (ok && fd >= 0 && w > 0 && h > 0 && w <= MP_MAX_DIM && h <= MP_MAX_DIM) ? media_map_sealed(fd, (size_t)w * h * 4) : NULL;
            if (map) {
                s->map = map;
                s->map_len = (size_t)w * h * 4;
                s->px = (uint32_t *)map;
                s->w = w;
                s->h = h;
                s->opaque = !strstr(payload, "\"alpha\":true");
                s->frame_seq++;
                media_src_damage(s);
                media_event(s->id, "ready", "%s", payload);
            } else {
                media_json_str(esc, sizeof esc, ok || !lerr_is(payload) ? "media.imageUnreadable" : payload);
                media_event(s->id, "error", "{\"message\":%s}", esc);
            }
        }
        break;
    }
    case JP_DROIDICON:
        droidicon_done(j->src, ok, j->tmp, j->dst);
        break;
    case JP_SVG: {
        if (status == NO_ANSWER) { svgicon_late(j->params, now_ms()); break; }
        int w = 0, h = 0;
        sscanf(payload, "{\"width\":%d,\"height\":%d", &w, &h);
        uint8_t *map = (ok && fd >= 0 && w > 0 && h > 0 && w <= 256 && h <= 256) ? media_map_sealed(fd, (size_t)w * h * 4) : NULL;
        svgicon_done(j->params, w, h, (const uint32_t *)map);      /* premultiplied BGRA is the images' ARGB */
        if (map) munmap(map, (size_t)w * h * 4);
        break;
    }
    case JP_PIXELS: {
        int w = 0, h = 0;
        sscanf(payload, "{\"width\":%d,\"height\":%d", &w, &h);
        uint8_t *map = (ok && fd >= 0 && w > 0 && h > 0 && w <= 1024 && h <= 1024) ? media_map_sealed(fd, (size_t)w * h * 4) : NULL;
        if (map) {
            int slot = 0;
            for (int i = 1; i < 16; i++) if (pix[i].at < pix[slot].at) slot = i;
            free(pix[slot].rgba);
            pix[slot] = (Pixels){ j->id, w, h, malloc((size_t)w * h * 4), now_ms() };
            if (pix[slot].rgba) {
                /* premultiplied BGRA → RGBA (what <Image pixels> expects) */
                const uint8_t *p = map;
                uint8_t *o = pix[slot].rgba;
                for (size_t i = 0; i < (size_t)w * h; i++, p += 4, o += 4) {
                    unsigned a = p[3];
                    o[0] = a && a < 255 ? (uint8_t)(p[2] * 255u / a) : p[2];
                    o[1] = a && a < 255 ? (uint8_t)(p[1] * 255u / a) : p[1];
                    o[2] = a && a < 255 ? (uint8_t)(p[0] * 255u / a) : p[0];
                    o[3] = (uint8_t)a;
                }
            }
            munmap(map, (size_t)w * h * 4);
        } else ok = 0;
        media_event(0, "job", "{\"id\":%d,\"ok\":%s,\"result\":%s}", j->id, ok ? "true" : "false", ok && payload[0] == '{' ? payload : "null");
        break;
    }
    default:
        if (ok && payload[0] == '{') media_event(0, "job", "{\"id\":%d,\"ok\":true,\"result\":%s}", j->id, payload);
        else {
            media_json_str(res, sizeof res, payload);
            media_event(0, "job", "{\"id\":%d,\"ok\":false,\"error\":%s}", j->id, res);
        }
    }
}

int media_take_pixels(int job, uint8_t **out, int *w, int *h) {
    for (int i = 0; i < 16; i++) {
        if (pix[i].job != job || !pix[i].rgba) continue;
        *out = pix[i].rgba;
        *w = pix[i].w;
        *h = pix[i].h;
        pix[i] = (Pixels){ 0 };
        return 0;
    }
    return -1;
}

static void worker_kick(int bg) {
    Worker *wk = &workers[bg];
    if (wk->cur || !queue[bg]) return;
    if (wk->sock < 0) {
        wk->sock = media_spawn(MK_WORKER, NULL, NULL, 0, &wk->pid);
        if (wk->sock < 0) {
            /* no lord-media: all jobs fail */
            while (queue[bg]) { Job *j = queue[bg]; queue[bg] = j->next; queued[bg]--; payload[0] = 0; snprintf(payload, sizeof payload, "media.noHelper"); job_finish(j, NO_ANSWER, -1); job_free(j); }
            queue_tail[bg] = NULL;
            return;
        }
    }
    Job *j = queue[bg];
    queue[bg] = j->next;
    if (!queue[bg]) queue_tail[bg] = NULL;
    queued[bg]--;
    int64_t v[6] = { j->kind, j->a, j->b, 0, 0, 0 };
    int send_params = j->params && j->purpose != JP_THUMB && j->purpose != JP_SVG;     /* those carry lord-server's own key */
    if (mp_send(wk->sock, MM_JOB, (uint32_t)j->id, v, send_params ? j->params : NULL, send_params ? strlen(j->params) : 0,
                j->fds, j->nfds)) {
        snprintf(payload, sizeof payload, "media.helperNotResponding");
        job_finish(j, NO_ANSWER, -1);
        job_free(j);
        return;
    }
    /* the helper already has the fds */
    for (int i = 0; i < j->nfds; i++) { fsfar_close(j->fds[i]); j->fds[i] = -1; }
    wk->cur = j;
    wk->deadline = j->purpose == JP_SVG || j->purpose == JP_DROIDICON ? now_ms() + SVG_JOB_MS : 0;
}

/* A job past its deadline: the worker is killed (its job fails) and the queue goes on with a new one. */
static void worker_overdue(double t) {
    for (int bg = 0; bg < 2; bg++) {
        Worker *wk = &workers[bg];
        if (!wk->cur || !wk->deadline || t < wk->deadline || wk->sock < 0) continue;
        fprintf(stderr, "media: lord-media took more than %d ms on a job (%d); killed\n", SVG_JOB_MS, wk->cur->kind);
        close(wk->sock);
        wk->sock = -1;
        if (wk->pid > 0) kill(wk->pid, SIGKILL);
        bury(wk->pid, 500);
        wk->pid = 0;
        wk->deadline = 0;
        Job *j = wk->cur;
        wk->cur = NULL;
        snprintf(payload, sizeof payload, "media.helperNotResponding");
        job_finish(j, NO_ANSWER, -1);
        job_free(j);
        worker_kick(bg);
    }
}

/* Called on every pass of the main loop: with no source left media_pollfds has nothing and media_dispatch
 * doesn't run, so a helper that was just stopped would stay a zombie until the next video or song; a worker past
 * its deadline is killed here too. media_reap_timeout: ms until the next look, -1 with nothing pending. */
void media_reap(void) {
    if (workers[0].deadline || workers[1].deadline) worker_overdue(now_ms());
    if (nzombies) reap();
    svgicon_tick(now_ms(), workers[0].cur || queue[0]);
    mstudio_tick();                             /* LordOS Studio's loopback: its lord-studio, the camera, the readers */
    mdroidcam_tick();                           /* the camera for Android apps: its writer, the camera, the readers */
    dictate_tick();                             /* a dictation's microphone into its buffer (stt/dictate.c) */
}
double media_reap_timeout(void) {
    double d = nzombies ? 100 : -1, t = now_ms();
    double st = mstudio_timeout();
    if (st >= 0 && (d < 0 || st < d)) d = st;
    st = mdroidcam_timeout();
    if (st >= 0 && (d < 0 || st < d)) d = st;
    st = svgicon_timeout(t, workers[0].cur || queue[0]);
    if (st >= 0 && (d < 0 || st < d)) d = st;
    double dt = dictate_timeout();
    if (dt >= 0 && (d < 0 || dt < d)) d = dt;
    for (int bg = 0; bg < 2; bg++)
        if (workers[bg].cur && workers[bg].deadline) {
            double left = workers[bg].deadline - t;
            if (left < 0) left = 0;
            if (d < 0 || left < d) d = left;
        }
    return d;
}

int media_job(int bg, int kind, int purpose, const int *fds, int nfds, int64_t a, int64_t b, const char *params,
              const char *tmp, const char *dst, int src) {
    bg = bg ? 1 : 0;
    if (queued[bg] > 600) { for (int i = 0; i < nfds; i++) fsfar_close(fds[i]); return -1; }
    Job *j = calloc(1, sizeof *j);
    if (!j) { for (int i = 0; i < nfds; i++) fsfar_close(fds[i]); return -1; }
    j->id = next_job++;
    j->bg = bg;
    j->kind = kind;
    j->purpose = purpose;
    j->src = src;
    j->a = a;
    j->b = b;
    j->nfds = nfds > MP_MAX_FDS ? MP_MAX_FDS : nfds;
    for (int i = 0; i < j->nfds; i++) j->fds[i] = fds[i];
    j->params = params ? strdup(params) : NULL;
    j->tmp = tmp ? strdup(tmp) : NULL;
    j->dst = dst ? strdup(dst) : NULL;
    if (queue_tail[bg]) queue_tail[bg]->next = j; else queue[bg] = j;
    queue_tail[bg] = j;
    queued[bg]++;
    int id = j->id;         /* worker_kick may finish and free it right away (no lord-media: the job fails) */
    worker_kick(bg);
    return id;
}

static void worker_dispatch(int bg) {
    Worker *wk = &workers[bg];
    for (int k = 0; k < 16 && wk->sock >= 0; k++) {
        MediaMsg m;
        int fds[MP_MAX_FDS];
        int r = mp_recv(wk->sock, &m, payload, sizeof payload, fds, 0);
        if (r < 0) break;
        if (r == 0) {
            close(wk->sock);
            wk->sock = -1;
            bury(wk->pid, 500);
            wk->pid = 0;
            wk->deadline = 0;
            if (wk->cur) {
                fprintf(stderr, "media: lord-media crashed during a job (%d); moving on to the next\n", wk->cur->kind);
                snprintf(payload, sizeof payload, "media.helperCrashed");
                job_finish(wk->cur, NO_ANSWER, -1);
                job_free(wk->cur);
                wk->cur = NULL;
            }
            break;
        }
        if (m.type == MM_RESULT && wk->cur && m.id == (uint32_t)wk->cur->id) {
            Job *j = wk->cur;
            wk->cur = NULL;
            wk->deadline = 0;
            job_finish(j, m.v[0] ? -1 : 0, fds[0]);
            job_free(j);
            wk->idle_since = now_ms();
        }
        for (int i = 0; i < MP_MAX_FDS; i++) if (fds[i] >= 0) close(fds[i]);
    }
    worker_kick(bg);
}

/* ---- thumbnails: ~/.cache/lordos/thumbs/<sha256>.png ---- */

#define THUMB_TRACK 4096
static uint64_t thumb_keys[THUMB_TRACK];        /* requested or failed (not retried) */
static int thumb_n;

static uint64_t key64(const char *s) { uint64_t h = 1469598103934665603ull; for (; *s; s++) h = (h ^ (uint8_t)*s) * 1099511628211ull; return h; }

static void thumb_done(const char *path, int ok) {
    if (!ok || !path) return;
    uint64_t k = key64(path);
    for (int i = 0; i < thumb_n; i++) if (thumb_keys[i] == k) { thumb_keys[i] = thumb_keys[--thumb_n]; break; }
}

static void mkdirs(const char *path) {
    char p[PATH_MAX];
    snprintf(p, sizeof p, "%s", path);
    for (char *s = p + 1; *s; s++) if (*s == '/') { *s = 0; mkdir(p, 0700); *s = '/'; }
    mkdir(p, 0700);
}

/* fd: the file, already open and looked at (real, st), or -1 to open it here. src: what the event names it by */
static const char *thumb_of(const char *real, const struct stat *st, int size, int fd, const char *src, char *out, size_t n);

/* A file on another computer (GitHub #698) is opened and looked at by a worker (fsasync.c), and its thumbnail, or that there is none,
 * always comes with the event */
typedef struct { int size; char path[]; } FarThumb;
/* where each one's thumbnail goes, known from the last time: whoever shows it asks again and again (sdk/thumbcache.js), and has it at
 * once, while the file is looked at again every FAR_AGAIN_MS at the most */
#define FAR_KNOWN 1024
#define FAR_AGAIN_MS 30000
static struct { uint64_t key; double at; char *out; } far_known[FAR_KNOWN];
static uint64_t far_key(const char *path, int size) { return (key64(path) ^ (uint64_t)size) * 1099511628211ull | 1; }
static void thumb_event(const char *src, const char *thumb) {
    char a[PATH_MAX * 2 + 8], b[PATH_MAX * 2 + 8];
    media_json_str(a, sizeof a, src);
    media_json_str(b, sizeof b, thumb);
    media_event(0, "thumb", "{\"src\":%s,\"thumb\":%s}", a, b);
}
static void far_thumb(void *ud, FsaResult *r) {
    FarThumb *t = ud;
    struct stat st;
    char out[PATH_MAX];
    const char *have = NULL;
    int fd = r->made ? r->made->fd : -1;
    if (fd >= 0 && r->made->real && fsops_allowed(r->made->real) && !fsfar_fstat(fd, &st)) {
        r->made->fd = -1;
        out[0] = 0;
        have = thumb_of(r->made->real, &st, t->size, fd, t->path, out, sizeof out);
        uint64_t k = far_key(t->path, t->size);
        free(far_known[k % FAR_KNOWN].out);
        far_known[k % FAR_KNOWN].out = out[0] ? strdup(out) : NULL;
        far_known[k % FAR_KNOWN].key = k;
        far_known[k % FAR_KNOWN].at = now_ms();
    }
    /* one that didn't answer isn't a file without a thumbnail: it's asked again */
    if (have || (fd < 0 && !(r->json && strstr(r->json, "share.notResponding")))) thumb_event(t->path, have ? have : "");
    free(t);
}

const char *media_thumb(const char *path, int size, char *out, size_t n) {
    char real[PATH_MAX];
    struct stat st;
    if (size < 16) size = 16;
    if (size > 1024) size = 1024;
    char full[PATH_MAX * 2];
    if (!path || !*path) return NULL;
    if (path[0] == '/') snprintf(full, sizeof full, "%s", path); else snprintf(full, sizeof full, "%s/%s", media_home(), path);
    if (fsfar_mount(full, NULL, 0)) {
        char err[256];
        uint64_t k = far_key(path, size), i = k % FAR_KNOWN;
        const char *have = NULL;
        if (far_known[i].key == k && far_known[i].out) {
            snprintf(out, n, "%s", far_known[i].out);
            have = access(out, R_OK) ? NULL : out;
            if (now_ms() - far_known[i].at < FAR_AGAIN_MS) return have;
            far_known[i].at = now_ms();
        }
        if (fsfar_refused(full)) return have;
        FarThumb *t = malloc(sizeof *t + strlen(path) + 1);
        if (!t) return have;
        t->size = size;
        strcpy(t->path, path);
        if (fsasync_submit_read(full, FSR_FILE, 0, far_thumb, t, err, sizeof err) < 0) free(t);
        return have;
    }
    if (!realpath(full, real) || !fsops_allowed(real) || stat(real, &st) || !S_ISREG(st.st_mode)) return NULL;
    return thumb_of(real, &st, size, -1, real, out, n);
}

static const char *thumb_of(const char *real, const struct stat *is, int size, int in, const char *src, char *out, size_t n) {
    const struct stat st = *is;
#define NO_THUMB(v) do { fsfar_close(in); return v; } while (0)
    if (safelist_dev(st.st_dev)) NO_THUMB(NULL);       /* a picture of what is in a safe is never written outside it */
    char key[PATH_MAX + 64];
    snprintf(key, sizeof key, "%s\n%lld\n%lld\n%d", real, (long long)st.st_mtime, (long long)st.st_size, size);
    uint8_t h[32];
    sha256(key, strlen(key), h);
    char dir[PATH_MAX];
    snprintf(dir, sizeof dir, "%s/.cache/lordos/thumbs", media_home());
    char hex[33];
    for (int i = 0; i < 16; i++) snprintf(hex + i * 2, 3, "%02x", h[i]);
    snprintf(out, n, "%s/%s.png", dir, hex);
    if (!access(out, R_OK)) NO_THUMB(out);
    uint64_t k = key64(out);
    for (int i = 0; i < thumb_n; i++) if (thumb_keys[i] == k) NO_THUMB(NULL);  /* requested or failed */
    if (thumb_n >= THUMB_TRACK) NO_THUMB(NULL);
    mkdirs(dir);
    if (in < 0 && (in = media_open_input(real, NULL, 0)) < 0) return NULL;
    char tmp[PATH_MAX + 64];
    snprintf(tmp, sizeof tmp, "%.*s/.%s.%d.part", PATH_MAX - 64, dir, hex, (int)getpid());
    int o = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (o < 0) NO_THUMB(NULL);
#undef NO_THUMB
    thumb_keys[thumb_n++] = k;
    int fds[2] = { in, o };
    /* params carries the source path only for the event (it's not sent to the helper) */
    media_job(1, MW_THUMB, JP_THUMB, fds, 2, size, 0, src, tmp, out, 0);
    return NULL;
}

/* ---- cameras ---- */

/* The real cameras as JSON objects separated by commas, from json[o] (no brackets, no LordOS Studio entry): opens every
 * /dev/video* and asks VIDIOC_QUERYCAP (60-70 ms with two webcams: a USB camera wakes up to answer). Touches no
 * lord-server state, so media_cameras_async runs it on a worker. Returns the new length; *any: one was written. */
static size_t scan_cameras(char *json, size_t n, size_t o, int *any) {
    int first = 1;
    for (int i = 0; i < 64 && o + 300 < n; i++) {
        char dev[32];
        snprintf(dev, sizeof dev, "/dev/video%d", i);
        int fd = capgate_video_open(dev, O_RDONLY | O_NONBLOCK);    /* none on a QA desktop (sec/capgate.h) */
        if (fd < 0) continue;
        struct v4l2_capability cap;
        memset(&cap, 0, sizeof cap);
        if (ioctl(fd, VIDIOC_QUERYCAP, &cap) == 0) {
            uint32_t caps = (cap.capabilities & V4L2_CAP_DEVICE_CAPS) ? cap.device_caps : cap.capabilities;
            /* LordOS Studio's own loopback is its "studio" entry, never a real camera; Android's are what Android reads */
            if ((caps & V4L2_CAP_VIDEO_CAPTURE) && (caps & V4L2_CAP_STREAMING) && !mstudio_is_loopback_card((const char *)cap.card) &&
                !droidcam_card_is_android((const char *)cap.card)) {
                char name[80], bus[80];
                media_json_str(name, sizeof name, (const char *)cap.card);
                media_json_str(bus, sizeof bus, (const char *)cap.bus_info);
                o += (size_t)snprintf(json + o, n - o, "%s{\"device\":\"%s\",\"name\":%s,\"bus\":%s}", first ? "" : ",", dev, name, bus);
                first = 0;
            }
        }
        close(fd);
    }
    *any = !first;
    return o;
}

int media_cameras(char *json, size_t n) {
    size_t o = 0;
    int any = 0;
    o += (size_t)snprintf(json + o, n - o, "[");
    o = scan_cameras(json, n, o, &any);
    /* LordOS Studio: one more camera, over the real ones (docs/CAMERA-STUDIO-PLAN.md) */
    if (any && o + 200 < n) { mstudio_camera_entry(json + o, n - o, 0); o += strlen(json + o); }
    snprintf(json + o, n - o, "]");
    return 0;
}

/* on an fsasync worker: { "cameras": [ ...as media_cameras ] }; studio: LordOS Studio's entry, made on the main thread
 * (mstudio's state is the main thread's), "" for none */
#define CAMERAS_JSON 8192
static char *cameras_job(const char *studio) {
    char *json = malloc(CAMERAS_JSON);
    if (!json) return NULL;
    int any = 0;
    size_t o = (size_t)snprintf(json, CAMERAS_JSON, "{\"cameras\":[");
    o = scan_cameras(json, CAMERAS_JSON, o, &any);
    if (any && studio[0] && o + strlen(studio) + 8 < CAMERAS_JSON) o += (size_t)snprintf(json + o, CAMERAS_JSON - o, ",%s", studio);
    snprintf(json + o, CAMERAS_JSON - o, "]}");
    return json;
}

int media_cameras_async(char *err, size_t errlen) {
    char studio[256];
    mstudio_camera_entry(studio, sizeof studio, 1);
    return fsasync_submit_fn(cameras_job, studio, err, errlen);
}

/* ---- main loop ---- */

int media_pollfds(struct pollfd *p, int max) {
    int n = 0;
    for (int i = 0; i < 2 && n < max; i++) if (workers[i].sock >= 0) p[n++] = (struct pollfd){ workers[i].sock, POLLIN, 0 };
    int hw = hwdec_pollfd();                   /* the hardware decoding probe (hwdec.c), once per boot */
    if (hw >= 0 && n < max) p[n++] = (struct pollfd){ hw, POLLIN, 0 };
    for (int i = 0; i < MEDIA_MAX_SRC && n < max; i++) if (srcs[i].used && srcs[i].sock >= 0) p[n++] = (struct pollfd){ srcs[i].sock, POLLIN, 0 };
    for (int i = 0; i < MEDIA_MAX_SRC && n < max; i++) {
        if (!srcs[i].used) continue;
        MAudio *as[2] = { srcs[i].audio, srcs[i].mic };
        for (int k = 0; k < 2 && n < max; k++) {
            short ev;
            int fd = maudio_pollfd(as[k], &ev);
            if (fd >= 0) p[n++] = (struct pollfd){ fd, ev, 0 };
        }
    }
    return n;
}

void media_dispatch(const struct pollfd *p, int n) {
    for (int k = 0; k < n; k++) {
        if (!p[k].revents) continue;
        int fd = p[k].fd;
        if (fd == hwdec_pollfd()) { hwdec_dispatch(); continue; }
        for (int i = 0; i < 2; i++) if (workers[i].sock == fd) worker_dispatch(i);
        for (int i = 0; i < MEDIA_MAX_SRC; i++) {
            if (!srcs[i].used) continue;
            if (srcs[i].sock == fd) { src_dispatch(&srcs[i]); continue; }
            short ev;
            if (srcs[i].audio && maudio_pollfd(srcs[i].audio, &ev) == fd) maudio_service(srcs[i].audio);
            if (srcs[i].used && srcs[i].mic && maudio_pollfd(srcs[i].mic, &ev) == fd) maudio_service(srcs[i].mic);
        }
    }
    reap();
}

void media_shutdown(void) {
    ending = 1;                         /* the session's files are waited for before this (fsasync_finish): here, at once */
    for (int i = 0; i < MEDIA_MAX_SRC; i++) if (srcs[i].used) { srcs[i].closing = 0; srcs[i].state = MS_DONE; media_src_close(&srcs[i]); }
    for (int i = 0; i < MEDIA_MAX_SRC; i++) if (srcs[i].used) { drop_helper(&srcs[i], 2000); srcs[i].used = 0; }
    for (int b = 0; b < 2; b++) {
        while (queue[b]) { Job *j = queue[b]; queue[b] = j->next; if (j->tmp) unlink(j->tmp); job_free(j); }
        queue_tail[b] = NULL;
        queued[b] = 0;
        if (workers[b].cur) { if (workers[b].cur->tmp) unlink(workers[b].cur->tmp); job_free(workers[b].cur); workers[b].cur = NULL; }
        workers[b].deadline = 0;
        if (workers[b].sock >= 0) { close(workers[b].sock); workers[b].sock = -1; bury(workers[b].pid, 1000); }
    }
    thumb_n = 0;
    hwdec_shutdown();
    media_events(NULL);
    ending = 0;
}
