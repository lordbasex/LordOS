/* xferwrite_test.c — a machine writing into its own transfer folder (#292; src/vm/xferwrite.c, src/vm/xferquar.c;
 * docs/VIRTUALIZATION.md 6.7.1, "Writing from the machine"). In a temporary folder:
 *   1. the list: not listed is "ask"; write, read and forget; ids and states that aren't one refused; the file 0600, no
 *      .tmp left; a list that is a link, group-writable, in a folder others may write, not JSON or of another version is
 *      not read (every machine "ask") and nothing is written over it; a .tmp that is a link is never written through;
 *      entries that aren't one are left out; XW_MAX;
 *   2. the quarantine of one file: exec, set-user-ID, set-group-ID and sticky bits taken away, the four marks, a file
 *      without write or read permission, a file already marked keeps its marks; names that aren't one element ("..",
 *      ".", "a/b", ""), a link, a folder and a FIFO refused;
 *   3. the walk: folders in folders, links to files and folders outside the transfer folder never followed (what they
 *      point at keeps its mode and gets no mark), a FIFO left alone, the entry and depth limits;
 *   4. the watcher child under lord-vm's own Landlock ruleset (vm_jail_self, when the kernel has Landlock): files the
 *      "guest" makes, makes executable again or moves in are quarantined within a second; SIGTERM ends it with 0. */
#include "../src/vm/xferquar.h"
#include "../src/vm/xferwrite.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/xattr.h>
#include <sys/inotify.h>
#include <sys/resource.h>
#include <dirent.h>
#include <time.h>
#include <unistd.h>

int vmx_path_ok(const char *rel);
int vm_jail_self(const char *machine_dir, const char *runtime_dir, const char *xfer_dir);

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

static char base[PATH_MAX];
static const char *at(const char *rel) {
    static char p[8][PATH_MAX + 64];
    static int k;
    k = (k + 1) % 8;
    snprintf(p[k], sizeof p[k], "%s/%s", base, rel);
    return p[k];
}
static void put(const char *path, const char *text, mode_t mode) {
    unlink(path);
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, mode);
    if (fd < 0) { perror(path); exit(2); }
    if (write(fd, text, strlen(text)) < 0) perror("write");
    close(fd);
    chmod(path, mode);
}
static char *slurp(const char *path) {
    static char b[8192];
    int fd = open(path, O_RDONLY);
    ssize_t n = fd >= 0 ? read(fd, b, sizeof b - 1) : -1;
    if (fd >= 0) close(fd);
    b[n > 0 ? n : 0] = 0;
    return b;
}
static mode_t mode_of(const char *path) { struct stat st; return lstat(path, &st) ? (mode_t)-1 : st.st_mode & 07777; }
static int marked(const char *path, const char *from) {
    char v[256];
    ssize_t n = lgetxattr(path, "user.lordos.quarantine", v, sizeof v);
    if (n != 1 || v[0] != '1') return 0;
    if (!from) return 1;
    n = lgetxattr(path, "user.lordos.from", v, sizeof v - 1);
    if (n < 0) return 0;
    v[n] = 0;
    return !strcmp(v, from);
}
static void sleep_ms(int ms) { struct timespec t = { ms / 1000, (ms % 1000) * 1000000L }; nanosleep(&t, NULL); }

static const char *ID1 = "0b7f3c1e-4d2a-4b8e-9f10-1234567890ab", *ID2 = "aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee";

/* a machine folder: <base>/lib/<name>.lordvm, canonical */
static const char *mdir(const char *name) {
    static char p[4][PATH_MAX + 64];
    static int k;
    k = (k + 1) % 4;
    snprintf(p[k], sizeof p[k], "%s/lib/%s.lordvm", base, name);
    return p[k];
}

