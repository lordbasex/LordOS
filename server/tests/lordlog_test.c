/* lordlog_test.c — LordOS's log files (src/lordlog.c): names, the folder a user's logs go to, the
 * root side's folder against symlink tricks, the cap, rotation, the line format and the stamping
 * child end to end. Everything in a temporary folder; runs as any user. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "../src/lordlog.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static char T[512];

static void sh(const char *fmt, const char *a) {
    char cmd[PATH_MAX * 2];
    snprintf(cmd, sizeof cmd, fmt, a, a, a);
    if (system(cmd)) { /* best effort */ }
}

static mode_t mode_of(const char *p) { struct stat st; return lstat(p, &st) ? (mode_t)-1 : st.st_mode & 07777; }

static void put(const char *p, const char *text) {
    FILE *f = fopen(p, "w");
    if (f) { fputs(text, f); fclose(f); }
}

static char *slurp(const char *p) {
    FILE *f = fopen(p, "r");
    if (!f) return NULL;
    static char buf[1 << 16];
    size_t n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = 0;
    return buf;
}

/* the last 64 KB of a file */
static char *slurp_tail(const char *p) {
    int fd = open(p, O_RDONLY);
    if (fd < 0) return NULL;
    static char buf[1 << 16];
    off_t end = lseek(fd, 0, SEEK_END), at = end > (off_t)sizeof buf - 1 ? end - (off_t)sizeof buf + 1 : 0;
    ssize_t n = pread(fd, buf, sizeof buf - 1, at);
    close(fd);
    buf[n > 0 ? n : 0] = 0;
    return buf;
}

static off_t size_of(const char *p) { struct stat st; return stat(p, &st) ? -1 : st.st_size; }

static void test_names(void) {
    CHECK(lordlog_name_ok("compositor"), "plain");
    CHECK(lordlog_name_ok("org.gnome.Calculator"), "dots");
    CHECK(lordlog_name_ok("gmail-default+1"), "dash, plus");
    CHECK(!lordlog_name_ok(""), "empty");
    CHECK(!lordlog_name_ok(".."), "dot dot");
    CHECK(!lordlog_name_ok(".hidden"), "leading dot");
    CHECK(!lordlog_name_ok("-x"), "leading dash");
    CHECK(!lordlog_name_ok("a/b"), "slash");
    CHECK(!lordlog_name_ok("a b"), "space");
    CHECK(!lordlog_name_ok("a\nb"), "newline");
    char longname[LORDLOG_NAME_MAX + 2];
    memset(longname, 'a', sizeof longname - 1);
    longname[sizeof longname - 1] = 0;
    CHECK(!lordlog_name_ok(longname), "too long");
    char out[LORDLOG_NAME_MAX + 1];
    lordlog_sanitize("../../etc/passwd", out, sizeof out);
    CHECK(!strcmp(out, "_._.._etc_passwd") && lordlog_name_ok(out) && !strchr(out, '/'), "path: %s", out);
    lordlog_sanitize(".bashrc", out, sizeof out);
    CHECK(!strcmp(out, "_bashrc"), "leading dot: %s", out);
    lordlog_sanitize("", out, sizeof out);
    CHECK(!strcmp(out, "_"), "empty: %s", out);
    lordlog_sanitize(NULL, out, sizeof out);
    CHECK(!strcmp(out, "_"), "null: %s", out);
    lordlog_sanitize("Señal app", out, sizeof out);
    CHECK(lordlog_name_ok(out) && !strchr(out, ' '), "utf-8 and space: %s", out);
    lordlog_sanitize(longname, out, sizeof out);
    CHECK(strlen(out) == LORDLOG_NAME_MAX && lordlog_name_ok(out), "cut: %zu", strlen(out));
    char small[4];
    lordlog_sanitize("abcdef", small, sizeof small);
    CHECK(!strcmp(small, "abc"), "small buffer: %s", small);
}

