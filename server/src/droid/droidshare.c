/* droidshare.c — files from LordOS to an Android app: the checks, the copy, the clean-up and the verb (droidshare.h).
 * Tests: tests/droidshare_test.c (built with -DDROIDSHARE_TEST: no fsasync, the program need not be root's). */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "droidshare.h"
#include "../fsops.h"
#include "../sec/json.h"
#ifndef DROIDSHARE_TEST
#include "../fsasync.h"
#endif

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static const char *const why_words[DSH_E_COUNT_ALL] = {
    "ok", "agent", "source", "none", "count", "folder", "place", "size", "space", "changed", "app", "off", "cant", "busy", "failed",
    "firstboot", "unshared",
};
const char *dsh_why_word(int why) { return why >= 0 && why < DSH_E_COUNT_ALL ? why_words[why] : "failed"; }

/* ---- pure checks ---- */

/* Android's package names: at least two dot-separated parts, each a letter then letters, digits or '_' */
int dsh_pkg_ok(const char *s) {
    if (!s) return 0;
    size_t n = strlen(s);
    if (n < 3 || n > DSH_PKG_MAX) return 0;
    int parts = 0, start = 1;
    for (const char *p = s; *p; p++) {
        char c = *p;
        if (c == '.') { if (start) return 0; start = 1; continue; }
        int letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        int digit = c >= '0' && c <= '9';
        if (start) { if (!letter) return 0; parts++; start = 0; }
        else if (!letter && !digit && c != '_') return 0;
    }
    return !start && parts >= 2;
}

int dsh_id_ok(const char *s) {
    if (!s) return 0;
    for (int i = 0; i < DSH_ID_LEN; i++) if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return 0;
    return s[DSH_ID_LEN] == 0;
}

int dsh_id_new(char out[DSH_ID_LEN + 1]) {
    unsigned char r[DSH_ID_LEN / 2];
    size_t got = 0;
    while (got < sizeof r) {
        ssize_t k = getrandom(r + got, sizeof r - got, 0);
        if (k < 0) { if (errno == EINTR) continue; out[0] = 0; return -1; }
        got += (size_t)k;
    }
    static const char hex[] = "0123456789abcdef";
    for (size_t i = 0; i < sizeof r; i++) { out[2 * i] = hex[r[i] >> 4]; out[2 * i + 1] = hex[r[i] & 15]; }
    out[DSH_ID_LEN] = 0;
    return 0;
}

static int mime_char(char c, int first) {
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) return 1;
    return !first && strchr("!#$&^_.+-", c) && c;
}
int dsh_mime_ok(const char *s) {
    if (!s) return 0;
    const char *slash = strchr(s, '/');
    if (!slash) return 0;
    size_t a = (size_t)(slash - s), b = strlen(slash + 1);
    if (a < 1 || a > 127 || b < 1 || b > 127) return 0;
    for (size_t i = 0; i < a; i++) if (!mime_char(s[i], i == 0)) return 0;
    for (size_t i = 0; i < b; i++) if (!mime_char(slash[1 + i], i == 0)) return 0;
    return 1;
}

int dsh_engine_android(const char *engine) { return engine && !strcmp(engine, DSH_ENGINE); }

int dsh_app_pkg(const char *app_id, char *pkg, size_t n) {
    size_t pl = strlen(DSH_APP_PREFIX);
    if (!app_id || strncmp(app_id, DSH_APP_PREFIX, pl) || !dsh_pkg_ok(app_id + pl) || strlen(app_id + pl) >= n) return -1;
    snprintf(pkg, n, "%s", app_id + pl);
    return 0;
}

