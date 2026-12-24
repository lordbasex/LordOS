/* shserved.h — is a folder open to other computers right now? For what LordOS trusts and the person may keep where they like:
 * the Passwords vault (vault/vplace.h), the Terminal's configuration (termconf.c), the Backups folder (backup/engine.h) and a
 * database's certificate authority (sql/sqlc.c). None is put, or read, where a visitor may write.
 * The list of shares is root's. What is being served is mounted under /run/lordos-fileshare/s, and every process can read
 * in /proc/self/mountinfo which folder each of those mounts is. With sharing off or paused nothing is mounted: then the
 * vault may go there, and that folder is left out the next time sharing starts (share/shfolder.c), as with the Terminal's file
 * and the Backups folder. libc only, any thread. */
#ifndef LORD_SHARE_SHSERVED_H
#define LORD_SHARE_SHSERVED_H

/* 1 also when it can't be told */
int sh_dir_served(const char *dir);                             /* dir, as realpath gives it, is one of them or is in one */
int sh_file_served(const char *path);                           /* any folder this path goes through is, its links followed one by one */
int sh_fd_served(int fd);                                       /* what this descriptor is, or the folder it is in */
int sh_tree_served(const char *dir, int links);                 /* sh_file_served, or it holds one; links: those directly in it are followed too */
/* The same questions of a text like that file's. Root asks them before it shares a folder, with sh_if_shared's: what the file
 * would say with that folder shared and no other (malloc; NULL: it can't be told, and then every answer is 1). So both sides
 * have one answer, and it goes by where things are on their disk and not by the names that lead there */
char *sh_if_shared(const char *real);
int sh_path_in(const char *mountinfo, const char *path);
int sh_tree_in(const char *mountinfo, const char *dir, int links);
int sh_served_in(const char *mountinfo, const char *dir);       /* sh_dir_served's */
int sh_served_below(const char *mountinfo, const char *dir);    /* one of them is dir or is in it, on any disk mounted there */
extern const char *sh_mountinfo;                                /* "/proc/self/mountinfo"; the tests have their own */

#endif
