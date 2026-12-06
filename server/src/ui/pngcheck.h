/* pngcheck.h — the chunk structure of a PNG, checked before the vendored stb_image sees it.
 *
 * stb_image decides that bytes are a PNG by their 8-byte signature alone and then trusts the chunk lengths it
 * reads. A fuzzer found that a PNG whose first IDAT chunk is empty makes stbi__getn call memcpy(NULL, src, 0),
 * which is undefined behaviour (no byte is touched, but the compiler may assume the pointer is valid). Every
 * place that hands untrusted bytes to stb_image calls png_ok_for_stb (or png_file_ok_for_stb for stbi_load on
 * a path) first. stbi__getn itself also returns early for n == 0 (third_party/stb/stb_image.h), so a file that
 * changes between this check and the decode still can't reach that memcpy.
 *
 * Refused: a length past 2^31-1 or past the end of the bytes, a first chunk that is not a 13-byte IHDR, an empty
 * first IDAT, IEND before any IDAT, and no IEND at all (stb refuses that one too, after decoding). Bytes after
 * IEND are allowed here (stb ignores them); a caller that wants none compares *end with the length.
 *
 * Header only, so the sandboxed helpers that carry their own copy of stb_image (lord-doc, lord-maild, lord-vault,
 * lord-clean, lordos-mcp, ...) use it without linking anything new. */
#ifndef LORD_PNGCHECK_H
#define LORD_PNGCHECK_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define PNGCHECK_SIG "\x89PNG\r\n\x1a\n"   /* a macro: a static array would be unused in most files */

static inline uint32_t pngcheck_be32(const unsigned char *b) {
    return (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3];
}

/* 1 when the bytes start with the PNG signature, the only thing stb_image looks at to pick its PNG loader */
static inline int pngcheck_is_png(const void *p, size_t len) {
    return p && len >= 8 && !memcmp(p, PNGCHECK_SIG, 8);
}

/* One step of the walk, shared by the memory and the file versions. n = chunks seen so far, idat = an IDAT was
 * seen. Returns 1 to go on, 0 to refuse, 2 at a good IEND. */
static inline int pngcheck_chunk(uint32_t cl, const unsigned char *type, size_t room, int *n, int *idat) {
    if (cl > 0x7fffffffu || cl > room) return 0;
    if ((*n)++ == 0 && (memcmp(type, "IHDR", 4) || cl != 13)) return 0;
    if (!memcmp(type, "IDAT", 4)) {
        if (!cl && !*idat) return 0;            /* the stbi__getn(NULL, 0) case */
        *idat = 1;
    }
    if (!memcmp(type, "IEND", 4)) return *idat ? 2 : 0;
    return 1;
}

/* 1 when p[0..len) is a PNG whose chunks are well formed (see the top of the file); *end, when given, is set to
 * the offset just past IEND. 0 for anything else, including bytes that are not a PNG. */
static inline int pngcheck_chunks(const unsigned char *p, size_t len, size_t *end) {
    if (!pngcheck_is_png(p, len)) return 0;
    size_t pos = 8;
    int n = 0, idat = 0;
    while (len - pos >= 12) {
        uint32_t cl = pngcheck_be32(p + pos);
        int r = pngcheck_chunk(cl, p + pos + 4, len - pos - 12, &n, &idat);
        if (!r) return 0;
        pos += 12 + (size_t)cl;
        if (r == 2) { if (end) *end = pos; return 1; }
    }
    return 0;
}

/* The gate before stbi_load_from_memory / stbi_info_from_memory: 1 when stb_image may see the bytes, that is
 * when they are not a PNG (stb picks another loader or refuses them) or a well-formed one. */
static inline int png_ok_for_stb(const void *p, size_t len) {
    return !pngcheck_is_png(p, len) || pngcheck_chunks((const unsigned char *)p, len, NULL);
}

/* The same gate for stbi_load / stbi_info on a path: walks the chunk headers with fseek, without reading the
 * pixels. 1 when the file is not a PNG or a well-formed one; 0 when it is a malformed PNG or can't be read. */
static inline int png_file_ok_for_stb(const char *path) {
    FILE *f = path ? fopen(path, "rb") : NULL;
    if (!f) return 0;
    unsigned char hdr[8];
    int ok = 0;
    if (fread(hdr, 1, 8, f) != 8) { ok = 1; goto out; }      /* too short to be a PNG: stb refuses it on its own */
    if (memcmp(hdr, PNGCHECK_SIG, 8)) { ok = 1; goto out; }
    if (fseek(f, 0, SEEK_END)) goto out;
    long size = ftell(f);
    if (size < 8 || fseek(f, 8, SEEK_SET)) goto out;
    size_t len = (size_t)size, pos = 8;
    int n = 0, idat = 0;
    while (len - pos >= 12) {
        if (fread(hdr, 1, 8, f) != 8) break;
        uint32_t cl = pngcheck_be32(hdr);
        int r = pngcheck_chunk(cl, hdr + 4, len - pos - 12, &n, &idat);
        if (!r) break;
        pos += 12 + (size_t)cl;
        if (r == 2) { ok = 1; break; }
        if (fseek(f, (long)pos, SEEK_SET)) break;
    }
out:
    fclose(f);
    return ok;
}

#endif