static void test_list(void) {
    char cfg[PATH_MAX + 64];
    snprintf(cfg, sizeof cfg, "%s/cfg", base);
    mkdir(cfg, 0700);
    mkdir(at("lib"), 0700);
    mkdir(mdir("A"), 0700);
    mkdir(mdir("B"), 0700);
    char A[PATH_MAX + 64], B[PATH_MAX + 64];         /* copies: mdir's buffers turn over */
    snprintf(A, sizeof A, "%s", mdir("A"));
    snprintf(B, sizeof B, "%s", mdir("B"));
    CHECK(!xw_init(cfg), "init");
    CHECK(xw_init("relative") == -1, "a relative folder refused");
    xw_init(cfg);
    CHECK(xw_state(ID1, A) == XW_ASK, "not listed: ask");
    CHECK(!xw_set(ID1, A, XW_WRITE) && xw_state(ID1, A) == XW_WRITE, "write");
    CHECK(!xw_set(ID2, B, XW_READ) && xw_state(ID2, B) == XW_READ && xw_state(ID1, A) == XW_WRITE, "read, the other kept");
    CHECK(mode_of(at("cfg/" XW_FILE)) == 0600, "the list is 0600 (%o)", mode_of(at("cfg/" XW_FILE)));
    CHECK(access(at("cfg/" XW_FILE ".tmp"), F_OK) != 0, "no .tmp left");
    CHECK(!xw_set(ID1, A, XW_WRITE), "the same answer again");
    char nf[PATH_MAX + 80];
    snprintf(nf, sizeof nf, "%s/" XW_NONCE_FILE, A);
    CHECK(mode_of(nf) == 0600 && strlen(slurp(nf)) == 64, "the folder's nonce: 0600, 64 hex digits");
    CHECK(vmx_path_ok(XW_NONCE_FILE) == 0, "an import never carries the nonce (not one of vmx_path_ok's names)");
    /* the security review of 06c607c48: an id is importable, the folder isn't */
    mkdir(mdir("Imported"), 0700);
    CHECK(xw_state(ID1, mdir("Imported")) == XW_ASK, "an import carrying an allowed id (another folder): ask, so read-only");
    /* even with the allowed folder's very nonce copied in (a copy by hand, a crafted bundle that knew it) */
    char inf[PATH_MAX + 80];
    snprintf(inf, sizeof inf, "%s/" XW_NONCE_FILE, mdir("Imported"));
    put(inf, slurp(nf), 0600);
    CHECK(xw_state(ID1, mdir("Imported")) == XW_ASK, "an import with the allowed nonce copied in: ask (another inode)");
    mkdir(mdir("A-dup"), 0700);
    CHECK(xw_state(ID1, mdir("A-dup")) == XW_ASK, "a Duplicate (same id, its own folder): asked again");
    CHECK(!xw_set(ID1, mdir("A-dup"), XW_READ) && xw_state(ID1, mdir("A-dup")) == XW_READ && xw_state(ID1, A) == XW_WRITE,
          "the Duplicate's answer is its own; the original keeps write");
    CHECK(xw_state(ID2, A) == XW_ASK, "another id in an allowed folder: ask");
    /* renamed with the machine off (the same folder, its nonce inside): kept, with or without birth times */
    rename(A, mdir("A-renamed"));
    CHECK(xw_state(ID1, mdir("A-renamed")) == XW_WRITE, "a renamed machine keeps its answer");
    rename(mdir("A-renamed"), A);
    /* deleted and made again at the same path (an import into the same name; the inode may even be reused): no nonce */
    char cmdl[PATH_MAX * 2];
    snprintf(cmdl, sizeof cmdl, "rm -rf '%s'", mdir("A-dup"));
    if (system(cmdl)) {}
    mkdir(mdir("A-dup"), 0700);
    CHECK(xw_state(ID1, mdir("A-dup")) == XW_ASK, "a folder made again at the same path: ask");
    /* the nonce changed, removed, a link, writable by others: the answer counts no more (never more machines may write) */
    char keep[80];
    snprintf(keep, sizeof keep, "%s", slurp(nf));
    put(nf, "0000000000000000000000000000000000000000000000000000000000000000", 0600);
    CHECK(xw_state(ID1, A) == XW_ASK, "another nonce: ask");
    unlink(nf);
    CHECK(xw_state(ID1, A) == XW_ASK, "no nonce: ask");
    put(at("nonce-elsewhere"), keep, 0600);
    CHECK(!symlink(at("nonce-elsewhere"), nf) && xw_state(ID1, A) == XW_ASK, "a nonce that is a link: ask");
    unlink(nf);
    put(nf, keep, 0620);
    CHECK(xw_state(ID1, A) == XW_ASK, "a nonce others may write: ask");
    chmod(nf, 0600);
    CHECK(xw_state(ID1, A) == XW_WRITE, "the nonce back: write");
    /* folders that aren't one */
    char lnk[PATH_MAX + 64];
    snprintf(lnk, sizeof lnk, "%s/lib/link.lordvm", base);
    CHECK(!symlink(A, lnk), "symlink");
    CHECK(xw_state(ID1, lnk) == XW_ASK && xw_set(ID1, lnk, XW_WRITE) == -1, "a folder reached through a link: refused");
    CHECK(xw_state(ID1, NULL) == XW_ASK && xw_set(ID1, "relative.lordvm", XW_WRITE) == -1 && xw_set(ID1, at("missing"), XW_WRITE) == -1, "no folder, relative, missing");
    char dots[PATH_MAX + 64];
    snprintf(dots, sizeof dots, "%s/lib/../lib/A.lordvm", base);
    CHECK(xw_state(ID1, dots) == XW_ASK && xw_set(ID1, dots, XW_WRITE) == -1, "a path with '..': refused");
    put(at("lib/file.lordvm"), "x", 0600);
    CHECK(xw_set(ID1, at("lib/file.lordvm"), XW_WRITE) == -1, "a file, not a folder: refused");
    CHECK(!xw_set(ID1, A, XW_ASK) && xw_state(ID1, A) == XW_ASK && xw_state(ID2, B) == XW_READ, "forget");
    /* ids and states that aren't one */
    static const char *const bad_ids[] = { "", "../../etc/passwd", "0B7F3C1E-4D2A-4B8E-9F10-1234567890AB",
                                           "0b7f3c1e-4d2a-4b8e-9f10-1234567890a", "0b7f3c1e-4d2a-4b8e-9f10-1234567890abc",
                                           "0b7f3c1e_4d2a-4b8e-9f10-1234567890ab", "0b7f3c1e-4d2a-4b8e-9f10-1234567890a\"", NULL };
    for (int i = 0; bad_ids[i]; i++) CHECK(xw_set(bad_ids[i], A, XW_WRITE) == -1 && xw_state(bad_ids[i], A) == XW_ASK, "bad id %d refused", i);
    CHECK(xw_set(NULL, A, XW_WRITE) == -1 && xw_state(NULL, A) == XW_ASK, "no id");
    CHECK(xw_set(ID1, A, 7) == -1 && xw_set(ID1, A, -1) == -1, "a state that isn't one");
    CHECK(xw_parse("write") == XW_WRITE && xw_parse("read") == XW_READ && xw_parse("ask") == XW_ASK && xw_parse("yes") == -1 && xw_parse(NULL) == -1, "parse");
    /* a hand-made entry: only a whole, well-formed one counts; the version 1 shape (id → state) isn't read */
    CHECK(!xw_set(ID1, A, XW_WRITE), "write again");
    char good[8192];
    snprintf(good, sizeof good, "%s", slurp(at("cfg/" XW_FILE)));
    char want[PATH_MAX + 80];
    snprintf(want, sizeof want, "\"dir\":\"%s\"", A);
    char *dev = strstr(good, want);
    if (dev) dev = strstr(dev, "\"dev\":\"");
    if (dev) { dev[7] = 'x'; put(at("cfg/" XW_FILE), good, 0600); }
    CHECK(dev && xw_state(ID1, A) == XW_ASK, "a device that isn't digits: left out");
    put(at("cfg/" XW_FILE), "{\"version\":1,\"machines\":{\"0b7f3c1e-4d2a-4b8e-9f10-1234567890ab\":\"write\"}}", 0600);
    CHECK(xw_state(ID1, A) == XW_ASK && xw_set(ID1, A, XW_WRITE) == -1, "version 1 (keyed on the id alone): not read, not written over");
    put(at("cfg/" XW_FILE), "{nope", 0600);
    CHECK(xw_state(ID1, A) == XW_ASK && xw_set(ID1, A, XW_WRITE) == -1 && !strcmp(slurp(at("cfg/" XW_FILE)), "{nope"), "not JSON: not read, not written over");
    unlink(at("cfg/" XW_FILE));
    CHECK(!xw_set(ID2, B, XW_WRITE), "a fresh list");
    chmod(at("cfg/" XW_FILE), 0620);
    CHECK(xw_state(ID2, B) == XW_ASK && xw_set(ID1, A, XW_WRITE) == -1, "group-writable: not read, not written over");
    chmod(at("cfg/" XW_FILE), 0600);
    CHECK(xw_state(ID2, B) == XW_WRITE, "0600 again: read");
    chmod(cfg, 0777);
    CHECK(xw_state(ID2, B) == XW_ASK && xw_set(ID1, A, XW_WRITE) == -1, "a folder others may write: not read, not written");
    chmod(cfg, 0700);
    /* the list is a link */
    rename(at("cfg/" XW_FILE), at("elsewhere.json"));
    CHECK(!symlink(at("elsewhere.json"), at("cfg/" XW_FILE)), "symlink");
    CHECK(xw_state(ID2, B) == XW_ASK, "a list that is a link is not read");
    CHECK(xw_set(ID1, A, XW_WRITE) == -1, "nor written over");
    CHECK(strstr(slurp(at("elsewhere.json")), ID1) == NULL, "the link's target unchanged");
    unlink(at("cfg/" XW_FILE));
    /* a .tmp that is a link: removed as a name, never written through */
    put(at("victim"), "keep", 0600);
    CHECK(!symlink(at("victim"), at("cfg/" XW_FILE ".tmp")), "tmp symlink");
    CHECK(!xw_set(ID1, A, XW_WRITE) && xw_state(ID1, A) == XW_WRITE, "written past a .tmp link");
    CHECK(!strcmp(slurp(at("victim")), "keep"), "the .tmp link's target untouched");
    /* the list's folder is a link */
    snprintf(lnk, sizeof lnk, "%s/cfglink", base);
    CHECK(!symlink(cfg, lnk), "folder symlink");
    xw_init(lnk);
    CHECK(xw_state(ID1, A) == XW_ASK && xw_set(ID2, B, XW_READ) == -1, "a list folder that is a link is refused");
    xw_init(cfg);
    /* XW_MAX: the oldest answer is forgotten, never refused */
    int ok = 1;
    for (int i = 0; i < XW_MAX && ok; i++) {
        char id[40];
        snprintf(id, sizeof id, "%08x-0000-4000-8000-000000000000", i);
        ok = !xw_set(id, B, XW_READ);
    }
    CHECK(ok, "XW_MAX answers");
    CHECK(xw_state(ID1, A) == XW_ASK, "past XW_MAX the oldest (A's write) is forgotten: asked again, read-only");
    CHECK(!xw_set(ID1, A, XW_WRITE) && xw_state(ID1, A) == XW_WRITE, "and can be given again");
    unlink(at("cfg/" XW_FILE));
}

