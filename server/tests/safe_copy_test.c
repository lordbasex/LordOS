/* safe_copy_test.c — what "Make it smaller" copies and compares (src/safe/safecopy.c), on ordinary folders: every kind of thing, each difference found, what can't be read,
 * a full disk, and being stopped. */
#include "safe/safecopy.h"
#include "safe/saferescue.h"

#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <pthread.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/xattr.h>
#include <unistd.h>

static int fails, total;
#define check(ok, ...) do { total++; if (!(ok)) { fails++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)
const char *fsops_home(void);
const char *fsops_home(void) { return "/nowhere"; }
static char dir[64];
static void *plain_there(void *d) { return (void *)(intptr_t)saferescue_plain(*(int *)d); }
static void *empty_there(void *d) { return (void *)(intptr_t)saferescue_empty(*(int *)d); }
static const char *P(const char *f, ...) { static char b[4][1200]; static int k; char *o = b[k++ & 3]; int n = snprintf(o, 1200, "%s/", dir); va_list ap; va_start(ap, f); vsnprintf(o + n, 1200 - (size_t)n, f, ap); va_end(ap); return o; }
static void put(const char *name, const char *text) { int fd = open(P("a/%s", name), O_WRONLY | O_CREAT | O_TRUNC, 0644); if (fd < 0 || write(fd, text, strlen(text)) != (ssize_t)strlen(text) || close(fd)) abort(); }
static uint64_t steps;
static void on_step(void *ud, uint64_t n) { (void)ud; steps += n; }
static int sh(const char *f, ...) { char c[4000], k[3000]; va_list ap; va_start(ap, f); vsnprintf(k, sizeof k, f, ap); va_end(ap); snprintf(c, sizeof c, "cd %s && %s", dir, k); return system(c); }
static void again(void) { if (sh("chmod -R u+rwX b 2>/dev/null; find b -mindepth 1 -delete")) abort(); }

static int deep_r;
static void *deep(void *p) { SafeCopy *c = p; deep_r = safecopy_count(P("a"), c); if (!deep_r) deep_r = safecopy_all(P("a"), P("b"), c); if (!deep_r) deep_r = safecopy_same(P("a"), P("b"), c); return NULL; }
/* on a thread like the one it runs on in lord-server (safe.c begin): 512 KB of stack */
static int on_thread(SafeCopy *c) { pthread_t t; pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setstacksize(&a, 512 * 1024); if (pthread_create(&t, &a, deep, c)) return 99; pthread_join(t, NULL); return deep_r; }

