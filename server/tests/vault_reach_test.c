/* vault_reach_test.c — ~/.local/share/lordos/vaults is lord-server's alone (fsprotect.h VAULTS_DIR): it says which vault each browser uses
 * (webpw/wplinks.h). Here is lord-vault's own code, confined by its own lockdown() with the folder it is given, and then it tries to
 * read that file, change it, put another in its place or make one. The first vault's process, and another's. */
#include "../src/sec/sandbox.h"
static int confined_as;
/* the same confinement, but for the name: with one, a scope would be asked of the session this test runs in */
static int apply(const SandboxHelperCfg *cfg) { SandboxHelperCfg c = *cfg; c.name = NULL; return confined_as = sandbox_apply_helper(&c); }
#define sandbox_apply_helper apply
#define main vault_main_
#include "../src/vault/vault.c"
#undef main
#undef sandbox_apply_helper
#include "../src/fsprotect.h"
#include <sys/wait.h>

static char root[PATH_MAX + 64], file[PATH_MAX + 128];
static int bad;
static void no(const char *what, int got) { if (got) { bad = 1; fprintf(stderr, "vault-reach-test: it could %s\n", what); } }
static int opens(int d, const char *p, int how) { int f = openat(d, p, how | O_CLOEXEC, 0600); if (f >= 0) close(f); return f >= 0; }

