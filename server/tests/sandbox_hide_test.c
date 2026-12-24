/* sandbox_hide_test.c — the folder a Flatpak app doesn't see (sandbox.h's hide[]; where the Passwords vault is, docs/PASSWORDS-KDBX.md
 * 6.4): in the launcher's view it can't be opened, nor what is in it, with the home read-only and with a writable folder bound
 * over it, and neither inside a bubblewrap made there with the whole home, as Flatpak does for an app that asks for it. Nor after
 * a save, which puts another file in the place of the vault, with the app running; and the app can't move that folder away. What is beside the folder is as always.
 * Needs unprivileged user namespaces, and a home that isn't under /tmp or /var/tmp (the view has its own); exit 77 without. */
#include "../src/sec/sandbox.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <signal.h>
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
    static char p[4][4300];
    if (argc > 2 && !strcmp(argv[1], "look")) {              /* the app: what it sees when it starts, and after a save */
        for (int k = 0; k < 2; k++) {
            char c;
            snprintf(p[0], sizeof p[0], "%s-moved", argv[2]);
            if (!k && !rename(argv[2], p[0])) { putchar('M'); fflush(stdout); return 0; }      /* out from under what covers it */
            for (int i = 2; i < argc; i++) putchar(can(argv[i]));
            fflush(stdout);
            if (!k && read(0, &c, 1) < 0) return 1;
        }
        return 0;
    }
    signal(SIGPIPE, SIG_IGN);
    const char *h = getenv("HOME");
    char base[4096], self[4096];
    ssize_t sl = readlink("/proc/self/exe", self, sizeof self - 1);
    self[sl > 0 ? sl : 0] = 0;
    if (!h || h[0] != '/' || !strncmp(h, "/tmp", 4) || !strncmp(h, "/var/tmp", 8) || snprintf(base, sizeof base, "%s/.cache", h) >= 3900) { printf("sandbox-hide-test: skipped: needs a home\n"); return 77; }
    mkdir(base, 0700);
    strcat(base, "/lordos-hide-test.XXXXXX");
    if (!mkdtemp(base)) { printf("sandbox-hide-test: skipped: the home can't be written\n"); return 77; }
    static const char *const names[4] = { "Docs/Keys", "Docs/Keys/v.kdbx", "Docs/letter.txt", "me" };
    for (int i = 0; i < 4; i++) snprintf(p[i], sizeof p[i], "%s/%s", base, names[i]);
    char docs[4300], gone[4300], tmp[4300], c[9200];
    snprintf(docs, sizeof docs, "%s/Docs", base); snprintf(gone, sizeof gone, "%s/no disk/Keys", base); snprintf(tmp, sizeof tmp, "%s/Docs/Keys/v.kdbx.lordos-tmp", base);
    mkdir(docs, 0700); mkdir(p[0], 0700);
    put(p[1]); put(p[2]);
    snprintf(c, sizeof c, "cp '%s' '%s'", self, p[3]);       /* this program, where the view has it */
    int fails = system(c) != 0, skipped = 0, bw = !system("command -v bwrap >/dev/null 2>&1");
    for (int rw = 0; rw < 2; rw++) for (int in = 0; in <= bw; in++) {
        int r[2], w[2];
        if (pipe(r) || pipe(w)) return 1;
        pid_t t = fork();
        if (!t) {
            close(r[0]); close(w[1]);
            SandboxFilesCfg cfg = { .home = base, .keep_home = 1, .home_ro = 1 };
            if (rw) cfg.rw[0] = docs;
            cfg.hide[0] = gone; cfg.hide[1] = p[0];          /* one whose disk isn't here stops nothing */
            if (sandbox_files_isolate(&cfg)) _exit(0);
            dup2(r[1], 1); dup2(w[0], 0);
            /* a program started in the view, as `flatpak run` is: with no capabilities of the namespace left */
            if (!in) execl(p[3], p[3], "look", p[0], p[1], p[2], (char *)NULL);
            execlp("bwrap", "bwrap", "--ro-bind", "/", "/", "--bind", base, base, "--dev", "/dev", p[3], "look", p[0], p[1], p[2], (char *)NULL);
            _exit(0);
        }
        close(r[1]); close(w[0]);
        char o[7] = "";
        ssize_t n = 0, k;
        while (n < 3 && (k = read(r[0], o + n, (size_t)(3 - n))) > 0) n += k;
        put(tmp);                                            /* a save, with the app running */
        if (rename(tmp, p[1]) || write(w[1], "g", 1) < 0) fails++;
        while (n && n < 6 && (k = read(r[0], o + n, (size_t)(6 - n))) > 0) n += k;
        close(r[0]); close(w[1]);
        waitpid(t, NULL, 0);
        if (!n && !rw && !in) { skipped = 1; break; }
        int good = n == 6;
        for (int i = 0; i < 6; i += 3) good = good && o[i] == '-' && (o[i + 1] == '-' || o[i + 1] == 'x') && o[i + 2] == 'r';
        if (!good) { printf("FAIL: %s%s: \"%s\"\n", rw ? "its folder writable" : "the home read-only", in ? ", in a bubblewrap" : "", o); fails++; }
    }
    /* the home itself can't be one of them: nothing is started */
    int e[2];
    if (!skipped && !pipe(e)) {
        pid_t t = fork();
        if (!t) {
            close(e[0]);
            SandboxFilesCfg cfg = { .home = base, .keep_home = 1, .home_ro = 1, .hide = { base } };
            if (!sandbox_files_isolate(&cfg) && write(e[1], "s", 1) < 0) {}
            _exit(0);
        }
        char o;
        close(e[1]);
        if (read(e[0], &o, 1) != 0) { printf("FAIL: started with the home hidden\n"); fails++; }
        waitpid(t, NULL, 0);
    }
    snprintf(c, sizeof c, "find '%s' -delete", base);
    if (system(c)) { /* left */ }
    if (skipped) { printf("sandbox-hide-test: skipped: needs unprivileged user namespaces\n"); return 77; }
    printf("sandbox-hide-test: %s%s\n", fails ? "FAILED" : "ok", bw ? "" : " (without bubblewrap)");
    return fails != 0;
}
