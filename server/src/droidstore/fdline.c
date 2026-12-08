/* fdline.c — the shape checks and fdline_parse of the F-Droid line index: the trusted side, linked into lord-server and
 * the admin helper without the parser. Split out of LordOS-bridge store/fdroid/fdindex.c (d37c4d9) unchanged but for
 * the shared helpers being exported (fd_url_ok, fd_dec_ok, fd_abi_known, fd_category_ok, fd_lineage_ok); keep the two in
 * step. */
#include "fdindex.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* ---- shapes (both sides) ---- */

int fd_package_ok(const char *s) {
    size_t n = strlen(s);
    int dots = 0, seg_start = 1;
    if (!n || n > 255) return 0;
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (c == '.') {
            if (seg_start) return 0;
            dots++;
            seg_start = 1;
            continue;
        }
        int alpha = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        int digit = c >= '0' && c <= '9';
        if (seg_start ? !alpha : !(alpha || digit || c == '_')) return 0;
        seg_start = 0;
    }
    return dots >= 1 && !seg_start;
}

int fd_hex64_ok(const char *s) {
    if (strlen(s) != 64) return 0;
    for (int i = 0; i < 64; i++) if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return 0;
    return 1;
}

/* valid UTF-8, no control characters (a line break only when allowed), no bidirectional overrides or isolates */
int fd_utf8_text_ok(const char *s, int allow_newline) {
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        unsigned c = *p;
        if (c < 0x80) {
            if ((c < 0x20 && !(allow_newline && c == '\n')) || c == 0x7f) return 0;
            p++;
            continue;
        }
        int n;
        unsigned cp, min;
        if ((c & 0xe0) == 0xc0) { n = 2; cp = c & 0x1f; min = 0x80; }
        else if ((c & 0xf0) == 0xe0) { n = 3; cp = c & 0x0f; min = 0x800; }
        else if ((c & 0xf8) == 0xf0) { n = 4; cp = c & 0x07; min = 0x10000; }
        else return 0;
        for (int i = 1; i < n; i++) {
            if ((p[i] & 0xc0) != 0x80) return 0;
            cp = cp << 6 | (p[i] & 0x3f);
        }
        if (cp < min || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) return 0;
        if ((cp >= 0x80 && cp < 0xa0) || (cp >= 0x202a && cp <= 0x202e) || (cp >= 0x2066 && cp <= 0x2069)) return 0;
        p += n;
    }
    return 1;
}

/* "/" then path segments of printable characters, without "#", "?", "\", "..", "//" or a trailing "/" */
int fd_path_ok(const char *s) {
    size_t n = strlen(s);
    if (n < 2 || n > FD_PATH_MAX || s[0] != '/' || s[n - 1] == '/') return 0;
    if (strstr(s, "..") || strstr(s, "//") || strpbrk(s, "#?\\\"<>`{}|^\t\n\r")) return 0;
    return fd_utf8_text_ok(s, 0);
}

int fd_url_ok(const char *s) {
    size_t n = strlen(s);
    if (!n) return 1;
    if (n > FD_URL_MAX || (strncmp(s, "https://", 8) && strncmp(s, "http://", 7))) return 0;
    for (size_t i = 0; i < n; i++) if ((unsigned char)s[i] <= 0x20 || (unsigned char)s[i] >= 0x7f || s[i] == '"' || s[i] == '\\') return 0;
    return 1;
}

int fd_dec_ok(const char *s, int maxlen) {
    int n = (int)strlen(s);
    if (!n || n > maxlen || (n > 1 && s[0] == '0')) return 0;
    for (int i = 0; i < n; i++) if (s[i] < '0' || s[i] > '9') return 0;
    return 1;
}

static const char *const ABIS[] = { "arm64-v8a", "armeabi-v7a", "armeabi", "x86_64", "x86", "riscv64", "mips", "mips64", "other" };
int fd_abi_known(const char *s, size_t n) {
    for (size_t i = 0; i < sizeof ABIS / sizeof *ABIS; i++) if (strlen(ABIS[i]) == n && !memcmp(ABIS[i], s, n)) return 1;
    return 0;
}

/* ---- text ---- */

int fd_category_ok(const char *s) {
    size_t n = strlen(s);
    return n && n <= 64 && !strchr(s, ',') && fd_utf8_text_ok(s, 0);
}

/* ---- the trusted side ---- */

static int text_field(const char *s, size_t max) { return strlen(s) <= max && fd_utf8_text_ok(s, 0); }
static int list_ok(const char *s, int abis) {
    if (!*s) return 1;
    if (strlen(s) > FD_LIST_MAX) return 0;
    char tmp[FD_LIST_MAX + 1];
    snprintf(tmp, sizeof tmp, "%s", s);
    char *save = NULL;
    for (char *t = strtok_r(tmp, ",", &save); t; t = strtok_r(NULL, ",", &save)) {
        if (abis ? !fd_abi_known(t, strlen(t)) : !fd_category_ok(t)) return 0;
    }
    return s[strlen(s) - 1] != ',' && s[0] != ',' && !strstr(s, ",,");
}
static int perms_ok(const char *s) {
    if (strlen(s) > FD_LIST_MAX) return 0;
    for (; *s; s++) if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == '.' || *s == '_' || *s == ',')) return 0;
    return 1;
}
/* a P line's lineage: empty, or 1 to FD_LINEAGE_MAX sha256s (64 lowercase hex) joined by ',', none twice and none the
 * signer's */