static void test_prepare(void) {
    uid_t me = geteuid();
    gid_t g = getegid();
    char root[PATH_MAX], p[PATH_MAX * 2], q[PATH_MAX * 3];
    snprintf(root, sizeof root, "%s/var-log-lordos", T);
    /* made from nothing: root 0755, users 0711, the user's 0700 */
    CHECK(lordlog_prepare_user_at(root, "alex", me, g, me) == 0, "first time: %s", strerror(errno));
    snprintf(p, sizeof p, "%s/users", root);
    CHECK(mode_of(root) == 0755 && mode_of(p) == 0711, "modes %o %o", mode_of(root), mode_of(p));
    snprintf(p, sizeof p, "%s/users/alex", root);
    CHECK(mode_of(p) == 0700, "user mode %o", mode_of(p));
    /* a loose mode is fixed on the fd; what is inside is never touched */
    chmod(p, 0755);
    snprintf(q, sizeof q, "%s/compositor.log", p);
    put(q, "x\n");
    chmod(q, 0644);
    CHECK(lordlog_prepare_user_at(root, "alex", me, g, me) == 0, "again");
    CHECK(mode_of(p) == 0700 && mode_of(q) == 0644, "fixed %o, inside %o", mode_of(p), mode_of(q));
    /* bad names */
    CHECK(lordlog_prepare_user_at(root, "../x", me, g, me) < 0, "../x");
    CHECK(lordlog_prepare_user_at(root, ".x", me, g, me) < 0, ".x");
    CHECK(lordlog_prepare_user_at(root, "a/b", me, g, me) < 0, "a/b");
    CHECK(lordlog_prepare_user_at(root, "", me, g, me) < 0, "empty");
    CHECK(lordlog_prepare_user_at("relative", "alex", me, g, me) < 0, "relative root");
    /* users/<user> is a symlink to a folder elsewhere: refused, and the target keeps its mode */
    char target[PATH_MAX];
    snprintf(target, sizeof target, "%s/elsewhere", T);
    mkdir(target, 0755);
    snprintf(p, sizeof p, "%s/users/bob", root);
    CHECK(!symlink(target, p), "symlink made");
    CHECK(lordlog_prepare_user_at(root, "bob", me, g, me) < 0, "symlink refused");
    CHECK(mode_of(target) == 0755, "target untouched: %o", mode_of(target));
    /* a symlink to a file, and a plain file */
    snprintf(q, sizeof q, "%s/elsewhere/secret", T);
    put(q, "s\n");
    chmod(q, 0600);
    snprintf(p, sizeof p, "%s/users/carol", root);
    CHECK(!symlink(q, p), "symlink to a file");
    CHECK(lordlog_prepare_user_at(root, "carol", me, g, me) < 0 && mode_of(q) == 0600, "file symlink refused");
    snprintf(p, sizeof p, "%s/users/dave", root);
    put(p, "");
    CHECK(lordlog_prepare_user_at(root, "dave", me, g, me) < 0, "a file refused");
    /* a dangling symlink is not followed into creating anything */
    snprintf(p, sizeof p, "%s/users/erin", root);
    snprintf(q, sizeof q, "%s/elsewhere/erin-made", T);
    CHECK(!symlink(q, p), "dangling symlink");
    CHECK(lordlog_prepare_user_at(root, "erin", me, g, me) < 0 && access(q, F_OK), "dangling refused, nothing made");
    /* root or users being symlinks, or writable by others, or someone else's */
    char root2[PATH_MAX];
    snprintf(root2, sizeof root2, "%s/root-link", T);
    CHECK(!symlink(root, root2), "root link");
    CHECK(lordlog_prepare_user_at(root2, "alex", me, g, me) < 0, "root symlink refused");
    char root3[PATH_MAX];
    snprintf(root3, sizeof root3, "%s/root3", T);
    mkdir(root3, 0755);
    snprintf(p, sizeof p, "%s/users", root3);
    CHECK(!symlink(target, p), "users link");
    CHECK(lordlog_prepare_user_at(root3, "alex", me, g, me) < 0, "users symlink refused");
    snprintf(q, sizeof q, "%s/alex", target);
    CHECK(access(q, F_OK), "nothing made through the users symlink");
    char root4[PATH_MAX];
    snprintf(root4, sizeof root4, "%s/root4", T);
    mkdir(root4, 0777);
    chmod(root4, 0777);
    CHECK(lordlog_prepare_user_at(root4, "alex", me, g, me) < 0, "world-writable root refused");
    chmod(root4, 0775);
    CHECK(lordlog_prepare_user_at(root4, "alex", me, g, me) < 0, "group-writable root refused");
    CHECK(lordlog_prepare_user_at(root, "alex", me, g, me + 1) < 0, "root not owned by the trusted user");
    /* not root: handing a folder to another uid fails cleanly, and leaves it as it was */
    if (me != 0) {
        snprintf(p, sizeof p, "%s/users/frank", root);
        mkdir(p, 0750);
        chmod(p, 0750);
        CHECK(lordlog_prepare_user_at(root, "frank", me + 1, g, me) < 0 && mode_of(p) == 0750, "chown refused, unchanged %o", mode_of(p));
    }
}

