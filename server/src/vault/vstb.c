/* vstb.c — stb_image using smem memory (see vstb.h). */
#include "vstb.h"
#include "smem.h"

#include <string.h>

#define STBI_MALLOC(sz) sm_alloc(sz)
#define STBI_REALLOC(p, sz) sm_realloc(p, sz)
#define STBI_FREE(p) sm_free(p)
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_FAILURE_STRINGS
#define STBI_NO_GIF
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_MAX_DIMENSIONS 8192
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wshift-negative-value"
#endif
#include "stb_image.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
#include "../ui/pngcheck.h"

size_t vstb_gunzip_size(const uint8_t *in, size_t len) {
    if (len < 18 || in[0] != 0x1f || in[1] != 0x8b || in[2] != 8) return 0;
    const uint8_t *t = in + len - 4;
    return (size_t)t[0] | (size_t)t[1] << 8 | (size_t)t[2] << 16 | (size_t)t[3] << 24;
}

uint8_t *vstb_gunzip(const uint8_t *in, size_t len, size_t max, size_t *outlen) {
    /* 10-byte header (1f 8b 08 flg mtime xfl os) + optional fields + deflate + crc32 + isize */
    if (len < 18 || len > 0x7fffffff || in[0] != 0x1f || in[1] != 0x8b || in[2] != 8) return NULL;
    uint8_t flg = in[3];
    size_t p = 10;
    if (flg & 4) { if (p + 2 > len) return NULL; size_t x = in[p] | (size_t)in[p + 1] << 8; p += 2 + x; }
    if (flg & 8) { while (p < len && in[p]) p++; p++; }
    if (flg & 16) { while (p < len && in[p]) p++; p++; }
    if (flg & 2) p += 2;
    if (p + 8 > len) return NULL;
    /* Into exactly the size its trailer states, never growing: what a small file can make us take is known, and refused,
     * before a byte is inflated. Deflate can't do better than 1032 to 1, so a bigger claim is false. */
    size_t want = vstb_gunzip_size(in, len), dn = len - p - 8;
    if (want > max || want > 0x7fffffff || want / 1032 > dn) return NULL;
    uint8_t *out = sm_alloc(want + 1);
    if (!out) return NULL;
    if (stbi_zlib_decode_noheader_buffer((char *)out, (int)want, (const char *)in + p, (int)dn) != (int)want) { sm_free(out); return NULL; }
    *outlen = want;
    return out;
}

uint32_t *vstb_decode_argb(const uint8_t *in, size_t len, int *w, int *h) {
    if (len > 0x7fffffff) return NULL;
    int comp = 0;
    if (!png_ok_for_stb(in, len)) return NULL;
    unsigned char *px = stbi_load_from_memory(in, (int)len, w, h, &comp, 4);
    if (!px) return NULL;
    size_t n = (size_t)*w * (size_t)*h;
    uint32_t *out = sm_alloc(n * 4);
    if (out) for (size_t i = 0; i < n; i++)
        out[i] = (uint32_t)px[4 * i + 3] << 24 | (uint32_t)px[4 * i] << 16 | (uint32_t)px[4 * i + 1] << 8 | px[4 * i + 2];
    sm_free(px);
    return out;
}
