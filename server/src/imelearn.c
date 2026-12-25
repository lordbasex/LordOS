/* imelearn.c — see imelearn.h. */
#include "imelearn.h"

#include "bgsave.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

enum { FILE_MAX = 1 << 20 };

/* text: "key\0word\0" (malloc). Oldest first. */
typedef struct { uint32_t hash; int keep; char *text; } Entry;
static Entry *ent;
static int n, loaded;

static const char *word_of(const Entry *e) { return e->text + strlen(e->text) + 1; }

static uint32_t hash_of(const char *s) {
    uint32_t h = 2166136261u;
    for (; *s; s++) h = (h ^ (unsigned char)*s) * 16777619u;
    return h;
}

/* A field of the file: 1 to max - 1 bytes of UTF-8 with no control characters. */
static int field_ok(const char *s, size_t len, size_t max) {
    if (!len || len >= max) return 0;
    for (size_t i = 0; i < len;) {
        unsigned char c = (unsigned char)s[i];
        size_t k = c < 0x80 ? 1 : c >= 0xc2 && c < 0xe0 ? 2 : (c & 0xf0) == 0xe0 ? 3 : c >= 0xf0 && c < 0xf5 ? 4 : 0;
        if (!k || c < 0x20 || c == 0x7f || i + k > len) return 0;
        for (size_t j = 1; j < k; j++) if (((unsigned char)s[i + j] & 0xc0) != 0x80) return 0;
        i += k;
    }
    return 1;
}

static int path_of(char *out, size_t size, const char *suffix) {
    const char *home = getenv("HOME");
    if (!home || home[0] != '/') return -1;
    int w = snprintf(out, size, "%s/.local/share/lordos/ime/learned%s", home, suffix);
    return w < 0 || (size_t)w >= size ? -1 : 0;
}

static void drop_at(int i) {
    free(ent[i].text);
    memmove(ent + i, ent + i + 1, sizeof *ent * (size_t)(--n - i));
}

/* the newest entry of a key, or -1 */
static int find(const char *key) {
    uint32_t h = hash_of(key);
    for (int i = n - 1; i >= 0; i--) if (ent[i].hash == h && !strcmp(ent[i].text, key)) return i;
    return -1;
}

static void add(const char *key, const char *word, int keep) {
    size_t kl = strlen(key), wl = strlen(word);
    char *t = malloc(kl + wl + 2);
    if (!t) return;
    memcpy(t, key, kl + 1);
    memcpy(t + kl + 1, word, wl + 1);
    if (n == IMEL_MAX) drop_at(0);
    ent[n++] = (Entry){ hash_of(key), keep, t };
}

static void load(void) {
    if (loaded) return;
    loaded = 1;
    ent = malloc(sizeof *ent * IMEL_MAX);
    char path[PATH_MAX];
    if (!ent || path_of(path, sizeof path, "")) return;
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    struct stat sb;
    if (fd < 0) return;
    char *buf = NULL;
    size_t len = 0;
    if (!fstat(fd, &sb) && S_ISREG(sb.st_mode) && sb.st_uid == geteuid() && sb.st_size > 0 && sb.st_size <= FILE_MAX && (buf = malloc((size_t)sb.st_size)))
        for (ssize_t r; len < (size_t)sb.st_size && (r = read(fd, buf + len, (size_t)sb.st_size - len)) > 0;) len += (size_t)r;
    close(fd);
    for (size_t i = 0; i < len;) {                      /* lines "key\tword\n"; one that isn't is skipped */
        char *nl = memchr(buf + i, '\n', len - i);
        if (!nl) break;
        char *tab = memchr(buf + i, '\t', (size_t)(nl - (buf + i)));
        if (tab && field_ok(buf + i, (size_t)(tab - (buf + i)), IMEL_KEY) && field_ok(tab + 1, (size_t)(nl - tab - 1), IMEL_WORD)) {
            *tab = *nl = 0;
            int old = find(buf + i);
            if (old >= 0) drop_at(old);
            add(buf + i, tab + 1, 1);
        }
        i = (size_t)(nl - buf) + 1;
    }
    free(buf);
}

/* the folder, each part made if it is missing */
static void make_folder(const char *path) {
    char p[PATH_MAX];
    snprintf(p, sizeof p, "%s", path);
    char *last = strrchr(p, '/'), *home = strstr(p, "/.local/share/lordos/ime/");
    if (!last || !home) return;
    *last = 0;
    for (char *s = home + 1; (s = strchr(s, '/')); s++) { *s = 0; mkdir(p, 0700); *s = '/'; }
    mkdir(p, 0700);
}

static void save(void) {
    char path[PATH_MAX], tmp[PATH_MAX];
    if (path_of(path, sizeof path, "") || path_of(tmp, sizeof tmp, ".tmp")) return;
    size_t size = 1, o = 0;
    for (int i = 0; i < n; i++) if (ent[i].keep) size += strlen(ent[i].text) + strlen(word_of(&ent[i])) + 2;
    char *t = malloc(size);
    if (!t) return;
    for (int i = 0; i < n; i++) if (ent[i].keep) o += (size_t)snprintf(t + o, size - o, "%s\t%s\n", ent[i].text, word_of(&ent[i]));
    make_folder(path);
    if (bgsave_put(path, tmp, t, o, BGS_PRIVATE)) fprintf(stderr, "ime: %s not saved: %s\n", path, strerror(errno));
    free(t);
}

const char *imelearn_get(const char *key) {
    load();
    int i = find(key);
    return i < 0 ? NULL : word_of(&ent[i]);
}

/* A choice made for this session only leaves the kept one of the same reading as it is, on the disk and below it. */
void imelearn_put(const char *key, const char *word, int keep) {
    load();
    if (!ent || !field_ok(key, strlen(key), IMEL_KEY) || !field_ok(word, strlen(word), IMEL_WORD)) return;
    int changed = keep;
    for (int i = n - 1; i >= 0; i--) {
        if (strcmp(ent[i].text, key) || (ent[i].keep && !keep)) continue;
        if (ent[i].keep && !strcmp(word_of(&ent[i]), word)) changed = 0;    /* only used again: its new place goes with the next save */
        drop_at(i);
    }
    add(key, word, keep);
    if (changed) save();
}

void imelearn_drop(const char *key) {
    load();
    int changed = 0;
    for (int i = n - 1; i >= 0; i--) if (!strcmp(ent[i].text, key)) { changed |= ent[i].keep; drop_at(i); }
    if (changed) save();
}

void imelearn_forget(void) {
    load();
    int kept = 0;
    while (n) { kept |= ent[n - 1].keep; drop_at(n - 1); }
    char path[PATH_MAX];
    struct stat sb;
    /* written empty rather than deleted: it replaces a save still queued, which would bring the words back */
    if (kept || (!path_of(path, sizeof path, "") && !lstat(path, &sb))) save();
}

int imelearn_count(void) { load(); return n; }
