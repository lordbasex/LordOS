/* fssave_test.c — saving a file on a worker (fsasync.c FSA_WRITE, fsops.c fsops_write_at) against a slow disk, a folder that changes
 * under it and the end of the session. The slow disk is a hook that holds a request on its worker, or one inside the write itself.
 * OLD_API (by hand): only what the code before 2026-12-25 could be asked, to see it fail there. */
#include "fsasync.h"
#include "fsops.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "timescale.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static char H[200], err[256];
static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }

static pthread_mutex_t gmu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t gcv = PTHREAD_COND_INITIALIZER;
static int gate_open, held, most_held;
static void hook(int op, const char *path) {
    (void)op;
    if (!strstr(path, "/slow")) return;
    pthread_mutex_lock(&gmu);
    if (++held > most_held) most_held = held;
    while (!gate_open) pthread_cond_wait(&gcv, &gmu);
    held--;
    pthread_mutex_unlock(&gmu);
}
static void gate(int open) { pthread_mutex_lock(&gmu); gate_open = open; if (!open) most_held = 0; pthread_cond_broadcast(&gcv); pthread_mutex_unlock(&gmu); }
static int most(void) { pthread_mutex_lock(&gmu); int n = most_held; pthread_mutex_unlock(&gmu); return n; }
static void until_held(int n) {
    for (int k = 0; k < 400; k++) {
        pthread_mutex_lock(&gmu);
        int h = held;
        pthread_mutex_unlock(&gmu);
        if (h >= n) return;
        usleep(5000);
    }
}

#define MAXR 512
static char *answer[MAXR + 1];
static int order[MAXR + 1], norder;
static void reply(void *ud, int req, const char *json) {
    (void)ud;
    if (req > 0 && req <= MAXR) { free(answer[req]); answer[req] = strdup(json); order[req] = ++norder; }
}
static const char *wait_for(int req, double ms) {
    double end = now_ms() + ms * test_time_scale();
    while (req > 0 && req <= MAXR && !answer[req] && now_ms() < end) {
        struct pollfd p = { fsasync_fd(), POLLIN, 0 };
        if (poll(&p, 1, 20) > 0) fsasync_dispatch(reply, NULL);
    }
    return req > 0 && req <= MAXR ? answer[req] : NULL;
}
static int has(const char *json, const char *s) { return json && strstr(json, s) != NULL; }
static const char *at(const char *rel) { static char p[4][400]; static int i; i = (i + 1) % 4; snprintf(p[i], sizeof p[i], "%s/%s", H, rel); return p[i]; }
static int save(const char *rel, const char *text) { err[0] = 0; return fsasync_submit_write(at(rel), text, strlen(text), err, sizeof err); }
static int there(const char *rel) { struct stat st; return !lstat(at(rel), &st); }
static int holds(const char *rel, const char *text) {
    char b[256] = "";
    FILE *f = fopen(at(rel), "r");
    if (!f) return 0;
    b[fread(b, 1, sizeof b - 1, f)] = 0;
    fclose(f);
    return !strcmp(b, text);
}
static int left_over(const char *rel) {          /* a temporary file that stayed */
    char cmd[600];
    snprintf(cmd, sizeof cmd, "test -n \"$(find '%s' -name '.lordos-*' 2>/dev/null)\"", at(rel));
    return !system(cmd);
}

#ifndef OLD_API
static int slow_step;
static void step_slow(const char *s) { if (slow_step && !strcmp(s, "sync")) usleep(400 * 1000); }
static void step_swap(const char *s) {           /* right after the rules were asked: the name leads to a protected folder now */
    if (strcmp(s, "open")) return;
    if (rename(at("swap"), at("swap-old")) || symlink(at(".config/autostart"), at("swap"))) perror("swap");
}

