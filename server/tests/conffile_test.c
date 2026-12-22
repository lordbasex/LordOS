/* conffile_test.c — one value of a KEY=value file (src/conffile.h): who signs in by itself (session.conf) and the
 * computer's language (default/locale) are read the same way by lord-sessiond, the administrator helper and Settings.
 * QA 0.8.10.3: Settings → Users said automatic login was off while it was on (it matched the comment above the line), and
 * the login screen's process never got the computer's language (the file is a link on Debian 13). */
#include "conffile.h"

#include <stdio.h>
#include <stdlib.h>

static int fails, n;
static void is(const char *what, const char *text, const char *key, const char *want, int found) {
    char v[64];
    int r = conf_value(text, key, v, sizeof v);
    n++;
    if (strcmp(v, want) || r != found) { fails++; printf("FAIL %s: \"%s\" (%d), want \"%s\" (%d)\n", what, v, r, want, found); }
}
static void file(const char *what, const char *path, int follow, const char *want) {
    char v[64];
    conf_file_value(path, "LANG", follow, v, sizeof v);
    n++;
    if (strcmp(v, want)) { fails++; printf("FAIL %s: \"%s\", want \"%s\"\n", what, v, want); }
}

int main(void) {
    /* what users_admin.c writes, byte for byte: the comment names the key too */
#define HEAD "# Written by LordOS (Settings → Users). See docs/SESSIONS.md\n# AUTOLOGIN=user logs in automatically at boot; empty: login screen\n"
    is("the file LordOS writes, on", HEAD "AUTOLOGIN=prueba\n", "AUTOLOGIN", "prueba", 1);
    is("the file LordOS writes, off", HEAD "AUTOLOGIN=\n", "AUTOLOGIN", "", 1);
    is("the installer's, with USER=", HEAD "AUTOLOGIN=ana\nUSER=ana\n", "AUTOLOGIN", "ana", 1);
    is("only the comment", HEAD, "AUTOLOGIN", "", 0);
    is("a comment without a space", "#AUTOLOGIN=ana\n", "AUTOLOGIN", "", 0);
    is("the line after a comment that ends the file", "# x\nAUTOLOGIN=ana", "AUTOLOGIN", "ana", 1);
    is("a comment after the value", "AUTOLOGIN=ana # the owner\n", "AUTOLOGIN", "ana", 1);
    is("spaces after the value", "AUTOLOGIN=ana  \t\n", "AUTOLOGIN", "ana", 1);
    is("Windows line ends", "AUTOLOGIN=ana\r\nUSER=x\r\n", "AUTOLOGIN", "ana", 1);
    is("spaces around the = are no assignment", "AUTOLOGIN = ana\n", "AUTOLOGIN", "", 0);
    is("a space after the =: empty, as in a shell", "AUTOLOGIN= ana\n", "AUTOLOGIN", "", 1);
    is("the key starts its line", "  AUTOLOGIN=ana\n", "AUTOLOGIN", "", 0);
    is("another key that ends with it", "NO_AUTOLOGIN=ana\n", "AUTOLOGIN", "", 0);
    is("another key that starts with it", "AUTOLOGIN_DELAY=5\n", "AUTOLOGIN", "", 0);
    is("twice: the last one wins", "AUTOLOGIN=ana\nAUTOLOGIN=luis\n", "AUTOLOGIN", "luis", 1);
    is("twice: the last one turns it off", "AUTOLOGIN=ana\nAUTOLOGIN=\n", "AUTOLOGIN", "", 1);
    is("quotes", "AUTOLOGIN=\"ana\"\n", "AUTOLOGIN", "ana", 1);
    is("single quotes", "LANG='es_ES.UTF-8'\n", "LANG", "es_ES.UTF-8", 1);
    is("a locale with a modifier", "LANG=ca_ES.UTF-8@valencia\n", "LANG", "ca_ES.UTF-8@valencia", 1);
    is("LANG isn't LANGUAGE", "LANGUAGE=en\nLANG=es_ES.UTF-8\n", "LANG", "es_ES.UTF-8", 1);
    is("two keyboard layouts", "XKBLAYOUT=\"us,es\"\n", "XKBLAYOUT", "us,es", 1);
    is("an empty file", "", "AUTOLOGIN", "", 0);
    /* a comment longer than any line buffer: its tail never starts a line */
    static char big[2048];
    memset(big, 'x', 600);
    big[0] = '#';
    for (int i = 120; i < 600; i += 1) if (i + 13 < 600 && i % 14 == 0) memcpy(big + i, "AUTOLOGIN=eve", 13);
    strcpy(big + 600, "\nAUTOLOGIN=ana\n");
    is("a very long comment", big, "AUTOLOGIN", "ana", 1);
    char v[4];
    conf_value("AUTOLOGIN=abcdef\n", "AUTOLOGIN", v, sizeof v);
    n++;
    if (strcmp(v, "abc")) { fails++; printf("FAIL a short buffer: %s\n", v); }

    char dir[] = "/tmp/conffile-test-XXXXXX", real[64], lnk[64], fifo[64];
    if (!mkdtemp(dir)) { perror("mkdtemp"); return 1; }
    snprintf(real, sizeof real, "%s/locale.conf", dir);
    snprintf(lnk, sizeof lnk, "%s/locale", dir);
    snprintf(fifo, sizeof fifo, "%s/fifo", dir);
    FILE *f = fopen(real, "w");
    if (!f || fputs("# LANG=en_US.UTF-8\nLANG=es_ES.UTF-8\n", f) < 0 || fclose(f) || symlink("locale.conf", lnk) || mkfifo(fifo, 0600)) { perror(dir); return 1; }
    file("a file", real, 0, "es_ES.UTF-8");
    file("/etc/default/locale, a link on Debian 13", lnk, 1, "es_ES.UTF-8");
    file("a link in a person's home", lnk, 0, "");
    file("a FIFO never blocks", fifo, 1, "");
    file("no file", "/nonexistent/locale", 1, "");
    unlink(real); unlink(lnk); unlink(fifo); rmdir(dir);

    printf("conffile: %d checks, %d failures\n", n, fails);
    return fails ? 1 : 0;
}
