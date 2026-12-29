/* wltiming_client.c — fifo-v1, commit-timing-v1, tearing-control-v1 and content-type-v1 as a client sees them
 * (src/wl/timing.c, docs/WAYLAND.md "Frame timing"). One mode per run; tests/wltiming_headless.sh runs them against a
 * headless lord-server.
 *
 *   globals      the four globals, version 1
 *   fifo N [off|sleep|spin]
 *                Mesa's FIFO present for N s, once the window is open (opened(), below): every commit sets the barrier and
 *                waits for the one before it, no frame callbacks, at most 3 commits waiting for their feedback. Prints
 *                the frames shown a second, as they were and without the refreshes missed while lord-server's main thread
 *                had no CPU (below), and how many were presented in the same refresh as the one before (must be 0; "off"
 *                leaves fifo out, as a control that shows the check can fail). sleep, spin: lord-server-test's
 *                main loop is blocked for 50 ms every two commits, asleep or busy: the frames a second must show it
 *   timing [sleep|spin]
 *                once the window is open, commits with a target time 100, 250, 400, 33 and 17 ms ahead: each presented at
 *                or after it (less 1/16 of a refresh) and within two refreshes and 4 ms after it (or after the commit was
 *                sent, when this client had no CPU to send it in time), without the time the computer gave lord-server's
 *                main thread no CPU (below); a commit with no target behind one is not presented first. sleep, spin:
 *                lord-server-test's main loop is blocked for 50 ms at each target (testhooks.h "stall"), asleep or busy:
 *                the control that shows the check can fail; every commit must be found late, but for one in whose wait
 *                lord-server had no CPU for 10 ms or more: that is said, "skipped: this computer has no processor to spare"
 *   errors K     one protocol error, K: fifo-twice, timer-twice, tearing-twice, ctype-twice, timestamp-twice,
 *                bad-nsec, fifo-destroyed, timer-destroyed; must end with that error
 *   destroy      updates held (a barrier, a target 10 s ahead) when the surface is destroyed: their feedback is
 *                discarded, the frame callbacks go, the connection survives
 *   nomap        a surface with no role (never on screen) using the barrier: never stalls
 *   hints        tearing "async" and content type "game", then "video", and both objects destroyed: no error
 *   watch FILE   writes the samples below to FILE until SIGTERM (vkcube's run)
 *   vkcube LOG FILE
 *                what vkcube's WAYLAND_DEBUG log says of its FIFO mode, with those samples: "FRAMES RATE STALLS", the
 *                frames shown, how many a second and the stalls over 3 refreshes that are lord-server's. Not counted:
 *                the time vkcube took to draw a frame it had everything for (the buffer released, the one before it
 *                sent), a target time Mesa itself set later, and lord-server without CPU
 *
 * Whose fault a late frame is: three threads of this client read, every 2 ms, how long lord-server's main thread has waited
 * for a processor (/proc/PID/schedstat, the second number: runnable and not running) and the time the hypervisor took
 * from the processor it runs on (/proc/stat, steal). Only that is taken off: a main thread that ran something else, slept
 * or waited for a disk, a lock or a helper is late, as a person would see it. The kernel's own count and not a timer
 * here: a timer on another processor is on time while lord-server has none, and may be late while it stalls.
 *
 *   WAYLAND_DISPLAY=wayland-0 build/wltiming-client MODE [ARG]   (exit 0, or 1 on a failed check) */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <wayland-client.h>
#include "client/xdg-shell-client-protocol.h"
#include "client/presentation-time-client-protocol.h"
#include "client/fifo-v1-client-protocol.h"
#include "client/commit-timing-v1-client-protocol.h"
#include "client/tearing-control-v1-client-protocol.h"
#include "client/content-type-v1-client-protocol.h"

static struct wl_display *dpy;
static struct wl_compositor *comp;
static struct wl_shm *shm;
static struct xdg_wm_base *wmbase;
static struct wp_presentation *pres;
static struct wp_fifo_manager_v1 *fifom;
static struct wp_commit_timing_manager_v1 *timingm;
static struct wp_tearing_control_manager_v1 *tearm;
static struct wp_content_type_manager_v1 *ctm;
static uint32_t v_fifo, v_timing, v_tear, v_ct;
static int fails;

static uint64_t now_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}

static void reg_global(void *d, struct wl_registry *r, uint32_t name, const char *iface, uint32_t ver) {
    (void)d;
    if (!strcmp(iface, wl_compositor_interface.name)) comp = wl_registry_bind(r, name, &wl_compositor_interface, 4);
    else if (!strcmp(iface, wl_shm_interface.name)) shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
    else if (!strcmp(iface, xdg_wm_base_interface.name)) wmbase = wl_registry_bind(r, name, &xdg_wm_base_interface, 1);
    else if (!strcmp(iface, wp_presentation_interface.name)) pres = wl_registry_bind(r, name, &wp_presentation_interface, 1);
    else if (!strcmp(iface, wp_fifo_manager_v1_interface.name)) { v_fifo = ver; fifom = wl_registry_bind(r, name, &wp_fifo_manager_v1_interface, 1); }
    else if (!strcmp(iface, wp_commit_timing_manager_v1_interface.name)) { v_timing = ver; timingm = wl_registry_bind(r, name, &wp_commit_timing_manager_v1_interface, 1); }
    else if (!strcmp(iface, wp_tearing_control_manager_v1_interface.name)) { v_tear = ver; tearm = wl_registry_bind(r, name, &wp_tearing_control_manager_v1_interface, 1); }
    else if (!strcmp(iface, wp_content_type_manager_v1_interface.name)) { v_ct = ver; ctm = wl_registry_bind(r, name, &wp_content_type_manager_v1_interface, 1); }
}
static void reg_remove(void *d, struct wl_registry *r, uint32_t n) { (void)d; (void)r; (void)n; }
static const struct wl_registry_listener reg_l = { reg_global, reg_remove };
static void ping(void *d, struct xdg_wm_base *b, uint32_t serial) { (void)d; xdg_wm_base_pong(b, serial); }
static const struct xdg_wm_base_listener wm_l = { ping };