static void test_user_dir(void) {
    uid_t me = getuid();
    char root[PATH_MAX], home[PATH_MAX], out[PATH_MAX], want[PATH_MAX * 2];
    snprintf(root, sizeof root, "%s/ud-root", T);
    snprintf(home, sizeof home, "%s/ud-home", T);
    mkdir(home, 0700);
    /* no /var/log/lordos: ~/.cache/lordos, made */
    CHECK(lordlog_user_dir_at(root, "alex", me, home, out, sizeof out) == 0, "fallback");
    snprintf(want, sizeof want, "%s/.cache/lordos", home);
    CHECK(!strcmp(out, want) && mode_of(want) == 0700, "fallback path %s", out);
    /* prepared: there */
    CHECK(lordlog_prepare_user_at(root, "alex", me, getgid(), me) == 0, "prepare");
    CHECK(lordlog_user_dir_at(root, "alex", me, home, out, sizeof out) == 1, "system dir");
    snprintf(want, sizeof want, "%s/users/alex", root);
    CHECK(!strcmp(out, want), "system path %s", out);
    /* group access, a symlink, a bad name or someone else's: the fallback */
    chmod(want, 0750);
    CHECK(lordlog_user_dir_at(root, "alex", me, home, out, sizeof out) == 0, "0750 not used");
    chmod(want, 0700);
    CHECK(lordlog_user_dir_at(root, "alex", me + 1, home, out, sizeof out) <= 0, "another uid's not used");
    char link[PATH_MAX * 2];
    snprintf(link, sizeof link, "%s/users/bob", root);
    CHECK(!symlink(want, link), "link");
    CHECK(lordlog_user_dir_at(root, "bob", me, home, out, sizeof out) == 0, "symlink not used");
    CHECK(lordlog_user_dir_at(root, "../alex", me, home, out, sizeof out) == 0, "bad name not used");
    CHECK(lordlog_user_dir_at(root, NULL, me, home, out, sizeof out) == 0, "no name");
    CHECK(lordlog_user_dir_at(root, "alex", me, NULL, out, sizeof out) == 1, "no home needed");
    CHECK(lordlog_user_dir_at(root, "nobody-here", me, "relative", out, sizeof out) == -1 && !out[0], "nothing");
}