static int xattrs_ok;

static void test_mark(void) {
    char x[PATH_MAX + 64];
    snprintf(x, sizeof x, "%s/x1", base);
    mkdir(x, 0700);
    int dfd = open(x, O_RDONLY | O_DIRECTORY);
    put(at("x1/run.sh"), "#!/bin/sh\necho hi\n", 0755);
    put(at("x1/suid"), "x", 07755);
    put(at("x1/ro"), "x", 0555);
    put(at("x1/none"), "x", 0);
    put(at("x1/plain.txt"), "x", 0644);
    int um = 0;
    CHECK(xq_mark_at(dfd, "run.sh", "Debian Box", ID1, &um) == 1, "run.sh changed");
    CHECK(mode_of(at("x1/run.sh")) == 0644, "run.sh 0644 (%o)", mode_of(at("x1/run.sh")));
    CHECK(xq_mark_at(dfd, "suid", "Debian Box", ID1, &um) == 1 && mode_of(at("x1/suid")) == 0644, "set-ID and sticky taken (%o)", mode_of(at("x1/suid")));
    CHECK(xq_mark_at(dfd, "ro", "Debian Box", ID1, &um) == 1 && mode_of(at("x1/ro")) == 0444, "read-only stays read-only, not executable (%o)", mode_of(at("x1/ro")));
    CHECK(xq_mark_at(dfd, "none", "Debian Box", ID1, &um) == 1 && mode_of(at("x1/none")) == 0, "mode 000 kept (%o)", mode_of(at("x1/none")));
    CHECK(xq_mark_at(dfd, "plain.txt", "Debian Box", ID1, &um) == (xattrs_ok ? 1 : 0), "plain.txt marked");
    CHECK(xq_mark_at(dfd, "plain.txt", "Debian Box", ID1, &um) == 0, "nothing to change the second time");
    CHECK(xq_mark_at(dfd, "none", "Debian Box", ID1, &um) == 0 && mode_of(at("x1/none")) == 0, "mode 000: nothing to change the second time (no endless walks)");
    CHECK(xq_mark_at(dfd, "ro", "Debian Box", ID1, &um) == 0 && xq_mark_at(dfd, "run.sh", "Debian Box", ID1, &um) == 0, "nor for the others");
    if (xattrs_ok) {
        CHECK(um == 0, "every file marked (%d not)", um);
        CHECK(marked(at("x1/run.sh"), "Debian Box") && marked(at("x1/suid"), "Debian Box") && marked(at("x1/ro"), "Debian Box") && marked(at("x1/plain.txt"), "Debian Box"), "the marks");
        char v[128];
        ssize_t n = lgetxattr(at("x1/run.sh"), "user.lordos.machine", v, sizeof v - 1);
        v[n > 0 ? n : 0] = 0;
        CHECK(!strcmp(v, ID1), "user.lordos.machine");
        n = lgetxattr(at("x1/run.sh"), "user.xdg.origin.url", v, sizeof v - 1);
        v[n > 0 ? n : 0] = 0;
        CHECK(!strncmp(v, "lordos-machine:", 15) && !strcmp(v + 15, ID1), "user.xdg.origin.url");
        chmod(at("x1/none"), 0600);
        CHECK(marked(at("x1/none"), "Debian Box"), "a file without permissions marked too");
        /* already marked (by another machine's Send to LordOS): its marks stay; its exec bit still goes */
        put(at("x1/other"), "x", 0700);
        lsetxattr(at("x1/other"), "user.lordos.quarantine", "1", 1, 0);
        lsetxattr(at("x1/other"), "user.lordos.from", "Windows", 7, 0);
        CHECK(xq_mark_at(dfd, "other", "Debian Box", ID1, &um) == 1 && marked(at("x1/other"), "Windows") && mode_of(at("x1/other")) == 0600, "marked before: kept");
    } else printf("note: this file system keeps no user xattrs: the marks aren't checked\n");
    /* names that aren't one element, a link, a folder, a FIFO */
    put(at("outside-exec"), "x", 0755);
    CHECK(!symlink(at("outside-exec"), at("x1/link")), "symlink");
    mkdir(at("x1/sub"), 0755);
    mkfifo(at("x1/fifo"), 0755);
    static const char *const bad[] = { "..", ".", "", "sub/../run.sh", "link", "sub", "fifo", "missing", NULL };
    for (int i = 0; bad[i]; i++) CHECK(xq_mark_at(dfd, bad[i], "M", ID1, &um) == -1, "refused: \"%s\"", bad[i]);
    CHECK(xq_mark_at(dfd, NULL, "M", ID1, &um) == -1 && xq_mark_at(-1, "run.sh", "M", ID1, &um) == -1, "no name, no folder");
    CHECK(mode_of(at("outside-exec")) == 0755 && !marked(at("outside-exec"), NULL), "a link's target outside untouched");
    CHECK(mode_of(at("x1/sub")) == 0755 && mode_of(at("x1/fifo")) == 0755, "a folder and a FIFO untouched");
    close(dfd);
}