int fd_lineage_ok(const char *s, const char *signer) {
    size_t n = strlen(s);
    if (!n) return 1;
    if (n % 65 != 64 || n > FD_LINEAGE_MAX * 65 - 1) return 0;
    for (size_t i = 0; i < n; i += 65) {
        char h[65];
        memcpy(h, s + i, 64);
        h[64] = 0;
        if (!fd_hex64_ok(h) || (i + 64 < n && s[i + 64] != ',') || !strncmp(s + i, signer, 64)) return 0;
        for (size_t j = 0; j < i; j += 65) if (!strncmp(s + i, s + j, 64)) return 0;
    }
    return 1;
}
static int opt_path(const char *s) { return !*s || fd_path_ok(s); }
static int opt_hex(const char *s) { return !*s || fd_hex64_ok(s); }

int fdline_parse(const char *line, size_t n, FdLine *l) {
    if (n < 2 || n > FD_LINE_MAX || memchr(line, 0, n) || memchr(line, '\n', n)) return -1;
    memcpy(l->buf, line, n);
    l->buf[n] = 0;
    l->type = l->buf[0];
    if (l->buf[1] != '\t') return -1;
    l->n = 0;
    char *p = l->buf + 2;
    for (;;) {
        if (l->n >= FD_FIELDS_MAX) return -1;
        l->f[l->n++] = p;
        char *t = strchr(p, '\t');
        if (!t) break;
        *t = 0;
        p = t + 1;
    }
    char **f = l->f;
    switch (l->type) {
    case 'R':
        return l->n == 6 && text_field(f[0], FD_NAME_MAX) && fd_dec_ok(f[1], 15) && fd_dec_ok(f[2], 7) && opt_path(f[3]) &&
               opt_hex(f[4]) && fd_dec_ok(f[5], 11) ? 0 : -1;
    case 'N':
        return l->n == 5 && fd_hex64_ok(f[0]) && fd_dec_ok(f[1], 15) && fd_dec_ok(f[2], 7) && fd_hex64_ok(f[3]) && fd_dec_ok(f[4], 10) ? 0 : -1;
    case 'E':
        return l->n == 5 && fd_hex64_ok(f[0]) && fd_dec_ok(f[1], 15) && fd_hex64_ok(f[2]) && fd_dec_ok(f[3], 7) && fd_dec_ok(f[4], 7) ? 0 : -1;
    case 'C':
        return l->n == 2 && fd_category_ok(f[0]) && *f[1] && text_field(f[1], FD_NAME_MAX) ? 0 : -1;
    case 'A':
        return l->n == 13 && fd_package_ok(f[0]) && *f[1] && text_field(f[1], FD_NAME_MAX) && text_field(f[2], FD_SUMMARY_MAX) &&
               opt_path(f[3]) && opt_hex(f[4]) && fd_dec_ok(f[5], 11) && list_ok(f[6], 0) && text_field(f[7], 64) &&
               text_field(f[8], FD_TEXT_MAX) && fd_dec_ok(f[9], 15) && fd_dec_ok(f[10], 15) && fd_url_ok(f[11]) && fd_url_ok(f[12]) ? 0 : -1;
    case 'D': {
        if (l->n != 2 || !fd_package_ok(f[0])) return -1;
        char *s = f[1], *d = f[1];
        while (*s) {
            if (*s == '\\') {
                if (s[1] == 'n') *d++ = '\n';
                else if (s[1] == '\\') *d++ = '\\';
                else return -1;
                s += 2;
            } else {
                *d++ = *s++;
            }
        }
        *d = 0;
        return *f[1] && strlen(f[1]) <= FD_DESC_MAX && !strstr(f[1], "\n\n\n") && fd_utf8_text_ok(f[1], 1) ? 0 : -1;
    }
    case 'S':
        return l->n == 5 && fd_package_ok(f[0]) && fd_dec_ok(f[1], 2) && fd_path_ok(f[2]) && fd_hex64_ok(f[3]) && fd_dec_ok(f[4], 11) ? 0 : -1;
    case 'P':                            /* --apk: package, versionCode (up to 2^63-1), signer, minSdk or -1, lineage */
        return l->n == 5 && fd_package_ok(f[0]) && fd_dec_ok(f[1], 19) &&
               (strlen(f[1]) < 19 || strcmp(f[1], "9223372036854775807") <= 0) && fd_hex64_ok(f[2]) &&
               (!strcmp(f[3], "-1") || fd_dec_ok(f[3], 3)) && fd_lineage_ok(f[4], f[2]) ? 0 : -1;
    case 'V':
        return l->n == 14 && fd_package_ok(f[0]) && fd_dec_ok(f[1], 10) && text_field(f[2], 64) && fd_dec_ok(f[3], 3) && fd_dec_ok(f[4], 3) &&
               list_ok(f[5], 1) && fd_path_ok(f[6]) && fd_hex64_ok(f[7]) && fd_dec_ok(f[8], 11) && fd_dec_ok(f[9], 15) &&
               (!*f[10] || list_ok(f[10], 0)) && (!strcmp(f[11], "0") || !strcmp(f[11], "1")) && opt_hex(f[12]) &&
               perms_ok(f[13]) ? 0 : -1;
    }
    return -1;
}
