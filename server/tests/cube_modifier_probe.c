/* cube_modifier_probe.c — S's open question (api.md §7): can a snapshot be taken from a scanout buffer that the driver
 * allocated with a vendor modifier (AMD DCC/tiling, Intel Y/CCS tiling)? lord-server's gpu_snap_compose imports the
 * output's newest GBM buffer as a texture (gpu_tex_dmabuf) and draws it into the snapshot. Here, offscreen on a render
 * node (never the session's display): for every modifier the EGL driver can import for ARGB/XRGB8888, a GBM buffer with
 * SCANOUT|RENDERING is made with exactly that modifier, four coloured quadrants are rendered into it through the same
 * import, and gpu_snap_compose_tex (the production code) must reproduce the quadrants with a protected box filled.
 *   build/cube-modifier-probe /dev/dri/renderDN       (a hardware renderer only with CUBE_SNAP_REAL_GPU=1)
 * Prints one line per modifier: ok, "no buffer" (GBM won't allocate it for scanout) or FAIL. Exit 1 on any FAIL. */
#include "../src/gpu/gpu.h"
#include "../src/gpu/gpuext.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>
#include <drm/drm_fourcc.h>
#include <fcntl.h>
#include <gbm.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const char *vendor(uint64_t m) {
    switch (m >> 56) { case 0: return m == DRM_FORMAT_MOD_LINEAR ? "linear" : "?"; case 1: return "Intel"; case 2: return "AMD"; default: return m == DRM_FORMAT_MOD_INVALID ? "implicit" : "other"; }
}
static int near(uint32_t a, uint32_t b) {
    for (int s = 0; s < 24; s += 8) if (abs((int)((a >> s) & 255) - (int)((b >> s) & 255)) > 3) return 0;
    return 1;
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: cube-modifier-probe /dev/dri/renderDN\n"); return 2; }
    int fd = open(argv[1], O_RDWR | O_CLOEXEC);
    if (fd < 0 || gpu_init_offscreen(fd)) { printf("skipped: no GLES2 context on %s\n", argv[1]); return 77; }
    const char *r = gpu_renderer(), *real = getenv("CUBE_SNAP_REAL_GPU");
    if (!strstr(r, "llvmpipe") && !strstr(r, "softpipe") && !(real && !strcmp(real, "1"))) { printf("skipped: %s is hardware (CUBE_SNAP_REAL_GPU=1)\n", r); return 77; }
    printf("cube-modifier-probe: %s on %s\n", r, argv[1]);
    struct gbm_device *gbm = gbm_create_device(fd);
    if (!gbm) { printf("skipped: no GBM device\n"); return 77; }
    GpuFormat f[256];
    int nf = gpu_formats(f, 256), fails = 0, tested = 0;
    printf("  the driver imports %d (format, modifier) pairs\n", nf);
    const int W = 512, H = 288;
    const uint32_t Q[4] = { 0xffd03030, 0xff30d030, 0xff3030d0, 0xffd0d030 }, FILL = 0xff101010;
    /* each explicit modifier, and the implicit layout (a driver without modifiers, as Polaris: the kernel's tiling) */
    for (int i = 0; i < nf; i++) {
        uint32_t fmt = f[i].fourcc;
        uint64_t mod = f[i].modifier;
        if (fmt != DRM_FORMAT_XRGB8888 && fmt != DRM_FORMAT_ARGB8888) continue;
        struct gbm_bo *bo = mod == DRM_FORMAT_MOD_INVALID ? gbm_bo_create(gbm, W, H, fmt, GBM_BO_USE_SCANOUT | GBM_BO_USE_RENDERING)
                                                          : gbm_bo_create_with_modifiers2(gbm, W, H, fmt, &mod, 1, GBM_BO_USE_SCANOUT | GBM_BO_USE_RENDERING);
        if (!bo) { printf("  %.4s mod 0x%016llx (%s): no buffer\n", (const char *)&fmt, (unsigned long long)mod, vendor(mod)); continue; }
        GpuDmabuf d = { .width = W, .height = H, .nplanes = gbm_bo_get_plane_count(bo), .fourcc = fmt,
                        .modifier = mod == DRM_FORMAT_MOD_INVALID ? DRM_FORMAT_MOD_INVALID : gbm_bo_get_modifier(bo) };
        for (int p = 0; p < d.nplanes && p < 4; p++) {
            d.fd[p] = gbm_bo_get_fd_for_plane(bo, p);
            d.offset[p] = gbm_bo_get_offset(bo, p);
            d.stride[p] = gbm_bo_get_stride_for_plane(bo, p);
        }
        tested++;
        GpuTex *src = gpu_tex_dmabuf(&d);
        int ok = src != NULL;
        const char *step = ok ? "" : "import";
        int ext = 0, swp = 0, opq = 0;
        unsigned name = src ? gpu_tex_gl(src, &ext, &swp, &opq) : 0;
        (void)name;
        if (ok) {
            /* the "screen": four quadrants rendered into the scanout buffer as a compositor does, through an EGLImage
             * bound as a renderbuffer (the sampling import above may be external-only) */
            EGLDisplay dpy = eglGetCurrentDisplay();
            PFNEGLCREATEIMAGEKHRPROC ci = (PFNEGLCREATEIMAGEKHRPROC)eglGetProcAddress("eglCreateImageKHR");
            PFNEGLDESTROYIMAGEKHRPROC di = (PFNEGLDESTROYIMAGEKHRPROC)eglGetProcAddress("eglDestroyImageKHR");
            PFNGLEGLIMAGETARGETRENDERBUFFERSTORAGEOESPROC rs = (PFNGLEGLIMAGETARGETRENDERBUFFERSTORAGEOESPROC)eglGetProcAddress("glEGLImageTargetRenderbufferStorageOES");
            EGLint at[64];
            int k = 0;
            at[k++] = EGL_WIDTH; at[k++] = W; at[k++] = EGL_HEIGHT; at[k++] = H; at[k++] = EGL_LINUX_DRM_FOURCC_EXT; at[k++] = (EGLint)fmt;
            static const EGLint PF[4] = { EGL_DMA_BUF_PLANE0_FD_EXT, EGL_DMA_BUF_PLANE1_FD_EXT, EGL_DMA_BUF_PLANE2_FD_EXT, EGL_DMA_BUF_PLANE3_FD_EXT };
            static const EGLint PO[4] = { EGL_DMA_BUF_PLANE0_OFFSET_EXT, EGL_DMA_BUF_PLANE1_OFFSET_EXT, EGL_DMA_BUF_PLANE2_OFFSET_EXT, EGL_DMA_BUF_PLANE3_OFFSET_EXT };
            static const EGLint PP[4] = { EGL_DMA_BUF_PLANE0_PITCH_EXT, EGL_DMA_BUF_PLANE1_PITCH_EXT, EGL_DMA_BUF_PLANE2_PITCH_EXT, EGL_DMA_BUF_PLANE3_PITCH_EXT };
            static const EGLint ML[4] = { EGL_DMA_BUF_PLANE0_MODIFIER_LO_EXT, EGL_DMA_BUF_PLANE1_MODIFIER_LO_EXT, EGL_DMA_BUF_PLANE2_MODIFIER_LO_EXT, EGL_DMA_BUF_PLANE3_MODIFIER_LO_EXT };
            static const EGLint MH[4] = { EGL_DMA_BUF_PLANE0_MODIFIER_HI_EXT, EGL_DMA_BUF_PLANE1_MODIFIER_HI_EXT, EGL_DMA_BUF_PLANE2_MODIFIER_HI_EXT, EGL_DMA_BUF_PLANE3_MODIFIER_HI_EXT };
            for (int q = 0; q < d.nplanes && q < 4; q++) {
                at[k++] = PF[q]; at[k++] = d.fd[q]; at[k++] = PO[q]; at[k++] = (EGLint)d.offset[q]; at[k++] = PP[q]; at[k++] = (EGLint)d.stride[q];
                if (d.modifier != DRM_FORMAT_MOD_INVALID) { at[k++] = ML[q]; at[k++] = (EGLint)(d.modifier & 0xffffffff); at[k++] = MH[q]; at[k++] = (EGLint)(d.modifier >> 32); }
            }
            at[k++] = EGL_NONE;
            EGLImageKHR img = ci && rs ? ci(dpy, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT, NULL, at) : EGL_NO_IMAGE_KHR;
            GLuint fbo = 0, rb = 0;
            if (img == EGL_NO_IMAGE_KHR) { ok = 0; step = "EGLImage for rendering"; }
            else {
                glGenRenderbuffers(1, &rb);
                glBindRenderbuffer(GL_RENDERBUFFER, rb);
                rs(GL_RENDERBUFFER, img);
                glGenFramebuffers(1, &fbo);
                glBindFramebuffer(GL_FRAMEBUFFER, fbo);
                glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb);
                ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
                if (!ok) step = "render (incomplete framebuffer)";
                glEnable(GL_SCISSOR_TEST);
                for (int q = 0; ok && q < 4; q++) {
                    glScissor((q & 1) * W / 2, (q >> 1) * H / 2, W / 2, H / 2);
                    glClearColor(((Q[q] >> 16) & 255) / 255.0f, ((Q[q] >> 8) & 255) / 255.0f, (Q[q] & 255) / 255.0f, 1);
                    glClear(GL_COLOR_BUFFER_BIT);
                }
                glDisable(GL_SCISSOR_TEST);
                glBindFramebuffer(GL_FRAMEBUFFER, 0);
                glDeleteFramebuffers(1, &fbo);
                glDeleteRenderbuffers(1, &rb);
                glFinish();
                di(dpy, img);
            }
        }
        /* the snapshot: production scaling + fill + tag, half size, one protected box in the middle */
        GpuTex *snap = NULL;
        Rect box = { W / 8, H / 8, W / 4, H / 4 };       /* in snapshot pixels (x0, y0, x1, y1) */
        if (ok) { ok = !gpu_snap_compose_tex(src, &snap, W / 2, H / 2, &box, 1, FILL) && snap && gpu_tex_noread_is(snap); if (!ok) step = "snapshot compose"; }
        uint32_t *px = malloc((size_t)W * H);
        if (ok) { ok = !gpu_snap_test_read(snap, px); if (!ok) step = "test read"; }
        if (ok) {
            int w = W / 2, h = H / 2, bad = 0;
            /* quadrant centres away from the box, and the box itself */
            int pts[4][2] = { { w * 7 / 8, h / 8 }, { w / 8, h * 7 / 8 }, { w * 7 / 8, h * 7 / 8 }, { w / 16, h / 16 } };
            uint32_t seen[4];
            for (int k = 0; k < 4; k++) seen[k] = px[pts[k][1] * w + pts[k][0]];
            /* the four corners show four different quadrant colours (orientation is gpu_snap_compose's business) */
            for (int a = 0; a < 4; a++) {
                int known = 0;
                for (int q = 0; q < 4; q++) known |= near(seen[a], Q[q]);
                if (!known) bad++;
                for (int b = 0; b < a; b++) if (near(seen[a], seen[b])) bad++;
            }
            /* the box's centre; snapshot rows are bottom-up (gpu_snap_compose's, like gpu_compose_to's), the box top-down */
            uint32_t mid = px[(h - 1 - h * 3 / 8) * w + w * 3 / 8];
            if (!near(mid, FILL)) bad++;
            ok = !bad;
            if (bad) step = "pixels";
            if (bad) printf("    corners %08x %08x %08x %08x, box %08x\n", seen[0], seen[1], seen[2], seen[3], mid);
        }
        printf("  %.4s mod 0x%016llx (%s, %d plane%s): %s%s\n", (const char *)&fmt, (unsigned long long)d.modifier, vendor(d.modifier),
               d.nplanes, d.nplanes == 1 ? "" : "s", ok ? "ok" : "FAIL at ", ok ? "" : step);
        fails += !ok;
        free(px);
        gpu_tex_free(snap);
        gpu_tex_free(src);
        for (int p = 0; p < d.nplanes && p < 4; p++) close(d.fd[p]);
        gbm_bo_destroy(bo);
    }
    printf("cube-modifier-probe: %d modifiers tested, %d failed\n", tested, fails);
    return fails ? 1 : 0;
}
