/* castsm.h — the sessions of org.freedesktop.portal.ScreenCast (ui/portal.c), as a state machine with no I/O, so
 * tests/castsm_test.c covers every step: what an app may call in which state, and what ends a session.
 *
 *   CreateSession  → CREATED
 *   SelectSources  CREATED → SELECTED (once: what may be shared, one or several, the pointer)
 *   Start          SELECTED → CHOOSING: LordOS's own chooser is up; nothing is shared until the person picks
 *     picked       CHOOSING → STARTING (the helper makes the streams) → STARTED (the app gets them)
 *     Cancel       CHOOSING → SELECTED (the app hears response 1 and may Start again)
 *     no streams   STARTING → SELECTED (response 2)
 *   OpenPipeWireRemote  STARTED only
 *   Session.Close, the app leaving the bus, the indicator's Stop, a lock: the session ends from any state.
 * A session belongs to the bus name that made it: every call names it and another sender's is "not found". */
#ifndef LORD_CAST_CASTSM_H
#define LORD_CAST_CASTSM_H

#include <stddef.h>
#include <stdint.h>

#define CSM_MAX 16                      /* sessions at once */
#define CSM_PER_APP 4                   /* per bus name */
#define CSM_SENDER_MAX 256
#define CSM_PATH_MAX 400

enum { CSM_TYPE_MONITOR = 1, CSM_TYPE_WINDOW = 2, CSM_TYPES = 3 };
/* hidden and embedded; metadata (a cursor sent apart from the picture) isn't offered */
enum { CSM_CURSOR_HIDDEN = 1, CSM_CURSOR_EMBEDDED = 2, CSM_CURSOR_METADATA = 4, CSM_CURSORS = 3 };
enum { CSM_MAX_SOURCES = 4 };           /* CAST_MAX_STREAMS */

typedef enum { CS_FREE, CS_CREATED, CS_SELECTED, CS_CHOOSING, CS_STARTING, CS_STARTED } CsState;
/* errors, each a D-Bus error name in portal.c */
enum { CSM_OK = 0, CSM_E_ARGS = -1, CSM_E_STATE = -2, CSM_E_FULL = -3, CSM_E_NOTFOUND = -4, CSM_E_BUSY = -5 };

typedef struct {
    int id;
    CsState st;
    char sender[CSM_SENDER_MAX];
    char path[CSM_PATH_MAX];            /* the Session object */
    char req[CSM_PATH_MAX];             /* the Request of the Start being answered, "" else */
    uint32_t types, cursor;
    int multiple;
    uint32_t persist;                   /* asked for; only ever a transient restore token (csm_token_issue) */
    int line;                           /* CS_CHOOSING, and nothing on screen yet: who asks is being worked out, or another's chooser is up (csm_up) */
    char restore[33];                   /* SelectSources' restore_token (32 hex), "" none */
    int restored;                       /* this Start was answered from a token, or with no chooser (whole): no new one is given */
    int whole;                          /* its program sees the whole screen without asking (csm_whole): said when it starts */
} CsSess;

/* Restore tokens: only in memory (never written anywhere), for the very sources the person picked and once: the next
 * session of whoever it was given to starts on the same sources without the chooser (Chromium asks twice for one share;
 * OBS restarts its capture right after the choice). A session answered from a token gets none, so a token never leads
 * to another. The indicator shows the share as always. For how long (one rule for every program, approved by the
 * maintainer 2026-12-29): CSM_TOKEN_MS from when it was given, the time to press Share in the program's own dialog, and
 * once the program closes the session the person answered at most CSM_TOKEN_CLOSED_MS more (Chrome asks again within
 * 0.2 s). Who one is given to:
 *   an app LordOS verified (its launcher's scope; approved 2026-11-22): that app;
 *   a program LordOS can't tell (Chrome moves its browser process out of its scope; approved 2026-12-29): only the very
 *     bus connection the person just answered (csm_conn_key: the unique name and pid, which the bus gives and never
 *     reuses), never its name, its executable or its cgroup. Gone too when the connection leaves the bus. */