static void test_cap_rotate(void) {
    char p[PATH_MAX], p1[PATH_MAX + 8], pp[PATH_MAX + 8];
    snprintf(p, sizeof p, "%s/cap.log", T);
    snprintf(p1, sizeof p1, "%s.old", p);
    snprintf(pp, sizeof pp, "%s.prev", p);
    CHECK(lordlog_cap(p, 100) == 0, "missing: nothing to do");
    int fd = lordlog_open(p);
    CHECK(fd >= 0 && mode_of(p) == 0600, "opened 0600: %o", mode_of(p));
    char line[64];
    for (int i = 0; i < 100; i++) {                  /* 100 lines of 20 bytes */
        snprintf(line, sizeof line, "line %03d xxxxxxxxxx\n", i);
        if (write(fd, line, strlen(line)) < 0) break;
    }
    CHECK(size_of(p) == 2000, "size %lld", (long long)size_of(p));
    CHECK(lordlog_cap(p, 5000) == 0 && size_of(p) == 2000 && access(p1, F_OK), "below the cap: untouched");
    CHECK(lordlog_cap(p, 1000) == 1, "capped");
    CHECK(size_of(p) == 0, "emptied: %lld", (long long)size_of(p));
    char *old = slurp(p1);
    CHECK(old && strlen(old) <= 1000 && strlen(old) >= 980 && !strncmp(old, "line 05", 7) && strstr(old, "line 099"),
          ".old has the newest part from a line start: %.20s (%zu)", old ? old : "", old ? strlen(old) : 0);
    /* a writer holding it with O_APPEND goes on at the start */
    if (write(fd, "after\n", 6) != 6) {}
    CHECK(size_of(p) == 6, "append after cap: %lld", (long long)size_of(p));
    close(fd);
    /* open caps a big one first */
    put(p, "");
    fd = open(p, O_WRONLY | O_APPEND);
    for (int i = 0; i < 1100; i++) if (write(fd, "0123456789abcde\n", 16) < 0) break;  /* 17.6 KB */
    close(fd);
    CHECK(lordlog_cap(p, 16 * 1024) == 1 && size_of(p) == 0, "cap at 16 KB");
    CHECK(access(pp, F_OK), "the cap never writes .prev");
    /* the previous session's .prev survives a cap of this session's file */
    put(p, "the previous session\n");
    lordlog_rotate(p);
    put(p, "");
    fd = open(p, O_WRONLY | O_APPEND);
    for (int i = 0; i < 200; i++) if (write(fd, "this session xx\n", 16) < 0) break;
    close(fd);
    CHECK(lordlog_cap(p, 1000) == 1, "capped again");
    char *pv = slurp(pp);
    CHECK(pv && !strcmp(pv, "the previous session\n"), "the previous session is kept: %.30s", pv ? pv : "");
    char *od = slurp(p1);
    CHECK(od && strstr(od, "this session xx\n") && !strstr(od, "previous"), "the older part in .old");
    /* symlinks are never followed */
    char target[PATH_MAX], lp[PATH_MAX];
    snprintf(target, sizeof target, "%s/cap-target", T);
    snprintf(lp, sizeof lp, "%s/link.log", T);
    put(target, "0123456789012345678901234567890123456789\n");
    CHECK(!symlink(target, lp), "link");
    CHECK(lordlog_cap(lp, 10) < 0 && size_of(target) == 41, "cap refuses a symlink");
    CHECK(lordlog_open(lp) < 0 && size_of(target) == 41, "open refuses a symlink");
    char fifo[PATH_MAX];
    snprintf(fifo, sizeof fifo, "%s/fifo.log", T);
    CHECK(!mkfifo(fifo, 0600) && lordlog_open(fifo) < 0, "open refuses a fifo");
    /* rotation: the previous one as .prev, an empty one is not rotated */
    char r[PATH_MAX], r1[PATH_MAX + 8];
    snprintf(r, sizeof r, "%s/rot.log", T);
    snprintf(r1, sizeof r1, "%s.prev", r);
    put(r, "previous session\n");
    lordlog_rotate(r);
    CHECK(access(r, F_OK) && !strcmp(slurp(r1) ? slurp(r1) : "", "previous session\n"), "rotated");
    put(r, "");
    lordlog_rotate(r);
    CHECK(!access(r, F_OK) && !strcmp(slurp(r1) ? slurp(r1) : "", "previous session\n"), "an empty one stays");
    unlink(r);
    CHECK(!symlink(target, r), "rot link");
    lordlog_rotate(r);
    CHECK(size_of(target) == 41 && !strcmp(slurp(r1) ? slurp(r1) : "", "previous session\n"), "a symlink is not rotated");
    unlink(r);
    /* three generations: .prev, .prev2, .prev3, newest first; a fourth session pushes the oldest out */
    char g[PATH_MAX];
    snprintf(g, sizeof g, "%s/gen.log", T);
    const char *ext[] = { ".prev", ".prev2", ".prev3", ".prev4" };
    char gp[4][PATH_MAX + 8];
    for (int i = 0; i < 4; i++) snprintf(gp[i], sizeof gp[i], "%s%s", g, ext[i]);
    put(g, "session 1\n");
    lordlog_rotate(g);
    CHECK(!strcmp(slurp(gp[0]) ? slurp(gp[0]) : "", "session 1\n") && access(gp[1], F_OK), "one generation");
    for (int k = 2; k <= 4; k++) {
        char t[32];
        snprintf(t, sizeof t, "session %d\n", k);
        put(g, t);
        lordlog_rotate(g);
    }
    CHECK(!strcmp(slurp(gp[0]) ? slurp(gp[0]) : "", "session 4\n") && !strcmp(slurp(gp[1]) ? slurp(gp[1]) : "", "session 3\n") &&
          !strcmp(slurp(gp[2]) ? slurp(gp[2]) : "", "session 2\n") && access(gp[3], F_OK) && access(g, F_OK),
          "three generations, newest first, the oldest dropped");
    put(g, "");
    lordlog_rotate(g);
    CHECK(!strcmp(slurp(gp[0]) ? slurp(gp[0]) : "", "session 4\n"), "an empty session doesn't push the others");
    /* a link where .prev2 was: renamed as a name (never followed), its target untouched */
    unlink(gp[1]);
    CHECK(!symlink(target, gp[1]), "gen link");
    put(g, "session 5\n");
    lordlog_rotate(g);
    struct stat ls;
    CHECK(size_of(target) == 41 && !lstat(gp[2], &ls) && S_ISLNK(ls.st_mode) && !strcmp(slurp(gp[1]) ? slurp(gp[1]) : "", "session 4\n"),
          "a link is moved as a name, not followed");
}

