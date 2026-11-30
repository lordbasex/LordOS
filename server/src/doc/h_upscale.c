/* h_upscale.c — lord-upscale: a picture enlarged 4× with Real-ESRGAN (docs/AI.md "Image"; AGENTS.md "lord-upscale",
 * approved by the maintainer on 2026-11-28).
 *
 * lord-upscale is lord-doc's helper loop (helper.c, built with LORD_HELPER_UPSCALE) with only this part: the only
 * binary that links ncnn (statically, the release tools/upscale/fetch-ncnn.sh pins). It gets the pixels lord-media
 * decoded in a sealed memfd lord-server wrote, and the models folder (/usr/share/lordos/ai/esrgan) as a read-only
 * directory fd; never a path, never a socket. Its sandbox has no network, no exec and no files but /usr; on the GPU it
 * also reaches the render nodes (never card*), /dev/dri's names and the parts of /sys and /etc/vulkan the Vulkan loader
 * and Mesa read (helper.c).
 *
 * DQ_UPSCALE (upsproto.h): fd (w × h premultiplied ARGB32) + {"w","h","model","tile","threads"} → DR_PROG per tile, then
 * DR_IMG {"w","h","backend"} with the result. The network runs on tiles of t × t pixels, each read with UPS_TILE_PAD
 * pixels of its neighbours so the seams don't show; RGB goes through the network (straight, 0..1), alpha is enlarged
 * bilinearly and the colour premultiplied again. The 4× result is then scaled down to the size ups_out_size says. On
 * the GPU, a device or a tile that fails sends the job to the processor (ncnn's CPU path), once. */
#include "helper.h"
#include "../upscale/upsproto.h"

#include <c_api.h>

#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

int ups_gpu_pick(char *name, size_t n, long *budget_mb);    /* upsgpu.cpp */
void ups_gpu_done(void);
int ups_cpu_warm(void);

int upscale_gpu_allowed;              /* {"gpu":true} in DQ_INIT_GO (helper.c): the render nodes are in the sandbox */

/* bin: the weights' bytes, kept as long as the net (ncnn's CPU path uses float32 blobs in place, without a copy) */
typedef struct { ncnn_net_t net; ncnn_option_t opt; unsigned char *bin; int model, gpu, threads; } Net;
static Net cur;
static int gpu_failed;                /* a Vulkan device that failed once: the processor for the rest of the session */

static int models_fd(void) {
    for (int i = 0; i < hnslots; i++) if (!strcmp(hslots[i].role, "ro")) return hslots[i].fd;
    return -1;
}

/* A model file from the models folder: regular, at most max bytes, read whole (NUL-terminated). NULL on failure. */
static unsigned char *read_model(const char *name, long max, size_t *len) {
    int dir = models_fd();
    if (dir < 0) return NULL;
    int fd = openat(dir, name, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return NULL;
    struct stat st;
    unsigned char *p = NULL;
    if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size > 0 && st.st_size <= max) {
        size_t n = (size_t)st.st_size, off = 0;
        p = malloc(n + 1);
        while (p && off < n) {
            ssize_t k = read(fd, p + off, n - off);
            if (k < 0 && errno == EINTR) continue;
            if (k <= 0) { free(p); p = NULL; break; }
            off += (size_t)k;
        }
        if (p) { p[n] = 0; *len = n; }
    }
    close(fd);
    return p;
}

static void net_free(void) {
    if (cur.net) ncnn_net_destroy(cur.net);
    if (cur.opt) ncnn_option_destroy(cur.opt);
    free(cur.bin);
    memset(&cur, 0, sizeof cur);
}

/* The model on the device (gpu ≥ 0: that Vulkan device; -1 the processor). 0 ok, else a UPS_E_* code. */
static int net_load(int model, int gpu, int threads) {
    if (cur.net && cur.model == model && cur.gpu == gpu && cur.threads == threads) return UPS_OK;
    net_free();
    size_t plen = 0, blen = 0;
    unsigned char *param = read_model(ups_model_param(model), UPS_PARAM_MAX, &plen);
    unsigned char *bin = param ? read_model(ups_model_bin(model), UPS_BIN_MAX, &blen) : NULL;
    if (!param || !bin) { free(param); free(bin); return UPS_E_MODEL; }
    cur.opt = ncnn_option_create();
    ncnn_option_set_num_threads(cur.opt, threads);
    ncnn_option_set_use_vulkan_compute(cur.opt, gpu >= 0);
    cur.net = ncnn_net_create();
    ncnn_net_set_option(cur.net, cur.opt);
    if (gpu >= 0) ncnn_net_set_vulkan_device(cur.net, gpu);
    int bad = ncnn_net_load_param_memory(cur.net, (const char *)param) != 0;
    /* every byte of the weights is read, or the file is wrong */
    if (!bad) bad = ncnn_net_load_model_memory(cur.net, bin) != blen;
    free(param);
    cur.bin = bin;
    if (bad) { net_free(); return UPS_E_MODEL; }
    cur.model = model;
    cur.gpu = gpu;
    cur.threads = threads;
    return UPS_OK;
}

