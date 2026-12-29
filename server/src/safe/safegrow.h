/* safegrow.h — a safe whose file is only as long as it needs (docs/ENCRYPTED-DISKS.md section 18): lord-server's side. It looks at how much room is left
 * inside, makes the file longer as the person whose it is, and asks root to make the open safe as large as its file (disk/safe_grow.c safe-grow).
 *
 * A thread for each safe, because on a stick without holes making a file longer writes all of it. Root is asked from the main loop only. */
#ifndef LORD_SAFE_SAFEGROW_H
#define LORD_SAFE_SAFEGROW_H

#include "safelist.h"

/* main thread. wake: makes the main loop call tick (from any thread) */
void   safegrow_start(void (*wake)(void), void (*tell)(const char *what, const SafeOpen *s, double left));    /* tell: "growing" who writes in it waits, "grown" they go on, "broken" as safegrow_broken, once; "nolimit" as it opens on a stick,
                                                                                                     * when the kernel didn't take the limit on what waits to be written: a large copy may get ahead of it */
void   safegrow_look(void);                     /* one opened or closed (any thread) */
void   safegrow_tick(void);                     /* what the threads ask of root */
int    safegrow_reply(int id, const char *kind, const char *text);      /* 1: it was one of ours */

/* any thread but the main one: one has just opened. It ends when there is room ahead in it (its file was as short as it could be), or in 2 seconds: before that it isn't
 * said to be open, or a program that writes at once would find it full. And at once when *hurry is set (safegrow_hurry): the screen locks, the computer
 * sleeps or the session ends, and then it has to be closed, not waited for */
void   safegrow_opened(const SafeId *id, const int *hurry);
void   safegrow_hurry(int *hurry);              /* main thread: sets it, and wakes who waits */

/* any thread */
int    safegrow_waits(const char *real);        /* who writes there may have to wait now, while it grows: 1. lord-server's own thread stays away meanwhile (fsops.h) */
int    safegrow_broken(const char *real);       /* the disk that holds it turned read-only: the kernel found errors in it. It can't grow, and that isn't a lack of space */
double safegrow_more(const char *real);         /* what the safe that path is in can still grow by, in bytes for its files: added to what its disk says is there */
/* room for a file of n bytes is about to be needed there: waits until there is, or it can't be. A small one waits only for the first look at a safe
 * that was open before this session, two seconds and a half at most. Nothing outside a safe that grows */
void   safegrow_room(const char *real, uint64_t n, int (*stop)(const void *), const void *ud);      /* stop: 1 nobody wants it any more. NULL: never */
/* what goes in it is known, and it is asked for with room: no space ahead, so it ends as long as what it holds (safe.c do_shrink) */
void   safegrow_exact(const SafeId *id);
/* on a disk without holes (safedm.h), so its space below is really taken: 1; and *tight, whether little is left inside and it can still grow */
int    safegrow_solid(const SafeId *id, int *tight);

/* Closing, on the thread of the request. hold: nothing makes it longer from here on (go: it goes on, it didn't close). Its file is never made shorter: Make It Smaller is for that */
void   safegrow_hold(const SafeId *id);
void   safegrow_go(const SafeId *id);
int    safegrow_open_file(const SafeOpen *s);

/* how long a new one begins, in bytes of its data */
#define SAFEGROW_FIRST (128ull << 20)

/* pure, for the tests: how long the data should be, or len when it is fine. avail and files: what is left inside; want: bytes about to be written; rush: how much
 * goes in before it is noticed */
extern uint64_t safegrow_floor, safegrow_little;
uint64_t safegrow_target(uint64_t len, uint64_t max, uint64_t used, uint64_t avail, uint64_t files, uint64_t want, uint64_t rush, int kind, int exact);

#ifdef SAFE_TEST
extern int safegrow_fails, safegrow_fails_late, safegrow_slow;
extern int (*safegrow_inside)(const char *mount, uint64_t *used, uint64_t *avail, uint64_t *files);
extern int (*safegrow_holes)(const char *file);
extern int (*safegrow_limited)(unsigned maj, unsigned min);
#endif

#endif