#define CSM_TOKENS 8
#define CSM_TOKEN_MS 30000
#define CSM_TOKEN_CLOSED_MS 5000
#define CSM_WHO_MAX 128
#define CSM_TOKEN_BLOB 1024             /* the picked sources, as portal.c keeps them (opaque here) */
typedef struct {
    char token[33], who[CSM_WHO_MAX];
    int sess;                           /* the session it was given in (csm_token_closed) */
    uint64_t expires;
    int len;
    unsigned char blob[CSM_TOKEN_BLOB];
} CsToken;

typedef struct { CsSess s[CSM_MAX]; int seq; CsToken tok[CSM_TOKENS]; } CastSm;

/* A token as the spec's string: 32 lowercase hex. 1 yes. */
int csm_token_ok(const char *t);
/* Who a program LordOS can't tell is, for a token: "bus:<unique name>/<pid>", never the form of an app's id
 * (sec/appid.h). 0, or -1 (out "": no token) when the name isn't a connection's, the pid is 0 or it doesn't fit. */
int csm_conn_key(const char *sender, unsigned pid, char *out, size_t n);
/* A token for who (a verified identity or csm_conn_key, never "") and these sources (len bytes), from 16 random bytes,
 * valid until now_ms + CSM_TOKEN_MS. sess: the session it is given in. The one that ends first goes when all CSM_TOKENS
 * are held. 0 (out set) or CSM_E_ARGS. */
int csm_token_issue(CastSm *m, const char *who, int sess, const void *blob, int len, uint64_t now_ms, const unsigned char rnd[16], char out[33]);
/* The program closed session sess itself: a token given in it lasts CSM_TOKEN_CLOSED_MS more at most. */
void csm_token_closed(CastSm *m, int sess, uint64_t now_ms);
/* That connection left the bus: its tokens go. How many. */
int csm_token_gone(CastSm *m, const char *sender);
/* The sources of token, if it is who's and still valid: their length (copied to blob, at most cap), and the token is
 * gone (once). -1: unknown, expired (then gone too) or another app's (kept: it isn't that app's to spend). */
int csm_token_take(CastSm *m, const char *who, const char *token, uint64_t now_ms, void *blob, int cap);
/* Revokes who's tokens (NULL: everyone's): the person stopped that app's share, or a lock, a user switch or the shell
 * going ended every share (Claude Security F6/F7, 2026-11-22). How many went. */
int csm_token_drop(CastSm *m, const char *who);

void csm_init(CastSm *m);
/* OBJ/<what>/<sender without ':' and with '.' as '_'>/<token> — the form the spec gives, so the app can listen before
 * it calls. A token with other characters than [A-Za-z0-9_] is cut to those; with none left it is "lordos<id>". */
void csm_path(const char *obj, const char *what, const char *sender, const char *token, int id, char *out, unsigned n);
/* CreateSession: a new session for sender with the session's token. *out stays valid until csm_end. */
int  csm_create(CastSm *m, const char *sender, const char *token, CsSess **out);
/* The session at path, if it is sender's. */
CsSess *csm_find(CastSm *m, const char *sender, const char *path);
CsSess *csm_by_id(CastSm *m, int id);
/* SelectSources: types 0 means monitor; cursor 0 means hidden. persist is accepted and not kept. */
int  csm_select(CastSm *m, CsSess *s, uint32_t types, int multiple, uint32_t cursor, uint32_t persist);
/* Start: the chooser for request handle req, in line until csm_up. Only one chooser at a time: CSM_E_BUSY while one is on
 * screen; while the others are only in line, one more joins them. */
int  csm_start(CastSm *m, CsSess *s, const char *req);
/* The person's answer: n sources of these kinds (CSM_TYPE_*), or n = 0 for Cancel. 0, or an error when the picks
 * don't fit what was selected (the shell is trusted, the check still holds). */