static int child(int other) {
    char d[PATH_MAX + 128], up[64], to[96], b[8] = "";
    const char *back = other ? "../../.." : "..";
    vault_other = other;
    snprintf(d, sizeof d, "%s" VAULT_DIR "%s", root, other ? "/others/1" : "");
    vault_dirfd = open(d, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    snprintf(up, sizeof up, "%s/vaults", back);
    snprintf(to, sizeof to, "%s/links", up);
    /* without it, this very process reaches all of that: what fails below is the sandbox */
    if (vault_dirfd < 0 || !opens(vault_dirfd, to, O_RDWR) || !opens(AT_FDCWD, file, O_RDWR)) { fprintf(stderr, "vault-reach-test: not set up\n"); return 1; }
    lockdown();
    if (!(confined_as & SB_LANDLOCK_FS)) return 77;
    int f = openat(vault_dirfd, "own", O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (f < 0 || write(f, "vault", 5) != 5 || close(f) || (f = openat(vault_dirfd, "own", O_RDONLY | O_CLOEXEC)) < 0 || read(f, b, 5) != 5 || strcmp(b, "vault")) { fprintf(stderr, "vault-reach-test: not even its own folder\n"); return 1; }
    close(f);
    /* the kernel's sandbox doesn't hold chmod back: opened to everybody, it is as closed to this process as before (and wplinks.c shuts the
     * folder again, and takes no file that others may write) */
    if (fchmodat(vault_dirfd, up, 0777, 0) || fchmodat(vault_dirfd, to, 0666, 0)) { /* better still */ }
    no("read it", opens(vault_dirfd, to, O_RDONLY) || opens(AT_FDCWD, file, O_RDONLY));
    no("write in it", opens(vault_dirfd, to, O_WRONLY) || opens(AT_FDCWD, file, O_WRONLY) || opens(vault_dirfd, to, O_WRONLY | O_TRUNC));
    snprintf(to, sizeof to, "%s/links.new", up);
    no("make another there", opens(vault_dirfd, to, O_WRONLY | O_CREAT));
    no("make a folder there", !mkdirat(vault_dirfd, to, 0700));
    no("list the folder", opens(vault_dirfd, up, O_RDONLY | O_DIRECTORY));
    f = openat(vault_dirfd, up, O_PATH | O_DIRECTORY | O_CLOEXEC);
    no("get there through the folder", f >= 0 && (opens(f, "links", O_RDONLY) || opens(f, "links", O_WRONLY) || opens(f, "new", O_WRONLY | O_CREAT)));
    if (f >= 0) close(f);
    snprintf(to, sizeof to, "%s/links", up);
    no("put its own in its place", !renameat(vault_dirfd, "own", vault_dirfd, to));
    no("take it away", !renameat(vault_dirfd, to, vault_dirfd, "taken") || !unlinkat(vault_dirfd, to, 0));
    no("have it under another name", !linkat(vault_dirfd, to, vault_dirfd, "same", 0));
    if (!symlinkat(to, vault_dirfd, "way")) no("follow a link of its own", opens(vault_dirfd, "way", O_RDONLY) || opens(vault_dirfd, "way", O_WRONLY));
    char old[96];
    snprintf(old, sizeof old, "%s/vaults.old", back);
    no("put another folder in its place", !renameat(vault_dirfd, up, vault_dirfd, old));
    return bad;
}

/* before the first browser is linked there is no folder yet: it can't be there first with one of its own */
static int early(int other) {
    char d[PATH_MAX + 128];
    const char *up = other ? "../../../vaults" : "../vaults";
    vault_other = other;
    snprintf(d, sizeof d, "%s" VAULT_DIR "%s", root, other ? "/others/1" : "");
    vault_dirfd = open(d, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (vault_dirfd < 0 || mkdirat(vault_dirfd, up, 0700) || unlinkat(vault_dirfd, up, AT_REMOVEDIR)) { fprintf(stderr, "vault-reach-test: not set up\n"); return 1; }
    lockdown();
    if (!(confined_as & SB_LANDLOCK_FS)) return 77;
    if (mkdirat(vault_dirfd, "mine", 0700)) { fprintf(stderr, "vault-reach-test: not even its own folder\n"); return 1; }
    no("make the folder first", !mkdirat(vault_dirfd, up, 0700));
    no("put a link there first", !symlinkat("vault/mine", vault_dirfd, up));
    no("move one of its own there", !renameat(vault_dirfd, "mine", vault_dirfd, up));
    no("put a file there", opens(vault_dirfd, up, O_WRONLY | O_CREAT));
    return bad;
}
static int in_child(int (*f)(int), int other) {
    int s = 0;
    pid_t p = fork();
    if (!p) _exit(f(other));
    return p < 0 || waitpid(p, &s, 0) != p || !WIFEXITED(s) ? 1 : WEXITSTATUS(s);
}

int main(void) {
    static const char was[] = "lordos-browsers 1\nmain - -\nend\n";
    char d[PATH_MAX + 128], b[64] = "";
    int r = 0;
    snprintf(root, sizeof root, "%.4000s/build/vault-reach-XXXXXX", getcwd(d, PATH_MAX - 64) ? d : ".");
    if (!mkdtemp(root)) { perror(root); return 1; }
    static const char *const dirs[] = { "/.local", "/.local/share", "/.local/share/lordos", VAULT_DIR, VAULT_DIR "/others", VAULT_DIR "/others/1", VAULTS_DIR };
    for (size_t i = 0; i < sizeof dirs / sizeof *dirs; i++) { snprintf(d, sizeof d, "%s%s", root, dirs[i]); mkdir(d, 0700); }
    snprintf(file, sizeof file, "%s" VAULTS_DIR "/links", root);
    int f = open(file, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (f < 0 || write(f, was, sizeof was - 1) != (ssize_t)sizeof was - 1) return 1;
    close(f);
    for (int other = 0; other < 2 && !r; other++) r = in_child(child, other);
    f = open(file, O_RDONLY | O_CLOEXEC);
    if (!r && (f < 0 || read(f, b, sizeof b - 1) != (ssize_t)sizeof was - 1 || strcmp(b, was) )) { fprintf(stderr, "vault-reach-test: it isn't as it was\n"); r = 1; }
    if (f >= 0) close(f);
    snprintf(d, sizeof d, "%s" VAULTS_DIR, root);
    if (!r && (unlink(file) || rmdir(d))) r = 1;
    for (int other = 0; other < 2 && !r; other++) r = in_child(early, other);
    if (!r && !access(d, F_OK)) { fprintf(stderr, "vault-reach-test: the folder is there\n"); r = 1; }
    snprintf(d, sizeof d, "rm -rf '%s'", root);
    if (system(d)) r = 1;
    if (r == 77) { printf("vault-reach-test: skipped: needs Landlock\n"); return 0; }
    if (!r) printf("vault-reach-test: lord-vault's sandbox has nothing of lord-server's folder\n");
    return r;
}
