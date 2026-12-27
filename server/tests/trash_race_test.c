/* trash_race_test.c — what happens to the Trash while it is emptied, and a picture saved over itself (fsops.c trash_drop, empty_one,
 * fsops_replace_at; fsasync.c FSA_EMPTY, FSA_REPLACE). What is sent to the Trash while it is emptied must neither be deleted
 * with the rest nor stay without its .trashinfo, which is what puts it back. In a folder of its own under /tmp; the USB disk is a tmpfs
 * in a mount namespace ("skipped" where the kernel gives none). */
#include "fsasync.h"
#include "fsops.h"

#include <errno.h>
#include <fcntl.h>
#include <ftw.h>
#include <poll.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern void (*fsops_test_dropping)(const char *name);
extern int fsops_test_noswap;

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static char H[200], err[256];
static const char *T = ".local/share/Trash";
static const char *at(const char *rel) {
    static char b[8][700];
    static int k;
    k = (k + 1) % 8;
    if (rel[0] == '/') snprintf(b[k], sizeof b[k], "%s", rel); else snprintf(b[k], sizeof b[k], "%s/%s", H, rel);
    return b[k];
}
static const char *in_trash(const char *name) { static char b[4][400]; static int k; k = (k + 1) % 4; snprintf(b[k], sizeof b[k], "%s/files/%s", T, name); return at(b[k]); }
static const char *info_of(const char *name) { static char b[4][400]; static int k; k = (k + 1) % 4; snprintf(b[k], sizeof b[k], "%s/info/%s.trashinfo", T, name); return at(b[k]); }
static void put(const char *rel, const char *text) {
    int fd = open(at(rel), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0 || write(fd, text, strlen(text)) != (ssize_t)strlen(text)) { perror(rel); exit(2); }
    close(fd);
}
static int there(const char *p) { struct stat st; return !lstat(at(p), &st); }
static int holds(const char *p, const char *text) {
    char b[200] = "";
    int fd = open(at(p), O_RDONLY | O_NOFOLLOW);
    ssize_t n = fd < 0 ? -1 : read(fd, b, sizeof b - 1);
    if (fd >= 0) close(fd);
    return n >= 0 && !strcmp(b, text);
}
static int trash(const char *rel) { return fstrash_put(at(rel), err, sizeof err); }
static int back(const char *item) { return fstrash_restore(item, err, sizeof err); }
static void tick(void) { usleep(20000); }        /* the clock files are dated with moves on */
static int leftovers(const char *dir) {
    char cmd[800];
    snprintf(cmd, sizeof cmd, "ls -A '%s' | grep -c '^.lordos-gone'", dir);
    FILE *f = popen(cmd, "r");
    int n = -1;
    if (!f || fscanf(f, "%d", &n) != 1) n = -1;
    if (f) pclose(f);
    return n;
}

/* ---- in the middle of an emptying ---- */
static int turn;
static void meanwhile(const char *name) {
    if (turn++) return;                            /* once, at the first thing that goes */
    (void)name;
    tick();
    put("thesis.odt", "the only copy");
    CHECK(!trash("thesis.odt"));                   /* another file */
    CHECK(!back(in_trash("saved")));               /* one of those listed, put back */
    CHECK(!back(in_trash("twice")));               /* and one put back, with another of its name sent after it */
    put("twice", "a second one");
    CHECK(!trash("twice"));
}
static void test_meanwhile(int many) {
    mkdir(at("big"), 0755);
    for (int i = 0; i < (many ? 0 : 300); i++) { char n[40]; snprintf(n, sizeof n, "big/f%d", i); put(n, "x"); }
    put("aaa", "old"); put("saved", "wanted"); put("twice", "a first one");
    /* the folder's order is the file system's: whichever goes first, unless it is one of the two that are put back */
    CHECK(!trash("aaa") && !trash("saved") && !trash("twice"));
    if (!many) CHECK(!trash("big"));
    for (int i = 0; i < (many ? 500 : 0); i++) { char n[40]; snprintf(n, sizeof n, "m%d", i); put(n, "x"); CHECK(!trash(n)); }
    tick();
    turn = 0;
    fsops_test_dropping = meanwhile;
    int gone = fstrash_empty();
    fsops_test_dropping = NULL;
    CHECK(gone == (many ? 501 : 2));
    CHECK(holds(in_trash("thesis.odt"), "the only copy") && there(info_of("thesis.odt")));
    CHECK(!back(in_trash("thesis.odt")) && holds("thesis.odt", "the only copy"));
    CHECK(holds("saved", "wanted"));
    CHECK(holds(in_trash("twice"), "a second one") && !back(in_trash("twice")) && holds("twice", "a second one"));
    CHECK(!there(in_trash("aaa")) && !there(info_of("aaa")) && !there(in_trash("big")) && !there(info_of("big")));
    CHECK(leftovers(at(T)) == 0);
    unlink(at("thesis.odt")); unlink(at("saved")); unlink(at("twice")); rmdir(at("big"));
}

