/* scanout_test.c: a full-screen app's buffer shown directly on the plane, and every way the driver can refuse it (#573).
 * gpu.c and kms.c are the real ones; the kernel's modesetting ioctls are answered here (-Wl,--wrap=ioctl), with failures
 * injected, so nothing reaches a display.
 *
 *   build/scanout-test                 with a model of the kernel's GEM handles and of Mesa's GBM: no GPU needed
 *   build/scanout-test <render node>   with the real Mesa and kernel handles of that node, offscreen: the buffers are
 *                                      drawn as textures too, as lord-server does. 77 when there's no EGL on it
 *
 * What ended the session in #573's place: lord-server closed a GEM handle that Mesa's texture of the same buffer still
 * used (Intel's drivers abort() when a batch names it), and a refused page flip released the app's buffer twice. */
#include "../src/gpu/gpu.c"

#include <sys/socket.h>
#include <sys/wait.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ---- the kernel: modesetting always here, handles modelled unless real ---- */
static int real;                        /* a render node's kernel and Mesa */
static int e_import, e_addfb, e_flip, e_setcrtc;        /* injected errno, 0 works */
static int nfb, flips, setcrtcs, addfbs;
static int hbuf[64];                    /* the model's handle table: the dmabuf (its fd) each handle names, 0 free */
static uint32_t bad_handle;             /* a handle ADDFB2 was given that names nothing */

int __real_ioctl(int fd, unsigned long req, ...);
int __wrap_ioctl(int fd, unsigned long req, ...);
int __wrap_ioctl(int fd, unsigned long req, ...) {
    va_list ap;
    va_start(ap, req);
    void *arg = va_arg(ap, void *);
    va_end(ap);
    int e = 0;
    if (req == DRM_IOCTL_MODE_ADDFB2) {
        struct drm_mode_fb_cmd2 *f = arg;
        addfbs++;
        if (!real && (f->handles[0] >= 64 || !hbuf[f->handles[0]])) bad_handle = f->handles[0] ? f->handles[0] : UINT32_MAX;
        if (!(e = e_addfb)) { nfb++; f->fb_id = 100 + (uint32_t)addfbs; }
    } else if (req == DRM_IOCTL_MODE_RMFB) nfb--;
    else if (req == DRM_IOCTL_MODE_PAGE_FLIP) { flips++; e = e_flip; }
    else if (req == DRM_IOCTL_MODE_SETCRTC) { setcrtcs++; e = e_setcrtc; }
    else if (real) return __real_ioctl(fd, req, arg);
    else if (req == DRM_IOCTL_PRIME_FD_TO_HANDLE) {     /* one handle per buffer and file, not counted (drm_prime.c) */
        struct drm_prime_handle *p = arg;
        uint32_t h = 0;
        for (uint32_t i = 1; i < 64 && !h; i++) if (hbuf[i] == p->fd) h = i;
        for (uint32_t i = 1; i < 64 && !h; i++) if (!hbuf[i]) { hbuf[i] = p->fd; h = i; }
        p->handle = h;
    } else if (req == DRM_IOCTL_GEM_CLOSE) {
        struct drm_gem_close *c = arg;
        if (c->handle >= 64 || !hbuf[c->handle]) e = EINVAL;
        else hbuf[c->handle] = 0;
    } else e = ENOTTY;
    if (e) { errno = e; return -1; }
    return 0;
}

/* ---- Mesa's GBM, modelled: one BO per handle, counted (crocus_bo_import_dmabuf, find_and_ref_external_bo) ---- */
typedef struct { uint32_t h; int refs, fd; } MBo;
static MBo mbo[64];

static MBo *mesa_ref(int fd) {
    struct drm_prime_handle p = { .fd = fd };
    if (__wrap_ioctl(7, DRM_IOCTL_PRIME_FD_TO_HANDLE, &p) || !p.handle) return NULL;
    MBo *b = &mbo[p.handle];
    if (!b->refs) *b = (MBo){ .h = p.handle, .fd = fd };
    b->refs++;
    return b;
}
static void mesa_unref(MBo *b) {
    if (--b->refs) return;
    struct drm_gem_close c = { .handle = b->h };
    __wrap_ioctl(7, DRM_IOCTL_GEM_CLOSE, &c);
}
/* a batch that draws b: refused (and Intel's drivers abort) when its handle is gone, wrong when it names another buffer */
static int mesa_draws(const MBo *b, int fd) { return b && b->refs > 0 && hbuf[b->h] == fd && b->fd == fd; }

