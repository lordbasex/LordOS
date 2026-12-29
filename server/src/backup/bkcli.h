/* bkcli.h — the `lordos-backup` command's session channel (cli/lordosbackup.c, backup/bkclisrv.c; docs/SYSTEM.md
 * "Backups from the terminal"; approved by the maintainer 2026-11-29; AGENTS.md "The lordos-backup command's session
 * channel"). Pure: lord-server, the command and tests/bkcli_test.c use it; no I/O here.
 *
 * The channel: $XDG_RUNTIME_DIR/lordos-backup.sock, an AF_UNIX stream socket of the person's own lord-server, 0600.
 * lord-server keeps a peer only when SO_PEERCRED says it runs as its own uid and the peer is not in a sandbox (a
 * Flatpak app, another root or another mount, pid or user namespace: wl/dndgate.h). One request per connection, one
 * line, then one answer, then lord-server closes it. The backups themselves are only ever done by lord-server's
 * backup thread (backup/backup.c): the command never runs a second engine on a destination.
 *
 * A request is one line: the verb, then its fields, each after one TAB (0x09), then '\n'. The verbs are a closed set:
 *
 *   status | config | list | now | stop | pause | resume | lock      no fields
 *   ls        ID REL                  REL "" = the snapshot's top
 *   delete    ID
 *   restore   ID REPLACE SUFFIX TO REL [REL ...]                    REPLACE "0" | "1"; TO "" = the home folder;
 *                                                                   1 to BKCLI_RELS RELs, "" (everything) only alone
 *   dest      PATH                    PATH "" = no destination
 *   interval  hourly | daily | weekly | manual
 *   exclude-add REL | exclude-remove REL                            REL not ""
 *   battery   on | off
 *   unlock    CREATE PASS             CREATE "0" | "1" (set up encryption on a destination without backups);
 *                                     PASS is the rest of the line: 1 to BKCLI_PASS_MAX bytes, TABs allowed
 *
 * With several jobs (docs/BACKUP-JOBS.md J9, 0.8.10.6; approved 2026-12-28): what is above is about the first job and its first destination, and
 *
 *   jobs                              the jobs and their destinations (backup.h backup_settings_json)
 *   now-all                           every one that makes backups
 *   in        JOB DEST VERB …         one of list, ls, now, stop, pause, resume, lock, delete, restore, unlock (CREATE "0") and open, about that
 *                                     destination: their ids, 8 of 0-9a-f, never a name. DEST "": the whole job (now, stop, pause, resume,
 *                                     lock), else its first one
 *   in JOB DEST open  PROOF SECRET    opens encrypted backups of the kind with keys (docs/BACKUP-KEYS.md) to look or restore. PROOF password or
 *                                     recovery; SECRET the rest of the line, what was typed on a terminal. With a security key they are opened
 *                                     in Backups' window, which says what the touch is for. The answer: { "id" }
 *   open-state ID                     how that goes: { "st", "left", "code" } (backup/bkopen.h). It is stopped when nobody asks for a while
 *   open-cancel ID
 *
 * There is no request that makes, changes or removes a job, a destination, a source or how a backup opens, and none that answers a recovery key.
 *
 * Every field is checked here as the JS API checks it: ID is a snapshot's name (YYYY-MM-DD-HHMMSS), REL a relative
 * path (bk_rel_valid's rules: no leading or trailing '/', no "", "." or ".." component, no control characters,
 * shorter than BKCLI_REL_MAX), SUFFIX 1..BKCLI_SUFFIX_MAX bytes without '/' or control characters, TO and PATH
 * absolute paths without control characters, shorter than BKCLI_PATH_MAX. No other field, verb or option ever; a
 * line that doesn't parse is answered BKCLI_USAGE and closed. lord-server checks the values again (backup.c: the
 * destination's rules, the restore target's) before it acts.
 *
 * The answer: "<code> <payload>\n". code is one digit (BKCLI_OK, BKCLI_FAILED, BKCLI_USAGE); the payload has no
 * newline: JSON for status, config, list and ls (as lord.backup's), an error code line (errcode.h) for a failure,
 * else empty. At most BKCLI_ANSWER_MAX bytes. */
#ifndef LORD_BACKUP_BKCLI_H
#define LORD_BACKUP_BKCLI_H

#include <stddef.h>

#define BKCLI_SOCK        "lordos-backup.sock"
#define BKCLI_RELS        64                    /* items in one restore (backup.h BACKUP_RESTORE_MAX) */
#define BKCLI_REL_MAX     2048                  /* bytes of a relative path, its NUL included (engine.c PATH_MAX / 2) */
#define BKCLI_PATH_MAX    4096                  /* an absolute path, its NUL included */
#define BKCLI_SUFFIX_MAX  79                    /* backup.c rjob.suffix */
#define BKCLI_PASS_MAX    255                   /* backup.c ujob.pass */
#define BKCLI_SECRET_MAX  1023                  /* a password of a key set, or a recovery key as it is typed */
#define BKCLI_AT_ID       9                     /* a job's or a destination's id, with its NUL (jobs.h BKJ_ID) */
#define BKCLI_EXCL_MAX    255                   /* an exclusion (backup.c parse_config) */
#define BKCLI_LINE_MAX    (BKCLI_RELS * BKCLI_REL_MAX + BKCLI_PATH_MAX + 256)   /* the longest request, newline included */
#define BKCLI_ANSWER_MAX  (48u << 20)           /* ls of 20000 entries with long names fits */
#define BKCLI_ID_LEN      18                    /* "2026-10-17-235959" + NUL (engine.h BK_ID_LEN) */