static void test_sweep(void) {
    mkdir(at("x2"), 0700);
    mkdir(at("x2/a"), 0755);
    mkdir(at("x2/a/b"), 0755);
    mkdir(at("outdir"), 0755);
    put(at("x2/top.bin"), "x", 0775);
    put(at("x2/a/mid.desktop"), "[Desktop Entry]\nExec=sh\n", 0755);
    put(at("x2/a/b/deep"), "x", 04711);
    put(at("outdir/secret"), "x", 0755);
    put(at("outside2"), "x", 0755);
    CHECK(!symlink(at("outdir"), at("x2/a/out")), "dir link");
    CHECK(!symlink("../../outside2", at("x2/a/up")), "relative link up");
    mkfifo(at("x2/pipe"), 0644);
    int root = open(at("x2"), O_PATH | O_DIRECTORY);              /* lord-vm's descriptor of the folder is O_PATH */
    XqStats st;
    CHECK(!xq_sweep(root, "Box", ID1, -1, &st), "sweep");
    CHECK(st.files == 3 && st.changed == 3 && !st.truncated, "three files, three changed (%d %d)", st.files, st.changed);
    CHECK(st.skipped >= 3, "links and the FIFO skipped (%d)", st.skipped);
    CHECK(mode_of(at("x2/top.bin")) == 0664 && mode_of(at("x2/a/mid.desktop")) == 0644 && mode_of(at("x2/a/b/deep")) == 0600, "modes (%o %o %o)",
          mode_of(at("x2/top.bin")), mode_of(at("x2/a/mid.desktop")), mode_of(at("x2/a/b/deep")));
    CHECK(mode_of(at("outdir/secret")) == 0755 && mode_of(at("outside2")) == 0755, "nothing outside followed");
    CHECK(!marked(at("outdir/secret"), NULL) && !marked(at("outside2"), NULL), "nothing outside marked");
    CHECK(mode_of(at("x2/a")) == 0755 && mode_of(at("x2/a/b")) == 0755, "folders keep their mode");
    if (xattrs_ok) CHECK(marked(at("x2/a/mid.desktop"), "Box") && marked(at("x2/a/b/deep"), "Box"), "marks deep down");
    CHECK(!xq_sweep(root, "Box", ID1, -1, &st) && st.changed == 0 && st.files == 3, "again: nothing to change (%d of %d)", st.changed, st.files);
    CHECK(xq_sweep(-1, "Box", ID1, -1, &st) == -1, "no folder");
    int f = open(at("x2/top.bin"), O_RDONLY);
    CHECK(xq_sweep(f, "Box", ID1, -1, &st) == -1, "a file isn't a folder");
    close(f);
    /* the depth limit: a chain deeper than XQ_DEPTH; what's past it is left alone */
    char p[PATH_MAX];
    snprintf(p, sizeof p, "%s", at("x3"));
    mkdir(p, 0700);
    int d = open(p, O_RDONLY | O_DIRECTORY);
    int cur = dup(d);
    for (int i = 0; i < XQ_DEPTH + 3; i++) {
        mkdirat(cur, "d", 0755);
        int nx = openat(cur, "d", O_RDONLY | O_DIRECTORY);
        close(cur);
        cur = nx;
    }
    int fd = openat(cur, "deepest", O_WRONLY | O_CREAT, 0755);
    fchmod(fd, 0755);
    close(fd);
    CHECK(!xq_sweep(d, "Box", ID1, -1, &st) && st.files == 0 && st.toodeep >= 1 && xq_failed(&st), "past XQ_DEPTH: a limit reached, fail closed (%d %d)", st.files, st.toodeep);
    struct stat s;
    CHECK(!fstatat(cur, "deepest", &s, AT_SYMLINK_NOFOLLOW) && (s.st_mode & 0111), "the file past the limit wasn't touched");
    close(cur);
    close(d);
    close(root);
}

