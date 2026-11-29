/* upsproto.c — the image upscaling job's checks, sizes and tiling, shared by lord-server and lord-upscale (upsproto.h). */
#include "upsproto.h"
#include "../sec/json.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static const char *const MODEL_NAME[UPS_MODEL_COUNT] = { NULL, "x4plus", "x4plus-anime" };
static const char *const MODEL_PARAM[UPS_MODEL_COUNT] = { NULL, "realesrgan-x4plus.param", "realesrgan-x4plus-anime.param" };
static const char *const MODEL_BIN[UPS_MODEL_COUNT] = { NULL, "realesrgan-x4plus.bin", "realesrgan-x4plus-anime.bin" };
static const char *const ERR_NAME[UPS_E_COUNT] = { "ok", "bad-request", "bad-size", "too-large", "no-model", "bad-image",
                                                   "memory", "engine" };

int ups_model_id(const char *name) {
    if (!name) return UPS_MODEL_NONE;
    for (int i = 1; i < UPS_MODEL_COUNT; i++) if (!strcmp(name, MODEL_NAME[i])) return i;
    return UPS_MODEL_NONE;
}
const char *ups_model_name(int m) { return m > 0 && m < UPS_MODEL_COUNT ? MODEL_NAME[m] : NULL; }
const char *ups_model_param(int m) { return m > 0 && m < UPS_MODEL_COUNT ? MODEL_PARAM[m] : NULL; }
const char *ups_model_bin(int m) { return m > 0 && m < UPS_MODEL_COUNT ? MODEL_BIN[m] : NULL; }
const char *ups_err_name(int e) { return e >= 0 && e < UPS_E_COUNT ? ERR_NAME[e] : "engine"; }

int ups_out_size(long w, long h, int *ow, int *oh) {
    if (w < 1 || h < 1) return UPS_E_SIZE;
    if (w > UPS_IN_MAX_SIDE || h > UPS_IN_MAX_SIDE || w * h > UPS_IN_MAX_PIXELS) return UPS_E_TOO_LARGE;
    long W = w * UPS_SCALE, H = h * UPS_SCALE;
    /* the largest scale s ≤ 1 with W·s × H·s within both caps */
    double s = 1.0;
    if ((double)W * H > (double)UPS_OUT_MAX_PIXELS) s = sqrt((double)UPS_OUT_MAX_PIXELS / ((double)W * H));
    if (W * s > UPS_OUT_MAX_SIDE) s = (double)UPS_OUT_MAX_SIDE / W;
    if (H * s > UPS_OUT_MAX_SIDE) s = (double)UPS_OUT_MAX_SIDE / H;
    long rw = s >= 1.0 ? W : (long)floor(W * s + 1e-9), rh = s >= 1.0 ? H : (long)floor(H * s + 1e-9);
    /* rounding may leave the area one row over the cap: take it off the longer side */
    while (rw * rh > UPS_OUT_MAX_PIXELS) { if (rw >= rh) rw--; else rh--; }
    if (rw < 1) rw = 1;
    if (rh < 1) rh = 1;
    if (ow) *ow = (int)rw;
    if (oh) *oh = (int)rh;
    return UPS_OK;
}

/* a whole number in lo..hi, or `bad` */
static long whole(const JVal *v, long lo, long hi, long bad) {
    if (!v || v->type != J_NUM || !isfinite(v->num) || v->num != floor(v->num) || v->num < lo || v->num > hi) return bad;
    return (long)v->num;
}

int ups_parse_request(const char *json, size_t len, uint64_t fd_size, UpsReq *out) {
    if (!json || !len || len > 512 || !out) return UPS_E_REQUEST;
    JDoc d = { 0 };
    if (json_parse(json, len, &d, NULL, 0)) return UPS_E_REQUEST;
    int r = UPS_E_REQUEST;
    UpsReq q = { 0 };
    const JVal *root = d.root;
    if (!root || root->type != J_OBJ) goto done;
    for (const JVal *k = root->kid; k; k = k->next)        /* only the fields it knows */
        if (strcmp(k->key, "w") && strcmp(k->key, "h") && strcmp(k->key, "model") && strcmp(k->key, "tile") &&
            strcmp(k->key, "threads")) goto done;
    long w = whole(json_get(root, "w"), 1, 1L << 30, -1), h = whole(json_get(root, "h"), 1, 1L << 30, -1);
    if (w < 0 || h < 0) goto done;
    const JVal *tv = json_get(root, "tile"), *nv = json_get(root, "threads");
    long tile = tv ? whole(tv, 0, UPS_TILE_MAX, -1) : 0, threads = nv ? whole(nv, 0, UPS_THREADS_MAX, -1) : 0;
    if (tile < 0 || (tile > 0 && tile < UPS_TILE_MIN) || threads < 0) goto done;
    const JVal *mv = json_get(root, "model");
    if (!mv || mv->type != J_STR) goto done;
    q.model = ups_model_id(mv->str);
    if (!q.model || strlen(mv->str) != mv->len) { r = UPS_E_MODEL; goto done; }
    r = ups_out_size(w, h, &q.out_w, &q.out_h);
    if (r) goto done;
    if (fd_size < (uint64_t)w * (uint64_t)h * 4u) { r = UPS_E_PIXELS; goto done; }
    q.w = (int)w;
    q.h = (int)h;
    q.tile = (int)tile;
    q.threads = (int)threads;
    *out = q;
    r = UPS_OK;
done:
    json_free(&d);
    return r;
}

