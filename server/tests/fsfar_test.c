/* fsfar_test.c — a share whose computer goes to sleep (GitHub #698; src/fsops.c, "file systems on another computer").
 *
 *   build/stuckfs SOURCE "My Share" CONTROL -- build/fsfar-test CONTROL
 *
 * stuckfs answers nothing while CONTROL exists. This is lord-server's own thread (fsfar_ui_thread): whatever it asks of the share
 * has to come back soon, over and over, leaving no thread behind for each time; the workers give up by themselves, this computer's
 * own folders are read meanwhile, and once the share answers everything goes on. */
#include "stuck_guard.h"
#include "../src/fsops.h"
#include "../src/fsasync.h"
#include "../src/fswatch.h"
#include "../src/errcode.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static int checks, failed;
static const char *control;
static char share[PATH_MAX], home[PATH_MAX];

static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6; }
static void check(int ok, const char *what) { checks++; if (!ok) { failed++; printf("FAIL %s\n", what); } }
/* what the interface's thread may be held for: FSFAR_UI_MS and what a busy machine adds */
#define SOON (FSFAR_UI_MS + 250)
static void soon(double t0, const char *what) {
    double ms = now() - t0;
    char b[200];
    snprintf(b, sizeof b, "%s comes back soon (%.0f ms)", what, ms);
    check(ms < SOON, b);
}
static void asleep(int on) {
    if (!on) { unlink(control); return; }
    int fd = open(control, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd >= 0) close(fd);
}
static int threads(void) {
    int n = 0;
    DIR *d = opendir("/proc/self/task");
    for (struct dirent *e; d && (e = readdir(d));) n += e->d_name[0] != '.';
    if (d) closedir(d);
    return n;
}
static char *in(const char *name) {
    static char b[8][PATH_MAX + 64];
    static int i;
    i = (i + 1) % 8;
    snprintf(b[i], sizeof b[i], "%s/%s", share, name);
    return b[i];
}

/* answers of the workers */
static struct { int req; char json[4000]; double at; } got[1024];
static int ngot;
static void reply(void *ud, int req, const char *json) { (void)ud; if (ngot < 1024) { got[ngot].req = req; got[ngot].at = now(); snprintf(got[ngot++].json, sizeof got[0].json, "%s", json ? json : ""); } }
static const char *wait_for(int req, double ms) {
    for (double end = now() + ms;;) {
        for (int i = 0; i < ngot; i++) if (got[i].req == req) return got[i].json;
        struct pollfd p = { .fd = fsasync_fd(), .events = POLLIN };
        if (now() >= end) return "";
        poll(&p, 1, 20);
        fsasync_dispatch(reply, NULL);
    }
}
static int is_away(const char *json) { return strstr(json, "share.notResponding") != NULL; }
static int says(const char *json, const char *want) { if (strstr(json, want)) return 1; printf("  answered: %.300s\n", json); return 0; }
static void none(void *ud, const char *path, const char *fs, double total, double avail) { (void)fs; (void)total; (void)avail; *(int *)ud += !strcmp(path, share); }      /* this computer's own disks are listed too */
static void any(void *ud, const char *id, const char *name, const char *orig, const char *date, int dir, double size) { (void)id; (void)name; (void)orig; (void)date; (void)dir; (void)size; ++*(int *)ud; }

