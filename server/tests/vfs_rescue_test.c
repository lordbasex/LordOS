/* vfs_rescue_test.c — what rclone would delete from its cache is saved first (cloud/vfsrescue.c), and every server of Connect
 * to Server has its own cache (lan/rconnect_cache.c). On throwaway folders, no rclone. */
#include "../src/cloud/vfsrescue.h"
#include "../src/lan/rconnect_cache.h"

#include <dirent.h>
#include <fcntl.h>
#include <ftw.h>
#include <limits.h>
#include <pthread.h>
#include <sys/resource.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int ok, bad;
static char T[64];
#define CHECK(name, c) do { if (c) ok++; else { bad++; printf("  FAIL  %s (line %d)\n", name, __LINE__); } } while (0)

static const char *at(const char *rel) { static char b[8][PATH_MAX]; static int i; i = (i + 1) % 8; snprintf(b[i], PATH_MAX, "%s/%s", T, rel); return b[i]; }
static void put_n(const char *rel, const void *d, size_t n) {
    char p[PATH_MAX];
    snprintf(p, sizeof p, "%s", at(rel));
    for (char *s = p + strlen(T) + 1; *s; s++) if (*s == '/') { *s = 0; mkdir(p, 0700); *s = '/'; }
    int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0 || write(fd, d, n) != (ssize_t)n) { perror(p); exit(1); }
    close(fd);
}
static void put(const char *rel, const char *s) { put_n(rel, s, strlen(s)); }
static int is(const char *rel, const char *want) {
    char b[4096];
    int fd = open(at(rel), O_RDONLY);
    if (fd < 0) return 0;
    ssize_t n = read(fd, b, sizeof b - 1);
    close(fd);
    b[n < 0 ? 0 : n] = 0;
    return !strcmp(b, want);
}
static int there(const char *rel) { return !access(at(rel), F_OK); }
static int one(const char *p, const struct stat *st, int t, struct FTW *f) { (void)st; (void)t; (void)f; chmod(p, 0700); return remove(p); }
static int count_n;
static int cnt(const char *p, const struct stat *st, int t, struct FTW *f) { (void)p; (void)st; (void)f; count_n += t == FTW_F; return 0; }
static int count(const char *rel) { count_n = 0; nftw(at(rel), cnt, 16, FTW_PHYS); return count_n; }
/* the only folder in rel (a date) */
static const char *only(const char *rel) {
    static char b[PATH_MAX];
    DIR *d = opendir(at(rel));
    b[0] = 0;
    for (struct dirent *e; d && (e = readdir(d)); ) if (e->d_name[0] != '.') snprintf(b, sizeof b, "%s/%.255s", rel, e->d_name);
    if (d) closedir(d);
    return b;
}

#define CLEAN "{\"ModTime\":\"2026-12-01T10:00:00Z\",\"ATime\":\"2026-12-01T10:00:00Z\",\"Size\":5,\"Rs\":[{\"Pos\":0,\"Size\":5}],\"Fingerprint\":\"5,x\",\"Dirty\":false}"
#define DIRTY "{\"ModTime\":\"2026-12-01T10:00:00Z\",\"ATime\":\"2026-12-01T10:00:00Z\",\"Size\":5,\"Rs\":[{\"Pos\":0,\"Size\":5}],\"Fingerprint\":\"\",\"Dirty\":true}"