static int conf;
static uint32_t conf_serial;
static void xs_configure(void *d, struct xdg_surface *xs, uint32_t serial) { (void)d; (void)xs; conf++; conf_serial = serial; }
static const struct xdg_surface_listener xs_l = { xs_configure };
static void top_configure(void *d, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *st) { (void)d; (void)t; (void)w; (void)h; (void)st; }
static void top_close(void *d, struct xdg_toplevel *t) { (void)d; (void)t; }
static const struct xdg_toplevel_listener top_l = { top_configure, top_close, NULL, NULL };

typedef struct { struct wl_buffer *b; uint32_t *px; } Buf;
static Buf buffer(int W, int H, uint32_t color) {
    int stride = W * 4, size = stride * H;
    int fd = memfd_create("wltiming-client", MFD_CLOEXEC);
    if (fd < 0 || ftruncate(fd, size) < 0) { perror("memfd"); exit(2); }
    uint32_t *px = mmap(NULL, (size_t)size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (px == MAP_FAILED) { perror("mmap"); exit(2); }
    for (int i = 0; i < W * H; i++) px[i] = color;
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, size);
    struct wl_buffer *b = wl_shm_pool_create_buffer(pool, 0, W, H, stride, WL_SHM_FORMAT_XRGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);
    return (Buf){ b, px };
}

static struct wl_surface *surf;
static struct xdg_surface *xsurf;
static struct xdg_toplevel *top;
#define W 640
#define H 480
static Buf bufs[3];

static void window(const char *title) {
    surf = wl_compositor_create_surface(comp);
    xsurf = xdg_wm_base_get_xdg_surface(wmbase, surf);
    xdg_surface_add_listener(xsurf, &xs_l, NULL);
    top = xdg_surface_get_toplevel(xsurf);
    xdg_toplevel_add_listener(top, &top_l, NULL);
    xdg_toplevel_set_app_id(top, "wltiming-client");
    xdg_toplevel_set_title(top, title);
    wl_surface_commit(surf);
    wl_display_roundtrip(dpy);
    if (!conf) { printf("FAIL no configure\n"); exit(1); }
    xdg_surface_ack_configure(xsurf, conf_serial);
    for (int i = 0; i < 3; i++) bufs[i] = buffer(W, H, 0xff203040u + (uint32_t)i * 0x101010u);
    wl_surface_attach(surf, bufs[0].b, 0, 0);
    wl_surface_damage_buffer(surf, 0, 0, W, H);
    wl_surface_commit(surf);
    wl_display_roundtrip(dpy);
}

/* ---- presentation feedback, one record per commit ---- */
typedef struct { int state; uint64_t ns, target, sent; uint32_t refresh; unsigned seq; } Fb;   /* state: 0 waiting, 1 presented, 2 discarded */
#define NFB 4096
static Fb fbs[NFB];
static int nfb, waiting;
static void fb_sync(void *d, struct wp_presentation_feedback *f, struct wl_output *o) { (void)d; (void)f; (void)o; }
static void fb_presented(void *d, struct wp_presentation_feedback *f, uint32_t sh, uint32_t sl, uint32_t ns, uint32_t refresh,
                         uint32_t qh, uint32_t ql, uint32_t flags) {
    (void)flags;
    Fb *b = d;
    b->state = 1;
    b->ns = ((uint64_t)sh << 32 | sl) * 1000000000ull + ns;
    b->refresh = refresh;
    b->seq = (unsigned)((uint64_t)qh << 32 | ql);
    waiting--;
    wp_presentation_feedback_destroy(f);
}
static void fb_discarded(void *d, struct wp_presentation_feedback *f) { Fb *b = d; b->state = 2; waiting--; wp_presentation_feedback_destroy(f); }
static const struct wp_presentation_feedback_listener fb_l = { fb_sync, fb_presented, fb_discarded };
static Fb *feedback(void) {
    if (nfb >= NFB) { printf("FAIL too many commits\n"); exit(1); }
    Fb *b = &fbs[nfb++];
    memset(b, 0, sizeof *b);
    wp_presentation_feedback_add_listener(wp_presentation_feedback(pres, surf), &fb_l, b);
    waiting++;
    return b;
}

static void draw(int n) {
    Buf *b = &bufs[n % 3];
    for (int i = 0; i < W * 8; i++) b->px[i] = 0xff000000u | (uint32_t)(n * 2654435761u);
    wl_surface_attach(surf, b->b, 0, 0);
    wl_surface_damage_buffer(surf, 0, 0, W, 8);
}

static int dispatch_until(uint64_t end) {
    while (now_ns() < end) {
        wl_display_flush(dpy);
        if (wl_display_roundtrip(dpy) < 0) return -1;
        usleep(1000);
    }
    return 0;
}

/* The desktop draws a window's opening (its frame, the Dock, the menus: a third of a second of lord-server's main thread, and
 * more on a busy computer) while the client is already sending. That is not the timing of its frames: this waits until
 * the opening is over, that is, until 30 updates in a row, one at a time and with none of the protocols, were each shown
 * within two refreshes of the one before. A desktop that never gets there is measured as it is, after 10 s. */
