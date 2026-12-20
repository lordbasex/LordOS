/* The transfer folder's script for Linux guests (src/vm/xferguest.h, docs/VIRTUALIZATION.md 6.7.1; #292), run as lord-vm
 * sends it, by /bin/sh, in a made-up guest under a temporary folder: the commands that need root or a real mount
 * (getent, mount, umount, findmnt, mountpoint, chown, stat -c %u, setfacl, runuser) are small stubs that keep the mount
 * table in a file; mkdir, ln, readlink, rmdir and the rest are the real ones on the temporary folder.
 *   build/xferguest-test            the checks
 *   build/xferguest-test --print    the script itself (tests/vm_share_boot.sh runs it in a real guest) */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "../src/vm/xferguest.h"
#include "../src/vm/vmvfsargs.h"

#include <errno.h>
#include <stdarg.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static int fails, runs;
static char T[256];

#define CHECK(c, ...) do { runs++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void put(const char *rel, const char *text, int mode) {
    char p[PATH_MAX + 64];
    snprintf(p, sizeof p, "%s/%s", T, rel);
    FILE *f = fopen(p, "w");
    if (!f) { perror(p); exit(2); }
    fputs(text, f);
    fclose(f);
    if (mode) chmod(p, (mode_t)mode);
}

static int sh(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static int sh(const char *fmt, ...) {
    char cmd[8192];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(cmd, sizeof cmd, fmt, ap);
    va_end(ap);
    int r = system(cmd);
    return WIFEXITED(r) ? WEXITSTATUS(r) : -1;
}

/* a fresh made-up guest: no mounts, the given passwd, the stubs */
static void guest(const char *passwd) {
    sh("rm -rf '%s/g' && mkdir -p '%s/g/bin' '%s/g/media' '%s/g/mnt' '%s/g/home'", T, T, T, T, T);
    char pw[4096] = "";
    /* name:uid:shell lines become passwd entries with their homes in the guest */
    const char *s = passwd;
    while (*s) {
        char name[64], shell[64];
        int uid;
        if (sscanf(s, "%63[^:]:%d:%63[^\n]", name, &uid, shell) != 3) break;
        char line[512];
        snprintf(line, sizeof line, "%s:x:%d:%d::%s/g/home/%s:%s\n", name, uid, uid, T, name, shell);
        strncat(pw, line, sizeof pw - strlen(pw) - 1);
        sh("mkdir -p '%s/g/home/%s'", T, name);
        const char *nl = strchr(s, '\n');
        if (!nl) break;
        s = nl + 1;
    }
    put("g/passwd", pw, 0);
    put("g/mounts", "", 0);
    put("g/rootowned", "", 0);
    put("g/log", "", 0);
    char b[4096];
    snprintf(b, sizeof b, "#!/bin/sh\ncat '%s/g/passwd'\n", T); put("g/bin/getent", b, 0755);
    /* the mount table: "<path> <fstype> <options>" */
    snprintf(b, sizeof b, "#!/bin/sh\nwhile [ $# -gt 1 ]; do shift; done\nawk -v p=\"$1\" '$1==p {print $2; exit}' '%s/g/mounts'\n", T);
    put("g/bin/findmnt", b, 0755);
    snprintf(b, sizeof b, "#!/bin/sh\n[ \"$1\" = -q ] && shift\nawk -v p=\"$1\" '$1==p {f=1} END {exit !f}' '%s/g/mounts'\n", T);
    put("g/bin/mountpoint", b, 0755);
    snprintf(b, sizeof b,
             "#!/bin/sh\necho \"mount $*\" >>'%s/g/log'\n[ -n \"$MOUNT_FAIL\" ] && exit 32\n"
             "[ \"$1\" = --no-canonicalize ] && shift\n"
             "[ \"$1 $2 $3 $4 $5\" = '-t virtiofs -o nosuid,nodev " VM_XFER_TAG "' ] || exit 33\n"
             "[ -d \"$6\" ] && [ ! -L \"$6\" ] || exit 34\necho \"$6 virtiofs nosuid,nodev\" >>'%s/g/mounts'\n", T, T);
    put("g/bin/mount", b, 0755);
    snprintf(b, sizeof b, "#!/bin/sh\n[ \"$1\" = -l ] && shift\necho \"umount $1\" >>'%s/g/log'\n"
             "awk -v p=\"$1\" '$1!=p' '%s/g/mounts' >'%s/g/mounts.n' && mv '%s/g/mounts.n' '%s/g/mounts'\n", T, T, T, T, T);
    put("g/bin/umount", b, 0755);
    snprintf(b, sizeof b, "#!/bin/sh\n[ \"$1\" = 0:0 ] || exit 1\necho \"$2\" >>'%s/g/rootowned'\n", T);
    put("g/bin/chown", b, 0755);
    snprintf(b, sizeof b, "#!/bin/sh\nif [ \"$1 $2\" = '-c %%u' ]; then grep -qxF -- \"$3\" '%s/g/rootowned' && echo 0 || echo 1000; else exec /usr/bin/stat \"$@\"; fi\n", T);
    put("g/bin/stat", b, 0755);
    snprintf(b, sizeof b, "#!/bin/sh\necho \"setfacl $*\" >>'%s/g/log'\n", T);
    put("g/bin/setfacl", b, 0755);
    /* a named ACL entry that may write, for the folders listed in aclw */
    put("g/aclw", "", 0);
    snprintf(b, sizeof b, "#!/bin/sh\nfor p; do :; done\ngrep -qxF -- \"$p\" '%s/g/aclw' && echo 'user:someone:rwx'\nexit 0\n", T);
    put("g/bin/getfacl", b, 0755);
    /* runuser -u <name> -- cmd...: the person's HOME from passwd */
    snprintf(b, sizeof b, "#!/bin/sh\n[ \"$1\" = -u ] || exit 1\nu=$2; shift 3\n"
             "h=$(awk -F: -v u=\"$u\" '$1==u {print $6}' '%s/g/passwd')\necho \"runuser $u\" >>'%s/g/log'\nHOME=$h exec \"$@\"\n", T, T);
    put("g/bin/runuser", b, 0755);
}

static char out[4096];
static int run(const char *env) {
    char script[PATH_MAX];
    snprintf(script, sizeof script, "%s/script", T);
    FILE *f = fopen(script, "w");
    fputs(XFER_MOUNT_SH, f);
    fclose(f);
    char cmd[PATH_MAX * 4];
    snprintf(cmd, sizeof cmd, "cd / && env -i %s PATH='%s/g/bin:/usr/bin:/bin' /bin/sh -c \"$(cat '%s')\" lordos-drop '%s/g/media' '%s/g/mnt/LordOS' 2>'%s/g/err'",
             env ? env : "", T, script, T, T, T);
    FILE *p = popen(cmd, "r");
    size_t n = fread(out, 1, sizeof out - 1, p);
    out[n] = 0;
    int r = pclose(p);
    return WIFEXITED(r) ? WEXITSTATUS(r) : -1;
}

/* "mounted", then the guest's people (" UID:GID" each, #498) */
static int said_mounted(void) { return !strncmp(out, "mounted", 7) && (!out[7] || out[7] == ' '); }
static int mounted(const char *rel) { return !sh("grep -q '^%s/g/%s virtiofs nosuid,nodev$' '%s/g/mounts'", T, rel, T); }
static int nmounts(void) { char c[PATH_MAX + 32]; snprintf(c, sizeof c, "wc -l <'%s/g/mounts'", T); FILE *p = popen(c, "r"); int n = -1; if (fscanf(p, "%d", &n) != 1) n = -1; pclose(p); return n; }
static int link_to(const char *rel, const char *target) {
    char p[PATH_MAX + 64], t[PATH_MAX + 64], got[PATH_MAX];
    snprintf(p, sizeof p, "%s/g/%s", T, rel);
    snprintf(t, sizeof t, "%s/g/%s", T, target);
    ssize_t n = readlink(p, got, sizeof got - 1);
    if (n < 0) return 0;
    got[n] = 0;
    return !strcmp(got, t);
}
static int exists(const char *rel) { char p[PATH_MAX + 64]; struct stat st; snprintf(p, sizeof p, "%s/g/%s", T, rel); return !lstat(p, &st); }
static int is_dir(const char *rel) { char p[PATH_MAX + 64]; struct stat st; snprintf(p, sizeof p, "%s/g/%s", T, rel); return !lstat(p, &st) && S_ISDIR(st.st_mode); }

static const char PEOPLE[] = "root:0:/bin/bash\nalice:1000:/bin/bash\nbob:1001:/usr/bin/zsh\nsvc:999:/bin/sh\n"
                             "carol:1002:/usr/sbin/nologin\n";

int main(int argc, char **argv) {
    if (argc > 1 && !strcmp(argv[1], "--print")) { fputs(XFER_MOUNT_SH, stdout); return 0; }
    const char *tmp = getenv("TMPDIR");
    snprintf(T, sizeof T, "%s/xferguest-XXXXXX", tmp && *tmp ? tmp : "/tmp");
    if (!mkdtemp(T)) { perror("mkdtemp"); return 2; }

    /* a new guest: one mount per person, in /media/<name>, and their links */
    guest(PEOPLE);
    int r = run(NULL);
    CHECK(r == 0 && !strcmp(out, "mounted 1000:1000 1001:1001"), "new guest: exit %d, said '%s' (alice and bob; carol has no shell)", r, out);
    {
        /* the owner the window offers (vmvfsargs.h vfs_owner_suggest): bob, the one person whose uid isn't 1000 */
        int su = 0, sg = 0;
        CHECK(vfs_owner_suggest(out, 0, &su, &sg) == 1 && su == 1001 && sg == 1001, "new guest: bob (1001) offered as the owner");
        CHECK(vfs_owner_suggest(out, 1001, &su, &sg) == 0, "new guest: nothing offered once bob is the owner");
    }
    CHECK(mounted("media/alice/LordOS") && mounted("media/bob/LordOS"), "new guest: each person's mount");
    CHECK(nmounts() == 2, "new guest: only the people's mounts (%d)", nmounts());
    CHECK(!exists("media/carol") && !exists("media/svc") && !exists("media/root"), "new guest: no folder for root, services, nologin");
    CHECK(link_to("home/alice/LordOS", "media/alice/LordOS") && link_to("home/bob/LordOS", "media/bob/LordOS"), "new guest: ~/LordOS links");
    CHECK(!sh("grep -q 'setfacl -m u:alice:rx %s/g/media/alice$' '%s/g/log'", T, T), "new guest: the person may enter /media/<name>");
    CHECK(!exists("mnt/LordOS"), "new guest: nothing at the old place");

    /* again (each connection of the agent): nothing more mounted, links kept */
    r = run(NULL);
    CHECK(r == 0 && said_mounted() && nmounts() == 2, "again: exit %d, said '%s', %d mounts", r, out, nmounts());
    CHECK(link_to("home/alice/LordOS", "media/alice/LordOS"), "again: the link kept");

    /* an older guest: /mnt/LordOS mounted, alice's link to it, bob's own folder called LordOS */
    guest(PEOPLE);
    sh("mkdir -p '%s/g/mnt/LordOS' && echo '%s/g/mnt/LordOS virtiofs nosuid,nodev' >>'%s/g/mounts'", T, T, T);
    sh("ln -s '%s/g/mnt/LordOS' '%s/g/home/alice/LordOS' && mkdir '%s/g/home/bob/LordOS' && touch '%s/g/home/bob/LordOS/mine'", T, T, T, T);
    r = run(NULL);
    CHECK(r == 0 && said_mounted(), "older guest: exit %d, said '%s'", r, out);
    CHECK(!mounted("mnt/LordOS") && !exists("mnt/LordOS"), "older guest: the old mount gone");
    CHECK(mounted("media/alice/LordOS") && mounted("media/bob/LordOS") && nmounts() == 2, "older guest: the new mounts");
    CHECK(link_to("home/alice/LordOS", "media/alice/LordOS"), "older guest: the old link moved");
    CHECK(is_dir("home/bob/LordOS") && exists("home/bob/LordOS/mine"), "older guest: a person's own folder untouched");

    /* /media/<name> a link, or not root's, or LordOS there something else: never mounted through */
    guest("alice:1000:/bin/bash\neve:1003:/bin/bash\ndan:1004:/bin/bash\nfrank:1005:/bin/bash\n");
    sh("mkdir -p '%s/g/etc' && ln -s '%s/g/etc' '%s/g/media/eve'", T, T, T);
    sh("mkdir -p '%s/g/media/dan'", T);
    sh("mkdir -p '%s/g/media/frank/LordOS' && echo '%s/g/media/frank' >>'%s/g/rootowned' && echo '%s/g/media/frank/LordOS ext4 rw' >>'%s/g/mounts'", T, T, T, T, T);
    r = run(NULL);
    CHECK(r == 0 && said_mounted() && mounted("media/alice/LordOS"), "taken places: alice still mounted (exit %d)", r);
    CHECK(!exists("etc/LordOS") && !mounted("etc/LordOS"), "taken places: never through a link");
    CHECK(!exists("media/dan/LordOS"), "taken places: never in a folder that isn't root's");
    CHECK(!mounted("media/frank/LordOS") && nmounts() == 2, "taken places: a disk called LordOS left alone (%d)", nmounts());
    CHECK(!exists("home/eve/LordOS") && !exists("home/dan/LordOS") && !exists("home/frank/LordOS"), "taken places: no link to them");

    /* the person may have swapped things in /media/<name> (#292 review): LordOS a link to elsewhere in a folder of root's,
     * LordOS a non-empty folder, a folder of root's others could write (fixed, then used), one with a write ACL */
    guest("gina:1006:/bin/bash\nhank:1007:/bin/bash\nivy:1008:/bin/bash\njoe:1009:/bin/bash\n");
    sh("mkdir -p '%s/g/etc' '%s/g/media/gina' '%s/g/media/hank/LordOS' '%s/g/media/ivy' '%s/g/media/joe' && ln -s '%s/g/etc' '%s/g/media/gina/LordOS' && touch '%s/g/media/hank/LordOS/x'",
       T, T, T, T, T, T, T, T);
    sh("chmod 0777 '%s/g/media/ivy' && for u in gina hank ivy joe; do echo '%s/g/media/'$u >>'%s/g/rootowned'; done && echo '%s/g/media/hank/LordOS' >>'%s/g/rootowned'", T, T, T, T, T);
    sh("echo '%s/g/media/joe' >>'%s/g/aclw'", T, T);
    r = run(NULL);
    CHECK(r == 0 && said_mounted(), "swapped places: exit %d, said '%s'", r, out);
    CHECK(!mounted("media/gina/LordOS") && !mounted("etc") && nmounts() == 1, "swapped places: never through a LordOS link (%d)", nmounts());
    CHECK(!mounted("media/hank/LordOS") && exists("media/hank/LordOS/x"), "swapped places: a LordOS with things in it left alone");
    {
        char p[PATH_MAX]; struct stat st;
        snprintf(p, sizeof p, "%s/g/media/ivy", T);
        CHECK(mounted("media/ivy/LordOS") && !stat(p, &st) && !(st.st_mode & 022), "swapped places: group and other write taken away, then mounted");
    }
    CHECK(!mounted("media/joe/LordOS") && !exists("media/joe/LordOS"), "swapped places: a folder a named ACL entry may write refused");

    /* a guest with no person: root's own /mnt/LordOS, as before */
    guest("root:0:/bin/bash\n");
    r = run(NULL);
    CHECK(r == 0 && said_mounted() && mounted("mnt/LordOS") && nmounts() == 1, "no person: exit %d, said '%s'", r, out);
    r = run(NULL);
    CHECK(r == 0 && nmounts() == 1, "no person, again: exit %d, %d mounts", r, nmounts());

    /* no person and the old place a link: refused */
    guest("root:0:/bin/bash\n");
    sh("ln -s /etc '%s/g/mnt/LordOS'", T);
    r = run(NULL);
    CHECK(r == 3 && nmounts() == 0, "old place a link: exit %d, %d mounts", r, nmounts());

    /* virtiofs can't be mounted at all */
    guest(PEOPLE);
    r = run("MOUNT_FAIL=1");
    CHECK(r == 4 && strcmp(out, "mounted"), "no mount: exit %d, said '%s'", r, out);
    CHECK(!exists("home/alice/LordOS"), "no mount: no link to an empty folder");

    sh("rm -rf '%s'", T);
    printf("xferguest-test: %d checks, %d failed\n", runs, fails);
    return fails ? 1 : 0;
}
