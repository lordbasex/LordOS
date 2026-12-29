/* portal_id_test.c — the portal's requests for the screen with the real identity and permission: src/ui/portal.c,
 * sec/castperm.c, sec/launchid.c and sec/perms.c together, over a private session bus. The programs that ask are real
 * processes: systemd's socket proxy, a program of root's, between this test and the bus, so the bus answers with that
 * process's pid and pidfd. Also what a thousand requests leave open. The harness is portal_cast_test.c's. */
#define PORTAL_REAL_ID
#include "portal_cast_test.c"
#include "../src/sec/launchid.h"
#include "../src/sec/perms.h"
#include "../src/pkg/status.h"
#include <dirent.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/syscall.h>

#define PROXY "/usr/lib/systemd/systemd-socket-proxyd"
/* the installed entries: "asker" is that program's; "script" starts a script whose package brought it; "script2" is of
 * another package */
int apps_system_program(const char *id, char *out, size_t n) { if (strcmp(id, "asker")) return -1; snprintf(out, n, "%s", PROXY); return 0; }
int apps_flatpak_ref(const char *id, char *out, size_t n) { (void)id; (void)out; (void)n; return -1; }
unsigned apps_changes(void) { return 0; }
int admin_send(const char *action, const char *arg, size_t len) { (void)action; (void)arg; (void)len; return -1; }
int apps_system_file(const char *id, char *out, size_t n) { snprintf(out, n, "/usr/share/applications/%s.desktop", id); return 0; }

static char dir[] = "/tmp/portal-id-XXXXXX";
static int nprog;
/* starts the program and connects through it; launched: as the launcher does, for that app, from that file */
static pid_t start(DConn *c, const char *app_id, const char *from) {
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    snprintf(a.sun_path, sizeof a.sun_path, "%s/p%d", dir, nprog++);
    int l = socket(AF_UNIX, SOCK_STREAM, 0);
    if (l < 0 || bind(l, (struct sockaddr *)&a, sizeof a) || listen(l, 4)) return -1;
    const char *bus = strstr(getenv("DBUS_SESSION_BUS_ADDRESS"), "path=") + 5;
    char to[200], me[16];
    snprintf(to, sizeof to, "%.*s", (int)strcspn(bus, ",;"), bus);
    pid_t p = fork();
    if (p == 0) {
        prctl(PR_SET_PDEATHSIG, SIGKILL);                       /* it never outlives the test */
        dup2(l, 3);
        fcntl(3, F_SETFD, 0);
        snprintf(me, sizeof me, "%d", (int)getpid());
        setenv("LISTEN_FDS", "1", 1);
        setenv("LISTEN_PID", me, 1);
        execl(PROXY, PROXY, to, (char *)NULL);
        _exit(127);
    }
    close(l);
    if (app_id) launchid_add((int)syscall(SYS_pidfd_open, p, 0), app_id, from);
    char was[256], mine[256];
    snprintf(was, sizeof was, "%s", getenv("DBUS_SESSION_BUS_ADDRESS"));
    snprintf(mine, sizeof mine, "unix:path=%s", a.sun_path);
    setenv("DBUS_SESSION_BUS_ADDRESS", mine, 1);
    int fd = dbus_connect_session();
    setenv("DBUS_SESSION_BUS_ADDRESS", was, 1);
    if (fd < 0 || dbus_open(c, fd, 5000)) { kill(p, SIGKILL); waitpid(p, NULL, 0); return -1; }
    DConn keep = app;
    app = *c;
    add_match();
    pump(100);
    *c = app;
    app = keep;
    return p;
}
static void stop(DConn *c, pid_t p) { dbus_close(c); kill(p, SIGKILL); waitpid(p, NULL, 0); }

/* open files of this process, and how many are pidfds */
static int files(int *pidfds) {
    int n = 0;
    *pidfds = 0;
    DIR *d = opendir("/proc/self/fd");
    struct dirent *e;
    while (d && (e = readdir(d))) {
        char l[64], to[64];
        if (e->d_name[0] == '.' || atoi(e->d_name) == dirfd(d)) continue;
        n++;
        snprintf(l, sizeof l, "/proc/self/fd/%.16s", e->d_name);
        ssize_t r = readlink(l, to, sizeof to - 1);
        if (r > 0) { to[r] = 0; *pidfds += strstr(to, "pidfd") != NULL; }
    }
    if (d) closedir(d);
    return n;
}

#define ASKED(who, more) (emits_cast == 1 && strstr(last_json, "\"who\":\"" who "\"") && !strstr(last_json, "first") == !(more))
static const CastSource MON = { .kind = CAST_SRC_MONITOR, .display = 51 };

