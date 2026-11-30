/* upscale_proto_test.c — the image upscaling job's shared rules (src/upscale/upsproto.c), without ncnn or a model:
 * the request's parser (valid requests, every refusal, a fuzz of random and mutated JSON under ASan and UBSan), the
 * result's size and its caps, the tiles, lord-server's check of the helper's answer, and the area filter. */
#include "upscale/upsproto.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static int parse(const char *j, uint64_t fd, UpsReq *q) { return ups_parse_request(j, strlen(j), fd, q); }

static void sizes(void) {
    int w, h;
    CHECK(ups_out_size(1920, 1080, &w, &h) == UPS_OK && w == 3840 && h == 2160, "1080p → %dx%d", w, h);
    CHECK(ups_out_size(960, 540, &w, &h) == UPS_OK && w == 3840 && h == 2160, "540p is the whole 4×: %dx%d", w, h);
    CHECK(ups_out_size(640, 480, &w, &h) == UPS_OK && w == 2560 && h == 1920, "640x480 → %dx%d", w, h);
    CHECK(ups_out_size(1672, 941, &w, &h) == UPS_OK && (long)w * h <= UPS_OUT_MAX_PIXELS && w >= 3838 && w <= 3840, "the wallpapers' 1672x941 → %dx%d", w, h);
    CHECK(ups_out_size(1, 1, &w, &h) == UPS_OK && w == 4 && h == 4, "1x1 → 4x4");
    CHECK(ups_out_size(4096, 1, &w, &h) == UPS_OK && w <= UPS_OUT_MAX_SIDE && h >= 1, "a line: %dx%d", w, h);
    CHECK(ups_out_size(1, 4096, &w, &h) == UPS_OK && h <= UPS_OUT_MAX_SIDE && w >= 1, "a column: %dx%d", w, h);
    CHECK(ups_out_size(0, 10, &w, &h) == UPS_E_SIZE, "no width");
    CHECK(ups_out_size(10, -1, &w, &h) == UPS_E_SIZE, "a negative height");
    CHECK(ups_out_size(4097, 10, &w, &h) == UPS_E_TOO_LARGE, "a side over 4096");
    CHECK(ups_out_size(1921, 1080, &w, &h) == UPS_E_TOO_LARGE, "over Full HD's area");
    CHECK(ups_out_size(2000, 1000, &w, &h) == UPS_OK, "2000x1000 is under Full HD's area");
    /* every size in a sweep: within the caps, never larger than 4×, the aspect within a pixel */
    for (int a = 1; a <= 2100; a += 37)
        for (int b = 1; b <= 2100; b += 41) {
            if ((long)a * b > UPS_IN_MAX_PIXELS) continue;
            int ok = ups_out_size(a, b, &w, &h) == UPS_OK && w >= 1 && h >= 1 && w <= 4 * a && h <= 4 * b &&
                     w <= UPS_OUT_MAX_SIDE && h <= UPS_OUT_MAX_SIDE && (long)w * h <= UPS_OUT_MAX_PIXELS;
            double asp = (double)a / b, got = (double)w / h;
            ok = ok && (w < 8 || h < 8 || (got / asp > 0.97 && got / asp < 1.03));
            if (!ok) { CHECK(0, "%dx%d → %dx%d", a, b, w, h); return; }
        }
    checks++;
}

