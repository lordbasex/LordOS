/* safewait.h — the disk below an open safe is about to fill: the person is told, and the safe waits (disk/safe_room.c, root, freezes and
 * thaws it; docs/ENCRYPTED-DISKS.md 17.4). Main thread, but for safewait_is. */
#ifndef LORD_SAFE_SAFEWAIT_H
#define LORD_SAFE_SAFEWAIT_H

#include "safelist.h"

/* what: "low" (under 2 GB, once), "waiting" (programs that write in it wait), "goes" (there is room again) */
void   safewait_start(void (*tell)(const char *what, const SafeOpen *s, double left));
void   safewait_tick(double now_ms, int closing);       /* closing: one is being closed; none is asked to wait meanwhile */
double safewait_timeout(double now_ms);         /* ms until the next look, or -1 without an open safe */
void   safewait_look(void);                     /* one opened or closed: look now */
int    safewait_reply(int id, const char *kind, const char *text);      /* 1: it was one of ours */

/* All of them go on, and none stops for a while: the computer is going to sleep (a program that waits for a frozen file system can't be
 * put to sleep, and then the computer doesn't) or, with end, the session ends (a program that waits can't be ended either) */
void   safewait_let_go(int end);
int    safewait_busy(void);                     /* how many haven't been let go yet */

/* real is in a safe that waits, or is about to: lord-server doesn't write there (its own thread would wait with it, and nobody could
 * make room). Any thread */
int    safewait_is(const char *real);

/* the disk that file is on: how much is left, and under how much a safe on it waits. Any thread */
extern int (*safewait_room)(const char *file, uint64_t *left, uint64_t *limit);

#endif
