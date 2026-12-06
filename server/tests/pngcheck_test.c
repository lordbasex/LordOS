/* pngcheck_test.c — the PNG chunk check every stb_image decode goes through (src/ui/pngcheck.h), and the
 * vendored stbi__getn that no longer calls memcpy(NULL, src, 0). Built with UBSan: without the stb_image.h change,
 * decoding "empty first IDAT" below stops with "null pointer passed as argument 1". */
#include "../src/ui/pngcheck.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "stb_image.h"

static int bad;
#define OK(name, cond) do { if (!(cond)) { printf("FAIL %s\n", name); bad++; } } while (0)

/* 2x2 RGBA, red; CRCs right (stb doesn't check them, the walk doesn't either) */
static const unsigned char SIG_IHDR[] = {
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x02,
    0x00, 0x00, 0x00, 0x02, 0x08, 0x06, 0x00, 0x00, 0x00, 0x72, 0xb6, 0x0d, 0x24 };
static const unsigned char EMPTY_IDAT[] = { 0x00, 0x00, 0x00, 0x00, 0x49, 0x44, 0x41, 0x54, 0x35, 0xaf, 0x06, 0x1e };
static const unsigned char IDAT[] = {
    0x00, 0x00, 0x00, 0x11, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9c, 0x63, 0xf8, 0xcf, 0xc0, 0xf0, 0x1f, 0x84, 0x19, 0x60, 0x0c,
    0x00, 0x47, 0xca, 0x07, 0xf9, 0x67, 0x59, 0x6e, 0xb7 };
static const unsigned char IEND[] = { 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82 };

static unsigned char buf[256];
static size_t n;
static void put(const void *p, size_t k) { memcpy(buf + n, p, k); n += k; }
static void start(void) { n = 0; put(SIG_IHDR, sizeof SIG_IHDR); }

static int file_ok(const char *dir) {
    char path[256];
    snprintf(path, sizeof path, "%s/t.png", dir);
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    fwrite(buf, 1, n, f);
    fclose(f);
    int r = png_file_ok_for_stb(path);
    unlink(path);
    return r;
}

int main(void) {
    char dir[] = "/tmp/pngcheck-XXXXXX";
    if (!mkdtemp(dir)) { perror("mkdtemp"); return 1; }
    int w, h, c;
    size_t end = 0;

    start(); put(IDAT, sizeof IDAT); put(IEND, sizeof IEND);
    OK("good", pngcheck_chunks(buf, n, &end) && end == n && png_ok_for_stb(buf, n) && file_ok(dir) == 1);
    unsigned char *px = stbi_load_from_memory(buf, (int)n, &w, &h, &c, 4);
    OK("good decodes", px && w == 2 && h == 2 && px[0] == 255 && px[3] == 255);
    stbi_image_free(px);

    put("junk", 4);
    OK("bytes after IEND allowed, end says where IEND stops", pngcheck_chunks(buf, n, &end) && end == n - 4 && file_ok(dir) == 1);

    /* the fuzzer's case: refused by the check, and stb itself (patched stbi__getn) decodes it without UB */
    start(); put(EMPTY_IDAT, sizeof EMPTY_IDAT); put(IDAT, sizeof IDAT); put(IEND, sizeof IEND);
    OK("empty first IDAT refused", !png_ok_for_stb(buf, n) && file_ok(dir) == 0);
    px = stbi_load_from_memory(buf, (int)n, &w, &h, &c, 4);
    OK("empty first IDAT: stb without UB", px && w == 2 && h == 2);
    stbi_image_free(px);

    start(); put(IDAT, sizeof IDAT); put(EMPTY_IDAT, sizeof EMPTY_IDAT); put(IEND, sizeof IEND);
    OK("a later empty IDAT is legal", png_ok_for_stb(buf, n) && file_ok(dir) == 1);

    start(); put(IEND, sizeof IEND);
    OK("IEND before any IDAT", !png_ok_for_stb(buf, n) && file_ok(dir) == 0);

    start(); put(IDAT, sizeof IDAT);
    OK("no IEND", !png_ok_for_stb(buf, n) && file_ok(dir) == 0);

    start(); put(IDAT, sizeof IDAT); put(IEND, sizeof IEND);
    buf[33 + 3] = 0x40;                                 /* the IDAT claims 64 bytes; there are fewer */
    OK("chunk past the end", !png_ok_for_stb(buf, n) && file_ok(dir) == 0);
    buf[33] = 0x80; buf[33 + 3] = 0x11;                 /* 2^31 + 17 */
    OK("length past 2^31-1", !png_ok_for_stb(buf, n) && file_ok(dir) == 0);

    start(); put(IDAT, sizeof IDAT); put(IEND, sizeof IEND);
    memcpy(buf + 12, "IHDX", 4);
    OK("first chunk not IHDR", !png_ok_for_stb(buf, n) && file_ok(dir) == 0);
    start(); put(IDAT, sizeof IDAT); put(IEND, sizeof IEND);
    buf[11] = 12;
    OK("IHDR not 13 bytes", !png_ok_for_stb(buf, n) && file_ok(dir) == 0);

    OK("cut after the signature", !png_ok_for_stb(SIG_IHDR, 20) && !png_ok_for_stb(SIG_IHDR, 8));
    OK("not a PNG goes to stb as before", png_ok_for_stb("GIF89a\1\0\1\0", 10) && png_ok_for_stb("", 0) && png_ok_for_stb(NULL, 0));
    OK("pngcheck_chunks wants a PNG", !pngcheck_chunks((const unsigned char *)"GIF89a\1\0\1\0", 10, NULL));
    n = 0; put("\xff\xd8\xff\xe0", 4);
    OK("a JPEG file passes to stb", file_ok(dir) == 1);
    OK("a missing file is refused", png_file_ok_for_stb("/nonexistent/x.png") == 0 && png_file_ok_for_stb(NULL) == 0);

    rmdir(dir);
    if (bad) { printf("pngcheck-test: %d failed\n", bad); return 1; }
    printf("pngcheck-test: all passed\n");
    return 0;
}
