/* safecopy.h — everything in one folder into another empty one, and then whether both are the same: "Make it smaller" copies what is in a safe into a new
 * one, and says it is ready only when every file was read back and compared (docs/ENCRYPTED-DISKS.md 18.7). Any thread; as the person, never as root.
 *
 * Copied and compared: folders, files (with their holes), links, hard links as such, named pipes; modes, times, and the marks and access lists programs put in them
 * (user.* and POSIX ACLs). Left out: what isn't the person's to keep: ext4's own lost+found, the folder of what is looked at inside an archive, and
 * sockets, which are nothing without the program that made them. Nothing on another disk mounted inside is entered: that is an error. */
#ifndef LORD_SAFE_SAFECOPY_H
#define LORD_SAFE_SAFECOPY_H

#include <stdint.h>

typedef struct {
    const int *stop;                    /* looked at between pieces: 1 ends it (SAFECOPY_STOPPED) */
    void (*step)(void *ud, uint64_t bytes);    /* so many more, each time */
    void *ud;
    uint64_t bytes;                     /* the contents of its files, counted once each */
    long items;
    char where[512];                    /* the first one that failed, from its top folder */
    int err;                            /* its errno */
} SafeCopy;

enum { SAFECOPY_OK = 0, SAFECOPY_READ = -1, SAFECOPY_WRITE = -2, SAFECOPY_DIFFERS = -3, SAFECOPY_STOPPED = -4, SAFECOPY_KIND = -5 /* something that can't be copied */ };

int safecopy_count(const char *from, SafeCopy *c);                    /* bytes and items, for how much room it takes */
int safecopy_all(const char *from, const char *to, SafeCopy *c);      /* on the disk when it returns */
int safecopy_same(const char *a, const char *b, SafeCopy *c);         /* b is read from its disk and not from memory */

/* the files under dir, which came out of a damaged safe: the person's, with plain permissions. How many there are */
long safecopy_plain(const char *dir);

#endif