static void records(void) {
    VfsRescue r;
    char zero[sizeof CLEAN] = { 0 };
    put("c/vfs/a/clean.txt", "clean"); put("c/vfsMeta/a/clean.txt", CLEAN);
    put("c/vfs/a/waiting.txt", "waits"); put("c/vfsMeta/a/waiting.txt", DIRTY);
    put("c/vfs/a/none.txt", "none");
    put("c/vfs/a/empty.txt", "empty"); put("c/vfsMeta/a/empty.txt", "");
    put("c/vfs/a/d/e/cut.txt", "cut"); put_n("c/vfsMeta/a/d/e/cut.txt", DIRTY, sizeof DIRTY / 2);
    put("c/vfs/a/zero.txt", "zero"); put_n("c/vfsMeta/a/zero.txt", zero, sizeof zero);
    put("c/vfs/a/junk", "junk"); put("c/vfsMeta/a/junk", "\x01\xff{{");
    put("c/vfs/a/locked.txt", "locked"); put("c/vfsMeta/a/locked.txt", DIRTY); chmod(at("c/vfsMeta/a/locked.txt"), 0);
    put("c/vfs/a/nothing.txt", "");                                                         /* no bytes: nothing to lose */
    put("c/vfs/a/holes.bin", ""); if (truncate(at("c/vfs/a/holes.bin"), 1 << 20)) exit(1);   /* nothing of it had come down */
    put("c/vfs/a/part.bin", "start"); if (truncate(at("c/vfs/a/part.bin"), 1 << 20)) exit(1);
    put("c/vfs/other/none.txt", "another account's");
    /* a big file read in many pieces: a record past 64 KB still reads */
    char *big = malloc(400000), *p = big;
    p += sprintf(p, "{\"Size\":900000,\"Dirty\":true,\"Rs\":[");
    for (int i = 0; i < 9000; i++) p += sprintf(p, "%s{\"Pos\":%d,\"Size\":50}", i ? "," : "", i * 100);
    sprintf(p, "]}");
    put("c/vfs/a/big.bin", "big"); put("c/vfsMeta/a/big.bin", big);
    free(big);
    int root = !geteuid();                                   /* root reads the locked one */

    CHECK("moved without a failure", !vfs_rescue(at("c"), "a", at("out"), 0, &r) && !r.failed);
    CHECK("each unusable record's file, once", r.files == 7 - root);
    CHECK("one was incomplete", r.partial == 1 && is("out/part (incomplete).bin", "start"));
    CHECK("bytes counted", r.bytes > 0);
    CHECK("missing record", is("out/none.txt", "none") && !there("c/vfs/a/none.txt"));
    CHECK("empty record", is("out/empty.txt", "empty") && !there("c/vfsMeta/a/empty.txt"));
    CHECK("cut record, its folder kept", is("out/d/e/cut.txt", "cut"));
    CHECK("zeroed record", is("out/zero.txt", "zero"));
    CHECK("garbage record", is("out/junk", "junk"));
    CHECK("record without permission", root || is("out/locked.txt", "locked"));
    CHECK("a good record stays", is("c/vfs/a/clean.txt", "clean") && is("c/vfsMeta/a/clean.txt", CLEAN));
    CHECK("a change waiting, with a good record, stays: rclone sends it", is("c/vfs/a/waiting.txt", "waits") && is("c/vfsMeta/a/waiting.txt", DIRTY));
    CHECK("a long record is a good one", is("c/vfs/a/big.bin", "big"));
    CHECK("another account isn't touched", is("c/vfs/other/none.txt", "another account's"));
    CHECK("the copies are the person's alone", ({ struct stat st; !stat(at("out"), &st) && (st.st_mode & 077) == 0; }));
    CHECK("again: nothing left to do", !vfs_rescue(at("c"), "a", at("out2"), 0, &r) && !r.files && !there("out2"));
    CHECK("no cache at all is fine", !vfs_rescue(at("nocache"), "a", at("out3"), 0, &r) && !r.files);

    put("c/vfs/a/none.txt", "second");
    CHECK("never over a file with that name", !vfs_rescue(at("c"), "a", at("out"), 0, &r) && is("out/none.txt", "none") && is("out/none 2.txt", "second"));

    put("c/vfs/a/stuck.txt", "stuck"); put("file", "not a folder");
    CHECK("it can't be moved: says so", vfs_rescue(at("c"), "a", at("file/x"), 0, &r) == -1 && r.failed == 1);
    CHECK("…and it is still there", is("c/vfs/a/stuck.txt", "stuck"));

    char shm[] = "/dev/shm/lordos-rescue-XXXXXX";
    struct stat s1, s2;
    if (mkdtemp(shm) && !stat(shm, &s1) && !stat(T, &s2) && s1.st_dev != s2.st_dev) {
        char f[PATH_MAX], b[16] = "";
        CHECK("to another disk", !vfs_rescue(at("c"), "a", shm, 0, &r) && r.files == 1 && !there("c/vfs/a/stuck.txt"));
        snprintf(f, sizeof f, "%s/stuck.txt", shm);
        int fd = open(f, O_RDONLY);
        CHECK("…whole", fd >= 0 && read(fd, b, sizeof b - 1) == 5 && !strcmp(b, "stuck"));
        if (fd >= 0) close(fd);
    } else printf("  skipped: needs /dev/shm on another disk\n");
    nftw(shm, one, 16, FTW_DEPTH | FTW_PHYS);
}