static float unpremul(uint32_t p, int sh) {
    uint32_t a = p >> 24, c = p >> sh & 255;
    if (!a) return 0.f;
    float v = (float)c / (float)a;
    return v > 1.f ? 1.f : v;
}

static uint8_t to8(float v) {
    v = v * 255.f + 0.5f;
    return (uint8_t)(v <= 0.f ? 0 : v >= 255.f ? 255 : (int)v);
}

/* Bilinear alpha of the input at the 4× pixel (ox, oy). */
static uint32_t alpha_at(const uint32_t *px, int w, int h, int ox, int oy) {
    float fx = (ox + 0.5f) / UPS_SCALE - 0.5f, fy = (oy + 0.5f) / UPS_SCALE - 0.5f;
    if (fx < 0) fx = 0;
    if (fy < 0) fy = 0;
    int x0 = (int)fx, y0 = (int)fy, x1 = x0 + 1 < w ? x0 + 1 : w - 1, y1 = y0 + 1 < h ? y0 + 1 : h - 1;
    float tx = fx - x0, ty = fy - y0;
    float a00 = (float)(px[(size_t)y0 * w + x0] >> 24), a01 = (float)(px[(size_t)y0 * w + x1] >> 24);
    float a10 = (float)(px[(size_t)y1 * w + x0] >> 24), a11 = (float)(px[(size_t)y1 * w + x1] >> 24);
    float a = (a00 * (1 - tx) + a01 * tx) * (1 - ty) + (a10 * (1 - tx) + a11 * tx) * ty + 0.5f;
    return a >= 255.f ? 255u : (uint32_t)a;
}

/* One tile: input rect (x, y, tw, th) read with its padding, the network, the 4× pixels written into big. 0 ok. */
static int run_tile(const uint32_t *px, int w, int h, int x, int y, int tw, int th, int alpha, uint32_t *big) {
    int px0 = x - UPS_TILE_PAD < 0 ? 0 : x - UPS_TILE_PAD, py0 = y - UPS_TILE_PAD < 0 ? 0 : y - UPS_TILE_PAD;
    int px1 = x + tw + UPS_TILE_PAD > w ? w : x + tw + UPS_TILE_PAD, py1 = y + th + UPS_TILE_PAD > h ? h : y + th + UPS_TILE_PAD;
    int iw = px1 - px0, ih = py1 - py0;
    ncnn_mat_t in = ncnn_mat_create_3d(iw, ih, 3, NULL);
    if (!in) return UPS_E_MEMORY;
    float *ch[3];
    for (int c = 0; c < 3; c++) ch[c] = ncnn_mat_get_channel_data(in, c);
    for (int j = 0; j < ih; j++)
        for (int i = 0; i < iw; i++) {
            uint32_t p = px[(size_t)(py0 + j) * w + (px0 + i)];
            size_t o = (size_t)j * iw + i;
            ch[0][o] = unpremul(p, 16);
            ch[1][o] = unpremul(p, 8);
            ch[2][o] = unpremul(p, 0);
        }
    ncnn_extractor_t ex = ncnn_extractor_create(cur.net);
    ncnn_mat_t out = NULL;
    int bad = !ex || ncnn_extractor_input(ex, "data", in) || ncnn_extractor_extract(ex, "output", &out) || !out;
    if (!bad) bad = ncnn_mat_get_w(out) != iw * UPS_SCALE || ncnn_mat_get_h(out) != ih * UPS_SCALE || ncnn_mat_get_c(out) != 3;
    if (!bad) {
        const float *oc[3];
        for (int c = 0; c < 3; c++) oc[c] = ncnn_mat_get_channel_data(out, c);
        int ow = iw * UPS_SCALE, W = w * UPS_SCALE;
        int sx = (x - px0) * UPS_SCALE, sy = (y - py0) * UPS_SCALE;
        for (int j = 0; j < th * UPS_SCALE; j++)
            for (int i = 0; i < tw * UPS_SCALE; i++) {
                size_t o = (size_t)(sy + j) * ow + (size_t)(sx + i);
                int X = x * UPS_SCALE + i, Y = y * UPS_SCALE + j;
                uint32_t a = alpha ? alpha_at(px, w, h, X, Y) : 255u;
                uint32_t r = to8(oc[0][o]), g = to8(oc[1][o]), b = to8(oc[2][o]);
                if (a < 255) { r = (r * a + 127) / 255; g = (g * a + 127) / 255; b = (b * a + 127) / 255; }
                big[(size_t)Y * W + X] = a << 24 | r << 16 | g << 8 | b;
            }
    }
    if (out) ncnn_mat_destroy(out);
    if (ex) ncnn_extractor_destroy(ex);
    ncnn_mat_destroy(in);
    return bad ? UPS_E_ENGINE : UPS_OK;
}