static void requests(void) {
    UpsReq q;
    CHECK(parse("{\"w\":640,\"h\":480,\"model\":\"x4plus\",\"tile\":0,\"threads\":0}", 640 * 480 * 4, &q) == UPS_OK &&
          q.w == 640 && q.h == 480 && q.model == UPS_MODEL_X4PLUS && q.out_w == 2560 && q.out_h == 1920, "a plain request");
    CHECK(parse("{\"model\":\"x4plus-anime\",\"h\":2,\"w\":3}", 24, &q) == UPS_OK && q.model == UPS_MODEL_ANIME && q.tile == 0, "any order, defaults");
    CHECK(parse("{\"w\":64,\"h\":64,\"model\":\"x4plus\",\"tile\":32,\"threads\":64}", 64 * 64 * 4, &q) == UPS_OK && q.tile == 32 && q.threads == 64, "tile and threads");
    struct { const char *j; uint64_t fd; int want; } bad[] = {
        { "", 100, UPS_E_REQUEST },
        { "[]", 100, UPS_E_REQUEST },
        { "{\"w\":1,\"h\":1}", 4, UPS_E_REQUEST },                                         /* no model */
        { "{\"w\":1,\"h\":1,\"model\":3}", 4, UPS_E_REQUEST },
        { "{\"w\":1,\"h\":1,\"model\":\"x2\"}", 4, UPS_E_MODEL },
        { "{\"w\":1,\"h\":1,\"model\":\"../x4plus\"}", 4, UPS_E_MODEL },
        { "{\"w\":1,\"h\":1,\"model\":\"X4PLUS\"}", 4, UPS_E_MODEL },
        { "{\"w\":1.5,\"h\":1,\"model\":\"x4plus\"}", 8, UPS_E_REQUEST },
        { "{\"w\":\"1\",\"h\":1,\"model\":\"x4plus\"}", 8, UPS_E_REQUEST },
        { "{\"w\":0,\"h\":1,\"model\":\"x4plus\"}", 8, UPS_E_REQUEST },
        { "{\"w\":-3,\"h\":1,\"model\":\"x4plus\"}", 8, UPS_E_REQUEST },
        { "{\"w\":1e300,\"h\":1,\"model\":\"x4plus\"}", 8, UPS_E_REQUEST },
        { "{\"w\":5000,\"h\":1,\"model\":\"x4plus\"}", 20000, UPS_E_TOO_LARGE },
        { "{\"w\":1921,\"h\":1080,\"model\":\"x4plus\"}", 1921ULL * 1080 * 4, UPS_E_TOO_LARGE },
        { "{\"w\":2,\"h\":2,\"model\":\"x4plus\"}", 15, UPS_E_PIXELS },                    /* memfd one byte short */
        { "{\"w\":2,\"h\":2,\"model\":\"x4plus\",\"tile\":31}", 16, UPS_E_REQUEST },
        { "{\"w\":2,\"h\":2,\"model\":\"x4plus\",\"tile\":401}", 16, UPS_E_REQUEST },
        { "{\"w\":2,\"h\":2,\"model\":\"x4plus\",\"threads\":65}", 16, UPS_E_REQUEST },
        { "{\"w\":2,\"h\":2,\"model\":\"x4plus\",\"threads\":-1}", 16, UPS_E_REQUEST },
        { "{\"w\":2,\"h\":2,\"model\":\"x4plus\",\"path\":\"/etc/shadow\"}", 16, UPS_E_REQUEST },   /* unknown field */
        { "{\"w\":2,\"h\":2,\"model\":\"x4plus\",\"w\":3}", 16, UPS_E_REQUEST },          /* duplicate key */
        { "{\"w\":2,\"h\":2,\"model\":\"x4plus\"} ", 16, UPS_E_REQUEST + 0 * 99 },           /* trailing space is JSON */
        { "{\"w\":2,\"h\":2,\"model\":\"x4plus\"}x", 16, UPS_E_REQUEST },
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        int r = parse(bad[i].j, bad[i].fd, &q);
        if (i == 21) { CHECK(r == UPS_OK, "whitespace after the object is fine (%d)", r); continue; }
        CHECK(r == bad[i].want, "refusal %zu (%s): %d, wanted %d", i, bad[i].j, r, bad[i].want);
    }
    /* a length that cuts the text, and one over the cap */
    const char *j = "{\"w\":2,\"h\":2,\"model\":\"x4plus\"}";
    CHECK(ups_parse_request(j, strlen(j) - 1, 16, &q) != UPS_OK, "a cut request");
    char big[600];
    memset(big, ' ', sizeof big);
    memcpy(big, j, strlen(j));
    CHECK(ups_parse_request(big, sizeof big, 16, &q) == UPS_E_REQUEST, "over 512 bytes");
    CHECK(ups_parse_request(NULL, 4, 16, &q) == UPS_E_REQUEST, "no text");
    /* the request lord-server writes reads back the same */
    UpsReq r = { .w = 300, .h = 200, .model = UPS_MODEL_ANIME, .tile = 64, .threads = 3 }, back;
    ups_out_size(r.w, r.h, &r.out_w, &r.out_h);
    char buf[160];
    size_t n = ups_format_request(&r, buf, sizeof buf);
    CHECK(n && ups_parse_request(buf, n, 300 * 200 * 4, &back) == UPS_OK && back.w == 300 && back.model == UPS_MODEL_ANIME &&
          back.tile == 64 && back.threads == 3 && back.out_w == r.out_w, "format → parse");
    CHECK(ups_format_request(&r, buf, 20) == 0, "a buffer too small");
    UpsReq none = { .w = 1, .h = 1, .model = 0 };
    CHECK(ups_format_request(&none, buf, sizeof buf) == 0, "no model, no request");
    CHECK(ups_model_param(UPS_MODEL_X4PLUS) && !strcmp(ups_model_bin(UPS_MODEL_ANIME), "realesrgan-x4plus-anime.bin"), "file names");
    CHECK(!ups_model_param(0) && !ups_model_bin(UPS_MODEL_COUNT) && !ups_model_name(-1), "no file for an unknown model");
    CHECK(!strcmp(ups_err_name(UPS_E_TOO_LARGE), "too-large") && !strcmp(ups_err_name(999), "engine"), "error names");
}