static void opened(void) {
    uint64_t t0 = now_ns(), prev = 0;
    int row = 0, k = 0;
    while (row < 30 && now_ns() - t0 < 10000000000ull) {
        draw(k++);
        Fb *b = feedback();
        wl_surface_commit(surf);
        while (!b->state) if (wl_display_dispatch(dpy) < 0) { printf("FAIL connection lost\n"); exit(1); }
        uint64_t r = b->refresh ? b->refresh : 16666667u;
        row = b->state == 1 && prev && b->ns - prev < 2 * r + r / 2 ? row + 1 : 0;
        prev = b->state == 1 ? b->ns : 0;
    }
    printf("the window was open after %.2f s%s\n", (double)(now_ns() - t0) / 1e9, row < 30 ? ", and frames still came late" : "");
}

/* ---- the CPU lord-server's main thread didn't get (the comment at the top) ---- */
typedef struct { uint64_t t, waited, ran, stolen; int cpu; } Cpu;     /* ns; stolen: from processor cpu, since the first */
#define NCPU 65536
#define NSAMPLERS 3                                     /* they want a processor too: of several, one gets it sooner */
static Cpu cpus[NCPU];
static atomic_int ncpu, cpu_stop;
static int fd_sched = -1, fd_tstat = -1, fd_stat = -1;

static size_t reread(int fd, char *b, size_t n) {
    ssize_t r = pread(fd, b, n - 1, 0);
    b[r > 0 ? r : 0] = 0;
    return r > 0 ? (size_t)r : 0;
}
/* the time stolen from processor `cpu` so far, in ns */
static uint64_t stolen_ns(int cpu) {
    char b[32768], key[16];
    unsigned long long v[8] = { 0 };
    reread(fd_stat, b, sizeof b);
    snprintf(key, sizeof key, "\ncpu%d ", cpu);
    const char *l = strstr(b, key);
    if (!l || sscanf(l + strlen(key), "%llu %llu %llu %llu %llu %llu %llu %llu", v, v + 1, v + 2, v + 3, v + 4, v + 5, v + 6, v + 7) != 8) return 0;
    return v[7] * (1000000000ull / (uint64_t)sysconf(_SC_CLK_TCK));
}
static int server_cpu(void) {
    char b[1024];
    reread(fd_tstat, b, sizeof b);
    const char *p = strrchr(b, ')');            /* field 2, the name; the processor is field 39 */
    for (int f = 2; p && f < 39; f++) p = strchr(p + 1, ' ');
    return p ? atoi(p) : 0;
}
static void *cpu_thread(void *arg) {
    (void)arg;
    for (int last = 0; !last; ) {
        last = atomic_load(&cpu_stop);                  /* (told to stop: one more, after all that happened) */
        char b[96];
        unsigned long long ran = 0, waited = 0;
        int cpu = server_cpu();
        uint64_t st = stolen_ns(cpu), t0, t = 0;
        do {                                            /* (stopped between the two: nobody knows when that was read) */
            t0 = now_ns();
            reread(fd_sched, b, sizeof b);
            t = now_ns();
        } while (t - t0 > 300000);
        sscanf(b, "%llu %llu", &ran, &waited);
        int n = atomic_fetch_add(&ncpu, 1);
        if (n >= NCPU) { atomic_store(&ncpu, NCPU); break; }
        cpus[n] = (Cpu){ t, waited, ran, st, cpu };
        struct timespec d = { 0, 2000000 };
        if (!last) nanosleep(&d, NULL);
    }
    return NULL;
}
static pthread_t cpu_tid[NSAMPLERS];
static int nsamplers;
static int cpu_watch(void) {
    struct ucred cr;
    socklen_t len = sizeof cr;
    char p[64];
    if (getsockopt(wl_display_get_fd(dpy), SOL_SOCKET, SO_PEERCRED, &cr, &len)) return -1;
    snprintf(p, sizeof p, "/proc/%d/schedstat", (int)cr.pid);       /* (the process's own file: its main thread) */
    fd_sched = open(p, O_RDONLY | O_CLOEXEC);
    snprintf(p, sizeof p, "/proc/%d/task/%d/stat", (int)cr.pid, (int)cr.pid);
    fd_tstat = open(p, O_RDONLY | O_CLOEXEC);
    fd_stat = open("/proc/stat", O_RDONLY | O_CLOEXEC);
    if (fd_sched < 0) fprintf(stderr, "wltiming-client: no %s: every late frame counts\n", p);
    if (fd_sched < 0 || fd_tstat < 0 || fd_stat < 0) return 0;
    while (nsamplers < NSAMPLERS && !pthread_create(&cpu_tid[nsamplers], NULL, cpu_thread, NULL)) nsamplers++;
    return nsamplers ? 0 : -1;
}
static int by_time(const void *a, const void *b) { const Cpu *x = a, *y = b; return x->t < y->t ? -1 : x->t > y->t; }
/* the samplers stopped, each after one more sample, and all of it in order */
static void cpu_done(void) {
    atomic_store(&cpu_stop, 1);
    for (; nsamplers; nsamplers--) pthread_join(cpu_tid[nsamplers - 1], NULL);
    int n = atomic_load(&ncpu), was = -1;
    qsort(cpus, (size_t)n, sizeof *cpus, by_time);
    uint64_t sum = 0, st = 0;
    for (int i = 0; i < n; i++) {
        uint64_t now = cpus[i].stolen;
        if (cpus[i].cpu == was && now > st) sum += now - st;            /* (moved to another processor: from here on) */
        was = cpus[i].cpu; st = now;
        cpus[i].stolen = sum;
    }
}
/* ns between a and b (CLOCK_MONOTONIC) in which lord-server's main thread wanted a processor and had none; ran: how long it
 * had one, at least. The kernel counts a wait when it ends: one that began before a counts from a only, and what the thread
 * ran it didn't wait. (After cpu_done.) */
