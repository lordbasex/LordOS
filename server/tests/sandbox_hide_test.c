/* sandbox_hide_test.c — what a Flatpak app doesn't see (sandbox.h's hide[]; the Passwords vault, docs/PASSWORDS-KDBX.md 6.4): in
 * the launcher's view a hidden file and a hidden folder can't be opened, with the home read-only and with a writable folder
 * bound over it, and neither inside a bubblewrap made there with the whole home, as Flatpak does for an app that asks for it;
 * what is beside them is as always. Needs unprivileged user namespaces, and a folder that isn't under /tmp or /var/tmp
 * (the view has its own); exit 77 without. */
#include "../src/sec/sandbox.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static void put(const char *p) { int f = open(p, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600); if (f >= 0) { if (write(f, "secret", 6) < 0) {} close(f); } }
static char can(const char *p) {
    struct stat st;
    if (stat(p, &st)) return 'x';
    if (S_ISDIR(st.st_mode)) { DIR *d = opendir(p); if (d) closedir(d); return d ? 'r' : errno == EACCES ? '-' : '?'; }
    char b[8];
    int f = open(p, O_RDONLY | O_CLOEXEC), n = f >= 0 ? (int)read(f, b, 8) : -1;
    if (f >= 0) close(f);
    return f < 0 ? errno == EACCES ? '-' : '?' : n == 6 ? 'r' : 'e';
}

int main(int argc, char **argv) {
    static char p[6][4300];
    if (argc > 2 && !strcmp(argv[1], "look")) {              /* in the bubblewrap */
        for (int i = 2; i < argc; i++) putchar(can(argv[i]));
        fflush(stdout);
        return 0;
    }
    const char *h = getenv("HOME");
    char base[4096], self[4096];
    ssize_t sl = readlink("/proc/self/exe", self, sizeof self - 1);
    self[sl > 0 ? sl : 0] = 0;
    if (!h || h[0] != '/' || !strncmp(h, "/tmp", 4) || !strncmp(h, "/var/tmp", 8) || snprintf(base, sizeof base, "%s/.cache", h) >= 3900) { printf("sandbox-hide-test: skipped: needs a home\n"); return 77; }
    mkdir(base, 0700);
    strcat(base, "/lordos-hide-test.XXXXXX");
    if (!mkdtemp(base)) { printf("sandbox-hide-test: skipped: the home can't be written\n"); return 77; }
    static const char *const names[6] = { "Docs", "Docs/v.kdbx", "Docs/letter.txt", "Vault", "Vault/v.kdbx", "me" };
    for (int i = 0; i < 6; i++) snprintf(p[i], sizeof p[i], "%s/%s", base, names[i]);
    mkdir(p[0], 0700); mkdir(p[3], 0700);
    put(p[1]); put(p[2]); put(p[4]);
    char c[9200];
    snprintf(c, sizeof c, "cp '%s' '%s'", self, p[5]);       /* this program, where the view has it */
    int fails = system(c) != 0, skipped = 0, bw = !system("command -v bwrap >/dev/null 2>&1");
    for (int rw = 0; rw < 2; rw++) for (int in = 0; in <= bw; in++) {
        int r[2];
        if (pipe(r)) return 1;
        pid_t t = fork();
        if (!t) {
            close(r[0]);
            SandboxFilesCfg cfg = { .home = base, .keep_home = 1, .home_ro = 1 };
            if (rw) cfg.rw[0] = p[0];
            cfg.hide[0] = p[1]; cfg.hide[1] = p[3];
            char gone[4400];
            snprintf(gone, sizeof gone, "%s/v.kdbx.lordos-tmp", p[0]);
            cfg.hide[2] = gone;                              /* one that isn't there stops nothing */
            if (sandbox_files_isolate(&cfg)) _exit(0);
            dup2(r[1], 1);
            /* a program started in the view, as `flatpak run` is: with no capabilities of the namespace left */
            if (!in) execl(p[5], p[5], "look", p[1], p[2], p[3], p[4], (char *)NULL);
            execlp("bwrap", "bwrap", "--ro-bind", "/", "/", "--bind", base, base, "--dev", "/dev", p[5], "look", p[1], p[2], p[3], p[4], (char *)NULL);
            _exit(0);
        }
        close(r[1]);
        char o[5] = "";
        ssize_t n = 0, k;
        while (n < 4 && (k = read(r[0], o + n, (size_t)(4 - n))) > 0) n += k;
        close(r[0]);
        waitpid(t, NULL, 0);
        if (!n && !rw && !in) { skipped = 1; break; }
        /* the file: there, not to be opened; the letter beside it: as always; the folder: closed; and what is in it, not seen */
        int good = n == 4 && o[0] == '-' && o[1] == 'r' && o[2] == '-' && (o[3] == '-' || o[3] == 'x');
        if (!good) { printf("FAIL: %s%s: \"%s\"\n", rw ? "its folder writable" : "the home read-only", in ? ", in a bubblewrap" : "", o); fails++; }
    }
    snprintf(c, sizeof c, "find '%s' -delete", base);
    if (system(c)) { /* left */ }
    if (skipped) { printf("sandbox-hide-test: skipped: needs unprivileged user namespaces\n"); return 77; }
    printf("sandbox-hide-test: %s%s\n", fails ? "FAILED" : "ok", bw ? "" : " (without bubblewrap)");
    return fails != 0;
}
