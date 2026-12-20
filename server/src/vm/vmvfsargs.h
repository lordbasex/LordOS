/* vmvfsargs.h: a shared folder's virtiofsd command line (docs/VIRTUALIZATION.md 6.7, "Who owns what the guest writes";
 * AGENTS.md, "2026-12-20, virtiofsd uid/gid translation"). Pure: lord-vm builds it in the parent, before the fork, and
 * machine.c checks machine.json's owner with vfs_owner_ok; vmvfsargs-test checks both.
 *
 * Why (GitHub #498): virtiofsd runs without root, so the user namespace its sandbox makes maps only this account's uid
 * and gid (uid_map "1000 1000 1"). A guest user of another uid that created a file made virtiofsd setresuid to an id
 * that isn't mapped there: EINVAL, and the guest saw "cp: Invalid argument". Two translations, approved by the
 * maintainer on 2026-12-20:
 *   --translate-uid squash-guest:0:<H>:4294967295   every guest uid that creates or chowns a file becomes ours (H, this
 *                                                   account's uid: the only one virtiofsd can take), and
 *   --translate-uid host:<H>:<G>:1                  our files show in the guest as the machine's owner G
 *                                                   (machine.json share_owner_uid, 1000 when not set),
 * and the same for gids. With both, G owns what it writes in the guest (rewrite in place, fill its folders, chmod);
 * another guest user can create and delete files but not rewrite them or fill a folder it made (they show as G's, and
 * the guest kernel checks permissions itself: default_permissions). host: is left out when G is H: nothing to show
 * differently. H and HG are always lord-vm's getuid()/getgid(); nothing here can name another id of this computer, and
 * virtiofsd's namespace has no other id anyway.
 *
 * Only virtiofsd versions that know the options get them (vfs_help_has_translate over its --help): an older one would
 * end on the unknown option while lord-vm still holds the listening socket, and the machine would start with a dead
 * share. Without them the command line is the one from before #498. */
#ifndef LORD_VMVFSARGS_H
#define LORD_VMVFSARGS_H

#include <stdio.h>
#include <string.h>
#include <sys/types.h>

#define VFS_ARGV_MAX 20
#define VFS_OWNER_DEFAULT 1000      /* the guest's first person on most systems */
#define VFS_OWNER_MAX 60000         /* a person's ids (0 is root, 65534 nobody, above is a system's or a container's) */

struct vfs_argv {
    char *v[VFS_ARGV_MAX];
    char uid[64], gid[64], huid[64], hgid[64];
};

/* a guest owner's uid or gid: 1 to VFS_OWNER_MAX */
static inline int vfs_owner_ok(long long id) { return id >= 1 && id <= VFS_OWNER_MAX; }

/* argv for one share: bin the program, the share's folder on fd 4 and the listening socket on fd 3 (spawn_virtiofsd);
 * writable 0 adds --readonly; squash 1 (this virtiofsd knows the options) adds the translations: uid/gid ours (H, HG),
 * guid/ggid the guest's owner (an id that isn't vfs_owner_ok is read as VFS_OWNER_DEFAULT). a->v is NULL-terminated and
 * points into a and into static strings, so a must outlive the exec. Returns the number of arguments */
static inline int vfs_argv_build(struct vfs_argv *a, const char *bin, int writable, int squash, uid_t uid, gid_t gid,
                                 long long guid, long long ggid) {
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
        if (!vfs_owner_ok(guid)) guid = VFS_OWNER_DEFAULT;
        if (!vfs_owner_ok(ggid)) ggid = VFS_OWNER_DEFAULT;
        if (guid != (long long)uid) {
            snprintf(a->huid, sizeof a->huid, "host:%u:%lld:1", (unsigned)uid, guid);
            a->v[n++] = (char *)"--translate-uid";
            a->v[n++] = a->huid;
        }
        snprintf(a->uid, sizeof a->uid, "squash-guest:0:%u:4294967295", (unsigned)uid);
        a->v[n++] = (char *)"--translate-uid";
        a->v[n++] = a->uid;
        if (ggid != (long long)gid) {
            snprintf(a->hgid, sizeof a->hgid, "host:%u:%lld:1", (unsigned)gid, ggid);
            a->v[n++] = (char *)"--translate-gid";
            a->v[n++] = a->hgid;
        }
        snprintf(a->gid, sizeof a->gid, "squash-guest:0:%u:4294967295", (unsigned)gid);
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

/* what the guest agent's transfer script said (xferguest.h): "mounted", then " UID:GID" for each of the guest's people.
 * 1 and that person's ids in u, g when exactly one person's uid isn't VFS_OWNER_DEFAULT and it isn't already the
 * owner (cur_uid, 0 read as the default): the window then offers it (VMN_OWNER, "Use It", applied at the next start).
 * 0 for anything else: no list, a word that isn't "UID:GID" with ids vfs_owner_ok, more than 12 people, none or
 * several such people. Only a suggestion the person confirms: the ids never reach anything on this computer but the
 * guest-side half of virtiofsd's translation */
static inline int vfs_owner_suggest(const char *said, int cur_uid, int *u, int *g) {
    if (!said || strncmp(said, "mounted", 7) || (said[7] && said[7] != ' ')) return 0;
    const char *p = said + 7;
    int n = 0, found = 0, fu = 0, fg = 0;
    while (*p) {
        if (*p != ' ') return 0;
        p++;
        long long a = 0, b = 0;
        int da = 0, db = 0;
        while (*p >= '0' && *p <= '9' && da < 6) { a = a * 10 + (*p - '0'); p++; da++; }
        if (!da || *p != ':') return 0;
        p++;
        while (*p >= '0' && *p <= '9' && db < 6) { b = b * 10 + (*p - '0'); p++; db++; }
        if (!db || (*p && *p != ' ') || !vfs_owner_ok(a) || !vfs_owner_ok(b)) return 0;
        if (++n > 12) return 0;
        if (a != VFS_OWNER_DEFAULT) { found++; fu = (int)a; fg = (int)b; }
    }
    if (found != 1 || fu == (vfs_owner_ok(cur_uid) ? cur_uid : VFS_OWNER_DEFAULT)) return 0;
    *u = fu; *g = fg;
    return 1;
}

#endif
