/* dndgate.c — who may drop files on LordOS (wl.c): a Linux app's drag of text/uri-list released over LordOS
 * is copied by Files, so it must name files the app could reach itself. A Flatpak app (its root holds
 * .flatpak-info), or any process in another root or mount, pid or user namespace, sees only part of the
 * person's files, so its drags never hand files to LordOS (nor do an
 * isolated LordOS app's, which wl.c checks through the broker). And a drop is taken only by what the UI runs
 * for the release that made it (DropGate): nothing later can claim a drop left pending. Nor do those drags hand
 * files to a web app: lord-web opens a drop's files itself for the page, so wl.c leaves their file lists out of the
 * offer (dndg_file_mime) and the drop arrives as text. Tests:
 * tests/dndgate_test.c. */
#include "dndgate.h"

#include <fcntl.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

int dndg_root_sandboxed(int rootfd) {
    struct stat st;
    if (rootfd < 0) return 1;
    return fstatat(rootfd, ".flatpak-info", &st, AT_SYMLINK_NOFOLLOW) == 0;
}

/* 1 if the process's namespace link (ns/mnt, ns/pid, ns/user) is the same one as ours */
static int same_ns(int procfd, const char *ns) {
    char a[16], b[32];
    struct stat sa, sb;
    snprintf(a, sizeof a, "ns/%s", ns);
    snprintf(b, sizeof b, "/proc/self/ns/%s", ns);
    return fstatat(procfd, a, &sa, 0) == 0 && stat(b, &sb) == 0 && sa.st_dev == sb.st_dev && sa.st_ino == sb.st_ino;
}

int dndg_proc_sandboxed(int procfd) {
    if (procfd < 0) return 1;
    /* the magic link opens the process's own root (ptrace read access: our own processes only) */
    int fd = openat(procfd, "root", O_PATH | O_DIRECTORY | O_CLOEXEC);
    int r = dndg_root_sandboxed(fd);
    /* fail closed: unsandboxed only on positive evidence, the same root and the same mount, pid and user
     * namespaces as lord-server (any other sandbox or container counts as one) */
    struct stat sr, sl;
    if (!r && (fstat(fd, &sr) != 0 || stat("/", &sl) != 0 || sr.st_dev != sl.st_dev || sr.st_ino != sl.st_ino)) r = 1;
    if (!r && (!same_ns(procfd, "mnt") || !same_ns(procfd, "pid") || !same_ns(procfd, "user"))) r = 1;
    if (fd >= 0) close(fd);
    return r;
}

int dndg_pid_sandboxed(int pid) {
    char path[32];
    if (pid <= 0) return 1;
    snprintf(path, sizeof path, "/proc/%d", pid);
    int procfd = open(path, O_PATH | O_DIRECTORY | O_CLOEXEC);
    int r = dndg_proc_sandboxed(procfd);
    if (procfd >= 0) close(procfd);
    return r;
}

void dndg_drop(DropGate *g) {
    g->pending = g->claimable = 1;
    g->claimed = 0;
}

int dndg_claim(DropGate *g) {
    if (!g->pending || !g->claimable || g->claimed) return 0;
    g->claimed = 1;
    return 1;
}

int dndg_release_done(DropGate *g) {
    int was = g->claimable;
    g->claimable = 0;
    return was && g->pending && !g->claimed;
}

void dndg_reset(DropGate *g) {
    g->pending = g->claimable = g->claimed = 0;
}

int dndg_file_mime(const char *mime) {
    static const char *const lists[] = { "text/uri-list", "x-special/gnome-copied-files", "application/x-kde-cutselection",
                                         "application/vnd.portal.filetransfer", "application/vnd.portal.files", NULL };
    for (int i = 0; mime && lists[i]; i++) if (!strcmp(mime, lists[i])) return 1;
    return 0;
}

/* ---- what a drag gives LordOS (QA ws231) ---- */

static const char *const text_mimes[] = { "text/plain;charset=utf-8", "UTF8_STRING", "text/plain", "text/x-moz-url",
                                          "text/uri-list", NULL };
#define DATA_PREFIX "application/octet-stream;name=\""