/* every call that lord-server's own thread makes on a person's path */
static void ask_all(const char *when) {
    char what[200], real[PATH_MAX], dir[PATH_MAX], err[200];
    struct stat st;
    double t;
    int n = 0, down;
#define ASK(name, call) do { t = now(); call; snprintf(what, sizeof what, "%s: %s", when, name); soon(t, what); } while (0)
    ASK("realpath", check(!fsfar_realpath(in("a.txt"), real), "no real path"));
    ASK("stat", check(fsfar_stat(in("a.txt"), &st) && errno == EHOSTDOWN, "no stat"));
    ASK("lstat", check(fsfar_lstat(in("a.txt"), &st) != 0, "no lstat"));
    ASK("access", check(fsfar_access(in("a.txt"), R_OK) != 0, "no access"));
    ASK("open", check(fsfar_open(in("a.txt"), O_RDONLY | O_CLOEXEC) < 0, "no open"));
    ASK("open to write", check(fsfar_open(in("new.txt"), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600) < 0, "no new file"));
    ASK("fsops_share_down", check(fsops_share_down(in("a.txt")), "it is down"));
    ASK("fsops_resolve_readable", check(fsops_resolve_readable(in("a.txt"), real, &down) && down, "not readable, because it is down"));
    ASK("fsops_resolve_target", check(fsops_resolve_target(in("b.txt"), real, sizeof real, dir, sizeof dir, &down) && down, "no target, because it is down"));
    ASK("fsops_resolve_stat", check(fsops_resolve_stat(in("a.txt"), real, sizeof real, &down) == -1 && down, "no stat, because it is down"));
    ASK("by a link in the home folder", (snprintf(dir, sizeof dir, "%.4000s/link/a.txt", home), check(!fsfar_realpath(dir, real) && fsfar_mount(dir, NULL, 0), "a link leads there")));
    ASK("lord.fs.volumes", fs_volumes(none, &n));
    check(n == 1, "it is still among the disks");
    ASK("the Trash", fstrash_list(any, &n));
    ASK("the watcher", check(fswatch_add(share, err, sizeof err) < 0 && strstr(err, "fs.watchRemote"), "a share isn't watched"));
#undef ASK
}

