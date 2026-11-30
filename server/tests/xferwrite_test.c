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
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/xattr.h>
#include <time.h>
#include <unistd.h>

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

static void test_list(void) {
    char cfg[PATH_MAX + 64];
    snprintf(cfg, sizeof cfg, "%s/cfg", base);
    mkdir(cfg, 0700);
    CHECK(!xw_init(cfg), "init");
    CHECK(xw_init("relative") == -1, "a relative folder refused");
    xw_init(cfg);
    CHECK(xw_state(ID1) == XW_ASK, "not listed: ask");
    CHECK(!xw_set(ID1, XW_WRITE) && xw_state(ID1) == XW_WRITE, "write");
    CHECK(!xw_set(ID2, XW_READ) && xw_state(ID2) == XW_READ && xw_state(ID1) == XW_WRITE, "read, the other kept");
    CHECK(mode_of(at("cfg/" XW_FILE)) == 0600, "the list is 0600 (%o)", mode_of(at("cfg/" XW_FILE)));
    CHECK(access(at("cfg/" XW_FILE ".tmp"), F_OK) != 0, "no .tmp left");
    CHECK(!xw_set(ID1, XW_WRITE), "the same answer again");
    CHECK(!xw_set(ID1, XW_ASK) && xw_state(ID1) == XW_ASK && xw_state(ID2) == XW_READ, "forget");
    CHECK(strstr(slurp(at("cfg/" XW_FILE)), ID1) == NULL, "a forgotten machine isn't in the file");
    /* ids and states that aren't one */
    static const char *const bad_ids[] = { "", "../../etc/passwd", "0B7F3C1E-4D2A-4B8E-9F10-1234567890AB",
                                           "0b7f3c1e-4d2a-4b8e-9f10-1234567890a", "0b7f3c1e-4d2a-4b8e-9f10-1234567890abc",
                                           "0b7f3c1e_4d2a-4b8e-9f10-1234567890ab", "0b7f3c1e-4d2a-4b8e-9f10-1234567890a\"", NULL };
    for (int i = 0; bad_ids[i]; i++) CHECK(xw_set(bad_ids[i], XW_WRITE) == -1 && xw_state(bad_ids[i]) == XW_ASK, "bad id %d refused", i);
    CHECK(xw_set(NULL, XW_WRITE) == -1 && xw_state(NULL) == XW_ASK, "no id");
    CHECK(xw_set(ID1, 7) == -1 && xw_set(ID1, -1) == -1, "a state that isn't one");
    CHECK(xw_parse("write") == XW_WRITE && xw_parse("read") == XW_READ && xw_parse("ask") == XW_ASK && xw_parse("yes") == -1 && xw_parse(NULL) == -1, "parse");
    /* entries that aren't one are left out; another version isn't read */
    put(at("cfg/" XW_FILE), "{\"version\":1,\"machines\":{\"0b7f3c1e-4d2a-4b8e-9f10-1234567890ab\":\"yes\",\"aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee\":\"write\",\"BAD\":\"write\",\"bbbbbbbb-bbbb-cccc-dddd-eeeeeeeeeeee\":1}}", 0600);
    CHECK(xw_state(ID1) == XW_ASK && xw_state(ID2) == XW_WRITE && xw_state("bbbbbbbb-bbbb-cccc-dddd-eeeeeeeeeeee") == XW_ASK, "wrong entries left out");
    put(at("cfg/" XW_FILE), "{\"version\":2,\"machines\":{\"aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee\":\"write\"}}", 0600);
    CHECK(xw_state(ID2) == XW_ASK && xw_set(ID1, XW_WRITE) == -1, "another version: not read, not written over");
    CHECK(strstr(slurp(at("cfg/" XW_FILE)), "\"version\":2") != NULL, "the other version is still there");
    /* not JSON */
    put(at("cfg/" XW_FILE), "{nope", 0600);
    CHECK(xw_state(ID2) == XW_ASK && xw_set(ID1, XW_WRITE) == -1 && !strcmp(slurp(at("cfg/" XW_FILE)), "{nope"), "not JSON: not read, not written over");
    /* group-writable */
    put(at("cfg/" XW_FILE), "{\"version\":1,\"machines\":{\"aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee\":\"write\"}}", 0620);
    CHECK(xw_state(ID2) == XW_ASK && xw_set(ID1, XW_WRITE) == -1, "group-writable: not read, not written over");
    chmod(at("cfg/" XW_FILE), 0600);
    CHECK(xw_state(ID2) == XW_WRITE, "0600 again: read");
    /* a folder others may write */
    chmod(cfg, 0777);
    CHECK(xw_state(ID2) == XW_ASK && xw_set(ID1, XW_WRITE) == -1, "a folder others may write: not read, not written");
    chmod(cfg, 0700);
    /* the list is a link: to a list that says write, and to a file outside */
    put(at("elsewhere.json"), "{\"version\":1,\"machines\":{\"0b7f3c1e-4d2a-4b8e-9f10-1234567890ab\":\"write\"}}", 0600);
    unlink(at("cfg/" XW_FILE));
    CHECK(!symlink(at("elsewhere.json"), at("cfg/" XW_FILE)), "symlink");
    CHECK(xw_state(ID1) == XW_ASK, "a list that is a link is not read");
    CHECK(xw_set(ID2, XW_WRITE) == -1, "nor written over");
    CHECK(strstr(slurp(at("elsewhere.json")), ID2) == NULL, "the link's target unchanged");
    unlink(at("cfg/" XW_FILE));
    /* a .tmp that is a link (left by someone): removed as a name, never written through */
    put(at("victim"), "keep", 0600);
    CHECK(!symlink(at("victim"), at("cfg/" XW_FILE ".tmp")), "tmp symlink");
    CHECK(!xw_set(ID1, XW_WRITE) && xw_state(ID1) == XW_WRITE, "written past a .tmp link");
    CHECK(!strcmp(slurp(at("victim")), "keep"), "the .tmp link's target untouched");
    /* the list's folder is a link */
    char lnk[PATH_MAX + 64];
    snprintf(lnk, sizeof lnk, "%s/cfglink", base);
    CHECK(!symlink(cfg, lnk), "folder symlink");
    xw_init(lnk);
    CHECK(xw_state(ID1) == XW_ASK && xw_set(ID2, XW_READ) == -1, "a list folder that is a link is refused");
    xw_init(cfg);
    /* XW_MAX */
    put(at("cfg/" XW_FILE), "{\"version\":1,\"machines\":{}}", 0600);
    int ok = 1;
    for (int i = 0; i < XW_MAX && ok; i++) {
        char id[40];
        snprintf(id, sizeof id, "%08x-0000-4000-8000-000000000000", i);
        ok = !xw_set(id, XW_READ);
    }
    CHECK(ok, "XW_MAX machines");
    CHECK(xw_set(ID1, XW_WRITE) == -1, "one more refused");
    CHECK(!xw_set("00000000-0000-4000-8000-000000000000", XW_WRITE), "a listed one may still change");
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
    CHECK(!xq_sweep(d, "Box", ID1, -1, &st) && st.files == 0 && st.skipped >= 1, "past XQ_DEPTH left alone (%d %d)", st.files, st.skipped);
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
    char cmd[2 * PATH_MAX + 64];
    snprintf(cmd, sizeof cmd, "chmod -R u+rwx '%s' 2>/dev/null; rm -rf '%s'", base, base);
    if (system(cmd)) {}
    printf("xferwrite-test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