/* the very last moment: after it was known and before it goes, it is put back and another one takes its name */
static void swap_now(const char *name) {
    if (turn++) return;
    CHECK(!strcmp(name, "one") && !back(in_trash("one")) && !rename(at("one"), at("one.kept")));
    put("one", "another");
    CHECK(!trash("one"));
}
static void test_last_moment(void) {
    put("one", "first");
    CHECK(!trash("one"));
    tick();
    turn = 0;
    fsops_test_dropping = swap_now;
    CHECK(fstrash_empty() == 0);
    fsops_test_dropping = NULL;
    CHECK(holds("one.kept", "first") && holds(in_trash("one"), "another") && !back(in_trash("one")) && holds("one", "another"));
    CHECK(leftovers(at(T)) == 0);
    unlink(at("one")); unlink(at("one.kept"));
}

/* another program with the same Trash (another desktop, another session): no lock of ours reaches it */
static int go[2], ready[2];
static void other_process(const char *name) {
    (void)name;
    char c = 'x';
    if (turn++) return;
    CHECK(write(go[1], &c, 1) == 1 && read(ready[0], &c, 1) == 1 && c == 'y');
}
static void test_other_process(void) {
    put("mine", "1");
    CHECK(!trash("mine") && !pipe(go) && !pipe(ready));
    tick();
    fflush(NULL);
    pid_t p = fork();
    if (!p) {
        char c;
        if (read(go[0], &c, 1) != 1) _exit(1);
        put("theirs", "2");
        c = trash("theirs") ? 'n' : 'y';
        _exit(write(ready[1], &c, 1) != 1);
    }
    turn = 0;
    fsops_test_dropping = other_process;
    CHECK(fstrash_empty() == 1);
    fsops_test_dropping = NULL;
    waitpid(p, NULL, 0);
    CHECK(!there(in_trash("mine")) && !back(in_trash("theirs")) && holds("theirs", "2"));
    unlink(at("theirs"));
}

/* ---- on the workers ---- */
static pthread_mutex_t gmu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t gcv = PTHREAD_COND_INITIALIZER;
static int gate = 1, held;
static void hook(int op, const char *path) {
    (void)path;
    if (op != FSA_EMPTY && op != FSA_REPLACE) return;
    pthread_mutex_lock(&gmu);
    held++;
    while (!gate) pthread_cond_wait(&gcv, &gmu);
    held--;
    pthread_mutex_unlock(&gmu);
}
static void set_gate(int v) { pthread_mutex_lock(&gmu); gate = v; pthread_cond_broadcast(&gcv); pthread_mutex_unlock(&gmu); }
static void until_held(void) { for (int i = 0, h = 0; i < 1000 && !h; i++) { pthread_mutex_lock(&gmu); h = held; pthread_mutex_unlock(&gmu); if (!h) usleep(2000); } }
static char answer[400];
static int answered;
static void reply(void *ud, int req, const char *json) { (void)ud; if (req == answered) { snprintf(answer, sizeof answer, "%s", json); answered = 0; } }
static const char *wait_for(int req) {
    answered = req;
    for (int i = 0; i < 2000 && answered; i++) { struct pollfd p = { fsasync_fd(), POLLIN, 0 }; if (poll(&p, 1, 10) > 0) fsasync_dispatch(reply, NULL); }
    return answered ? "nothing" : answer;
}
static void test_waiting_turn(void) {
    put("before", "1");
    CHECK(!trash("before"));
    tick();
    set_gate(0);
    int req = fsasync_submit(FSA_EMPTY, ".", err, sizeof err);
    CHECK(req > 0);
    until_held();
    tick();
    put("after", "2");
    CHECK(!trash("after"));                        /* it was asked, and it hasn't begun */
    set_gate(1);
    CHECK(strstr(wait_for(req), "\"count\":1") != NULL);
    CHECK(!there(in_trash("before")) && !back(in_trash("after")) && holds("after", "2"));
    unlink(at("after"));
    /* a computer whose clock was ahead: it goes too */
    put("ahead", "3");
    CHECK(!trash("ahead"));
    struct timespec far[2] = { { time(NULL) + 86400 * 400, 0 }, { time(NULL) + 86400 * 400, 0 } };
    CHECK(!utimensat(AT_FDCWD, info_of("ahead"), far, 0) && fstrash_empty() == 1 && !there(in_trash("ahead")));
}

