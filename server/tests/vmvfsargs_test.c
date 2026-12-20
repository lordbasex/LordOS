/* vmvfsargs-test: a shared folder's virtiofsd command line (src/vm/vmvfsargs.h; GitHub #498; AGENTS.md, "2026-12-20,
 * virtiofsd uid/gid squash"): the exact arguments and their order, read-only or writable, with and without the guest
 * ids squashed to ours, and the --help check that decides it. Under ASan and UBSan */
#include "vm/vmvfsargs.h"
#include <stdio.h>
#include <stdlib.h>

static int checks, failed;
#define CHECK(x) do { checks++; if (!(x)) { failed++; fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); } } while (0)

static int same(char *const *got, const char *const *want) {
    int i = 0;
    for (; want[i]; i++) if (!got[i] || strcmp(got[i], want[i])) { fprintf(stderr, "argument %d: %s, wanted %s\n", i, got[i] ? got[i] : "(null)", want[i]); return 0; }
    return got[i] == NULL;
}

#define BASE "/usr/libexec/virtiofsd", "--fd=3", "--shared-dir=/proc/self/fd/4", "--sandbox=namespace", "--seccomp=kill", \
             "--cache=auto", "--migration-mode=find-paths", "--migration-on-error=guest-error", "--log-level=warn"

int main(void) {
    struct vfs_argv a;
    /* before #498, and still with a virtiofsd that has no --translate-uid: unchanged */
    const char *ro_old[] = { BASE, "--readonly", NULL };
    CHECK(vfs_argv_build(&a, "/usr/libexec/virtiofsd", 0, 0, 1000, 1000) == 10 && same(a.v, ro_old));
    const char *rw_old[] = { BASE, NULL };
    CHECK(vfs_argv_build(&a, "/usr/libexec/virtiofsd", 1, 0, 1000, 1000) == 9 && same(a.v, rw_old));
    /* squashed: exactly the two approved flags, after everything else */
    const char *rw_sq[] = { BASE, "--translate-uid", "squash-guest:0:1000:4294967295", "--translate-gid", "squash-guest:0:1000:4294967295", NULL };
    CHECK(vfs_argv_build(&a, "/usr/libexec/virtiofsd", 1, 1, 1000, 1000) == 13 && same(a.v, rw_sq));
    const char *ro_sq[] = { BASE, "--readonly", "--translate-uid", "squash-guest:0:1001:4294967295", "--translate-gid", "squash-guest:0:100:4294967295", NULL };
    CHECK(vfs_argv_build(&a, "/usr/libexec/virtiofsd", 0, 1, 1001, 100) == 14 && same(a.v, ro_sq));
    /* the largest ids still print whole */
    vfs_argv_build(&a, "/x", 1, 1, 4294967294u, 4294967294u);
    CHECK(!strcmp(a.v[10], "squash-guest:0:4294967294:4294967295") && !strcmp(a.v[12], "squash-guest:0:4294967294:4294967295"));
    CHECK(a.v[13] == NULL && !strcmp(a.v[0], "/x"));
    /* a builder reused for a non-squashed share leaves no translation behind */
    vfs_argv_build(&a, "/x", 1, 0, 1000, 1000);
    CHECK(a.v[9] == NULL && !a.uid[0] && !a.gid[0]);
    for (int i = 0; i < VFS_ARGV_MAX; i++) if (!a.v[i]) { CHECK(i < VFS_ARGV_MAX); break; }

    /* --help: both options named as options */
    const char h13[] = "      --translate-uid <TRANSLATE_UID>\n          Describe how...\n      --translate-gid <TRANSLATE_GID>\n          Same as\n";
    CHECK(vfs_help_has_translate(h13, sizeof h13 - 1));
    const char eq[] = "--translate-uid=X --translate-gid=Y";
    CHECK(vfs_help_has_translate(eq, sizeof eq - 1));
    const char end[] = "--translate-gid\n--translate-uid";
    CHECK(vfs_help_has_translate(end, sizeof end - 1));
    const char one[] = "      --translate-uid <TRANSLATE_UID>\n";
    CHECK(!vfs_help_has_translate(one, sizeof one - 1));
    /* only mentioned in another option's text (quoted), or a longer name: not the option */
    const char quoted[] = "As opposed to '--translate-uid', this ... As opposed to '--translate-gid',\n";
    CHECK(!vfs_help_has_translate(quoted, sizeof quoted - 1));
    const char longer[] = "--translate-uids x --translate-gidx y";
    CHECK(!vfs_help_has_translate(longer, sizeof longer - 1));
    CHECK(!vfs_help_has_translate("", 0));
    CHECK(!vfs_help_has_translate(NULL, 0));
    /* cut short: n bounds the search, the NUL isn't needed */
    CHECK(!vfs_help_has_translate(h13, 40));

    printf("vmvfsargs-test: %d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