static void replies(void) {
    UpsReq q = { .w = 1920, .h = 1080, .model = UPS_MODEL_X4PLUS };
    ups_out_size(q.w, q.h, &q.out_w, &q.out_h);
    char b[16];
    const char *good = "{\"w\":3840,\"h\":2160,\"backend\":\"vulkan\",\"device\":\"AMD Radeon RX 580 Series\",\"ms\":31000}";
    CHECK(ups_check_reply(good, strlen(good), &q, b, sizeof b) == UPS_OK && !strcmp(b, "vulkan"), "a good answer");
    const char *bad[] = {
        "{\"w\":3840,\"h\":2161,\"backend\":\"cpu\"}",             /* not the size asked */
        "{\"w\":7680,\"h\":4320,\"backend\":\"cpu\"}",
        "{\"w\":3840,\"h\":2160,\"backend\":\"cuda\"}",            /* not a backend of the list */
        "{\"w\":3840,\"h\":2160}",
        "{\"w\":3840.5,\"h\":2160,\"backend\":\"cpu\"}",
        "{\"w\":\"3840\",\"h\":2160,\"backend\":\"cpu\"}",
        "not json",
        "",
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++)
        CHECK(ups_check_reply(bad[i], strlen(bad[i]), &q, b, sizeof b) != UPS_OK, "bad answer %zu accepted", i);
}

static void tiles(void) {
    CHECK(ups_tile_count(1920, 1080, 200) == 10 * 6, "1080p in 200-pixel tiles");
    CHECK(ups_tile_count(1, 1, 32) == 1 && ups_tile_count(0, 1, 32) == 0 && ups_tile_count(5, 5, 0) == 0, "edge cases");
    CHECK(ups_auto_tile(8192, 1) == 200 && ups_auto_tile(1000, 1) == 100 && ups_auto_tile(300, 1) == 64 && ups_auto_tile(10, 1) == 32 &&
          ups_auto_tile(0, 0) == 128, "automatic tile sizes");
}