int main(void) {
    if (access(PROXY, X_OK)) { printf("portal-id-test: skipped: needs %s\n", PROXY); return 0; }
    privbus_start("portal-id-test");
    if (!mkdtemp(dir)) return 2;
    char p[128], s[400], s2[400], t[64];
    snprintf(p, sizeof p, "%s/.config", dir); mkdir(p, 0700);
    snprintf(p, sizeof p, "%s/.config/lordos", dir); mkdir(p, 0700);
    setenv("HOME", dir, 1);
    perm_init(dir);
    mkdir(DPKG_INFO, 0755);
    FILE *f = fopen(DPKG_INFO "/script-pkg.list", "we");
    if (f) { fputs("/usr/share/applications/script.desktop\n" PROXY "\n", f); fclose(f); }
    f = fopen(DPKG_INFO "/other-pkg.list", "we");
    if (f) { fputs("/usr/share/applications/script2.desktop\n/usr/bin/other\n", f); fclose(f); }
    char sh[128];
    snprintf(sh, sizeof sh, "%s/start", dir);
    f = fopen(sh, "we");
    if (f) { fputs("#!/bin/sh\n", f); fclose(f); }
    fake_app = NULL;                                            /* no scope: only the process tells it apart */
    CHECK(portal_start() == 0);
    while (!castperm_ready()) usleep(1000);                     /* the packages' lists: read by a thread, however busy the disk is */

    DConn mine, same, scr, scr2, other;
    pid_t a = start(&mine, "asker", PROXY), b = start(&same, NULL, NULL);
    CHECK(a > 0 && b > 0);
    if (a <= 0 || b <= 0) return 1;

    /* the program LordOS started: the first question, once; its yes opens the chooser and is written down */
    app = mine;
    emits_cast = 0;
    cast_start("a1", NULL, s);
    CHECK(ASKED("desktop:asker", 1));
    int id = json_id();
    CHECK(portal_cast_allow(id, 1) == 1 && perm_get("desktop:asker", PERM_SCREEN) == PERM_ALLOW);
    portal_cast_chosen(id, &MON, 1);
    portal_cast_streams(id, &(CastStreamInfo){ .node = 40, .w = 1440, .h = 900, .kind = CAST_SRC_MONITOR }, 1);
    pump(100);
    Got *g = last_response();
    CHECK(g && g->code == 0);
    session_close(s);
    emits_cast = 0;
    cast_start("a2", NULL, s);
    CHECK(ASKED("desktop:asker", 0));
    session_close(s);
    mine = app;

    /* the same program that somebody else started: unknown, with its own chooser each time, and that yes isn't its */
    app = same;
    emits_cast = 0;
    cast_start("b1", NULL, s);
    CHECK(ASKED("", 0));
    portal_cast_allow(json_id(), 1);
    session_close(s);
    /* ...and shares */
    CHECK(shared("b2", s, t) > 0 && strstr(last_json, "\"who\":\"\""));
    same = app;

    /* a start script that became the program its own package brought; of another package, nobody */
    pid_t c1 = start(&scr, "script", sh), c2 = start(&scr2, "script2", sh);
    CHECK(c1 > 0 && c2 > 0);
    if (c1 <= 0 || c2 <= 0) return 1;
    app = scr;
    emits_cast = 0;
    cast_start("c1", NULL, s2);
    CHECK(ASKED("desktop:script", 1));
    session_close(s2);
    app = scr2;
    emits_cast = 0;
    cast_start("c2", NULL, s2);
    CHECK(ASKED("", 0));
    session_close(s2);
    stop(&scr, c1);
    stop(&scr2, c2);

    /* Don't Allow in Privacy: the share of the same program ends, whoever started it, and both are refused from then on */
    app = same;
    CHECK(castperm_set("desktop:asker", CASTPERM_DENY) == 0);
    portal_cast_perm("desktop:asker");
    pump(100);
    CHECK(!strcmp(last_kind, "portal-casts") && !strcmp(last_json, "[]"));
    for (int k = 0; k < 2; k++) {
        app = k ? same : mine;
        emits_cast = 0;
        cast_start("d1", NULL, s);
        g = last_response();
        CHECK(emits_cast == 0 && g && g->code == 2 && !strcmp(last_json, "{\"who\":\"desktop:asker\"}"));
        session_close(s);
        shot_call("Screenshot");
        g = last_response();
        CHECK(g && g->code == 2);
    }
    CHECK(castperm_set("desktop:asker", CASTPERM_ASK) == 0);

    /* the record of one that ended goes with it */
    pid_t e = start(&other, "asker", PROXY);
    CHECK(e > 0);
    int kept = launchid_count();
    kill(e, SIGKILL);
    waitpid(e, NULL, 0);
    CHECK(launchid_count() == kept - 1);
    dbus_close(&other);

    /* a thousand requests: nothing left open */
    castperm_set("desktop:asker", CASTPERM_ALLOW);
    int pf0, pf1, n0 = files(&pf0);
    for (int i = 0; i < 1000; i++) {
        app = i & 1 ? same : mine;
        if (i % 4 < 2) {
            cast_start("m", NULL, s);
            if (i % 8 < 2) portal_cast_chosen(json_id(), &MON, 1);
            session_close(s);
        } else {
            shot_call("Screenshot");
            int sid = json_id();
            portal_shot_chosen(sid, &MON, NULL, "/x.png");
            portal_shot_saved(sid, 1, "/x.png");
        }
        if (i & 1) same = app; else mine = app;
    }
    pump(100);
    int n1 = files(&pf1);
    CHECK(begun > 200 && emits_taken >= 500);
    if (n1 != n0 || pf1 != pf0) printf("before: %d files, %d pidfds; after: %d, %d\n", n0, pf0, n1, pf1);
    CHECK(n1 == n0 && pf1 == pf0);

    stop(&mine, a);
    stop(&same, b);
    unlink(sh);
    for (int i = 0; i < nprog; i++) { snprintf(p, sizeof p, "%s/p%d", dir, i); unlink(p); }
    static const char *const left[] = { ".config/lordos/permisos.json", ".config/lordos", ".config", "" };
    for (int i = 0; i < 4; i++) { snprintf(p, sizeof p, "%s/%s", dir, left[i]); if (i) rmdir(p); else unlink(p); }
    unlink(DPKG_INFO "/script-pkg.list"); unlink(DPKG_INFO "/other-pkg.list"); rmdir(DPKG_INFO);
    printf("portal-id-test: %s (%d checks, a thousand requests: %d files open before, %d after)\n", fails ? "FAILED" : "ok", passes + fails, n0, n1);
    return fails != 0;
}