struct gbm_bo *__real_gbm_bo_import(struct gbm_device *g, uint32_t type, void *buf, uint32_t flags);
struct gbm_bo *__wrap_gbm_bo_import(struct gbm_device *g, uint32_t type, void *buf, uint32_t flags);
struct gbm_bo *__wrap_gbm_bo_import(struct gbm_device *g, uint32_t type, void *buf, uint32_t flags) {
    if (e_import) { errno = e_import; return NULL; }
    if (real) return __real_gbm_bo_import(g, type, buf, type == GBM_BO_IMPORT_FD_MODIFIER || type == GBM_BO_IMPORT_FD ? flags & ~(uint32_t)GBM_BO_USE_SCANOUT : flags);
    int fd = type == GBM_BO_IMPORT_FD ? ((struct gbm_import_fd_data *)buf)->fd : ((struct gbm_import_fd_modifier_data *)buf)->fds[0];
    return (struct gbm_bo *)mesa_ref(fd);
}
void __real_gbm_bo_destroy(struct gbm_bo *b);
void __wrap_gbm_bo_destroy(struct gbm_bo *b);
void __wrap_gbm_bo_destroy(struct gbm_bo *b) { if (real) __real_gbm_bo_destroy(b); else mesa_unref((MBo *)b); }
union gbm_bo_handle __real_gbm_bo_get_handle_for_plane(struct gbm_bo *b, int plane);
union gbm_bo_handle __wrap_gbm_bo_get_handle_for_plane(struct gbm_bo *b, int plane);
union gbm_bo_handle __wrap_gbm_bo_get_handle_for_plane(struct gbm_bo *b, int plane) {
    if (real) return __real_gbm_bo_get_handle_for_plane(b, plane);
    return (union gbm_bo_handle){ .u32 = ((MBo *)b)->h };
}

/* ---- the owner of a buffer, as wl.c's wl_try_scanout, scanout_done and dm_unref ---- */
typedef struct { GpuDmabuf d; int refs, scanned, done, freed; } Buf;
static void buf_unref(Buf *b) { if (--b->refs == 0) b->freed++; CHECK(b->refs >= 0, "the buffer was released once too often (a double free in lord-server)"); }
static void buf_done(void *p) { Buf *b = p; b->scanned = 0; b->done++; buf_unref(b); }
static int try_scanout(Buf *b) {
    if (!gpu_can_scanout(&b->d, b->d.width, b->d.height)) return 0;
    b->refs++;
    b->scanned = 1;
    if (gpu_scanout(&b->d, buf_done, b)) { b->scanned = 0; buf_unref(b); return 0; }
    return 1;
}
static void flipped(Kms *k) { k->flip_pending = 0; on_flip(&G.out[0]); }

static Kms K;
static void screen(int fd) {
    K = (Kms){ .fd = fd, .crtc_id = 1, .conn_id = 2, .width = 256, .height = 128, .on_flip = on_flip };
    G.k = &K;
    G.out[0] = (GOut){ .used = 1, .k = &K, .W = 256, .H = 128 };
    G.noscan = 0;
}
static Buf mk(int fd, uint32_t stride) {
    return (Buf){ .refs = 1, .d = { .width = 256, .height = 128, .nplanes = 1, .fourcc = DRM_FORMAT_ARGB8888,
                                    .modifier = I915_FORMAT_MOD_X_TILED, .fd = { fd, -1, -1, -1 }, .stride = { stride } } };
}

