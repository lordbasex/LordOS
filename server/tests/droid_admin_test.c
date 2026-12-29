/* droid_admin_test.c — Android's closed admin actions (src/droid/droid_admin.c; LordOS-bridge docs/ANDROID.md §6, hooks
 * X1, X3, X5 and the lifecycle's freeze) with every program faked and every folder under build/droida: the
 * argument words, who may ask, the binder nodes, start/stop/freeze against a fake cgroup and the removal that never
 * follows a link (the images are the lordos-android-image package's files: docs/ANDROID-IMAGE-PACKAGE.md). Every refusal is checked to run no program and write nothing. Run from server/. */
#include "../src/droid/droid_admin.h"
#include "../src/pkg/crypto.h"

#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int bad;
#define CHECK(c, ...) do { if (!(c)) { bad++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define D "build/droida"

/* ---- the admin helper's side, faked ---- */
static char said[512];                      /* the last OK/ERR line */
static char ran[4096];                      /* every program "run", one argv a line */
static int fail_prog;                       /* 1: the next programs exit 1 */
static int modprobe_makes_nodes = 1;
static int adb_rc;                          /* what lord-droid adb-on and adb-off exit with */
static char asked_pass[300];                /* the password users_verify_requester was given (users_admin.c's own: users-admin-test) */

void admin_say(const char *kind, const char *fmt, ...) {
    if (!strcmp(kind, "PROGRESS") || !strcmp(kind, "LOG")) return;
    char line[400];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    snprintf(said, sizeof said, "%s %s", kind, line);
}

static void put(const char *path, const void *data, size_t n, mode_t mode) {
    unlink(path);
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, mode);
    if (fd < 0 || (n && write(fd, data, n) != (ssize_t)n)) { printf("cannot write %s: %s\n", path, strerror(errno)); exit(1); }
    close(fd);
    chmod(path, mode);
}
static void sh(const char *cmd) { if (system(cmd)) printf("(%s failed)\n", cmd); }
/* the file's first bytes are want */
static int file_is(const char *path, const char *want) {
    char b[16] = "";
    int fd = open(path, O_RDONLY);
    if (fd < 0) return 0;
    ssize_t r = read(fd, b, sizeof b - 1);
    close(fd);
    return r >= (ssize_t)strlen(want) && !memcmp(b, want, strlen(want));
}

int users_verify_requester(const AdminReq *r, const char *pass, const char *what) {
    (void)r;
    snprintf(asked_pass, sizeof asked_pass, "%s", pass);
    if (strcmp(what, "android-adb")) return 0;
    if (!strcmp(pass, "right one")) return 1;
    admin_say("ERR", "users.wrongPassword");
    return 0;
}

static char child_at_stop;                   /* the child's cgroup.freeze when the fake lord-droid stop ran */
int admin_run(const char *const argv[]) {
    size_t o = strlen(ran);
    for (int i = 0; argv[i]; i++) o += (size_t)snprintf(ran + o, sizeof ran - o, "%s%s", i ? " " : "", argv[i]);
    snprintf(ran + o, sizeof ran - o, "\n");
    if (fail_prog) return 1;
    const char *p = argv[0];
    if (!strcmp(p, DROIDA_MODPROBE) && modprobe_makes_nodes && !strcmp(argv[1], "binder_linux")) {
        put(D "/dev/binder", "", 0, 0600); put(D "/dev/hwbinder", "", 0, 0600); put(D "/dev/vndbinder", "", 0, 0600);
    }
    if (!strcmp(p, DROIDA_PROG) && !strncmp(argv[1], "adb-", 4)) return adb_rc;
    if (!strcmp(p, DROIDA_PROG) && !strcmp(argv[1], "start")) {          /* lord-droid's cgroups: the unit, Android's child */
        mkdir(D "/cgroup/lordos-android-1000.service", 0755);
        mkdir(D "/cgroup/lordos-android-1000.service/android", 0755);
        put(D "/cgroup/lordos-android-1000.service/android/cgroup.freeze", "0\n", 2, 0644);
    }
    if (!strcmp(p, DROIDA_PROG) && !strcmp(argv[1], "stop")) {      /* what Android's child said when the stop ran */
        int fd = open(D "/cgroup/lordos-android-1000.service/android/cgroup.freeze", O_RDONLY | O_NONBLOCK);   /* a FIFO case too */
        child_at_stop = '-';
        if (fd >= 0) { if (read(fd, &child_at_stop, 1) != 1) child_at_stop = '?'; close(fd); }
        sh("rm -rf " D "/cgroup/lordos-android-1000.service");
    }
    if (!strcmp(p, DROIDA_SYSTEMCTL) && (!strcmp(argv[1], "freeze") || !strcmp(argv[1], "thaw")))
        put(D "/cgroup/lordos-android-1000.service/cgroup.freeze", !strcmp(argv[1], "freeze") ? "1\n" : "0\n", 2, 0644);
    return 0;
}

static void clear(void) { said[0] = 0; ran[0] = 0; fail_prog = 0; }
static int said_is(const char *s) { return !strncmp(said, s, strlen(s)); }

static char home[512];
static void hexof(const void *data, size_t n, char out[65]) {
    uint8_t h[32];
    sha256(data, n, h);
    for (int i = 0; i < 32; i++) sprintf(out + 2 * i, "%02x", h[i]);
}
static int exists(const char *p) { struct stat st; return lstat(p, &st) == 0; }

/* ---- the Store's apps: the fake lord-fdroid prints D/fdroid.out and exits with D/fdroid.rc; the fake lord-droid writes
 * its arguments to D/droid.argv, its stdin to D/droid.stdin and exits with D/droid.rc ---- */
static char apkdir[700];
static void app_setup(const char *cwd) {
    char sc[2000];
    snprintf(sc, sizeof sc, "#!/bin/sh\ncat %s/" D "/fdroid.out\nexit $(cat %s/" D "/fdroid.rc)\n", cwd, cwd);
    put(D "/bin/lord-fdroid", sc, strlen(sc), 0755);
    snprintf(sc, sizeof sc, "#!/bin/sh\necho \"$*\" > %s/" D "/droid.argv\ncat > %s/" D "/droid.stdin\nexit $(cat %s/" D "/droid.rc)\n", cwd, cwd, cwd);
    put(DROIDA_PROG, sc, strlen(sc), 0755);
    put(D "/fdroid.rc", "0\n", 2, 0644);
    put(D "/droid.rc", "0\n", 2, 0644);
    snprintf(apkdir, sizeof apkdir, "%s/.local/share/lordos/android/store/apk", home);
    snprintf(sc, sizeof sc, "mkdir -p %s", apkdir);
    sh(sc);
}
static void fdroid_says(const char *line, const char *rc) { put(D "/fdroid.out", line, strlen(line), 0644); put(D "/fdroid.rc", rc, strlen(rc), 0644); }
static void droid_rc(const char *rc) { put(D "/droid.rc", rc, strlen(rc), 0644); }
static char *slurp(const char *p, size_t *n) {
    static char b[4096];
    int fd = open(p, O_RDONLY);
    ssize_t k = fd >= 0 ? read(fd, b, sizeof b - 1) : -1;
    if (fd >= 0) close(fd);
    if (k < 0) return NULL;
    b[k] = 0;
    if (n) *n = (size_t)k;
    return b;
}

extern void (*droida_test_after_copy)(void);
extern int droida_test_app_secs;
extern const char *droida_test_app_ready;
/* seconds since the program made its "ready" file: the limit starts there, so how long the machine took to start it isn't
 * measured */
static double since_ready(const char *f) {
    struct stat st;
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    return stat(f, &st) ? 1e9 : (double)(t.tv_sec - st.st_mtim.tv_sec) + (double)(t.tv_nsec - st.st_mtim.tv_nsec) / 1e9;
}
static const char *tamper_path;
static void tamper(void) {
    int fd = open(tamper_path, O_WRONLY);
    if (fd >= 0) { if (pwrite(fd, "X", 1, 0) != 1) printf("(tamper failed)\n"); close(fd); }
}

static void reset(void) {
    sh("rm -rf " D);
    sh("mkdir -p " D "/bin " D "/var " D "/cgroup " D "/dev " D "/outside");
    put(DROIDA_PROG, "#!/bin/sh\n", 10, 0755);
    clear();
}

/* a child that holds D/dpkg/<name> as dpkg does (fcntl write lock) until killed; its pid, or -1 */
static pid_t hold_lock(const char *name) {
    char p[256];
    snprintf(p, sizeof p, D "/dpkg/%s", name);
    int ready[2];
    if (pipe(ready)) return -1;
    pid_t pid = fork();
    if (pid == 0) {
        int fd = open(p, O_RDWR | O_CREAT, 0640);
        struct flock fl = { .l_type = F_WRLCK, .l_whence = SEEK_SET };
        char ok = fd >= 0 && !fcntl(fd, F_SETLK, &fl) ? 'y' : 'n';
        if (write(ready[1], &ok, 1) != 1) _exit(1);
        for (;;) pause();
    }
    close(ready[1]);
    char ok = 0;
    if (pid < 0 || read(ready[0], &ok, 1) != 1 || ok != 'y') { if (pid > 0) { kill(pid, SIGKILL); waitpid(pid, NULL, 0); } pid = -1; }
    close(ready[0]);
    return pid;
}
static void release_lock(pid_t pid) { if (pid > 0) { kill(pid, SIGKILL); waitpid(pid, NULL, 0); } }