static void test_format(void) {
    char sub[64];
    const char *msg;
    CHECK(lordlog_subsystem("xwayland: started", "compositor", sub, sizeof sub, &msg) == 1 && !strcmp(sub, "xwayland") && !strcmp(msg, "started"),
          "prefix: %s / %s", sub, msg);
    CHECK(lordlog_subsystem("lord-sessiond[123]: new session", "x", sub, sizeof sub, &msg) == 1 && !strcmp(sub, "lord-sessiond[123]") &&
          !strcmp(msg, "new session"), "pid: %s", sub);
    CHECK(lordlog_subsystem("no prefix here", "compositor", sub, sizeof sub, &msg) == 0 && !strcmp(sub, "compositor") &&
          !strcmp(msg, "no prefix here"), "none");
    CHECK(lordlog_subsystem("https://example.org: down", "c", sub, sizeof sub, &msg) == 0, "an URL is not one");
    CHECK(lordlog_subsystem("Error: boom", "c", sub, sizeof sub, &msg) == 0 && !strcmp(sub, "c"), "a level word is not one");
    CHECK(lordlog_subsystem("js:", "c", sub, sizeof sub, &msg) == 1 && !strcmp(sub, "js") && !*msg, "empty message");
    CHECK(lordlog_subsystem("a very long name that goes on: x", "c", sub, sizeof sub, &msg) == 0, "spaces");
    CHECK(lordlog_subsystem("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa: x", "c", sub, sizeof sub, &msg) == 0, "too long");
    char tiny[4];
    CHECK(lordlog_subsystem("xwayland: x", "c", tiny, sizeof tiny, &msg) == 0, "doesn't fit");
    CHECK(!strcmp(lordlog_level("could not open the card"), "WARN"), "warn");
    CHECK(!strcmp(lordlog_level("start failed: no such file"), "ERROR"), "error");
    CHECK(!strcmp(lordlog_level("TypeError: x is undefined"), "ERROR"), "a JS exception");
    CHECK(!strcmp(lordlog_level("Segfault in thread"), "ERROR"), "case");
    CHECK(!strcmp(lordlog_level("ready"), "INFO"), "info");
    CHECK(!strcmp(lordlog_level("terrorist"), "INFO"), "word start only");
    char out[256];
    size_t n = lordlog_format(out, sizeof out, 1762876436.5, "INFO", "xwayland", "started");
    int y, mo, d, h, mi, s, ms, oh, om;
    char sign, lv[8], rest[64];
    CHECK(n == strlen(out) && out[n - 1] == '\n', "newline");
    CHECK(sscanf(out, "%4d-%2d-%2dT%2d:%2d:%2d.%3d%c%2d:%2d %7s %63[^\n]", &y, &mo, &d, &h, &mi, &s, &ms, &sign, &oh, &om, lv, rest) == 12 &&
          y == 2025 && ms == 500 && (sign == '+' || sign == '-') && !strcmp(lv, "INFO") && !strcmp(rest, "xwayland: started"), "shape: %s", out);
    char small[16];
    n = lordlog_format(small, sizeof small, 0, "INFO", "x", "a long message that does not fit");
    CHECK(n == 15 && small[14] == '\n' && !small[15], "cut with a newline: %zu", n);
}

/* lord-server's session start in a child: its stderr through the lord-log child into the files */
static void session_once(const char *home, const char *a, const char *b, int flood_mb) {
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) {
        setenv("HOME", home, 1);
        char root[PATH_MAX];
        snprintf(root, sizeof root, "%s/no-such-root", T);
        lordlog_root = root;                        /* never the machine's real /var/log/lordos */
        if (lordlog_session_start()) _exit(2);
        fprintf(stderr, "lord-server: %s\n", a);
        fprintf(stderr, "js: TypeError: %s\n    at f (theme.js:1)\n", b);
        fprintf(stderr, "an error without a prefix failed\n");
        printf("stdout line\n");
        fflush(stdout);
        char big[10000];
        memset(big, 'z', sizeof big - 1);
        big[sizeof big - 1] = 0;
        fprintf(stderr, "%s\n", big);
        /* a noisy session: past the 16 MB cap, through the lord-log child */
        for (long i = 0; i < (long)flood_mb * 16384; i++) fprintf(stderr, "flood: %060ld\n", i);
        fprintf(stderr, "no newline at the end");
        fflush(stderr);                             /* _exit does not flush a line-buffered stderr */
        _exit(0);
    }
    int st = 0;
    waitpid(pid, &st, 0);
    CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0, "session child: %d", st);
}

