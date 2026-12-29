/* runsrc.h — a job's folders of other disks, from the settings (jobs.h) to the disks (place.h) and the engine, and back: what a run
 * reads, what is told of each one afterwards, where a restore puts it, and a destination on a disk that the system opens
 * (docs/BACKUP-JOBS.md 17, J1 and J2). backup.c asks here instead of knowing it.
 *
 * No thread, no JavaScript, nothing static. The functions that say "copies the settings" don't touch a disk, and are for whoever holds
 * backup.c's mutex; those that say "waits for disks" are for a thread of its own, without it.
 * Nothing here writes a name or a path in a log: `error` is a code. */
#ifndef LORD_BACKUP_RUNSRC_H
#define LORD_BACKUP_RUNSRC_H

#include "engine.h"
#include "jobs.h"
#include "place.h"
#include "../sec/json.h"

/* ---- a run ---- */

typedef struct BkuRun BkuRun;
/* what is told of a place: engine.h's BKS_* and BKY_*, or BKU_REFUSED with the code why */
enum { BKU_REFUSED = BKY_EMPTY + 1 };
typedef struct { int n, state, why; time_t copied; char error[160]; } BkuTold;

/* Copies the settings: the places that job j copies to its destination d. NULL without memory; with none, bku_count is 0 */
BkuRun *bku_take(const BkjJob *j, const BkjDest *d);
int     bku_count(const BkuRun *u);
/* does that destination copy only places, and nothing of the home? With none of them there, there is no backup to make: "nosource", and not a failure */
int     bku_alone(const BkuRun *u);
/* Waits for disks: opens and checks each one (bkp_open). How many can be read. They stay open until bku_free: a disk can't be ejected meanwhile */
int     bku_open(BkuRun *u);
/* the engine's input. u is to outlive r's run, and r->ud isn't used: bku_there finds it by r->srcs */
void    bku_give(const BkuRun *u, BkRun *r);
/* BkRun.src_there. Waits for disks: is it still the folder that was opened, with its disk there? */
int     bku_there(const BkuRun *u, int i);
void    bku_free(BkuRun *u);            /* closes them all */
/* what came of them, for the window: at most BK_PLACES. Those that this destination doesn't take aren't in it. How many */
int     bku_told(const BkuRun *u, const BkRun *r, BkuTold *out);
/* …when none was there and the engine wasn't called: what was known of each (was) goes on, with why it isn't copied now */
int     bku_away(const BkuRun *u, const BkuTold *was, int nwas, BkuTold *out);
/* did each one get copied? Only then is that backup the last complete one */
int     bku_whole(const BkuTold *v, int n);
/* the ones that the person said are right to be empty (BkjSource.empty) and have something again: how many of ns. It is asked again if they are emptied */
int     bku_filled(const BkuRun *u, const BkRun *r, int ns[BK_PLACES]);

/* A JSON array of them: for the status, and for the file that remembers them between sessions, which has numbers and codes and no name. The length, or -1: no room */
int     bku_text(const BkuTold *v, int n, char *out, size_t size);
int     bku_parse(const JVal *a, time_t now, BkuTold *out);
/* When was the last whole one, by what the backups themselves say (ids, oldest first)? For when nothing is remembered: a new home, another computer.
 * Waits for disks. 0: none is; -1: it can't be told (they are encrypted and closed). view: engine.h bk_places_said's, one for each id */
time_t  bku_last_whole(const char *at, char (*ids)[BK_ID_LEN], int n, const uint8_t *key, int closed);

/* ---- a destination ---- */

/* Waits for disks. A destination of the settings: `top` is a path of the folder the person chose and `at` one of its LordOS-Backups/<name>, both good while
 * the descriptors are open (bku_shut). One with a uuid is looked for by it, so an empty folder left where its disk was is never written; the rest are opened by
 * their path, as always. make: the two folders are made. 0; -1: top.fd is -1 when the disk isn't there or is refused (err: the code), and only
 * at.fd when its folder isn't there (errno as bk_open's: ENOENT, ELOOP) */
typedef struct { int top, fd; char path[PATH_MAX], at[BK_AT]; } BkuDest;
int     bku_dest(const BkjDest *d, const char *name, int make, BkuDest *out, char *err, size_t en);
void    bku_shut(BkuDest *d);

/* ---- a restore ---- */

typedef struct BkuTo BkuTo;
/* Copies the settings: the places of j that rels ask for (all of them for ""). NULL without memory */
BkuTo  *bku_to_take(const BkjJob *j, const char *const *rels, int nrels);
/* Waits for disks. into: a real path the person picked, where each goes with its own name; NULL: each to where these settings say it is, if its disk is there and
 * lord.fs may write in it (a disk opened from Files). What is in no `to` stays out, and the engine says backup.placeAway: where the backup says it was is never a place to write.
 * said: what the backup calls the places that the settings don't have, only used with into. in_home: is there something with that name among what else is restored? */
void    bku_to_open(BkuTo *t, const char *into, const BkSaid *said, int nsaid, int (*in_home)(void *ud, const char *name), void *ud);
void    bku_to_give(const BkuTo *t, BkRestore *r);
void    bku_to_free(BkuTo *t);

#endif
