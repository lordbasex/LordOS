/* fonts_cache_test.c — the font catalog's cache and its first scan off the main thread (src/ui/fonts.c, QA ws229).
 *
 * The catalog made from the cache (folders unchanged: files only stat()ed) must be exactly the one a full scan makes,
 * in the same order; a folder or a file that changed is read again; a damaged or foreign cache is never trusted; the
 * scan on its own thread (fonts_scan_async) gives the same catalog, and fonts_ready/fonts_bg_dispatch say when.
 * Runs on the fonts installed here plus a private folder (a fake $HOME/.fonts) it changes between scans. */
#include "../src/ui/fonts.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

void fonts_test_reset(void);

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static char cache[512], home[256];
static int saves;

static void save(const char *path, const char *text, size_t len) {
    saves++;
    FILE *f = fopen(path, "w");
    if (f) { fwrite(text, 1, len, f); fclose(f); }
}

/* the catalog as text, one face per line */
static char *dump(void) {
    int n;
    const FontEntry *l = fonts_list(0, &n);
    size_t cap = 4096 + (size_t)n * 800, o = 0;
    char *t = malloc(cap);
    t[0] = 0;
    for (int i = 0; i < n; i++)
        o += (size_t)snprintf(t + o, cap - o, "%s|%s|%s|%s|%d|%d|%d|%d|%d\n", l[i].family, l[i].style, l[i].ps, l[i].path,
                              l[i].index, l[i].weight, l[i].italic, l[i].mono, l[i].color);
    return t;
}

static char *full(void) {               /* no cache at all */
    fonts_test_reset();
    fonts_set_cache(NULL, NULL);
    char *t = dump();
    fonts_set_cache(cache, save);
    return t;
}

static char *cached(void) {
    fonts_test_reset();
    return dump();
}

