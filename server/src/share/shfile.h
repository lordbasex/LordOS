/* shfile.h — reading and writing folder sharing's root-owned files (docs/FOLDER-SHARING.md section 6). */
#ifndef LORD_SHARE_SHFILE_H
#define LORD_SHARE_SHFILE_H

#include <sys/types.h>
#include "shconf.h"

/* The whole file, 0-terminated (the caller frees it), only if it is a regular file of root's (or, in a test, of whoever
 * runs it) that nobody else can write, not reached by a link in its last step, and at most max bytes. NULL and errno
 * otherwise (ENOENT: not there). */
char *shfile_read(const char *path, size_t max, size_t *len);
/* 0: *l is the list (empty when there is no file); -1: the file is not one to trust or doesn't parse, and *l is empty */
int shfile_load(const char *path, ShList *l);
/* A temporary file beside it, fsync and rename: 0, or -1 with the old one untouched. gid (gid_t)-1: root's */
int shfile_write(const char *path, const char *text, size_t n, mode_t mode, gid_t gid);
/* the folder that holds path is on the disk: what was renamed or removed there stays so after a power cut */
void shfile_sync(const char *path);

#endif