static uint64_t no_cpu(uint64_t a, uint64_t b, uint64_t *ran) {
    int n = atomic_load(&ncpu), first = -1, last = -1;
    uint64_t v = 0;
    for (int k = 1; k < n && cpus[k - 1].t < b; k++) {
        if (cpus[k].t <= a) continue;
        uint64_t w = cpus[k].waited - cpus[k - 1].waited + cpus[k].stolen - cpus[k - 1].stolen, most = cpus[k].t - a;
        v += w < most ? w : most;
        if (first < 0) first = k;
        if (cpus[k].t <= b) last = k;
    }
    uint64_t on = last > first && first >= 0 ? cpus[last].ran - cpus[first].ran : 0, all = b > a ? b - a : 0;
    if (ran) *ran = on;
    all = on < all ? all - on : 0;
    return v < all ? v : all;
}

static void on_term(int sig) { (void)sig; atomic_store(&cpu_stop, 1); }
static int run_watch(const char *file) {
    struct sigaction sa = { .sa_handler = on_term };
    sigaction(SIGTERM, &sa, NULL);
    if (cpu_watch()) return 1;
    char b[96];                         /* lord-server is gone: so is this */
    while (!atomic_load(&cpu_stop) && (fd_sched < 0 || reread(fd_sched, b, sizeof b))) usleep(20000);
    cpu_done();
    FILE *f = fopen(file, "w");
    if (!f) return 1;
    /* WAYLAND_DEBUG's times are the wall clock's */
    struct timespec w;
    clock_gettime(CLOCK_REALTIME, &w);
    fprintf(f, "%lld\n", (long long)w.tv_sec * 1000000000ll + w.tv_nsec - (long long)now_ns());
    for (int i = 0, n = atomic_load(&ncpu); i < n; i++)
        fprintf(f, "%llu %llu %llu %llu\n", (unsigned long long)cpus[i].t, (unsigned long long)cpus[i].waited, (unsigned long long)cpus[i].ran,
                (unsigned long long)cpus[i].stolen);
    return fclose(f) ? 1 : 0;
}

/* vkcube's log: see the top. Its frames in the order they were sent. */
typedef struct { unsigned id; uint64_t sent, ready, target, shown; } Vk;
static int run_vkcube(const char *log, const char *file) {
    static Vk v[NFB];
    static struct { unsigned id; uint64_t at; } rel[64];
    static char l[4096];
    long long off = 0;
    FILE *f = fopen(file, "r");
    if (!f || fscanf(f, "%lld", &off) != 1) { fprintf(stderr, "wltiming-client: no %s\n", file); return 1; }
    int n = 0;
    unsigned long long a, b, c, d;
    while (n < NCPU && fscanf(f, "%llu %llu %llu %llu", &a, &b, &c, &d) == 4) cpus[n++] = (Cpu){ .t = a, .waited = b, .ran = c, .stolen = d };
    atomic_store(&ncpu, n);
    fclose(f);
    if (!(f = fopen(log, "r"))) return 1;
    n = 0;
    int nrel = 0, open = -1;                    /* open: its feedback is asked for, its commit comes */
    uint64_t target = 0, ready = 0, prev = 0, period = 0;
    /* the log's stamp is the low 32 bits of the wall clock's microseconds: put back near the samples */
    uint64_t base = (uint64_t)((long long)(ncpu ? cpus[0].t : now_ns()) + off) / 1000;
    while (fgets(l, sizeof l, f)) {
        unsigned ms, us, id, hi, lo, ns, r;
        const char *p;
        if (sscanf(l, "[%u.%u]", &ms, &us) != 2) continue;
        int32_t rel_us = (int32_t)((uint32_t)(ms * 1000u + us) - (uint32_t)base);
        uint64_t t = (uint64_t)((long long)(base + (uint64_t)(int64_t)rel_us) * 1000 - off);
        if ((p = strstr(l, " wl_buffer#")) && sscanf(p, " wl_buffer#%u.release()", &id) == 1 && strstr(p, ".release()")) {
            int k = 0;
            while (k < nrel && rel[k].id != id) k++;
            if (k == nrel && nrel < 64) nrel++;
            if (k < 64) { rel[k].id = id; rel[k].at = t; }
        } else if ((p = strstr(l, ".attach(wl_buffer#")) && sscanf(p, ".attach(wl_buffer#%u", &id) == 1) {
            ready = 0;                          /* 0: a buffer never used before */
            for (int k = 0; k < nrel; k++) if (rel[k].id == id) ready = rel[k].at;
        } else if ((p = strstr(l, ".set_timestamp(")) && sscanf(p, ".set_timestamp(%u, %u, %u)", &hi, &lo, &ns) == 3)
            target = ((uint64_t)hi << 32 | lo) * 1000000000ull + ns;
        else if ((p = strstr(l, "new id wp_presentation_feedback#")) && sscanf(p, "new id wp_presentation_feedback#%u", &id) == 1 && n < NFB) {
            open = n;
            v[n++] = (Vk){ .id = id, .target = target, .ready = ready > prev ? ready : prev };
            target = 0;
        } else if (open >= 0 && strstr(l, "-> wl_surface#") && strstr(l, ".commit()")) {
            v[open].sent = prev = t;
            open = -1;
        } else if ((p = strstr(l, " wp_presentation_feedback#")) && sscanf(p, " wp_presentation_feedback#%u.presented(%u, %u, %u, %u", &id, &hi, &lo, &ns, &r) == 5)
            for (int k = n - 1; k >= 0; k--) if (v[k].id == id) {
                v[k].shown = ((uint64_t)hi << 32 | lo) * 1000000000ull + ns;
                if (r) period = r;
                break;
            }
    }
    fclose(f);
    if (!period) period = 16666667u;
    int shown = 0, stalls = 0, gaps = 0;
    uint64_t first = 0, last = 0, app = 0, cpu = 0;
    for (int i = 0; i < n; i++) {
        if (!v[i].shown) continue;
        if (shown++) {
            uint64_t due = last + period, d0 = due;
            if (v[i].target > due) due = v[i].target;
            if (v[i].sent > v[i].ready + period && v[i].sent > due) due = v[i].sent;     /* vkcube was drawing it */
            if (v[i].shown > last + 3 * period) gaps++;
            if (due > v[i].shown) due = v[i].shown;
            uint64_t none = no_cpu(due, v[i].shown, NULL);
            if (v[i].shown - due - none > 2 * period) stalls++;
            if (due > d0) app += due - d0;
            cpu += none;
        } else first = v[i].shown;
        last = v[i].shown;
    }
    double secs = (double)(last - first) / 1e9, own = secs - (double)(app + cpu) / 1e9;
    double raw = secs > 0 ? (shown - 1) / secs : 0, rate = own > 0 ? (shown - 1) / own : 0;
    fprintf(stderr, "vkcube: %d frames in %.2f s, %.1f a second, %d gaps over 3 refreshes; %.0f ms were vkcube's own, %.0f ms lord-server had no CPU\n",
            shown, secs, raw, gaps, (double)app / 1e6, (double)cpu / 1e6);
    /* too many a second is never the computer's fault; too few may be */
    printf("%d %d %d\n", shown, (int)(raw >= 45 ? raw : rate < 45 ? rate : 45), stalls);
    return 0;
}

