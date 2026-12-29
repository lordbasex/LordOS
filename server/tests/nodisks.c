/* nodisks.c — linked in every test program of Backups: none of them looks at the disks, the backups or the settings of the computer it runs on. One that tries stops
 * there, with what it was about to open. (On 2026-12-29 a test of a change of the keys listed the maintainer's own LordOS-Backups folders: its code looked at every
 * mounted disk, and the test's fsops let it.)
 *
 * What isn't opened: /media, /run/media and /mnt, and what there really is in them; a LordOS-Backups folder; and ~/.local/share/lordos and ~/.config/lordos of whoever
 * runs it. All of it is right inside the test's own folder ($TMPDIR, /tmp, /dev/shm, /var/tmp), and the repository can be read. The list of mounted disks is never this
 * computer's: whoever reads it gets a made-up one, with a single file system for everything, or the one that the test gives. */
#define _GNU_SOURCE
#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <limits.h>
#include <pwd.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

/* a test that needs another list gives its own */
const char *nodisks_mounts;
/* a test that has gone into a root of its own (chroot in its own namespaces) sets it: nothing of the computer's is in there, its mount table neither */
int nodisks_own_root;

static char own[6][PATH_MAX], home[PATH_MAX];
static int nown;
static char tables[2][40];               /* as /proc/self/mounts, and as mountinfo */
static int under(const char *p, const char *dir) { size_t n = strlen(dir); return n && !strncmp(p, dir, n) && (p[n] == '/' || !p[n]); }
static void mine(const char *p) { if (p && *p && nown < 6 && realpath(p, own[nown])) nown++; }
static void made_up(char to[40], const char *text) {
    int m = memfd_create("made up", MFD_CLOEXEC), fd = m < 0 ? -1 : fcntl(m, F_DUPFD_CLOEXEC, 700);
    if (fd < 0) fd = m;
    if (fd < 0 || write(fd, text, strlen(text)) != (ssize_t)strlen(text)) { fputs("NODISKS: no made-up list of disks\n", stderr); abort(); }
    if (fd != m) close(m);
    snprintf(to, 40, "/proc/self/fd/%d", fd);           /* (each one that opens it reads it from the beginning) */
}
__attribute__((constructor)) static void begin(void) {
    made_up(tables[0], "none / tmpfs rw 0 0\n");
    made_up(tables[1], "1 0 0:1 / / rw - tmpfs none rw\n");
    char cwd[PATH_MAX], *s;
    mine(getenv("TMPDIR")); mine("/tmp"); mine("/dev/shm"); mine("/var/tmp");
    if (getcwd(cwd, sizeof cwd)) { if ((s = strrchr(cwd, '/')) && s != cwd && !strcmp(s, "/server")) *s = 0; mine(cwd); }
    const struct passwd *pw = getpwuid(getuid());
    if (pw && pw->pw_dir && strlen(pw->pw_dir) > 1) snprintf(home, sizeof home, "%s", pw->pw_dir);
}
static int table(const char *p) {
    if (!strncmp(p, "/proc/", 6)) { const char *e = strrchr(p, '/'); return !strcmp(e, "/mountinfo") || !strcmp(e, "/mounts") || !strcmp(e, "/mountstats"); }
    return !strcmp(p, "/etc/mtab");
}
__attribute__((noreturn)) static void stop(const char *p, const char *what) {
    char m[PATH_MAX + 200];
    int n = snprintf(m, sizeof m, "NODISKS: a test was about to open %s, %s. It has to use made-up ones (tests/nodisks.c)\n", p, what);
    if (write(2, m, (size_t)n)) {}
    abort();
}
/* the path to open */
static const char *look(const char *p) {
    static const char *const roots[] = { "/media", "/run/media", "/mnt" };
    static __thread char one[PATH_MAX], held[PATH_MAX];
    if (!p || *p != '/' || nodisks_own_root) return p;
    const char *given = p;
    if (table(p)) return nodisks_mounts ? nodisks_mounts : tables[!strcmp(strrchr(p, '/'), "/mountinfo")];
    int fd, len = 0;
    if (sscanf(p, "/proc/self/fd/%d%n", &fd, &len) == 1 && (p[len] == '/' || !p[len])) {          /* a folder that is open, or inside it: where that one is */
        char l[64];
        snprintf(l, sizeof l, "/proc/self/fd/%d", fd);
        ssize_t n = readlink(l, held, sizeof held - 1);
        if (n == 1) n = 0;                               /* (the root) */
        if (n >= 0 && held[0] == '/' && (size_t)n + strlen(p + len) < sizeof held) { strcpy(held + n, p + len); p = held; }
    }
    for (int i = 0; i < nown; i++) if (under(p, own[i])) return given;
    for (int i = 0; i < 3; i++) {
        size_t n = strlen(roots[i]);
        struct stat st;
        if (!under(p, roots[i])) continue;
        while (p[n] == '/') n++;
        n += strcspn(p + n, "/");
        if (n >= sizeof one) continue;
        memcpy(one, p, n);
        one[n] = 0;
        if (!fstatat(AT_FDCWD, one, &st, 0)) stop(p, "a disk of this computer");          /* (one that isn't there is made up) */
    }
    const char *b = strstr(p, "/LordOS-Backups");
    if (b && (!b[15] || b[15] == '/')) stop(p, "backups of this computer");
    if (*home && under(p, home) && (under(p + strlen(home), "/.local/share/lordos") || under(p + strlen(home), "/.config/lordos"))) stop(p, "what LordOS keeps of whoever runs the test");
    return given;
}

#define REAL(name) (real ? real : (*(void **)&real = dlsym(RTLD_NEXT, name), real))
static mode_t mode_of(int flags, va_list ap) { return flags & O_CREAT || (flags & O_TMPFILE) == O_TMPFILE ? va_arg(ap, mode_t) : 0; }
int open(const char *p, int flags, ...) {
    static int (*real)(const char *, int, ...);
    va_list ap;
    va_start(ap, flags);
    mode_t m = mode_of(flags, ap);
    va_end(ap);
    return REAL("open")(look(p), flags, m);
}
int openat(int dir, const char *p, int flags, ...) {
    static int (*real)(int, const char *, int, ...);
    va_list ap;
    va_start(ap, flags);
    mode_t m = mode_of(flags, ap);
    va_end(ap);
    return REAL("openat")(dir, look(p), flags, m);
}
/* (openat2 has no function of its own) */
long syscall(long number, ...) {
    static long (*real)(long, ...);
    va_list ap;
    long a[6];
    va_start(ap, number);
    for (int i = 0; i < 6; i++) a[i] = va_arg(ap, long);
    va_end(ap);
    if (number == SYS_openat2) a[1] = (long)look((const char *)a[1]);
    return REAL("syscall")(number, a[0], a[1], a[2], a[3], a[4], a[5]);
}
DIR *opendir(const char *p) { static DIR *(*real)(const char *); return REAL("opendir")(look(p)); }
FILE *fopen(const char *p, const char *mode) { static FILE *(*real)(const char *, const char *); return REAL("fopen")(look(p), mode); }
