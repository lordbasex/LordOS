/* wpext_test.c — LordOS's extension put in a browser's place and taken away (webpw/wpext.c), in made-up folders: only our own link,
 * never through somebody else's, and nothing that isn't ours is touched. */
#include "../src/webpw/wpext.h"
#include "../src/adminjs.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int n, bad;
#define OK(what, x) do { n++; if (!(x)) { bad++; printf("✗ %s (line %d, errno %d)\n", what, __LINE__, errno); } } while (0)

static char base[64], p[4096], at[256];
static const char *reads(void) { ssize_t k = readlink(p, at, sizeof at - 1); if (k < 0) return ""; at[k] = 0; return at; }
static void sh(const char *fmt) { char c[1024]; snprintf(c, sizeof c, fmt, base, base, base); if (system(c)) printf("  (%s)\n", c); }

int main(void) {
    static const char *const want[] = {
        "/.config/chromium/External Extensions/" WEBPW_CHROMIUM_ID ".json", "/usr/share/google-chrome/extensions/" WEBPW_CHROMIUM_ID ".json",
        "/usr/share/mozilla/extensions/{ec8030f7-c20a-464f-9b0e-13a3a9e97384}/passwords@lordos.org" };
    static const char *const to[] = { "/usr/lib/lordos/assets/browser/passwords.json", "/usr/lib/lordos/assets/browser/passwords.json", "/usr/lib/lordos/assets/browser/passwords" };
    umask(077);
    OK("three browsers, and no other", wpext_find("chromium", 8) == 0 && wpext_find("google-chrome", 13) == 1 && wpext_find("firefox-esr", 11) == 2
        && wpext_find("firefox", 7) < 0 && wpext_find("chromium ", 9) < 0 && wpext_find("", 0) < 0 && wpext_find("../chromium", 11) < 0 && wpext_find("microsoft-edge", 14) < 0);
    OK("Chromium's is the person's own; the others are the system's", !wpext_system(0) && wpext_system(1) && wpext_system(2));
    OK("JavaScript can't ask the root helper for it", admin_js_refused("browser-ext") && !admin_js_refused("browser-extra") && !admin_js_refused("timezone"));
    for (int i = 0; i < WPX_N; i++) {
        struct stat s;
        strcpy(base, "/tmp/wpext-XXXXXX");
        if (!mkdtemp(base)) return 1;
        wpext_path(i, base, p, sizeof p);
        OK("its place", !strcmp(p + strlen(base), want[i]));
        OK("not there", wpext_state(i, base) == WPX_OFF);
        OK("taking away nothing: nothing is made", !wpext_set(i, base, 0) && rmdir(base) == 0 && !mkdir(base, 0700));
        OK("put", !wpext_set(i, base, 1) && !strcmp(reads(), to[i]) && wpext_state(i, base) == WPX_ON);
        *strrchr(p, '/') = 0;
        OK("its folder can be read by everybody when it is the system's, and by the person alone when it isn't", !stat(p, &s) && (s.st_mode & 0777) == (wpext_system(i) ? 0755 : 0700));
        wpext_path(i, base, p, sizeof p);
        OK("put twice", !wpext_set(i, base, 1) && !strcmp(reads(), to[i]));
        OK("taken away, and again", !wpext_set(i, base, 0) && lstat(p, &s) && !wpext_set(i, base, 0) && wpext_state(i, base) == WPX_OFF);
        /* somebody else's in that place */
        FILE *f = fopen(p, "w");
        if (f) { fputs(to[i], f); fclose(f); }
        OK("a file of somebody else's stays, and is told", wpext_state(i, base) == WPX_OTHER && wpext_set(i, base, 1) == -2 && wpext_set(i, base, 0) == -2 && !lstat(p, &s) && S_ISREG(s.st_mode));
        unlink(p);
        OK("(a folder)", !mkdir(p, 0755) && wpext_state(i, base) == WPX_OTHER && wpext_set(i, base, 1) == -2 && wpext_set(i, base, 0) == -2 && !rmdir(p));
        static const char *const links[] = { "/etc/passwd", "/usr/lib/lordos/assets/browser/passwordsX", "/usr/lib/lordos/assets/browser/", "/usr/lib/lordos/assets/browser/passwords.json/" };
        for (int k = 0; k < 4; k++) {
            OK("a link to somewhere else stays too", !symlink(links[k], p) && wpext_state(i, base) == WPX_OTHER && wpext_set(i, base, 0) == -2 && wpext_set(i, base, 1) == -2 && !strcmp(reads(), links[k]));
            unlink(p);
        }
        /* a folder on the way that is a link, or that others may write in */
        sh(i ? "rm -rf %s/usr && mkdir -p %s/away && ln -s away %s/usr" : "rm -rf %s/.config && mkdir -p %s/away && ln -s away %s/.config");
        int r = wpext_set(i, base, 1);
        char a[128];
        snprintf(a, sizeof a, "%s/away", base);
        if (wpext_system(i)) OK("no link is followed on the system's way, and nothing is made behind it", r == -1 && rmdir(a) == 0);
        else OK("the person's own folders may be links", !r && wpext_state(i, base) == WPX_ON);
        if (wpext_system(i)) {
            sh("rm -f %s/usr; mkdir -p %s/usr/share && chmod 777 %s/usr/share");
            OK("nor a folder that others may write in", wpext_set(i, base, 1) == -1 && wpext_state(i, base) == WPX_OFF);
            sh("chmod 755 %s/usr/share");
            OK("(it was that)", !wpext_set(i, base, 1) && wpext_state(i, base) == WPX_ON);
        }
        sh("rm -rf %s");
    }
    char home[] = "/tmp/wpext-XXXXXX";
    if (!mkdtemp(home)) return 1;
    setenv("HOME", home, 1);
    OK("a browser is served only while it is there", !wpext_on("Chromium") && !wpext_set(0, home, 1) && wpext_on("Chromium") && !wpext_on("Brave") && !wpext_on("") && !wpext_set(0, home, 0) && !wpext_on("Chromium"));
    snprintf(base, sizeof base, "%s", home);
    sh("rm -rf %s");
    printf("%s wpext: %d checks, %d failed\n", bad ? "✗" : "✓", n, bad);
    return bad != 0;
}
