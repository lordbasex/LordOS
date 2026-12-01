/* graph.h — lord-maild's Microsoft Graph client (Mail roadmap stage 5; docs/MAIL.md "Microsoft accounts in full";
 * approved by the maintainer on 2026-11-30: graph.microsoft.com:443, bound to the account's Microsoft sign-in).
 *
 * For a Microsoft sign-in mail account with "graph": true, one thread (graph.c):
 *   - syncs its calendars (calendarView delta: every occurrence on its own, a window of 180 days back and two years
 *     ahead), its address books (contacts delta) and its To Do lists (tasks delta) into pim.c's collections, the same
 *     .ics/.vcf the CalDAV/CardDAV collections keep, and uploads what the person changed (POST, PATCH, DELETE);
 *   - answers Mail's requests: automatic replies ("ms-autoreply-get", "ms-autoreply-set"), the server's inbox rules
 *     ("ms-rules", "ms-rule-save", "ms-rule-delete", "ms-folders"), an invitation's answer through the server
 *     ("invite-respond" on a Graph calendar's event) and the state ("ms-state");
 *   - hands "send later" messages of the account to the server (deferred delivery), so they go out with the computer
 *     off (outboxd.c keeps the entry, marked "server", to show, cancel or reschedule it).
 * The access token for Graph comes from the account's refresh token (oauthm.c oauth_graph_access) and only ever goes to
 * graph.microsoft.com over TLS with the system's certificate check; every link the server returns is checked
 * (graphp.h graph_link_path) before it is followed. */
#ifndef LORD_MAIL_GRAPH_H
#define LORD_MAIL_GRAPH_H

#include "maild.h"
#include "graphp.h"

void graph_start(void);                       /* once, after the sandbox */
void graph_wake(void);                        /* the config changed, a collection has local changes, the outbox changed */
/* "ms-*" requests (queued for the Graph thread). 1 when op was one of them. */
int  graph_handle(uint32_t id, const char *op, const JVal *args);
/* invite-respond on an account with Graph: when the invitation's event is in one of its Graph calendars, the answer goes
 * through the server (accept / decline / tentativelyAccept, which also tells the organizer). 1 when taken. */
int  graph_invite_respond(uint32_t id, Account *a, const char *ics, size_t len, const char *partstat, const JVal *args);
/* cancel / send now / reschedule of an outbox entry the server holds (outboxd.c): the server's copy is deleted first,
 * then the request runs again on the local entry (or fails with "server" when the server already sent it) */
void graph_outbox_change(uint32_t id, const char *op, const JVal *args, int k, double at, const char *acct, const char *gid);
/* 1 when the account syncs with Graph (a Microsoft sign-in mail account with "graph": true) */
int  graph_account(const Account *a);

/* ---- pim.c's side (G held) ---- */
typedef struct {
    char id[80];
    char gid[GRAPH_ID_MAX + 1];
    char kind;                                /* 'c' calendar or to-do list, 'b' address book */
    int todos, off;
} GraphCollRef;
/* the account's Graph collections (malloc'd array, count) */
int  pim_g_colls(const char *acct, GraphCollRef **out);
/* finds or makes the collection of Graph's gid; its id in id (80). todos: a To Do list. 0 ok. */
int  pim_g_coll(const char *acct, const char *gid, char kind, int todos, const char *name, const char *color, int off, char *id);
void pim_g_seen_begin(const char *acct);
void pim_g_seen(const char *id);
/* drops the account's Graph collections not seen since pim_g_seen_begin, of the kinds listed ('c' events, 't' to-do
 * lists, 'b' address books); keeps ones with changes not uploaded yet */
void pim_g_seen_end(const char *acct, int cal, int todo, int book);
/* forgets what a collection kept (a full download follows) */
void pim_g_reset(const char *id);
/* one item from a delta page: kept (by href "graph:<id>") unless it has local changes, or removed */
void pim_g_apply(const char *id, const GraphItem *it);
void pim_g_saved(void);                       /* meta written, apps told */
void pim_g_drop_all(const char *acct);        /* Graph turned off: its collections go (local copies only) */
typedef struct {
    char uid[256], href[1024], file[64];
    int del;
    char *text;                               /* the item's .ics/.vcf (malloc), NULL for a deletion */
    size_t len;
} GraphPush;
int  pim_g_dirty(const char *id, GraphPush **out);
void pim_g_push_free(GraphPush *p, int n);
/* the outcome of one upload: done (new_gid/etag when the server made or changed it; drop: the local copy goes, the
 * next delta brings the server's), or refused (the server's version is fetched again: clean and no ETag) */
void pim_g_pushed(const char *id, const char *uid, int del, int ok, const char *new_gid, const char *etag, int drop);
/* finds an event by UID in the account's Graph calendars: its Graph id in gid. 1 found. */
/* organizer: the stored event's ORGANIZER address ("" when none) */
int  pim_g_find_event(const char *acct, const char *uid, char *gid, size_t cap, char *organizer, size_t ocap);

#endif