static int online_cpus(void) {
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    return n < 1 ? 1 : n > 16 ? 16 : (int)n;
}

int upscale_handle(const DocMsg *m, const JVal *args) {
    (void)args;                                    /* the request is read by ups_parse_request, strictly */
    if (m->h.op != DQ_UPSCALE) return 0;
    uint32_t id = m->h.id;
    long size = m->nfds == 1 ? doc_check_sealed(m->fds[0], 1) : -1;
    UpsReq q;
    int e = size < 0 ? UPS_E_PIXELS : ups_parse_request(m->json, m->len, (uint64_t)size, &q);
    if (e) { reply_err(id, ups_err_name(e), ""); return 1; }
    size_t need = (size_t)q.w * q.h * 4;
    const uint32_t *px = mmap(NULL, need, PROT_READ, MAP_SHARED, m->fds[0], 0);
    if (px == MAP_FAILED) { reply_err(id, ups_err_name(UPS_E_PIXELS), ""); return 1; }
    int alpha = 0;
    for (size_t i = 0; i < (size_t)q.w * q.h && !alpha; i++) alpha = px[i] >> 24 != 255;
    int W = q.w * UPS_SCALE, H = q.h * UPS_SCALE;
    uint32_t *big = malloc((size_t)W * H * 4);
    if (!big) { munmap((void *)px, need); reply_err(id, ups_err_name(UPS_E_MEMORY), ""); return 1; }
    int threads = q.threads ? q.threads : online_cpus();
    char dev[96] = "";
    long budget = 0;
    int gpu = upscale_gpu_allowed && !gpu_failed ? ups_gpu_pick(dev, sizeof dev, &budget) : -1;
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (int attempt = 0; attempt < 2; attempt++) {
        e = net_load(q.model, gpu, threads);
        int tile = q.tile ? q.tile : ups_auto_tile(budget, gpu >= 0);
        int total = ups_tile_count(q.w, q.h, tile), done = 0;
        for (int y = 0; !e && y < q.h; y += tile)
            for (int x = 0; !e && x < q.w; x += tile) {
                e = run_tile(px, q.w, q.h, x, y, x + tile > q.w ? q.w - x : tile, y + tile > q.h ? q.h - y : tile, alpha, big);
                if (!e) {
                    char j[64];
                    int n = snprintf(j, sizeof j, "{\"done\":%d,\"total\":%d}", ++done, total);
                    doc_send(hsock(), DR_PROG, id, j, (size_t)n, NULL, 0);
                }
            }
        if (!e || gpu < 0 || e == UPS_E_MODEL) break;
        /* the card couldn't: the processor, for this job and the rest of the session */
        gpu_failed = 1;
        gpu = -1;
        budget = 0;
        net_free();
    }
    munmap((void *)px, need);
    if (e) { free(big); reply_err(id, ups_err_name(e), ""); return 1; }
    uint32_t *res = big;
    if (q.out_w != W || q.out_h != H) {
        res = malloc((size_t)q.out_w * q.out_h * 4);
        if (!res) { free(big); reply_err(id, ups_err_name(UPS_E_MEMORY), ""); return 1; }
        ups_area_downscale(big, W, H, res, q.out_w, q.out_h);
        free(big);
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    long ms = (t1.tv_sec - t0.tv_sec) * 1000L + (t1.tv_nsec - t0.tv_nsec) / 1000000L;
    char extra[200];
    snprintf(extra, sizeof extra, ",\"backend\":\"%s\",\"device\":\"%s\",\"ms\":%ld", gpu >= 0 ? "vulkan" : "cpu", gpu >= 0 ? dev : "", ms);
    reply_image(id, res, q.out_w, q.out_h, extra);
    free(res);
    return 1;
}

/* before the lockdown (helper.c): what ncnn learns about the processor from /proc and /sys, which the sandbox hides */
void upscale_prepare(void) { (void)ups_cpu_warm(); }

void upscale_exit(void) {
    net_free();
    ups_gpu_done();
}