/* the length of the valid UTF-8 sequence at p (at most n bytes), 0 if invalid; its code point in *cp */
static size_t utf8_seq(const unsigned char *p, size_t n, uint32_t *cp) {
    if (!n) return 0;
    if (p[0] < 0x80) { *cp = p[0]; return 1; }
    size_t k = p[0] >= 0xF0 && p[0] <= 0xF4 ? 4 : p[0] >= 0xE0 ? 3 : p[0] >= 0xC2 && p[0] < 0xE0 ? 2 : 0;
    if (!k || k > n) return 0;
    uint32_t c = p[0] & (k == 2 ? 0x1F : k == 3 ? 0x0F : 0x07);
    for (size_t i = 1; i < k; i++) {
        if ((p[i] & 0xC0) != 0x80) return 0;
        c = c << 6 | (p[i] & 0x3F);
    }
    if ((k == 3 && c < 0x800) || (k == 4 && (c < 0x10000 || c > 0x10FFFF)) || (c >= 0xD800 && c <= 0xDFFF)) return 0;
    *cp = c;
    return k;
}

/* a code point a file name must not hold: the invisible and format ones (bidi controls, which turn "gpj.exe" into
 * what looks like "exe.jpg", zero widths, the soft hyphen, tags), the line and paragraph separators and the
 * noncharacters */
static int name_hidden_cp(uint32_t c) {
    return c == 0xAD || c == 0x61C || c == 0x180E || (c >= 0x200B && c <= 0x200F) || (c >= 0x2028 && c <= 0x202E) ||
           (c >= 0x2060 && c <= 0x206F) || c == 0xFEFF || (c >= 0xFFF9 && c <= 0xFFFB) || (c >= 0xFDD0 && c <= 0xFDEF) ||
           (c & 0xFFFE) == 0xFFFE || (c >= 0xE0000 && c <= 0xE007F);
}

/* 1 if the name (before its first dot) is a device name Windows reserves (CON, PRN, AUX, NUL, COM1..9, LPT1..9, any
 * case): such a file can't be copied to a USB stick or a shared folder later */
static int reserved_name(const char *n) {
    static const char *const dev[] = { "con", "prn", "aux", "nul", NULL };
    size_t l = strcspn(n, ".");
    char s[5];
    if (l < 3 || l > 4) return 0;
    for (size_t i = 0; i < l; i++) s[i] = (char)(n[i] >= 'A' && n[i] <= 'Z' ? n[i] + 32 : n[i]);
    s[l] = 0;
    if (l == 3) { for (int i = 0; dev[i]; i++) if (!strcmp(s, dev[i])) return 1; return 0; }
    return (!strncmp(s, "com", 3) || !strncmp(s, "lpt", 3)) && s[3] >= '1' && s[3] <= '9';
}

int dndg_data_name(const char *mime, char *out, size_t n) {
    size_t pl = strlen(DATA_PREFIX), o = 0;
    if (!mime || !out || n < 2 || strncmp(mime, DATA_PREFIX, pl)) return -1;
    const char *p = mime + pl;
    for (;; p++) {
        if (!*p) return -1;                 /* never closed */
        if (*p == '"') break;
        if (*p == '\\' && (p[1] == '\\' || p[1] == '"')) p++;
        if (o + 1 >= n || o >= DNDG_NAME_MAX) return -1;
        out[o++] = *p;
    }
    if (p[1]) return -1;                    /* nothing after the closing quote */
    out[o] = 0;
    /* not hidden (nor "." or ".."), no folder, no space or dot at either end ("photo.png " passes for photo.png;
     * Windows' file systems drop them) */
    if (!o || out[0] == '.' || out[0] == ' ' || out[o - 1] == '.' || out[o - 1] == ' ' || strchr(out, '/')) return -1;
    for (size_t i = 0; i < o;) {
        uint32_t c;
        size_t k = utf8_seq((const unsigned char *)out + i, o - i, &c);
        if (!k || c < 0x20 || c == 0x7F || (c >= 0x80 && c < 0xA0) || name_hidden_cp(c)) return -1;
        i += k;
    }
    return reserved_name(out) ? -1 : 0;
}

int dndg_kinds(const char *const *mimes, int n) {
    int k = 0;
    char name[DNDG_NAME_MAX + 1];
    for (int i = 0; i < n; i++) {
        if (!mimes[i]) continue;
        if (!strcmp(mimes[i], "text/uri-list")) k |= DNDG_FILES;
        if (!dndg_data_name(mimes[i], name, sizeof name)) k |= DNDG_DATA;
        for (int j = 0; text_mimes[j]; j++) if (!strcmp(mimes[i], text_mimes[j])) k |= DNDG_TEXT;
    }
    return k;
}

static const char *find_mime(const char *const *mimes, int n, const char *m) {
    for (int i = 0; i < n; i++) if (mimes[i] && !strcmp(mimes[i], m)) return mimes[i];
    return NULL;
}

