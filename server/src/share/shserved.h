/* shserved.h — is a folder open to other computers right now? For what LordOS trusts and the person may keep where they like:
 * the Passwords vault (vault/vplace.h), the Terminal's configuration (termconf.c), the Backups folder (backup/engine.h) and a
 * database's certificate authority (sql/sqlc.c). None is put, or read, where a visitor may write.
 * The list of shares is root's. What is being served is mounted under /run/lordos-fileshare/s, and every process can read
 * in /proc/self/mountinfo which folder each of those mounts is. With sharing off or paused nothing is mounted: then the
 * vault may go there, and that folder is left out the next time sharing starts (share/shfolder.c), as with the Terminal's file
 * and the Backups folder. libc only, any thread. */
#ifndef LORD_SHARE_SHSERVED_H
#define LORD_SHARE_SHSERVED_H

int sh_dir_served(const char *dir);                             /* dir, as realpath gives it, is one of them or is in one. 1 also when it can't be told */
int sh_file_served(const char *file);                           /* the folder a file is in, or would be */
int sh_served_in(const char *mountinfo, const char *dir);       /* the same, from that file's text */
extern const char *sh_mountinfo;                                /* "/proc/self/mountinfo"; the tests have their own */

#endif