int  csm_chosen(CastSm *m, CsSess *s, const uint32_t *kinds, int n);
/* The streams are there: STARTING → STARTED. */
int  csm_started(CsSess *s);
/* They couldn't be made (no PipeWire, the helper failed): STARTING → SELECTED, the app hears response 2. */
int  csm_failed(CsSess *s);
/* The app's Request.Close of its Start: back to SELECTED. 0 if req was that Start's. */
int  csm_request_close(CastSm *m, const char *sender, const char *req, CsSess **out);
/* OpenPipeWireRemote may be called now. */
int  csm_may_remote(const CsSess *s);
/* Ends a session: its slot is free again. */
void csm_end(CsSess *s);
/* The app's bus name went away: the ids of its sessions (up to max), each to end by the caller. */
int  csm_gone(CastSm *m, const char *sender, int *ids, int max);
/* The session whose chooser is on screen, or NULL. */
CsSess *csm_choosing(CastSm *m);
/* Its turn to be on screen: 1, or 0 while another's chooser is (it stays in line). */
int  csm_up(CastSm *m, CsSess *s);

/* Before the chooser: who asked decides what happens (portal.c cast_ask), failing closed like sec/pwguard.c.
 *   identified          the sender is an app LordOS verified (its launcher's scope, appid_of_pid), never what the
 *                       process calls itself
 *   restricted          that app has the firewall's "no screen capture" (FW_R_NO_SCREEN)
 *   restricted_running  some app with "no screen capture" runs in this session
 * An app with the restriction is refused. A sender LordOS can't tell is refused while a restricted app runs (it may
 * be that app, out of its scope); otherwise it gets the chooser, which says it is an unknown program. */
enum { CSM_GATE_REFUSE = 0, CSM_GATE_APP = 1, CSM_GATE_UNKNOWN = 2 };
int csm_gate(int identified, int restricted, int restricted_running);

/* ---- a program that insists ---- after CSM_INSIST_N choosers the person cancelled in CSM_INSIST_MS, the next ones are
 * answered "cancelled" with nothing on screen for CSM_INSIST_MS. By the app (who); every program that can't be told apart
 * ("") counts as one. A choice of the person's starts its count again. asked: the chooser came with the person's own press in
 * that program (Chrome opens one for each tab of its dialog that is clicked), and that many of those weigh as one. */
#define CSM_INSIST_N 3
#define CSM_INSIST_ASKED 3
#define CSM_INSIST_MS 60000.0
#define CSM_INSIST_MAX 16
typedef struct { char who[CSM_WHO_MAX]; double at[CSM_INSIST_N * CSM_INSIST_ASKED], until; int n, told; } CsInsistOne;
typedef struct { CsInsistOne o[CSM_INSIST_MAX]; int n; } CsInsist;
/* May this Start go on with no chooser? Only a program told apart for sure, allowed, with "the whole screen without asking"
 * turned on for it; that asks for the whole screen and nothing else; with one display and nobody but the person at the
 * computer there (alone: ui/portal.h portal_cast_alone). */
int  csm_whole(const CsSess *s, int sure, int turned_on, int alone);
void csm_insist_cancel(CsInsist *c, const char *who, int asked, double now);
void csm_insist_picked(CsInsist *c, const char *who);
/* It took away itself a chooser that was on screen: as a cancel nobody asked for, and with CSM_CLOSED_MS at least before the
 * next one, so that one that does it all the time isn't a nuisance; only a whole minute is told. who: that program alone,
 * never "" (the others that can't be told apart did nothing). */
#define CSM_CLOSED_MS 2000.0
void csm_insist_closed(CsInsist *c, const char *who, double now);
/* 1 while it must wait; tell is 1 the first time of each wait (the person is told once). */
int  csm_insist_wait(CsInsist *c, const char *who, double now, int *tell);

#endif