/* the length of the UTF-8 character at s (at most left bytes), 0 if it is not a valid one (overlong, surrogate, > U+10FFFF) */
static size_t utf8_len(const unsigned char *s, size_t left) {
    unsigned c = s[0];
    if (c < 0x80) return 1;
    size_t len = (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
    if (!len || len > left) return 0;
    for (size_t k = 1; k < len; k++) if ((s[k] >> 6) != 2) return 0;
    unsigned cp = len == 2 ? (c & 0x1f) : len == 3 ? (c & 0x0f) : (c & 0x07);
    for (size_t k = 1; k < len; k++) cp = (cp << 6) | (s[k] & 0x3f);
    if ((len == 2 && cp < 0x80) || (len == 3 && cp < 0x800) || (len == 4 && (cp < 0x10000 || cp > 0x10ffff))) return 0;
    if (cp >= 0xd800 && cp <= 0xdfff) return 0;
    if (cp >= 0x80 && cp < 0xa0) return 0;              /* C1 controls */
    /* bidi overrides and isolates: a name must not read backwards in a list (…gpj.exe) */
    if ((cp >= 0x202a && cp <= 0x202e) || (cp >= 0x2066 && cp <= 0x2069)) return 0;
    return len;
}

/* cut s (len bytes) to at most max bytes on a character boundary */
static size_t cut_utf8(const char *s, size_t len, size_t max) {
    if (len <= max) return len;
    size_t i = max;
    while (i > 0 && (((unsigned char)s[i]) >> 6) == 2) i--;
    return i;
}

size_t dsh_clean_name(const char *in, char *out, size_t n) {
    char tmp[4 * DSH_NAME_MAX + 8];
    size_t o = 0, inlen = in ? strlen(in) : 0;
    for (size_t i = 0; i < inlen && o + 4 < sizeof tmp;) {
        const unsigned char *u = (const unsigned char *)in + i;
        size_t l = utf8_len(u, inlen - i);
        if (!l) { i++; continue; }                          /* a broken sequence: dropped */
        if (l == 1 && (u[0] < 0x20 || u[0] == 0x7f || u[0] == '/' || u[0] == '\\')) { i++; continue; }
        if (o == 0 && l == 1 && (u[0] == '.' || u[0] == ' ')) { i++; continue; }   /* no hidden name, no leading blank */
        memcpy(tmp + o, u, l);
        o += l;
        i += l;
    }
    while (o > 0 && (tmp[o - 1] == ' ' || tmp[o - 1] == '.')) o--;    /* nor a trailing dot or blank */
    if (!o) { memcpy(tmp, "file", 4); o = 4; }
    size_t max = n ? n - 1 : 0;
    if (max > DSH_NAME_MAX) max = DSH_NAME_MAX;
    size_t keep = o;
    if (o > max) {
        /* keep a short extension: "very long name….jpg" */
        const char *dot = memrchr(tmp, '.', o);
        size_t ext = dot ? o - (size_t)(dot - tmp) : 0;
        if (ext > 1 && ext <= 16 && ext < max) {
            size_t head = cut_utf8(tmp, (size_t)(dot - tmp), max - ext);
            memmove(tmp + head, dot, ext);
            keep = head + ext;
        } else keep = cut_utf8(tmp, o, max);
    }
    if (!n) return 0;
    memcpy(out, tmp, keep);
    out[keep] = 0;
    if (!keep || out[0] == '.') {                         /* only an extension was left after the cut */
        snprintf(out, n, "file");
        keep = strlen(out);
    }
    return keep;
}

size_t dsh_numbered(const char *name, int k, char *out, size_t n) {
    char suf[16];
    int sl = snprintf(suf, sizeof suf, " (%d)", k);
    size_t len = strlen(name), max = n ? n - 1 : 0;
    if (max > DSH_NAME_MAX) max = DSH_NAME_MAX;
    const char *dot = strrchr(name, '.');
    size_t ext = dot && dot != name ? len - (size_t)(dot - name) : 0;
    if (ext > 16) ext = 0;
    size_t stem = len - ext;
    if (stem + (size_t)sl + ext > max) stem = cut_utf8(name, stem, max > (size_t)sl + ext ? max - (size_t)sl - ext : 0);
    if (!n) return 0;
    int w = snprintf(out, n, "%.*s%s%s", (int)stem, name, suf, ext ? name + len - ext : "");
    return w < 0 ? 0 : (size_t)w >= n ? n - 1 : (size_t)w;
}

static const char *ext_of(const char *name) {
    const char *d = name ? strrchr(name, '.') : NULL;
    return d && d != name && d[1] ? d + 1 : "";
}
static const struct { const char *ext, *mime; } EXT_MIME[] = {
    { "png", "image/png" }, { "jpg", "image/jpeg" }, { "jpeg", "image/jpeg" }, { "gif", "image/gif" }, { "webp", "image/webp" },
    { "bmp", "image/bmp" }, { "svg", "image/svg+xml" }, { "heic", "image/heic" }, { "avif", "image/avif" }, { "tif", "image/tiff" },
    { "tiff", "image/tiff" }, { "ico", "image/x-icon" },
    { "txt", "text/plain" }, { "md", "text/markdown" }, { "csv", "text/csv" }, { "html", "text/html" }, { "htm", "text/html" },
    { "vcf", "text/x-vcard" }, { "ics", "text/calendar" }, { "json", "application/json" }, { "xml", "text/xml" },
    { "pdf", "application/pdf" }, { "zip", "application/zip" }, { "apk", "application/vnd.android.package-archive" },
    { "epub", "application/epub+zip" }, { "odt", "application/vnd.oasis.opendocument.text" },
    { "ods", "application/vnd.oasis.opendocument.spreadsheet" }, { "odp", "application/vnd.oasis.opendocument.presentation" },
    { "docx", "application/vnd.openxmlformats-officedocument.wordprocessingml.document" },
    { "xlsx", "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet" },
    { "pptx", "application/vnd.openxmlformats-officedocument.presentationml.presentation" },
    { "doc", "application/msword" }, { "xls", "application/vnd.ms-excel" }, { "ppt", "application/vnd.ms-powerpoint" },
    { "rtf", "application/rtf" }, { "gz", "application/gzip" }, { "7z", "application/x-7z-compressed" }, { "rar", "application/vnd.rar" },
    { "mp3", "audio/mpeg" }, { "ogg", "audio/ogg" }, { "oga", "audio/ogg" }, { "opus", "audio/ogg" }, { "flac", "audio/flac" },
    { "wav", "audio/x-wav" }, { "m4a", "audio/mp4" }, { "aac", "audio/aac" },
    { "mp4", "video/mp4" }, { "m4v", "video/mp4" }, { "mkv", "video/x-matroska" }, { "webm", "video/webm" }, { "mov", "video/quicktime" },
    { "avi", "video/x-msvideo" }, { "3gp", "video/3gpp" }, { "ogv", "video/ogg" },
};
static const char *by_ext(const char *name) {
    const char *e = ext_of(name);
    for (size_t i = 0; i < sizeof EXT_MIME / sizeof *EXT_MIME; i++) if (!strcasecmp(e, EXT_MIME[i].ext)) return EXT_MIME[i].mime;
    return NULL;
}
static int has(const unsigned char *h, size_t n, size_t at, const char *magic, size_t ml) {
    return n >= at + ml && !memcmp(h + at, magic, ml);
}
/* text: valid UTF-8 with no control characters but tab, newline, carriage return and form feed */
static int texty(const unsigned char *h, size_t n) {
    if (!n) return 0;
    for (size_t i = 0; i < n;) {
        if (h[i] < 0x80) {
            if (h[i] < 0x20 && h[i] != '\t' && h[i] != '\n' && h[i] != '\r' && h[i] != '\f') return 0;
            if (h[i] == 0x7f) return 0;
            i++;
            continue;
        }
        size_t l = utf8_len(h + i, n - i);
        if (!l) return n - i < 4;                         /* a character cut by the end of what was read is fine */
        i += l;
    }
    return 1;
}
const char *dsh_sniff(const unsigned char *h, size_t n, const char *name) {
    const char *ext = by_ext(name);
    if (has(h, n, 0, "\x89PNG\r\n\x1a\n", 8)) return "image/png";
    if (has(h, n, 0, "\xff\xd8\xff", 3)) return "image/jpeg";
    if (has(h, n, 0, "GIF87a", 6) || has(h, n, 0, "GIF89a", 6)) return "image/gif";
    if (has(h, n, 0, "RIFF", 4) && has(h, n, 8, "WEBP", 4)) return "image/webp";
    if (has(h, n, 0, "RIFF", 4) && has(h, n, 8, "WAVE", 4)) return "audio/x-wav";
    if (has(h, n, 0, "RIFF", 4) && has(h, n, 8, "AVI ", 4)) return "video/x-msvideo";
    if (has(h, n, 0, "BM", 2) && n >= 26 && ext && !strcmp(ext, "image/bmp")) return "image/bmp";
    if (has(h, n, 0, "II*\0", 4) || has(h, n, 0, "MM\0*", 4)) return "image/tiff";
    if (has(h, n, 0, "%PDF-", 5)) return "application/pdf";
    if (has(h, n, 0, "PK\x03\x04", 4)) {
        /* a zip: the formats built on it say so by their name (docx, odt, epub, apk), else a plain zip */
        if (ext && (strstr(ext, "officedocument") || strstr(ext, "opendocument") || !strcmp(ext, "application/epub+zip") ||
                    !strcmp(ext, "application/vnd.android.package-archive")))
            return ext;
        return "application/zip";
    }
    if (has(h, n, 0, "\x1f\x8b", 2)) return "application/gzip";
    if (has(h, n, 0, "7z\xbc\xaf\x27\x1c", 6)) return "application/x-7z-compressed";
    if (has(h, n, 0, "Rar!\x1a\x07", 6)) return "application/vnd.rar";
    if (has(h, n, 4, "ftyp", 4)) {
        if (has(h, n, 8, "heic", 4) || has(h, n, 8, "heix", 4) || has(h, n, 8, "mif1", 4)) return "image/heic";
        if (has(h, n, 8, "avif", 4)) return "image/avif";
        if (has(h, n, 8, "qt  ", 4)) return "video/quicktime";
        if (has(h, n, 8, "M4A ", 4)) return "audio/mp4";
        if (has(h, n, 8, "3gp", 3)) return "video/3gpp";
        return "video/mp4";
    }
    if (has(h, n, 0, "\x1a\x45\xdf\xa3", 4)) return ext && !strcmp(ext, "video/webm") ? "video/webm" : "video/x-matroska";
    if (has(h, n, 0, "OggS", 4)) return ext && !strcmp(ext, "video/ogg") ? "video/ogg" : "audio/ogg";
    if (has(h, n, 0, "fLaC", 4)) return "audio/flac";
    if (has(h, n, 0, "ID3", 3) || (n >= 2 && h[0] == 0xff && (h[1] & 0xe0) == 0xe0 && ext && !strcmp(ext, "audio/mpeg"))) return "audio/mpeg";
    if (texty(h, n)) {
        /* text: its name says which kind (csv, html, svg, vcard…), never a binary type for text */
        if (ext && (!strncmp(ext, "text/", 5) || !strcmp(ext, "application/json") || !strcmp(ext, "image/svg+xml"))) return ext;
        return "text/plain";
    }
    /* nothing recognised in its content: its name only when that names a binary type the sniff can't tell */
    if (ext && strncmp(ext, "text/", 5) && strcmp(ext, "application/json") && strcmp(ext, "image/svg+xml")) return ext;
    return "application/octet-stream";
}

int dsh_drop_gate(int person, int agent, int contained, int npaths) {
    if (!person || agent) return DSH_E_AGENT;
    if (contained) return DSH_E_SOURCE;
    if (npaths <= 0) return DSH_E_NONE;
    if (npaths > DSH_MAX_FILES) return DSH_E_COUNT;
    return DSH_OK;
}

int dsh_limits(const uint64_t *sizes, int n, uint64_t free_bytes) {
    if (n <= 0) return DSH_E_NONE;
    if (n > DSH_MAX_FILES) return DSH_E_COUNT;
    uint64_t total = 0;
    for (int i = 0; i < n; i++) {
        if (sizes[i] > DSH_MAX_FILE) return DSH_E_SIZE;
        total += sizes[i];
    }
    if (total > DSH_MAX_DROP) return DSH_E_SIZE;
    if (free_bytes / 2 < total) return DSH_E_SPACE;
    return DSH_OK;
}

int dsh_parse_targets(const char *txt, size_t len, int (*installed)(const char *pkg, void *ud), void *ud, char *out, size_t n) {
    static const char head[] = "lordos-share-targets 1\n";
    if (!txt || len < sizeof head - 1 || memcmp(txt, head, sizeof head - 1)) return -1;
    size_t o = 0;
    int count = 0;
    if (n) out[0] = 0;
    for (size_t i = sizeof head - 1; i < len && count < DSH_TARGETS_MAX;) {
        const char *nl = memchr(txt + i, '\n', len - i);
        size_t l = nl ? (size_t)(nl - (txt + i)) : len - i;
        char pkg[DSH_PKG_MAX + 1];
        if (l > 0 && l <= DSH_PKG_MAX) {
            memcpy(pkg, txt + i, l);
            pkg[l] = 0;
            int seen = 0;
            for (size_t k = 0; k < o; k += strlen(out + k) + 1) if (!strcmp(out + k, pkg)) seen = 1;
            if (!seen && dsh_pkg_ok(pkg) && (!installed || installed(pkg, ud)) && o + l + 1 < n) {
                memcpy(out + o, pkg, l + 1);
                o += l + 1;
                count++;
            }
        }
        i += l + 1;
    }
    return count;
}

/* ---- the folder ---- */

static char home_dir[PATH_MAX];
static char prog_path[PATH_MAX] = DSH_PROG;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;

/* the drops lord-server made this session: when, and whether a worker is copying it */
#define DROPS_MAX 64
static struct Drop { char id[DSH_ID_LEN + 1]; char pkg[DSH_PKG_MAX + 1]; time_t at; int busy; char *paths; int n; int targets; } drops[DROPS_MAX];

static void (*shared_reader)(char *out, size_t n);
void droidshare_set_shared_reader(void (*fn)(char *out, size_t n)) { shared_reader = fn; }

int dsh_shared_why(const char *shared) {
    if (!shared || !shared[0] || !strcmp(shared, "on") || !strcmp(shared, "on readonly")) return DSH_OK;
    return !strcmp(shared, "off firstboot") ? DSH_E_FIRSTBOOT : DSH_E_UNSHARED;
}

void droidshare_init(const char *home, const char *prog) {
    snprintf(home_dir, sizeof home_dir, "%s", home ? home : "");
    if (prog) snprintf(prog_path, sizeof prog_path, "%s", prog);
}

int droidshare_installed(const char *pkg, void *ud) {
    (void)ud;
    if (!dsh_pkg_ok(pkg) || !home_dir[0]) return 0;
    char p[PATH_MAX];
    if (snprintf(p, sizeof p, "%s/.local/share/applications/" DSH_APP_PREFIX "%s.desktop", home_dir, pkg) >= (int)sizeof p) return 0;
    struct stat st;
    return !lstat(p, &st) && S_ISREG(st.st_mode);
}

/* ~/Android/From LordOS, opened without following a link anywhere below the home (made if create); -1 if it isn't there,
 * is a link or isn't the person's */
static int open_level(int at, const char *name, int create) {
    int fd = openat(at, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0 && errno == ENOENT && create) {
        if (mkdirat(at, name, 0700) && errno != EEXIST) return -1;
        fd = openat(at, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    }
    struct stat st;
    if (fd >= 0 && (fstat(fd, &st) || !S_ISDIR(st.st_mode) || st.st_uid != geteuid())) { close(fd); fd = -1; }
    return fd;
}
static int open_drops(int create) {
    if (home_dir[0] != '/') return -1;
    int h = open(home_dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (h < 0) return -1;
    int a = open_level(h, DSH_DIR1, create);
    close(h);
    if (a < 0) return -1;
    int f = open_level(a, DSH_DIR2, create);
    close(a);
    return f;
}

/* removes everything in dirfd (depth-bounded, same device, links unlinked and never followed) */
static int empty_dir(int dirfd, uint64_t dev, int depth) {
    DIR *d = fdopendir(dirfd);
    if (!d) { close(dirfd); return -1; }
    int bad = 0, guard = 0;
    struct dirent *e;
    while ((e = readdir(d)) && guard++ < 100000) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        struct stat st;
        if (fstatat(dirfd, e->d_name, &st, AT_SYMLINK_NOFOLLOW)) { bad = 1; continue; }
        if (S_ISDIR(st.st_mode)) {
            if ((uint64_t)st.st_dev != dev || depth >= 8) { bad = 1; continue; }   /* a mount inside, or too deep: left */
            int sub = openat(dirfd, e->d_name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
            if (sub < 0 || empty_dir(sub, dev, depth + 1) || unlinkat(dirfd, e->d_name, AT_REMOVEDIR)) bad = 1;
        } else if (unlinkat(dirfd, e->d_name, 0)) bad = 1;
    }
    closedir(d);
    return bad ? -1 : 0;
}
int dsh_remove_drop(int dirfd, const char *id, uint64_t dev) {
    if (!dsh_id_ok(id)) return -1;
    struct stat st;
    if (fstatat(dirfd, id, &st, AT_SYMLINK_NOFOLLOW)) return errno == ENOENT ? 0 : -1;
    if (!S_ISDIR(st.st_mode)) return unlinkat(dirfd, id, 0);        /* something planted under a drop's name */
    if ((uint64_t)st.st_dev != dev) return -1;
    int fd = openat(dirfd, id, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return -1;
    empty_dir(fd, dev, 0);
    return unlinkat(dirfd, id, AT_REMOVEDIR) ? -1 : 0;
}

/* a drop folder whose copies are all gone: nothing but the manifest (or nothing) left */
static int drop_read(int dirfd, const char *id) {
    int fd = openat(dirfd, id, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return 0;
    DIR *d = fdopendir(fd);
    if (!d) { close(fd); return 0; }
    int left = 0;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || !strcmp(e->d_name, DSH_MANIFEST)) continue;
        left = 1;
        break;
    }
    closedir(d);
    return !left;
}

static struct Drop *drop_find(const char *id) {
    for (int i = 0; i < DROPS_MAX; i++) if (drops[i].id[0] && !strcmp(drops[i].id, id)) return &drops[i];
    return NULL;
}
static void drop_free(struct Drop *d) {
    free(d->paths);
    memset(d, 0, sizeof *d);
}

int droidshare_sweep(int all) {
    int f = open_drops(0);
    if (f < 0) return 0;
    struct stat fst;
    if (fstat(f, &fst)) { close(f); return 0; }
    time_t now = time(NULL);
    int removed = 0;
    DIR *d = fdopendir(dup(f));
    if (!d) { close(f); return 0; }
    char ids[DROPS_MAX * 4][DSH_ID_LEN + 1];
    int nids = 0;
    struct dirent *e;
    while ((e = readdir(d)) && nids < (int)(sizeof ids / sizeof *ids)) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        if (dsh_id_ok(e->d_name)) { memcpy(ids[nids], e->d_name, DSH_ID_LEN); ids[nids++][DSH_ID_LEN] = 0; }
        else if (all) {
            /* not ours (a name no drop has): only at a full clean-up, the same way */
            struct stat st;
            if (!fstatat(f, e->d_name, &st, AT_SYMLINK_NOFOLLOW) && !S_ISDIR(st.st_mode)) unlinkat(f, e->d_name, 0);
        }
    }
    closedir(d);
    for (int i = 0; i < nids; i++) {
        pthread_mutex_lock(&mu);
        struct Drop *dr = drop_find(ids[i]);
        int busy = dr && dr->busy;
        int old = dr ? now - dr->at > DSH_TTL_S : 0;
        pthread_mutex_unlock(&mu);
        if (busy) continue;
        /* a folder with a drop-id name this session didn't make: only at a full clean-up */
        int go = all || old || (dr && drop_read(f, ids[i]));
        if (!go) continue;
        if (!dsh_remove_drop(f, ids[i], (uint64_t)fst.st_dev)) removed++;
        pthread_mutex_lock(&mu);
        if ((dr = drop_find(ids[i])) && !dr->busy) drop_free(dr);
        pthread_mutex_unlock(&mu);
    }
    close(f);
    return removed;
}

int droidshare_app_closed(const char *pkg) {
    if (!pkg || !dsh_pkg_ok(pkg)) return 0;
    int any = 0;
    pthread_mutex_lock(&mu);
    for (int i = 0; i < DROPS_MAX; i++)
        if (drops[i].id[0] && !drops[i].busy && !drops[i].targets && !strcmp(drops[i].pkg, pkg)) { drops[i].at = 0; any = 1; }
    pthread_mutex_unlock(&mu);
    return any ? droidshare_sweep(0) : 0;
}

/* ---- running the verb ---- */

static int prog_ok(const char *p) {
    struct stat st;
    if (lstat(p, &st) || !S_ISREG(st.st_mode) || (st.st_mode & 022) || !(st.st_mode & 0111)) return 0;
#ifndef DROIDSHARE_TEST
    if (st.st_uid != 0) return 0;
#endif
    return 1;
}

int dsh_run(const char *const *argv, char *out, size_t n, size_t *outlen) {
    if (outlen) *outlen = 0;
    if (!argv || !argv[0] || !prog_ok(argv[0])) return -1;
    int p[2] = { -1, -1 };
    if (out && pipe2(p, O_CLOEXEC)) return -1;
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
    if (out) posix_spawn_file_actions_adddup2(&fa, p[1], 1);
    else posix_spawn_file_actions_addopen(&fa, 1, "/dev/null", O_WRONLY, 0);
#if defined(__GLIBC__) && (__GLIBC__ > 2 || (__GLIBC__ == 2 && __GLIBC_MINOR__ >= 34))
    posix_spawn_file_actions_addclosefrom_np(&fa, 3);   /* nothing of lord-server's reaches it */
#endif
    posix_spawnattr_t at;
    posix_spawnattr_init(&at);
    sigset_t none, all;
    sigemptyset(&none);
    sigfillset(&all);
    posix_spawnattr_setsigmask(&at, &none);
    posix_spawnattr_setsigdefault(&at, &all);
    posix_spawnattr_setflags(&at, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF | POSIX_SPAWN_SETPGROUP);
    posix_spawnattr_setpgroup(&at, 0);
    /* a minimal environment: never lord-server's own (LORD_DROID_PROG would choose another program) */
    char ehome[PATH_MAX + 8], ert[PATH_MAX + 32];
    const char *rt = getenv("XDG_RUNTIME_DIR");
    snprintf(ehome, sizeof ehome, "HOME=%s", home_dir);
    snprintf(ert, sizeof ert, "XDG_RUNTIME_DIR=%s", rt && rt[0] == '/' ? rt : "/nonexistent");
    char *envp[] = { ehome, ert, "PATH=/usr/bin:/bin", "LANG=C.UTF-8", NULL };
    pid_t pid;
    int r = posix_spawn(&pid, argv[0], &fa, &at, (char *const *)argv, envp);
    posix_spawn_file_actions_destroy(&fa);
    posix_spawnattr_destroy(&at);
    if (out) close(p[1]);
    if (r) { if (out) close(p[0]); return -1; }
    struct timespec t0;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    size_t got = 0;
    int timed_out = 0;
    for (;;) {
        struct timespec t;
        clock_gettime(CLOCK_MONOTONIC, &t);
        long ms = (t.tv_sec - t0.tv_sec) * 1000 + (t.tv_nsec - t0.tv_nsec) / 1000000;
        if (ms >= DSH_VERB_MS) { timed_out = 1; break; }
        if (out) {
            struct pollfd pf = { p[0], POLLIN, 0 };
            int k = poll(&pf, 1, (int)(DSH_VERB_MS - ms) < 200 ? (int)(DSH_VERB_MS - ms) : 200);
            if (k > 0) {
                char buf[4096];
                ssize_t m = read(p[0], buf, sizeof buf);
                if (m > 0) {
                    size_t take = n && got < n - 1 ? n - 1 - got : 0;
                    if ((size_t)m < take) take = (size_t)m;
                    memcpy(out + got, buf, take);
                    got += take;
                    continue;
                }
                if (m < 0 && errno == EINTR) continue;
                close(p[0]);            /* the end of its output */
                out = NULL;
            }
            continue;
        }
        int st;
        pid_t w = waitpid(pid, &st, WNOHANG);
        if (w == pid) {
            if (outlen) *outlen = got;
            return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
        }
        if (w < 0 && errno != EINTR) return -1;
        struct timespec nap = { 0, 20 * 1000000 };
        nanosleep(&nap, NULL);
    }
    if (out) close(p[0]);
    if (timed_out) {
        kill(-pid, SIGKILL);
        kill(pid, SIGKILL);
        while (waitpid(pid, NULL, 0) < 0 && errno == EINTR) {}
    }
    return -2;
}

int dsh_verb_why(int code) {
    return code == 0 ? DSH_OK : code == 3 ? DSH_E_OFF : code == 4 ? DSH_E_CANT : code == 2 ? DSH_E_APP : DSH_E_FAILED;
}

/* ---- the copy ---- */

/* one source, opened and checked: canonical, a regular file, in the home or the person's mounts, never protected */
static int open_source(const char *path, int *fd, struct stat *st) {
    char real[PATH_MAX];
    *fd = -1;
    if (!path || path[0] != '/' || !fsfar_realpath(path, real)) return DSH_E_PLACE;
    if (!fsops_allowed(real) || fsops_protected(real)) return DSH_E_PLACE;
    int f = fsfar_open(real, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NOCTTY | O_NONBLOCK);
    if (f < 0) return errno == ELOOP ? DSH_E_PLACE : errno == EISDIR ? DSH_E_FOLDER : DSH_E_PLACE;
    if (fsfar_fstat(f, st)) { fsfar_close(f); return DSH_E_FAILED; }
    if (S_ISDIR(st->st_mode)) { fsfar_close(f); return DSH_E_FOLDER; }
    if (!S_ISREG(st->st_mode)) { fsfar_close(f); return DSH_E_FOLDER; }
    /* what was opened is what was checked: a folder on the way swapped for a link after realpath is refused */
    char link[64], back[PATH_MAX];
    snprintf(link, sizeof link, "/proc/self/fd/%d", f);
    ssize_t l = readlink(link, back, sizeof back - 1);
    if (l < 0 || (back[l] = 0, strcmp(back, real))) { fsfar_close(f); return DSH_E_PLACE; }
    int fl = fcntl(f, F_GETFL);
    if (fl >= 0) fcntl(f, F_SETFL, fl & ~O_NONBLOCK);
    *fd = f;
    return DSH_OK;
}

static const char *base_of(const char *p) {
    const char *s = strrchr(p, '/');
    return s ? s + 1 : p;
}

static int same_file(const struct stat *a, const struct stat *b) {
    return a->st_dev == b->st_dev && a->st_ino == b->st_ino && a->st_size == b->st_size &&
           a->st_mtim.tv_sec == b->st_mtim.tv_sec && a->st_mtim.tv_nsec == b->st_mtim.tv_nsec;
}

/* creates a cleaned, unique name in dir; the new file's fd (O_EXCL, never through a link), its name in out */
static int create_unique(int dir, const char *src_name, char *out, size_t n) {
    char clean[DSH_NAME_MAX + 1];
    dsh_clean_name(src_name, clean, sizeof clean);
    if (!strcmp(clean, DSH_MANIFEST) || !strncmp(clean, DSH_MANIFEST ".", sizeof DSH_MANIFEST)) snprintf(clean, sizeof clean, "file");
    for (int k = 1; k < 1000; k++) {
        if (k == 1) snprintf(out, n, "%s", clean);
        else dsh_numbered(clean, k, out, n);
        int fd = openat(dir, out, O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (fd >= 0) return fd;
        if (errno != EEXIST) return -1;
    }
    return -1;
}

static int copy_fd(int in, int out, uint64_t size, unsigned char *head, size_t *headlen) {
    static const size_t BUF = 1 << 20;
    unsigned char *buf = malloc(BUF);
    if (!buf) return -1;
    uint64_t done = 0;
    *headlen = 0;
    for (;;) {
        ssize_t r = read(in, buf, BUF);
        if (r < 0) { if (errno == EINTR) continue; free(buf); return -1; }
        if (r == 0) break;
        if (done + (uint64_t)r > size) { free(buf); return 1; }        /* it grew while copied */
        if (!*headlen) { *headlen = (size_t)r < 512 ? (size_t)r : 512; memcpy(head, buf, *headlen); }
        for (ssize_t w = 0; w < r;) {
            ssize_t k = write(out, buf + w, (size_t)(r - w));
            if (k < 0) { if (errno == EINTR) continue; free(buf); return -1; }
            w += k;
        }
        done += (uint64_t)r;
    }
    free(buf);
    return done == size ? 0 : 1;                                          /* shorter: it changed */
}

int dsh_copy_drop(const char *id, const char *paths, int n, char *mimes, size_t mn) {
    if (!dsh_id_ok(id)) return DSH_E_FAILED;
    if (n <= 0) return DSH_E_NONE;
    if (n > DSH_MAX_FILES) return DSH_E_COUNT;
    int fds[DSH_MAX_FILES];
    struct stat sts[DSH_MAX_FILES];
    uint64_t sizes[DSH_MAX_FILES];
    const char *names[DSH_MAX_FILES];
    int why = DSH_OK, opened = 0;
    const char *p = paths;
    for (int i = 0; i < n; i++, p += strlen(p) + 1) {
        names[i] = base_of(p);
        why = open_source(p, &fds[i], &sts[i]);
        if (why) break;
        opened++;
        sizes[i] = (uint64_t)sts[i].st_size;
    }
    int from = -1, dir = -1;
    struct stat fst = { 0 };
    char written[DSH_MAX_FILES][DSH_NAME_MAX + 1];
    const char *types[DSH_MAX_FILES];
    if (!why) {
        from = open_drops(1);
        if (from < 0 || fstat(from, &fst)) why = DSH_E_FAILED;
    }
    if (!why) {
        struct statvfs vs;
        uint64_t freeb = !fstatvfs(from, &vs) ? (uint64_t)vs.f_bavail * (uint64_t)vs.f_frsize : 0;
        why = dsh_limits(sizes, n, freeb);
    }
    if (!why && mkdirat(from, id, 0700)) why = DSH_E_FAILED;
    if (!why && (dir = openat(from, id, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC)) < 0) why = DSH_E_FAILED;
    for (int i = 0; !why && i < n; i++) {
        int out = create_unique(dir, names[i], written[i], sizeof written[i]);
        if (out < 0) { why = DSH_E_FAILED; break; }
        unsigned char head[512];
        size_t hl = 0;
        int c = copy_fd(fds[i], out, sizes[i], head, &hl);
        struct stat after;
        if (!c && (fstat(fds[i], &after) || !same_file(&sts[i], &after))) c = 1;
        close(out);
        if (c) { why = c > 0 ? DSH_E_CHANGED : DSH_E_FAILED; break; }
        types[i] = dsh_sniff(head, hl, written[i]);
    }
    for (int i = 0; i < opened; i++) close(fds[i]);
    if (!why) {
        /* the manifest, last: what LordOSShare sends and as which types */
        char *m = malloc(64 + (size_t)n * (DSH_NAME_MAX + DSH_MIME_MAX + 4));
        size_t o = 0;
        if (!m) why = DSH_E_FAILED;
        else {
            o += (size_t)sprintf(m, "lordos-share 1\n");
            for (int i = 0; i < n; i++) o += (size_t)sprintf(m + o, "%s\t%s\n", types[i], written[i]);
            int mf = openat(dir, DSH_MANIFEST ".tmp", O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
            ssize_t w = mf >= 0 ? write(mf, m, o) : -1;
            if (mf < 0 || w != (ssize_t)o || close(mf) || renameat(dir, DSH_MANIFEST ".tmp", dir, DSH_MANIFEST)) why = DSH_E_FAILED;
            free(m);
        }
        if (!why && mimes && mn) {
            size_t mo = 0;
            mimes[0] = 0;
            for (int i = 0; i < n; i++) {
                size_t l = strlen(types[i]);
                if (mo + l + 1 >= mn) break;
                memcpy(mimes + mo, types[i], l + 1);
                mo += l + 1;
            }
        }
    }
    if (dir >= 0) close(dir);
    if (why && from >= 0) dsh_remove_drop(from, id, (uint64_t)fst.st_dev);
    if (from >= 0) close(from);
    return why;
}

/* the S6 query's types: each file opened and checked as a share would, sniffed from its first bytes */
static int sniff_paths(const char *paths, int n, char *mimes, size_t mn, int *count) {
    *count = 0;
    size_t mo = 0;
    const char *p = paths;
    if (n <= 0) return DSH_E_NONE;
    if (n > DSH_MAX_FILES) return DSH_E_COUNT;
    for (int i = 0; i < n; i++, p += strlen(p) + 1) {
        int fd;
        struct stat st;
        int why = open_source(p, &fd, &st);
        if (why) return why;
        unsigned char head[512];
        ssize_t r;
        while ((r = read(fd, head, sizeof head)) < 0 && errno == EINTR) {}
        close(fd);
        const char *t = dsh_sniff(head, r > 0 ? (size_t)r : 0, base_of(p));
        int seen = 0;
        for (size_t k = 0; k < mo; k += strlen(mimes + k) + 1) if (!strcmp(mimes + k, t)) seen = 1;
        size_t l = strlen(t);
        if (!seen && *count >= DSH_TARGET_MIMES) return DSH_E_COUNT;     /* at most 8 types a query */
        if (!seen && mo + l + 1 < mn) { memcpy(mimes + mo, t, l + 1); mo += l + 1; (*count)++; }
    }
    return DSH_OK;
}

/* ---- the requests ---- */

static int busy_count(void) {
    int b = 0;
    for (int i = 0; i < DROPS_MAX; i++) if (drops[i].id[0] && drops[i].busy && !drops[i].targets) b++;
    return b;
}
static struct Drop *drop_new(void) {
    for (int i = 0; i < DROPS_MAX; i++) if (!drops[i].id[0]) return &drops[i];
    /* full: the oldest finished drop's record goes (its folder is left for the full clean-up) */
    struct Drop *old = NULL;
    for (int i = 0; i < DROPS_MAX; i++) if (!drops[i].busy && (!old || drops[i].at < old->at)) old = &drops[i];
    if (old) drop_free(old);
    return old;
}

static char *json_answer(int why, const char *pkg, int files) {
    char *j = malloc(DSH_PKG_MAX + 96);
    if (!j) return NULL;
    if (!why) snprintf(j, DSH_PKG_MAX + 96, "{\"ok\":true,\"pkg\":\"%s\",\"files\":%d}", pkg, files);
    else snprintf(j, DSH_PKG_MAX + 96, "{\"ok\":false,\"why\":\"%s\",\"pkg\":\"%s\"}", dsh_why_word(why), pkg);
    return j;          /* a package passed dsh_pkg_ok: nothing in it needs escaping */
}

/* the worker: copy, then the verb; the drop's record stays (not busy) for the clean-up */
static char *share_job(const char *id) {
    char pkg[DSH_PKG_MAX + 1] = "", *paths = NULL;
    int n = 0;
    pthread_mutex_lock(&mu);
    struct Drop *d = drop_find(id);
    if (d) { snprintf(pkg, sizeof pkg, "%s", d->pkg); paths = d->paths; n = d->n; d->paths = NULL; }
    pthread_mutex_unlock(&mu);
    int why = paths ? dsh_copy_drop(id, paths, n, NULL, 0) : DSH_E_FAILED;
    free(paths);
    if (!why) {
        const char *argv[] = { prog_path, "share", pkg, id, NULL };
        int code = dsh_run(argv, NULL, 0, NULL);
        why = dsh_verb_why(code);
        if (why) {
            fprintf(stderr, "lord-server: android share to %s: lord-droid-wm share answered %d\n", pkg, code);
            int f = open_drops(0);
            struct stat st;
            if (f >= 0 && !fstat(f, &st)) dsh_remove_drop(f, id, (uint64_t)st.st_dev);
            if (f >= 0) close(f);
        }
    }
    pthread_mutex_lock(&mu);
    if ((d = drop_find(id))) { d->busy = 0; d->at = time(NULL); if (why) drop_free(d); }
    pthread_mutex_unlock(&mu);
    return json_answer(why, pkg, n);
}

static char *targets_job(const char *id) {
    char *paths = NULL;
    int n = 0;
    pthread_mutex_lock(&mu);
    struct Drop *d = drop_find(id);
    if (d) { paths = d->paths; n = d->n; d->paths = NULL; drop_free(d); }
    pthread_mutex_unlock(&mu);
    char mimes[DSH_MAX_FILES * (DSH_MIME_MAX + 1)];
    int count = 0;
    int why = paths ? sniff_paths(paths, n, mimes, sizeof mimes, &count) : DSH_E_FAILED;
    free(paths);
    char *out = NULL;
    size_t olen = 0;
    const size_t OUTN = 64 * 1024;
    if (!why) {
        const char *argv[DSH_TARGET_MIMES + 3];
        int k = 0;
        argv[k++] = prog_path;
        argv[k++] = "share-targets";
        for (size_t o = 0; o < sizeof mimes && k < DSH_TARGET_MIMES + 2 && count-- > 0; o += strlen(mimes + o) + 1) argv[k++] = mimes + o;
        argv[k] = NULL;
        out = malloc(OUTN);
        int code = out ? dsh_run(argv, out, OUTN, &olen) : -1;
        if (code) why = code == 3 ? DSH_E_OFF : DSH_E_FAILED;
    }
    char list[DSH_TARGETS_MAX * (DSH_PKG_MAX + 1)];
    int np = why ? 0 : dsh_parse_targets(out, olen, droidshare_installed, NULL, list, sizeof list);
    free(out);
    if (np < 0) why = DSH_E_FAILED;
    size_t jn = sizeof list + (size_t)(np > 0 ? np : 0) * 4 + 64;
    char *j = malloc(jn);
    if (!j) return NULL;
    if (why) { snprintf(j, jn, "{\"why\":\"%s\"}", dsh_why_word(why)); return j; }
    size_t o = (size_t)snprintf(j, jn, "{\"packages\":[");
    size_t lo = 0;
    for (int i = 0; i < np; i++) {
        o += (size_t)snprintf(j + o, jn - o, "%s\"%s\"", i ? "," : "", list + lo);
        lo += strlen(list + lo) + 1;
    }
    snprintf(j + o, jn - o, "]}");
    return j;
}

/* the fsasync worker's entry: "s<id>" a share, "t<id>" a query */
static char *job(const char *arg) {
    if (!arg || !dsh_id_ok(arg + 1)) return NULL;
    return arg[0] == 's' ? share_job(arg + 1) : arg[0] == 't' ? targets_job(arg + 1) : NULL;
}

static int submit(const char *pkg, const char *paths, int n, int targets, int *why) {
    *why = DSH_OK;
    if (!targets && (!dsh_pkg_ok(pkg) || !droidshare_installed(pkg, NULL))) { *why = DSH_E_APP; return -1; }
    if (n <= 0) { *why = DSH_E_NONE; return -1; }
    if (n > DSH_MAX_FILES) { *why = DSH_E_COUNT; return -1; }
    if (shared_reader) {    /* (QA Round 9 SH-1) Android can't see ~/Android now: said before any copy or query */
        char sh[32] = "";
        shared_reader(sh, sizeof sh);
        sh[sizeof sh - 1] = 0;
        if ((*why = dsh_shared_why(sh)) != DSH_OK) return -1;
    }
    size_t len = 0;
    const char *p = paths;
    for (int i = 0; i < n; i++) { size_t l = strlen(p) + 1; len += l; p += l; }
    char id[DSH_ID_LEN + 1];
    if (dsh_id_new(id)) { *why = DSH_E_FAILED; return -1; }
    pthread_mutex_lock(&mu);
    if (!targets && busy_count() > 0) { pthread_mutex_unlock(&mu); *why = DSH_E_BUSY; return -1; }
    struct Drop *d = drop_new();
    char *copy = malloc(len);
    if (!d || !copy) { pthread_mutex_unlock(&mu); free(copy); *why = DSH_E_FAILED; return -1; }
    memcpy(copy, paths, len);
    snprintf(d->id, sizeof d->id, "%s", id);
    snprintf(d->pkg, sizeof d->pkg, "%s", targets ? "" : pkg);
    d->at = time(NULL);
    d->busy = 1;
    d->paths = copy;
    d->n = n;
    d->targets = targets;
    pthread_mutex_unlock(&mu);
    char arg[DSH_ID_LEN + 2];
    snprintf(arg, sizeof arg, "%c%s", targets ? 't' : 's', id);
#ifndef DROIDSHARE_TEST
    char err[128];
    int req = fsasync_submit_fn(job, arg, err, sizeof err);
#else
    int req = -1;
    char *j = job(arg);
    if (j) { req = 1; free(j); }
#endif
    if (req <= 0) {
        pthread_mutex_lock(&mu);
        if ((d = drop_find(id))) drop_free(d);
        pthread_mutex_unlock(&mu);
        *why = DSH_E_BUSY;
        return -1;
    }
    return req;
}

int droidshare_start(const char *pkg, const char *paths, int n, int *why) { return submit(pkg, paths, n, 0, why); }
int droidshare_targets(const char *paths, int n, int *why) { return submit(NULL, paths, n, 1, why); }

/* ---- the control socket's other verbs (droidshare.h) ---- */
static int lc(char c) { return c >= 'a' && c <= 'z'; }
static int uc(char c) { return c >= 'A' && c <= 'Z'; }
static int dg(char c) { return c >= '0' && c <= '9'; }

int dsh_locale_ok(const char *s) {
    if (!s) return 0;
    size_t n = strlen(s), i = 0;
    while (i < n && lc(s[i])) i++;
    if (i < 2 || i > 3) return 0;
    if (i + 5 <= n && s[i] == '-' && uc(s[i + 1]) && lc(s[i + 2]) && lc(s[i + 3]) && lc(s[i + 4]) && (i + 5 == n || s[i + 5] == '-'))
        i += 5;
    if (i == n) return 1;
    if (s[i] != '-') return 0;
    if (n - i == 3 && uc(s[i + 1]) && uc(s[i + 2])) return 1;
    return n - i == 4 && dg(s[i + 1]) && dg(s[i + 2]) && dg(s[i + 3]);
}

int dsh_tz_ok(const char *s) {
    if (!s) return 0;
    size_t n = strlen(s);
    if (!n || n > 64) return 0;
    int segs = 0, start = 1, seglen = 0;
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (c == '/') { if (start) return 0; start = 1; seglen = 0; continue; }
        if (start) { if (!(uc(c) || lc(c) || dg(c))) return 0; start = 0; segs++; }
        else if (!(uc(c) || lc(c) || dg(c) || c == '_' || c == '+' || c == '-')) return 0;
        if (++seglen > 30) return 0;
    }
    return !start && segs >= 1 && segs <= 3;
}

int dsh_setting_ok(const char *kv) {
    if (!kv) return 0;
    if (!strncmp(kv, "locale=", 7)) return dsh_locale_ok(kv + 7);
    if (!strncmp(kv, "tz=", 3)) return dsh_tz_ok(kv + 3);
    if (!strncmp(kv, "dark=", 5)) return !strcmp(kv + 5, "0") || !strcmp(kv + 5, "1");
    if (!strncmp(kv, "accent=", 7)) {
        const char *v = kv + 7;
        if (strlen(v) != 6) return 0;
        for (int i = 0; i < 6; i++) if (!(dg(v[i]) || (v[i] >= 'a' && v[i] <= 'f'))) return 0;
        return 1;
    }
    return 0;
}

int dsh_dim_ok(const char *s) {
    if (!s) return 0;
    size_t n = strlen(s);
    if (!n || n > 5 || s[0] == '0') return 0;
    long v = 0;
    for (size_t i = 0; i < n; i++) { if (!dg(s[i])) return 0; v = v * 10 + (s[i] - '0'); }
    return v >= DSH_DIM_MIN && v <= DSH_DIM_MAX;
}

#define VERB_WORDS 6
/* splits a copy of words at single spaces into w[]; the count, or -1 (an empty word, too many, too long) */
static int split_words(const char *words, char *buf, size_t bn, char *w[VERB_WORDS]) {
    size_t n = strlen(words);
    if (!n || n >= bn) return -1;
    memcpy(buf, words, n + 1);
    int k = 0;
    char *p = buf;
    for (;;) {
        if (k >= VERB_WORDS) return -1;
        w[k++] = p;
        char *sp = strchr(p, ' ');
        if (!sp) break;
        *sp = 0;
        p = sp + 1;
    }
    for (int i = 0; i < k; i++) {
        if (!w[i][0]) return -1;
        for (const char *q = w[i]; *q; q++) if ((unsigned char)*q < 0x21 || (unsigned char)*q > 0x7e) return -1;
    }
    return k;
}

int dsh_verb_ok(const char *words) {
    char buf[512], *w[VERB_WORDS];
    int k = words ? split_words(words, buf, sizeof buf, w) : -1;
    if (k < 1) return 0;
    if (!strcmp(w[0], "sync")) return k == 1;
    if (!strcmp(w[0], "info")) return k == 2 && dsh_pkg_ok(w[1]) && droidshare_installed(w[1], NULL);
    if (!strcmp(w[0], "resize"))
        return k == 4 && dsh_pkg_ok(w[1]) && droidshare_installed(w[1], NULL) && dsh_dim_ok(w[2]) && dsh_dim_ok(w[3]);
    if (!strcmp(w[0], "stop")) return k == 2 && dsh_pkg_ok(w[1]) && dsh_stop_pkg_ok(w[1]) && droidshare_installed(w[1], NULL);
    if (!strcmp(w[0], "apply-settings")) {
        if (k < 2 || k > 5) return 0;
        unsigned seen = 0;
        for (int i = 1; i < k; i++) {
            if (!dsh_setting_ok(w[i])) return 0;
            unsigned bit = w[i][0] == 'l' ? 1u : w[i][0] == 't' ? 2u : w[i][0] == 'd' ? 4u : 8u;
            if (seen & bit) return 0;
            seen |= bit;
        }
        return 1;
    }
    return 0;
}

static char *verb_job(const char *words) {
    char buf[512], *w[VERB_WORDS];
    int k = split_words(words, buf, sizeof buf, w);
    char *j = malloc(96);
    if (!j) return NULL;
    if (k < 1) { snprintf(j, 96, "{\"ok\":false,\"why\":\"%s\"}", dsh_why_word(DSH_E_APP)); return j; }
    /* stop: the person's choice read here, just before (not chosen, on the background list, or a settings.json that
     * can't be read: nothing run); every stop asked is one line of compositor.log (package, reason, result) */
    int stop = !strcmp(w[0], "stop");
    int c = stop && k == 2 ? dsh_stop_chosen_home(w[1]) : -1;
    if (stop && c != 1) {
        const char *r = c == 0 ? "notChosen" : c == 2 ? "background" : "settings";
        if (k == 2) fprintf(stderr, "lord-server: android: %s: its last window closed: not stopped (%s)\n", w[1], r);
        snprintf(j, 96, "{\"ok\":false,\"why\":\"%s\"}", r);
        return j;
    }
    const char *argv[VERB_WORDS + 2];
    argv[0] = prog_path;
    for (int i = 0; i < k; i++) argv[i + 1] = w[i];
    argv[k + 1] = NULL;
    int code = dsh_run(argv, NULL, 0, NULL);
    if (code < 0) snprintf(j, 96, "{\"ok\":false,\"why\":\"%s\"}", dsh_why_word(DSH_E_FAILED));
    else if (code == 3) snprintf(j, 96, "{\"ok\":false,\"why\":\"%s\"}", dsh_why_word(DSH_E_OFF));
    else snprintf(j, 96, "{\"ok\":%s,\"code\":%d}", code == 0 ? "true" : "false", code);
    if (stop) fprintf(stderr, "lord-server: android: %s: its last window closed: %s (lord-droid %d)\n", w[1],
                      code == 0 ? "stopped" : code == 3 ? "not stopped (Android paused)" : code == 2 ? "not stopped (Android not ready)"
                      : "not stopped (refused or failed)", code);
    return j;
}

int droidshare_verb(const char *words, int *why) {
    *why = DSH_OK;
    if (!dsh_verb_ok(words)) { *why = DSH_E_APP; return -1; }
#ifndef DROIDSHARE_TEST
    char err[128];
    int req = fsasync_submit_fn(verb_job, words, err, sizeof err);
#else
    int req = -1;
    char *j = verb_job(words);
    if (j) { req = 1; free(j); }
#endif
    if (req <= 0) { *why = DSH_E_BUSY; return -1; }
    return req;
}

/* ---- stopping an app when its last window is closed (droidshare.h) ---- */

int dsh_stop_pkg_ok(const char *pkg) {
    static const char *const core[] = { "android", "com.android.systemui", "com.android.launcher3", "com.android.phone",
                                        "com.android.shell", "com.google.android.gms", "com.android.vending", NULL };
    if (!pkg || !pkg[0] || !strncmp(pkg, "org.lordos.", 11)) return 0;
    for (int i = 0; core[i]; i++) if (!strcmp(pkg, core[i])) return 0;
    return 1;
}

/* 1 when settings.json's android.<key> lists pkg, 0 when not, -1 when the text, android or the list is malformed */
static int android_list_has(const JDoc *d, const char *key, const char *pkg) {
    const JVal *a = json_get(d->root, "android");
    if (!a) return 0;
    if (a->type != J_OBJ) return -1;
    const JVal *l = json_get(a, key);
    if (!l || l->type == J_NULL) return 0;
    if (l->type != J_ARR) return -1;
    for (const JVal *v = l->kid; v; v = v->next) if (v->type == J_STR && pkg && !strcmp(v->str, pkg)) return 1;
    return 0;
}

int dsh_stop_chosen(const char *json, size_t n, const char *pkg) {
    if (!json || !n) return 0;
    JDoc d = { 0 };
    if (json_parse(json, n, &d, NULL, 0) || !d.root || d.root->type != J_OBJ) { json_free(&d); return -1; }
    int bg = android_list_has(&d, "background", pkg), st = android_list_has(&d, "stopOnClose", pkg);
    json_free(&d);
    if (bg < 0 || st < 0) return -1;
    return bg ? 2 : st;
}

#define DSH_SETTINGS_MAX (4u << 20)
int dsh_stop_chosen_home(const char *pkg) {
    if (home_dir[0] != '/') return -1;
    char p[PATH_MAX];
    if (snprintf(p, sizeof p, "%s/.config/lordos/settings.json", home_dir) >= (int)sizeof p) return -1;
    int fd = open(p, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return errno == ENOENT ? 0 : -1;
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size < 0 || (size_t)st.st_size > DSH_SETTINGS_MAX) { close(fd); return -1; }
    size_t n = (size_t)st.st_size, got = 0;
    char *t = malloc(n + 1);
    while (t && got < n) {
        ssize_t r = read(fd, t + got, n - got);
        if (r <= 0) break;
        got += (size_t)r;
    }
    close(fd);
    if (!t || got != n) { free(t); return -1; }
    t[n] = 0;
    int r = dsh_stop_chosen(t, n, pkg);
    free(t);
    return r;
}

/* main thread only (wl.c, js_sys.c): the stops pending, DSH_STOP_SLOTS (the oldest replaced) */
typedef struct { char pkg[DSH_PKG_MAX + 1]; double at; } StopSlot;
static StopSlot stop_due[DSH_STOP_SLOTS];
static int session_ending;              /* dsh_stop_session_end: no stop from here on */

/* pkg's slot in a; else, when take, the free or oldest one; else -1 */
static int slot_of(StopSlot *a, const char *pkg, int take) {
    int old = 0;
    for (int i = 0; i < DSH_STOP_SLOTS; i++) {
        if (a[i].at > 0 && !strcmp(a[i].pkg, pkg)) return i;
        if (a[i].at < a[old].at) old = i;
    }
    return take ? old : -1;
}

int dsh_stop_last_gone(const char *pkg, double now_ms, double closed_ms) {
    if (session_ending || !dsh_pkg_ok(pkg) || !dsh_stop_pkg_ok(pkg) || closed_ms <= 0) return 0;
    if (now_ms < closed_ms || now_ms - closed_ms > DSH_CLOSE_ASK_MS) return 0;
    int k = slot_of(stop_due, pkg, 1);
    snprintf(stop_due[k].pkg, sizeof stop_due[k].pkg, "%s", pkg);
    stop_due[k].at = now_ms + DSH_STOP_DELAY_MS;
    return 1;
}

void dsh_stop_cancel(const char *pkg) {
    int i = pkg ? slot_of(stop_due, pkg, 0) : -1;
    if (i >= 0) stop_due[i].at = 0;
}

void dsh_stop_session_end(void) {
    session_ending = 1;
    memset(stop_due, 0, sizeof stop_due);
}

int dsh_stop_due(double now_ms, char *pkg, size_t n, double *wait) {
    double next = -1;
    for (int i = 0; i < DSH_STOP_SLOTS; i++) {
        if (stop_due[i].at <= 0) continue;
        if (stop_due[i].at <= now_ms) {
            snprintf(pkg, n, "%s", stop_due[i].pkg);
            stop_due[i].at = 0;
            if (wait) *wait = 0;
            return 1;
        }
        double w = stop_due[i].at - now_ms;
        if (next < 0 || w < next) next = w;
    }
    if (wait) *wait = next;
    return 0;
}

int droidshare_app_stop(const char *pkg, int *why) {
    char words[DSH_PKG_MAX + 8];
    *why = DSH_E_APP;
    if (!dsh_pkg_ok(pkg)) return -1;
    snprintf(words, sizeof words, "stop %s", pkg);
    return droidshare_verb(words, why);
}