/* ---- the file a helper fills (FSA_MAKE), its end (FSA_KEEP) and a read (FSA_READ) ---- */
static FsaMade got[MAXR + 1];
static char *text_got[MAXR + 1];
static size_t len_got[MAXR + 1];
static int whose[MAXR + 1];
static int take;                                /* whether the answer's file is taken */
static void ended(void *ud, FsaResult *r) {
    (void)ud;
    reply(NULL, r->req, r->json);
    whose[r->req] = r->origin;
    if (r->made && take) { got[r->req] = *r->made; *r->made = (FsaMade){ .fd = -1, .dirfd = -1 }; }
    if (r->data) { text_got[r->req] = malloc(r->len + 1); memcpy(text_got[r->req], r->data, r->len); len_got[r->req] = r->len; }
}
static int make(const char *rel, int how) { err[0] = 0; return fsasync_submit_make(at(rel), how, 7, ended, NULL, err, sizeof err); }
static int rd(const char *rel, int as) { err[0] = 0; return fsasync_submit_read(at(rel), as, 3, ended, NULL, err, sizeof err); }
static int keep(const FsaMade *m, int ok, int over) { return fsasync_submit_keep(m->tmp, m->real, ok, over, ended, NULL, err, sizeof err); }
static void forget(FsaMade *m) { if (m->fd >= 0) close(m->fd); if (m->dirfd >= 0) close(m->dirfd); free(m->real); free(m->tmp); *m = (FsaMade){ .fd = -1, .dirfd = -1 }; }
static int put(FsaMade *m, const char *t) { return write(m->fd, t, strlen(t)) == (ssize_t)strlen(t); }
static int mode_of(const char *rel) { struct stat st; return lstat(at(rel), &st) ? -1 : (int)(st.st_mode & 0777); }
#define OKAY(r) has(wait_for(r, 3000), "\"ok\":true")
/* everything a drop asked for is done: it has no answer */
static void settled(void) { CHECK(fsasync_finish(9000) == 0); while (fsasync_dispatch(reply, NULL)) { } }

