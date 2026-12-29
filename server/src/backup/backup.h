/* backup.h — the session's backups (see backup.c, engine.h and docs/SYSTEM.md).
 *
 * A lord-server thread, running as the user at the lowest priority (nice 19, "idle" I/O), takes
 * the scheduled snapshots and does restores. It notifies JS through an eventfd watched by the main
 * loop (backup_fd → backup_dispatch → __lordBackup(status)).
 *
 * Every call here is for lord-server's own thread and answers from memory, at once: none waits for a disk. What only the
 * disk knows is read by other threads and arrives with the event:
 *   status      destAvailable is null and "checking" true until the disk has answered
 *   list, ls    NULL (ls: with err empty) while they are being read; ask again when status "reads" changes
 *   configure   a new destination is taken as "choice".pending and checked meanwhile; then choice.ok, or choice.error */
#ifndef LORD_BACKUP_H
#define LORD_BACKUP_H

#include <stddef.h>

int   backup_start(const char *home, const char *user);   /* after dropping root; once */
int   backup_fd(void);                                    /* -1 if not running */
void  backup_dispatch(void (*fn)(const char *json));      /* something changed: fn(status JSON) */

/* Everything returns JSON text in new memory (free it) or NULL; err receives the reason. */
char *backup_status_json(void);
char *backup_config_json(void);
int   backup_configure(const char *json, char *err, size_t n);
int   backup_run_now(char *err, size_t n);
void  backup_pause(int on);
void  backup_cancel(void);
/* The destination of the last backup_configure: 1 being checked, 0 taken, -1 refused (err: why) */
int   backup_choice(char *err, size_t n);
void  backup_choice_drop(void);                           /* stops waiting for it: the destination stays as it was */
/* A new look at the destination, whose number backup_looked asks for (0: whether there has been any) */
long  backup_look(void);
int   backup_looked(long look);
char *backup_list_json(void);
char *backup_ls_json(const char *id, const char *rel, char *err, size_t n);
int   backup_restore(const char *id, const char *rel, int replace, const char *suffix, const char *to, char *err, size_t n);
/* Several files and folders of one backup at once (#231): the same checks per item, done one after the other in the
 * thread (bk_restore_list); status().restore says which one is going (index of count) and lists the ones that failed. */
#define BACKUP_RESTORE_MAX 64                             /* items in one restore (engine.h BK_RESTORE_MAX) */
int   backup_restore_list(const char *id, const char *const *rels, int nrels, int replace, const char *suffix, const char *to,
                          char *err, size_t n);
/* replace: 0 keeps both, 1 replaces, BACKUP_RECOVER: only the files of an encrypted backup that the real key doesn't open and the
 * empty one does, into a new folder of their own (engine.h bk_recover; status restore.folder); `to` must be empty. A restore
 * without it never writes them: status restore.emptyKey says how many there were */
#define BACKUP_RECOVER 2
int   backup_delete(const char *id, char *err, size_t n);
/* Encryption: unlock (or, with create, set up on a destination without backups) with the
 * passphrase; the result arrives in the status (unlock). The key stays only in memory; lock()
 * wipes it. */
int   backup_unlock(const char *pass, int create, char *err, size_t n);
void  backup_lock(void);
/* Real path of a snapshot (to open it in Files), or -1. */
int   backup_snapshot_path(const char *id, char *out, size_t n);

/* ---- Several jobs (docs/BACKUP-JOBS.md 16.5) ----
 *
 * What is above keeps its meaning, about the first job and its first destination: it is the lordos-backup command's. Below, the
 * same for lord.backup, about any of them. The answers are the same and as soon; err is empty when it isn't a failure (a list
 * that is being read).
 *
 * BkAt: which one. An id that doesn't exist is backup.noSuchJob, never the first one, and so is an `at` with neither a job nor all.
 *   at NULL           what lord.backup does without `at`: pause, cancel and lock, EVERYTHING; the others, the first job's
 *                     first destination
 *   { job, dest }     that destination of that job
 *   { job, NULL }     run_now, pause, cancel and lock: that whole job. The others: its first destination
 *   { all }           run_now, pause, cancel, lock and unlock without create: everything. The others: backup.noSuchJob
 * One that is still being checked (status choices) is there already: run_now is done when it is taken, and what only its disk
 * could answer is backup.busy or being read. */
typedef struct { const char *job, *dest; int all; } BkAt;