static void area(void) {
    /* 4 × 2 → 2 × 1: each output pixel is the mean of a 2 × 2 block */
    uint32_t src[8] = { 0xff000000, 0xff0000ff, 0xff00ff00, 0xffff0000,
                        0xff000000, 0xff0000ff, 0xff00ff00, 0xffff0000 };
    uint32_t dst[2];
    ups_area_downscale(src, 4, 2, dst, 2, 1);
    CHECK(dst[0] == 0xff000080 && dst[1] == 0xff808000, "2× box: %08x %08x", dst[0], dst[1]);
    /* a flat picture stays flat at any ratio, and premultiplied stays valid */
    static uint32_t flat[97 * 61], out[40 * 25];
    for (size_t i = 0; i < sizeof flat / 4; i++) flat[i] = 0x80402010;
    ups_area_downscale(flat, 97, 61, out, 40, 25);
    int same = 1;
    for (size_t i = 0; i < sizeof out / 4; i++) same &= out[i] == 0x80402010;
    CHECK(same, "a flat picture stays flat: %08x", out[0]);
    /* out-of-range sizes write nothing */
    uint32_t keep = 0x12345678;
    ups_area_downscale(src, 4, 2, &keep, 5, 1);
    CHECK(keep == 0x12345678, "an enlargement is refused");
}

/* random bytes, and valid requests with bytes changed, inserted or cut: never a crash, never a request out of range */
static void fuzz(void) {
    srand(1234);
    const char *seeds[] = { "{\"w\":640,\"h\":480,\"model\":\"x4plus\",\"tile\":0,\"threads\":0}",
                            "{\"w\":1920,\"h\":1080,\"model\":\"x4plus-anime\",\"tile\":200,\"threads\":8}" };
    const char alphabet[] = "{}[]\":,0123456789-.eE+ \\uwhtmodelxplusanimeto\x00\xff\x80";
    int accepted = 0;
    for (int it = 0; it < 300000; it++) {
        char buf[600];
        size_t n;
        if (it % 3 == 0) {
            n = (size_t)(rand() % 120);
            for (size_t i = 0; i < n; i++) buf[i] = alphabet[rand() % (int)(sizeof alphabet - 1)];
        } else {
            const char *s = seeds[it & 1];
            n = strlen(s);
            memcpy(buf, s, n);
            int edits = 1 + rand() % 4;
            for (int e = 0; e < edits && n < sizeof buf - 2; e++) {
                size_t at = (size_t)rand() % (n ? n : 1);
                switch (rand() % 3) {
                case 0: buf[at] = alphabet[rand() % (int)(sizeof alphabet - 1)]; break;
                case 1: memmove(buf + at + 1, buf + at, n - at); buf[at] = alphabet[rand() % (int)(sizeof alphabet - 1)]; n++; break;
                default: if (n > 1) { memmove(buf + at, buf + at + 1, n - at - 1); n--; }
                }
            }
        }
        UpsReq q;
        uint64_t fd = (uint64_t)(rand() % 3 == 0 ? rand() : 1920 * 1080 * 4);
        if (ups_parse_request(buf, n, fd, &q) == UPS_OK) {
            accepted++;
            int ok = q.w >= 1 && q.h >= 1 && q.w <= UPS_IN_MAX_SIDE && q.h <= UPS_IN_MAX_SIDE && (long)q.w * q.h <= UPS_IN_MAX_PIXELS &&
                     q.model > 0 && q.model < UPS_MODEL_COUNT && (q.tile == 0 || (q.tile >= UPS_TILE_MIN && q.tile <= UPS_TILE_MAX)) &&
                     q.threads >= 0 && q.threads <= UPS_THREADS_MAX && (uint64_t)q.w * q.h * 4 <= fd &&
                     (long)q.out_w * q.out_h <= UPS_OUT_MAX_PIXELS;
            if (!ok) { CHECK(0, "fuzz accepted an out-of-range request: %.*s", (int)n, buf); return; }
        }
        char b[16];
        UpsReq r = { .w = 640, .h = 480, .model = 1, .out_w = 2560, .out_h = 1920 };
        (void)ups_check_reply(buf, n, &r, b, sizeof b);
    }
    checks++;
    printf("fuzz: 300000 inputs, %d accepted, all within the limits\n", accepted);
}

int main(void) {
    sizes();
    requests();
    replies();
    tiles();
    area();
    fuzz();
    printf("upscale-proto-test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