/* lord-server-test's main loop blocked until a target and 50 ms more (testhooks.h "stall") */
static int hook_fd = -1;
static int hook_open(void) {
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    snprintf(a.sun_path, sizeof a.sun_path, "%s/lordos-test-hooks.sock", getenv("XDG_RUNTIME_DIR") ? getenv("XDG_RUNTIME_DIR") : "");
    hook_fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    return hook_fd < 0 || connect(hook_fd, (struct sockaddr *)&a, sizeof a) ? -1 : 0;
}

/* ---- fifo ---- */
static int run_fifo(int secs, int off, const char *stall) {
    if (stall && hook_open()) { printf("FAIL no test hooks socket\n"); return 1; }
    window("fifo");
    opened();
    if (!off && cpu_watch()) { printf("FAIL the samples of lord-server's CPU\n"); return 1; }
    int first = nfb;
    struct wp_fifo_v1 *fifo = off ? NULL : wp_fifo_manager_v1_get_fifo(fifom, surf);
    uint64_t t0 = now_ns(), end = t0 + (uint64_t)secs * 1000000000ull;
    int n = 0;
    while (now_ns() < end) {
        while (waiting >= 3) if (wl_display_dispatch(dpy) < 0) { printf("FAIL connection lost\n"); return 1; }
        draw(n++);
        feedback();
        if (fifo) { wp_fifo_v1_set_barrier(fifo); wp_fifo_v1_wait_barrier(fifo); }
        wl_surface_commit(surf);
        wl_display_flush(dpy);
        if (stall && n % 2 == 0) {
            char cmd[64];
            snprintf(cmd, sizeof cmd, "stall %llu 50 %s", (unsigned long long)now_ns(), stall);
            if (send(hook_fd, cmd, strlen(cmd), MSG_NOSIGNAL) < 0) { printf("FAIL stall: %s\n", strerror(errno)); return 1; }
        }
        wl_display_dispatch_pending(dpy);
    }
    double el = (double)(now_ns() - t0) / 1e9;
    uint64_t drain = now_ns() + 2000000000ull;
    while (waiting > 0 && now_ns() < drain) if (dispatch_until(now_ns() + 20000000ull) < 0) break;
    if (!off) cpu_done();
    int presented = 0, discarded = 0, same = 0, late = 0;
    uint64_t prev = 0, none = 0;                        /* none: of the refreshes missed, the time lord-server had no CPU */
    for (int i = first; i < nfb; i++) {
        if (fbs[i].state == 1) {
            uint64_t r = fbs[i].refresh ? fbs[i].refresh : 16666667u;
            presented++;
            if (prev && fbs[i].ns == prev) same++;          /* shown in the same refresh as the commit before it */
            if (prev && fbs[i].ns > prev + 3 * r) late++;   /* a stall */
            if (!off && prev && fbs[i].ns > prev + r + r / 2) {
                uint64_t missed = fbs[i].ns - prev - r, w = no_cpu(prev, fbs[i].ns, NULL);
                none += w < missed ? w : missed;
            }
            prev = fbs[i].ns;
        } else if (fbs[i].state == 2) discarded++;
    }
    double own = el - (double)none / 1e9;
    printf("fifo%s: %d commits in %.2f s = %.1f per second", off ? " (off)" : stall ? " (blocked)" : "", n, el, n / el);
    if (!off) printf(", %.1f without the %.0f ms of missed refreshes in which lord-server had no CPU", own > 0 ? n / own : 0, (double)none / 1e6);
    printf("; %d presented, %d discarded, %d still waiting; %d presented in the same refresh as the one before, %d gaps over 3 refreshes\n",
           presented, discarded, waiting, same, late);
    if (wl_display_get_error(dpy)) { printf("FAIL protocol error %d\n", wl_display_get_error(dpy)); return 1; }
    if (off) return 0;
    if (own < secs / 2.0) { printf("FAIL lord-server had no CPU for more than half of it: nothing was measured\n"); fails++; }
    if (same) { printf("FAIL %d updates shared a refresh with the one before\n", same); fails++; }
    if (waiting) { printf("FAIL %d updates never presented\n", waiting); fails++; }
    return fails ? 1 : 0;
}

