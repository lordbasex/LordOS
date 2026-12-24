/* shserved.h — is a folder open to other computers right now? For the Passwords vault, which isn't put in one (vault/vplace.h).
 * The list of shares is root's. What is being served is mounted under /run/lordos-fileshare/s, and every process can read
 * in /proc/self/mountinfo which folder each of those mounts is. With sharing off or paused nothing is mounted: then the
 * vault may go there, and that folder is left out the next time sharing starts (share/shfolder.c). libc only, any thread. */
#ifndef LORD_SHARE_SHSERVED_H
#define LORD_SHARE_SHSERVED_H

int sh_dir_served(const char *dir);                             /* dir, as realpath gives it, is one of them or is in one. 1 also when it can't be told */
int sh_served_in(const char *mountinfo, const char *dir);       /* the same, from that file's text */

#endif
