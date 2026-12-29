/* castperm_test.c — sec/castperm.c: who gets a yes, and how far a "Don't Allow" goes. Real processes; the installed entries
 * and the packages that brought them are the test's. */
#include "../src/sec/castperm.h"
#include "../src/sec/launchid.h"
#include "../src/sec/perms.h"
#include "../src/pkg/status.h"
#include "../src/admin.h"
#include "../src/remote/sharegrant.h"

#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

static int checks, fails;
#define CHECK(x) do { checks++; if (!(x)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); } } while (0)

/* "chrome" starts a script (its program is another file, sleep, of the same package); "chrome2" starts the same script;
 * "tail" and "tail2" are one package with two programs; "home" is no system entry; "-odd" isn't a name
 * permisos.json keeps */
static const struct { const char *id, *prog; } apps[] = {
    { "chrome", "/usr/bin/chrome-start" }, { "chrome2", "/usr/bin/chrome-start" },
    { "tail", "/usr/bin/tail" }, { "tail2", "/usr/bin/tail2" }, { "alone", "/usr/bin/yes" }, { "-odd", "/usr/bin/yes" } };
#define NAPPS ((int)(sizeof apps / sizeof apps[0]))
int apps_system_program(const char *id, char *out, size_t n) {
    for (int i = 0; i < NAPPS; i++) if (!strcmp(apps[i].id, id)) { snprintf(out, n, "%s", apps[i].prog); return 0; }
    return -1;
}
static const char *gone = "", *ref;           /* uninstalled; the one Flatpak app's ref */
static unsigned changes = 1;
unsigned apps_changes(void) { return changes; }
int apps_flatpak_ref(const char *id, char *out, size_t n) { if (!ref || strcmp(id, "org.x.Y")) return -1; snprintf(out, n, "%s", ref); return 0; }
int apps_system_file(const char *id, char *out, size_t n) {
    if (!strcmp(id, gone)) return -1;
    for (int i = 0; i < NAPPS; i++) if (!strcmp(apps[i].id, id)) { snprintf(out, n, "/usr/share/applications/%s.desktop", id); return 0; }
    return -1;
}
/* the packages' lists, read by the package engine's own code */
static void lists(int make) {
    static const char *const l[][2] = {
        { "chrome-pkg", "/usr/bin/chrome-start\n/usr/bin/sleep\n/usr/share/applications/chrome.desktop\n/usr/share/applications/chrome2.desktop\n" },
        { "tails", "/usr/bin/tail\n/usr/bin/tail2\n/usr/share/applications/tail.desktop\n/usr/share/applications/tail2.desktop\n" } };
    if (make) mkdir(DPKG_INFO, 0755);
    for (int i = 0; i < 2; i++) {
        char f[256];
        snprintf(f, sizeof f, "%s/%s.list", DPKG_INFO, l[i][0]);
        FILE *o = make ? fopen(f, "we") : NULL;
        if (o) { fputs(l[i][1], o); fclose(o); }
        if (!make) unlink(f);
    }
    if (!make) rmdir(DPKG_INFO);
}

/* root's side: its own file, and share-grant answered when the test says (the action's own checks: share_test.c) */
static SgStore root;
static int sent, answered, unreadable, refuse, whole_told = -1, no_admin;
static char req[8][400];
int __wrap_sg_load(const char *path, SgStore *s);
int __wrap_sg_load(const char *path, SgStore *s) {
    (void)path;
    *s = root;
    if (unreadable) s->n = 0;
    return unreadable ? -2 : 0;
}
int admin_send(const char *action, const char *arg, size_t len) {
    if (no_admin || strcmp(action, "share-grant") || len >= sizeof req[0]) return -1;
    snprintf(req[++sent % 8], sizeof req[0], "%.*s", (int)len, arg);
    return sent;
}
static void told(const char *who, int ok) { (void)who; whole_told = ok; }
static void answer(void) {
    while (answered < sent) {
        char id[128] = "", perm[16] = "", st[8] = "", tie[256] = "";
        int k = sscanf(req[++answered % 8], "%127s %15s %7s %255s", id, perm, st, tie), on = !strcmp(st, "allow");
        CHECK(k == (on && !strncmp(id, "flatpak:", 8) ? 4 : 3) && !strcmp(perm, "screen-whole"));
        if (on && k == 3) snprintf(tie, sizeof tie, "%s", !strcmp(id, "desktop:tail") ? "deb:tails" : "deb:chrome-pkg");
        if (!refuse) sg_set(&root, id, tie, SG_WHOLE, on ? SG_ALLOW : SG_ASK);
        CHECK(castperm_admin_reply(answered, "LOG") == 1 && castperm_admin_reply(answered, refuse ? "ERR" : "OK") == 1 && castperm_admin_reply(answered, "OK") == 0);
    }
}
static int whole_set(const char *who, int on) { int r = castperm_whole_set(who, on); answer(); return r; }
static int set(const char *who, int state) { int r = castperm_set(who, state); answer(); return r; }