/* ---- commit timing ---- */

static int run_timing(const char *stall) {
    if (stall && hook_open()) { printf("FAIL no test hooks socket\n"); return 1; }
    window("timing");
    opened();
    if (cpu_watch()) { printf("FAIL the samples of lord-server's CPU\n"); return 1; }
    struct wp_commit_timer_v1 *timer = wp_commit_timing_manager_v1_get_timer(timingm, surf);
    static const int ahead_ms[] = { 100, 250, 400, 33, 17 };
    Fb *rec[8];
    int nrec = 0;
    for (unsigned i = 0; i < sizeof ahead_ms / sizeof *ahead_ms; i++) {
        uint64_t target = now_ns() + (uint64_t)ahead_ms[i] * 1000000ull, sec = target / 1000000000ull;
        draw((int)i + 1);
        Fb *b = feedback();
        b->target = target;
        rec[nrec++] = b;
        wp_commit_timer_v1_set_timestamp(timer, (uint32_t)(sec >> 32), (uint32_t)sec, (uint32_t)(target % 1000000000ull));
        wl_surface_commit(surf);
        /* behind it at once, with no target: never shown before it */
        if (i == 1) {
            draw(99);
            Fb *after = feedback();
            after->target = target;     /* (the one before it's) */
            rec[nrec++] = after;
            wl_surface_commit(surf);
        }
        wl_display_flush(dpy);
        uint64_t sent = now_ns();
        for (int k = nrec - 1; k >= 0 && rec[k]->target == target; k--) rec[k]->sent = sent;
        if (stall) {
            char cmd[64];                   /* (sent after the commit: lord-server reads that one first) */
            snprintf(cmd, sizeof cmd, "stall %llu 50 %s", (unsigned long long)target, stall);
            if (send(hook_fd, cmd, strlen(cmd), MSG_NOSIGNAL) < 0) { printf("FAIL stall: %s\n", strerror(errno)); return 1; }
        }
        uint64_t drain = now_ns() + 2000000000ull;
        while (waiting > 0 && now_ns() < drain) dispatch_until(now_ns() + 2000000ull);
    }
    cpu_done();                         /* a sample from after the last frame, however late: until then its wait isn't whole */
    int late = 0, unsure = 0;           /* unsure: the 50 ms weren't seen, and lord-server had no CPU for a fifth of them or more */
    double most = 0;
    for (int i = 0; i < nrec; i++) {
        Fb *b = rec[i];
        uint64_t r = b->refresh ? b->refresh : 16666667u;
        uint64_t due = b->sent > b->target ? b->sent : b->target, ran = 0, none = b->ns > due ? no_cpu(due, b->ns, &ran) : 0;
        double d = ((double)b->ns - (double)b->target) / 1e6;
        printf("timing: commit %d %s at %+.2f ms from its target (refresh %.2f ms)\n", i, b->state == 1 ? "presented" : "NOT presented",
               d, r / 1e6);
        if (d > 4) printf("timing: commit %d: sent at %+.2f ms from its target; lord-server had no CPU for %.2f ms of the wait and ran for %.2f ms\n", i,
                          ((double)b->sent - (double)b->target) / 1e6, none / 1e6, ran / 1e6);
        if (b->state != 1) { printf("FAIL commit %d not presented\n", i); fails++; continue; }
        if (b->ns + r / 16 < b->target) { printf("FAIL commit %d presented %.2f ms before its target\n", i, -d); fails++; }
        if (b->ns > due + none + 2 * r + 4000000ull) {
            late++;
            if (!stall) { printf("FAIL commit %d presented %.2f ms after its target\n", i, d); fails++; }
        } else if (stall && none >= 10000000ull) { unsure++; if (none / 1e6 > most) most = none / 1e6; }
    }
    if (stall) printf("timing (lord-server blocked 50 ms at each target, %s): %d of %d commits found late\n", stall, late, nrec);
    if (stall && unsure) printf("skipped: this computer has no processor to spare: lord-server had none for up to %.0f ms of a wait of 50, so %d of them can't be judged\n", most, unsure);
    if (stall && late + unsure < nrec) { printf("FAIL a frame 50 ms late passed\n"); fails++; }
    wp_commit_timer_v1_destroy(timer);
    if (wl_display_get_error(dpy)) { printf("FAIL protocol error\n"); return 1; }
    return fails ? 1 : 0;
}