int dndg_pick(const char *const *mimes, int n, int want, const char **mime) {
    const char *m;
    char name[DNDG_NAME_MAX + 1];
    *mime = NULL;
    if ((want & DNDG_FILES) && (m = find_mime(mimes, n, "text/uri-list"))) { *mime = m; return DNDG_FILES; }
    if (want & DNDG_DATA)
        for (int i = 0; i < n; i++) if (mimes[i] && !dndg_data_name(mimes[i], name, sizeof name)) { *mime = mimes[i]; return DNDG_DATA; }
    if (want & DNDG_TEXT)
        for (int j = 0; text_mimes[j]; j++) if ((m = find_mime(mimes, n, text_mimes[j]))) { *mime = m; return DNDG_TEXT; }
    return 0;
}

/* appends code point c as UTF-8 if LordOS keeps it (tab, newline, no other control character) */
static void put_cp(char *out, size_t *o, uint32_t c) {
    if ((c < 0x20 && c != '\t' && c != '\n') || c == 0x7F || (c >= 0x80 && c < 0xA0)) return;
    if (c < 0x80) out[(*o)++] = (char)c;
    else if (c < 0x800) { out[(*o)++] = (char)(0xC0 | c >> 6); out[(*o)++] = (char)(0x80 | (c & 0x3F)); }
    else if (c < 0x10000) { out[(*o)++] = (char)(0xE0 | c >> 12); out[(*o)++] = (char)(0x80 | (c >> 6 & 0x3F)); out[(*o)++] = (char)(0x80 | (c & 0x3F)); }
    else { out[(*o)++] = (char)(0xF0 | c >> 18); out[(*o)++] = (char)(0x80 | (c >> 12 & 0x3F)); out[(*o)++] = (char)(0x80 | (c >> 6 & 0x3F)); out[(*o)++] = (char)(0x80 | (c & 0x3F)); }
}

char *dndg_text(const char *mime, const char *buf, size_t len, size_t *outlen) {
    if (outlen) *outlen = 0;
    if (!mime || !buf || len > DNDG_TEXT_MAX) return NULL;
    int moz = !strcmp(mime, "text/x-moz-url"), uris = !strcmp(mime, "text/uri-list");
    int known = moz || uris;
    for (int j = 0; !known && text_mimes[j]; j++) known = !strcmp(mime, text_mimes[j]);
    if (!known) return NULL;
    char *out = malloc(len * 3 / 2 + 8);    /* UTF-16 → UTF-8 is at most 3 bytes for 2 */
    if (!out) return NULL;
    size_t o = 0;
    const unsigned char *p = (const unsigned char *)buf;
    if (moz) {                              /* UTF-16 (little endian, as Chromium and Firefox write it): the first line */
        size_t i = 0;
        if (len >= 2 && p[0] == 0xFF && p[1] == 0xFE) i = 2;
        for (; i + 1 < len; i += 2) {
            uint32_t c = p[i] | (uint32_t)p[i + 1] << 8;
            if (c >= 0xD800 && c < 0xDC00 && i + 3 < len) {
                uint32_t d = p[i + 2] | (uint32_t)p[i + 3] << 8;
                if (d >= 0xDC00 && d < 0xE000) { c = 0x10000 + ((c - 0xD800) << 10) + (d - 0xDC00); i += 2; }
                else continue;
            } else if (c >= 0xD800 && c < 0xE000) continue;
            if (c == '\n' || c == '\r' || !c) break;
            put_cp(out, &o, c);
        }
    } else {
        int line_start = 1, skip = 0;
        for (size_t i = 0; i < len;) {
            uint32_t c;
            size_t k = utf8_seq(p + i, len - i, &c);
            if (!k) { i++; continue; }      /* not UTF-8: left out */
            i += k;
            if (c == '\r' && i < len && p[i] == '\n') continue;     /* CR LF → LF */
            if (c == '\r') c = '\n';
            if (uris) {                     /* text/uri-list: its URIs, one a line; '#' lines are comments */
                if (line_start) { skip = c == '#'; if (c == '\n') continue; }
                line_start = c == '\n';
                if (skip) continue;
            }
            put_cp(out, &o, c);
        }
        if (uris) while (o && out[o - 1] == '\n') o--;
    }
    if (!o) { free(out); return NULL; }
    out[o] = 0;
    if (outlen) *outlen = o;
    return out;
}