/* the "guest" writes while the child watches, under lord-vm's own Landlock (when the kernel has it) */
static void test_watch(void) {
    mkdir(at("mach"), 0700);
    mkdir(at("x4"), 0777);
    put(at("x4/before"), "x", 0755);
    mkdir(at("x4/sub"), 0755);
    fflush(stdout);
    pid_t p = fork();
    if (!p) {
        int lr = vm_jail_self(at("mach"), NULL, at("x4"));
        printf("note: watcher %s Landlock\n", lr ? "under" : "without (no kernel support)");
        fflush(stdout);
        int root = open(at("x4"), O_PATH | O_DIRECTORY | O_CLOEXEC);      /* as lord-vm holds it (xfer_prepare) */
        if (lr && open(at("outside2"), O_RDONLY) >= 0) _exit(3);         /* the ruleset holds */
        _exit(xq_watch(root, "Watch Box", ID2) ? 1 : 0);
    }
    sleep_ms(400);
    CHECK(mode_of(at("x4/before")) == 0644, "the first walk: a file there before (%o)", mode_of(at("x4/before")));
    put(at("x4/new"), "x", 0755);
    sleep_ms(150);
    /* at once (the security review of 06c607c48): well before the debounced walk (XQ_SETTLE_MS) */
    CHECK(mode_of(at("x4/new")) == 0644, "a new file: not executable at once, before the walk (%o)", mode_of(at("x4/new")));
    if (xattrs_ok) CHECK(marked(at("x4/new"), "Watch Box"), "a new file: marked at once");
    put(at("x4/sub/deep"), "x", 0700);
    mkdir(at("x4/newdir"), 0755);
    sleep_ms(150);
    put(at("x4/newdir/in-new"), "x", 0755);
    put(at("moved-in"), "x", 0755);
    rename(at("moved-in"), at("x4/moved-in"));
    sleep_ms(1200);
    CHECK(mode_of(at("x4/new")) == 0644 && mode_of(at("x4/sub/deep")) == 0600 && mode_of(at("x4/newdir/in-new")) == 0644 && mode_of(at("x4/moved-in")) == 0644,
          "made, in a folder, in a new folder, moved in: not executable (%o %o %o %o)", mode_of(at("x4/new")), mode_of(at("x4/sub/deep")),
          mode_of(at("x4/newdir/in-new")), mode_of(at("x4/moved-in")));
    if (xattrs_ok) CHECK(marked(at("x4/new"), "Watch Box") && marked(at("x4/newdir/in-new"), "Watch Box") && marked(at("x4/moved-in"), "Watch Box"), "marked as Watch Box's");
    chmod(at("x4/new"), 0777);
    sleep_ms(150);
    CHECK(mode_of(at("x4/new")) == 0666, "made executable again: taken at once (%o)", mode_of(at("x4/new")));
    sleep_ms(1200);
    CHECK(mode_of(at("x4/new")) == 0666, "made executable again: taken again (%o)", mode_of(at("x4/new")));
    /* the last write right before SIGTERM: the last walk takes it */
    put(at("x4/last"), "x", 0755);
    kill(p, SIGTERM);
    int status = 0;
    waitpid(p, &status, 0);
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0, "the child ends with 0 on SIGTERM (%d)", status);
    CHECK(mode_of(at("x4/last")) == 0644, "the last walk (%o)", mode_of(at("x4/last")));
}