int main(int argc, char **argv) {
    if (argc < 2) return 2;
    stuck_only("My Share");
    control = argv[1];
    alarm(120);
    snprintf(share, sizeof share, "/media/%s/My Share", getenv("USER"));
    if (!realpath(getenv("HOME"), home)) return 2;
    char p[PATH_MAX + 64], real[PATH_MAX], mnt[PATH_MAX], err[200];
    struct stat st;
    fsfar_ui_thread();
    fsops_init(home, getenv("USER"));
    snprintf(p, sizeof p, "%s/link", home);
    check(!symlink(share, p), "a link to it in the home folder");
    snprintf(p, sizeof p, "%s/here.txt", home);
    int fd = open(p, O_WRONLY | O_CREAT, 0600);
    check(fd >= 0 && write(fd, "x", 1) == 1, "a file of this computer");
    close(fd);

    /* awake */
    check(fsfar_mount(in("a.txt"), mnt, sizeof mnt) && !strcmp(mnt, share), "a path on it is on its mount");
    snprintf(p, sizeof p, "%s/link/../My Share/./a.txt", home);
    check(fsfar_mount(p, NULL, 0) != 0, "so is one that goes through a link, and back");
    snprintf(p, sizeof p, "/media/%s/My Shares", getenv("USER"));
    check(!fsfar_mount(p, NULL, 0) && !fsfar_mount(home, NULL, 0) && !fsfar_mount("/", NULL, 0), "others aren't");
    check(fsfar_realpath(in("a.txt"), real) && !strcmp(real, in("a.txt")), "awake: its real path");
    check(!fsfar_stat(in("a.txt"), &st) && st.st_size == 5, "awake: its size");
    check(fsfar_stat(in("not there"), &st) && errno == ENOENT, "awake: a file that isn't there is not there");
    check(!fsops_share_down(share), "awake: it isn't down");
    int req = fsasync_submit(FSA_LIST, share, err, sizeof err);
    check(says(wait_for(req, 3000), "a.txt"), "awake: it is listed");
    int open_one = fsfar_open(in("a.txt"), O_RDONLY | O_CLOEXEC);
    check(open_one >= 0, "awake: a file is opened");
    check(!fsfar_fstat(open_one, &st) && S_ISREG(st.st_mode), "awake: and looked at");
    {
        char b[8] = "";
        int two = fsfar_open(in("kept1.txt"), O_RDONLY | O_CLOEXEC);
        check(fsfar_pread(two, b, sizeof b, 0) == 7 && !memcmp(b, "keep me", 7) && fsfar_pread(two, b, sizeof b, 7) == 0, "awake: and read, to its end");
        fsfar_close(two);
    }
    fsops_protect_file(FSOPS_PF_VAULT, in("v.kdbx"));
    check(fsops_vault(in("v.kdbx")) && !fsops_vault(in("a.txt")), "awake: a vault there, and what isn't it");
    usleep(1200000);                                            /* the kernel's own memory of it (1 s) goes */

    /* asleep. First what changes something, given up on while it waits: none of it may happen later (checked once it is awake) */
    asleep(1);
    {
        double t1 = now();
        check(fsfar_open(in("kept2.txt"), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600) < 0, "a file to be written over isn't opened");
        soon(t1, "that");
    }
    asleep(0);
    for (double end = now() + 6000; fsfar_stat(in("kept2.txt"), &st) && now() < end;) usleep(50000);
    usleep(300000);
    check(!fsfar_stat(in("kept2.txt"), &st) && st.st_size == 7, "and isn't emptied later");
    usleep(1200000);
    asleep(1);
    check(fsfar_mkdir(in("made later"), 0755), "a folder isn't made");
    asleep(0);
    for (double end = now() + 6000; fsfar_stat(in("a.txt"), &st) && now() < end;) usleep(50000);
    usleep(300000);
    check(fsfar_stat(in("made later"), &st) && errno == ENOENT, "nor later");
    usleep(1200000);
    asleep(1);
    check(fsfar_open(in("new later.txt"), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600) < 0, "a new file isn't made");
    asleep(0);
    for (double end = now() + 6000; fsfar_stat(in("a.txt"), &st) && now() < end;) usleep(50000);
    usleep(300000);
    check(fsfar_stat(in("new later.txt"), &st) && errno == ENOENT, "nor later");
    usleep(1200000);
    asleep(1);
    double t0 = now();
    int list = fsasync_submit(FSA_LIST, share, err, sizeof err);
    soon(t0, "asking for its listing");
    double t = now();
    snprintf(p, sizeof p, "%s", home);
    req = fsasync_submit(FSA_LIST, p, err, sizeof err);
    check(says(wait_for(req, 3000), "here.txt"), "the home folder is listed meanwhile");
    check(now() - t < 7000, "and soon");
    ask_all("asleep");
    {
        char b[8];
        double t1 = now();
        check(fsfar_pread(open_one, b, sizeof b, 0) < 0, "an open file isn't read");
        soon(t1, "reading an open file");
    }
    t = now();
    fsfar_close(open_one);
    soon(t, "closing a file of it");
    /* more of them than there are workers, and still a place for this computer's */
    int many[12];
    for (int i = 0; i < 12; i++) many[i] = fsasync_submit(FSA_STAT, in("a.txt"), err, sizeof err);
    t = now();
    req = fsasync_submit(FSA_STAT, "here.txt", err, sizeof err);
    check(says(wait_for(req, 2000), "here.txt"), "this computer's files are looked at with twelve waiting for the share");
    soon(t, "that");
    int save = fsasync_submit_write(in("saved.txt"), "text", 4, err, sizeof err);
    int over = fsasync_submit_write(in("kept1.txt"), "lost?", 5, err, sizeof err);
    check(save > 0, "a save there is taken");
    check(is_away(wait_for(list, 9000)), "its listing ends by itself: it doesn't answer");
    double took = 0;
    for (int i = 0; i < ngot; i++) if (got[i].req == list) took = got[i].at - t0;
    check(took > 1000 && took < 8000, "within 8 seconds");
    for (int i = 0; i < 12; i++) check(is_away(wait_for(many[i], 6000)), "and so do the others");
    check(is_away(wait_for(save, 6000)), "and the save");
    check(is_away(wait_for(over, 6000)), "and the one over a file that was there");
    t = now();
    check(fsasync_finish(20000) == 0 && now() - t < 1000, "signing out waits for none of them");
    check(fsfar_down(share), "it is known to be down");
    /* the folder of a vault, on it since before (fsops.c see_at): what was known goes on counting, and nobody waits */
    t = now();
    check(fsops_vault(in("v.kdbx")) && fsops_vault(in("v.kdbx.lordos-tmp")), "the vault there is still the vault");
    snprintf(p, sizeof p, "%s/here.txt", home);
    check(!fsops_vault(p) && !fsops_vault(in("a.txt")), "and the other files aren't");
    check(fsops_vault_holds(share) && !fsops_vault_holds(in("sub")), "its folder holds it, another doesn't");
    soon(t, "the five questions");
    /* another vault, there where nothing can be looked at: closed, all of it */
    t = now();
    fsops_protect_file(FSOPS_PF_VAULT_OLD, in("sub/old.kdbx"));
    check(fsops_vault(in("a.txt")) && fsops_vault_holds(in("sub")) && fsops_vault_file_in(in("sub")), "in doubt everything on it is closed");
    check(!fsops_vault(p) && fsops_allowed(p), "this computer's files aren't");
    soon(t, "asking in doubt");
    t = now();
    for (int i = 0; i < 50; i++) { usleep(10000); check(!fsops_vault(p), "not the vault"); }
    check(now() - t < 1500, "and asking again and again waits for nothing");
    /* over and over: refused at once, and no thread stays for each */
    int before = threads();
    t = now();
    for (int i = 0; i < 200; i++) { check(!fsfar_realpath(in("a.txt"), real), "still nothing"); fsasync_submit(FSA_STAT, in("a.txt"), err, sizeof err); wait_for(-1, 0); }
    check(now() - t < 1000, "200 more questions take no time");
    check(threads() <= before + 2, "and leave no threads behind");
    ask_all("still asleep");

    /* awake again: by itself */
    asleep(0);
    t = now();
    int back = 0;
    while (!back && now() - t < 9000) { back = !fsfar_stat(in("a.txt"), &st); if (!back) usleep(100000); }
    check(back, "it answers again, and is asked again");
    /* as vault/vplace.c asks when the vault is opened: right after the disk did answer */
    check(fsops_vault(in("sub/old.kdbx")) && !fsops_vault(in("a.txt")) && fsops_allowed(share), "the vault that was in doubt is seen, and the rest is open again");
    check(fsops_vault_holds(in("sub")), "its folder is known");
    ngot = 0;
    req = fsasync_submit(FSA_LIST, share, err, sizeof err);
    check(says(wait_for(req, 5000), "a.txt"), "and is listed");
    check(!fsfar_stat(in("kept1.txt"), &st) && st.st_size == 7, "a save that was given up on didn't land later");
    check(fsfar_stat(in("saved.txt"), &st) && errno == ENOENT, "nor did the new file");
    req = fsasync_submit_write(in("later.txt"), "text", 4, err, sizeof err);
    check(says(wait_for(req, 5000), "\"ok\":true") && !fsfar_stat(in("later.txt"), &st) && st.st_size == 4, "one asked for now does");
    req = fsasync_submit_write(in("kept1.txt"), "changed!", 8, err, sizeof err);
    check(says(wait_for(req, 5000), "\"ok\":true") && !fsfar_stat(in("kept1.txt"), &st) && st.st_size == 8, "over the same file too");
    for (t = now(); threads() > 1 + FSA_THREADS + 1 && now() - t < 5000;) usleep(50000);
    check(threads() <= 1 + FSA_THREADS + 1, "the threads that waited are gone");

    /* the end of the session with it asleep: this process ends all the same (the test's own limit says so) */
    asleep(1);
    usleep(1200000);
    fsasync_submit(FSA_LIST, share, err, sizeof err);
    fsfar_stat(in("a.txt"), &st);
    t = now();
    fsfar_end();
    check(now() - t < 1500, "nothing holds the end of the session");
    printf("fsfar-test: %d checks, %d failed\n", checks, failed);
    return failed != 0;
}