static void test_failures(void) {
    /* what can't be deleted stays whole enough to be put back: with its .trashinfo */
    if (geteuid()) {
        mkdir(at("locked"), 0755);
        mkdir(at("locked/in"), 0755);
        put("locked/in/f", "x");
        CHECK(!chmod(at("locked/in"), 0500) && !trash("locked"));
        tick();
        CHECK(fstrash_empty() == 0 && there(in_trash("locked")) && there(info_of("locked")) && leftovers(at(T)) == 0);
        CHECK(fstrash_remove(in_trash("locked"), err, sizeof err) == -1 && err[0] && there(info_of("locked")));
        CHECK(!back(in_trash("locked")) && holds("locked/in/f", "x"));
        CHECK(!chmod(at("locked/in"), 0700) && !trash("locked"));
        /* a folder that can't be moved, as its ".." can't be written: it is deleted where it is, empty */
        mkdir(at("still"), 0755);
        CHECK(!trash("still") && !chmod(in_trash("still"), 0500));
        tick();
        CHECK(fstrash_empty() == 2 && !there(in_trash("still")) && !there(info_of("still")));
    }
    /* a .trashinfo with nothing beside it may be of something that is on its way: it stays */
    put(info_of("coming"), "[Trash Info]\nPath=/x\n");
    CHECK(fstrash_empty() == 0 && there(info_of("coming")));
    unlink(info_of("coming"));
    /* one that isn't in info/ is of a program that keeps none: it goes */
    put(in_trash("bare"), "x");
    CHECK(fstrash_empty() == 1 && !there(in_trash("bare")));

    /* what a session that ended in the middle left goes at the next; not what a program that is alive is deleting */
    char dead[80], alive[80];
    pid_t p = fork();
    if (!p) _exit(0);
    waitpid(p, NULL, 0);
    snprintf(dead, sizeof dead, "%s/.lordos-gone-%d-1", T, (int)p);
    snprintf(alive, sizeof alive, "%s/.lordos-gone-%d-1", T, (int)getppid());
    mkdir(at(dead), 0700); mkdir(at(alive), 0700);
    char other[90];
    snprintf(other, sizeof other, "%s/f", dead);
    put(other, "x");
    snprintf(other, sizeof other, "%s/.lordos-gone-notes", T);
    put(other, "x");
    fstrash_sweep();
    CHECK(!there(dead) && there(alive) && there(other));
    rmdir(at(alive)); unlink(at(other));
}

/* ---- a picture saved over itself ---- */
static int replace(const char *from, const char *to) { return fsasync_submit2(FSA_REPLACE, at(from), at(to), err, sizeof err); }
static void test_replace(void) {
    for (fsops_test_noswap = 0; fsops_test_noswap < 2; fsops_test_noswap++) {
        put("photo.png", "original");
        put(".photo.part", "edited");
        set_gate(0);
        int req = replace(".photo.part", "photo.png");
        CHECK(req > 0 && fsasync_pending() == 1);          /* signing out waits for it */
        set_gate(1);
        CHECK(!fsasync_finish(5000));                      /* and then all of it is done, with no JavaScript in between */
        CHECK(holds("photo.png", "edited") && !there(".photo.part") && holds(in_trash("photo.png"), "original"));
        CHECK(strstr(wait_for(req), "\"ok\":true") != NULL);
        unlink(at("photo.png"));
        CHECK(!back(in_trash("photo.png")) && holds("photo.png", "original"));     /* it goes back to its own name */

        /* no Trash to send it to: all as it was */
        char hid[80];
        snprintf(hid, sizeof hid, "%s.away", T);
        CHECK(!rename(at(T), at(hid)));
        put(T, "not a folder");
        put(".photo.part", "edited");
        CHECK(strstr(wait_for(replace(".photo.part", "photo.png")), "fs.noTrash") != NULL);
        CHECK(holds("photo.png", "original") && holds(".photo.part", "edited"));
        unlink(at(T));
        CHECK(!rename(at(hid), at(T)));

        /* nothing had the name; a folder has it; a folder takes it; itself */
        CHECK(strstr(wait_for(replace(".photo.part", "new.png")), "\"ok\":true") && holds("new.png", "edited") && !there(in_trash("new.png")));
        mkdir(at("folder"), 0755);
        CHECK(strstr(wait_for(replace("new.png", "folder")), "sys.badArgument") && there("folder") && there("new.png"));
        CHECK(strstr(wait_for(replace("folder", "new.png")), "sys.badArgument") && holds("new.png", "edited"));
        CHECK(strstr(wait_for(replace("new.png", "new.png")), "sys.badArgument") && holds("new.png", "edited"));
        CHECK(strstr(wait_for(replace("gone.png", "photo.png")), "error") && holds("photo.png", "original"));
        /* the same protected files as rename and trash */
        mkdir(at(".config"), 0700); mkdir(at(".config/lordos"), 0700);
        put(".config/lordos/settings.json", "{}");
        CHECK(strstr(wait_for(replace("new.png", ".config/lordos/settings.json")), "fs.protected") && holds(".config/lordos/settings.json", "{}"));
        CHECK(strstr(wait_for(replace(".config/lordos/settings.json", "new.png")), "fs.protected") && holds("new.png", "edited"));
        rmdir(at("folder")); unlink(at("new.png")); unlink(at("photo.png"));
        fstrash_empty();
    }
    fsops_test_noswap = 0;
    CHECK(fsasync_submit(FSA_REPLACE, at("a"), err, sizeof err) == -1 && !strncmp(err, "sys.badArgument", 15));
}

