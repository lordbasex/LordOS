/* vmvfsargs-test: a shared folder's virtiofsd command line (src/vm/vmvfsargs.h; GitHub #498; AGENTS.md, "2026-12-20,
 * virtiofsd uid/gid translation"): the exact arguments and their order, read-only or writable, with and without the
 * translations, the guest owner's checks (1 to 60000), the --help check that decides it, and the owner the window
 * offers from what the guest agent's script said. Under ASan and UBSan */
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
    CHECK(vfs_argv_build(&a, "/usr/libexec/virtiofsd", 0, 0, 1000, 1000, 1001, 1001) == 10 && same(a.v, ro_old));
    const char *rw_old[] = { BASE, NULL };
    CHECK(vfs_argv_build(&a, "/usr/libexec/virtiofsd", 1, 0, 1000, 1000, 0, 0) == 9 && same(a.v, rw_old));
    /* the owner is this account's uid and gid (the default 1000 on a host whose user is 1000): squash only */
    const char *rw_sq[] = { BASE, "--translate-uid", "squash-guest:0:1000:4294967295", "--translate-gid", "squash-guest:0:1000:4294967295", NULL };
    CHECK(vfs_argv_build(&a, "/usr/libexec/virtiofsd", 1, 1, 1000, 1000, 0, 0) == 13 && same(a.v, rw_sq));
    CHECK(vfs_argv_build(&a, "/usr/libexec/virtiofsd", 1, 1, 1000, 1000, 1000, 1000) == 13 && same(a.v, rw_sq));
    /* another owner: host:<H>:<G>:1 before each squash, exactly the approved form */
    const char *rw_map[] = { BASE, "--translate-uid", "host:1000:1001:1", "--translate-uid", "squash-guest:0:1000:4294967295",
                             "--translate-gid", "host:1000:1001:1", "--translate-gid", "squash-guest:0:1000:4294967295", NULL };
    CHECK(vfs_argv_build(&a, "/usr/libexec/virtiofsd", 1, 1, 1000, 1000, 1001, 1001) == 17 && same(a.v, rw_map));
    /* read-only, a host user that isn't 1000 (the default owner 1000 then differs), only the gid differing */
    const char *ro_map[] = { BASE, "--readonly", "--translate-uid", "host:1001:1000:1", "--translate-uid", "squash-guest:0:1001:4294967295",
                             "--translate-gid", "host:100:1000:1", "--translate-gid", "squash-guest:0:100:4294967295", NULL };
    CHECK(vfs_argv_build(&a, "/usr/libexec/virtiofsd", 0, 1, 1001, 100, 0, 0) == 18 && same(a.v, ro_map));
    const char *gid_only[] = { BASE, "--translate-uid", "squash-guest:0:1000:4294967295", "--translate-gid", "host:1000:2000:1",
                               "--translate-gid", "squash-guest:0:1000:4294967295", NULL };
    CHECK(vfs_argv_build(&a, "/x", 1, 1, 1000, 1000, 1000, 2000) == 15 && same(a.v + 1, gid_only + 1));
    /* an owner out of range is read as the default, never passed on: 0 (root), 65534 (nobody), 60001, 2^32-1, negative */
    long long badids[] = { 0, -1, 60001, 65534, 4294967295LL, 4294967296LL, -4294967295LL };
    for (size_t i = 0; i < sizeof badids / sizeof badids[0]; i++) {
        CHECK(!vfs_owner_ok(badids[i]));
        CHECK(vfs_argv_build(&a, "/usr/libexec/virtiofsd", 1, 1, 1000, 1000, badids[i], badids[i]) == 13 && same(a.v, rw_sq));
    }
    CHECK(vfs_owner_ok(1) && vfs_owner_ok(1000) && vfs_owner_ok(60000));
    /* nothing on the host side but our own ids: whatever the owner, every host field is H or HG */
    for (long long g = 1; g <= 60000; g += 997) {
        int k = vfs_argv_build(&a, "/x", 1, 1, 1234, 4321, g, g);
        for (int i = 9; i < k; i += 2) {
            unsigned x = 0, y = 0, z = 0;
            if (sscanf(a.v[i + 1], "host:%u:%u:%u", &x, &y, &z) == 3) CHECK((x == 1234 || x == 4321) && y == (unsigned)g && z == 1);
            else CHECK(sscanf(a.v[i + 1], "squash-guest:0:%u:4294967295", &x) == 1 && (x == 1234 || x == 4321));
        }
    }
    /* the largest ids still print whole */
    vfs_argv_build(&a, "/x", 1, 1, 4294967294u, 4294967294u, 60000, 60000);
    CHECK(!strcmp(a.v[10], "host:4294967294:60000:1") && !strcmp(a.v[12], "squash-guest:0:4294967294:4294967295"));
    CHECK(a.v[17] == NULL && !strcmp(a.v[0], "/x"));
    /* a builder reused for a non-squashed share leaves no translation behind */
    vfs_argv_build(&a, "/x", 1, 0, 1000, 1000, 1001, 1001);
    CHECK(a.v[9] == NULL && !a.uid[0] && !a.gid[0] && !a.huid[0] && !a.hgid[0]);
    CHECK(VFS_ARGV_MAX > 18);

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

    /* the owner the window offers (what the agent's transfer script said, xferguest.h) */
    int u = 0, g = 0;
    CHECK(vfs_owner_suggest("mounted 1001:1001", 0, &u, &g) == 1 && u == 1001 && g == 1001);
    u = g = 0;
    CHECK(vfs_owner_suggest("mounted 1000:1000 1001:1005", 0, &u, &g) == 1 && u == 1001 && g == 1005);
    CHECK(vfs_owner_suggest("mounted 1000:1000 1001:1001", 1001, &u, &g) == 0);        /* already the owner */
    CHECK(vfs_owner_suggest("mounted 1000:1000", 0, &u, &g) == 0);                     /* only 1000 */
    CHECK(vfs_owner_suggest("mounted 1000:1000", 1001, &u, &g) == 0);                  /* 1000 back: never offered */
    CHECK(vfs_owner_suggest("mounted 1001:1001 1002:1002", 0, &u, &g) == 0);           /* two: no guess */
    CHECK(vfs_owner_suggest("mounted", 0, &u, &g) == 0);
    CHECK(vfs_owner_suggest("", 0, &u, &g) == 0 && vfs_owner_suggest(NULL, 0, &u, &g) == 0);
    CHECK(vfs_owner_suggest("nowinfsp", 0, &u, &g) == 0 && vfs_owner_suggest("mountedx 1001:1001", 0, &u, &g) == 0);
    CHECK(vfs_owner_suggest("mounted 0:0 1001:1001", 0, &u, &g) == 0);                 /* root isn't a person: refused */
    CHECK(vfs_owner_suggest("mounted 65534:65534", 0, &u, &g) == 0);
    CHECK(vfs_owner_suggest("mounted 1001:65534", 0, &u, &g) == 0);
    CHECK(vfs_owner_suggest("mounted 4294967295:1", 0, &u, &g) == 0);
    CHECK(vfs_owner_suggest("mounted 1001:1001 ", 0, &u, &g) == 0);                   /* a trailing space */
    CHECK(vfs_owner_suggest("mounted  1001:1001", 0, &u, &g) == 0);
    CHECK(vfs_owner_suggest("mounted 1001:", 0, &u, &g) == 0 && vfs_owner_suggest("mounted :1001", 0, &u, &g) == 0);
    CHECK(vfs_owner_suggest("mounted 1001:1001x", 0, &u, &g) == 0 && vfs_owner_suggest("mounted -1001:1001", 0, &u, &g) == 0);
    CHECK(vfs_owner_suggest("mounted 0001001:1001", 0, &u, &g) == 0);                  /* more than 6 digits */
    char many[256] = "mounted";
    for (int i = 0; i < 13; i++) { char w[16]; snprintf(w, sizeof w, " %d:%d", i == 0 ? 1001 : 1000, 1000); strcat(many, w); }
    CHECK(vfs_owner_suggest(many, 0, &u, &g) == 0);                                    /* more than 12 people */
    many[strlen(many) - 10] = 0;                                                       /* 12 */
    u = 0;
    CHECK(vfs_owner_suggest(many, 0, &u, &g) == 1 && u == 1001);

    printf("vmvfsargs-test: %d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
