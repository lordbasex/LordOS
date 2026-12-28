/* vfsrescue.h — before rclone mounts with a cache, what it would lose there goes to the person's own folder (docs/CLOUD.md
 * 7.2). When rclone starts it deletes every cached file whose record (vfsMeta) is missing or doesn't read, even a change
 * that never went up; and after a power cut it sends copies that lost their content. Only libc and sec/json.h's parser: Cloud and Connect to Server both use it. */
#ifndef LORD_CLOUD_VFSRESCUE_H
#define LORD_CLOUD_VFSRESCUE_H

#include <stddef.h>

#define VFS_NAMES 3
typedef struct {
    int files;              /* moved */
    int empty;              /* of those, without their content after an unclean end ("(empty)" in the name): not sent, the server keeps its version */
    int partial;            /* of those, with holes: not all of it had come down ("(incomplete)" in the name) */
    int crypt;              /* of those, from an encrypted folder: readable where they are now */
    int failed;             /* couldn't be moved: still in the cache, so rclone must not be started on it */
    long long bytes;        /* what the moved ones take on the disk */
    char names[VFS_NAMES][256];     /* the first ones, for the notice */
} VfsRescue;

/* cache: the folder with vfs/ and vfsMeta/; name: the remote's folder in both; dest: where they go, made only if needed.
 * No rclone may be using that cache. Never overwrites, uploads or deletes a file. 0, or -1 when failed > 0. */
#define VFS_WAITING 1       /* also every file that waits to go up: a cache that is never mounted again */
#define VFS_UNCLEAN 2       /* rclone's last run on this cache didn't end by itself: after a power cut a record can be good and its
                             * copy empty, short or all zeros, and rclone would send that over the server's. Those are moved too;
                             * a copy with nothing in it that had already gone up only loses its record, so it comes down again */
int  vfs_rescue(const char *cache, const char *name, const char *dest, int flags, VfsRescue *r);

/* "<cache>/ended/<name>" says rclone ended by itself and what waits is on the disk. Before a mount: vfs_unclean() (no mark: 1),
 * the rescue, vfs_begin() (the mark goes: 0). After rclone ended: vfs_ended(), which gives up without a mark after 3 s. */
int  vfs_unclean(const char *cache, const char *name);
int  vfs_begin(const char *cache, const char *name);
void vfs_ended(const char *cache, const char *name);

/* "<home>/Recovered Files/<from>/2026-12-26 23.04.05": 0. crypt: "Recovered Files/Encrypted folders/<from>/…", as what an encrypted
 * folder hides from its service is readable there */
#define VFS_CRYPT_FOLDER "Encrypted folders"      /* i18n-ok: a folder's name */
int  vfs_rescue_dest(const char *home, const char *from, int crypt, char *out, size_t cap);

extern void (*vfs_rescue_told)(void);     /* called after a note, so Cloud's thread pushes the state */
/* what was moved since the session started, for the notice (lord.cloud's state, "recovered") */
void vfs_rescue_note(const char *home, const VfsRescue *r);
int  vfs_rescue_noted(VfsRescue *sum, char *folder, size_t cap, long long *at_ms);   /* 0: nothing */

#endif