/* ---- a USB disk's own Trash ---- */
static void write_file(const char *p, const char *s) { int fd = open(p, O_WRONLY); if (fd >= 0) { (void)!write(fd, s, strlen(s)); close(fd); } }
static void on_disk(const char *name) {
    (void)name;
    if (turn++) return;
    tick();
    put("/media/trash-tester/usb/thesis.odt", "the only copy");
    CHECK(!trash("/media/trash-tester/usb/thesis.odt"));
}
static void test_disk(void) {
    fflush(NULL);
    pid_t p = fork();
    if (!p) {
        uid_t u = getuid();
        gid_t g = getgid();
        char m[64];
        if (unshare(CLONE_NEWUSER | CLONE_NEWNS)) _exit(77);
        write_file("/proc/self/setgroups", "deny");
        snprintf(m, sizeof m, "%u %u 1", u, u); write_file("/proc/self/uid_map", m);
        snprintf(m, sizeof m, "%u %u 1", g, g); write_file("/proc/self/gid_map", m);
        if (mount(NULL, "/", NULL, MS_REC | MS_PRIVATE, NULL) || mount("tmpfs", "/media", "tmpfs", 0, NULL) || mkdir("/media/trash-tester", 0755) ||
            mkdir("/media/trash-tester/usb", 0755) || mount("tmpfs", "/media/trash-tester/usb", "tmpfs", 0, NULL)) _exit(77);
        fails = checks = 0;
        char id[200], inf[200];
        snprintf(id, sizeof id, "/media/trash-tester/usb/.Trash-%u/files", u);
        snprintf(inf, sizeof inf, "/media/trash-tester/usb/.Trash-%u/info/old.trashinfo", u);
        put("/media/trash-tester/usb/old", "1");
        put("home-old", "1");
        CHECK(!trash("/media/trash-tester/usb/old") && there(inf) && !trash("home-old"));
        tick();
        turn = 0;
        fsops_test_dropping = on_disk;
        CHECK(fstrash_empty() == 2 && !there(inf));
        fsops_test_dropping = NULL;
        char t[300];
        snprintf(t, sizeof t, "%s/thesis.odt", id);
        CHECK(holds(t, "the only copy") && !back(t) && holds("/media/trash-tester/usb/thesis.odt", "the only copy"));
        put("/media/trash-tester/usb/.part", "edited");
        CHECK(strstr(wait_for(replace("/media/trash-tester/usb/.part", "/media/trash-tester/usb/thesis.odt")), "\"ok\":true") &&
              holds("/media/trash-tester/usb/thesis.odt", "edited") && holds(t, "the only copy"));
        printf("trash-race-test: a disk's own Trash: %d checks, %d failed\n", checks, fails);
        fflush(NULL);
        _exit(fails ? 1 : 0);
    }
    int st = 0;
    waitpid(p, &st, 0);
    if (WIFEXITED(st) && WEXITSTATUS(st) == 77) printf("trash-race-test: a disk's own Trash: skipped: needs a mount namespace\n");
    else CHECK(WIFEXITED(st) && !WEXITSTATUS(st));
}

static int rm_one(const char *p, const struct stat *st, int f, struct FTW *w) { (void)st; (void)f; (void)w; return remove(p); }

int main(void) {
    snprintf(H, sizeof H, "/tmp/trash-race-test.XXXXXX");
    if (!mkdtemp(H)) { perror("mkdtemp"); return 1; }
    fsops_init(H, "trash-tester");
    test_disk();                                   /* before there is any worker: it forks */
    test_meanwhile(0);
    test_meanwhile(1);
    test_last_moment();
    test_other_process();
    test_failures();
    fsasync_test_hook = hook;
    test_waiting_turn();
    test_replace();
    nftw(H, rm_one, 16, FTW_DEPTH | FTW_PHYS);
    printf("trash-race-test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