/* names from a server: 300 levels, names of 255 bytes, on a thread with Connect to Server's 1 MB of stack */
#define DEEP 300
static VfsRescue deep_r;
static int deep_rc;
static void *deep_job(void *dirty) { deep_rc = vfs_rescue(at("deep"), "a", at("deep-out"), dirty != NULL, &deep_r); return NULL; }
static void deep_run(void) {
    pthread_t th;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 1024 * 1024);
    if (pthread_create(&th, &a, deep_job, NULL)) exit(1);
    pthread_join(th, NULL);
    pthread_attr_destroy(&a);
}
/* a chain of folders under rel; in the last one, file with text. Longer than PATH_MAX: one name at a time */
static int deep_dir(const char *rel, const char *name, int levels, int make) {
    int fd = open(at(rel), O_RDONLY | O_DIRECTORY);
    for (int i = 0; fd >= 0 && i < levels; i++) {
        if (make) mkdirat(fd, name, 0700);
        int n = openat(fd, name, O_RDONLY | O_DIRECTORY);
        close(fd);
        fd = n;
    }
    return fd;
}
static void deep_put(const char *rel, const char *name, int levels, const char *file, const char *text) {
    int d = deep_dir(rel, name, levels, 1), f = d < 0 ? -1 : openat(d, file, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (f < 0 || write(f, text, strlen(text)) < 0) { perror(file); exit(1); }
    close(f);
    close(d);
}
static int deep_is(const char *rel, const char *name, int levels, const char *file, const char *want) {
    char b[256] = "";
    int d = deep_dir(rel, name, levels, 0), f = d < 0 ? -1 : openat(d, file, O_RDONLY);
    ssize_t n = f < 0 ? -1 : read(f, b, sizeof b - 1);
    if (f >= 0) close(f);
    if (d >= 0) close(d);
    return n >= 0 && !strcmp(b, want);
}
static void deep(void) {
    static char dir[256], file[256], uni[256], cut[256], again[256];
    memset(dir, 'd', 255);
    memset(file, 'f', 251); strcpy(file + 251, ".txt");
    for (int i = 0; i < 252; i += 2) memcpy(uni + i, "\xc3\xb1", 2);                      /* 126 letters of two bytes, no extension */
    put("deep/vfs/a/x", ""); put("deep/vfsMeta/a/x", ""); mkdir(at("deep-out"), 0700);
    deep_put("deep/vfs/a", "s", DEEP, "lost.txt", "far down");
    deep_put("deep/vfs/a", "s", DEEP, "good.txt", "clean"); deep_put("deep/vfsMeta/a", "s", DEEP, "good.txt", CLEAN);
    deep_put("deep/vfs/a", dir, DEEP, file, "long names");                                  /* a path of 77 KB */
    put("deep/vfs/a/u/n", "");
    { char p[600]; snprintf(p, sizeof p, "deep/vfs/a/u/%s", uni); put(p, "start"); if (truncate(at(p), 1 << 20)) exit(1); }
    if (symlink(at("c"), at("deep/vfs/a/link"))) exit(1);
    deep_run();
    CHECK("deep: nothing failed", !deep_rc && !deep_r.failed && deep_r.files == 3);
    CHECK("deep: 300 levels down", deep_is("deep-out", "s", DEEP, "lost.txt", "far down") && !deep_is("deep/vfs/a", "s", DEEP, "lost.txt", "far down"));
    CHECK("deep: a good record there stays", deep_is("deep/vfs/a", "s", DEEP, "good.txt", "clean"));
    CHECK("deep: names of 255 bytes", deep_is("deep-out", dir, DEEP, file, "long names"));
    snprintf(cut, sizeof cut, "%.242s (incomplete)", uni);
    CHECK("deep: a longer name is cut at a whole letter", deep_is("deep-out", "u", 1, cut, "start"));
    deep_put("deep/vfs/a", dir, DEEP, file, "second");
    deep_run();
    snprintf(again, sizeof again, "%.249s 2.txt", file);
    CHECK("deep: numbered, cut to fit", !deep_rc && deep_is("deep-out", dir, DEEP, again, "second") && deep_is("deep-out", dir, DEEP, file, "long names"));
    CHECK("deep: a link isn't followed", there("c/vfs/a/clean.txt"));

    /* out of descriptors: nothing is taken for lost, and it says so (then there is no mount) */
    deep_put("deep/vfs/a", "s", DEEP, "lost2.txt", "wait");
    struct rlimit was, few;
    getrlimit(RLIMIT_NOFILE, &was);
    int probe = open("/", O_RDONLY);
    close(probe);
    few = (struct rlimit){ (rlim_t)probe + 4, was.rlim_max };
    setrlimit(RLIMIT_NOFILE, &few);
    deep_run();
    setrlimit(RLIMIT_NOFILE, &was);
    CHECK("no descriptors: refused", deep_rc == -1 && deep_r.failed > 0);
    CHECK("…and everything is there", deep_is("deep/vfs/a", "s", DEEP, "good.txt", "clean") && deep_is("deep/vfs/a", "s", DEEP, "lost2.txt", "wait"));
    deep_run();
    CHECK("…and saved the next time", !deep_rc && deep_is("deep-out", "s", DEEP, "lost2.txt", "wait"));
}

/* nftw can't enter paths longer than PATH_MAX: the deep trees go one name at a time */
static void deep_rm(int at_fd, const char *name) {
    if (!unlinkat(at_fd, name, 0)) return;
    int fd = openat(at_fd, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    DIR *d = fd < 0 ? NULL : fdopendir(fd);
    for (struct dirent *e; d && (e = readdir(d)); ) if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) deep_rm(fd, e->d_name);
    if (d) closedir(d);
    unlinkat(at_fd, name, AT_REMOVEDIR);
}

static int differ(const char *k1, const char *h1, int p1, const char *u1, const char *w1, const char *k2, const char *h2, int p2, const char *u2, const char *w2) {
    char a[PATH_MAX], b[PATH_MAX];
    return !rconnect_cache_dir("/h", k1, h1, p1, u1, w1, a, sizeof a) && !rconnect_cache_dir("/h", k2, h2, p2, u2, w2, b, sizeof b) && strcmp(a, b);
}

static void servers(void) {
    char a[PATH_MAX];
    CHECK("a folder", !rconnect_cache_dir("/h", "sftp", "nas.example", 0, "ana", "/data", a, sizeof a) && !strncmp(a, "/h/.cache/lordos/remote/", 24) && strlen(a) == 24 + 32);
    CHECK("nothing readable in it", !strstr(a, "nas") && !strstr(a, "ana") && !strstr(a, "data"));
    CHECK("the same server", !differ("sftp", "NAS.example", 0, "ana", "/data", "sftp", "nas.example", 22, "ana", "/data"));
    CHECK("another host", differ("sftp", "a", 0, "u", "", "sftp", "b", 0, "u", ""));
    CHECK("another port", differ("webdav", "a", 0, "u", "", "webdav", "a", 8080, "u", ""));
    CHECK("another kind", differ("ftp", "a", 0, "u", "", "ftps", "a", 0, "u", ""));
    CHECK("another account there", differ("sftp", "a", 0, "ana", "", "sftp", "a", 0, "luis", ""));
    CHECK("another base folder", differ("sftp", "a", 0, "u", "/x", "sftp", "a", 0, "u", "/y"));
    CHECK("user and path don't run together", differ("sftp", "a", 0, "u", "xy", "sftp", "a", 0, "ux", "y"));
    CHECK("too long a home", rconnect_cache_dir("/a-long-home", "sftp", "a", 0, "u", "", a, 20) == -1);

    char home[PATH_MAX];
    snprintf(home, sizeof home, "%s", at("home"));
    put("home/x", ""); put("nomounts", "/dev/sda1 / ext4 rw 0 0\n");
    rconnect_cache_dir(home, "sftp", "a", 0, "u", "", a, sizeof a);
    CHECK("made before the mount", !rconnect_cache_ready(home, a, "sftp on a") && !access(a, W_OK));
    char rel[PATH_MAX];
    snprintf(rel, sizeof rel, "%s/vfs/r/d/new.txt", a + strlen(T) + 1);
    put(rel, "new");
    CHECK("saved before the mount", !rconnect_cache_ready(home, a, "sftp on a") && !there(rel));
    snprintf(rel, sizeof rel, "%s/d/new.txt", only("home/Recovered Files/sftp on a"));
    CHECK("…in the server's own folder", is(rel, "new"));
}

static void old_cache(void) {
    char home[PATH_MAX], rel[PATH_MAX];
    snprintf(home, sizeof home, "%s", at("home2"));
    put("home2/.cache/rclone/vfs/r/notes.txt", "waits"); put("home2/.cache/rclone/vfsMeta/r/notes.txt", DIRTY);
    put("home2/.cache/rclone/vfs/r/seen.txt", "clean"); put("home2/.cache/rclone/vfsMeta/r/seen.txt", CLEAN);
    put("home2/.cache/rclone/vfs/r/lost.txt", "lost");
    put("home2/.cache/rclone/vfs/mine/waiting.txt", "waits"); put("home2/.cache/rclone/vfsMeta/mine/waiting.txt", DIRTY);
    { char l[PATH_MAX + 128]; snprintf(l, sizeof l, "r: %s/.local/share/lordos/remote/sftp\\040on\\040a fuse.rclone rw 0 0\n", home); put("open", l); }
    put("others", "r: /home/u/.local/share/lordos/remote/sftp\\040on\\040a fuse.rclone rw 0 0\n");
    int before = count("home2/.cache");
    rconnect_cache_old(home, at("open"));
    CHECK("not while a server is open", count("home2/.cache") == before && !there("home2/Recovered Files"));
    put("home2/.config/rclone/rclone.conf", "[mine]\ntype = sftp\n[r]\ntype = sftp\n");
    rconnect_cache_old(home, at("nomounts"));
    CHECK("not if the person's own rclone has an r", count("home2/.cache") == before);
    put("home2/.config/rclone/rclone.conf", "[mine]\ntype = sftp\n");
    rconnect_cache_old(home, at("others"));             /* another account's open server doesn't stop it */
    const char *d = only("home2/Recovered Files/Connect to Server");
    snprintf(rel, sizeof rel, "%s/notes.txt", d);
    CHECK("what waited to go up", is(rel, "waits") && !there("home2/.cache/rclone/vfs/r/notes.txt"));
    snprintf(rel, sizeof rel, "%s/lost.txt", d);
    CHECK("what rclone would delete", is(rel, "lost"));
    CHECK("nothing else is touched", is("home2/.cache/rclone/vfs/r/seen.txt", "clean") && is("home2/.cache/rclone/vfs/mine/waiting.txt", "waits"));
    CHECK("nothing was lost", count("home2/.cache") + count("home2/Recovered Files") == before - 1);   /* one record went with its file */
    before = count("home2/Recovered Files");
    rconnect_cache_old(home, at("nomounts"));
    CHECK("again: nothing", count("home2/Recovered Files") == before);

    put("a home/.cache/rclone/vfs/r/x.txt", "waits"); put("a home/.cache/rclone/vfsMeta/r/x.txt", DIRTY);
    { char l[PATH_MAX + 128]; snprintf(l, sizeof l, "r: %s/a\\040home/.local/share/lordos/remote/sftp\\040on\\040a fuse.rclone rw 0 0\n", T); put("open", l); }
    rconnect_cache_old(at("a home"), at("open"));
    CHECK("a home with a space, open: not yet", there("a home/.cache/rclone/vfs/r/x.txt"));

    VfsRescue s;
    char f[PATH_MAX];
    long long t;
    CHECK("the notice has it all", vfs_rescue_noted(&s, f, sizeof f, &t) == 3 && t > 0 && !strcmp(f, at("home2/Recovered Files")));
}

/* a document the service exports has no size: at every mount it stays where it is */
static void exported(void) {
    VfsRescue r;
    put("g/vfs/a/letter.docx", "exported"); put("g/vfsMeta/a/letter.docx", "{\"Size\":-1,\"Rs\":[{\"Pos\":0,\"Size\":8}],\"Fingerprint\":\"-1,x\",\"Dirty\":false}");
    CHECK("a record without a size is good", !vfs_rescue(at("g"), "a", at("gout"), 0, &r) && !r.files && is("g/vfs/a/letter.docx", "exported"));
}

/* after an unclean end: good records whose copies lost what they had (as a hard reset left them, 2026-12-26) */
static void power(void) {
    char ep[PATH_MAX];
    CHECK("from an encrypted folder: apart", !vfs_rescue_dest("/h", "Secret", 1, ep, sizeof ep) && !strncmp(ep, "/h/Recovered Files/Encrypted folders/Secret/2", 45));
    CHECK("from any other: as always", !vfs_rescue_dest("/h", "Work", 0, ep, sizeof ep) && !strncmp(ep, "/h/Recovered Files/Work/2", 25));
    static const char F[] = "{\"ModTime\":\"2026-12-01T10:00:00Z\",\"ATime\":\"2026-12-01T10:00:00Z\",\"Size\":%d,\"Rs\":[%s],\"Fingerprint\":\"\",\"Dirty\":%s}";
    static const struct { const char *name; int size; int cached; int dirty; const char *copy; int n; int hole; } f[] = {
        { "sent.txt", 5, 1, 0, "clean", 5, 0 },       { "waits.txt", 5, 1, 1, "waits", 5, 0 },
        { "emptied.txt", 0, 0, 1, "", 0, 0 },         { "remote.bin", 4096, 0, 0, "", 0, 4096 },
        { "export.doc", -1, 1, 0, "document", 8, 0 }, { "lost.txt", 5, 1, 1, "", 0, 0 },
        { "short.txt", 9, 1, 1, "half", 4, 0 },       { "longer.txt", 0, 0, 1, "written", 7, 0 },
        { "zeros.bin", 8, 1, 1, "\0\0\0\0\0\0\0", 8, 0 }, { "hole.bin", 4096, 1, 1, "", 0, 4096 },
        { "again.txt", 5, 1, 0, "", 0, 0 },           { "again.bin", 4096, 1, 0, "", 0, 4096 },
        { "norecord.txt", -2, 0, 0, "", 0, 0 } };
    char p[256], j[400];
    VfsRescue r;
    for (int pass = 0; pass < 2; pass++) {
        const char *c = pass ? "p" : "q";                   /* q: the same cache after a clean end */
        for (size_t i = 0; i < sizeof f / sizeof *f; i++) {
            snprintf(p, sizeof p, "%s/vfs/a/%s", c, f[i].name);
            put_n(p, f[i].copy, (size_t)f[i].n);
            if (f[i].hole && truncate(at(p), f[i].hole)) exit(1);
            snprintf(p, sizeof p, "%s/vfsMeta/a/%s", c, f[i].name);
            snprintf(j, sizeof j, F, f[i].size, f[i].cached ? "{\"Pos\":0,\"Size\":4096}" : "", f[i].dirty ? "true" : "false");
            if (f[i].size > -2) put(p, j);
        }
    }
    CHECK("no mark: unclean", vfs_unclean(at("q"), "a"));
    unlink(at("q/vfs/a/norecord.txt"));
    vfs_ended(at("q"), "a");
    CHECK("it ended by itself: a mark", !vfs_unclean(at("q"), "a") && vfs_unclean(at("q"), "b"));
    int before = count("q/vfs") + count("q/vfsMeta");
    CHECK("after a clean end nothing is held", !vfs_rescue(at("q"), "a", at("held0"), 0, &r) && !r.files && count("q/vfs") + count("q/vfsMeta") == before);
    CHECK("the mark goes before the mount", !vfs_begin(at("q"), "a") && vfs_unclean(at("q"), "a") && !vfs_begin(at("q"), "a") && !vfs_begin(at("nocache"), "a"));
    put("q/vfsMeta/a/broken.txt", "{");
    vfs_ended(at("q"), "a");
    CHECK("no mark with a record that doesn't read", vfs_unclean(at("q"), "a"));

    CHECK("unclean: held", !vfs_rescue(at("p"), "a", at("held"), VFS_UNCLEAN, &r) && r.files == 6 && r.empty == 4 && !r.partial);
    CHECK("empty and it waited", is("held/lost (empty).txt", "") && !there("p/vfsMeta/a/lost.txt") && !there("p/vfs/a/lost.txt"));
    CHECK("empty without a record", there("held/norecord (empty).txt"));
    CHECK("all zeros, and one hole", there("held/zeros (empty).bin") && there("held/hole (empty).bin"));
    CHECK("another size, with content", is("held/short.txt", "half") && is("held/longer.txt", "written"));
    CHECK("what is as its record says goes up", is("p/vfs/a/waits.txt", "waits") && there("p/vfsMeta/a/waits.txt") && there("p/vfsMeta/a/sent.txt"));
    CHECK("a file really emptied goes up", there("p/vfs/a/emptied.txt") && there("p/vfsMeta/a/emptied.txt"));
    CHECK("not here yet, or of unknown size: as it was", there("p/vfsMeta/a/remote.bin") && there("p/vfsMeta/a/export.doc"));
    CHECK("already up and blank here: it comes down again", !there("p/vfsMeta/a/again.txt") && !there("p/vfsMeta/a/again.bin") && !there("held/again (empty).txt"));
    CHECK("names for the notice", r.names[0][0] && r.names[1][0] && r.names[2][0]);
    /* again.* were left for rclone to delete: a mount that failed before that finds them with no record */
    unlink(at("p/vfs/a/again.txt")); unlink(at("p/vfs/a/again.bin"));
    CHECK("again: nothing", !vfs_rescue(at("p"), "a", at("held2"), VFS_UNCLEAN, &r) && !r.files);
}

int main(void) {
    snprintf(T, sizeof T, "/var/tmp/vfs-rescue-XXXXXX");
    if (!mkdtemp(T)) { perror(T); return 1; }
    records();
    exported();
    deep();
    servers();
    old_cache();
    power();
    chmod(at("c/vfsMeta/a/locked.txt"), 0600);
    deep_rm(AT_FDCWD, T);
    printf("vfs-rescue-test: %d passed, %d failed\n", ok, bad);
    return bad ? 1 : 0;
}