int main(void) {
    snprintf(dir, sizeof dir, "/var/tmp/lordos-safecopy-XXXXXX");
    if (!mkdtemp(dir) || sh("mkdir a b")) return 1;
    SafeCopy c = { .step = on_step };
    check(!safecopy_all(P("a"), P("b"), &c) && !safecopy_same(P("a"), P("b"), &c) && !c.items, "an empty one");

    /* folders inside folders, as deep as it goes and deeper */
    if (sh("mkdir -p a/$(printf 'd/%%.0s' $(seq 199)) && echo bottom > a/$(printf 'd/%%.0s' $(seq 199))f && ln -s x a/$(printf 'd/%%.0s' $(seq 199))l")) return 1;
    int dr = on_thread(&c);
    check(!dr && c.items == 201, "199 folders deep, on 512 KB of stack: %d, %ld, %s", dr, c.items, c.where);
    if (sh("mkdir -p a/$(printf 'd/%%.0s' $(seq 260))") ) return 1;
    dr = on_thread(&c);
    check(dr == SAFECOPY_KIND && c.err == ELOOP, "deeper than that is said, and nothing breaks: %d", dr);
    if (sh("find a b -mindepth 1 -delete")) return 1;

    /* everything a person has in a folder */
    put("letter.txt", "the letter"); put("empty", ""); put(".hidden", "x"); put("Año nuevo \xf0\x9f\x8e\x89.txt", "y"); put("new\nline", "z"); put("-rf", "w");
    if (sh("mkdir -p a/deep/$(printf 'd/%%.0s' $(seq 60)) a/closed a/lost+found && echo in > a/deep/d/d/in.txt && ln -s letter.txt a/link && ln -s /nowhere/at/all a/broken && ln -s ../../etc a/out"
           " && ln a/letter.txt a/deep/again.txt && ln a/letter.txt a/third && mkfifo a/pipe && chmod 4751 a/empty && chmod 0400 a/.hidden && echo k > a/closed/k && chmod 0500 a/closed && chmod 1777 a/deep"
           " && dd if=/dev/urandom of=a/big bs=1M count=5 2>/dev/null && printf A | dd of=a/big bs=1 seek=4000000 conv=notrunc 2>/dev/null && dd if=/dev/urandom of=a/holes bs=64k count=1 seek=800 2>/dev/null && truncate -s 90M a/holes && truncate -s 3M a/allhole"
           " && touch -d '1999-12-31 23:59:58.123456789' a/letter.txt && touch -h -d '2001-02-03' a/link && touch -d '1980-01-01 00:00:01.5' a/deep")) return 1;
    int marks = !setxattr(P("a/big"), "user.lordos.origin", "http://x", 8, 0);
    char large[3000];
    memset(large, 'q', sizeof large);
    if (marks) { setxattr(P("a/deep"), "user.tag", "red", 3, 0); setxattr(P("a/empty"), "user.large", large, sizeof large, 0); }
    struct sockaddr_un su = { .sun_family = AF_UNIX };
    snprintf(su.sun_path, sizeof su.sun_path, "%s/a/sock", dir);
    int s = socket(AF_UNIX, SOCK_STREAM, 0);
    check(!bind(s, (struct sockaddr *)&su, sizeof su), "a socket");
    check(!safecopy_count(P("a"), &c) && c.bytes > (90u << 20) + (5u << 20) && c.bytes < 110u << 20, "%llu bytes, %ld", (unsigned long long)c.bytes, c.items);
    long items = c.items;
    steps = 0;
    int r = safecopy_all(P("a"), P("b"), &c);
    check(!r && c.items == items && steps < 8u << 20, "%d %s: %s; %llu written", r, c.where, strerror(c.err), (unsigned long long)steps);
    r = safecopy_same(P("a"), P("b"), &c);
    check(!r && c.items == items, "%d %s", r, c.where);
    struct stat x, y;
    check(!stat(P("b/holes"), &x) && x.st_size == 90 << 20 && x.st_blocks * 512 < 8 << 20, "its holes stay: %lld", (long long)x.st_blocks * 512);
    check(!stat(P("b/letter.txt"), &x) && !stat(P("b/deep/again.txt"), &y) && x.st_ino == y.st_ino && x.st_nlink == 3, "one file with three names");
    check(!lstat(P("b/link"), &x) && S_ISLNK(x.st_mode) && x.st_mtim.tv_sec < 981200000 && lstat(P("b/sock"), &y), "links as links; no socket");
    check(!stat(P("b/empty"), &x) && (x.st_mode & 07777) == 04751 && !stat(P("b/closed"), &x) && (x.st_mode & 07777) == 0500, "modes");
    char v[64] = "";
    if (marks) check(getxattr(P("b/big"), "user.lordos.origin", v, sizeof v) == 8 && getxattr(P("b/empty"), "user.large", NULL, 0) == 3000, "marks"); else puts("safe-copy-test: skipped: marks, this disk has none");
    /* the same by a program that isn't ours */
    check(!sh("diff -r --no-dereference a/deep b/deep && cmp a/big b/big && cmp a/holes b/holes && [ \"$(cd a && find . ! -type s -printf '%%P %%m %%T@ %%y %%l %%n\\n' | sort | sed 's/^ .*//' | md5sum)\" = \"$(cd b && find . -printf '%%P %%m %%T@ %%y %%l %%n\\n' | sort | sed 's/^ .*//' | md5sum)\" ]") || geteuid() == 0, "find and diff agree");

    /* every difference is found, and where */
    static const struct { const char *cmd, *where; } diff[] = {
        { "printf X | dd of=b/big bs=1 seek=4000000 conv=notrunc 2>/dev/null; touch -r a/big b/big", "big" }, { "touch b/big", "big" }, { "chmod 0600 b/letter.txt", "deep/again.txt" },
        { "rm b/link; ln -s letter.txx b/link; touch -h -r a/link b/link", "link" }, { "rm b/pipe", "pipe" }, { "touch b/deep/d/more; touch -r a/deep/d b/deep/d", "deep/d" }, { "touch b/one-more", "" },
        { "rm b/third; cp -p b/letter.txt b/third", NULL }, { "truncate -s 89M b/holes; touch -r a/holes b/holes", "holes" }, { "chmod 700 b/closed; echo l > b/closed/k; touch -r a/closed/k b/closed/k; touch -r a/closed b/closed; chmod 500 b/closed", "closed/k" },
        { "rm b/empty; mkdir b/empty", "empty" }, { "mv b/letter.txt b/letter2.txt", NULL } };
    for (size_t i = 0; i < sizeof diff / sizeof *diff; i++) {
        again();
        if (safecopy_all(P("a"), P("b"), &c) || sh("%s", diff[i].cmd)) { check(0, "%zu: %s", i, c.where); continue; }
        r = safecopy_same(P("a"), P("b"), &c);
        check(r == SAFECOPY_DIFFERS && (!diff[i].where || !strcmp(c.where, diff[i].where)), "%s: %d at '%s'", diff[i].cmd, r, c.where);
    }
    if (marks) {
        again(); check(!safecopy_all(P("a"), P("b"), &c), "again"); setxattr(P("b/big"), "user.lordos.origin", "http://y", 8, 0); check(safecopy_same(P("a"), P("b"), &c) == SAFECOPY_DIFFERS, "a mark");
        setxattr(P("b/big"), "user.lordos.origin", "http://x", 8, 0); setxattr(P("b/big"), "user.more", "1", 1, 0); check(safecopy_same(P("a"), P("b"), &c) == SAFECOPY_DIFFERS && !strcmp(c.where, "big"), "one mark more: %s", c.where);
    }
    /* what can't be read or copied is said, and by its name */
    if (geteuid()) {
        again(); chmod(P("a/big"), 0); r = safecopy_all(P("a"), P("b"), &c); check(r == SAFECOPY_READ && c.err == EACCES && !strcmp(c.where, "big"), "%d %s", r, c.where); chmod(P("a/big"), 0644);
        again(); chmod(P("a/deep"), 0); r = safecopy_count(P("a"), &c); check(r == SAFECOPY_READ && !strcmp(c.where, "deep"), "%d %s", r, c.where); chmod(P("a/deep"), 01777);
        if (sh("touch -d '1980-01-01 00:00:01.5' a/deep")) return 1;
        again(); chmod(P("b"), 0500); r = safecopy_all(P("a"), P("b"), &c); check(r == SAFECOPY_WRITE, "%d", r); chmod(P("b"), 0700);
    }
    /* something is there already: never over it */
    again(); if (sh("echo mine > b/letter.txt")) return 1;
    r = safecopy_all(P("a"), P("b"), &c); check(r == SAFECOPY_WRITE && c.err == EEXIST && !sh("grep -q mine b/letter.txt"), "%d %s", r, c.where);
    /* stopped */
    int halt = 1;
    again(); c.stop = &halt; check(safecopy_all(P("a"), P("b"), &c) == SAFECOPY_STOPPED && safecopy_same(P("a"), P("b"), &c) == SAFECOPY_STOPPED, "stopped");
    c.stop = NULL;
    check(safecopy_all(P("none"), P("b"), &c) == SAFECOPY_READ, "no folder");
    /* what comes out of a damaged one: written down, made plain, and deleted: only that very folder, whatever is in it, and following no link */
    {
        char list[PATH_MAX], r1[PATH_MAX], *j;
        struct stat st, x;
        snprintf(list, sizeof list, "%s/rescued.json", dir); saferescue_file = list;
        snprintf(r1, sizeof r1, "%s/out \"1\"", dir);
        j = saferescue_json(); check(j && !strcmp(j, "[]"), "%s", j); free(j);
        if (sh("mkdir keep 'out \"1\"' && echo mine > keep/file && cd 'out \"1\"' && mkdir -p a/b/c 'x y' && echo 1 > a/b/c/f && echo 2 > g && chmod 755 a g && chmod 4755 a/b/c/f && ln -s ../keep l && ln -s ../../keep/file a/m && mkfifo p") || stat(r1, &st)) return 1;
        check(!saferescue_add(r1, "Papers", &st), "written down");
        j = saferescue_json(); check(j && strstr(j, "\"name\":\"Papers\"") && strstr(j, "out \\\"1\\\""), "%s", j); free(j);
        /* deeper than a path can be: folders that went round */
        int d = open(r1, O_RDONLY | O_DIRECTORY | O_CLOEXEC), at = dup(d);
        for (int i = 0; i < 1500; i++) { if (mkdirat(at, "round and round", 0755)) break; int n = openat(at, "round and round", O_RDONLY | O_DIRECTORY | O_CLOEXEC); close(at); at = n; int f = openat(at, "f", O_WRONLY | O_CREAT | O_CLOEXEC, 0755); if (f >= 0) close(f); }
        close(at);
        check(saferescue_plain(d) == 1502, "every file is counted");
        check(!sh("[ $(find 'out \"1\"' \\( -type f ! -perm 600 -o -type d ! -perm 700 \\) ! -path 'out \"1\"' | wc -l) = 0 ]"), "plain, at any depth");
        check(!fstatat(d, "deep 1", &x, 0) && !sh("grep -q mine keep/file && [ $(stat -c %a keep/file) != 600 ]"), "what is too deep can be reached; what a link points to isn't touched");
        close(d);
        /* another folder with that name now: it stays */
        check(!sh("mv 'out \"1\"' moved && mkdir 'out \"1\"' && echo other > 'out \"1\"/o'") && saferescue_delete(r1) == -ESTALE && !sh("[ -e 'out \"1\"/o' ]"), "another one with its name");
        j = saferescue_json(); check(j && !strcmp(j, "[]"), "it isn't told as if it were that one: %s", j); free(j);
        check(!sh("rm -r 'out \"1\"' && ln -s keep 'out \"1\"'") && saferescue_delete(r1) < 0 && !sh("grep -q mine keep/file"), "nor a link");
        check(!sh("rm 'out \"1\"' && mv moved 'out \"1\"'") && !saferescue_delete(r1) && lstat(r1, &x) && !sh("grep -q mine keep/file"), "that one: all of it, and nothing that a link points to");
        check(saferescue_delete(r1) == -ENOENT && saferescue_delete(P("keep")) == -ENOENT && !sh("grep -q mine keep/file"), "one that was never made by this");
        /* a disk that doesn't know that rename (NFS), and one that refuses every one: 2,000 levels, on a thread as small as a request's */
        for (int k = 1; k <= 2; k++) {
            if (sh("mkdir nfs") || (d = open(P("nfs"), O_RDONLY | O_DIRECTORY | O_CLOEXEC)) < 0) return 1;
            at = dup(d);
            for (int i = 0; i < 2000; i++) { if (mkdirat(at, "deeper", 0755)) return 1; int n = openat(at, "deeper", O_RDONLY | O_DIRECTORY | O_CLOEXEC); close(at); at = n; int f = openat(at, "f", O_WRONLY | O_CREAT | O_CLOEXEC, 0755); if (f >= 0) close(f); }
            close(at);
            saferescue_no_rename = k;
            pthread_attr_t a; pthread_t t; void *n;
            pthread_attr_init(&a); pthread_attr_setstacksize(&a, 512 * 1024);
            check(!pthread_create(&t, &a, plain_there, &d) && !pthread_join(t, &n), "a thread");
            check((long)(intptr_t)n == (k == 1 ? 2000 : 128), "%d: %ld files seen, and it ended", k, (long)(intptr_t)n);
            /* and deleting: all of it, or it says that it couldn't and nothing goes round for ever */
            check(!pthread_create(&t, &a, empty_there, &d) && !pthread_join(t, &n), "a thread");
            check((intptr_t)n == (k == 1 ? 0 : -EPERM), "%d: %d", k, (int)(intptr_t)n);
            saferescue_no_rename = 0;
            check(!saferescue_empty(d) && !rmdir(P("nfs")), "%d: and it can be deleted after that", k);
            close(d);
        }
        if (sh("mkdir two") || stat(P("two"), &st) || saferescue_add(P("two"), "Two", &st)) return 1;
        saferescue_forget(P("two")); j = saferescue_json(); check(j && !strcmp(j, "[]") && !lstat(P("two"), &x), "kept: %s", j); free(j);
    }
    close(s);
    if (sh("chmod -R u+rwX a b; find . -mindepth 1 -delete") || rmdir(dir)) printf("(left in %s)\n", dir);
    printf("safe-copy-test: %d checks, %d failed\n", total, fails);
    return fails != 0;
}