static void make_tests(void) {
    int a, b, c;
    take = 1;
    /* each kind: how it is made, and what is there already */
    a = make("fast/m1", FSO_NEW);
    CHECK(OKAY(a) && got[a].fd > 0 && got[a].made && !got[a].tmp && whose[a] == 7 && !strcmp(got[a].real, at("fast/m1")) && put(&got[a], "new") && holds("fast/m1", "new"));
    CHECK((fcntl(got[a].fd, F_GETFD) & FD_CLOEXEC) && mode_of("fast/m1") == 0644);
    forget(&got[a]);
    CHECK(has(wait_for(make("fast/m1", FSO_NEW), 3000), "fs.exists") && has(wait_for(make("fast/m1", FSO_PRIVATE), 3000), "fs.exists"));
    CHECK(has(wait_for(make("fast/m1", FSO_PART), 3000), "fs.exists") && holds("fast/m1", "new"));
    a = make("fast/m2", FSO_PRIVATE);
    CHECK(OKAY(a) && mode_of("fast/m2") == 0600);
    forget(&got[a]);
    a = make("fast/m1", FSO_OVER);
    CHECK(OKAY(a) && !got[a].made && holds("fast/m1", "") && put(&got[a], "over") && holds("fast/m1", "over") && mode_of("fast/m1") == 0644);
    forget(&got[a]);
    a = make("fast/m3", FSO_KIT);
    CHECK(OKAY(a) && got[a].made && mode_of("fast/m3") == 0600);
    forget(&got[a]);
    CHECK(!mkdir(at("Cloud"), 0755) && !mkdir(at("Cloud/acc"), 0755));
    CHECK(has(wait_for(make("Cloud/acc/kit", FSO_KIT), 3000), "cloud.kitInCloud") && !there("Cloud/acc/kit"));
    CHECK(make(".config/autostart/kit", FSO_KIT) < 0 && !strcmp(err, "cloud.kitProtected"));
    /* never through a link, nor into something that isn't a file */
    CHECK(!symlink(at("fast/m2"), at("fast/link")) && !mkfifo(at("fast/fifo"), 0600));
    for (int how = FSO_NEW; how <= FSO_KIT; how++) CHECK(has(wait_for(make("fast/link", how), 3000), "\"error\"") && has(wait_for(make("fast/fifo", how), 3000), "\"error\""));
    CHECK(has(wait_for(make("fast", FSO_OVER), 3000), "\"error\""));
    /* what lord.fs.write refuses is refused */
    CHECK(make(".config/autostart/x.desktop", FSO_NEW) < 0 && !strcmp(err, "fs.protected"));
    CHECK(fsasync_submit_make("/etc/x", FSO_NEW, 0, ended, NULL, err, sizeof err) < 0 && !strcmp(err, "fs.outsideHome"));
    CHECK(make("fast/m9", 0) < 0 && make("fast/m9", 99) < 0 && !there("fast/m9"));
    /* also when the folder became a protected one while it waited, and when it went away */
    CHECK(!mkdir(at("slow-prot"), 0755) && !mkdir(at("slow-away"), 0755));
    gate(0);
    a = make("slow-prot/x.desktop", FSO_NEW);
    b = make("slow-away/x", FSO_PART);
    until_held(1);
    CHECK(!rename(at(".config/autostart"), at("auto-old")) && !rename(at("slow-prot"), at(".config/autostart")));
    CHECK(!rmdir(at("slow-away")) && !mkdir(at("slow-away"), 0755));
    gate(1);
    CHECK(has(wait_for(a, 3000), "fs.protected") && !there(".config/autostart/x.desktop"));
    CHECK(has(wait_for(b, 3000), "ENODEV") && !left_over("slow-away"));
    CHECK(!rename(at(".config/autostart"), at("slow-prot")) && !rename(at("auto-old"), at(".config/autostart")));

    /* a temporary file beside it, and its end */
    a = make("fast/p1", FSO_PART);
    CHECK(OKAY(a) && got[a].tmp && !there("fast/p1") && put(&got[a], "whole"));
    b = keep(&got[a], 1, 0);
    CHECK(OKAY(b) && holds("fast/p1", "whole") && !left_over("fast"));
    forget(&got[a]);
    a = make("fast/p2", FSO_PART);
    CHECK(OKAY(a) && OKAY(keep(&got[a], 0, 0)) && !there("fast/p2") && !left_over("fast"));
    forget(&got[a]);
    a = make("fast/p3", FSO_PART);              /* the name was taken meanwhile: it stays as it is */
    CHECK(OKAY(a) && put(&got[a], "late") && OKAY(save("fast/p3", "first")));
    CHECK(has(wait_for(keep(&got[a], 1, 0), 3000), "\"error\"") && holds("fast/p3", "first") && !left_over("fast"));
    forget(&got[a]);
    a = make("fast/p3", FSO_PART_OVER);
    CHECK(OKAY(a) && put(&got[a], "said") && holds("fast/p3", "first") && OKAY(keep(&got[a], 1, 1)) && holds("fast/p3", "said") && !left_over("fast"));
    forget(&got[a]);
    CHECK(fsasync_submit_keep(at("fast/.x.part"), at("slow/x"), 1, 0, ended, NULL, err, sizeof err) < 0);

    /* written whole on the worker: the caller's file is closed, and what couldn't be written leaves nothing */
    int src = open(at("fast"), O_TMPFILE | O_RDWR, 0600);
    CHECK(src > 0 && write(src, "0123456789", 10) == 10);
    a = fsasync_submit_fill(at("fast/f1"), dup(src), 10, 7, ended, NULL, err, sizeof err);
    CHECK(OKAY(a) && got[a].fd <= 0 && holds("fast/f1", "0123456789"));
    b = fsasync_submit_fill(at("fast/f1"), dup(src), 10, 7, ended, NULL, err, sizeof err);
    c = fsasync_submit_fill(at("fast/f2"), dup(src), 20, 7, ended, NULL, err, sizeof err);
    CHECK(has(wait_for(b, 3000), "fs.exists") && holds("fast/f1", "0123456789") && has(wait_for(c, 3000), "\"error\""));
    settled();
    CHECK(!there("fast/f2"));
    close(src);

    /* asking doesn't wait for the disk, and saves and files to one name go in the order they were asked */
    gate(0);
    double t0 = now_ms();
    a = make("slow/o1", FSO_OVER);
    b = save("slow/o1", "after");
    int d = save("slow/o2", "before");
    c = make("slow/o2", FSO_NEW);
    CHECK(a > 0 && b > 0 && c > 0 && now_ms() - t0 < 100 * test_time_scale() && fsasync_pending() == 4);
    until_held(2);
    gate(1);
    CHECK(OKAY(a) && OKAY(b) && order[a] < order[b] && holds("slow/o1", "after"));
    CHECK(OKAY(d) && has(wait_for(c, 3000), "fs.exists") && holds("slow/o2", "before"));
    CHECK(put(&got[a], "lost") && holds("slow/o1", "after"));       /* the helper of the older one writes to the file that was replaced */
    forget(&got[a]);

    /* cancelled while it waits: nothing is made, and what is there isn't emptied */
    CHECK(OKAY(save("slow/c1", "mine")));
    gate(0);
    a = make("slow/c1", FSO_OVER);
    b = make("slow/c2", FSO_PART);
    until_held(1);
    fsasync_cancel(a);
    fsasync_cancel(b);
    gate(1);
    CHECK(has(wait_for(a, 3000), "ECANCELED") && has(wait_for(b, 3000), "ECANCELED") && holds("slow/c1", "mine") && !there("slow/c2") && !left_over("slow"));
    /* after it was made, and nobody takes it: it goes; but not a file that was put there since, nor one that was there before */
    take = 0;
    a = make("fast/n1", FSO_NEW);
    CHECK(fsasync_finish(0) >= 0);
    b = make("fast/n2", FSO_PART);
    c = make("fast/m1", FSO_OVER);
    CHECK(OKAY(b) && OKAY(c) && answer[a]);
    settled();
    CHECK(!there("fast/n1") && !there("fast/n2") && there("fast/m1") && !left_over("fast"));
    take = 1;
    a = make("fast/n3", FSO_NEW);
    CHECK(OKAY(a) && !unlink(at("fast/n3")) && OKAY(save("fast/n3", "another")));
    fsasync_drop(&got[a]);
    settled();
    CHECK(got[a].fd == -1 && holds("fast/n3", "another"));

    /* the end of the session: one that waits isn't made, one that was and has no taker goes, one that is written whole is waited for */
    src = open(at("fast"), O_TMPFILE | O_RDWR, 0600);
    CHECK(src > 0 && write(src, "kept", 4) == 4);
    take = 0;
    a = make("fast/e1", FSO_NEW);
    for (int i = 0; i < 400 && !there("fast/e1"); i++) usleep(5000);
    CHECK(there("fast/e1"));
    gate(0);
    b = make("slow/e2", FSO_NEW);
    c = fsasync_submit_fill(at("slow/e3"), src, 4, 7, ended, NULL, err, sizeof err);
    until_held(2);
    CHECK(fsasync_finish(50) == 2);
    gate(1);
    CHECK(fsasync_finish(9000) == 0 && !there("fast/e1") && !there("slow/e2") && holds("slow/e3", "kept"));
    CHECK(has(wait_for(a, 3000), "ECANCELED") && has(wait_for(b, 3000), "ECANCELED") && OKAY(c));

    /* reading: the bytes as they are, the same refusals as lord.fs.read */
    char *big = malloc(300000);
    for (int i = 0; i < 300000; i++) big[i] = (char)(i * 7 + i / 251);
    CHECK(has(wait_for(fsasync_submit_write(at("fast/r1"), big, 300000, err, sizeof err), 3000), "\"ok\":true"));
    a = rd("fast/r1", FSR_BINARY);
    CHECK(OKAY(a) && whose[a] == 3 && len_got[a] == 300000 && !memcmp(text_got[a], big, 300000));
    free(big);
    a = fsasync_submit_read("/proc/self/status", FSR_TEXT, 0, ended, NULL, err, sizeof err);     /* says 0 bytes and has more */
    CHECK(!OKAY(a) || (len_got[a] > 100 && !memcmp(text_got[a], "Name:", 5)));
    a = rd("fast/r0", FSR_TEXT);
    CHECK(has(wait_for(a, 3000), "\"error\"") && !text_got[a]);
    CHECK(has(wait_for(rd("fast", FSR_TEXT), 3000), "fs.notFile") && has(wait_for(rd("fast/fifo", FSR_TEXT), 3000), "fs.notFile"));
    static const char *const ime[] = { ".local", ".local/share", ".local/share/lordos", ".local/share/lordos/ime" };
    for (int i = 0; i < 4; i++) mkdir(at(ime[i]), 0755);
    int l = open(at(".local/share/lordos/ime/learned"), O_WRONLY | O_CREAT, 0600);
    CHECK(l >= 0 && write(l, "secret", 6) == 6 && !close(l));
    CHECK(has(wait_for(rd(".local/share/lordos/ime/learned", FSR_TEXT), 3000), "fs.outsideHome"));
    l = open(at("fast/r2"), O_WRONLY | O_CREAT, 0600);
    CHECK(l >= 0 && !ftruncate(l, FSA_READ_MAX + 1) && has(wait_for(rd("fast/r2", FSR_TEXT), 3000), "fs.tooLarge"));
    CHECK(!ftruncate(l, FSA_READ_MAX) && OKAY(a = rd("fast/r2", FSR_BINARY)) && len_got[a] == FSA_READ_MAX);
    close(l);
    take = 1;
    a = rd("fast/f1", FSR_FILE);
    char ten[11] = "";
    CHECK(OKAY(a) && got[a].fd > 0 && read(got[a].fd, ten, 10) == 10 && !strcmp(ten, "0123456789") && !text_got[a] && !strcmp(got[a].real, at("fast/f1")));
    forget(&got[a]);
    take = 0;
    CHECK(OKAY(rd("fast/f1", FSR_FILE)));
    settled();
    CHECK(there("fast/f1"));
    /* not delivered yet: past 64 MB the next one waits, and goes on when they are */
    int r[12];
    for (int i = 0; i < 12; i++) r[i] = rd("fast/r2", FSR_BINARY);
    for (int i = 0; i < 12; i++) CHECK(OKAY(r[i]) && len_got[r[i]] == FSA_READ_MAX);
    for (int i = 0; i <= MAXR; i++) { free(text_got[i]); text_got[i] = NULL; }
}
#endif

