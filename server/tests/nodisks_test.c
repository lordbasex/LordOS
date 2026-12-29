/* nodisks_test.c — tests/nodisks.c stops a test that goes to open something of this computer, and lets it use its own */
#include <dirent.h>
#include <fcntl.h>
#include <pwd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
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
    for (int how = 0; how < 4; how++) {
        CHECK(stopped(how, "/proc/self/mountinfo") && stopped(how, "/proc/mounts") && stopped(how, "/proc/1/mountinfo") && stopped(how, "/etc/mtab"), "%d: the list of disks", how);
        CHECK(stopped(how, "/media") && stopped(how, "/mnt/"), "%d: where the disks are", how);
        CHECK(stopped(how, "/somewhere/LordOS-Backups") && stopped(how, "/somewhere/LordOS-Backups/pc~1.v2"), "%d: backups", how);
        for (int i = 0; pw && i < 2; i++) { snprintf(p, sizeof p, "%s/%s", pw->pw_dir, i ? ".config/lordos/settings.json" : ".local/share/lordos/backup"); CHECK(stopped(how, p), "%d: %s", how, p); }
        CHECK(!stopped(how, "/media/ana-doesnt-exist/Backup") && !stopped(how, "/proc/self/status") && !stopped(how, "/etc/passwd") && !stopped(how, "tests"), "%d: the rest isn't in the way", how);
        snprintf(p, sizeof p, "%s/LordOS-Backups", t);
        mkdir(p, 0700);
        CHECK(!stopped(how, realpath(p, real) ? real : p), "%d: the test's own", how);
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
