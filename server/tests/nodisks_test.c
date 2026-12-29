/* nodisks_test.c — tests/nodisks.c stops a test that goes to open something of this computer, and lets it use its own */
#include <dirent.h>
#include <fcntl.h>
#include <linux/openat2.h>
#include <pwd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

extern const char *nodisks_mounts;
static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)
/* 1: whoever opens p in that way is stopped, before anything is opened */
static int stopped(int how, const char *p) {
    pid_t k = fork();
    int st = 0;
    if (!k) {
        int nul = open("/dev/null", O_WRONLY);
        dup2(nul, 2);
        if (how == 0) { int fd = open(p, O_RDONLY); (void)fd; }
        if (how == 1) { DIR *d = opendir(p); (void)d; }
        if (how == 2) { FILE *f = fopen(p, "re"); (void)f; }
        if (how == 4) { struct open_how o = { .flags = O_PATH | O_CLOEXEC }; long fd = syscall(SYS_openat2, AT_FDCWD, p, &o, sizeof o); (void)fd; }
        if (how == 3) { int fd = openat(AT_FDCWD, p, O_RDONLY | O_DIRECTORY); (void)fd; }
        _exit(0);
    }
    return k > 0 && waitpid(k, &st, 0) == k && WIFSIGNALED(st) && WTERMSIG(st) == SIGABRT;
}
int main(void) {
    const struct passwd *pw = getpwuid(getuid());
    char t[200], p[600], real[600];
    snprintf(t, sizeof t, "%s/lordos-nodisks-XXXXXX", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
    if (!mkdtemp(t)) return 2;
    for (int how = 0; how < 5; how++) {
        CHECK(stopped(how, "/media") && stopped(how, "/mnt/"), "%d: where the disks are", how);
        CHECK(stopped(how, "/somewhere/LordOS-Backups") && stopped(how, "/somewhere/LordOS-Backups/pc~1.v2"), "%d: backups", how);
        for (int i = 0; pw && i < 2; i++) { snprintf(p, sizeof p, "%s/%s", pw->pw_dir, i ? ".config/lordos/settings.json" : ".local/share/lordos/backup"); CHECK(stopped(how, p), "%d: %s", how, p); }
        CHECK(!stopped(how, "/media/ana-doesnt-exist/Backup") && !stopped(how, "/proc/self/status") && !stopped(how, "/etc/passwd") && !stopped(how, "tests"), "%d: the rest isn't in the way", how);
        snprintf(p, sizeof p, "%s/LordOS-Backups", t);
        mkdir(p, 0700);
        CHECK(!stopped(how, realpath(p, real) ? real : p), "%d: the test's own", how);
        /* by a folder that is already open, as Backups goes on inside a disk: it's where that one is */
        int in = open(t, O_RDONLY | O_DIRECTORY | O_CLOEXEC), top = open("/", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        snprintf(p, sizeof p, "/proc/self/fd/%d/LordOS-Backups", in);
        CHECK(!stopped(how, p), "%d: the test's own, inside an open folder", how);
        snprintf(p, sizeof p, "/proc/self/fd/%d/somewhere/LordOS-Backups", top);
        CHECK(stopped(how, p), "%d: backups, inside an open folder", how);
        snprintf(p, sizeof p, "/proc/self/fd/%d/mnt/", top);
        CHECK(stopped(how, p), "%d: the disks, inside an open folder", how);
        /* …and that folder itself: one with backups that somebody opened before the guard could see it */
        snprintf(p, sizeof p, "/proc/self/fd/%d", in);
        CHECK(!stopped(how, p), "%d: an open folder of the test's own", how);
        close(in); close(top);
    }
    /* the list of disks is made up, each time from its beginning */
    static const char *const lists[] = { "/proc/self/mounts", "/proc/mounts", "/etc/mtab", "/proc/self/mountinfo", "/proc/1/mountinfo" };
    for (int i = 0; i < 10; i++) {
        FILE *l = fopen(lists[i / 2], "re");
        int n = 0;
        while (l && fgets(real, sizeof real, l)) n++;
        CHECK(l && n == 1 && strstr(real, "tmpfs") && !strncmp(real, i < 6 ? "none / " : "1 0 0:1 / / ", 7), "%s: %d lines, '%s'", lists[i / 2], n, real);
        if (l) fclose(l);
    }
    snprintf(p, sizeof p, "%s/mounts", t);
    int fd = open(p, O_WRONLY | O_CREAT | O_CLOEXEC, 0600);
    CHECK(fd >= 0 && write(fd, "made up\n", 8) == 8 && !close(fd), "a list of its own");
    nodisks_mounts = p;
    FILE *f = fopen("/proc/self/mountinfo", "re");
    CHECK(f && fgets(real, sizeof real, f) && !strcmp(real, "made up\n"), "is the one that is read");
    if (f) fclose(f);
    unlink(p);
    snprintf(p, sizeof p, "%s/LordOS-Backups", t);
    rmdir(p); rmdir(t);
    printf("nodisks-test: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
