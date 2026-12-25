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

#endif