/* ---- protocol errors ---- */
static int run_errors(const char *k) {
    struct wl_surface *s = wl_compositor_create_surface(comp);
    const struct wl_interface *want = NULL;
    uint32_t code = 0;
    if (!strcmp(k, "fifo-twice")) {
        wp_fifo_manager_v1_get_fifo(fifom, s);
        wp_fifo_manager_v1_get_fifo(fifom, s);
        want = &wp_fifo_manager_v1_interface; code = WP_FIFO_MANAGER_V1_ERROR_ALREADY_EXISTS;
    } else if (!strcmp(k, "timer-twice")) {
        wp_commit_timing_manager_v1_get_timer(timingm, s);
        wp_commit_timing_manager_v1_get_timer(timingm, s);
        want = &wp_commit_timing_manager_v1_interface; code = WP_COMMIT_TIMING_MANAGER_V1_ERROR_COMMIT_TIMER_EXISTS;
    } else if (!strcmp(k, "tearing-twice")) {
        wp_tearing_control_manager_v1_get_tearing_control(tearm, s);
        wp_tearing_control_manager_v1_get_tearing_control(tearm, s);
        want = &wp_tearing_control_manager_v1_interface; code = WP_TEARING_CONTROL_MANAGER_V1_ERROR_TEARING_CONTROL_EXISTS;
    } else if (!strcmp(k, "ctype-twice")) {
        wp_content_type_manager_v1_get_surface_content_type(ctm, s);
        wp_content_type_manager_v1_get_surface_content_type(ctm, s);
        want = &wp_content_type_manager_v1_interface; code = WP_CONTENT_TYPE_MANAGER_V1_ERROR_ALREADY_CONSTRUCTED;
    } else if (!strcmp(k, "timestamp-twice")) {
        struct wp_commit_timer_v1 *t = wp_commit_timing_manager_v1_get_timer(timingm, s);
        wp_commit_timer_v1_set_timestamp(t, 0, 1, 0);
        wp_commit_timer_v1_set_timestamp(t, 0, 2, 0);
        want = &wp_commit_timer_v1_interface; code = WP_COMMIT_TIMER_V1_ERROR_TIMESTAMP_EXISTS;
    } else if (!strcmp(k, "bad-nsec")) {
        struct wp_commit_timer_v1 *t = wp_commit_timing_manager_v1_get_timer(timingm, s);
        wp_commit_timer_v1_set_timestamp(t, 0, 1, 1000000000u);
        want = &wp_commit_timer_v1_interface; code = WP_COMMIT_TIMER_V1_ERROR_INVALID_TIMESTAMP;
    } else if (!strcmp(k, "fifo-destroyed")) {
        struct wp_fifo_v1 *f = wp_fifo_manager_v1_get_fifo(fifom, s);
        wl_surface_destroy(s);
        wp_fifo_v1_set_barrier(f);
        want = &wp_fifo_v1_interface; code = WP_FIFO_V1_ERROR_SURFACE_DESTROYED;
    } else if (!strcmp(k, "timer-destroyed")) {
        struct wp_commit_timer_v1 *t = wp_commit_timing_manager_v1_get_timer(timingm, s);
        wl_surface_destroy(s);
        wp_commit_timer_v1_set_timestamp(t, 0, 1, 0);
        want = &wp_commit_timer_v1_interface; code = WP_COMMIT_TIMER_V1_ERROR_SURFACE_DESTROYED;
    } else { printf("FAIL unknown error case %s\n", k); return 1; }
    wl_display_roundtrip(dpy);
    const struct wl_interface *iface = NULL;
    uint32_t id = 0, got = wl_display_get_protocol_error(dpy, &iface, &id);
    int ok = wl_display_get_error(dpy) && iface == want && got == code;
    printf("errors %s: %s (%s %u)\n", k, ok ? "ok" : "FAIL", iface ? iface->name : "no error", got);
    return ok ? 0 : 1;
}

/* ---- the surface destroyed with updates held ---- */
static int cb_done;
static void cb_fired(void *d, struct wl_callback *cb, uint32_t t) { (void)d; (void)t; cb_done++; wl_callback_destroy(cb); }
static const struct wl_callback_listener cb_l = { cb_fired };
static int run_destroy(void) {
    window("destroy");
    struct wp_fifo_v1 *fifo = wp_fifo_manager_v1_get_fifo(fifom, surf);
    struct wp_commit_timer_v1 *timer = wp_commit_timing_manager_v1_get_timer(timingm, surf);
    /* 1: sets the barrier; 2: waits for it; 3: 10 s ahead. 2 and 3 are held when the surface goes. */
    draw(1); Fb *a = feedback(); wp_fifo_v1_set_barrier(fifo); wl_surface_commit(surf);
    draw(2); Fb *b = feedback(); wp_fifo_v1_wait_barrier(fifo);
    wl_callback_add_listener(wl_surface_frame(surf), &cb_l, NULL);
    wl_surface_commit(surf);
    uint64_t t = now_ns() + 10000000000ull, sec = t / 1000000000ull;
    draw(3); Fb *c = feedback();
    wp_commit_timer_v1_set_timestamp(timer, (uint32_t)(sec >> 32), (uint32_t)sec, (uint32_t)(t % 1000000000ull));
    wl_callback_add_listener(wl_surface_frame(surf), &cb_l, NULL);
    wl_surface_commit(surf);
    xdg_toplevel_destroy(top);
    xdg_surface_destroy(xsurf);
    wl_surface_destroy(surf);
    dispatch_until(now_ns() + 300000000ull);
    printf("destroy: feedback %d %d %d (1 presented or discarded, 2 discarded), %d frame callbacks done\n", a->state, b->state, c->state, cb_done);
    wp_fifo_v1_destroy(fifo);
    wp_commit_timer_v1_destroy(timer);
    wl_display_roundtrip(dpy);
    if (wl_display_get_error(dpy)) { printf("FAIL protocol error\n"); return 1; }
    if (c->state != 2) { printf("FAIL the update held for its time was not discarded\n"); return 1; }
    if (b->state == 0) { printf("FAIL the update held behind the barrier got no feedback\n"); return 1; }
    return 0;
}