/* lord-vm starts the folder's writable virtiofsd only after the watcher's first walk (xq_watch_ready's byte): when the
 * byte comes, what was there is already in quarantine and the folder is watched, so a write right after it is taken
 * at once; a watcher that fails before its first walk never sends it */
static void test_ready(void) {
    mkdir(at("x12"), 0777);
    mkdir(at("x12/sub"), 0755);
    put(at("x12/before"), "x", 0755);
    put(at("x12/sub/deep"), "x", 0711);
    int pp[2];
    CHECK(!pipe(pp), "a pipe");
    fflush(stdout);
    pid_t p = fork();
    if (!p) {
        close(pp[0]);
        int root = open(at("x12"), O_PATH | O_DIRECTORY | O_CLOEXEC);
        _exit(xq_watch_ready(root, "Ready Box", ID2, pp[1]) ? 1 : 0);
    }
    close(pp[1]);
    char one = 0;
    struct pollfd pf = { pp[0], POLLIN, 0 };
    int r = poll(&pf, 1, 5000);
    ssize_t n = r > 0 ? read(pp[0], &one, 1) : -1;
    CHECK(n == 1 && one == 1, "the ready byte after the first walk (%zd)", n);
    CHECK(mode_of(at("x12/before")) == 0644 && mode_of(at("x12/sub/deep")) == 0600, "when it comes, what was there is in quarantine (%o %o)",
          mode_of(at("x12/before")), mode_of(at("x12/sub/deep")));
    if (xattrs_ok) CHECK(marked(at("x12/before"), "Ready Box"), "and marked");
    char b2;
    CHECK(read(pp[0], &b2, 1) == 0, "the pipe is closed after it (one byte, once)");
    close(pp[0]);
    put(at("x12/sub/right-after"), "x", 0755);
    sleep_ms(150);
    CHECK(mode_of(at("x12/sub/right-after")) == 0644, "a write right after it, in a folder of the first walk: taken at once (%o)", mode_of(at("x12/sub/right-after")));
    kill(p, SIGTERM);
    int status = 0;
    waitpid(p, &status, 0);
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0, "the watcher ends with 0 (%d)", status);
    /* a watcher that fails before its first walk is done (more folders than it can watch) sends nothing */
    mkdir(at("x13"), 0700);
    for (int i = 0; i < XQ_WATCHES + 4; i++) { char nm[64]; snprintf(nm, sizeof nm, "x13/d%d", i); mkdir(at(nm), 0700); }
    CHECK(!pipe(pp), "a pipe");
    fflush(stdout);
    p = fork();
    if (!p) { close(pp[0]); int root = open(at("x13"), O_PATH | O_DIRECTORY); _exit(xq_watch_ready(root, "Box", ID1, pp[1])); }
    close(pp[1]);
    n = read(pp[0], &one, 1);
    close(pp[0]);
    waitpid(p, &status, 0);
    CHECK(n == 0 && WIFEXITED(status) && WEXITSTATUS(status) == XQ_FAIL, "a watcher that fails its first walk: no ready byte, XQ_FAIL (%zd, %d)", n, status);
}