static int wait_for(const char *p, const char *text) {
    for (int i = 0; i < 500; i++) {
        char *s = slurp_tail(p);
        if (s && strstr(s, text)) return 1;
        struct timespec ts = { 0, 10 * 1000 * 1000 };
        nanosleep(&ts, NULL);
    }
    return 0;
}

static void test_session(void) {
    char home[PATH_MAX], comp[PATH_MAX * 2], shell[PATH_MAX * 2], comp1[PATH_MAX * 2 + 8], app[PATH_MAX * 2];
    snprintf(home, sizeof home, "%s/s-home", T);
    mkdir(home, 0700);
    snprintf(comp, sizeof comp, "%s/.cache/lordos/compositor.log", home);
    snprintf(shell, sizeof shell, "%s/.cache/lordos/shell.log", home);
    snprintf(comp1, sizeof comp1, "%s.prev", comp);
    session_once(home, "first session", "one", 0);
    CHECK(wait_for(comp, "no newline at the end"), "first written");
    char *c = slurp(comp);
    CHECK(c && strstr(c, " INFO  lord-server: first session\n"), "stamped with its subsystem:\n%s", c ? c : "");
    CHECK(c && strstr(c, " ERROR compositor: an error without a prefix failed\n"), "default subsystem, level");
    CHECK(c && strstr(c, " compositor: stdout line\n"), "stdout too");
    CHECK(c && !strstr(c, "TypeError"), "the shell's lines are not here");
    CHECK(c && strstr(c, "zzzzzzzz") && strstr(c, " compositor: no newline at the end\n"), "long line and the last bytes");
    CHECK(wait_for(shell, "theme.js"), "shell written");
    char *s = slurp(shell);
    CHECK(s && strstr(s, " js: TypeError: one\n") && strstr(s, " js:     at f (theme.js:1)\n"), "shell with its stack:\n%s", s ? s : "");
    CHECK(mode_of(comp) == 0600 && mode_of(shell) == 0600, "0600");
    /* the next session keeps this one as .prev */
    session_once(home, "second session", "two", 0);
    CHECK(wait_for(comp, "second session"), "second written");
    c = slurp(comp);
    CHECK(c && !strstr(c, "first session"), "new file");
    char *c1 = slurp(comp1);
    CHECK(c1 && strstr(c1, "first session"), "previous session kept as .prev");
    /* a third, noisy one (18 MB of lines): its older part goes to .old, the second session stays in .prev */
    char comp_old[PATH_MAX * 2 + 8];
    snprintf(comp_old, sizeof comp_old, "%s.old", comp);
    session_once(home, "third session", "three", 18);
    CHECK(wait_for(comp, "no newline at the end"), "third written");
    c1 = slurp(comp1);
    CHECK(c1 && strstr(c1, "second session") && !strstr(c1, "flood"), "a noisy session keeps the previous one in .prev");
    CHECK(size_of(comp_old) > 0 && size_of(comp) < LORDLOG_CAP, "its overflow in .old: %lld, %lld",
          (long long)size_of(comp_old), (long long)size_of(comp));
    /* lordlog_path: apps/ and web/ under the same folder, names sanitized */
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) {
        setenv("HOME", home, 1);
        char root[PATH_MAX];
        snprintf(root, sizeof root, "%s/no-such-root", T);
        lordlog_root = root;
        char p[PATH_MAX];
        int ok = !lordlog_path("apps", "../evil app", p, sizeof p) && strstr(p, "/.cache/lordos/apps/_._evil_app.log") &&
                 !lordlog_path("web", "gmail-default", p, sizeof p) && strstr(p, "/.cache/lordos/web/gmail-default.log") &&
                 !lordlog_path(NULL, "xwayland", p, sizeof p) && strstr(p, "/.cache/lordos/xwayland.log") &&
                 lordlog_path("../x", "a", p, sizeof p) && !lordlog_dir_is_system();
        _exit(ok ? 0 : 1);
    }
    int st = 0;
    waitpid(pid, &st, 0);
    CHECK(WIFEXITED(st) && !WEXITSTATUS(st), "lordlog_path");
    snprintf(app, sizeof app, "%s/.cache/lordos/apps", home);
    CHECK(mode_of(app) == 0700, "apps/ 0700: %o", mode_of(app));
}