size_t ups_format_request(const UpsReq *r, char *buf, size_t cap) {
    const char *m = r ? ups_model_name(r->model) : NULL;
    if (!m || !buf) return 0;
    int n = snprintf(buf, cap, "{\"w\":%d,\"h\":%d,\"model\":\"%s\",\"tile\":%d,\"threads\":%d}", r->w, r->h, m, r->tile,
                     r->threads);
    return n > 0 && (size_t)n < cap ? (size_t)n : 0;
}

int ups_check_reply(const char *json, size_t len, const UpsReq *r, char *backend, size_t bn) {
    if (!json || !len || len > 512 || !r) return UPS_E_REQUEST;
    JDoc d = { 0 };
    if (json_parse(json, len, &d, NULL, 0)) return UPS_E_REQUEST;
    int ok = 0;
    const JVal *root = d.root;
    if (root && root->type == J_OBJ) {
        long w = whole(json_get(root, "w"), 1, UPS_OUT_MAX_SIDE, -1), h = whole(json_get(root, "h"), 1, UPS_OUT_MAX_SIDE, -1);
        const char *b = json_str(root, "backend");
        ok = w == r->out_w && h == r->out_h && b && (!strcmp(b, "vulkan") || !strcmp(b, "cpu"));
        if (ok && backend && bn) snprintf(backend, bn, "%s", b);
    }
    json_free(&d);
    return ok ? UPS_OK : UPS_E_REQUEST;
}

int ups_tile_count(int w, int h, int t) {
    if (w < 1 || h < 1 || t < 1) return 0;
    long n = (long)((w + t - 1) / t) * ((h + t - 1) / t);
    return n > 1 << 20 ? 0 : (int)n;
}

int ups_auto_tile(long mb, int gpu) {
    if (!gpu) return 128;
    return mb >= 1900 ? 200 : mb >= 550 ? 100 : mb >= 190 ? 64 : 32;
}

/* One axis's weights: for each output index, the input range [i0, i1] and the coverage of its ends. */
typedef struct { int i0, i1; float w0, w1; } Span;

static void spans(int sn, int dn, Span *sp) {
    double k = (double)sn / dn;
    for (int o = 0; o < dn; o++) {
        double a = o * k, b = (o + 1) * k;
        int i0 = (int)floor(a), i1 = (int)ceil(b) - 1;
        if (i1 >= sn) i1 = sn - 1;
        if (i0 > i1) i0 = i1;
        sp[o].i0 = i0;
        sp[o].i1 = i1;
        sp[o].w0 = (float)((i0 + 1 < b ? i0 + 1 : b) - a);
        sp[o].w1 = i1 > i0 ? (float)(b - i1) : sp[o].w0;
    }
}

void ups_area_downscale(const uint32_t *src, int sw, int sh, uint32_t *dst, int dw, int dh) {
    Span sx[UPS_OUT_MAX_SIDE], sy[UPS_OUT_MAX_SIDE];
    if (dw < 1 || dh < 1 || dw > sw || dh > sh || dw > UPS_OUT_MAX_SIDE || dh > UPS_OUT_MAX_SIDE) return;
    spans(sw, dw, sx);
    spans(sh, dh, sy);
    double norm = (double)dw * dh / ((double)sw * sh);
    for (int y = 0; y < dh; y++) {
        for (int x = 0; x < dw; x++) {
            float acc[4] = { 0, 0, 0, 0 };
            for (int j = sy[y].i0; j <= sy[y].i1; j++) {
                float wy = j == sy[y].i0 ? sy[y].w0 : j == sy[y].i1 ? sy[y].w1 : 1.f;
                const uint32_t *row = src + (size_t)j * (size_t)sw;
                for (int i = sx[x].i0; i <= sx[x].i1; i++) {
                    float wx = i == sx[x].i0 ? sx[x].w0 : i == sx[x].i1 ? sx[x].w1 : 1.f, wgt = wx * wy;
                    uint32_t p = row[i];
                    acc[0] += wgt * (float)(p >> 24);
                    acc[1] += wgt * (float)(p >> 16 & 255);
                    acc[2] += wgt * (float)(p >> 8 & 255);
                    acc[3] += wgt * (float)(p & 255);
                }
            }
            uint32_t c[4];
            for (int k = 0; k < 4; k++) {
                double v = acc[k] * norm + 0.5;
                c[k] = v < 0 ? 0 : v > 255 ? 255 : (uint32_t)v;
            }
            if (c[1] > c[0]) c[1] = c[0];           /* premultiplied: no channel above alpha */
            if (c[2] > c[0]) c[2] = c[0];
            if (c[3] > c[0]) c[3] = c[0];
            dst[(size_t)y * (size_t)dw + (size_t)x] = c[0] << 24 | c[1] << 16 | c[2] << 8 | c[3];
        }
    }
}