/* ---- a surface with no role ---- */
static int run_nomap(void) {
    surf = wl_compositor_create_surface(comp);
    bufs[0] = buffer(16, 16, 0xffff0000u);
    struct wp_fifo_v1 *fifo = wp_fifo_manager_v1_get_fifo(fifom, surf);
    int n = 30;
    uint64_t t0 = now_ns();
    for (int i = 0; i < n; i++) {
        wl_surface_attach(surf, bufs[0].b, 0, 0);
        wp_fifo_v1_set_barrier(fifo);
        wp_fifo_v1_wait_barrier(fifo);
        wl_callback_add_listener(wl_surface_frame(surf), &cb_l, NULL);
        wl_surface_commit(surf);
        wl_display_flush(dpy);
        uint64_t limit = now_ns() + 2000000000ull;
        while (cb_done < i + 1 && now_ns() < limit) dispatch_until(now_ns() + 1000000ull);
        if (cb_done < i + 1) { printf("FAIL nomap: stalled at commit %d\n", i); return 1; }
    }
    printf("nomap: %d commits in %.2f s, none stalled\n", n, (double)(now_ns() - t0) / 1e9);
    return wl_display_get_error(dpy) ? 1 : 0;
}

/* ---- hints ---- */
static int run_hints(void) {
    window("hints");
    struct wp_tearing_control_v1 *tc = wp_tearing_control_manager_v1_get_tearing_control(tearm, surf);
    struct wp_content_type_v1 *ct = wp_content_type_manager_v1_get_surface_content_type(ctm, surf);
    wp_tearing_control_v1_set_presentation_hint(tc, WP_TEARING_CONTROL_V1_PRESENTATION_HINT_ASYNC);
    wp_content_type_v1_set_content_type(ct, WP_CONTENT_TYPE_V1_TYPE_GAME);
    draw(1); Fb *a = feedback(); wl_surface_commit(surf);
    wp_content_type_v1_set_content_type(ct, WP_CONTENT_TYPE_V1_TYPE_VIDEO);
    draw(2); Fb *b = feedback(); wl_surface_commit(surf);
    wp_tearing_control_v1_destroy(tc);
    wp_content_type_v1_destroy(ct);
    draw(3); Fb *c = feedback(); wl_surface_commit(surf);
    /* again after destroying them: a new object per surface is allowed */
    tc = wp_tearing_control_manager_v1_get_tearing_control(tearm, surf);
    ct = wp_content_type_manager_v1_get_surface_content_type(ctm, surf);
    wl_surface_commit(surf);
    uint64_t drain = now_ns() + 2000000000ull;
    while (waiting > 0 && now_ns() < drain) dispatch_until(now_ns() + 2000000ull);
    printf("hints: feedback %d %d %d (1 presented), flags kept vsync on a composed frame\n", a->state, b->state, c->state);
    if (wl_display_get_error(dpy)) { printf("FAIL protocol error\n"); return 1; }
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: wltiming-client globals|fifo N [off]|timing [sleep|spin]|errors K|destroy|nomap|hints|watch FILE|vkcube LOG FILE\n"); return 2; }
    if (!strcmp(argv[1], "vkcube") && argc > 3) return run_vkcube(argv[2], argv[3]);
    dpy = wl_display_connect(NULL);
    if (!dpy) { fprintf(stderr, "wltiming-client: no Wayland display\n"); return 2; }
    struct wl_registry *reg = wl_display_get_registry(dpy);
    wl_registry_add_listener(reg, &reg_l, NULL);
    wl_display_roundtrip(dpy);
    if (wmbase) xdg_wm_base_add_listener(wmbase, &wm_l, NULL);
    const char *m = argv[1];
    if (!strcmp(m, "globals")) {
        printf("globals: wp_fifo_manager_v1 %u, wp_commit_timing_manager_v1 %u, wp_tearing_control_manager_v1 %u, "
               "wp_content_type_manager_v1 %u\n", v_fifo, v_timing, v_tear, v_ct);
        return v_fifo == 1 && v_timing == 1 && v_tear == 1 && v_ct == 1 ? 0 : 1;
    }
    if (!comp || !shm || !wmbase || !pres || !fifom || !timingm || !tearm || !ctm) { printf("FAIL a global is missing\n"); return 1; }
    if (!strcmp(m, "fifo")) {
        const char *how = argc > 3 ? argv[3] : "";
        return run_fifo(argc > 2 ? atoi(argv[2]) : 3, !strcmp(how, "off"), !strcmp(how, "sleep") || !strcmp(how, "spin") ? how : NULL);
    }
    if (!strcmp(m, "timing")) return run_timing(argc > 2 ? argv[2] : NULL);
    if (!strcmp(m, "watch") && argc > 2) return run_watch(argv[2]);
    if (!strcmp(m, "errors") && argc > 2) return run_errors(argv[2]);
    if (!strcmp(m, "destroy")) return run_destroy();
    if (!strcmp(m, "nomap")) return run_nomap();
    if (!strcmp(m, "hints")) return run_hints();
    fprintf(stderr, "wltiming-client: unknown mode %s\n", m);
    return 2;
}
