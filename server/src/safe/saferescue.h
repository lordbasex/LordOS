/* saferescue.h — the folders where the files of a damaged safe came out (safe.c do_rescue; docs/ENCRYPTED-DISKS.md 6.3). Nothing in them is encrypted, so each is written down from
 * before the first file is there until the person has been told and has said what to do with it: a sign-out or a power cut in the middle is told at the next sign-in.
 *
 * ~/.config/lordos/safes-rescued.json (fsprotect.h: only lord-server writes it), [{ path, name, dev, ino }]. A folder is only ever deleted when it is still that same one, by its
 * numbers, and by descriptor: no link in it is followed, nor one that took its place. Any thread. */
#ifndef LORD_SAFE_SAFERESCUE_H
#define LORD_SAFE_SAFERESCUE_H

#include <sys/stat.h>

int   saferescue_add(const char *path, const char *name, const struct stat *st);    /* 0 it is written down */
void  saferescue_forget(const char *path);
void  saferescue_tidy(void);                /* once, as a session starts: what a session that was cut off left is made plain too (saferescue_plain). It may take a while */
char *saferescue_json(void);                /* malloc: [{path, name}], those that are still there */
/* deletes it with all that is in it, if it is one of those and still the same folder. 0, or -errno; it is forgotten only once it is gone */
int   saferescue_delete(const char *path);
/* what came out in the folder d: files 0600 and folders 0700, in the person's own group (they were made in the group "disk"). How many files there are. Folders deeper than anybody
 * can open by their path are taken to the top, as "deep 1", "deep 2"… */
long  saferescue_plain(int d);
/* what is in the folder d (a descriptor), whatever its depth. 0 it is empty */
int   saferescue_empty(int d);

#ifdef SAFE_TEST
extern const char *saferescue_file;         /* instead of the one of the home */
extern int saferescue_no_rename;            /* a disk that doesn't know RENAME_NOREPLACE (1), or that refuses every rename (2) */
#endif

#endif