static int run(const char *prog, const char *a, const char *b) {
    int pid = fork();
    if (pid == 0) { execl(prog, prog, a, b, (char *)NULL); _exit(127); }
    usleep(150000);
    return pid;
}
static char out[128];
static int lists_come(void) {               /* 0 while the thread reads: asked again */
    int r = 0;
    for (int i = 0; i < 2000 && !(r = castperm_ready()); i++) usleep(1000);
    return r;
}
static int denied(const char *who, int sure, int pid) { return castperm_denied(who, sure, pid, out, sizeof out); }

int main(int argc, char **argv) {
    if (argc == 3) {                        /* permisos.json as somebody else could write it */
        char f[300], b[2000] = "";
        snprintf(f, sizeof f, "%s/.config/lordos/permisos.json", argv[2]);
        FILE *o = fopen(f, "re");
        size_t n = o ? fread(b, 1, sizeof b - 1, o) : 0;
        if (o) fclose(o);
        char *at = strstr(b, "\"screen\": {");
        o = fopen(f, "we");
        if (!n || !at || !o) return 2;
        fprintf(o, "%.*s\"screen-whole\": { \"state\": \"allow\", \"when\": 1, \"of\": \"deb:chrome-pkg\" },\n%s", (int)(at - b), b, at);
        fclose(o);
        perm_init(argv[2]);
        if (castperm_get("desktop:chrome") != CASTPERM_ALLOW || castperm_whole("desktop:chrome") || perm_get("desktop:chrome", PERM_SCREEN_WHOLE) == PERM_ALLOW) return 3;
        perm_set("lordos.x", PERM_CAMERA, PERM_ALLOW);          /* the next thing saved: it is gone */
        o = fopen(f, "re");
        n = o ? fread(b, 1, sizeof b - 1, o) : 0;
        b[n] = 0;
        return !n || strstr(b, "screen-whole") ? 4 : 0;
    }
    char home[] = "/tmp/castperm-XXXXXX", p[256];
    if (!mkdtemp(home)) return 1;
    snprintf(p, sizeof p, "%s/.config", home); mkdir(p, 0700);
    snprintf(p, sizeof p, "%s/.config/lordos", home); mkdir(p, 0700);
    perm_init(home);
    lists(1);
    CHECK(!launchid_own("chrome", "/usr/bin/sleep"));                               /* nothing is read by asking */
    /* turned on when nobody has read the lists yet: it waits for them, and an answer meanwhile ends that */
    castperm_on_whole(told);
    CHECK(set("desktop:chrome", CASTPERM_ALLOW) == 0 && castperm_whole_set("desktop:chrome", 1) == 0 && !sent && !castperm_whole("desktop:chrome"));
    CHECK(set("desktop:tail", CASTPERM_ALLOW) == 0 && castperm_whole_set("desktop:tail", 1) == 0 && castperm_whole_set("desktop:tail", 0) == 0);      /* (the other thread may have read them by now: then root was asked) */
    int looks = 0;
    while (castperm_sweep() && ++looks < 2000) usleep(5000);
    CHECK(looks < 2000 && (sent == 1 || sent == 3));
    answer();
    CHECK(whole_told == 1 && castperm_whole("desktop:chrome") && !castperm_whole("desktop:tail"));
    CHECK(set("desktop:chrome", CASTPERM_ASK) == 0 && set("desktop:tail", CASTPERM_ASK) == 0 && root.n == 0);
    whole_told = -1;
    castperm_on_whole(NULL);
    CHECK(lists_come() == 1);

    /* ---- the names a decision is kept under ---- */
    CHECK(castperm_name_ok("desktop:google-chrome") && castperm_name_ok("flatpak:org.mozilla.firefox"));
    static const char *const bad[] = { "", "desktop:", "program:/usr/bin/x", "lpk:x", "google-chrome", "desktop:../x", "desktop:.x", "desktop:a/b", "desktop:a b", "bus::1.7/3", NULL };
    for (int i = 0; bad[i]; i++) CHECK(!castperm_name_ok(bad[i]) && castperm_set(bad[i], CASTPERM_ALLOW) && castperm_get(bad[i]) == CASTPERM_ASK);
    CHECK(!castperm_name_ok(NULL) && castperm_get(NULL) == CASTPERM_ASK);

    int sl = run("/usr/bin/sleep", "30", NULL), other = run("/usr/bin/sleep", "30", NULL), tl = run("/usr/bin/tail", "-f", "/dev/null"), ye = run("/usr/bin/bash", "-c", "read x; read y");
    int fd = (int)syscall(SYS_pidfd_open, sl, 0), fo = (int)syscall(SYS_pidfd_open, other, 0);
    launchid_add((int)syscall(SYS_pidfd_open, sl, 0), "chrome", "/usr/bin/sleep");

    /* ---- who can be told apart ---- */
    CHECK(castperm_tell(sl, fd, "", out, sizeof out) == 1 && !strcmp(out, "desktop:chrome"));
    CHECK(castperm_tell(sl, fd, "desktop:chrome", out, sizeof out) == 1);
    CHECK(castperm_tell(sl, fd, "desktop:tail", out, sizeof out) == 0 && !out[0]);           /* its scope says another: nobody */
    CHECK(castperm_tell(other, fo, "", out, sizeof out) == 0 && castperm_tell(other, fo, "desktop:chrome", out, sizeof out) == 0);
    CHECK(castperm_tell(other, fo, "flatpak:org.x.Y", out, sizeof out) == 1 && !strcmp(out, "flatpak:org.x.Y"));

    /* ---- nothing refused ---- */
    CHECK(!denied("desktop:chrome", 1, sl) && !denied("", 0, other) && !denied(NULL, 0, 0));
    CHECK(castperm_set("desktop:chrome", CASTPERM_ALLOW) == 0 && castperm_get("desktop:chrome") == CASTPERM_ALLOW && !denied("", 0, other));

    /* ---- "Don't Allow" ---- */
    CHECK(castperm_set("desktop:chrome", CASTPERM_DENY) == 0);
    CHECK(denied("desktop:chrome", 1, sl) && !strcmp(out, "desktop:chrome"));
    CHECK(denied("", 0, other) && !strcmp(out, "desktop:chrome"));                          /* started another way: by its file */
    CHECK(denied("desktop:my-own-entry", 0, other) && !strcmp(out, "desktop:chrome"));      /* under another name: by its file too */
    CHECK(denied("desktop:tail", 0, other));                                                /* another app's scope, not told apart */
    CHECK(denied("desktop:chrome2", 1, sl) && !strcmp(out, "desktop:chrome"));              /* the package's other entry, the same program */
    CHECK(!denied("desktop:tail", 1, tl) && !denied("", 0, tl) && !denied("", 0, 0));       /* other programs aren't touched */
    CHECK(!denied("flatpak:org.x.Y", 1, other));                                            /* a Flatpak app is its scope's */
    CHECK(!denied("", 0, ye));                                                              /* an interpreter says nothing of the program */
    CHECK(castperm_set("desktop:chrome", CASTPERM_ASK) == 0 && !denied("", 0, other));
    /* one package, two programs: told apart, only the refused one; not told apart, the file's package */
    CHECK(castperm_set("desktop:tail2", CASTPERM_DENY) == 0 && !denied("desktop:tail", 1, tl) && denied("", 0, tl) && denied("desktop:tail2", 1, tl));

    CHECK(castperm_set("desktop:tail2", CASTPERM_ASK) == 0 && !castperm_any_no());

    /* ---- the whole screen without asking ---- */
    CHECK(!castperm_whole("desktop:chrome") && whole_set("desktop:chrome", 1) == -1 && !castperm_whole("desktop:chrome"));    /* not without a yes */
    CHECK(set("desktop:chrome", CASTPERM_ALLOW) == 0 && !castperm_whole("desktop:chrome"));            /* a yes isn't it */
    CHECK(whole_set("desktop:chrome", 1) == 0 && castperm_whole("desktop:chrome") && !castperm_whole("desktop:chrome2") && !castperm_whole("") && !castperm_whole(NULL));
    CHECK(set("desktop:chrome", CASTPERM_ALLOW) == 0 && !castperm_whole("desktop:chrome"));            /* any answer turns it off */
    CHECK(whole_set("desktop:chrome", 1) == 0 && set("desktop:chrome", CASTPERM_DENY) == 0 && !castperm_whole("desktop:chrome"));
    CHECK(set("desktop:chrome", CASTPERM_ALLOW) == 0 && !castperm_whole("desktop:chrome"));            /* and it doesn't come back with a yes */
    CHECK(whole_set("desktop:chrome", 1) == 0 && whole_set("desktop:chrome", 0) == 0 && !castperm_whole("desktop:chrome") && castperm_get("desktop:chrome") == CASTPERM_ALLOW);
    CHECK(whole_set("desktop:-odd", 1) == -1 && whole_set("program:/usr/bin/x", 1) == -1 && whole_set(NULL, 1) == -1);
    /* it is for what was installed then: another package's, another Flatpak ref or origin, or none doesn't have it */
#define ALLOWED(who) (set(who, CASTPERM_ALLOW) == 0 && whole_set(who, 1) == 0 && castperm_whole(who))
    CHECK(set("desktop:alone", CASTPERM_ALLOW) == 0 && whole_set("desktop:alone", 1) == -1 && !castperm_whole("desktop:alone") && set("desktop:alone", CASTPERM_ASK) == 0);    /* no package's */
    CHECK(ALLOWED("desktop:chrome") && root.n == 1 && !strcmp(root.e[0].exe, "deb:chrome-pkg"));
    CHECK(castperm_sweep() == 0 && castperm_whole("desktop:chrome"));                                           /* still there: nothing changes */
    gone = "chrome";
    CHECK(!castperm_whole("desktop:chrome") && castperm_sweep() == 0 && castperm_whole_saved("desktop:chrome"));   /* nothing said that the programs changed: not looked at */
    changes++;
    CHECK(castperm_sweep() == 0 && !castperm_whole_saved("desktop:chrome") && (answer(), root.n == 0) && castperm_get("desktop:chrome") == CASTPERM_ALLOW);
    gone = "";
    CHECK(!castperm_whole("desktop:chrome"));                                                                   /* it is back: not this */
    CHECK(sg_set(&root, "desktop:chrome", "deb:other-pkg", SG_WHOLE, SG_ALLOW) == 0 && !castperm_whole("desktop:chrome"));     /* another package brought that entry */
    changes++;
    CHECK(castperm_sweep() == 0 && !castperm_whole_saved("desktop:chrome") && (answer(), root.n == 0));
    CHECK(set("flatpak:org.x.Y", CASTPERM_ALLOW) == 0 && whole_set("flatpak:org.x.Y", 1) == -1);
    ref = "user/x86_64/stable@flathub";
    CHECK(ALLOWED("flatpak:org.x.Y"));
    static const char *const other_ref[] = { "user/x86_64/stable@mine", "user/x86_64/beta@flathub", "system/x86_64/stable@flathub" };
    for (int i = 0; i < 3; i++) { ref = other_ref[i]; CHECK(!castperm_whole("flatpak:org.x.Y")); }
    changes++;
    CHECK(castperm_sweep() == 0 && !castperm_whole_saved("flatpak:org.x.Y") && (answer(), root.n == 0));
    ref = NULL;
    CHECK(set("flatpak:org.x.Y", CASTPERM_ASK) == 0 && set("desktop:chrome", CASTPERM_ASK) == 0);
    CHECK(admin_js_refused_arg("share-grant", "desktop:x screen-whole allow") && !admin_js_refused_arg("share-grant", "desktop:x screen-share allow /usr/bin/x") && !admin_js_refused_arg("share-forget", "desktop:x"));     /* lord.admin.request: never this one */
    CHECK(!perm_declarable("screen-whole") && perm_from_name("screen-whole") == PERM_SCREEN_WHOLE);

    /* root's file alone counts: what the person's own says is worth nothing, and isn't kept */
    CHECK(set("desktop:chrome", CASTPERM_ALLOW) == 0 && perm_set("desktop:chrome", PERM_SCREEN_WHOLE, PERM_ALLOW) != 0 && !castperm_whole("desktop:chrome") && !castperm_whole_saved("desktop:chrome"));
    int next = run("/proc/self/exe", "read", home), how = -1;                                                   /* another session, with it in the file */
    CHECK(waitpid(next, &how, 0) == next && WIFEXITED(how) && WEXITSTATUS(how) == 0);
    /* on only once root wrote it; off from the moment it is said, and it stays so if root can't write it */
    castperm_on_whole(told);
    CHECK(castperm_whole_set("desktop:chrome", 1) == 0 && !castperm_whole("desktop:chrome") && whole_told == -1);
    answer();
    CHECK(castperm_whole("desktop:chrome") && whole_told == 1);
    CHECK(castperm_whole_set("desktop:chrome", 0) == 0 && !castperm_whole("desktop:chrome") && root.n == 1);
    CHECK(castperm_whole_set("desktop:chrome", 1) == 0 && castperm_whole_set("desktop:chrome", 0) == 0);        /* the last one counts */
    answer();
    CHECK(!castperm_whole("desktop:chrome") && root.n == 0);
    CHECK(castperm_whole_set("desktop:chrome", 0) == 0 && castperm_whole_set("desktop:chrome", 1) == 0 && !castperm_whole("desktop:chrome"));
    answer();
    CHECK(castperm_whole("desktop:chrome"));
    refuse = 1;
    CHECK(whole_set("desktop:chrome", 0) == 0 && whole_told == 0 && root.n == 1 && !castperm_whole("desktop:chrome") && !castperm_whole_saved("desktop:chrome"));
    refuse = 0;
    CHECK(whole_set("desktop:chrome", 1) == 0 && castperm_whole("desktop:chrome"));
    no_admin = 1;                                                                                               /* no helper of root's: off all the same */
    CHECK(castperm_whole_set("desktop:chrome", 0) == -1 && !castperm_whole("desktop:chrome") && castperm_whole_set("desktop:chrome", 1) == -1);
    no_admin = 0;
    CHECK(set("desktop:chrome", CASTPERM_DENY) == 0 && root.n == 0 && castperm_admin_reply(0, "OK") == 0 && castperm_admin_reply(999, "OK") == 0);
    CHECK(set("desktop:chrome", CASTPERM_ASK) == 0);
    /* ---- the app's own package, for a start script that became a program (launchid.c asks) ---- */
    CHECK(launchid_own("chrome", "/usr/bin/sleep") && launchid_own("chrome2", "/usr/bin/sleep") && !launchid_own("chrome", "/usr/bin/tail") && !launchid_own("tail", "/usr/bin/sleep"));
    CHECK(!launchid_own("alone", "/usr/bin/yes") && !launchid_own("home", "/usr/bin/sleep") && !launchid_own("", "/usr/bin/sleep"));   /* no package's, no system entry */

    /* ---- an answer that can't be written down holds until the session ends ---- */
    snprintf(p, sizeof p, "%s/.config/lordos", home);
    CHECK(chmod(p, 0500) == 0);
    if (geteuid() != 0) {                   /* root writes there all the same */
        CHECK(castperm_set("desktop:chrome", CASTPERM_DENY) == -1 && castperm_get("desktop:chrome") == CASTPERM_DENY && castperm_any_no());
        CHECK(denied("desktop:chrome", 1, sl) && denied("", 0, other) && !strcmp(out, "desktop:chrome") && denied("desktop:chrome2", 1, sl));
        CHECK(castperm_set("desktop:chrome", CASTPERM_ALLOW) == -1 && castperm_get("desktop:chrome") == CASTPERM_ALLOW && !denied("", 0, other));
        CHECK(whole_set("desktop:chrome", 1) == -1 && !castperm_whole("desktop:chrome"));      /* never one whose yes isn't kept */
        CHECK(chmod(p, 0700) == 0 && castperm_set("desktop:chrome", CASTPERM_ALLOW) == 0 && whole_set("desktop:chrome", 1) == 0 && chmod(p, 0500) == 0);
        CHECK(whole_set("desktop:chrome", 0) == 0 && !castperm_whole("desktop:chrome"));
    }
    CHECK(chmod(p, 0700) == 0);
    CHECK(castperm_set("desktop:chrome", CASTPERM_ASK) == 0 && castperm_get("desktop:chrome") == CASTPERM_ASK && !castperm_any_no());      /* written now: nothing is held */
    /* a name permisos.json doesn't keep */
    CHECK(castperm_set("desktop:-odd", CASTPERM_DENY) == -1 && castperm_get("desktop:-odd") == CASTPERM_DENY && denied("desktop:-odd", 1, sl) && castperm_any_no());
    CHECK(denied("desktop:alone", 1, ye) && !strcmp(out, "desktop:-odd") && !denied("", 0, tl));         /* it reaches the same program too */
    CHECK(castperm_set("desktop:-odd", CASTPERM_ALLOW) == -1 && castperm_get("desktop:-odd") == CASTPERM_ASK && !castperm_any_no());    /* never a yes for it */
    char many[32];
    for (int i = 0; i < 200; i++) { snprintf(many, sizeof many, "desktop:-y%d", i); castperm_set(many, CASTPERM_DENY); }
    CHECK(castperm_get("desktop:-y0") == CASTPERM_ASK && castperm_get("desktop:-y137") == CASTPERM_DENY && castperm_get("desktop:-y199") == CASTPERM_DENY);
    for (int i = 0; i < 200; i++) { snprintf(many, sizeof many, "desktop:-y%d", i); castperm_set(many, CASTPERM_ASK); }
    CHECK(!castperm_any_no());
    char huge[200];
    memset(huge, 'x', sizeof huge); memcpy(huge, "desktop:", 8); huge[sizeof huge - 1] = 0;
    CHECK(castperm_set(huge, CASTPERM_DENY) == -1 && castperm_get(huge) == CASTPERM_ASK && castperm_set("", CASTPERM_DENY) == -1 && castperm_get("") == CASTPERM_ASK);

    /* ---- root's file is there and can't be read for a moment: nothing is on, and turned off then it stays off ---- */
    for (int by_no = 0; by_no < 2; by_no++) {
        CHECK(castperm_set("desktop:tail", CASTPERM_ALLOW) == 0 && whole_set("desktop:tail", 1) == 0 && castperm_whole("desktop:tail"));
        unreadable = 1;
        changes++;
        CHECK(!castperm_whole("desktop:tail") && castperm_sweep() == 2);            /* nor is it taken for looked at */
        int before = sent;
        CHECK((by_no ? castperm_set("desktop:tail", CASTPERM_DENY) : castperm_whole_set("desktop:tail", 0)) == 0 && sent == before + 1);
        unreadable = 0;
        CHECK(root.n == 1 && !castperm_whole("desktop:tail") && !castperm_whole_saved("desktop:tail"));          /* the file still says it: root hasn't answered */
        CHECK(castperm_set("desktop:tail", CASTPERM_ALLOW) == 0 && !castperm_whole("desktop:tail"));
        answer();
        CHECK(!root.n && !castperm_whole("desktop:tail"));
    }

    /* ---- the lists changed: what only they can say isn't said, by this thread, until the other has read them ---- */
    CHECK(ALLOWED("desktop:tail") && castperm_set("desktop:chrome", CASTPERM_DENY) == 0);
    sleep(4);                                                                       /* past the moment a table is good for (status.c) */
    snprintf(p, sizeof p, "%s/new.list", DPKG_INFO);
    CHECK(close(open(p, O_CREAT | O_WRONLY | O_CLOEXEC, 0644)) == 0 && unlink(p) == 0);
    CHECK(denied("", 0, other) == -1 && !out[0] && denied("desktop:alone", 0, tl) == -1);
    CHECK(denied("desktop:chrome", 1, sl) == 1 && denied("desktop:chrome", 0, other) == 1);        /* its own name needs none */
    CHECK(denied("", 0, 0) == 0 && denied("flatpak:org.x.Y", 1, other) == 0);        /* and nor does who isn't looked at by its file */
    changes++;
    CHECK(!castperm_whole("desktop:tail"));                                         /* nor is it known to be the same one */
    CHECK(!launchid_own("chrome", "/usr/bin/sleep"));
    CHECK(denied("", 0, other) == -1);                                              /* asking read nothing */
    CHECK(castperm_whole_set("desktop:tail", 1) == 0 && castperm_whole_set("desktop:tail", 0) == 0);      /* turning it on does have them read */
    CHECK(castperm_set("desktop:chrome", CASTPERM_ASK) == 0 && denied("", 0, other) == 0 && castperm_set("desktop:chrome", CASTPERM_DENY) == 0);
    CHECK(lists_come() == 1);
    for (int i = 0; i < 50; i++) { CHECK(denied("", 0, other) && !denied("", 0, tl)); usleep(1000); }
    CHECK(castperm_set("desktop:chrome", CASTPERM_ASK) == 0);

    lists(0);
    close(fd); close(fo);
    kill(sl, SIGKILL); kill(other, SIGKILL); kill(tl, SIGKILL); kill(ye, SIGKILL);
    while (wait(NULL) > 0) {}
    snprintf(p, sizeof p, "%s/.config/lordos/permisos.json", home); unlink(p);
    snprintf(p, sizeof p, "%s/.config/lordos", home); rmdir(p);
    snprintf(p, sizeof p, "%s/.config", home); rmdir(p); rmdir(home);
    printf("castperm-test: %d/%d\n", checks - fails, checks);
    return fails != 0;
}
