/* rconnect_cache.h — where rclone keeps the files of a server opened with Connect to Server while they change (docs/FILES.md) */
#ifndef LORD_LAN_RCONNECT_CACHE_H
#define LORD_LAN_RCONNECT_CACHE_H

#include <stddef.h>

/* The cache of one server: "<home>/.cache/lordos/remote/<32 hex digits>", from its kind, host, port, user and path. 0 */
int  rconnect_cache_dir(const char *home, const char *kind, const char *host, int port, const char *user, const char *path, char *out, size_t cap);
/* Before the mount: makes that folder and saves what rclone would delete from it (cloud/vfsrescue.h), as "Recovered
 * Files/<from>". -1: something couldn't be saved, so don't mount. */
int  rconnect_cache_ready(const char *home, const char *dir, const char *from);
/* rclone ended by itself on that folder: the next time it needs no close look (vfs_ended) */
void rconnect_cache_ended(const char *dir);
/* From 0.8.7-beta to 0.8.10.4-beta every server shared ~/.cache/rclone's "r", so a change waiting for one could go up to another. That folder is
 * never mounted again: what waits there goes to the person, as nobody can tell for which server it was. Nothing else in it
 * is touched. Not while a server is open (it may be one from before the update). */
void rconnect_cache_old(const char *home, const char *mounts);

#endif