/* a helper writes to the same log while the shell does: every line stays whole and in its own file. lord-server has
 * already printed something by then, which left stderr with glibc's one-byte buffer: each line went out as its first
 * letter and then the rest, a helper's line got in between, and "s: theme ... loaded" was filed in compositor.log */
static void test_beside_a_helper(void) {
    enum { N = 700 };                       /* both files under what slurp() reads (64 KB) */
    char home[PATH_MAX], comp[PATH_MAX * 2], shell[PATH_MAX * 2];
    snprintf(home, sizeof home, "%s/h-home", T);
    mkdir(home, 0700);
    snprintf(comp, sizeof comp, "%s/.cache/lordos/compositor.log", home);
    snprintf(shell, sizeof shell, "%s/.cache/lordos/shell.log", home);
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) {
        setenv("HOME", home, 1);
        char root[PATH_MAX];
        snprintf(root, sizeof root, "%s/no-such-root", T);
        lordlog_root = root;
        fprintf(stderr, "lordlog-test: a line before the session's log\n");
        if (lordlog_session_start()) _exit(2);
        pid_t h = fork();
        if (h == 0) {
            static const char l[] = "sandbox-helper[x]: beside the shell\n";
            for (int i = 0; i < N; i++) if (write(2, l, sizeof l - 1) < 0) _exit(1);
            _exit(0);
        }
        for (int i = 0; i < N; i++) fprintf(stderr, "js: theme %d loaded\n", i);
        int st = 0;
        waitpid(h, &st, 0);
        fprintf(stderr, "js: the end\nlord-server: the end\n");
        _exit(st ? 1 : 0);
    }
    int st = 0;
    waitpid(pid, &st, 0);
    CHECK(WIFEXITED(st) && !WEXITSTATUS(st), "a session with a helper: %d", st);
    CHECK(wait_for(comp, "lord-server: the end"), "both written");
    int whole = 0;
    for (char *p = slurp(shell); p && (p = strstr(p, " js: theme ")); p++) whole++;
    CHECK(whole == N, "every line of the shell in shell.log, whole: %d of %d", whole, N);
    char *c = slurp(comp);
    CHECK(c && !strstr(c, "theme "), "none of them in compositor.log");
}

/* an isolated app's output: copied as is through lord-log and capped while it writes */
static void test_app(void) {
    char home[PATH_MAX], log[PATH_MAX * 2], old[PATH_MAX * 2 + 8];
    snprintf(home, sizeof home, "%s/app-home", T);
    mkdir(home, 0700);
    snprintf(log, sizeof log, "%s/.cache/lordos/apps/t.app.log", home);
    snprintf(old, sizeof old, "%s.old", log);
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) {
        setenv("HOME", home, 1);
        char root[PATH_MAX];
        snprintf(root, sizeof root, "%s/no-such-root", T);
        lordlog_root = root;
        char p[PATH_MAX];
        if (lordlog_path("apps", "t.app", p, sizeof p)) _exit(2);
        if (!lordlog_app_start("apps", "t.app")) _exit(3);          /* stderr is not that file: nothing */
        int fd = lordlog_open(p);
        if (fd < 0 || dup2(fd, 2) < 0) _exit(4);
        close(fd);
        if (lordlog_app_start("apps", "t.app")) _exit(5);
        struct stat a, b;
        if (fstat(2, &a) || stat(p, &b) || S_ISREG(a.st_mode)) _exit(6);   /* stderr is now the pipe */
        char line[100];
        memset(line, 'q', sizeof line - 1);
        line[sizeof line - 1] = '\n';
        for (int i = 0; i < 19 * 10486; i++) if (write(2, line, sizeof line) < 0) _exit(7);   /* about 19 MB */
        if (write(2, "raw: last line\n", 15) != 15) _exit(8);
        _exit(0);
    }
    int st = 0;
    waitpid(pid, &st, 0);
    CHECK(WIFEXITED(st) && !WEXITSTATUS(st), "app child: %d", WEXITSTATUS(st));
    CHECK(wait_for(log, "raw: last line\n"), "the app's lines copied as is");
    char *t = slurp_tail(log);
    CHECK(t && !strstr(t, " INFO ") && !strstr(t, "app: raw"), "not stamped");
    CHECK(size_of(log) < LORDLOG_CAP && size_of(old) > LORDLOG_CAP - (1 << 20) && size_of(old) <= LORDLOG_CAP + (2 << 20),
          "capped while it writes: %lld, .old %lld", (long long)size_of(log), (long long)size_of(old));
}