static void model(void) {
    G.on = 1;
    G.gbm = (struct gbm_device *)&G;
    screen(7);

    /* two buffers shown in turns; Mesa has a texture of each (dmabuf_usable imports every one) */
    Buf a = mk(11, 1024), b = mk(12, 1024);
    MBo *ta = mesa_ref(11), *tb = mesa_ref(12);
    CHECK(try_scanout(&a), "a full-screen buffer is shown directly");
    flipped(&K);
    CHECK(try_scanout(&b), "and the next one");
    CHECK(!a.done, "the first is on the screen until the flip");
    flipped(&K);
    CHECK(a.done == 1 && a.refs == 1, "it's the app's again once off the screen");
    CHECK(mesa_draws(ta, 11), "Mesa's texture of a buffer that left the screen still has its GEM handle");
    CHECK(mesa_draws(tb, 12), "and so does the one on the screen");
    MBo *tc = mesa_ref(13);
    CHECK(tc != ta && mesa_draws(tc, 13), "a new buffer is not taken for the old one");
    CHECK(!bad_handle, "every framebuffer was made of a live handle");

    /* the app frees a while Mesa still draws the others */
    mesa_unref(ta);
    CHECK(mesa_draws(tb, 12) && mesa_draws(tc, 13), "freeing it leaves the others alone");

    /* every step refused: composed, the buffer kept once, nothing leaked, not tried again for that kind of buffer */
    static const struct { const char *what; int *e; } step[] = { { "import", &e_import }, { "ADDFB2", &e_addfb }, { "page flip", &e_flip } };
    for (size_t i = 0; i < 3; i++) for (int transient = 0; transient < 2; transient++) {
        int fb0 = nfb, open0 = 0, open1 = 0;
        for (int h = 1; h < 64; h++) open0 += hbuf[h] != 0;
        *step[i].e = e_setcrtc = transient ? EBUSY : EINVAL;
        Buf c = mk(13, 1024);
        CHECK(!try_scanout(&c), "%s refused: composed", step[i].what);
        CHECK(c.refs == 1 && !c.freed && !c.done && !c.scanned, "%s refused: the buffer stays the app's (refs %d, done %d)", step[i].what, c.refs, c.done);
        *step[i].e = e_setcrtc = 0;
        for (int h = 1; h < 64; h++) open1 += hbuf[h] != 0;
        CHECK(nfb == fb0 && open1 == open0, "%s refused: no framebuffer or handle left behind", step[i].what);
        CHECK(mesa_draws(tc, 13) && mesa_draws(tb, 12), "%s refused: the textures the frame is composed with are whole", step[i].what);
        CHECK(G.out[0].front.data == &b && !G.out[0].pending.kind, "%s refused: the screen keeps its frame", step[i].what);
        CHECK(gpu_can_scanout(&c.d, 256, 128) == transient, "%s refused: %s", step[i].what, transient ? "tried again next frame" : "not tried on every frame");
        Buf other = mk(13, 2048);
        CHECK(gpu_can_scanout(&other.d, 256, 128), "%s refused: another kind of buffer still goes", step[i].what);
        G.noscan = 0;                   /* a new GPU context */
    }

    /* no page flip, but a modeset works: shown at once */
    e_flip = EINVAL;
    Buf c = mk(13, 1024);
    CHECK(try_scanout(&c) && setcrtcs > 0 && G.out[0].front.data == &c && b.done == 1, "without page flips a modeset shows it");
    e_flip = 0;

    /* the GPU path stops with a buffer on the screen and another on its way */
    CHECK(try_scanout(&a), "one more");
    release(&G.out[0], &G.out[0].pending);
    release(&G.out[0], &G.out[0].front);
    CHECK(a.refs == 1 && b.refs == 1 && c.refs == 1 && nfb == 0, "everything given back at the end");
    CHECK(mesa_draws(tb, 12) && mesa_draws(tc, 13), "and Mesa's handles are still its own");
    mesa_unref(tb);
    mesa_unref(tc);
    int left = 0;
    for (int h = 1; h < 64; h++) left += hbuf[h] != 0;
    CHECK(!left, "no handle left open at the end (%d)", left);
}

/* ---- the real Mesa ---- */
typedef struct { Buf b; GpuTex *t; } RBuf;
typedef struct { uint32_t stride; uint64_t modifier; } Sent;

/* the app: a process of its own, as in life. In this one Mesa would share a single table of buffers between both of the
 * node's files, and the handles lord-server closes would not be Mesa's */
static void app_buffers(const char *node, int sock, const uint32_t *argb, int n) {
    int fd = open(node, O_RDWR | O_CLOEXEC);
    struct gbm_device *app = fd >= 0 ? gbm_create_device(fd) : NULL;
    for (int i = 0; app && i < n; i++) {
        struct gbm_bo *bo = gbm_bo_create(app, 256, 128, GBM_FORMAT_ARGB8888, GBM_BO_USE_RENDERING | GBM_BO_USE_LINEAR);
        void *md = NULL;
        uint32_t st = 0, *p = bo ? gbm_bo_map(bo, 0, 0, 256, 128, GBM_BO_TRANSFER_WRITE, &st, &md) : NULL;
        if (!p) break;
        for (int y = 0; y < 128; y++) for (int x = 0; x < 256; x++) p[(size_t)y * (st / 4) + (size_t)x] = argb[i];
        gbm_bo_unmap(bo, md);
        Sent m = { gbm_bo_get_stride(bo), gbm_bo_get_modifier(bo) };
        int out = gbm_bo_get_fd(bo);
        union { char b[CMSG_SPACE(sizeof(int))]; struct cmsghdr h; } c;
        memset(&c, 0, sizeof c);
        struct iovec iov = { &m, sizeof m };
        struct msghdr mh = { .msg_iov = &iov, .msg_iovlen = 1, .msg_control = c.b, .msg_controllen = sizeof c.b };
        struct cmsghdr *h = CMSG_FIRSTHDR(&mh);
        h->cmsg_level = SOL_SOCKET;
        h->cmsg_type = SCM_RIGHTS;
        h->cmsg_len = CMSG_LEN(sizeof(int));
        memcpy(CMSG_DATA(h), &out, sizeof out);
        if (out < 0 || sendmsg(sock, &mh, 0) < 0) break;
    }
}