/* backup-jobs.json (16.2) with what is being checked in it, marked "pending". NULL while it isn't known */
char *backup_settings_json(void);
/* the same whole: what isn't in it goes, what has no id is new. New destinations and sources are checked after this answers (status
 * choices), because only the disk knows, and they are in the settings when they are taken. rev is the one of the settings it was made
 * from: with another, backup.changedMeanwhile */
int   backup_settings_set(const char *json, char *err, size_t n);
/* who: 0 the person, at this computer; 1 somebody who watches it from afar; 2 an AI agent. Only the person gives a job a folder of another disk, says that it is right for one
 * to be empty, or chooses a destination on a disk that the system opens (/mnt, /srv). backup_settings_set is the person's */
int   backup_settings_set_by(int who, const char *json, char *err, size_t n);

int   backup_run_now_at(const BkAt *at, char *err, size_t n);
int   backup_pause_at(const BkAt *at, int on, char *err, size_t n);
int   backup_cancel_at(const BkAt *at, char *err, size_t n);
int   backup_lock_at(const BkAt *at, char *err, size_t n);
long  backup_look_at(const BkAt *at, char *err, size_t n);      /* 0 with err: no such one */
int   backup_looked_at(const BkAt *at, long look);              /* 1 also when there is no such one: nothing to wait for */
char *backup_list_json_at(const BkAt *at, char *err, size_t n);
char *backup_ls_json_at(const BkAt *at, const char *id, const char *rel, char *err, size_t n);
int   backup_restore_list_at(const BkAt *at, const char *id, const char *const *rels, int nrels, int replace, const char *suffix,
                             const char *to, char *err, size_t n);
/* The same with what was on other disks (".lordos-places/<n>/…", and all of them with ""), each to where the settings of now say it is, if its disk is there and may be
 * written, or, with into (a folder; not NULL nor ""), there, by its name, with the rest. What can't go anywhere is in the status' restore.failed, backup.placeAway.
 * The two above never restore any of that: they are the command's */
int   backup_restore_places_at(const BkAt *at, const char *id, const char *const *rels, int nrels, int replace, const char *suffix,
                               const char *to, const char *into, char *err, size_t n);
int   backup_delete_at(const BkAt *at, const char *id, char *err, size_t n);
/* all: each locked one whose disk is there is tried with it; the status of each says whether it opened */
int   backup_unlock_at(const BkAt *at, const char *pass, int create, char *err, size_t n);
/* ---- Encrypted backups that open with a password, a security key, both or a recovery key (docs/BACKUP-KEYS.md; bkopen.h) ----
 * The status has the sets ("keySets"), and each destination which one it has ("keys"). What is typed comes from secret fields and is copied to
 * locked memory at once. Only the person at this computer asks these (js_backup.c). */
typedef struct {
    const char *what;                                     /* make, open, change, join */
    const char *change, *mode, *proof, *set, *key_name;   /* as bkopen.h BkoAsk */
    const char *job, *dest;                               /* whose disk: open and join */
    const char *path, *folder;                            /* or a folder that backup_keys_look found */
    int with_key, replaced;
    const char *way, *out, *seen;                         /* which security key is taken off, the ones that are left out, and the file that was looked at: as bkopen.h */
    int terminal;                                         /* open: from lordos-backup. Nothing is open until backup_keys_accept */
    const char *password, *pin, *proof_password, *proof_pin, *proof_recovery;
} BackupKeysAsk;
int   backup_keys_ask(const BackupKeysAsk *q, char *err, size_t n);     /* its number, or -1 */
int   backup_keys_look(const char *const *paths, int n, char *err, size_t en);  /* the backups on those disks: the answer is the status "look" */
int   backup_keys_noted(int id);
void  backup_keys_cancel(int id);
char *backup_keys_op(void);                               /* it may have a new recovery key: whoever frees it wipes it, and it goes nowhere else */
int   backup_keys_accept(int id);                         /* one from a terminal, at "confirm": they are open, and "fromTerminal" goes up with it, which tells the person. 0 */
void  backup_keys_told(unsigned n);                       /* the theme says that it told the person of the opening number n (js_backup_event). Without that they close in BKO_TOLD_S */
void  backup_away(void);                                  /* the screen locks, the user is switched or the computer sleeps: what opens them is wiped */

int   backup_snapshot_path_at(const BkAt *at, const char *id, char *out, size_t n, char *err, size_t en);    /* -1 with err empty: no such backup */

#endif