/* the limits fail closed (the security review of 06c607c48): built here with XQ_ENTRIES 300, XQ_WATCHES 16 */
static void test_limits(void) {
    XqStats st;
    /* more entries than one walk takes */
    mkdir(at("x5"), 0700);
    for (int i = 0; i < XQ_ENTRIES + 20; i++) { char n[64]; snprintf(n, sizeof n, "x5/f%d", i); put(at(n), "x", 0755); }
    int root = open(at("x5"), O_PATH | O_DIRECTORY);
    CHECK(!xq_sweep(root, "Box", ID1, -1, &st) && st.truncated && xq_failed(&st), "more than XQ_ENTRIES: truncated, fail closed");
    close(root);
    /* more folders than can be watched: in a child (the watch table is the process's) */
    mkdir(at("x6"), 0700);
    for (int i = 0; i < XQ_WATCHES + 4; i++) { char n[64]; snprintf(n, sizeof n, "x6/d%d", i); mkdir(at(n), 0700); }
    fflush(stdout);
    pid_t p = fork();
    if (!p) {
        int ino = inotify_init1(IN_CLOEXEC);
        int r = open(at("x6"), O_PATH | O_DIRECTORY);
        XqStats s2;
        _exit(!xq_sweep(r, "Box", ID1, ino, &s2) && s2.unwatched > 0 && xq_failed(&s2) ? 0 : 1);
    }
    int status = 0;
    waitpid(p, &status, 0);
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0, "more than XQ_WATCHES folders: unwatched, fail closed");
    /* the watcher: there at start, it ends with XQ_FAIL at once */
    fflush(stdout);
    p = fork();
    if (!p) { int r = open(at("x6"), O_PATH | O_DIRECTORY); _exit(xq_watch(r, "Box", ID1)); }
    waitpid(p, &status, 0);
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) == XQ_FAIL, "the watcher with too many folders: XQ_FAIL (%d)", status);
    /* the watcher: the guest makes too many folders while it runs */
    mkdir(at("x7"), 0700);
    fflush(stdout);
    p = fork();
    if (!p) { int r = open(at("x7"), O_PATH | O_DIRECTORY); _exit(xq_watch(r, "Box", ID1)); }
    sleep_ms(300);
    for (int i = 0; i < XQ_WATCHES + 4; i++) { char n[64]; snprintf(n, sizeof n, "x7/d%d", i); mkdir(at(n), 0700); }
    int done = 0;
    for (int k = 0; k < 60 && !done; k++) { sleep_ms(50); done = waitpid(p, &status, WNOHANG) == p; }
    if (!done) { kill(p, SIGKILL); waitpid(p, &status, 0); }
    CHECK(done && WIFEXITED(status) && WEXITSTATUS(status) == XQ_FAIL, "too many folders made while it runs: XQ_FAIL within 3 s");
    /* the guest nests folders past XQ_DEPTH while it runs */
    mkdir(at("x8"), 0700);
    fflush(stdout);
    p = fork();
    if (!p) { int r = open(at("x8"), O_PATH | O_DIRECTORY); _exit(xq_watch(r, "Box", ID1)); }
    sleep_ms(300);
    char path[PATH_MAX + 64];
    snprintf(path, sizeof path, "%s", at("x8"));
    for (int i = 0; i < XQ_DEPTH + 2 && strlen(path) + 3 < sizeof path; i++) { strcat(path, "/d"); mkdir(path, 0700); sleep_ms(5); }
    done = 0;
    for (int k = 0; k < 60 && !done; k++) { sleep_ms(50); done = waitpid(p, &status, WNOHANG) == p; }
    if (!done) { kill(p, SIGKILL); waitpid(p, &status, 0); }
    CHECK(done && WIFEXITED(status) && WEXITSTATUS(status) == XQ_FAIL, "folders nested past XQ_DEPTH while it runs: XQ_FAIL");
    /* a folder the guest made unreadable (000, 0300): u+rx back, its files quarantined, no failure */
    mkdir(at("x10"), 0700);
    mkdir(at("x10/locked"), 0700);
    put(at("x10/locked/run"), "x", 0755);
    chmod(at("x10/locked"), 0);
    mkdir(at("x10/wonly"), 0700);
    put(at("x10/wonly/run"), "x", 0755);
    chmod(at("x10/wonly"), 0300);
    root = open(at("x10"), O_PATH | O_DIRECTORY);
    CHECK(!xq_sweep(root, "Box", ID1, -1, &st) && !xq_failed(&st) && st.files == 2, "folders of mode 000 and 0300 read after u+rx (%d files, %d unreadable)", st.files, st.unreadable);
    CHECK(mode_of(at("x10/locked/run")) == 0644 && mode_of(at("x10/wonly/run")) == 0644, "their files quarantined");
    CHECK((mode_of(at("x10/locked")) & 0500) == 0500 && (mode_of(at("x10/wonly")) & 0500) == 0500, "the folders u+rx");
    close(root);
    { XqStats u; memset(&u, 0, sizeof u); u.unreadable = 1; CHECK(xq_failed(&u), "an unreadable folder is a limit reached (fail closed)"); }
    /* made unreadable while the watcher runs, then written into (as virtiofsd may): u+rx back at once, the file quarantined */
    mkdir(at("x11"), 0700);
    mkdir(at("x11/d"), 0700);
    fflush(stdout);
    p = fork();
    if (!p) { int r = open(at("x11"), O_PATH | O_DIRECTORY); _exit(xq_watch(r, "Box", ID1)); }
    sleep_ms(300);
    put(at("x11/d/inside"), "x", 0755);
    chmod(at("x11/d"), 0);
    sleep_ms(150);
    CHECK((mode_of(at("x11/d")) & 0500) == 0500 && mode_of(at("x11/d/inside")) == 0644, "made 000 while watched: u+rx back, the file quarantined (%o %o)", mode_of(at("x11/d")), mode_of(at("x11/d/inside")));
    kill(p, SIGTERM);
    waitpid(p, &status, 0);
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0, "and the watcher went on (%d)", status);
    /* a watched folder moved deeper (security review of abad153d4): its depth is the new one, past XQ_DEPTH fails */
    mkdir(at("x12"), 0700);
    snprintf(path, sizeof path, "%s", at("x12"));
    for (int i = 0; i < XQ_DEPTH - 2; i++) { strcat(path, "/c"); mkdir(path, 0700); }
    mkdir(at("x12/m"), 0700); mkdir(at("x12/m/a"), 0700); mkdir(at("x12/m/a/b"), 0700); mkdir(at("x12/m/a/b/c"), 0700);
    fflush(stdout);
    p = fork();
    if (!p) { int r = open(at("x12"), O_PATH | O_DIRECTORY); _exit(xq_watch(r, "Box", ID1)); }
    sleep_ms(300);
    char to[PATH_MAX + 64];
    snprintf(to, sizeof to, "%.*s/m", (int)(sizeof to - 3), path);
    rename(at("x12/m"), to);
    done = 0;
    for (int k = 0; k < 60 && !done; k++) { sleep_ms(50); done = waitpid(p, &status, WNOHANG) == p; }
    if (!done) { kill(p, SIGKILL); waitpid(p, &status, 0); }
    CHECK(done && WIFEXITED(status) && WEXITSTATUS(status) == XQ_FAIL, "a watched folder moved past XQ_DEPTH: XQ_FAIL");
    /* not enough descriptors for every watch: fail closed at once */
    fflush(stdout);
    p = fork();
    if (!p) {
        struct rlimit rl = { 20, 20 };
        setrlimit(RLIMIT_NOFILE, &rl);
        int r = open(at("x11"), O_PATH | O_DIRECTORY);
        _exit(xq_watch(r, "Box", ID1));
    }
    waitpid(p, &status, 0);
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) == XQ_FAIL, "RLIMIT_NOFILE too low: XQ_FAIL (%d)", status);
    /* the file system check lord-vm makes before a writable start */
    int x = open(at("x7"), O_PATH | O_DIRECTORY);
    CHECK(xq_xattrs_ok(x) == xattrs_ok, "the xattr probe says what the file system does");
    close(x);
    DIR *d = opendir(at("x7"));
    int left = 0;
    struct dirent *e;
    while (d && (e = readdir(d))) if (!strncmp(e->d_name, ".lordos-xattr-probe", 19)) left = 1;
    if (d) closedir(d);
    CHECK(!left, "the probe file is gone");
}

int main(void) {
    const char *tmp = getenv("TMPDIR");
    snprintf(base, sizeof base, "%s/xferwrite-test.XXXXXX", tmp && tmp[0] ? tmp : "/var/tmp");
    if (!mkdtemp(base)) { perror("mkdtemp"); return 2; }
    put(at("probe"), "x", 0600);
    xattrs_ok = !lsetxattr(at("probe"), "user.lordos.probe", "1", 1, 0);
    if (geteuid() == 0) printf("note: run as root: the permission checks of the marks don't apply\n");
    test_list();
    test_mark();
    test_sweep();
    test_watch();
    test_ready();
    test_limits();
    char cmd[2 * PATH_MAX + 64];
    snprintf(cmd, sizeof cmd, "chmod -R u+rwx '%s' 2>/dev/null; rm -rf '%s'", base, base);
    if (system(cmd)) {}
    printf("xferwrite-test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