/* the next of them, imported as a texture as lord-server does with every one it is given */
static int rbuf(int sock, RBuf *r) {
    memset(r, 0, sizeof *r);
    Sent m;
    union { char b[CMSG_SPACE(sizeof(int))]; struct cmsghdr h; } c;
    struct iovec iov = { &m, sizeof m };
    struct msghdr mh = { .msg_iov = &iov, .msg_iovlen = 1, .msg_control = c.b, .msg_controllen = sizeof c.b };
    if (recvmsg(sock, &mh, MSG_CMSG_CLOEXEC) != (ssize_t)sizeof m || !CMSG_FIRSTHDR(&mh)) return -1;
    int fd;
    memcpy(&fd, CMSG_DATA(CMSG_FIRSTHDR(&mh)), sizeof fd);
    r->b = mk(fd, m.stride);
    r->b.d.modifier = m.modifier;
    r->t = gpu_tex_dmabuf(&r->b.d);
    return r->t ? 0 : -1;
}
static void draw_one(void *ctx, int out, int W, int H) {
    (void)out;
    GOut o = { .W = W, .H = H };
    GOut *was = G.cur;
    G.cur = &o;
    gpu_draw(ctx, 0, 0, (float)W, (float)H, 0, 0, 256, 128, (Rect){ 0, 0, W, H }, 1);
    G.cur = was;
}
static uint32_t composed(GpuTex *t) {
    static uint32_t px[256 * 128];
    memset(px, 0, sizeof px);
    if (gpu_offscreen_draw(256, 128, draw_one, t, px)) return 0xdeadbeef;
    return px[64 * 256 + 128];
}

static int real_run(const char *node) {
    static const uint32_t colour[3] = { 0xffff0000, 0xff00ff00, 0xff0000ff };
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv)) return 1;
    pid_t app = fork();
    if (!app) { close(sv[0]); app_buffers(node, sv[1], colour, 3); _exit(0); }
    close(sv[1]);
    if (app > 0) waitpid(app, NULL, 0);
    int fd = open(node, O_RDWR | O_CLOEXEC);
    if (fd < 0 || gpu_init_offscreen(fd)) { printf("skipped: no surfaceless GLES2 context on %s\n", node); return 77; }
    real = 1;
    screen(fd);
    RBuf a, b, c;
    if (rbuf(sv[0], &a) || rbuf(sv[0], &b)) { printf("skipped: %s can't import a dmabuf\n", G.renderer); return 77; }
    printf("scanout-test: %s on %s\n", G.renderer, node);
    fflush(stdout);
    CHECK(composed(a.t) == 0xffff0000 && composed(b.t) == 0xff00ff00, "both buffers composed before");
    for (int i = 0; i < 4; i++) {
        CHECK(try_scanout(i & 1 ? &b.b : &a.b), "shown directly");
        flipped(&K);
    }
    CHECK(a.b.done == 2 && b.b.done == 1, "off the screen when the next one shows");
    CHECK(composed(a.t) == 0xffff0000, "a buffer that was on the screen is composed again (%08x)", composed(a.t));
    CHECK(!rbuf(sv[0], &c) && composed(c.t) == 0xff0000ff, "a new buffer shows its own picture (%08x)", composed(c.t));
    CHECK(composed(b.t) == 0xff00ff00, "and the others theirs");
    e_flip = e_setcrtc = EINVAL;
    CHECK(!try_scanout(&c.b) && c.b.refs == 1 && !c.b.done && composed(c.t) == 0xff0000ff, "a refused flip is composed");
    e_flip = e_setcrtc = 0;
    release(&G.out[0], &G.out[0].front);
    gpu_tex_free(a.t);
    CHECK(composed(b.t) == 0xff00ff00 && composed(c.t) == 0xff0000ff, "the rest live on when one is freed");
    return 0;
}

int main(int argc, char **argv) {
    fflush(stdout);
    pid_t p = fork();                   /* its own process: a driver that abort()s is a failure told as one */
    if (p < 0) { perror("fork"); return 1; }
    if (!p) {
        int r = 0;
        if (argc > 1) r = real_run(argv[1]);
        else model();
        if (r != 77) printf("scanout-test%s: %d checks, %d failed\n", argc > 1 ? " (real Mesa)" : "", checks, fails);
        fflush(stdout);
        _exit(r ? r : fails ? 1 : 0);
    }
    int st = 0;
    if (waitpid(p, &st, 0) != p) return 1;
    if (WIFSIGNALED(st)) { printf("FAIL: the process ended with signal %d (%s), as lord-server did in #573\n", WTERMSIG(st), strsignal(WTERMSIG(st))); return 1; }
    return WEXITSTATUS(st);
}
