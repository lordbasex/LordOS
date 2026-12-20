/* vmvfsargs.h: a shared folder's virtiofsd command line (docs/VIRTUALIZATION.md 6.7; AGENTS.md, "2026-12-20, virtiofsd
 * uid/gid squash"). Pure: lord-vm builds it in the parent, before the fork, and vmvfsargs-test checks it.
 *
 * Why the squash (GitHub #498): virtiofsd runs without root, so the user namespace its sandbox makes maps only this
 * account's uid and gid (uid_map "1000 1000 1"). A guest user of another uid that creates a file made virtiofsd
 * setresuid to an id that isn't mapped there: EINVAL, and the guest saw "cp: Invalid argument". With
 * --translate-uid squash-guest:0:<our uid>:4294967295 (and the same for gids) every guest id that creates or chowns a
 * file becomes ours, the only one virtiofsd can take. The other direction isn't translated: the host's files keep
 * showing our uid in the guest, so a guest user of another uid sees the files it made as someone else's (the guest
 * kernel checks permissions with default_permissions) and can delete and make them again but not rewrite them in place.
 *
 * Only virtiofsd versions that know the option get it (vfs_help_has_translate over its --help): an older one would end
 * on the unknown option while lord-vm still holds the listening socket, and the machine would start with a dead share.
 * Without it the command line is the one from before #498. */
#ifndef LORD_VMVFSARGS_H
#define LORD_VMVFSARGS_H

#include <stdio.h>
#include <string.h>
#include <sys/types.h>

#define VFS_ARGV_MAX 16

struct vfs_argv {
    char *v[VFS_ARGV_MAX];
    char uid[64], gid[64];
};

/* argv for one share: bin the program, the share's folder on fd 4 and the listening socket on fd 3 (spawn_virtiofsd);
 * writable 0 adds --readonly; squash 1 adds the two translations for uid/gid. a->v is NULL-terminated and points into a
 * and into static strings, so a must outlive the exec. Returns the number of arguments */
static inline int vfs_argv_build(struct vfs_argv *a, const char *bin, int writable, int squash, uid_t uid, gid_t gid) {
    int n = 0;
    memset(a, 0, sizeof *a);
    a->v[n++] = (char *)bin;
    a->v[n++] = (char *)"--fd=3";
    a->v[n++] = (char *)"--shared-dir=/proc/self/fd/4";
    a->v[n++] = (char *)"--sandbox=namespace";
    a->v[n++] = (char *)"--seccomp=kill";
    a->v[n++] = (char *)"--cache=auto";
    /* find-paths: a suspended machine's open files are found again by their paths when it resumes (6.1) */
    a->v[n++] = (char *)"--migration-mode=find-paths";
    a->v[n++] = (char *)"--migration-on-error=guest-error";
    a->v[n++] = (char *)"--log-level=warn";
    if (!writable) a->v[n++] = (char *)"--readonly";
    if (squash) {
        snprintf(a->uid, sizeof a->uid, "squash-guest:0:%u:4294967295", (unsigned)uid);
        snprintf(a->gid, sizeof a->gid, "squash-guest:0:%u:4294967295", (unsigned)gid);
        a->v[n++] = (char *)"--translate-uid";
        a->v[n++] = a->uid;
        a->v[n++] = (char *)"--translate-gid";
        a->v[n++] = a->gid;
    }
    a->v[n] = NULL;
    return n;
}

/* whether virtiofsd's --help output (n bytes, not NUL-terminated) names both options as options */
static inline int vfs_help_has_translate(const char *help, size_t n) {
    static const char *const want[] = { "--translate-uid", "--translate-gid" };
    for (int k = 0; k < 2; k++) {
        size_t w = strlen(want[k]);
        int found = 0;
        for (size_t i = 0; !found && i + w <= n; i++)
            found = !memcmp(help + i, want[k], w) && (i + w == n || help[i + w] == ' ' || help[i + w] == '=' || help[i + w] == '\n' || help[i + w] == '\t' || help[i + w] == '<');
        if (!found) return 0;
    }
    return 1;
}

#endif
