/* safesup.h — lord-sessiond closes a person's safes once their session has ended (docs/ENCRYPTED-DISKS.md 17.3; AGENTS.md "2026-12-23,
 * Safes: five more steps", c and d). It links disk/safe_end.c, which only closes: nothing here can open a safe or see a key. */
#ifndef LORD_SAFESUP_H
#define LORD_SAFESUP_H

#include <sys/types.h>

/* The record of who has a session, for whether their safes are theirs to look after: root's own, with no socket and nothing the person can
 * answer, hold or delay. The process that waits for a lord-server (sess.c session_reaper) has a lock on <SD_SAFES_DIR>/session-<uid>, a
 * folder and a file of root's, from before that lord-server is started and until it has ended. It is that process's alone: it isn't
 * lord-server's nor of anything it starts, and it goes on through a restart of lord-sessiond. Without it there is no session here, whoever says so.
 *   session        takes it: fd or -1. That process must close no other descriptor of that file while it has it
 *   session_over   gives it up */
int  sd_safes_session(uid_t uid);
void sd_safes_session_over(int fd);
#ifndef SD_SAFES_DIR
#define SD_SAFES_DIR "/run/lordos"
#endif

/* In the process that waited for that lord-server (sess.c session_reaper): returns when the person has no open safe, or another session.
 *   signed_out 1   it ended by itself (a sign-out, a shut down): the ones with a file open are closed too, for certain
 *              0   it died: nobody signed out. First it waits a while for a new session, which takes them back; then a plain unmount,
 *                  again every few seconds while a program has a file open */
void sd_safes_ended(uid_t uid, const char *user, int signed_out);
/* In lord-sessiond's loop: the ones that nobody looks after. Open without a session for a minute (that process was killed too): closed,
 * plainly. Left frozen by a keeper that was killed (disk/safe_room.c): thawed. In a child, one at a time */
void sd_safes_tick(void);
int  sd_safes_reaped(pid_t pid);

typedef struct {
    int (*users)(unsigned *uids, int max);
    int (*running)(uid_t uid);
    int (*lock)(uid_t uid);                                     /* a session of that person can't start meanwhile: fd, or -1 */
    void (*unlock)(int fd);
    int (*end)(uid_t uid, const char *user, int certain);       /* how many stay */
    double (*now)(void);                                        /* seconds */
    void (*nap)(double s);
    void (*look)(void);                                         /* the child of the tick: thaws what was left frozen */
} SdSafesSys;
extern const SdSafesSys *sd_safes_sys;
int sd_safes_due(double now, unsigned *uids, int max);          /* the rule of the tick: whose are closed now */

#endif
