/* droidiconchk.c — the plain checks of Android app icons (see droidiconchk.h). */
#include "droidiconchk.h"

#include <string.h>

int droidicon_pkg_ok(const char *pkg) {
    if (!pkg) return 0;
    size_t n = strlen(pkg);
    if (!n || n > DROIDICON_PKG_MAX) return 0;
    int segs = 0, start = 1;
    for (size_t i = 0; i < n; i++) {
        char c = pkg[i];
        if (c == '.') { if (start) return 0; start = 1; continue; }
        int alpha = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
        if (start) { if (!alpha) return 0; segs++; start = 0; continue; }
        if (!alpha && !(c >= '0' && c <= '9') && c != '_') return 0;
    }
    return !start && segs >= 2;
}

static uint32_t be32(const unsigned char *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

const char *droidicon_check(const unsigned char *b, size_t n) {
    static const unsigned char sig[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
    if (!b || n < 8 + 25 + 12) return "too short";
    if (n > DROIDICON_MAX_BYTES) return "too large";
    if (memcmp(b, sig, 8)) return "not a PNG";
    if (be32(b + 8) != 13 || memcmp(b + 12, "IHDR", 4)) return "IHDR not first";
    if (be32(b + 16) != DROIDICON_DIM || be32(b + 20) != DROIDICON_DIM) return "not the exporter's size";
    if (b[24] != 8 || b[25] != 6) return "not 8-bit RGBA";
    if (b[26] || b[27]) return "bad IHDR";
    if (b[28]) return "interlaced";
    size_t off = 8;
    int idat = 0, iend = 0;
    while (off + 12 <= n) {
        uint32_t l = be32(b + off);
        if (l > n - off - 12) return "chunk past end";
        if (!memcmp(b + off + 4, "IDAT", 4)) idat = 1;
        if (!memcmp(b + off + 4, "IEND", 4)) { iend = 1; break; }
        off += 12 + (size_t)l;
    }
    if (!idat || !iend) return "no IDAT/IEND";
    return NULL;
}

int droidicon_budget_take(DroidBudget *b, double now, size_t bytes) {
    if (!b) return -1;
    if (b->count == 0 || now - b->start >= DROIDICON_WINDOW_MS || now < b->start) { b->start = now; b->count = 0; b->bytes = 0; }
    if (b->count + 1 > DROIDICON_COUNT_CAP || bytes > DROIDICON_BYTES_CAP - b->bytes) return -1;
    b->count++;
    b->bytes += bytes;
    return 0;
}

uint64_t droidicon_hash(const unsigned char *b, size_t n) {
    uint64_t h = 1469598103934665603ull;
    for (size_t i = 0; i < n; i++) { h ^= b[i]; h *= 1099511628211ull; }
    return h;
}