enum {
    BKCLI_STATUS = 1, BKCLI_CONFIG, BKCLI_LIST, BKCLI_NOW, BKCLI_STOP, BKCLI_PAUSE, BKCLI_RESUME, BKCLI_LOCK,
    BKCLI_LS, BKCLI_DELETE, BKCLI_RESTORE, BKCLI_DEST, BKCLI_INTERVAL, BKCLI_EXCL_ADD, BKCLI_EXCL_REMOVE,
    BKCLI_BATTERY, BKCLI_UNLOCK, BKCLI_JOBS, BKCLI_NOW_ALL, BKCLI_OPEN, BKCLI_OPEN_STATE, BKCLI_OPEN_CANCEL,
};

/* the answer's code, and the command's exit statuses */
enum {
    BKCLI_OK = 0,
    BKCLI_FAILED = 1,       /* refused or failed (the payload says why) */
    BKCLI_USAGE = 2,        /* wrong command line, or a request that doesn't parse */
    BKCLI_INTERRUPTED = 3,  /* the backup or restore was stopped before the end */
    BKCLI_LOCKED = 4,       /* the backups are encrypted and locked, or not open: `lordos-backup unlock` */
    BKCLI_NO_SESSION = 5,   /* it needs the person's LordOS session, and there's none */
};

typedef struct {
    int verb;
    char job[BKCLI_AT_ID], dest[BKCLI_AT_ID];      /* with `in`; "" without */
    char id[BKCLI_ID_LEN];
    int flag;                       /* restore: 1 replace, 2 recover (backup.h BACKUP_RECOVER, then path is empty); unlock: create; battery: on */
    char suffix[BKCLI_SUFFIX_MAX + 1];
    char path[BKCLI_PATH_MAX];      /* restore: to; dest: path; interval, open: its word */
    int nrels;
    const char *rels[BKCLI_RELS];   /* ls, restore, exclude-*: pointers into the parsed buffer (bkcli_req_parse's) */
    const char *pass;               /* unlock, and open's SECRET: into the parsed buffer */
    int op;                         /* open-state, open-cancel */
} BkCliReq;

/* the verb's wire name, or NULL */
const char *bkcli_verb_name(int verb);

/* 1: `its` control group is in the session of `mine` (lord-server's own: "…/lordos-session-<uid>/server"). What comes in by SSH isn't, nor are the person's
 * services outside of it. Not known: 0 */
int bkcli_same_session(const char *mine, const char *its);
/* 1: a verb that `in` can say where of */
int bkcli_verb_at(int verb);
int bkcli_at_valid(const char *id);

/* The parse works in place: buf (n bytes, the whole line with its '\n' and nothing after it) gets its TABs and the
 * newline replaced by NULs, and r's rels and pass point into it. 0 and *r, or -1 (buf may be changed). */
int bkcli_req_parse(char *buf, size_t n, BkCliReq *r);

/* The request line for r into out (n bytes); its length, or 0 when it wouldn't parse (each field checked). */
size_t bkcli_req_format(const BkCliReq *r, char *out, size_t n);

/* "<code> <payload>\n" into out (n bytes): newlines and other control characters of payload become spaces (JSON
 * whitespace; the JSON lord-server makes has no raw control characters inside strings). Its length, or 0 when it
 * doesn't fit. */
size_t bkcli_answer_format(int code, const char *payload, char *out, size_t n);
/* One answer (n bytes, its '\n' last, nothing after it) → 0, its code and a pointer to its payload (in buf, NUL
 * terminated: the newline is replaced), or -1. */
int bkcli_answer_parse(char *buf, size_t n, int *code, const char **payload);

/* the fields' rules, as the JS API and the engine check them */
int bkcli_id_valid(const char *id);           /* "YYYY-MM-DD-HHMMSS", a time there is (engine.c bk_id_valid) */
int bkcli_rel_valid(const char *rel);         /* engine.c bk_rel_valid, and shorter than BKCLI_REL_MAX */
int bkcli_abs_valid(const char *p);           /* "/…" without control characters, shorter than BKCLI_PATH_MAX */
int bkcli_suffix_valid(const char *s);

/* A host or user name as it is in the snapshots' folder, <dest>/LordOS-Backups/<host>-<user> (backup.c
 * backup_start): host keeps ASCII letters, digits and '-', user lowercase letters, digits, '_' and '-'; any other
 * byte is '_'. out (n bytes) is cut to fit. */
void bkcli_host_part(const char *host, char *out, size_t n);
void bkcli_user_part(const char *user, char *out, size_t n);

/* What a person types for a file in the home folder → the snapshot's relative path (out, n bytes): an absolute path
 * inside home loses home's prefix, "~/x" too; "./", repeated and trailing '/' are dropped; "." and "~" alone are the
 * whole home (""). 0, or -1 when it is outside home or isn't a valid REL. */
int bkcli_user_rel(const char *arg, const char *home, char *out, size_t n);

#endif
