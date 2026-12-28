/* safe.h — safes in lord-server (docs/ENCRYPTED-DISKS.md part A; sdk/safenative.js has the contract of lord.safe, ui/js_safe.c the
 * natives). It puts the three processes together: it opens the file as the person, hands lord-vault its descriptor and the
 * writing end of a pipe, and the root helper the reading end, which it never reads itself. The volume key is never here.
 *
 * Each request runs on a thread of its own (a file on a slow disk, a password being tried, a check of a large disk); root is
 * asked from the main loop. Main thread only, but for safelist.h's safelist_inside. */
#ifndef LORD_SAFE_SAFE_H
#define LORD_SAFE_SAFE_H

#include <stddef.h>

enum { SAFE_INFO = 1, SAFE_CREATE, SAFE_OPEN, SAFE_CLOSE, SAFE_ADD, SAFE_REMOVE, SAFE_NEWRECOVERY, SAFE_SHRINK, SAFE_RESCUE, SAFE_DROP };
/* two that take as long as a copy does, and stop when they are told to */
#define LONG(o) ((o)->what == SAFE_SHRINK || (o)->what == SAFE_RESCUE)

/* A safe whose file grows with what it holds, and Make It Smaller: 0 until the forty power cuts of docs/ENCRYPTED-DISKS.md 18.10 are done. It is the only
 * switch: with 0 a new safe has its whole size from the start, as in 0.8.10.5, SAFE_SHRINK is refused, and the desktop, which is told (lord.safe.grows),
 * offers neither. One that grows and is already there opens, grows and closes all the same, and the rescue doesn't depend on it. The tests try both */
#ifdef SAFE_GROWS_TEST
extern int safe_grows;
#define SAFE_GROWS safe_grows
#elif !defined SAFE_GROWS
#define SAFE_GROWS 0
#endif

/* A request's secret texts, straight from the secret fields (secret/secfield.h): what isn't used is NULL */
typedef struct { const char *name, *text; size_t n; } SafeSecret;
typedef struct {
    int what;
    const char *path;
    double size;                            /* create */
    int password, key, keep;                /* create: which ways; keep: its password in Passwords */
    const char *to;                         /* shrink: the new file, beside it; rescue: the new folder */
    int cloud, unknown;                     /* rescue: also into a folder of a cloud or of the network, or one that may be shared: the files aren't encrypted there */
    const char *way;                        /* open, shrink and rescue: password, key, recovery, passwords; add: password, key */
    const char *proof;                      /* add, remove, new recovery key: password, key, recovery */
    const char *label;                      /* add */
    const char *id;                         /* remove: one of info's */
    const SafeSecret *secret; int nsecret;  /* password, recovery, pin, proofPassword, proofRecovery, proofPin */
    const char *no;                         /* refused before it began, with this code (the fields are wiped by then) */
} SafeReq;

/* say(id, what, json) as sdk/safe.js's __lordSafe. Reads what is open already. 0, or -1 without lord-vault or a helper */
int    safe_start(void (*say)(int id, const char *what, const char *json));
int    safe_request(const SafeReq *r);      /* its id, or 0 */
int    safe_cancel(int id);
int    safe_noted(int id);                  /* of a create or a new recovery key that was answered: the person has written the key down. 1 it was kept */
/* its JavaScript is new (the session's start, a change of style): the recovery keys nobody has written down are told again, and the safes whose key
 * was changed in an earlier session, or in one that ended by itself, and nobody has written down */
void   safe_desktop_started(void);
int    safe_cancel_person(int id);          /* the person pressed Cancel in the sheet: a rescue then deletes what it had copied out. safe_cancel only stops it */
int    safe_set_closing(const char *path, int sleep, int lock, double idle);    /* 1 done: the safe has to be known (info, open) */
char  *safe_list_json(void);                /* malloc: [{path, mount, readOnly}] */

/* It closes by itself (section 4.3), as far as a plain unmount goes. How many are being closed now */
int    safe_moment(const char *why);        /* "lock", "sleep" */
int    safe_closing(void);
/* on a thread of its own, before a safe is asked to close: waits for what is being written in it, so long at most */
void   safe_set_before_close(int (*fn)(const char *mount, double ms));
void   safe_ending(void);                   /* the session is going to end: before its programs are asked to */
void   safe_stop(void);                     /* sign-out: every one closed, waited for, and a change of how one opens; after the apps and JavaScript are gone */

int    safe_fd(void);                       /* poll for reading, then safe_dispatch */
void   safe_dispatch(void);
double safe_timeout(double now_ms);         /* ms until safe_tick has something to do, or -1 */
void   safe_tick(double now_ms);
int    safe_admin_reply(int id, const char *kind, const char *text);     /* 1: it was one of ours */

#endif
