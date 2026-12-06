/* dndgate_test.c — who may drop files on LordOS (src/wl/dndgate.c): a sandboxed root, and a drop claimed only
 * during the release that made it. */
#include "../src/wl/dndgate.h"
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static int fails;
#define CHECK(x) do { if (!(x)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); fails++; } } while (0)

int main(void) {
    /* a root: plain, with .flatpak-info (a file, a symlink to nowhere, a directory) */
    char dir[] = "/tmp/dndgate-XXXXXX", p[256];
    if (!mkdtemp(dir)) { perror("mkdtemp"); return 1; }
    int fd = open(dir, O_PATH | O_DIRECTORY | O_CLOEXEC);
    CHECK(fd >= 0);
    CHECK(!dndg_root_sandboxed(fd));
    snprintf(p, sizeof p, "%s/.flatpak-info", dir);
    CHECK(symlink("/nonexistent/flatpak-info", p) == 0);
    CHECK(dndg_root_sandboxed(fd));             /* not followed: still there */
    unlink(p);
    CHECK(!dndg_root_sandboxed(fd));
    int f = open(p, O_CREAT | O_WRONLY | O_CLOEXEC, 0600);
    CHECK(f >= 0);
    if (f >= 0) close(f);
    CHECK(dndg_root_sandboxed(fd));
    unlink(p);
    CHECK(mkdir(p, 0700) == 0);
    CHECK(dndg_root_sandboxed(fd));
    rmdir(p);
    /* .flatpak-info lower down does not count: only the root's */
    snprintf(p, sizeof p, "%s/sub", dir);
    CHECK(mkdir(p, 0700) == 0);
    char q[300];
    snprintf(q, sizeof q, "%s/.flatpak-info", p);
    f = open(q, O_CREAT | O_WRONLY | O_CLOEXEC, 0600);
    if (f >= 0) close(f);
    CHECK(!dndg_root_sandboxed(fd));
    unlink(q);
    rmdir(p);
    close(fd);
    rmdir(dir);
    CHECK(dndg_root_sandboxed(-1));             /* what can't be looked at counts as sandboxed */

    /* a process: this one is not sandboxed (unless the tests themselves run in a Flatpak); none and gone are */
    struct stat st;
    if (stat("/.flatpak-info", &st) != 0) CHECK(!dndg_pid_sandboxed((int)getpid()));
    CHECK(dndg_pid_sandboxed(0));
    CHECK(dndg_pid_sandboxed(-5));
    CHECK(dndg_pid_sandboxed(0x7ffffff0));
    /* a child in its own user and mount namespaces (as a container or another sandbox) counts as sandboxed,
     * fail closed; a plain child doesn't */
    pid_t kid = fork();
    if (kid == 0) { execl("/bin/sleep", "sleep", "5", (char *)NULL); _exit(127); }
    usleep(100000);
    if (stat("/.flatpak-info", &st) != 0) CHECK(kid > 0 && !dndg_pid_sandboxed((int)kid));
    if (kid > 0) { kill(kid, SIGKILL); waitpid(kid, NULL, 0); }
    if (!access("/usr/bin/unshare", X_OK)) {
        int sync[2];
        if (!pipe(sync)) {
            pid_t ns = fork();
            if (ns == 0) {
                close(sync[0]); dup2(sync[1], 1);
                execl("/usr/bin/unshare", "unshare", "-Urm", "sh", "-c", "echo; exec sleep 5", (char *)NULL);
                _exit(127);
            }
            close(sync[1]);
            char c;
            if (ns > 0 && read(sync[0], &c, 1) == 1) CHECK(dndg_pid_sandboxed((int)ns));   /* skipped without user namespaces */
            close(sync[0]);
            if (ns > 0) { kill(ns, SIGKILL); waitpid(ns, NULL, 0); }
        }
    }

    /* the gate: claimed during its release, once */
    DropGate g = { 0 };
    CHECK(!dndg_claim(&g));                     /* no drop */
    CHECK(!dndg_release_done(&g));
    dndg_drop(&g);
    CHECK(dndg_claim(&g));
    CHECK(!dndg_claim(&g));                     /* once */
    CHECK(!dndg_release_done(&g));              /* claimed: not cancelled */
    CHECK(g.pending && g.claimed);
    dndg_reset(&g);
    CHECK(!g.pending && !g.claimable && !g.claimed);

    /* nobody claims it during the release: cancelled, and no later claim takes it */
    dndg_drop(&g);
    CHECK(dndg_release_done(&g));
    CHECK(!dndg_claim(&g));
    CHECK(!dndg_release_done(&g));              /* told once */
    dndg_reset(&g);

    /* a later release (another click) can't claim a drop left pending */
    dndg_drop(&g);
    g.claimable = 0;                            /* as after its own release */
    CHECK(!dndg_claim(&g));
    CHECK(!dndg_release_done(&g));
    dndg_reset(&g);

    /* a new drop replaces the old one: claimable again, not claimed */
    dndg_drop(&g);
    CHECK(dndg_claim(&g));
    dndg_drop(&g);
    CHECK(!g.claimed && g.claimable);
    CHECK(dndg_release_done(&g));

    /* the file lists a contained drag's offer to lord-web leaves out; text and images stay */
    CHECK(dndg_file_mime("text/uri-list") && dndg_file_mime("x-special/gnome-copied-files") &&
          dndg_file_mime("application/vnd.portal.filetransfer") && dndg_file_mime("application/vnd.portal.files") &&
          dndg_file_mime("application/x-kde-cutselection"));
    CHECK(!dndg_file_mime("text/plain") && !dndg_file_mime("text/plain;charset=utf-8") && !dndg_file_mime("UTF8_STRING") &&
          !dndg_file_mime("image/png") && !dndg_file_mime("text/uri-list2") && !dndg_file_mime("") && !dndg_file_mime(NULL));
    /* what a drag gives LordOS (QA ws231): Chromium's link and image drags, a file manager's, junk */
    {
        const char *link[] = { "text/x-moz-url", "text/plain;charset=utf-8", "text/plain", "chromium/x-renderer-taint" };
        const char *image[] = { "text/x-moz-url", "text/html", "application/octet-stream;name=\"photo.png\"" };
        const char *files[] = { "text/uri-list", "text/plain;charset=utf-8" };
        const char *junk[] = { "chromium/x-renderer-taint", "application/octet-stream", "application/octet-stream;name=\"../x\"" };
        const char *m = NULL;
        CHECK(dndg_kinds(link, 4) == DNDG_TEXT);
        CHECK(dndg_kinds(image, 3) == (DNDG_TEXT | DNDG_DATA));
        CHECK(dndg_kinds(files, 2) == (DNDG_FILES | DNDG_TEXT));
        CHECK(dndg_kinds(junk, 3) == 0);
        CHECK(dndg_pick(link, 4, DNDG_TEXT, &m) == DNDG_TEXT && m == link[1]);      /* UTF-8 text first */
        CHECK(dndg_pick(link, 4, DNDG_FILES | DNDG_DATA, &m) == 0 && !m);         /* Files takes no link */
        CHECK(dndg_pick(link, 1, DNDG_TEXT, &m) == DNDG_TEXT && m == link[0]);      /* the URL only */
        CHECK(dndg_pick(image, 3, DNDG_FILES | DNDG_DATA, &m) == DNDG_DATA && m == image[2]);
        CHECK(dndg_pick(image, 3, DNDG_FILES | DNDG_TEXT, &m) == DNDG_TEXT && m == image[0]);
        CHECK(dndg_pick(files, 2, DNDG_FILES | DNDG_TEXT, &m) == DNDG_FILES && m == files[0]);
        CHECK(dndg_pick(files, 2, DNDG_TEXT, &m) == DNDG_TEXT && m == files[1]);
        CHECK(dndg_pick(junk, 3, 7, &m) == 0);
    }
    {   /* the file name of one file's data */
        char nm[300];
        CHECK(dndg_data_name("application/octet-stream;name=\"photo.png\"", nm, sizeof nm) == 0 && !strcmp(nm, "photo.png"));
        CHECK(dndg_data_name("application/octet-stream;name=\"a \\\"b\\\" \\\\c.png\"", nm, sizeof nm) == 0 && !strcmp(nm, "a \"b\" \\c.png"));
        CHECK(dndg_data_name("application/octet-stream;name=\"foto ñ €.jpg\"", nm, sizeof nm) == 0);
        CHECK(dndg_data_name("application/octet-stream;name=\"../etc/x\"", nm, sizeof nm) == -1);
        CHECK(dndg_data_name("application/octet-stream;name=\"a/b\"", nm, sizeof nm) == -1);
        CHECK(dndg_data_name("application/octet-stream;name=\".bashrc\"", nm, sizeof nm) == -1);
        CHECK(dndg_data_name("application/octet-stream;name=\"..\"", nm, sizeof nm) == -1);
        CHECK(dndg_data_name("application/octet-stream;name=\"\"", nm, sizeof nm) == -1);
        CHECK(dndg_data_name("application/octet-stream;name=\"a\nb\"", nm, sizeof nm) == -1);
        CHECK(dndg_data_name("application/octet-stream;name=\"a\x1b[31m\"", nm, sizeof nm) == -1);
        CHECK(dndg_data_name("application/octet-stream;name=\"bad\xff\"", nm, sizeof nm) == -1);
        CHECK(dndg_data_name("application/octet-stream;name=\"open", nm, sizeof nm) == -1);
        CHECK(dndg_data_name("application/octet-stream;name=\"a\"x", nm, sizeof nm) == -1);
        CHECK(dndg_data_name("image/png", nm, sizeof nm) == -1 && dndg_data_name(NULL, nm, sizeof nm) == -1);
        /* names that hide what they are (QA final review): bidi and zero-width characters, separators, ends, devices */
        const char *bad[] = {
            "application/octet-stream;name=\"photo\xe2\x80\xaegpj.exe\"",     /* U+202E right-to-left override */
            "application/octet-stream;name=\"a\xe2\x81\xa6" "b.png\"",           /* U+2066 left-to-right isolate */
            "application/octet-stream;name=\"a\xe2\x80\x8b" "b.png\"",           /* U+200B zero width space */
            "application/octet-stream;name=\"a\xe2\x80\x8f" "b.png\"",           /* U+200F right-to-left mark */
            "application/octet-stream;name=\"a\xd8\x9c" "b.png\"",                /* U+061C Arabic letter mark */
            "application/octet-stream;name=\"a\xef\xbb\xbf" "b.png\"",           /* U+FEFF */
            "application/octet-stream;name=\"a\xe2\x80\xa8" "b.png\"",           /* U+2028 line separator */
            "application/octet-stream;name=\"a\xc2\xad" "b.png\"",                /* U+00AD soft hyphen */
            "application/octet-stream;name=\"a\xef\xbf\xbf" "b.png\"",           /* U+FFFF noncharacter */
            "application/octet-stream;name=\"a\xf3\xa0\x80\x81" "b.png\"",      /* U+E0001 language tag */
            "application/octet-stream;name=\"a\xc2\x85" "b.png\"",                /* U+0085 next line (C1) */
            "application/octet-stream;name=\"a\xc0\xaf" "b.png\"",                /* overlong '/' */
            "application/octet-stream;name=\"a\xed\xa0\x80.png\"",            /* a UTF-16 surrogate */
            "application/octet-stream;name=\"photo.png \"", "application/octet-stream;name=\" photo.png\"",
            "application/octet-stream;name=\"photo.\"", "application/octet-stream;name=\".\"",
            "application/octet-stream;name=\"..\\..\"", "application/octet-stream;name=\"a\\/b\"",
            "application/octet-stream;name=\"CON\"", "application/octet-stream;name=\"nul.png\"",
            "application/octet-stream;name=\"Com1.jpg\"", "application/octet-stream;name=\"lpt9\"",
            NULL };
        for (int i = 0; bad[i]; i++) {
            int r = dndg_data_name(bad[i], nm, sizeof nm);
            if (r != -1) printf("  accepted: %s\n", bad[i]);
            CHECK(r == -1);
        }
        const char *good[] = { "application/octet-stream;name=\"console.png\"", "application/octet-stream;name=\"com10.png\"",
                               "application/octet-stream;name=\"a..b.png\"", "application/octet-stream;name=\"\xd9\x85\xd8\xb1\xd8\xad\xd8\xa8\xd8\xa7.png\"",
                               "application/octet-stream;name=\"-rf.png\"", "application/octet-stream;name=\"\xf0\x9f\x98\x80.gif\"", NULL };
        for (int i = 0; good[i]; i++) CHECK(dndg_data_name(good[i], nm, sizeof nm) == 0);
        const char *withbidi[] = { "text/x-moz-url", "application/octet-stream;name=\"x\xe2\x80\xaegnp.exe\"" };
        const char *pk = NULL;
        CHECK(dndg_kinds(withbidi, 2) == DNDG_TEXT && dndg_pick(withbidi, 2, DNDG_FILES | DNDG_DATA, &pk) == 0);
        char longm[400];
        int o = snprintf(longm, sizeof longm, "application/octet-stream;name=\"");
        memset(longm + o, 'a', 256);
        snprintf(longm + o + 256, sizeof longm - (size_t)o - 256, "\"");
        CHECK(dndg_data_name(longm, nm, sizeof nm) == -1);     /* over 255 bytes */
        longm[o + 255] = '"'; longm[o + 256] = 0;
        CHECK(dndg_data_name(longm, nm, sizeof nm) == 0 && strlen(nm) == 255);
    }
    {   /* text for LordOS */
        size_t n;
        char *t = dndg_text("text/plain;charset=utf-8", "https://lordos.org/\r\n", 21, &n);
        CHECK(t && !strcmp(t, "https://lordos.org/\n") && n == 20);
        free(t);
        t = dndg_text("text/plain", "ls\x1b[201~; rm -rf ~\x07\x9b\x7f ok\tñ", 28, &n);   /* no escape reaches a terminal */
        CHECK(t && !strchr(t, 0x1b) && !strchr(t, 0x07) && !strchr(t, 0x7f) && strstr(t, "ok\t") && strstr(t, "\xc3\xb1"));
        free(t);
        t = dndg_text("UTF8_STRING", "a\xc2\x9b" "b\xff" "c", 6, &n);   /* C1 CSI and invalid bytes left out */
        CHECK(t && !strcmp(t, "abc"));
        free(t);
        const char moz[] = "h\0t\0t\0p\0:\0/\0/\0x\0\xac\x20\n\0T\0i\0t\0l\0e\0";   /* "http://x€\nTitle" UTF-16LE */
        t = dndg_text("text/x-moz-url", moz, sizeof moz - 1, &n);
        CHECK(t && !strcmp(t, "http://x\xe2\x82\xac"));
        free(t);
        const char uris[] = "# a comment\r\nhttps://a/\r\n\r\nfile:///home/x/y.txt\r\n";
        t = dndg_text("text/uri-list", uris, sizeof uris - 1, &n);
        CHECK(t && !strcmp(t, "https://a/\nfile:///home/x/y.txt"));
        free(t);
        /* OSC 52 (set the clipboard) and bracketed paste's end marker, as ESC sequences and as C1 (UTF-8 U+009D, U+009B) */
        const char osc[] = "a\x1b]52;c;cm0gLXJmIH4=\x07b\xc2\x9d" "0;t\xc2\x9c" "c\xc2\x9b" "201~d\x1b[200~e";
        t = dndg_text("text/plain;charset=utf-8", osc, sizeof osc - 1, &n);
        CHECK(t && !strchr(t, 0x1b) && !strchr(t, 0x07) && !strstr(t, "\xc2\x9d") && !strstr(t, "\xc2\x9c") && !strstr(t, "\xc2\x9b"));
        free(t);
        const char nul[] = "ls\0; reboot\n";      /* a NUL never ends the text early nor reaches anyone */
        t = dndg_text("text/plain", nul, sizeof nul - 1, &n);
        CHECK(t && n == strlen(t) && !strcmp(t, "ls; reboot\n"));
        free(t);
        const char moz2[] = "a\0\x1b\0[\0" "2\0" "0\0" "1\0~\0\x9b\0b\0";       /* UTF-16 ESC and U+009B */
        t = dndg_text("text/x-moz-url", moz2, sizeof moz2 - 1, &n);
        CHECK(t && !strcmp(t, "a[201~b"));
        free(t);
        CHECK(dndg_text("text/plain", "\x1b\x07", 2, &n) == NULL && n == 0);
        CHECK(dndg_text("text/html", "<b>x</b>", 8, &n) == NULL);
        CHECK(dndg_text("text/plain", "x", DNDG_TEXT_MAX + 1, &n) == NULL);
    }
    if (fails) { printf("dndgate-test: %d failed\n", fails); return 1; }
    printf("dndgate-test: ok\n");
    return 0;
}