int main(void) {
    umask(022);                                 /* the fakes stand for root's folders: never group-writable, whatever the shell's umask */
    char cwd[400];
    if (!getcwd(cwd, sizeof cwd)) return 1;
    snprintf(home, sizeof home, "%s/" D "/home", cwd);
    AdminReq me = { .id = 1, .user = "tester", .home = home, .uid = 1000, .gid = getgid(), .admin = 1 };
    AdminReq plain = me;
    plain.admin = 0;
    AdminReq nobody = me;
    nobody.uid = 999;

    /* ---- the words ---- */
    char r[16];
    CHECK(droida_uid_ok(1000) && droida_uid_ok(2023) && !droida_uid_ok(999) && !droida_uid_ok(2024) && !droida_uid_ok(0), "uid range");
    CHECK(!strcmp(droida_slot_target(DROIDA_SLOT_SYSTEM), "system.img") && !strcmp(droida_slot_target(DROIDA_SLOT_VENDOR), "vendor.img") &&
          !droida_slot_target(DROIDA_SLOTS), "the images' names");
    int mic = 0;
    CHECK(droida_start_arg("", 0, r, &mic) == 0 && !r[0] && !mic, "no gpu");
    CHECK(droida_start_arg("gpu=renderD128", 14, r, &mic) == 0 && !strcmp(r, "renderD128") && !mic, "gpu 128");
    CHECK(droida_start_arg("gpu=renderD255", 14, r, &mic) == 0 && !strcmp(r, "renderD255"), "gpu 255");
    /* X28 (2026-12-21, Claude Security F1): the microphone is never an argument of android-start, in any position */
    CHECK(droida_start_arg("mic=on", 6, r, &mic) < 0 && !mic, "mic=on refused");
    CHECK(droida_start_arg("gpu=renderD129 mic=on", 21, r, &mic) < 0 && !mic, "gpu and mic refused");
    CHECK(droida_start_arg("mic=on gpu=renderD129", 21, r, &mic) < 0 && !mic, "mic first refused");
    static const char *const no_start[] = { "gpu=renderD127", "gpu=renderD256", "gpu=renderD0128", "gpu=card0", "gpu=renderD12x",
        "gpu=/dev/dri/renderD128", "gpu=renderD128 ", " gpu=renderD128", "gpu=renderD128 --mic", "1000", "--uid 0", "uid=0",
        "mic=1", "gpu=", "--display /tmp/x", "mic=on mic=on", "gpu=renderD128 gpu=renderD129", "mic=on  gpu=renderD128",
        "mic=on ", " mic=on", "mic=off", "mic=on --display /x", "mic=on 1000", NULL };
    for (int i = 0; no_start[i]; i++) CHECK(droida_start_arg(no_start[i], strlen(no_start[i]), r, &mic) < 0, "start arg '%s' refused", no_start[i]);
    CHECK(droida_start_arg("gpu=renderD128\0x", 16, r, &mic) < 0, "a NUL inside refused");
    /* QA 2026-12-13 B12: the person's language and time zone for Android's boot properties, the apply-settings grammar */
    {
        DroidaStart ds;
        const char *a1 = "locale=es-AR tz=America/Argentina/Buenos_Aires";
        CHECK(droida_start_parse(a1, strlen(a1), &ds) == 0 && !strcmp(ds.locale, "es-AR") && !strcmp(ds.tz, "America/Argentina/Buenos_Aires") && !ds.mic && !ds.render[0], "locale and tz");
        const char *a2 = "tz=UTC locale=zh-Hant-TW gpu=renderD130";
        CHECK(droida_start_parse(a2, strlen(a2), &ds) == 0 && !strcmp(ds.locale, "zh-Hant-TW") && !strcmp(ds.tz, "UTC") && !ds.mic && !strcmp(ds.render, "renderD130"), "all three, any order");
        const char *a3 = "tz=UTC mic=on locale=zh-Hant-TW gpu=renderD130";
        CHECK(droida_start_parse(a3, strlen(a3), &ds) < 0 && !ds.mic && !ds.locale[0], "mic=on among the others refused, nothing taken");
        CHECK(droida_start_parse("", 0, &ds) == 0 && !ds.locale[0] && !ds.tz[0], "none");
        static const char *const ok_loc[] = { "en", "es", "fil", "es-AR", "es-419", "zh-Hant", "zh-Hant-TW", "sr-Latn-RS", NULL };
        for (int i = 0; ok_loc[i]; i++) CHECK(droida_locale_ok(ok_loc[i]), "locale %s", ok_loc[i]);
        static const char *const no_loc[] = { "", "e", "ES", "es_AR", "es-ar", "es-ARG", "es-AR-x", "english", "es-AR ", "es;id", "es-AR\n", "zh-hant", "zh-Hant-", "es--AR",
            "es-4191", "../x", "es-AR=1", "$(id)", NULL };
        for (int i = 0; no_loc[i]; i++) CHECK(!droida_locale_ok(no_loc[i]), "locale '%s' refused", no_loc[i]);
        static const char *const ok_tz[] = { "UTC", "Europe/Madrid", "America/Argentina/Buenos_Aires", "Etc/GMT+3", "Etc/GMT-14", "America/Port-au-Prince", NULL };
        for (int i = 0; ok_tz[i]; i++) CHECK(droida_tz_ok(ok_tz[i]), "tz %s", ok_tz[i]);
        static const char *const no_tz[] = { "", "/etc/passwd", "Europe/", "Europe//Madrid", "../etc", "Europe/../x", "Europe/.x", "A/B/C/D", "Europe/Mad rid", "Europe/Madrid;id",
            "_x", "Europe/-x", "Europe/Madrid\n", "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", NULL };
        for (int i = 0; no_tz[i]; i++) CHECK(!droida_tz_ok(no_tz[i]), "tz '%s' refused", no_tz[i]);
        CHECK(!droida_locale_ok(NULL) && !droida_tz_ok(NULL), "NULL");
        {   /* the limits: a segment of 30, a whole value of 64 bytes, a locale of 15 */
            char t64[80], t65[96], t92[100], a[140];
            snprintf(t64, sizeof t64, "%.30s/%.30s/%.2s", "Aaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", "Bbbbbbbbbbbbbbbbbbbbbbbbbbbbbb", "Cc");
            snprintf(t65, sizeof t65, "%s%s", t64, "c");
            snprintf(t92, sizeof t92, "%.30s/%.30s/%.30s", "Aaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", "Bbbbbbbbbbbbbbbbbbbbbbbbbbbbbb", "Cccccccccccccccccccccccccccccc");
            CHECK(strlen(t64) == 64 && droida_tz_ok(t64) && !droida_tz_ok(t65) && !droida_tz_ok(t92), "tz: 64 bytes taken, 65 and 92 refused");
            CHECK(droida_tz_ok("Aaaaaaaaaaaaaaaaaaaaaaaaaaaaaa") && !droida_tz_ok("Aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"), "tz: a segment of 30, not 31");
            snprintf(a, sizeof a, "tz=%s", t64);
            CHECK(droida_start_parse(a, strlen(a), &ds) == 0 && !strcmp(ds.tz, t64), "start: the longest tz");
            snprintf(a, sizeof a, "tz=%s", t65);
            CHECK(droida_start_parse(a, strlen(a), &ds) < 0, "start: 65 bytes refused");
            snprintf(a, sizeof a, "tz=%s", t92);
            CHECK(droida_start_parse(a, strlen(a), &ds) < 0 && !ds.tz[0], "start: 92 bytes refused before any copy");
            CHECK(droida_locale_ok("zh-Hant-419") && droida_locale_ok("fil-Latn-PH") && !droida_locale_ok("fil-Latn-4190"), "locale: script and area");
            CHECK(droida_start_parse("locale=fil-Latn-419", 19, &ds) == 0 && !strcmp(ds.locale, "fil-Latn-419"), "start: the longest locale (12)");
            CHECK(droida_start_parse("locale=aaaaaaaaaaaaaaaa", 23, &ds) < 0 && droida_start_parse("locale=aaaaaaaaaaaaaaa", 22, &ds) < 0, "start: 16 and 15 letters refused");
            char r2[16]; int mic2 = 0;
            CHECK(droida_start_arg("gpu=renderD128 locale=es-AR tz=UTC", 34, r2, &mic2) == 0 && !mic2 && !strcmp(r2, "renderD128"), "the two-value form takes the new words and gives only its own");
        }
        static const char *const no_arg[] = { "locale=", "tz=", "locale=es-AR locale=en", "tz=UTC tz=UTC", "locale=es_AR", "tz=/etc/passwd", "locale=es-AR  tz=UTC",
            "locale=es-AR tz=UTC ", "locale=es-AR --tz UTC", "--locale es-AR", "locale=es-AR tz=Europe/../x", "LOCALE=es", "locale=aaaaaaaaaaaaaaaaaaaa",
            "tz=America/Argentina/Buenos_Aires_Buenos_Aires_Buenos_Aires_Buenos_Aires_x", "locale=es-AR microg=on", NULL };
        for (int i = 0; no_arg[i]; i++) CHECK(droida_start_parse(no_arg[i], strlen(no_arg[i]), &ds) < 0 && !ds.locale[0] && !ds.tz[0] && !ds.mic && !ds.render[0], "start arg '%s' refused, nothing taken", no_arg[i]);
        CHECK(droida_start_parse("locale=es-AR\0x", 14, &ds) < 0, "a NUL inside refused");
        /* an older lord-droid doesn't get the options: its usage text has no "[--locale <tag>]" */
        sh("mkdir -p " D "/cap && printf 'usage: lord-droid [--mic] [--microg] <uid>\\n' > " D "/cap/old && "
           "printf 'x [--mic] [--mem MiB] [--locale <tag>] [--tz <Area/City>] <uid>\\n' > " D "/cap/new && : > " D "/cap/empty && ln -sf new " D "/cap/link");
        CHECK(!droida_prog_knows(D "/cap/old", DROIDA_LOCALE_CAP), "an older lord-droid: not passed");
        CHECK(droida_prog_knows(D "/cap/new", DROIDA_LOCALE_CAP), "a lord-droid that names the option");
        CHECK(!droida_prog_knows(D "/cap/empty", DROIDA_LOCALE_CAP) && !droida_prog_knows(D "/cap/link", DROIDA_LOCALE_CAP) &&
              !droida_prog_knows(D "/cap/none", DROIDA_LOCALE_CAP) && !droida_prog_knows(D "/cap/new", ""), "empty, a link, missing, no needle: no");
        /* the capabilities line is asked first (lord-droid's "locale-tz"); the usage text stays for a build before the word */
        sh("printf 'usage: lord-droid <uid>\\nlord-droid-caps: microg microg-vending-remove locale-tz\\n' > " D "/cap/caps && "
           "printf 'usage: lord-droid <uid>\\nlord-droid-caps: microg microg-vending-remove\\n' > " D "/cap/capsold && "
           "printf 'lord-droid-caps: microg xlocale-tz locale-tzx locale-t\\nlocale-tz\\n' > " D "/cap/capsnear && "
           "printf 'lord-droid-caps: locale-tz' > " D "/cap/capsend && ln -sf caps " D "/cap/capslink");
        CHECK(droida_prog_cap(D "/cap/caps", DROIDA_LOCALE_WORD) && droida_prog_cap(D "/cap/caps", "microg") && droida_prog_cap(D "/cap/capsend", DROIDA_LOCALE_WORD),
              "the caps line names the word (in the middle, at the file's end)");
        CHECK(!droida_prog_cap(D "/cap/capsold", DROIDA_LOCALE_WORD) && !droida_prog_cap(D "/cap/capsnear", DROIDA_LOCALE_WORD) && !droida_prog_cap(D "/cap/new", DROIDA_LOCALE_WORD),
              "no word, a longer or shorter word, the word on another line, no caps line: no");
        CHECK(!droida_prog_cap(D "/cap/capslink", DROIDA_LOCALE_WORD) && !droida_prog_cap(D "/cap/none", DROIDA_LOCALE_WORD) && !droida_prog_cap(D "/cap/empty", DROIDA_LOCALE_WORD) &&
              !droida_prog_cap(D "/cap/caps", "") && !droida_prog_cap(D "/cap/caps", "microg locale-tz") && !droida_prog_cap(D "/cap/caps", NULL), "a link, missing, empty, no word, two words: no");
        /* as in the real program (a string of its read-only data): the words end at a NUL; a bare tag; two lines; a tab */
        sh("printf 'lord-droid-caps: a locale-tz\\0junk' > " D "/cap/nul1 && printf 'lord-droid-caps: a\\0locale-tz' > " D "/cap/nul2 && "
           "printf 'lord-droid-caps:' > " D "/cap/bare && printf 'lord-droid-caps:   ' > " D "/cap/barespace && "
           "printf 'lord-droid-caps: a\\nlord-droid-caps: locale-tz\\n' > " D "/cap/two && printf 'lord-droid-caps: a\\tlocale-tz\\n' > " D "/cap/tab");
        CHECK(droida_prog_cap(D "/cap/nul1", DROIDA_LOCALE_WORD) && !droida_prog_cap(D "/cap/nul2", DROIDA_LOCALE_WORD), "the words end at a NUL");
        CHECK(!droida_prog_cap(D "/cap/bare", DROIDA_LOCALE_WORD) && !droida_prog_cap(D "/cap/barespace", DROIDA_LOCALE_WORD), "a bare tag at the file's end: no");
        CHECK(droida_prog_cap(D "/cap/two", DROIDA_LOCALE_WORD) && !droida_prog_cap(D "/cap/tab", DROIDA_LOCALE_WORD), "a second caps line counts; a tab is no separator");
        CHECK(droida_prog_locale(D "/cap/caps"), "locale and tz: by the caps word");
        CHECK(droida_prog_locale(D "/cap/new"), "locale and tz: by the usage text (a build before the word)");
        CHECK(!droida_prog_locale(D "/cap/old") && !droida_prog_locale(D "/cap/capsold") && !droida_prog_locale(D "/cap/capsnear") && !droida_prog_locale(D "/cap/none"),
              "locale and tz: neither says so, not passed");
    }
    CHECK(droida_onoff("on", 2) == 1 && droida_onoff("off", 3) == 0 && droida_onoff("On", 2) < 0 && droida_onoff("", 0) < 0, "on/off");
    CHECK(droida_remove_arg("data", 4) == 0 && droida_remove_arg("all", 3) == 1 && droida_remove_arg("all ", 4) < 0 &&
          droida_remove_arg("/var/lib", 8) < 0, "remove words");
    char unit[64];
    CHECK(droida_unit(1000, unit, sizeof unit) == 0 && !strcmp(unit, "lordos-android-1000.service") && droida_unit(5, unit, sizeof unit) < 0, "unit");

    /* ---- whether ~/Android is shared: the state file's shared= line, exact values only ---- */
    char sh_[16];
    const char *st1 = "pid=5\nlauncher_s=3.10\nshared=on\nrender=renderD128\n";
    CHECK(!strcmp(droida_shared_parse(st1, strlen(st1), sh_, sizeof sh_), "on"), "shared on");
    static const char *const good[] = { "on readonly", "off limit", "off refused", "off mapfail", "off firstboot", "off lost", NULL };
    for (int i = 0; good[i]; i++) {
        char b[64];
        snprintf(b, sizeof b, "pid=1\nshared=%s\n", good[i]);
        CHECK(!strcmp(droida_shared_parse(b, strlen(b), sh_, sizeof sh_), good[i]), "shared %s", good[i]);
    }
    static const char *const bad_[] = { "pid=1\n", "shared=\n", "shared=yes\n", "shared=off\n", "shared=on \n", "shared=off  limit\n",
        "shared=off limit2\n", "shared=on readonly2\n", "shared=on  readonly\n", "xshared=on\n", "shared=off <b>\n", "shared=off firstboot2\n", "shared=off lost \n", "shared=on lost\n", NULL };
    for (int i = 0; bad_[i]; i++) CHECK(!droida_shared_parse(bad_[i], strlen(bad_[i]), sh_, sizeof sh_)[0], "shared not taken: %s", bad_[i]);
    CHECK(!strcmp(droida_shared_parse("shared=on", 9, sh_, sizeof sh_), "on"), "no final newline");
    CHECK(!droida_shared_parse("shared=off mapfail", 18, sh_, 4)[0], "too small a buffer: nothing");
    sh("mkdir -p " D "/run/1000 && printf 'pid=9\\nshared=off limit\\n' > " D "/run/1000/state");
    CHECK(!strcmp(droida_shared(1000, sh_, sizeof sh_), "off limit"), "read from the state file");
    CHECK(!droida_shared(1001, sh_, sizeof sh_)[0] && !droida_shared(5, sh_, sizeof sh_)[0], "no file, or a uid out of range: nothing");
    sh("rm -f " D "/run/1000/state && ln -s /etc/passwd " D "/run/1000/state");
    CHECK(!droida_shared(1000, sh_, sizeof sh_)[0], "a link is never followed");

    /* ---- whether Android's launcher is up (launcher_s >= 0) and what it is busy with (busy=install only) ---- */
    CHECK(droida_ready_parse(st1, strlen(st1)), "launcher up: ready");
    static const char *const notready[] = { "pid=5\nlauncher_s=-1.00\n", "pid=5\n", "launcher_s=\n", "launcher_s=1.\n",
        "launcher_s=.5\n", "launcher_s=1.2.3\n", "launcher_s=3x\n", "xlauncher_s=3\n", "launcher_s=1234567890123\n", NULL };
    for (int i = 0; notready[i]; i++) CHECK(!droida_ready_parse(notready[i], strlen(notready[i])), "not ready: %s", notready[i]);
    CHECK(droida_ready_parse("launcher_s=0", 12), "ready, no final newline");
    char bz[16];
    CHECK(!strcmp(droida_busy_parse("pid=1\nbusy=install\n", 20, bz, sizeof bz), "install"), "busy install");
    static const char *const notbusy[] = { "busy=\n", "busy=installs\n", "busy=install \n", "busy=rm -rf\n", "xbusy=install\n", "pid=1\n", NULL };
    for (int i = 0; notbusy[i]; i++) CHECK(!droida_busy_parse(notbusy[i], strlen(notbusy[i]), bz, sizeof bz)[0], "busy not taken: %s", notbusy[i]);
    /* ---- launch_failed=<package> <unix seconds> (C-1): that exact grammar only ---- */
    {
        char lp[DROIDA_APP_PKG_MAX + 1];
        long long lt = -1;
        const char *okst = "pid=9\nlaunch_failed=org.videolan.vlc 1797223713\nbusy=install\n";
        CHECK(droida_launchfail_parse(okst, strlen(okst), lp, sizeof lp, &lt) && !strcmp(lp, "org.videolan.vlc") && lt == 1797223713LL,
              "launch_failed taken");
        CHECK(droida_launchfail_parse("launch_failed=a.b 5", 19, lp, sizeof lp, &lt) && lt == 5, "no final newline");
        static const char *const badlf[] = { "launch_failed=\n", "launch_failed=org.a.b\n", "launch_failed=org.a.b \n",
            "launch_failed= 5\n", "launch_failed=org.a.b  5\n", "launch_failed=org.a.b 5 \n", "launch_failed=org.a.b 05\n",
            "launch_failed=org.a.b -5\n", "launch_failed=org.a.b 5x\n", "launch_failed=org.a.b 1234567890123\n",
            "launch_failed=org.a.b 5\r\n", "launch_failed=org.a/b 5\n", "launch_failed=../x 5\n", "launch_failed=org.a b 5\n",
            "launch_failed=.a 5\n", "xlaunch_failed=org.a.b 5\n", "launch_failed =org.a.b 5\n", "pid=1\n", NULL };
        for (int i = 0; badlf[i]; i++) {
            lt = -1;
            strcpy(lp, "x");
            CHECK(!droida_launchfail_parse(badlf[i], strlen(badlf[i]), lp, sizeof lp, &lt) && !lp[0] && lt == 0, "launch_failed refused: %s", badlf[i]);
        }
        char longpkg[300] = "launch_failed=a.";
        for (int i = 0; i < 210; i++) strcat(longpkg, "b");
        strcat(longpkg, " 5\n");
        CHECK(!droida_launchfail_parse(longpkg, strlen(longpkg), lp, sizeof lp, &lt), "launch_failed: a package past the limit");
        static const char nul[] = "launch_failed=com.a\0zz 5\n";
        CHECK(!droida_launchfail_parse(nul, sizeof nul - 1, lp, sizeof lp, &lt) && !lp[0], "launch_failed: a NUL in the package");
        /* a state file past the 4096 bytes read: a line cut there is refused or gives an earlier time (never junk) */
        {
            static char big[5000];
            memset(big, 0, sizeof big);
            size_t o = 0;
            for (; o < 4070; o++) big[o] = (o % 60 == 59) ? '\n' : 'x';
            const char *tail = "launch_failed=org.a.b 1797223713\n";
            memcpy(big + o, tail, strlen(tail));
            CHECK(!droida_launchfail_parse(big, 4096, lp, sizeof lp, &lt) || lt < 1797223713LL, "launch_failed: cut at the read's end");
        }
        char small[4];
        CHECK(!droida_launchfail_parse(okst, strlen(okst), small, sizeof small, &lt) && !small[0], "launch_failed: no room");
        sh("rm -f " D "/run/1000/state && printf 'pid=9\\nlaunch_failed=org.a.b 77\\n' > " D "/run/1000/state");
        CHECK(droida_launchfail(1000, lp, sizeof lp, &lt) && !strcmp(lp, "org.a.b") && lt == 77, "launch_failed from the state file");
        CHECK(!droida_launchfail(1001, lp, sizeof lp, &lt) && !lp[0], "launch_failed: no file");
        sh("rm -f " D "/run/1000/state && ln -s /etc/passwd " D "/run/1000/state");
        CHECK(!droida_launchfail(1000, lp, sizeof lp, &lt), "launch_failed: a link is never followed");
    }
    /* ---- net=on|starting|off: whether Android has its network; exactly those words ---- */
    {
        char nt[16];
        char vt[24];
        static const char *const vok[] = { "on", "moving 0", "moving 7", "moving 42", "off choice", "off firstboot", "off limit", "off refused", "off mapfail",
                                           "off space", "off move", "off lost", "off gone", NULL };
        static const char *const vno[] = { "", "ON", "on ", "off", "moving ", "moving 07", "moving 100", "moving 4x", "off  lost", "off lost forever and ever and ever", NULL };
        for (int i = 0; vok[i]; i++) {
            char b[96];
            int bn = snprintf(b, sizeof b, "pid=9\nvolume=%s\nnet=on\n", vok[i]);
            CHECK(!strcmp(droida_volume_parse(b, (size_t)bn, vt), vok[i]), vok[i]);
        }
        for (int i = 0; vno[i]; i++) {
            char b[96];
            int bn = snprintf(b, sizeof b, "volume=%s\n", vno[i]);
            CHECK(!droida_volume_parse(b, (size_t)bn, vt)[0], vno[i]);
        }
        CHECK(!droida_volume_parse("shared=on\n", 10, vt)[0] && !droida_volume_parse(NULL, 0, vt)[0], "no volume line");
        CHECK(droida_volume_path("/home/a", "/home/a/Android/Download") && droida_volume_path("/home/a", "/home/a/Android/DCIM"), "a save folder");
        CHECK(!droida_volume_path("/home/a", "/home/a/Android") && !droida_volume_path("/home/a", "/home/a/Android/Download/x") &&
              !droida_volume_path("/home/a", "/home/ab/Android/Download") && !droida_volume_path("/home/a", "/home/a/Android/Received") &&
              !droida_volume_path("", "/Android/Download") && !droida_volume_path(NULL, "/x"), "not one");
        CHECK(droida_volume_held("on", 0) && droida_volume_held("moving 0", 0) && droida_volume_held("moving 99", 0) && droida_volume_held("", 1), "held while on, during the move and before the state says");
        CHECK(!droida_volume_held("", 0) && !droida_volume_held("off choice", 1) && !droida_volume_held("off lost", 1), "not held when off");
        DroidaStart vs;
        /* the volume is root's saved choice (android-volume), never an argument, in any position */
        static const char *const vargs[] = { "volume=on", "volume=on gpu=renderD128 tz=UTC locale=es-AR", "tz=UTC volume=on", "volume=off", "volume", "volume=/etc", NULL };
        for (int i = 0; vargs[i]; i++) CHECK(droida_start_parse(vargs[i], strlen(vargs[i]), &vs) < 0 && !vs.volume && !vs.render[0] && !vs.tz[0], "'%s' refused", vargs[i]);
        CHECK(!strcmp(droida_net_parse("pid=9\nnet=on\nshared=on\n", 23, nt), "on"), "net on");
        CHECK(!strcmp(droida_net_parse("net=starting\n", 13, nt), "starting"), "net starting");
        CHECK(!strcmp(droida_net_parse("pid=9\nnet=off", 13, nt), "off"), "net off, no final newline");
        static const char *const none[] = { "", "pid=9\n", "net=\n", "net=On\n", "net=offline\n", "net=o\n", "net=off \n", "net= off\n",
            "net=off\r\n", "net =off\n", "xnet=off\n", "net=on off\n", "net=startingg\n", "net\n", "=off\n", "net=<b>off</b>\n",
            "net=offoffoffoffoffoffoffoffoffoff\n", "net=junk\nnet=off\n", NULL };
        for (int i = 0; none[i]; i++) {
            strcpy(nt, "x");
            CHECK(!droida_net_parse(none[i], strlen(none[i]), nt)[0], "net not taken: %s", none[i]);
        }
        CHECK(!droida_net_parse("net=of\0f\n", 10, nt)[0] && !droida_net_parse("net=off\0\n", 9, nt)[0], "net: a NUL inside");
        CHECK(!droida_net_parse(NULL, 0, nt)[0], "net: no text");
        unsigned char junk[4096];
        unsigned x = 2463534242u;
        for (int r = 0; r < 2000; r++) {                /* noise after a real key: a word or nothing, never anything else */
            for (size_t i = 0; i < sizeof junk; i++) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; junk[i] = (unsigned char)x; }
            memcpy(junk, "net=", 4);
            droida_net_parse((char *)junk, sizeof junk, nt);
            if (nt[0] && strcmp(nt, "on") && strcmp(nt, "off") && strcmp(nt, "starting")) { CHECK(0, "net: noise gave %s", nt); break; }
        }
        sh("rm -f " D "/run/1000/state && printf 'pid=9\\nnet=off\\n' > " D "/run/1000/state");
        CHECK(!strcmp(droida_net(1000, nt), "off") && !droida_net(1001, nt)[0], "net from the state file");
        sh("rm -f " D "/run/1000/state && ln -s /etc/passwd " D "/run/1000/state");
        CHECK(!droida_net(1000, nt)[0], "net: a link is never followed");
    }
    /* ---- render=renderD<n>: the card the running Android draws on; exactly that, else the processor ---- */
    {
        char rn[16];
        CHECK(!strcmp(droida_render_parse("pid=9\nrender=renderD129\nshared=on\n", 38, rn), "renderD129"), "render taken");
        CHECK(!strcmp(droida_render_parse("render=renderD128", 17, rn), "renderD128"), "render, no final newline");
        static const char *const none[] = { "pid=9\nrender=\nshared=on\n", "pid=9\n", "render=card0\n", "render=renderD12\n",
            "render=renderD0128\n", "render=renderD128 \n", "render=renderD300\n", "render=/dev/dri/renderD128\n", "xrender=renderD128\n", "", NULL };
        for (int i = 0; none[i]; i++) CHECK(!droida_render_parse(none[i], strlen(none[i]), rn)[0], "render not taken: %s", none[i]);
        CHECK(!droida_render_parse("render=rend\0rD128\n", 18, rn)[0], "render: a NUL inside");
        sh("rm -f " D "/run/1000/state && printf 'pid=9\\nrender=renderD129\\n' > " D "/run/1000/state");
        CHECK(!strcmp(droida_render(1000, rn), "renderD129") && !droida_render(1001, rn)[0], "render from the state file");
        sh("rm -f " D "/run/1000/state && ln -s /etc/passwd " D "/run/1000/state");
        CHECK(!droida_render(1000, rn)[0], "render: a link is never followed");
    }
    int rdy = 1;
    sh("rm -f " D "/run/1000/state && printf 'pid=9\\nlauncher_s=12.50\\nshared=on\\nbusy=install\\n' > " D "/run/1000/state");
    droida_state(1000, sh_, sizeof sh_, &rdy, bz, sizeof bz);
    CHECK(rdy == 1 && !strcmp(sh_, "on") && !strcmp(bz, "install"), "state: ready, shared, busy from one read");
    sh("rm -f " D "/run/1000/state && printf 'pid=9\\nlauncher_s=-1.00\\n' > " D "/run/1000/state");
    droida_state(1000, sh_, sizeof sh_, &rdy, bz, sizeof bz);
    CHECK(rdy == 0 && !sh_[0] && !bz[0], "state: booting");
    sh("rm -f " D "/run/1000/state && ln -s /etc/passwd " D "/run/1000/state");
    droida_state(1000, sh_, sizeof sh_, &rdy, bz, sizeof bz);
    CHECK(rdy == 0 && !sh_[0] && !bz[0], "state: a link is never followed");

    /* ---- the installed image's version (droida_image_version: lord-droid's .image-info, stamped with system.img) ---- */
    {
        DroidaVersion v;
        const char *ok16 = "# lord-droid\nsystem=77 2577756160 1796695211.000000005\nandroid=16\nlineage=23.2\nbuild=20261208\n";
        CHECK(droida_image_version_parse(ok16, strlen(ok16), 77, 2577756160ULL, 1796695211LL, 5, &v) &&
              !strcmp(v.android, "16") && !strcmp(v.lineage, "23.2") && !strcmp(v.day, "20261208") && !v.image[0], "version 16/23.2");
        const char *ok17 = "system=1 2 3.000000000\nandroid=17\nlineage=24.0\nbuild=20261214";      /* no final newline */
        CHECK(droida_image_version_parse(ok17, strlen(ok17), 1, 2, 3, 0, &v) && !strcmp(v.android, "17") &&
              !strcmp(v.lineage, "24.0") && !strcmp(v.day, "20261214") && !v.image[0], "version 17/24.0 (an older record: no image=)");
        /* LordOS's own build number (lord-droid's image=, since 2026-12-20) */
        const char *ok26 = "system=1 2 3.000000000\nandroid=17\nimage=26\nlineage=24.0\nbuild=20261221\n";
        CHECK(droida_image_version_parse(ok26, strlen(ok26), 1, 2, 3, 0, &v) && !strcmp(v.android, "17") && !strcmp(v.image, "26") &&
              !strcmp(v.lineage, "24.0") && !strcmp(v.day, "20261221"), "version 17, build 26");
        const char *ok25b = "system=1 2 3.000000000\nandroid=17\nimage=25b\n";
        CHECK(droida_image_version_parse(ok25b, strlen(ok25b), 1, 2, 3, 0, &v) && !strcmp(v.image, "25b") && !v.lineage[0] && !v.day[0],
              "version 17, build 25b");
        const char *ok8 = "system=1 2 3.000000000\nandroid=17\nimage=1234567a\n";
        CHECK(droida_image_version_parse(ok8, strlen(ok8), 1, 2, 3, 0, &v) && !strcmp(v.image, "1234567a"), "version: an 8-character build");
        const char *only = "system=1 2 3.000000000\nandroid=16\n";
        CHECK(droida_image_version_parse(only, strlen(only), 1, 2, 3, 0, &v) && !strcmp(v.android, "16") && !v.lineage[0] && !v.day[0] && !v.image[0],
              "version: android only");
        /* another image (inode, size, mtime or its nanoseconds changed): nothing */
        CHECK(!droida_image_version_parse(ok16, strlen(ok16), 78, 2577756160ULL, 1796695211LL, 5, &v) && !v.android[0], "stale inode");
        CHECK(!droida_image_version_parse(ok16, strlen(ok16), 77, 2577756161ULL, 1796695211LL, 5, &v), "stale size");
        CHECK(!droida_image_version_parse(ok16, strlen(ok16), 77, 2577756160ULL, 1796695212LL, 5, &v), "stale mtime");
        CHECK(!droida_image_version_parse(ok16, strlen(ok16), 77, 2577756160ULL, 1796695211LL, 6, &v), "stale nanoseconds");
        static const char *const badrec[] = {
            "android=16\n",                                                           /* no stamp */
            "system=1 2 3.000000000 \nandroid=16\n",                                  /* not exactly the stamp */
            "system=1 2 3.000000000\n",                                               /* no android= */
            "system=1 2 3.000000000\nandroid=\n",
            "system=1 2 3.000000000\nandroid=Baklava\n",
            "system=1 2 3.000000000\nandroid=16.\n",
            "system=1 2 3.000000000\nandroid=1..6\n",
            "system=1 2 3.000000000\nandroid=1234567890123\n",                        /* past DROIDA_VER_MAX */
            "system=1 2 3.000000000\nandroid=16\nlineage=23.2<b>\n",
            "system=1 2 3.000000000\nandroid=16\nlineage=\n",
            "system=1 2 3.000000000\nandroid=16\nbuild=2026120\n",
            "system=1 2 3.000000000\nandroid=16\nbuild=202612080\n",
            "system=1 2 3.000000000\nandroid=16\nbuild=2026l208\n",
            "system=1 2 3.000000000\nandroid=17\nimage=\n",
            "system=1 2 3.000000000\nandroid=17\nimage=b25\n",
            "system=1 2 3.000000000\nandroid=17\nimage=25B\n",
            "system=1 2 3.000000000\nandroid=17\nimage=25bb\n",
            "system=1 2 3.000000000\nandroid=17\nimage=25.1\n",
            "system=1 2 3.000000000\nandroid=17\nimage=26<b>\n",
            "system=1 2 3.000000000\nandroid=17\nimage=123456789\n",                    /* past DROIDA_IMAGE_BUILD_MAX */
            "system=1 2 3.000000000\nandroid=17\nimage=1234567ab\n",
            NULL };
        for (int i = 0; badrec[i]; i++)
            CHECK(!droida_image_version_parse(badrec[i], strlen(badrec[i]), 1, 2, 3, 0, &v) && !v.android[0] && !v.image[0] && !v.lineage[0] && !v.day[0],
                  "version refused: %s", badrec[i]);
        static const char nul[] = "system=1 2 3.000000000\nandroid=16\0\n";
        CHECK(!droida_image_version_parse(nul, sizeof nul - 1, 1, 2, 3, 0, &v), "version: a NUL refused");
        CHECK(!droida_image_version_parse(NULL, 0, 1, 2, 3, 0, &v) && !droida_image_version_parse(ok16, strlen(ok16), 77, 2577756160ULL, 1796695211LL, 5, NULL),
              "version: no record, no output");
        /* from the files: the record matches the system.img there now */
        sh("mkdir -p " D "/var/android/images");
        put(D "/var/android/images/system.img", "img", 3, 0644);
        struct stat is;
        CHECK(!stat(D "/var/android/images/system.img", &is), "fake system.img");
        char rec[256];
        int rl = snprintf(rec, sizeof rec, "system=%llu %llu %lld.%09ld\nandroid=17\nimage=26\nlineage=24.0\nbuild=20261214\n",
                          (unsigned long long)is.st_ino, (unsigned long long)is.st_size, (long long)is.st_mtim.tv_sec, is.st_mtim.tv_nsec);
        put(D "/var/android/images/.image-info", rec, (size_t)rl, 0644);
        CHECK(droida_image_version(&v) && !strcmp(v.android, "17") && !strcmp(v.image, "26") && !strcmp(v.lineage, "24.0") && !strcmp(v.day, "20261214"),
              "version from the files");
        chmod(D "/var/android/images/.image-info", 0666);
        CHECK(!droida_image_version(&v), "version: a record anyone could write is refused");
        chmod(D "/var/android/images/.image-info", 0644);
        /* the image replaced (a new inode by rename, as android-image-install does): nothing until the next start */
        put(D "/var/android/images/.system.img.tmp", "img", 3, 0644);
        rename(D "/var/android/images/.system.img.tmp", D "/var/android/images/system.img");
        CHECK(!droida_image_version(&v) && !v.android[0], "version: a replaced image shows nothing");
        unlink(D "/var/android/images/.image-info");
        CHECK(symlink("/etc/passwd", D "/var/android/images/.image-info") == 0, "link made");
        CHECK(!droida_image_version(&v), "version: a link is never followed");
        unlink(D "/var/android/images/.image-info");
        unlink(D "/var/android/images/system.img");
        CHECK(!droida_image_version(&v), "version: no image");
    }

    /* ---- x86-64 only, on the root side too (review of PR #384): every one of them refused and runs nothing ---- */
    droida_test_machine = "aarch64";
    CHECK(!droida_arch_ok(), "aarch64 refused");
    reset();
    droid_act_binder(&me, "", 0);
    CHECK(said_is("ERR android.unsupportedArch") && !ran[0], "binder on arm64: %s %s", said, ran);
    clear();
    droid_act_start(&me, "", 0);
    CHECK(said_is("ERR android.unsupportedArch") && !ran[0], "start on arm64: %s", said);
    droida_test_machine = "x86_64";
    CHECK(droida_arch_ok(), "x86_64 allowed");

    /* ---- X1: binder ---- */
    reset();
    droid_act_binder(&me, "x", 1);
    CHECK(said_is("ERR admin.invalidArgument") && !ran[0], "binder takes no argument, runs nothing: %s", ran);
    clear();
    droid_act_binder(&me, "", 0);
    CHECK(said_is("OK android.binderReady"), "binder: %s", said);
    CHECK(!strcmp(ran, DROIDA_MODPROBE " binder_linux devices=binder,hwbinder,vndbinder\n"
                       DROIDA_MODPROBE " -a ip6_tables ip6table_filter ip6table_mangle ip6table_raw dummy\n"), "modprobe argv: %s", ran);
    clear();
    droid_act_binder(&me, "", 0);
    CHECK(said_is("OK android.binderReady") && !ran[0], "already loaded: nothing run (%s)", ran);
    chmod(D "/dev/binder", 0666);
    clear();
    droid_act_binder(&me, "", 0);
    struct stat st;
    CHECK(said_is("OK") && !stat(D "/dev/binder", &st) && (st.st_mode & 0777) == 0600, "a 0666 node is put back to 0600");
    reset();
    fail_prog = 1;
    droid_act_binder(&me, "", 0);
    CHECK(said_is("ERR android.binderFailed"), "modprobe failed: %s", said);
    reset();
    modprobe_makes_nodes = 0;
    droid_act_binder(&me, "", 0);
    CHECK(said_is("ERR android.binderMissing"), "no nodes after modprobe: %s", said);
    symlink("/dev/null", D "/dev/binder");
    put(D "/dev/hwbinder", "", 0, 0600); put(D "/dev/vndbinder", "", 0, 0600);
    clear();
    droid_act_binder(&me, "", 0);
    CHECK(said_is("ERR android.binderMissing"), "a link as a node is refused: %s", said);
    modprobe_makes_nodes = 1;

    char p[2000];
    /* ---- X3: start, stop, freeze ---- */
    reset();
    for (int i = 0; no_start[i]; i++) {
        clear();
        droid_act_start(&me, no_start[i], strlen(no_start[i]));
        CHECK(said_is("ERR admin.invalidArgument") && !ran[0], "start '%s' runs nothing", no_start[i]);
    }
    clear();
    droid_act_start(&nobody, "", 0);
    CHECK(said_is("ERR android.badPerson") && !ran[0], "uid outside the people's range: %s", said);
    clear();
    droid_act_start(&me, "", 0);
    CHECK(said_is("ERR android.noImages") && !ran[0], "no images: %s (%s)", said, ran);
    chmod(DROIDA_PROG, 0775);
    clear();
    droid_act_start(&me, "", 0);
    CHECK(said_is("ERR android.notInstalled") && !ran[0], "a launcher others may change is never run: %s", said);
    unlink(DROIDA_PROG);
    symlink("/bin/true", DROIDA_PROG);
    clear();
    droid_act_start(&me, "", 0);
    CHECK(said_is("ERR android.notInstalled") && !ran[0], "a linked launcher is never run: %s", said);
    unlink(DROIDA_PROG);
    put(DROIDA_PROG, "#!/bin/sh\n", 10, 0755);
    /* the lordos-android-image package's two files (dpkg puts them there; root's regular files) */
    sh("mkdir -p " D "/var/android/images");
    put(D "/var/android/images/system.img", "s", 1, 0644);
    put(D "/var/android/images/vendor.img", "v", 1, 0644);
    clear();
    droid_act_start(&me, "", 0);
    CHECK(said_is("OK android.started"), "started: %s", said);
    CHECK(strstr(ran, DROIDA_PROG " start --multiwin 1000\n") != NULL, "start argv: %s", ran);
    clear();
    droid_act_start(&me, "", 0);
    CHECK(said_is("OK android.running") && !ran[0], "already running: nothing run (%s)", ran);
    /* lord-droid installing or removing an app (busy=install): no freeze or stop under it; thawing stays possible */
    sh("mkdir -p " D "/run/1000 && printf 'pid=9\\nbusy=install\\n' > " D "/run/1000/state");
    clear();
    droid_act_freeze(&me, "on", 2);
    CHECK(said_is("ERR android.busy") && !ran[0], "no freeze while an app installs: %s", said);
    clear();
    droid_act_stop(&me, "", 0);
    CHECK(said_is("ERR android.busy") && !ran[0], "no stop while an app installs: %s", said);
    clear();
    droid_act_freeze(&me, "off", 3);
    CHECK(said_is("OK android.thawed"), "thawing isn't refused: %s", said);
    sh("rm -rf " D "/run/1000");
    clear();
    droid_act_freeze(&me, "on", 2);
    /* Android's own child cgroup, never systemctl freeze of the unit (systemd refuses to stop a frozen unit, ws244) */
    CHECK(said_is("OK android.frozen") && !ran[0] && file_is(D "/cgroup/lordos-android-1000.service/android/cgroup.freeze", "1"),
          "freeze: %s / %s", said, ran);
    { int fz = 0; CHECK(droida_running(1000, &fz) && fz, "paused reads as frozen"); }
    clear();
    droid_act_freeze(&me, "on", 2);
    CHECK(said_is("OK android.frozen") && !ran[0], "frozen twice runs nothing");
    clear();
    droid_act_start(&me, "", 0);
    CHECK(said_is("OK android.running") && !ran[0] && file_is(D "/cgroup/lordos-android-1000.service/android/cgroup.freeze", "0"),
          "a launch thaws: %s", ran);
    droid_act_freeze(&me, "on", 2);
    clear();
    droid_act_stop(&me, "", 0);
    CHECK(said_is("OK android.stopped") && !strcmp(ran, DROIDA_PROG " stop 1000\n") && child_at_stop == '0',
          "stop thaws first: %s (child %c)", ran, child_at_stop);
    /* freeze off with only the child frozen: written 0, nothing run */
    droid_act_start(&me, "", 0);
    droid_act_freeze(&me, "on", 2);
    clear();
    droid_act_freeze(&me, "off", 3);
    CHECK(said_is("OK android.thawed") && !ran[0] && file_is(D "/cgroup/lordos-android-1000.service/android/cgroup.freeze", "0"),
          "thaw of the child: %s / %s", said, ran);
    /* Android's child not there yet (lord-droid still setting up): no freeze */
    sh("rm -rf " D "/cgroup/lordos-android-1000.service/android");
    clear();
    droid_act_freeze(&me, "on", 2);
    CHECK(said_is("ERR android.freezeFailed") && !ran[0], "no child, no freeze: %s", said);
    droid_act_stop(&me, "", 0);
    /* a unit frozen whole by an earlier LordOS (systemctl freeze) still reads as paused and is thawed with systemctl */
    droid_act_start(&me, "", 0);
    put(D "/cgroup/lordos-android-1000.service/cgroup.freeze", "1\n", 2, 0644);
    { int fz = 0; CHECK(droida_running(1000, &fz) && fz, "an older whole-unit freeze reads as frozen"); }
    clear();
    droid_act_freeze(&me, "off", 3);
    CHECK(said_is("OK android.thawed") && !strcmp(ran, DROIDA_SYSTEMCTL " thaw lordos-android-1000.service\n"), "old freeze thawed: %s", ran);
    put(D "/cgroup/lordos-android-1000.service/cgroup.freeze", "1\n", 2, 0644);
    clear();
    droid_act_stop(&me, "", 0);
    CHECK(said_is("OK android.stopped") && !strcmp(ran, DROIDA_SYSTEMCTL " thaw lordos-android-1000.service\n" DROIDA_PROG " stop 1000\n"),
          "stop thaws an old freeze first: %s", ran);
    /* Android's child a link (never followed): no freeze */
    droid_act_start(&me, "", 0);
    sh("rm -rf " D "/cgroup/lordos-android-1000.service/android && mkdir -p " D "/elsewhere && ln -s " D "/elsewhere " D "/cgroup/lordos-android-1000.service/android");
    clear();
    droid_act_freeze(&me, "on", 2);
    CHECK(said_is("ERR android.freezeFailed") && !ran[0], "a linked child is never frozen: %s", said);
    droid_act_stop(&me, "", 0);
    /* a real child whose cgroup.freeze is a link: never written through; a FIFO there: refused at once, root never waits */
    droid_act_start(&me, "", 0);
    sh("rm -rf " D "/cgroup/lordos-android-1000.service/android && mkdir -p " D "/cgroup/lordos-android-1000.service/android && "
       "printf 0 > " D "/elsewhere/target && ln -s " D "/elsewhere/target " D "/cgroup/lordos-android-1000.service/android/cgroup.freeze");
    clear();
    droid_act_freeze(&me, "on", 2);
    CHECK(said_is("ERR android.freezeFailed") && !ran[0] && file_is(D "/elsewhere/target", "0"),
          "a linked cgroup.freeze is never written through: %s", said);
    sh("rm -f " D "/cgroup/lordos-android-1000.service/android/cgroup.freeze && mkfifo " D "/cgroup/lordos-android-1000.service/android/cgroup.freeze");
    clear();
    droid_act_freeze(&me, "on", 2);
    CHECK(said_is("ERR android.freezeFailed") && !ran[0], "a FIFO for cgroup.freeze refused without waiting: %s", said);
    { int fz = 1; CHECK(droida_running(1000, &fz) && !fz, "a FIFO never reads as paused"); }
    droid_act_stop(&me, "", 0);
    clear();
    droid_act_stop(&me, "", 0);
    CHECK(said_is("OK android.stopped") && !ran[0], "stopped twice runs nothing");
    clear();
    droid_act_stop(&me, "1001", 4);
    CHECK(said_is("ERR admin.invalidArgument") && !ran[0], "stop takes no uid");
    clear();
    droid_act_freeze(&me, "on", 2);
    CHECK(said_is("ERR android.notRunning") && !ran[0], "freeze while stopped: %s", said);
    clear();
    droid_act_freeze(&me, "1000", 4);
    CHECK(said_is("ERR admin.invalidArgument") && !ran[0], "freeze word");
    clear();
    droid_act_start(&me, "gpu=renderD129", 14);
    CHECK(said_is("OK android.started") && strstr(ran, DROIDA_PROG " start --multiwin --gpu renderD129 1000\n"), "gpu argv: %s", ran);
    droid_act_stop(&me, "", 0);
    clear();
    droid_act_start(&me, "mic=on", 6);
    CHECK(said_is("ERR admin.invalidArgument") && !ran[0], "mic=on is never an argument of android-start: %s", said);
    clear();
    droid_act_start(&me, "", 0);
    CHECK(said_is("OK android.started") && strstr(ran, DROIDA_PROG " start --multiwin 1000\n"), "no saved choice: no --mic: %s", ran);

    /* ---- X28: the microphone, the choice saved root-side (2026-12-21) ---- */
    char mcn[32];
    CHECK(droida_mic_name(1000, mcn, sizeof mcn) == 0 && !strcmp(mcn, ".1000.mic"), "mic name");
    CHECK(droida_mic_name(0, mcn, sizeof mcn) < 0 && droida_mic_name(999, mcn, sizeof mcn) < 0, "mic name uid range");
    CHECK(droida_mic(1000) == 0, "the microphone is off by default");
    clear();
    droid_act_mic(&me, "off", 3);
    CHECK(said_is("OK android.micOff") && !strcmp(ran, DROIDA_PROG " mic-off 1000\n") && droida_mic(1000) == 0, "mic off: %s", ran);
    clear();
    droid_act_mic(&me, "on", 2);
    CHECK(said_is("OK android.micOn") && !strcmp(ran, DROIDA_PROG " mic-on 1000\n") && droida_mic(1000) == 1, "mic on: saved and applied: %s", ran);
    {
        struct stat mst;
        CHECK(!lstat(D "/var/android/.1000.mic", &mst) && S_ISREG(mst.st_mode) && (mst.st_mode & 07777) == 0640 &&
              mst.st_uid == getuid() && mst.st_gid == me.gid, "mic file is root's 0640, the person's group");
    }
    CHECK(droida_mic(1001) == 0, "one person's microphone choice is not another's");
    /* a running Android whose launcher can't be run is never told "off, done": its microphone may still be attached */
    chmod(DROIDA_PROG, 0775);
    clear();
    droid_act_mic(&me, "off", 3);
    CHECK(said_is("ERR android.micFailed") && !ran[0] && droida_mic(1000) == 0, "mic off, launcher not root's: saved off, but an error: %s", said);
    chmod(DROIDA_PROG, 0755);
    clear();
    droid_act_mic(&me, "on", 2);
    CHECK(said_is("OK android.micOn") && droida_mic(1000) == 1, "mic on again: %s", said);
    static const char *const no_mic[] = { "", "1", "On", "on 1000", "/run/x", NULL };
    for (int i = 0; no_mic[i]; i++) {
        clear();
        droid_act_mic(&me, no_mic[i], strlen(no_mic[i]));
        CHECK(said_is("ERR admin.invalidArgument") && !ran[0], "mic '%s' runs nothing", no_mic[i]);
    }
    /* ---- debugging with adb (2026-12-25): the password, a running and ready Android, nothing saved ---- */
    {
        const char *pw;
        size_t pn;
        CHECK(droida_adb_arg("off", 3, &pw, &pn) == 0 && droida_adb_arg("on\na b", 6, &pw, &pn) == 1 && pn == 3 && !memcmp(pw, "a b", 3), "adb argument");
        static const char *const no_adb[] = { "", "on", "on\n", "On\nx", "off\n", "on\nx\n", "on\nx\ny", "on x", "1", NULL };
        for (int i = 0; no_adb[i]; i++) {
            clear();
            asked_pass[0] = 0;
            droid_act_adb(&me, no_adb[i], strlen(no_adb[i]));
            CHECK(said_is("ERR admin.invalidArgument") && !ran[0] && !asked_pass[0], "adb '%s' runs nothing: %s", no_adb[i], said);
        }
        char big[300];
        memset(big, 'x', sizeof big);
        memcpy(big, "on\n", 3);
        CHECK(droida_adb_arg(big, 3 + 256, &pw, &pn) == 1 && droida_adb_arg(big, 3 + 257, &pw, &pn) < 0 && droida_adb_arg("on\na\0b", 6, &pw, &pn) < 0, "adb password length, no NUL");
        clear();
        droid_act_adb(&me, "on\nright one", 12);
        CHECK(said_is("ERR android.adbFailed") && !ran[0], "a lord-droid without the word adb: %s", said);
        static const char caps[] = "#!/bin/sh\n#lord-droid-caps: microg adb\n";
        put(DROIDA_PROG, caps, sizeof caps - 1, 0755);
        asked_pass[0] = 0;
        sh("mkdir -p " D "/run/1000 && rm -f " D "/run/1000/state && printf 'pid=9\\nlauncher_s=-1.00\\n' > " D "/run/1000/state");
        clear();
        droid_act_adb(&me, "on\nright one", 12);
        CHECK(said_is("ERR android.notRunning") && !ran[0] && !asked_pass[0], "still starting: no attempt is counted: %s", said);
        sh("printf 'pid=9\\nlauncher_s=12.50\\n' > " D "/run/1000/state");
        clear();
        droid_act_adb(&me, "on\nwrong", 8);
        CHECK(said_is("ERR users.wrongPassword") && !ran[0] && !strcmp(asked_pass, "wrong"), "wrong password runs nothing: %s", said);
        clear();
        droid_act_adb(&me, "on\nright one", 12);
        CHECK(said_is("OK android.adbOn") && !strcmp(ran, DROIDA_PROG " adb-on 1000\n"), "adb on: %s %s", said, ran);
        CHECK(!strstr(ran, "right"), "the password is no argument of a program");
        static const struct { int rc; const char *on, *off; } rcs[] = { { 1, "ERR android.adbFailed", "ERR android.adbOffFailed" }, { 3, "ERR android.adbRefused", "ERR android.adbRefused" }, { 5, "ERR android.notRunning", "ERR android.notRunning" } };
        for (int i = 0; i < 3; i++) {
            adb_rc = rcs[i].rc;
            clear(); droid_act_adb(&me, "on\nright one", 12); CHECK(said_is(rcs[i].on), "adb-on exits %d: %s", adb_rc, said);
            clear(); droid_act_adb(&me, "off", 3); CHECK(said_is(rcs[i].off), "adb-off exits %d: %s", adb_rc, said);
        }
        adb_rc = 0;
        clear();
        asked_pass[0] = 0;
        droid_act_adb(&me, "off", 3);
        CHECK(said_is("OK android.adbOff") && !strcmp(ran, DROIDA_PROG " adb-off 1000\n") && !asked_pass[0], "adb off needs no password: %s", ran);
        put(D "/cgroup/lordos-android-1000.service/android/cgroup.freeze", "1\n", 2, 0644);
        clear();
        droid_act_adb(&me, "on\nright one", 12);
        CHECK(said_is("ERR android.notRunning") && !ran[0], "paused: not on: %s", said);
        clear();
        droid_act_adb(&me, "off", 3);
        CHECK(said_is("OK android.adbOff") && ran[0], "paused: off all the same");
        put(D "/cgroup/lordos-android-1000.service/android/cgroup.freeze", "0\n", 2, 0644);
        clear();
        droid_act_adb(&nobody, "on\nright one", 12);
        CHECK(said_is("ERR android.badPerson") && !ran[0], "adb uid range");
        CHECK(droida_adb_parse("pid=9\nadb=on\n", 13) && !droida_adb_parse("adb=off\n", 8) && !droida_adb_parse("adb=one\n", 8) && !droida_adb_parse("xadb=on\n", 8) && !droida_adb_parse("", 0), "the state's adb=");
        CHECK(!droida_adb(1000), "off in the state file");
        sh("printf 'pid=9\\nadb=on\\n' > " D "/run/1000/state");
        CHECK(droida_adb(1000) && access(D "/var/android/.1000.adb", F_OK), "on in the state file, saved nowhere");
        sh("rm -rf " D "/run/1000");
        put(DROIDA_PROG, "#!/bin/sh\n", 10, 0755);
    }
    clear();
    droid_act_mic(&nobody, "on", 2);
    CHECK(said_is("ERR android.badPerson") && !ran[0], "mic uid range");
    droid_act_stop(&me, "", 0);
    clear();
    droid_act_start(&me, "", 0);
    CHECK(said_is("OK android.started") && strstr(ran, DROIDA_PROG " start --multiwin --mic 1000\n"), "start reads the saved microphone choice: %s", ran);
    droid_act_stop(&me, "", 0);
    clear();
    droid_act_mic(&me, "off", 3);
    CHECK(said_is("OK android.micOff") && !ran[0] && droida_mic(1000) == 0 && !exists(D "/var/android/.1000.mic"), "mic off while stopped: saved, nothing run: %s", said);
    clear();
    droid_act_mic(&me, "on", 2);
    CHECK(said_is("OK android.micOn") && !ran[0] && droida_mic(1000) == 1, "mic on while stopped: saved, nothing run: %s", said);
    /* a choice not written by root's helper, or not exactly "1\n", counts as off; a link is never followed */
    put(D "/var/android/.1000.mic", "1\n", 2, 0664);
    CHECK(droida_mic(1000) == -1, "group-writable mic choice refused");
    clear();
    droid_act_start(&me, "", 0);
    CHECK(said_is("OK android.started") && strstr(ran, DROIDA_PROG " start --multiwin 1000\n"), "a bad mic choice starts without --mic: %s", ran);
    droid_act_stop(&me, "", 0);
    unlink(D "/var/android/.1000.mic");
    put(D "/outside/mc", "1\n", 2, 0644);
    snprintf(p, sizeof p, "%s/" D "/outside/mc", cwd);
    symlink(p, D "/var/android/.1000.mic");
    CHECK(droida_mic(1000) == -1, "a mic link is never followed");
    clear();
    droid_act_mic(&me, "on", 2);
    CHECK(said_is("OK android.micOn") && droida_mic(1000) == 1 && exists(D "/outside/mc"), "mic on replaces a link, never writes through it");
    clear();
    droid_act_mic(&me, "off", 3);
    CHECK(said_is("OK android.micOff") && droida_mic(1000) == 0, "mic off");

    /* ---- the volume (2026-12-25): on by default, the person's "off" kept root-side and read by android-start itself ---- */
    char vn[32];
    CHECK(droida_volume_off_name(1000, vn, sizeof vn) == 0 && !strcmp(vn, ".1000.volume-off") && droida_volume_off_name(999, vn, sizeof vn) < 0, "volume name and uid range");
    CHECK(droida_volume_wanted(1000) == 1, "the volume is on by default");
    clear();
    droid_act_start(&me, "", 0);
    CHECK(said_is("OK android.started") && !strstr(ran, "--volume"), "a lord-droid without the word never gets --volume: %s", ran);
    droid_act_stop(&me, "", 0);
    put(DROIDA_PROG, "#!/bin/sh\nlord-droid-caps: volume\n", 34, 0755);
    clear();
    droid_act_start(&me, "", 0);
    CHECK(said_is("OK android.started") && strstr(ran, DROIDA_PROG " start --multiwin --volume 1000\n"), "by default: --volume: %s", ran);
    clear();
    droid_act_volume(&me, "off", 3);
    CHECK(said_is("OK android.volumeOff") && !ran[0] && !droida_volume_wanted(1000), "off while it runs: saved, nothing run (the next start's): %s", said);
    droid_act_stop(&me, "", 0);
    {
        struct stat vst;
        CHECK(!lstat(D "/var/android/.1000.volume-off", &vst) && S_ISREG(vst.st_mode) && (vst.st_mode & 07777) == 0640 &&
              vst.st_uid == getuid() && vst.st_gid == me.gid, "the record is root's 0640, the person's group");
    }
    CHECK(droida_volume_wanted(1001) == 1, "one person's off is not another's");
    clear();
    droid_act_start(&me, "volume=on", 9);
    CHECK(said_is("ERR admin.invalidArgument") && !ran[0], "an argument can't turn it back on: %s", said);
    clear();
    droid_act_start(&me, "", 0);
    CHECK(said_is("OK android.started") && !strstr(ran, "--volume"), "off: no --volume: %s", ran);
    droid_act_stop(&me, "", 0);
    static const char *const no_vol[] = { "", "1", "On", "on 1000", "off ", "volume=on", NULL };
    for (int i = 0; no_vol[i]; i++) {
        clear();
        droid_act_volume(&me, no_vol[i], strlen(no_vol[i]));
        CHECK(said_is("ERR admin.invalidArgument") && !ran[0] && !droida_volume_wanted(1000), "volume '%s' refused, still off", no_vol[i]);
    }
    clear();
    droid_act_volume(&nobody, "off", 3);
    CHECK(said_is("ERR android.badPerson") && !exists(D "/var/android/.0.volume-off"), "volume uid range");
    /* fail closed: a record that isn't as root writes it is an "off"; a link is never followed */
    put(D "/var/android/.1000.volume-off", "0\n", 2, 0640);
    CHECK(!droida_volume_wanted(1000), "other content: off");
    put(D "/var/android/.1000.volume-off", "1\n", 2, 0666);
    CHECK(!droida_volume_wanted(1000), "writable by others: off");
    unlink(D "/var/android/.1000.volume-off");
    snprintf(p, sizeof p, "%s/" D "/outside/none", cwd);
    symlink(p, D "/var/android/.1000.volume-off");
    CHECK(!droida_volume_wanted(1000), "a link: off");
    clear();
    droid_act_volume(&me, "on", 2);
    CHECK(said_is("OK android.volumeOn") && droida_volume_wanted(1000) && !exists(D "/var/android/.1000.volume-off"), "on: the record goes: %s", said);
    put(DROIDA_PROG, "#!/bin/sh\n", 10, 0755);

    /* ---- X19: the camera (android-camera lend|return): only the running Android's own launcher, only two words ---- */
    CHECK(droida_camera_arg("lend", 4) == 1 && droida_camera_arg("return", 6) == 0, "camera words");
    static const char *const no_cam[] = { "", "on", "off", "Lend", "lend ", " lend", "lend\n", "lend 1000", "lend /dev/video0", "return /dev/video0",
        "1000 lend", "--uid 0 lend", "/dev/video0", "lendreturn", "return\tx", NULL };
    for (int i = 0; no_cam[i]; i++) {
        clear();
        droid_act_camera(&me, no_cam[i], strlen(no_cam[i]));
        CHECK(droida_camera_arg(no_cam[i], strlen(no_cam[i])) < 0 && said_is("ERR admin.invalidArgument") && !ran[0], "camera '%s' runs nothing", no_cam[i]);
    }
    CHECK(droida_camera_arg("lend\0x", 6) < 0 && droida_camera_arg(NULL, 0) < 0, "camera: a NUL inside, no argument: refused");
    clear();
    droid_act_camera(&me, "lend", 4);
    CHECK(said_is("ERR android.notRunning") && !ran[0], "camera lend while stopped: %s", said);
    droid_act_start(&me, "", 0);
    clear();
    droid_act_camera(&me, "lend", 4);
    CHECK(said_is("OK android.cameraLent") && !strcmp(ran, DROIDA_PROG " camera 1000 lend\n"), "lend: this person's Android, and nothing else on the command line: %s", ran);
    clear();
    droid_act_camera(&me, "return", 6);
    CHECK(said_is("OK android.cameraReturned") && !strcmp(ran, DROIDA_PROG " camera 1000 return\n"), "return: %s", ran);
    clear();
    droid_act_camera(&nobody, "lend", 4);
    CHECK(said_is("ERR android.badPerson") && !ran[0], "camera uid range");
    chmod(DROIDA_PROG, 0775);
    clear();
    droid_act_camera(&me, "lend", 4);
    CHECK(said_is("ERR android.cameraFailed") && !ran[0], "a launcher that isn't root's alone is never run: %s", said);
    chmod(DROIDA_PROG, 0755);
    droid_act_freeze(&me, "on", 2);
    clear();
    droid_act_camera(&me, "lend", 4);
    CHECK(said_is("ERR android.cameraFailed") && !ran[0], "nothing is lent to a paused Android: %s", said);
    clear();
    droid_act_camera(&me, "return", 6);
    CHECK(said_is("OK android.cameraReturned"), "but it is taken back from one: %s", said);
    droid_act_freeze(&me, "off", 3);
    droid_act_stop(&me, "", 0);
    sh("mkdir -p " D "/cap && printf 'usage\nlord-droid-caps: microg camera app-stop\n' > " D "/cap/cam && printf 'lord-droid: lend camera failed\n' > " D "/cap/cam6 && "
       "printf 'lord-droid-caps: microg cameras xcamera\n' > " D "/cap/camno");
    CHECK(droida_prog_camera(D "/cap/cam") && droida_prog_camera(D "/cap/cam6") && !droida_prog_camera(D "/cap/camno") && !droida_prog_camera(D "/cap/nothere"), "which lord-droid has the command");

    /* ---- M7: microG, the choice saved root-side and read by android-start itself ---- */
    char mgn[32];
    CHECK(droida_microg_name(1000, mgn, sizeof mgn) == 0 && !strcmp(mgn, ".1000.microg"), "microg name");
    CHECK(droida_microg_name(0, mgn, sizeof mgn) < 0 && droida_microg_name(999, mgn, sizeof mgn) < 0, "microg name uid range");
    CHECK(droida_microg(1000) == 0, "microG off by default");
    static const char *const no_microg[] = { "", "1", "On", "on 1000", "on ", " on", "off\n", "/var/lib", "uid=0", NULL };
    for (int i = 0; no_microg[i]; i++) {
        clear();
        droid_act_microg(&me, no_microg[i], strlen(no_microg[i]));
        CHECK(said_is("ERR admin.invalidArgument") && !ran[0] && !exists(D "/var/android/.1000.microg"), "microg '%s' refused, nothing written", no_microg[i]);
    }
    clear();
    droid_act_microg(&me, "on\0x", 4);
    CHECK(said_is("ERR admin.invalidArgument") && !exists(D "/var/android/.1000.microg"), "microg: a NUL inside refused");
    clear();
    droid_act_microg(&nobody, "on", 2);
    CHECK(said_is("ERR android.badPerson") && !ran[0] && !exists(D "/var/android/.0.microg"), "microg uid range");
    clear();
    droid_act_microg(&me, "on", 2);
    CHECK(said_is("OK android.microgOn") && !ran[0] && droida_microg(1000) == 1, "microg on: saved, nothing run: %s", said);
    {
        struct stat mst;
        CHECK(!lstat(D "/var/android/.1000.microg", &mst) && S_ISREG(mst.st_mode) && (mst.st_mode & 07777) == 0640 &&
              mst.st_uid == getuid() && mst.st_gid == me.gid, "microg file is root's 0640, the person's group");
    }
    CHECK(droida_microg(1001) == 0, "one person's choice is not another's");
    clear();
    droid_act_start(&me, "", 0);
    CHECK(said_is("OK android.started") && strstr(ran, DROIDA_PROG " start --multiwin --microg 1000\n"), "start reads the choice: %s", ran);
    droid_act_stop(&me, "", 0);
    clear();
    droid_act_start(&me, "microg=on", 9);
    CHECK(said_is("ERR admin.invalidArgument") && !ran[0], "microG is never an argument of android-start");
    /* a choice not written by root's helper, or not exactly "1\n", counts as off */
    put(D "/var/android/.1000.microg", "1\n", 2, 0664);
    CHECK(droida_microg(1000) == -1, "group-writable choice refused");
    put(D "/var/android/.1000.microg", "yes", 3, 0644);
    CHECK(droida_microg(1000) == -1, "content other than 1 refused");
    unlink(D "/var/android/.1000.microg");
    put(D "/outside/mg", "1\n", 2, 0644);
    snprintf(p, sizeof p, "%s/" D "/outside/mg", cwd);
    symlink(p, D "/var/android/.1000.microg");
    CHECK(droida_microg(1000) == -1, "a link is never followed");
    clear();
    droid_act_start(&me, "", 0);
    CHECK(said_is("OK android.started") && strstr(ran, DROIDA_PROG " start --multiwin 1000\n"), "a bad choice starts without microG: %s", ran);
    droid_act_stop(&me, "", 0);
    clear();
    droid_act_microg(&me, "on", 2);
    CHECK(said_is("OK android.microgOn") && droida_microg(1000) == 1 && exists(D "/outside/mg"), "on replaces a link, never writes through it");
    clear();
    droid_act_microg(&me, "off", 3);
    CHECK(said_is("OK android.microgOff") && !exists(D "/var/android/.1000.microg") && droida_microg(1000) == 0, "microg off");
    clear();
    droid_act_microg(&me, "off", 3);
    CHECK(said_is("OK android.microgOff"), "off twice");
    clear();
    droid_act_start(&me, "", 0);
    CHECK(said_is("OK android.started") && strstr(ran, DROIDA_PROG " start --multiwin 1000\n"), "off: no --microg: %s", ran);
    droid_act_stop(&me, "", 0);

    /* ---- X5: remove ---- */
    reset();
    sh("mkdir -p " D "/var/android/1000/data/app " D "/var/android/1001/data " D "/var/android/images");
    put(D "/var/android/1000/data/app/a.apk", "x", 1, 0644);
    put(D "/var/android/images/system.img", "s", 1, 0644);
    put(D "/outside/keep", "k", 1, 0644);
    droid_act_microg(&me, "on", 2);         /* android-remove must clear it */
    CHECK(droida_microg(1000) == 1, "microg on before remove");
    droid_act_mic(&me, "on", 2);            /* and the microphone's choice */
    CHECK(droida_mic(1000) == 1, "mic on before remove");
    snprintf(p, sizeof p, "%s/" D "/outside", cwd);
    symlink(p, D "/var/android/1000/data/link");
    clear();
    droid_act_remove(&me, "everything", 10);
    CHECK(said_is("ERR admin.invalidArgument") && !ran[0], "remove word");
    clear();
    droid_act_remove(&plain, "all", 3);
    CHECK(said_is("ERR admin.notAdmin") && !ran[0] && exists(D "/var/android/images/system.img"), "all needs an administrator: %s", said);
    mkdir(D "/cgroup/lordos-android-1001.service", 0755);
    clear();
    droid_act_remove(&me, "all", 3);
    CHECK(said_is("ERR android.othersRunning") && exists(D "/var/android/images/system.img"), "all while another person's runs: %s", said);
    /* "all" while another package job holds dpkg's locks (0.8.10.3 VM test: the data went, then pkg-remove failed with
     * pkg.dpkgBusy): refused before anything is touched, the choices included */
    sh("mkdir -p " D "/dpkg && rm -rf " D "/cgroup/lordos-android-1001.service");
    CHECK(droida_dpkg_busy() == 0, "no dpkg lock files: free");
    put(D "/dpkg/lock-frontend", "", 0, 0640);
    put(D "/dpkg/lock", "", 0, 0640);
    CHECK(droida_dpkg_busy() == 0, "lock files nobody holds: free");
    static const char *const locks[] = { "lock-frontend", "lock" };
    for (int i = 0; i < 2; i++) {
        pid_t holder = hold_lock(locks[i]);
        CHECK(holder > 0, "a child holds %s", locks[i]);
        CHECK(droida_dpkg_busy() == 1, "%s held: busy", locks[i]);
        mkdir(D "/cgroup/lordos-android-1000.service", 0755);
        clear();
        droid_act_remove(&me, "all", 3);
        CHECK(said_is("ERR android.pkgBusy") && !ran[0] && exists(D "/var/android/1000/data/app/a.apk") &&
              droida_microg(1000) == 1 && droida_mic(1000) == 1 && exists(D "/var/android/images/system.img"),
              "all while %s is held: nothing touched, not even the stop: %s / %s", locks[i], said, ran);
        sh("rm -rf " D "/cgroup/lordos-android-1000.service");
        release_lock(holder);
    }
    CHECK(droida_dpkg_busy() == 0, "released: free");
    /* the package engine's own lock (a Store download: dpkg's are free, pkg-remove would say pkg.busy) */
    sh("mkdir -p " D "/pkg");
    put(D "/pkg/lock", "", 0, 0600);
    CHECK(droida_dpkg_busy() == 0, "engine lock nobody holds: free");
    {
        int ready[2];
        pid_t holder = -1;
        if (!pipe(ready)) {
            holder = fork();
            if (holder == 0) {
                int fd = open(D "/pkg/lock", O_RDWR);
                char ok = fd >= 0 && !flock(fd, LOCK_EX | LOCK_NB) ? 'y' : 'n';
                if (write(ready[1], &ok, 1) != 1) _exit(1);
                for (;;) pause();
            }
            close(ready[1]);
            char ok = 0;
            if (holder < 0 || read(ready[0], &ok, 1) != 1 || ok != 'y') { release_lock(holder); holder = -1; }
            close(ready[0]);
        }
        CHECK(holder > 0, "a child holds the engine's lock");
        CHECK(droida_dpkg_busy() == 1, "engine lock held: busy");
        clear();
        droid_act_remove(&me, "all", 3);
        CHECK(said_is("ERR android.pkgBusy") && !ran[0] && exists(D "/var/android/1000/data/app/a.apk") && droida_microg(1000) == 1,
              "all while the engine works: nothing touched: %s", said);
        release_lock(holder);
    }
    CHECK(droida_dpkg_busy() == 0, "engine released: free");
    mkdir(D "/cgroup/lordos-android-1001.service", 0755);
    clear();
    droid_act_remove(&nobody, "data", 4);
    CHECK(said_is("ERR android.badPerson") && exists(D "/var/android/1000/data/app/a.apk"), "uid range on remove");
    mkdir(D "/cgroup/lordos-android-1000.service", 0755);
    clear();
    droid_act_remove(&plain, "data", 4);
    CHECK(said_is("OK android.removed") && !exists(D "/var/android/1000") && exists(D "/var/android/1001/data") &&
          exists(D "/var/android/images/system.img"), "data: only this person's: %s", said);
    CHECK(strstr(ran, DROIDA_PROG " stop 1000\n") != NULL, "remove stops Android first: %s", ran);
    CHECK(exists(D "/outside/keep"), "a link inside is removed, never followed");
    CHECK(!exists(D "/var/android/.1000.microg") && droida_microg(1000) == 0, "remove data clears the microG choice");
    sh("rm -rf " D "/cgroup/lordos-android-1001.service");
    clear();
    droid_act_remove(&me, "all", 3);
    CHECK(said_is("OK android.removed") && exists(D "/var/android/images/system.img") && exists(D "/var/android/1001/data"),
          "all: never the images (the package's files, removed by pkg-remove) nor others' data: %s", said);

    /* M7: the choice is cleared even when the stop fails (it goes first) */
    sh("mkdir -p " D "/var/android/1000/data");
    droid_act_microg(&me, "on", 2);
    droid_act_volume(&me, "off", 3);
    mkdir(D "/cgroup/lordos-android-1000.service", 0755);
    clear();
    fail_prog = 1;
    droid_act_remove(&me, "data", 4);
    fail_prog = 0;
    CHECK(!droida_volume_wanted(1000), "a failed removal never turns the volume back on");
    CHECK(said_is("ERR android.stopFailed") && droida_microg(1000) == 0 && droida_mic(1000) == 0, "a failed stop still clears microG and the microphone: %s", said);
    sh("rm -rf " D "/cgroup/lordos-android-1000.service");
    clear();
    droid_act_remove(&me, "data", 4);
    CHECK(said_is("OK android.removed") && !droida_volume_wanted(1000), "a removal that finished keeps the person's off too: %s", said);
    droid_act_volume(&me, "off", 3);

    /* an account removed, or its uid used again: the microG choice, Android and its data go (droid_user_gone) */
    sh("mkdir -p " D "/var/android/1000/data/app " D "/var/android/1001/data");
    droid_act_microg(&me, "on", 2);
    droid_act_mic(&me, "on", 2);
    mkdir(D "/cgroup/lordos-android-1000.service", 0755);
    put(D "/outside/keep2", "k", 1, 0644);
    snprintf(p, sizeof p, "%s/" D "/outside", cwd);
    symlink(p, D "/var/android/1000/data/link");
    clear();
    CHECK(droid_user_gone(1000) == 0, "user gone");
    CHECK(droida_microg(1000) == 0 && droida_mic(1000) == 0 && droida_volume_wanted(1000) && !exists(D "/var/android/1000"), "choices and data gone (the lock file is kept)");
    CHECK(strstr(ran, DROIDA_PROG " stop 1000\n") != NULL, "Android stopped first: %s", ran);
    CHECK(exists(D "/outside/keep2") && exists(D "/var/android/1001/data"), "a link not followed, another person's data kept");
    CHECK(droid_user_gone(999) == 0 && droid_user_gone(0) == 0, "not a person's uid: nothing");
    clear();
    CHECK(droid_user_gone(1000) == 0 && !ran[0], "nothing left: nothing runs");

    /* fail closed: a sweep that can't stop the old Android leaves the marker; nothing of that uid starts or changes
     * until a sweep finishes (android-start and android-microg on try again) */
    sh("mkdir -p " D "/var/android/1000/data/app");
    put(D "/var/android/1000/data/app/old.apk", "o", 1, 0644);
    droid_act_microg(&me, "on", 2);
    mkdir(D "/cgroup/lordos-android-1000.service", 0755);
    clear();
    fail_prog = 1;                                  /* lord-droid stop and systemctl stop both fail */
    CHECK(droid_user_gone(1000) == -1, "sweep fails while the old Android won't stop");
    fail_prog = 0;
    CHECK(droida_leftover(1000) == 1 && exists(D "/var/android/.1000.leftover"), "the marker is left");
    CHECK(droida_microg(1000) == 0, "the microG choice went first anyway");
    CHECK(exists(D "/var/android/1000/data/app/old.apk"), "the data stays while Android runs (never removed under it)");
    {
        struct stat ms;
        CHECK(!lstat(D "/var/android/.1000.leftover", &ms) && (ms.st_mode & 07777) == 0600 && ms.st_uid == getuid(), "marker is root's 0600");
    }
    clear();
    fail_prog = 1;
    droid_act_start(&me, "", 0);
    fail_prog = 0;
    CHECK(said_is("ERR android.leftovers") && !strstr(ran, " start "), "start refused while the sweep still fails: %s / %s", said, ran);
    clear();
    fail_prog = 1;
    droid_act_microg(&me, "on", 2);
    fail_prog = 0;
    CHECK(said_is("ERR android.leftovers") && droida_microg(1000) == 0, "microG on refused while it fails: %s", said);
    clear();
    droid_act_microg(&me, "off", 3);
    CHECK(said_is("OK android.microgOff"), "microG off always works: %s", said);
    clear();
    droid_act_app_remove(&me, "org.example.app", 15);
    CHECK(said_is("ERR android.leftovers"), "the Store's removal refused: %s", said);
    /* the old Android can be stopped now: the next start sweeps, clears the marker and starts */
    sh("mkdir -p " D "/var/android/images");
    put(D "/var/android/images/system.img", "s", 1, 0644);
    put(D "/var/android/images/vendor.img", "v", 1, 0644);
    clear();
    droid_act_start(&me, "", 0);
    CHECK(said_is("OK android.started") && droida_leftover(1000) == 0 && !exists(D "/var/android/1000/data/app/old.apk"),
          "start sweeps first, then starts: %s / %s", said, ran);
    droid_act_stop(&me, "", 0);
    sh("rm -rf " D "/cgroup/lordos-android-1000.service");
    /* the microphone with a marker pending: the sweep first, then the choice; "off" never waits for it */
    put(D "/var/android/.1000.leftover", "", 0, 0600);
    sh("mkdir -p " D "/var/android/1000/data/app");
    clear();
    droid_act_mic(&me, "on", 2);
    CHECK(said_is("OK android.micOn") && droida_leftover(1000) == 0 && !exists(D "/var/android/1000") && droida_mic(1000) == 1, "mic on sweeps first, then saves: %s", said);
    droid_act_mic(&me, "off", 3);
    sh("mkdir -p " D "/var/android/1000/data/app " D "/cgroup/lordos-android-1000.service");
    put(D "/var/android/.1000.leftover", "", 0, 0600);
    clear();
    fail_prog = 1;
    droid_act_mic(&me, "on", 2);
    CHECK(said_is("ERR android.leftovers") && droida_mic(1000) == 0 && !strstr(ran, "mic-on"), "mic on refused while the sweep fails, nothing applied: %s / %s", said, ran);
    fail_prog = 0;
    clear();
    droid_act_mic(&me, "off", 3);
    CHECK(said_is("OK android.micOff") && strstr(ran, "mic-off") && droida_leftover(1000) == 1, "mic off works with the marker there: %s / %s", said, ran);
    sh("rm -rf " D "/cgroup/lordos-android-1000.service " D "/var/android/.1000.leftover " D "/var/android/1000");
    /* the volume's switch with a marker pending: the sweep first, or the next start's would take the new person's "off" with it */
    put(DROIDA_PROG, "#!/bin/sh\nlord-droid-caps: volume\n", 34, 0755);
    put(D "/var/android/.1000.leftover", "", 0, 0600);
    sh("mkdir -p " D "/var/android/1000/data/app");
    clear();
    droid_act_volume(&me, "off", 3);
    CHECK(said_is("OK android.volumeOff") && droida_leftover(1000) == 0 && !exists(D "/var/android/1000") && !droida_volume_wanted(1000), "volume off sweeps first, then saves: %s", said);
    clear();
    droid_act_start(&me, "", 0);
    CHECK(said_is("OK android.started") && !strstr(ran, "--volume") && !droida_volume_wanted(1000), "the off survives the next start: %s", ran);
    droid_act_stop(&me, "", 0);
    droid_act_volume(&me, "on", 2);
    sh("rm -rf " D "/cgroup/lordos-android-1000.service && mkdir -p " D "/var/android/1000/data/app " D "/cgroup/lordos-android-1000.service");
    put(D "/var/android/.1000.leftover", "", 0, 0600);
    clear();
    fail_prog = 1;                                  /* the old Android won't stop: nothing is saved, and it isn't said to be */
    droid_act_volume(&me, "off", 3);
    CHECK(said_is("ERR android.leftovers") && droida_leftover(1000) == 1 && !exists(D "/var/android/.1000.volume-off"), "volume off refused while the sweep fails: %s", said);
    droid_act_start(&me, "", 0);
    fail_prog = 0;
    CHECK(said_is("ERR android.leftovers") && !strstr(ran, "--volume"), "and nothing starts with it: %s", said);
    sh("rm -rf " D "/cgroup/lordos-android-1000.service " D "/var/android/.1000.leftover " D "/var/android/1000");
    put(DROIDA_PROG, "#!/bin/sh\n", 10, 0755);

    put(D "/var/android/.1001.leftover", "", 0, 0600);
    CHECK(droida_leftover(1001) == 1 && droida_leftover(1000) == 0, "one uid's marker isn't another's");
    unlink(D "/var/android/.1001.leftover");

    /* the logout sweep: nothing to do when it isn't running */
    clear();
    droid_session_sweep(1000);
    CHECK(!ran[0], "sweep with nothing running");

    /* ---- the Store's apps: android-app-install / android-app-remove ---- */
    {
        char pk[DROIDA_APP_PKG_MAX + 1], sh_[65];
        long long cd = 0, sz = 0;
        const char *H = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
        char a[600];
        snprintf(a, sizeof a, "org.example.app 42 1000 %s", H);
        CHECK(droida_app_install_arg(a, strlen(a), pk, &cd, &sz, sh_) == 0 && !strcmp(pk, "org.example.app") && cd == 42 &&
              sz == 1000 && !strcmp(sh_, H), "install arg");
        snprintf(a, sizeof a, "a.b 9223372036854775807 2147483648 %s", H);
        CHECK(droida_app_install_arg(a, strlen(a), pk, &cd, &sz, sh_) == 0 && cd == 9223372036854775807LL && sz == 2147483648LL, "the largest");
        static const char *const no_install[] = { "", "org.example.app 42 1000", "org.example.app 42 1000 %s x", "org.example.app  42 1000 %s",
            " org.example.app 42 1000 %s", "org.example.app 42 1000 %s ", "org.example.app 0 1000 %s", "org.example.app 042 1000 %s",
            "org.example.app -1 1000 %s", "org.example.app 9223372036854775808 1000 %s", "org.example.app 99999999999999999999 1000 %s",
            "org.example.app 42 0 %s", "org.example.app 42 2147483649 %s", "org.example.app 42 1e3 %s", "org.example.app 42 1000 %.63s",
            "org.example.app 42 1000 %sa", "../etc 42 1000 %s", "org/example 42 1000 %s", "example 42 1000 %s", "org..x 42 1000 %s",
            "1org.x 42 1000 %s", "org.example.app 42 +1000 %s", "org.example.app 42 1000\t%s", NULL };
        for (int i = 0; no_install[i]; i++) {
            snprintf(a, sizeof a, no_install[i], H);
            CHECK(droida_app_install_arg(a, strlen(a), pk, &cd, &sz, sh_) < 0, "install arg refused: '%s'", a);
        }
        snprintf(a, sizeof a, "org.example.app 42 1000 %s", "0123456789ABCDEF0123456789abcdef0123456789abcdef0123456789abcdef");
        CHECK(droida_app_install_arg(a, strlen(a), pk, &cd, &sz, sh_) < 0, "uppercase hex refused");
        snprintf(a, sizeof a, "org.example.app 42 1000 %s", H);
        a[3] = 0;
        CHECK(droida_app_install_arg(a, strlen(H) + 24, pk, &cd, &sz, sh_) < 0, "a NUL inside refused");
        memset(a, 'a', 201); a[1] = '.'; a[201] = 0;
        char a2[3000];
        snprintf(a2, sizeof a2, "%s 1 1 %s", a, H);
        CHECK(droida_app_install_arg(a2, strlen(a2), pk, &cd, &sz, sh_) < 0, "a package of 201 bytes refused");
        a[200] = 0;
        snprintf(a2, sizeof a2, "%s 1 1 %s", a, H);
        CHECK(droida_app_install_arg(a2, strlen(a2), pk, &cd, &sz, sh_) == 0, "a package of 200 bytes taken");
        CHECK(droida_app_remove_arg("org.example.app", 15, pk) == 0 && !strcmp(pk, "org.example.app"), "remove arg");
        CHECK(droida_app_remove_arg("org.example.app ", 16, pk) < 0 && droida_app_remove_arg("", 0, pk) < 0 &&
              droida_app_remove_arg("org.example.app 1", 17, pk) < 0 && droida_app_remove_arg("../x.y", 6, pk) < 0, "remove arg refusals");

        struct stat st0;
        memset(&st0, 0, sizeof st0);
        st0.st_mode = S_IFREG | 0600; st0.st_uid = 1000; st0.st_nlink = 1; st0.st_size = 1000;
        struct stat t = st0;
        CHECK(droida_apk_stat_ok(&t, 1000, 1000), "stat ok");
        t = st0; t.st_uid = 1001;
        CHECK(!droida_apk_stat_ok(&t, 1000, 1000), "another owner's file refused");
        t = st0; t.st_size = 999;
        CHECK(!droida_apk_stat_ok(&t, 1000, 1000), "wrong size refused");
        t = st0; t.st_mode = S_IFIFO | 0600;
        CHECK(!droida_apk_stat_ok(&t, 1000, 1000), "a FIFO refused");
        t = st0; t.st_nlink = 2;
        CHECK(!droida_apk_stat_ok(&t, 1000, 1000), "a hard link refused");

        char pl[1400];
        snprintf(pl, sizeof pl, "P\torg.example.app\t42\t%s\t21\t\n", H);
        CHECK(droida_p_line_ok(pl, strlen(pl), "org.example.app", 42), "P line");
        snprintf(pl, sizeof pl, "P\torg.example.app\t42\t%s\t21\n", H);
        CHECK(!droida_p_line_ok(pl, strlen(pl), "org.example.app", 42), "the old five-field P line refused");
        snprintf(pl, sizeof pl, "P\torg.example.app\t42\t%s\t-1\t\n", H);
        CHECK(droida_p_line_ok(pl, strlen(pl), "org.example.app", 42), "P line without minSdk");
        CHECK(!droida_p_line_ok(pl, strlen(pl), "org.example.other", 42), "P line: another package");
        CHECK(!droida_p_line_ok(pl, strlen(pl), "org.example.app", 43), "P line: another versionCode");
        CHECK(!droida_p_line_ok(pl, strlen(pl) - 1, "org.example.app", 42), "P line without its newline");
        snprintf(pl, sizeof pl, "P\torg.example.app\t42\t%s\t21\t\nP\tx.y\t1\t%s\t1\t\n", H, H);
        CHECK(!droida_p_line_ok(pl, strlen(pl), "org.example.app", 42), "two lines refused");
        snprintf(pl, sizeof pl, "P\torg.example.app\t42\t%s\t21\t\textra\n", H);
        CHECK(!droida_p_line_ok(pl, strlen(pl), "org.example.app", 42), "seven fields refused");
        snprintf(pl, sizeof pl, "P\torg.example.app\t042\t%s\t21\t\n", H);
        CHECK(!droida_p_line_ok(pl, strlen(pl), "org.example.app", 42), "a leading zero refused");
        /* the 6th field: the verified lineage, empty or 1..DROIDA_LINEAGE_MAX sha256s joined by ',' */
        const char *L1 = "1111111111111111111111111111111111111111111111111111111111111111";
        const char *L2 = "2222222222222222222222222222222222222222222222222222222222222222";
        snprintf(pl, sizeof pl, "P\torg.example.app\t42\t%s\t21\t%s,%s\n", H, L1, L2);
        CHECK(droida_p_line_ok(pl, strlen(pl), "org.example.app", 42), "P line with a lineage");
        CHECK(!droida_p_line_ok(pl, strlen(pl), "org.example.other", 42), "P line with a lineage: another package");
        {
            char big[DROIDA_LINEAGE_MAX * 65 + 70];
            size_t o = 0;
            for (int i = 0; i < DROIDA_LINEAGE_MAX; i++) o += (size_t)snprintf(big + o, sizeof big - o, "%s%064x", i ? "," : "", i + 1);
            char lp[DROIDA_APP_PKG_MAX + 1];
            memset(lp, 'a', DROIDA_APP_PKG_MAX);
            memcpy(lp, "org.example.", 12);
            lp[DROIDA_APP_PKG_MAX] = 0;
            snprintf(pl, sizeof pl, "P\t%s\t9223372036854775807\t%s\t10000\t%s\n", lp, H, big);
            CHECK(droida_p_line_ok(pl, strlen(pl), lp, 0x7fffffffffffffffLL), "the longest P line fits (%zu bytes)", strlen(pl));
            snprintf(big + o, sizeof big - o, ",%064x", 99);
            snprintf(pl, sizeof pl, "P\torg.example.app\t42\t%s\t21\t%s\n", H, big);
            CHECK(!droida_p_line_ok(pl, strlen(pl), "org.example.app", 42), "over DROIDA_LINEAGE_MAX refused");
        }
        const char *badlin[] = { "1111", "1111111111111111111111111111111111111111111111111111111111111111,",
            ",1111111111111111111111111111111111111111111111111111111111111111",
            "1111111111111111111111111111111111111111111111111111111111111111;2222222222222222222222222222222222222222222222222222222222222222",
            "1111111111111111111111111111111111111111111111111111111111111111,1111111111111111111111111111111111111111111111111111111111111111",
            "ABCDEF1111111111111111111111111111111111111111111111111111111111",
            "11111111111111111111111111111111111111111111111111111111111111111", NULL };
        for (int i = 0; badlin[i]; i++) {
            snprintf(pl, sizeof pl, "P\torg.example.app\t42\t%s\t21\t%s\n", H, badlin[i]);
            CHECK(!droida_p_line_ok(pl, strlen(pl), "org.example.app", 42), "malformed lineage %d refused", i);
        }
        snprintf(pl, sizeof pl, "P\torg.example.app\t42\t%s\t21\t%s,%s\n", H, L1, H);
        CHECK(!droida_p_line_ok(pl, strlen(pl), "org.example.app", 42), "the signer in its own lineage refused");

        int ok = 0;
        CHECK(!strcmp(droida_app_answer(0, 1, &ok), "android.installed") && ok, "0 installed");
        CHECK(!strcmp(droida_app_answer(3, 1, &ok), "android.installRefused") && !ok, "3 refused");
        CHECK(!strcmp(droida_app_answer(4, 1, &ok), "android.installUnconfirmed"), "4 unconfirmed");
        CHECK(!strcmp(droida_app_answer(5, 1, &ok), "android.notRunning"), "5 not running");
        CHECK(!strcmp(droida_app_answer(6, 1, &ok), "android.busy"), "6 busy");
        CHECK(!strcmp(droida_app_answer(2, 1, &ok), "android.badArgs"), "2 bad args");
        CHECK(!strcmp(droida_app_answer(1, 1, &ok), "android.installFailed") && !strcmp(droida_app_answer(-1, 1, &ok), "android.installFailed"), "else failed");
        CHECK(!strcmp(droida_app_answer(-2, 1, &ok), "android.installUnconfirmed"), "out of time: unconfirmed");
        CHECK(!strcmp(droida_app_answer(7, 1, &ok), "android.apkMismatch") && !ok, "7: lord-droid's own hash");
        CHECK(!strcmp(droida_app_answer(0, 0, &ok), "android.removed") && ok, "0 removed");
        CHECK(!strcmp(droida_app_answer(3, 0, &ok), "android.removeRefused") && !ok, "3 remove refused");
        CHECK(!strcmp(droida_app_answer(2, 0, &ok), "android.removeFailed") && !strcmp(droida_app_answer(9, 0, &ok), "android.removeFailed"), "remove else failed");

        /* the action, with the fakes */
        reset();
        app_setup(cwd);
        static const char APK[] = "PK\3\4 an APK's bytes, a stand-in";
        char ah[65], ap[900], arg[400];
        hexof(APK, sizeof APK - 1, ah);
        snprintf(ap, sizeof ap, "%s/org.example.app_42.apk", apkdir);
        put(ap, APK, sizeof APK - 1, 0600);
        snprintf(arg, sizeof arg, "org.example.app 42 %zu %s", sizeof APK - 1, ah);
        /* a real-sized answer: a full lineage (the admin side checks its shape; lord-server matched the signer) */
        {
            size_t o = (size_t)snprintf(pl, sizeof pl, "P\torg.example.app\t42\t%s\t21\t", H);
            for (int i = 0; i < DROIDA_LINEAGE_MAX; i++) o += (size_t)snprintf(pl + o, sizeof pl - o, "%s%064x", i ? "," : "", i + 1);
            snprintf(pl + o, sizeof pl - o, "\n");
        }
        fdroid_says(pl, "0\n");
#define RUN_INSTALL(argstr) do { clear(); unlink(D "/droid.argv"); droid_act_app_install(&me, (argstr), strlen(argstr)); } while (0)
        RUN_INSTALL(arg);
        CHECK(said_is("ERR android.notRunning") && !exists(D "/droid.argv"), "not running: %s", said);
        mkdir(D "/cgroup/lordos-android-1000.service", 0755);
        put(D "/cgroup/lordos-android-1000.service/cgroup.freeze", "1\n", 2, 0644);
        RUN_INSTALL(arg);
        CHECK(said_is("ERR android.notRunning") && !exists(D "/droid.argv"), "frozen: %s", said);
        put(D "/cgroup/lordos-android-1000.service/cgroup.freeze", "0\n", 2, 0644);
        RUN_INSTALL("org.example.app 42 1000 x");
        CHECK(said_is("ERR android.badArgs") && !exists(D "/droid.argv"), "bad args: %s", said);
        AdminReq nob = me;
        nob.uid = 999;
        clear();
        droid_act_app_install(&nob, arg, strlen(arg));
        CHECK(said_is("ERR android.badPerson"), "uid range: %s", said);

        RUN_INSTALL(arg);
        size_t n = 0;
        char *got = slurp(D "/droid.argv", NULL);
        CHECK(said_is("OK android.installed"), "installed: %s", said);
        snprintf(a, sizeof a, "app 1000 install org.example.app 42 %zu %s\n", sizeof APK - 1, ah);
        CHECK(got && !strcmp(got, a), "lord-droid's argv: %s", got ? got : "(none)");
        got = slurp(D "/droid.stdin", &n);
        CHECK(got && n == sizeof APK - 1 && !memcmp(got, APK, n), "lord-droid's stdin is the APK");
        CHECK(!exists(D "/var/android/1000"), "nothing written under root's folder (a sealed memfd, no file)");
        CHECK(exists(ap), "the person's file is left to lord-server");

        static const struct { const char *rc, *ans; } codes[] = { { "3\n", "ERR android.installRefused" }, { "4\n", "ERR android.installUnconfirmed" },
            { "5\n", "ERR android.notRunning" }, { "6\n", "ERR android.busy" }, { "2\n", "ERR android.badArgs" }, { "9\n", "ERR android.installFailed" }, { "7\n", "ERR android.apkMismatch" } };
        for (size_t i = 0; i < sizeof codes / sizeof codes[0]; i++) {
            droid_rc(codes[i].rc);
            RUN_INSTALL(arg);
            CHECK(said_is(codes[i].ans), "lord-droid exit %s → %s (%s)", codes[i].rc, codes[i].ans, said);
        }
        droid_rc("0\n");

        /* the P line: another package, another versionCode, lord-fdroid failing: lord-droid never runs */
        snprintf(pl, sizeof pl, "P\torg.example.other\t42\t%s\t21\t\n", H);
        fdroid_says(pl, "0\n");
        RUN_INSTALL(arg);
        CHECK(said_is("ERR android.apkMismatch") && !exists(D "/droid.argv"), "P line: another package: %s", said);
        snprintf(pl, sizeof pl, "P\torg.example.app\t41\t%s\t21\t\n", H);
        fdroid_says(pl, "0\n");
        RUN_INSTALL(arg);
        CHECK(said_is("ERR android.apkMismatch") && !exists(D "/droid.argv"), "P line: another versionCode: %s", said);
        snprintf(pl, sizeof pl, "P\torg.example.app\t42\t%s\t21\t\n", H);
        fdroid_says(pl, "1\n");
        RUN_INSTALL(arg);
        CHECK(said_is("ERR android.apkMismatch") && !exists(D "/droid.argv"), "lord-fdroid failing: %s", said);
        fdroid_says(pl, "0\n");

        /* the hash, the size, links, a FIFO, no file */
        char bad_arg[400];
        snprintf(bad_arg, sizeof bad_arg, "org.example.app 42 %zu %s", sizeof APK - 1, H);
        RUN_INSTALL(bad_arg);
        CHECK(said_is("ERR android.apkMismatch") && !exists(D "/droid.argv"), "hash mismatch: %s", said);
        snprintf(bad_arg, sizeof bad_arg, "org.example.app 42 %zu %s", sizeof APK, ah);
        RUN_INSTALL(bad_arg);
        CHECK(said_is("ERR android.apkMismatch") && !exists(D "/droid.argv"), "wrong size: %s", said);
        unlink(ap);
        RUN_INSTALL(arg);
        CHECK(said_is("ERR android.apkMismatch") && !exists(D "/droid.argv"), "no file: %s", said);
        snprintf(a2, sizeof a2, "%s/" D "/outside/x.apk", cwd);
        put(a2, APK, sizeof APK - 1, 0600);
        CHECK(symlink(a2, ap) == 0, "symlink");
        RUN_INSTALL(arg);
        CHECK(said_is("ERR android.apkMismatch") && !exists(D "/droid.argv"), "the APK a link: %s", said);
        unlink(ap);
        CHECK(mkfifo(ap, 0600) == 0, "fifo");
        RUN_INSTALL(arg);
        CHECK(said_is("ERR android.apkMismatch") && !exists(D "/droid.argv"), "a FIFO doesn't hang: %s", said);
        unlink(ap);
        snprintf(a2, sizeof a2, "rm -rf %s && mkdir -p %s/" D "/outside/apk && ln -s %s/" D "/outside/apk %s", apkdir, cwd, cwd, apkdir);
        sh(a2);
        snprintf(a2, sizeof a2, "%s/" D "/outside/apk/org.example.app_42.apk", cwd);
        put(a2, APK, sizeof APK - 1, 0600);
        RUN_INSTALL(arg);
        CHECK(said_is("ERR android.apkMismatch") && !exists(D "/droid.argv"), "a link in the path: %s", said);
        snprintf(a2, sizeof a2, "rm -f %s && mkdir -p %s", apkdir, apkdir);
        sh(a2);
        put(ap, APK, sizeof APK - 1, 0600);
        /* TOCTOU: the person's file rewritten (same size) after root's read: what lord-fdroid and lord-droid get is the
         * sealed copy of what was hashed, never the new bytes */
        tamper_path = ap;
        droida_test_after_copy = tamper;
        RUN_INSTALL(arg);
        droida_test_after_copy = NULL;
        got = slurp(D "/droid.stdin", &n);
        CHECK(said_is("OK android.installed") && got && n == sizeof APK - 1 && !memcmp(got, APK, n), "the rewrite after the read changes nothing: %s", said);
        char *now = slurp(ap, NULL);                        /* (one static buffer: after the check above) */
        CHECK(now && now[0] == 'X', "the hook did rewrite the person's file");
        put(ap, APK, sizeof APK - 1, 0600);
        unlink(D "/bin/lord-fdroid");
        RUN_INSTALL(arg);
        CHECK(said_is("ERR android.helperMissing") && !exists(D "/droid.argv"), "no lord-fdroid: %s", said);
        app_setup(cwd);
        put(ap, APK, sizeof APK - 1, 0600);
        fdroid_says(pl, "0\n");
        chmod(D "/bin/lord-fdroid", 0777);
        RUN_INSTALL(arg);
        CHECK(said_is("ERR android.helperMissing"), "a writable lord-fdroid: %s", said);
        chmod(D "/bin/lord-fdroid", 0755);

        /* ---- M2 (microG): gms and vending only with microG's certificate; vending removed only when the installed APK is
         * microG's (found under data/app, read by lord-fdroid), never an image copy ---- */
        {
            static const char MG[] = "PK\3\4 microG's APK, a stand-in";
            char mh[65], mp[900], marg[400], ml[400];
            hexof(MG, sizeof MG - 1, mh);
            snprintf(mp, sizeof mp, "%s/com.google.android.gms_7.apk", apkdir);
            put(mp, MG, sizeof MG - 1, 0600);
            snprintf(marg, sizeof marg, "com.google.android.gms 7 %zu %s", sizeof MG - 1, mh);
            snprintf(ml, sizeof ml, "P\tcom.google.android.gms\t7\t%s\t21\t\n", H);              /* another signer */
            fdroid_says(ml, "0\n");
            RUN_INSTALL(marg);
            CHECK(said_is("ERR android.apkMismatch") && !exists(D "/droid.argv"), "gms with another signer refused: %s", said);
            snprintf(ml, sizeof ml, "P\tcom.google.android.gms\t7\t%s\t21\t\n", DROIDA_MICROG_CERT);
            fdroid_says(ml, "0\n");
            RUN_INSTALL(marg);
            CHECK(said_is("OK android.installed") && exists(D "/droid.argv"), "gms with microG's certificate: %s", said);
            CHECK(droida_microg_pkg("com.android.vending") && droida_microg_pkg("com.google.android.gms") &&
                  !droida_microg_pkg("com.google.android.gsf") && !droida_microg_pkg("com.android.vendingx"), "the two names");
            CHECK(droida_p_signer_is(ml, strlen(ml), "com.google.android.gms", DROIDA_MICROG_CERT) &&
                  !droida_p_signer_is(ml, strlen(ml), "com.android.vending", DROIDA_MICROG_CERT) &&
                  !droida_p_signer_is(ml, strlen(ml) - 1, "com.google.android.gms", DROIDA_MICROG_CERT), "P signer check");
            /* vending: nothing under data/app (an image copy, or none): refused, lord-droid never runs */
            clear();
            unlink(D "/droid.argv");
            droid_act_app_remove(&me, "com.android.vending", 19);
            CHECK(said_is("ERR android.removeRefused") && !exists(D "/droid.argv"), "vending with no installed APK: %s", said);
            sh("mkdir -p " D "/var/android/1000/data/app/~~abc==/com.android.vending-x1==");
            put(D "/var/android/1000/data/app/~~abc==/com.android.vending-x1==/base.apk", MG, sizeof MG - 1, 0644);
            snprintf(ml, sizeof ml, "P\tcom.android.vending\t84022636\t%s\t21\t\n", H);
            fdroid_says(ml, "0\n");
            clear();
            droid_act_app_remove(&me, "com.android.vending", 19);
            CHECK(said_is("ERR android.removeRefused") && !exists(D "/droid.argv"), "vending signed by another key: %s", said);
            snprintf(ml, sizeof ml, "P\tcom.android.vending\t84022636\t%s\t21\t\n", DROIDA_MICROG_CERT);
            fdroid_says(ml, "0\n");
            clear();
            droid_act_app_remove(&me, "com.android.vending", 19);
            char *va = slurp(D "/droid.argv", NULL);
            CHECK(said_is("OK android.removed") && va && !strcmp(va, "app 1000 remove com.android.vending\n"), "microG's vending removed: %s", said);
            /* two candidates (a planted second copy): refused */
            sh("mkdir -p " D "/var/android/1000/data/app/~~def==/com.android.vending-y2==");
            put(D "/var/android/1000/data/app/~~def==/com.android.vending-y2==/base.apk", MG, sizeof MG - 1, 0644);
            clear();
            unlink(D "/droid.argv");
            droid_act_app_remove(&me, "com.android.vending", 19);
            CHECK(said_is("ERR android.removeRefused") && !exists(D "/droid.argv"), "two vending copies: %s", said);
            sh("rm -rf " D "/var/android/1000/data/app/~~def==");
            /* a link instead of the APK: never followed */
            unlink(D "/var/android/1000/data/app/~~abc==/com.android.vending-x1==/base.apk");
            put(D "/outside/real.apk", MG, sizeof MG - 1, 0644);
            snprintf(a, sizeof a, "%s/" D "/outside/real.apk", cwd);
            symlink(a, D "/var/android/1000/data/app/~~abc==/com.android.vending-x1==/base.apk");
            clear();
            droid_act_app_remove(&me, "com.android.vending", 19);
            CHECK(said_is("ERR android.removeRefused") && !exists(D "/droid.argv"), "a linked base.apk: %s", said);
            /* a hard link (nlink 2) and a planted huge sparse file: refused before a byte is copied */
            unlink(D "/var/android/1000/data/app/~~abc==/com.android.vending-x1==/base.apk");
            put(D "/var/android/1000/data/app/~~abc==/hl.apk", MG, sizeof MG - 1, 0644);
            link(D "/var/android/1000/data/app/~~abc==/hl.apk", D "/var/android/1000/data/app/~~abc==/com.android.vending-x1==/base.apk");
            clear();
            droid_act_app_remove(&me, "com.android.vending", 19);
            CHECK(said_is("ERR android.removeRefused") && !exists(D "/droid.argv"), "a hard-linked base.apk: %s", said);
            unlink(D "/var/android/1000/data/app/~~abc==/com.android.vending-x1==/base.apk");
            sh("truncate -s 200M " D "/var/android/1000/data/app/~~abc==/com.android.vending-x1==/base.apk");
            clear();
            droid_act_app_remove(&me, "com.android.vending", 19);
            CHECK(said_is("ERR android.removeRefused") && !exists(D "/droid.argv"), "a 200 MB base.apk: %s", said);
            sh("rm -rf " D "/var/android/1000/data/app");
            fdroid_says(pl, "0\n");
        }

        /* remove; admin.log (stderr) gets one line for the request and one for the answer, install's too (ws235: they left
         * no trace): the package, the versionCode and the code, never the hash or a path */
        fflush(stderr);
        int keep_err = dup(2), logfd = open(D "/admin.log", O_WRONLY | O_CREAT | O_TRUNC, 0600);
        dup2(logfd, 2);
        clear();
        unlink(D "/droid.argv");
        droid_act_app_remove(&me, "org.example.app", 15);
        got = slurp(D "/droid.argv", NULL);
        CHECK(said_is("OK android.removed") && got && !strcmp(got, "app 1000 remove org.example.app\n"), "removed: %s / %s", said, got ? got : "");
        RUN_INSTALL("org.example.app 42 1000 x");
        RUN_INSTALL(arg);
        CHECK(said_is("OK android.installed"), "installed again: %s", said);
        droid_act_app_remove(&me, "org.example.app;x", 17);
        fflush(stderr);
        dup2(keep_err, 2);
        close(keep_err);
        close(logfd);
        {
            char *lg = slurp(D "/admin.log", NULL);
            snprintf(a, sizeof a, "admin: %s asks android-app-remove org.example.app\nadmin: %s android-app-remove org.example.app: android.removed\n"
                     "admin: %s android-app-install: android.badArgs\nadmin: %s asks android-app-install org.example.app 42\n"
                     "admin: %s android-app-install org.example.app 42: android.installed\nadmin: %s android-app-remove: android.badArgs\n",
                     me.user, me.user, me.user, me.user, me.user, me.user);
            CHECK(lg && !strcmp(lg, a), "admin.log lines: [%s]", lg ? lg : "(none)");
            CHECK(lg && !strstr(lg, ah) && !strstr(lg, ";x"), "admin.log: no hash, no raw argument");
        }
        droid_rc("3\n");
        clear();
        droid_act_app_remove(&me, "org.example.app", 15);
        CHECK(said_is("ERR android.removeRefused"), "remove refused: %s", said);
        droid_rc("0\n");

        /* out of time: SIGTERM to lord-droid's group first (its handler clears busy=), SIGKILL only after the wait; the
         * answer is "not confirmed" (Android may have it) */
        {
            char sc[1200];
            snprintf(sc, sizeof sc, "#!/bin/sh\ntrap 'echo term > %s/" D "/droid.term; exit 4' TERM\ncat > /dev/null\n: > %s/" D "/droid.ready\nsleep 30 &\nwait $!\n", cwd, cwd);
            put(DROIDA_PROG, sc, strlen(sc), 0755);
            unlink(D "/droid.term");
            put(ap, APK, sizeof APK - 1, 0600);
            droida_test_app_secs = 1;
            droida_test_app_ready = D "/droid.ready";
            unlink(D "/droid.ready");
            RUN_INSTALL(arg);
            double took = since_ready(D "/droid.ready");
            CHECK(said_is("ERR android.installUnconfirmed"), "out of time: unconfirmed: %s", said);
            CHECK(exists(D "/droid.term"), "out of time: lord-droid got SIGTERM (its handler ran)");
            CHECK(took >= 0.99 && took < 5.5, "out of time: the whole limit, and no wait for the SIGKILL once it ended (%.2f s)", took);
            snprintf(sc, sizeof sc, "#!/bin/sh\ntrap '' TERM\ncat > /dev/null\n: > %s/" D "/droid.ready\nsleep 30\n", cwd);
            put(DROIDA_PROG, sc, strlen(sc), 0755);
            unlink(D "/droid.ready");
            RUN_INSTALL(arg);
            took = since_ready(D "/droid.ready");
            droida_test_app_secs = 0;
            droida_test_app_ready = NULL;
            CHECK(said_is("ERR android.installUnconfirmed") && took >= 5.9 && took < 25, "out of time, SIGTERM ignored: SIGKILL after the wait: %s (%.2f s)", said, took);
            app_setup(cwd);
            fdroid_says(pl, "0\n");
        }
        clear();
        unlink(D "/droid.argv");
        droid_act_app_remove(&me, "org.example.app;x", 17);
        CHECK(said_is("ERR android.badArgs") && !exists(D "/droid.argv"), "remove bad args: %s", said);
        sh("rm -rf " D "/cgroup/lordos-android-1000.service");
        clear();
        droid_act_app_remove(&me, "org.example.app", 15);
        CHECK(said_is("ERR android.notRunning") && !exists(D "/droid.argv"), "remove while stopped: %s", said);
    }

    sh("rm -rf " D);
    if (bad) { printf("droid-admin-test: %d failed\n", bad); return 1; }
    printf("droid-admin-test: ok\n");
    return 0;
}