int main(void) {
    snprintf(H, sizeof H, "/tmp/fssave-test-%d", (int)getpid());
    mkdir(H, 0755);
    char real[200];
    if (!realpath(H, real)) return 1;
    snprintf(H, sizeof H, "%s", real);
    fsops_init(H, "nobody");
    fsasync_test_hook = hook;
    static const char *const dirs[] = { "slow", "fast", ".config", ".config/autostart", "slow-gone", "slow-moved", "swap" };
    for (size_t i = 0; i < sizeof dirs / sizeof *dirs; i++) mkdir(at(dirs[i]), 0755);
    gate(1);

    /* a slow disk never takes every worker: saves to it wait, and something else is answered */
    gate(0);
    int w[8];
    for (int i = 0; i < 8; i++) { char n[32]; snprintf(n, sizeof n, "slow/f%d.txt", i); w[i] = save(n, "x"); CHECK(w[i] > 0); }
    until_held(2);
    int l = fsasync_submit(FSA_LIST, at("fast"), err, sizeof err);
    CHECK(wait_for(l, 2000) != NULL);
    CHECK(most() == 2);
    gate(1);
    for (int i = 0; i < 8; i++) CHECK(has(wait_for(w[i], 3000), "\"ok\":true"));

    /* the same for what isn't a write: many folders, and two saves behind them */
    gate(0);
    for (int i = 0; i < 6; i++) { char n[32]; snprintf(n, sizeof n, "slow/d%d", i); w[i] = fsasync_submit(FSA_MKDIR, at(n), err, sizeof err); }
    until_held(2);
    l = fsasync_submit(FSA_LIST, at("fast"), err, sizeof err);
    CHECK(wait_for(l, 2000) != NULL && most() == 2);
    gate(1);
    for (int i = 0; i < 6; i++) CHECK(has(wait_for(w[i], 3000), "\"ok\":true"));

    /* ten saves of one file: one at a time, in order, and holding nothing else up */
    gate(0);
    int s[10];
    for (int i = 0; i < 10; i++) { char t[16]; snprintf(t, sizeof t, "v%d", i); s[i] = save("slow/same.txt", t); }
    until_held(1);
    l = fsasync_submit(FSA_LIST, at("fast"), err, sizeof err);
    CHECK(wait_for(l, 2000) != NULL);
    usleep(50 * 1000);
    CHECK(most() == 1);
    gate(1);
    for (int i = 0; i < 10; i++) CHECK(has(wait_for(s[i], 3000), "\"ok\":true"));
    for (int i = 1; i < 10; i++) CHECK(order[s[i]] > order[s[i - 1]]);
    CHECK(holds("slow/same.txt", "v9"));

    /* on a disk that doesn't tell the case of a name apart these are one file */
    gate(0);
    int c1 = save("slow/Case.txt", "1"), c2 = save("slow/case.TXT", "2");
    until_held(1);
    usleep(50 * 1000);
    CHECK(most() == 1);
    gate(1);
    CHECK(has(wait_for(c1, 3000), "\"ok\":true") && has(wait_for(c2, 3000), "\"ok\":true"));

    /* the folder goes while its save waits, and another takes its name (a disk that is closed leaves its folder behind): the text
     * never lands in the other one, and it isn't said to be saved */
    gate(0);
    int g = save("slow-gone/a.txt", "secret");
    until_held(1);
    CHECK(!rmdir(at("slow-gone")) && !mkdir(at("slow-gone"), 0755));
    gate(1);
    CHECK(has(wait_for(g, 3000), "\"error\""));
    CHECK(!there("slow-gone/a.txt") && !left_over("slow-gone"));

    /* moved to a place lord.fs doesn't write: asked again, refused */
    gate(0);
    g = save("slow-moved/a.desktop", "x");
    until_held(1);
    CHECK(!rmdir(at(".config/autostart")) && !rename(at("slow-moved"), at(".config/autostart")));
    gate(1);
    CHECK(has(wait_for(g, 3000), "fs.protected"));
    CHECK(!there(".config/autostart/a.desktop"));

    /* the errors are lord.fs.write's, and no temporary file stays */
    CHECK(has(wait_for(save("fast", "x"), 3000), "fs.notRegular"));
    if (geteuid()) {
        mkdir(at("ro"), 0555);
        const char *j = wait_for(save("ro/a.txt", "x"), 3000);
        CHECK(has(j, "EACCES"));
        chmod(at("ro"), 0755);
    }
    /* permissions stay, the special bits don't */
    CHECK(has(wait_for(save("fast/m.txt", "1"), 3000), "\"ok\":true"));
    CHECK(!chmod(at("fast/m.txt"), 04640));
    CHECK(has(wait_for(save("fast/m.txt", "2"), 3000), "\"ok\":true"));
    struct stat st;
    CHECK(!stat(at("fast/m.txt"), &st) && (st.st_mode & 07777) == 0640 && holds("fast/m.txt", "2"));

#ifndef OLD_API
    /* which mount a path is on, the root's too: the home folder may be there */
    CHECK(fsops_mount_id("/") && fsops_mount_id("/no-such-folder/x") == fsops_mount_id("/"));
    CHECK(fsops_mount_id("/proc/self/x") && fsops_mount_id("/proc/self/x") != fsops_mount_id("/"));

    /* what is being written below a folder (a safe about to close) and nothing else */
    gate(0);
    int z = save("slow/z.txt", "z");
    until_held(1);
    double z0 = now_ms();
    CHECK(fsasync_wait_below(at("fast"), 2000) == 0 && fsasync_wait_below(at("slo"), 2000) == 0 && now_ms() - z0 < 1000 * test_time_scale());
    CHECK(fsasync_wait_below(at("slow"), 100) == 1);
    gate(1);
    CHECK(fsasync_wait_below(at("slow"), 9000) == 0 && holds("slow/z.txt", "z"));
    wait_for(z, 3000);

    /* a failed write says it is one, for the notice */
    CHECK(has(wait_for(save("fast", "x"), 3000), "\"write\":true"));

    /* the name swapped for a link between the rules and the write: the file is in the folder the rules were asked about */
    fsops_test_write = step_swap;
    CHECK(has(wait_for(save("swap/x.desktop", "x"), 3000), "\"ok\":true"));
    fsops_test_write = NULL;
    CHECK(holds("swap-old/x.desktop", "x") && !there(".config/autostart/x.desktop"));

    /* a disk that takes its time to write: asking takes none, and the answer comes after */
    slow_step = 1;
    fsops_test_write = step_slow;
    double t0 = now_ms();
    int q = save("fast/q.txt", "slowly");
    double asked = now_ms() - t0;
    CHECK(q > 0 && asked < 100 * test_time_scale());
    CHECK(has(wait_for(q, 5000), "\"ok\":true") && now_ms() - t0 >= 390 && holds("fast/q.txt", "slowly"));
    fsops_test_write = NULL;

    /* so much text and no more waits */
    size_t big = 30 << 20;
    char *data = calloc(1, big);
    gate(0);
    int b1 = fsasync_submit_write(at("slow/b1"), data, big, err, sizeof err), b2 = fsasync_submit_write(at("slow/b2"), data, big, err, sizeof err);
    err[0] = 0;
    CHECK(b1 > 0 && b2 > 0 && fsasync_submit_write(at("slow/b3"), data, big, err, sizeof err) < 0 && strstr(err, "fs.busy"));
    gate(1);
    CHECK(has(wait_for(b1, 9000), "\"ok\":true") && has(wait_for(b2, 9000), "\"ok\":true"));
    b1 = fsasync_submit_write(at("slow/b3"), data, big, err, sizeof err);
    CHECK(has(wait_for(b1, 9000), "\"ok\":true"));
    free(data);

    make_tests();

    /* the end of the session: waits so long and no more, says how many are left, and what it waited for is on the disk */
    unsigned bad0, bad;
    CHECK(fsasync_pending() == 0 && fsasync_finish(5000) == 0 && fsasync_unsaved(&bad0) == 0);
    gate(0);
    int e1 = save("slow/end.txt", "last"), e2 = fsasync_submit(FSA_MKDIR, at("slow/end-dir"), err, sizeof err);
    int e3 = fsasync_submit(FSA_LIST, at("slow"), err, sizeof err);       /* reading isn't waited for */
    CHECK(e1 > 0 && e2 > 0 && e3 > 0 && fsasync_pending() == 2);
    t0 = now_ms();
    CHECK(fsasync_finish(150) == 2 && now_ms() - t0 >= 140 && now_ms() - t0 < 1500 * test_time_scale());
    CHECK(fsasync_unsaved(&bad) == 1 && bad == bad0 && !there("slow/end.txt"));
    gate(1);
    CHECK(fsasync_finish(9000) == 0 && holds("slow/end.txt", "last") && there("slow/end-dir"));
    int e4 = save("fast", "x");
    CHECK(e4 > 0 && fsasync_finish(9000) == 0 && fsasync_unsaved(&bad) == 0 && bad == bad0 + 1);

    /* the Trash: back from it, deleted for good, emptied */
    wait_for(save("fast/t1", "1"), 3000); wait_for(save("fast/t2", "2"), 3000); wait_for(save("fast/t3", "3"), 3000);
    for (int i = 1; i <= 3; i++) { char n[32]; snprintf(n, sizeof n, "fast/t%d", i); CHECK(has(wait_for(fsasync_submit(FSA_TRASH, at(n), err, sizeof err), 3000), "\"ok\":true") && !there(n)); }
    CHECK(has(wait_for(fsasync_submit(FSA_RESTORE, at(".local/share/Trash/files/t1"), err, sizeof err), 3000), "\"ok\":true") && holds("fast/t1", "1"));
    CHECK(has(wait_for(fsasync_submit(FSA_REMOVE, at(".local/share/Trash/files/t2"), err, sizeof err), 3000), "\"ok\":true") && !there(".local/share/Trash/files/t2"));
    CHECK(has(wait_for(fsasync_submit(FSA_REMOVE, at("fast/t1"), err, sizeof err), 3000), "\"error\"") && there("fast/t1"));    /* only what is in the Trash */
    CHECK(has(wait_for(fsasync_submit(FSA_EMPTY, ".", err, sizeof err), 3000), "\"count\":1") && !there(".local/share/Trash/files/t3"));
#endif
    CHECK(!left_over(""));

    char cmd[600];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", H);
    if (system(cmd)) fprintf(stderr, "could not remove %s\n", H);
    for (int i = 0; i <= MAXR; i++) free(answer[i]);
    printf("fssave-test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