/* lord-web's log (lordlog_stamp_start): its own lines and WebKit's, stamped, each with its subsystem; a line longer
 * than the stamper's buffer is cut, not lost with the rest */
static void test_stamp(void) {
    char home[PATH_MAX], log[PATH_MAX * 2];
    snprintf(home, sizeof home, "%s/web-home", T);
    mkdir(home, 0700);
    snprintf(log, sizeof log, "%s/.cache/lordos/web/whatsapp-personal.log", home);
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) {
        setenv("HOME", home, 1);
        char root[PATH_MAX];
        snprintf(root, sizeof root, "%s/no-such-root", T);
        lordlog_root = root;
        char p[PATH_MAX];
        if (lordlog_path("web", "whatsapp-personal", p, sizeof p)) _exit(2);
        if (!lordlog_stamp_start("web", "whatsapp-personal", "webkit")) _exit(3);   /* stderr is not that file */
        int fd = lordlog_open(p);
        if (fd < 0 || dup2(fd, 2) < 0) _exit(4);
        close(fd);
        lordlog_write(2, "INFO", "webapps", "starting lord-web --app whatsapp --profile personal");   /* webmgr's */
        if (!lordlog_stamp_start("web", "whatsapp-personal", "bad name/")) _exit(5);
        if (lordlog_stamp_start("web", "whatsapp-personal", "webkit")) _exit(6);
        struct stat a;
        if (fstat(2, &a) || S_ISREG(a.st_mode)) _exit(7);
        fprintf(stderr, "lord-web: WebKit says the page stopped responding\n");
        fprintf(stderr, "** (WPEWebProcess:2): WARNING **: 18:22:03.713: something odd\n");
        fprintf(stderr, "[OpenH264] this = 0x0, Info:CWelsDecoder::init_decoder\n");
        static char big[20000];
        memset(big, 'z', sizeof big - 2);
        big[sizeof big - 2] = '\n';
        if (write(2, big, sizeof big - 1) < 0) _exit(8);
        fprintf(stderr, "lord-web: the page responds again after 4.2 s\n");
        _exit(0);
    }
    int st = 0;
    waitpid(pid, &st, 0);
    CHECK(WIFEXITED(st) && !WEXITSTATUS(st), "stamp child: %d", WEXITSTATUS(st));
    CHECK(wait_for(log, "lord-web: the page responds again after 4.2 s\n"), "the last line came");
    char *t = slurp_tail(log);
    CHECK(t && strstr(t, " INFO  webapps: starting lord-web"), "webmgr's start line kept");
    CHECK(t && strstr(t, " WARN  lord-web: WebKit says the page stopped responding\n"), "lord-web's own line stamped, a warning");
    CHECK(t && strstr(t, " WARN  webkit: ** (WPEWebProcess:2): WARNING **: 18:22:03.713: something odd\n"), "WebKit's line, as webkit");
    CHECK(t && strstr(t, " INFO  webkit: [OpenH264] this = 0x0"), "GStreamer's line, as webkit");
    int stamped = 0, unstamped = 0;
    for (char *l = t; l && *l;) {
        char *e = strchr(l, '\n');
        if (!e) break;
        if (e - l > 30 && l[4] == '-' && l[10] == 'T' && l[19] == '.') stamped++;
        else unstamped++;
        CHECK(e - l < 8192 + 200, "a line cut to the buffer: %ld", (long)(e - l));
        l = e + 1;
    }
    CHECK(stamped >= 7 && !unstamped, "every line stamped: %d, %d not", stamped, unstamped);
}

int main(void) {
    snprintf(T, sizeof T, "%s/lordlog-test.XXXXXX", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
    if (!mkdtemp(T)) { perror("mkdtemp"); return 1; }
    umask(022);
    test_names();
    test_prepare();
    test_user_dir();
    test_cap_rotate();
    test_app();
    test_stamp();
    test_format();
    test_session();
    test_beside_a_helper();
    if (!getenv("LORDLOG_TEST_KEEP")) sh("rm -rf '%s'", T);
    printf("lordlog-test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
