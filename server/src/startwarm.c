/* startwarm.c — see startwarm.h. */
#include "startwarm.h"

#include "apps.h"
#include "ui/fonts.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

/* the catalogs (assets/locales/<language>/<namespace>.json) the desktop asks for in its first seconds; one missing
 * here is only read later, on the main thread, as before */
static const char *const START_NAMESPACES[] = { "shell", "apps", "errors", "format", "privacy", "flathub", "hands", "help", "mascot", NULL };

#define SETTINGS_READ_MAX (4u << 20)

static StartWarm plan;
static atomic_int done;

int startwarm_done(void) { return atomic_load(&done); }

static int lang_ok(const char *s, size_t n) {
    if (!n || n >= 16) return 0;
    for (size_t i = 0; i < n; i++) if (!isalpha((unsigned char)s[i]) && s[i] != '-') return 0;
    return 1;
}

void startwarm_language(const char *text, const char *fallback, char *out, size_t n) {
    if (!n) return;
    out[0] = 0;
    const char *k = text ? strstr(text, "\"language\"") : NULL;
    if (k) {
        k += 10;
        while (*k == ' ' || *k == '\t' || *k == '\n' || *k == '\r') k++;
        if (*k == ':') {
            k++;
            while (*k == ' ' || *k == '\t' || *k == '\n' || *k == '\r') k++;
            const char *e = *k == '"' ? strchr(k + 1, '"') : NULL;
            if (e && lang_ok(k + 1, (size_t)(e - k - 1)) && (size_t)(e - k - 1) < n) {
                snprintf(out, n, "%.*s", (int)(e - k - 1), k + 1);
                return;
            }
        }
    }
    if (fallback && lang_ok(fallback, strlen(fallback)) && strlen(fallback) < n) snprintf(out, n, "%s", fallback);
}

/* the whole file into the page cache (at most max bytes); text gets a copy when asked (NUL-terminated, malloc) */
static void warm_file(const char *path, size_t max, char **text) {
    if (text) *text = NULL;
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY);
    if (fd < 0) return;
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || (size_t)st.st_size > max) { close(fd); return; }
    char *buf = text ? malloc((size_t)st.st_size + 1) : NULL;
    static char scratch[64 * 1024];
    size_t got = 0;
    for (;;) {
        ssize_t r = buf ? read(fd, buf + got, (size_t)st.st_size - got) : read(fd, scratch, sizeof scratch);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) break;
        got += (size_t)r;
        if (buf && got >= (size_t)st.st_size) break;
    }
    close(fd);
    if (buf) { buf[got] = 0; *text = buf; }
}

static void warm_stat(const char *path) {
    struct stat st;
    (void)stat(path, &st);
}

/* every language's meta.json in a locales folder (lord.locale.languages), as js_sys.c lists them */
static void warm_languages(const char *root) {
    DIR *d = opendir(root);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.' || strlen(e->d_name) > 32) continue;
        char p[PATH_MAX + 64];
        if ((size_t)snprintf(p, sizeof p, "%s/%s/meta.json", root, e->d_name) < sizeof p) warm_file(p, 4096, NULL);
    }
    closedir(d);
}

static void warm_catalogs(const char *root, const char *lang) {
    for (int i = 0; START_NAMESPACES[i]; i++) {
        char p[PATH_MAX + 64];
        if ((size_t)snprintf(p, sizeof p, "%s/%s/%s.json", root, lang, START_NAMESPACES[i]) < sizeof p) warm_file(p, 1u << 20, NULL);
    }
}

/* the GTK themes portal.c's theme_installed looks at, and their index.theme */
static void warm_gtk_themes(void) {
    DIR *d = opendir("/usr/share/themes");
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.' || strlen(e->d_name) > 64) continue;
        char p[256];
        snprintf(p, sizeof p, "/usr/share/themes/%s/gtk-3.0/gtk.css", e->d_name);
        warm_stat(p);
        snprintf(p, sizeof p, "/usr/share/themes/%s/index.theme", e->d_name);
        warm_file(p, 8192, NULL);
    }
    closedir(d);
}

static void *run(void *arg) {
    (void)arg;
    /* behind the main thread for the CPU and the disk: nice 10, the lowest best-effort I/O priority (never "idle":
     * on a busy disk that could wait forever) */
    pid_t tid = (pid_t)syscall(SYS_gettid);
    setpriority(PRIO_PROCESS, (id_t)tid, 10);
    syscall(SYS_ioprio_set, 1 /* IOPRIO_WHO_PROCESS */, (int)tid, (2 << 13) | 7 /* IOPRIO_CLASS_BE, level 7 */);

    char p[PATH_MAX + 64], lang[32];
    char *settings = NULL;
    if (plan.home[0] && (size_t)snprintf(p, sizeof p, "%s/.config/lordos/settings.json", plan.home) < sizeof p)
        warm_file(p, SETTINGS_READ_MAX, &settings);
    startwarm_language(settings, plan.lang, lang, sizeof lang);
    free(settings);

    if (!plan.greeter) warm_gtk_themes();
    char user_root[PATH_MAX + 64] = "", sys_root[PATH_MAX + 64] = "";
    if (plan.home[0]) snprintf(user_root, sizeof user_root, "%s/.local/share/lordos/locales", plan.home);
    if (plan.assets[0]) snprintf(sys_root, sizeof sys_root, "%s/locales", plan.assets);
    if (sys_root[0]) warm_languages(sys_root);
    if (user_root[0]) warm_languages(user_root);
    const char *langs[2] = { lang, strcmp(lang, "en") ? "en" : NULL };
    for (int i = 0; i < 2; i++) {
        if (!langs[i] || !langs[i][0]) continue;
        if (user_root[0]) warm_catalogs(user_root, langs[i]);
        if (sys_root[0]) warm_catalogs(sys_root, langs[i]);
    }
    if (!plan.greeter) apps_warm(plan.home[0] ? plan.home : NULL);
    atomic_store(&done, 1);
    return NULL;
}

int startwarm_start(const StartWarm *p) {
    static int started;
    if (started || !p) return -1;
    started = 1;
    plan = *p;
    /* the font catalog on a thread of its own, first: the first layout needs it (fonts.c fonts_scan_async) */
    fonts_scan_async(plan.fonts[0] ? plan.fonts : NULL, plan.home[0] ? plan.home : NULL);
    pthread_t th;
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&at, 256 * 1024);
    sigset_t all, old;
    sigfillset(&all);
    pthread_sigmask(SIG_BLOCK, &all, &old);             /* signals stay with the main thread */
    int e = pthread_create(&th, &at, run, NULL);
    pthread_sigmask(SIG_SETMASK, &old, NULL);
    pthread_attr_destroy(&at);
    return e ? -1 : 0;
}