static int copy(const char *from, const char *to) {
    int a = open(from, O_RDONLY), b = open(to, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    char buf[65536];
    ssize_t r;
    int ok = a >= 0 && b >= 0;
    while (ok && (r = read(a, buf, sizeof buf)) > 0) ok = write(b, buf, (size_t)r) == r;
    if (a >= 0) close(a);
    if (b >= 0) close(b);
    return ok ? 0 : -1;
}

/* a copy whose names (UTF-16BE and plain) say `to` instead of `from` (same length): a family no other folder has,
 * so the catalog's duplicate rule never hides it */
static int copy_renamed(const char *src, const char *dst, const char *from, const char *to) {
    if (copy(src, dst)) return -1;
    FILE *f = fopen(dst, "r+b");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    char *d = malloc((size_t)n);
    fseek(f, 0, SEEK_SET);
    if (!d || fread(d, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(d); return -1; }
    size_t k = strlen(from);
    for (long i = 0; i + (long)(2 * k) <= n; i++) {
        int plain = !memcmp(d + i, from, k), wide = 1;
        for (size_t j = 0; j < k && wide; j++) wide = d[i + 2 * j] == 0 && d[i + 2 * j + 1] == from[j];
        if (plain) memcpy(d + i, to, k);
        if (wide) for (size_t j = 0; j < k; j++) d[i + 2 * j + 1] = to[j];
    }
    fseek(f, 0, SEEK_SET);
    fwrite(d, 1, (size_t)n, f);
    fclose(f);
    free(d);
    return 0;
}

static void write_text(const char *path, const char *text) {
    FILE *f = fopen(path, "w");
    if (f) { fputs(text, f); fclose(f); }
}

int main(void) {
    snprintf(home, sizeof home, "/tmp/fonts-cache-test.XXXXXX");
    if (!mkdtemp(home)) { perror("mkdtemp"); return 1; }
    setenv("HOME", home, 1);
    char fdir[300], sub[320], a[400], b[400];
    snprintf(fdir, sizeof fdir, "%s/.fonts", home);
    snprintf(sub, sizeof sub, "%s/.fonts/more", home);
    mkdir(fdir, 0700);
    mkdir(sub, 0700);
    snprintf(cache, sizeof cache, "%s/fonts.cache", home);
    /* LordOS's own fonts, as the private folder's content */
    const char *own = "../assets/fonts";
    snprintf(a, sizeof a, "%s/Inter-Regular.ttf", own);
    snprintf(b, sizeof b, "%s/one.ttf", fdir);
    if (copy_renamed(a, b, "Inter", "Qnter")) { printf("skipped: needs %s\n", a); return 0; }
    snprintf(a, sizeof a, "%s/JetBrainsMono-Regular.ttf", own);
    snprintf(b, sizeof b, "%s/two.ttf", sub);
    copy_renamed(a, b, "JetBrains", "QetBrains");
    write_text(strcat(strcpy(a, fdir), "/notes.txt"), "not a font\n");
    fonts_set_builtin_dir(own);

    char *ref = full();
    CHECK(strstr(ref, "/.fonts/one.ttf") && strstr(ref, "/.fonts/more/two.ttf"), "the private folder is scanned");
    int n0 = 0;
    for (char *p = ref; (p = strchr(p, '\n')); p++) n0++;
    printf("catalog: %d faces\n", n0);

    /* 1. no cache file: a full scan, then the cache is saved */
    unlink(cache);
    saves = 0;
    char *t = cached();
    CHECK(!strcmp(t, ref), "first scan with a cache path = full scan");
    CHECK(saves == 1, "the cache is saved once (%d)", saves);
    free(t);
    /* 2. from the cache: the same catalog, nothing saved (it didn't change) */
    saves = 0;
    t = cached();
    CHECK(!strcmp(t, ref), "catalog from the cache = full scan");
    CHECK(saves == 0, "an unchanged cache isn't saved again (%d)", saves);
    free(t);
    /* 3. a font added to a folder: the folder is read again */
    snprintf(a, sizeof a, "%s/JetBrainsMono-Bold.ttf", own);
    snprintf(b, sizeof b, "%s/three.ttf", sub);
    sleep(1);
    copy_renamed(a, b, "JetBrains", "QetBrains");
    free(ref);
    ref = full();
    CHECK(strstr(ref, "/more/three.ttf") != NULL, "the new font is in a full scan");
    saves = 0;
    t = cached();
    CHECK(!strcmp(t, ref), "a changed folder is read again");
    CHECK(saves == 1, "and the cache saved (%d)", saves);
    free(t);
    /* 4. a font replaced in place (same name, the folder unchanged): read again from its own stat() */
    snprintf(a, sizeof a, "%s/Inter-Bold.ttf", own);
    snprintf(b, sizeof b, "%s/one.ttf", fdir);
    struct stat before, after;
    stat(fdir, &before);
    copy_renamed(a, b, "Inter", "Qnter");                /* O_TRUNC: same inode, same name */
    stat(fdir, &after);
    CHECK(before.st_mtim.tv_sec == after.st_mtim.tv_sec && before.st_mtim.tv_nsec == after.st_mtim.tv_nsec, "the folder's mtime didn't change");
    free(ref);
    ref = full();
    CHECK(strstr(ref, "Qnter|Bold|") != NULL, "the replaced file is now Bold");
    t = cached();
    CHECK(!strcmp(t, ref), "a file changed in place is read again");
    free(t);
    /* 5. a damaged cache: never trusted (the catalog is the full scan's) */
    const char *bad[] = {
        "LORDFONTS 1\nD\t1\t/nowhere\nF\t1 2 3 4\tx.ttf\nE\t0\t400\t0\t0\t0\tFake\tRegular\tFake\n",
        "LORDFONTS 1\nE\t0\t400\t0\t0\t0\tFake\tRegular\tFake\n",
        "LORDFONTS 2\n",
        "garbage",
        "LORDFONTS 1\nD\tx\t/usr/share/fonts\n",
        "LORDFONTS 1\nD\t1\t/usr/share/fonts\nF\t1 2 3 4\t../../etc/passwd\n",
        "LORDFONTS 1\nD\t1\t/usr/share/fonts\nF\t1 2 3 4\tx.ttf",
    };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        write_text(cache, bad[i]);
        t = cached();
        CHECK(!strcmp(t, ref), "damaged cache %zu ignored", i);
        CHECK(!strstr(t, "Fake"), "no face from a damaged cache %zu", i);
        free(t);
    }
    /* 6. a cache that claims faces for a real, unchanged folder, but for a file whose identity doesn't match: read */
    {
        char forged[2048];
        struct stat st;
        stat(fdir, &st);
        snprintf(forged, sizeof forged, "LORDFONTS 1\nD\t%lld\t%s\nF\t1 2 3 4\tone.ttf\nE\t0\t400\t0\t0\t0\tForged\tRegular\tForged\nS\tmore\n",
                 (long long)st.st_mtim.tv_sec * 1000000000LL + st.st_mtim.tv_nsec, fdir);
        write_text(cache, forged);
        t = cached();
        CHECK(!strcmp(t, ref) && !strstr(t, "Forged"), "a file whose identity doesn't match is read, not taken from the cache");
        free(t);
    }
    /* 7. the first scan on a thread: the same catalog; fonts_ready 0 while it runs, the fd says when it's done */
    unlink(cache);
    t = cached();                                       /* writes a good cache again */
    free(t);
    for (int withcache = 0; withcache < 2; withcache++) {
        if (!withcache) unlink(cache);
        fonts_test_reset();
        CHECK(fonts_scan_async(own, home) == 0, "the scan starts");
        CHECK(fonts_scan_async(own, home) == -1, "only once");
        int fd = fonts_bg_fd();
        CHECK(fd >= 0, "a wake-up fd");
        int missed = !fonts_ready();                    /* (it may already be done on a fast disk) */
        struct pollfd p = { fd, POLLIN, 0 };
        CHECK(poll(&p, 1, 60000) == 1, "the scan ends");
        CHECK(fonts_bg_dispatch() == missed, "dispatch says whether a layout went without it (%d)", missed);
        CHECK(fonts_bg_fd() == -1, "no fd after");
        CHECK(fonts_ready(), "ready after");
        t = dump();
        CHECK(!strcmp(t, ref), "the thread's catalog = full scan (cache %d)", withcache);
        free(t);
        /* fonts_list waits for a running scan instead of scanning on its own */
        fonts_test_reset();
        fonts_scan_async(own, home);
        t = dump();
        CHECK(!strcmp(t, ref), "fonts_list waits for the thread (cache %d)", withcache);
        free(t);
        fonts_bg_dispatch();
    }
    free(ref);
    char cmd[400];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", home);
    if (system(cmd)) {}
    printf("%d/%d checks passed\n", checks - fails, checks);
    return fails ? 1 : 0;
}
