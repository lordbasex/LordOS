/* nodisks.c — linked in every test program of Backups: none of them looks at the disks, the backups or the settings of the computer it runs on. One that tries stops
 * there, with what it was about to open. (On 2026-12-29 a test of a change of the keys listed the maintainer's own LordOS-Backups folders: its code looked at every
 * mounted disk, and the test's fsops let it.)
 *
 * What isn't opened: the list of mounted disks; /media, /run/media and /mnt, and what there really is in them; a LordOS-Backups folder; and ~/.local/share/lordos and
 * ~/.config/lordos of whoever runs it. All but the first are right inside the test's own folder ($TMPDIR, /tmp, /dev/shm, /var/tmp), and the repository can be read. */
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
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

/* a test that needs such a list gives its own: whoever reads the computer's gets that one */
const char *nodisks_mounts;
/* a test that has gone into a root of its own (chroot in its own namespaces) sets it: nothing of the computer's is in there, its mount table neither */
int nodisks_own_root;

static char own[6][PATH_MAX], home[PATH_MAX];
static int nown;
static int under(const char *p, const char *dir) { size_t n = strlen(dir); return n && !strncmp(p, dir, n) && (p[n] == '/' || !p[n]); }
static void mine(const char *p) { if (p && *p && nown < 6 && realpath(p, own[nown])) nown++; }
__attribute__((constructor)) static void begin(void) {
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
    static __thread char one[PATH_MAX];
    if (!p || *p != '/' || nodisks_own_root) return p;
    if (table(p)) { if (!nodisks_mounts) stop(p, "this computer's list of disks"); return nodisks_mounts; }
    for (int i = 0; i < nown; i++) if (under(p, own[i])) return p;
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
    return p;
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
DIR *opendir(const char *p) { static DIR *(*real)(const char *); return REAL("opendir")(look(p)); }
FILE *fopen(const char *p, const char *mode) { static FILE *(*real)(const char *, const char *); return REAL("fopen")(look(p), mode); }
