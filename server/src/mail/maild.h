/* maild.h — internals of lord-maild, the sandboxed Mail/Calendar/Contacts helper (docs/MAIL.md).
 *
 * Threads:
 *   - main: reads the channel with lord-server, answers local requests (lists, search, opening a
 *     cached message, calendars and contacts) and queues network work;
 *   - one worker per mail account: IMAP sync, IDLE on the inbox, flag changes, moves, appends;
 *   - one sender: SMTP (and the "send later" outbox);
 *   - one worker per CalDAV/CardDAV account.
 * One coarse lock (G) protects the in-memory cache; network I/O never holds it.
 *
 * Files: everything lives under the cache folder lord-server opened for us (cache_fd):
 *   <acct>/folders            folder list
 *   <acct>/f/<dir>/state      uidvalidity uidnext highestmodseq
 *   <acct>/f/<dir>/index      one line per message (headers, flags, preview)
 *   <acct>/f/<dir>/m/<uid>    the raw message, once downloaded (Maildir-like: one file each)
 *   pim/…                     calendars (.ics) and address books (.vcf), see pim.c
 *   att/…                     attachments saved for opening
 *   img/…                     remote images the user loaded
 *   outbox/<n>.json           messages scheduled with "send later" or held for Undo send (outbox.h)
 *   followup/<n>.json|.eml    follow-ups of sent messages (outbox.h)
 *   sigimg/<hex>.<ext>        signature images (compose.h) */
#ifndef LORD_MAIL_MAILD_H
#define LORD_MAIL_MAILD_H

#include "focus.h"
#include "labels.h"
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include "../doc/wire.h"
#include "../sec/json.h"
#include "net.h"
#include "snpf.h"

extern pthread_mutex_t G;
extern int cache_fd;

/* ---- channel ---- */
void reply_done(uint32_t id, JBuf *b);              /* frees b */
void reply_err(uint32_t id, const char *code, const char *detail);
void send_event(JBuf *b);                           /* frees b */
void channel_send(uint32_t op, const char *json, size_t len);   /* MR_NEED_TOKEN / MR_SECRET (oauthm.c) */
void channel_send_fds(uint32_t op, uint32_t id, const char *json, size_t len, const int *fds, int nfds);   /* MR_SIGCHECK */
void reply_image(uint32_t id, const uint32_t *argb, int w, int h);
/* Asks lord-server for a TCP connection; returns a connected fd or -1 (why: denied/dns/connect). */
int  net_connect(const char *host, int port, char *why, size_t wcap);
/* Connects and starts TLS (implicit or STARTTLS is the caller's job when starttls=1).
 * On a certificate problem emits a "cert" event for that account. */
/* smtp: the connection is the account's SMTP server (its certificate event says so, so Mail pins it as "smtp") */
Conn *open_conn(const char *acct, int smtp, const char *host, int port, int tls_now, const char *pin, TlsInfo *ti, char *why, size_t wcap);
void dbg(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/* ---- files under cache_fd ---- */
int  fs_mkdirs(const char *rel);
char *fs_read(const char *rel, size_t *len, size_t max);
int  fs_write(const char *rel, const void *data, size_t len);      /* atomic (tmp + rename) */
int  fs_exists(const char *rel);
int  fs_unlink(const char *rel);
int  fs_open_dir(const char *rel);                                  /* a folder of the cache, to list (or -1) */
int  fs_rmtree(const char *rel);
/* safe file/dir name component from any text (no '/', no leading '.') */
void fs_safe_name(const char *in, char *out, size_t cap);
/* 16 hex chars from a string (for folder dirs) */
void fs_hash(const char *s, char *out17);

/* ---- accounts ---- */
enum { SEC_SSL, SEC_STARTTLS, SEC_NONE };
typedef struct {
    char host[256];
    int port, sec;
} Server;

#define MAIL_CAL_PICK_MAX 128          /* calendars one account may have checked (a home lists at most DAV_COLLS_MAX) */
typedef struct Account Account;
struct Account {
    char id[40];
    char kind[8];                   /* "mail" | "dav" */
    char name[128], email[256], full_name[160], user[256];
    char aliases[2048];             /* identities (Mail stage 7): "name\temail\n" lines, from the accounts file */
    char auth[16];                  /* "password" | "oauth2" (Microsoft sign-in, oauthm.c) */
    char oauth[16];                 /* the provider of an "oauth2" account: "microsoft" */
    Server imap, smtp;
    int sent_saved;                 /* the server files sent mail itself (some large providers) */
    char pin_imap[96], pin_smtp[96], pin_dav[96];
    char url[512];                  /* DAV: base URL (calendars, and contacts unless card_url) */
    char card_url[512];             /* DAV: contacts URL when the provider has its own ("carddav") */
    int cal, card;                  /* DAV: sync calendars / contacts */
    /* DAV (#241): calendars: { mode: "pick", on: [keys] } syncs only the calendars the person checked (a key is the 16
     * hex digits after "<account>-" in a collection's id); without it (accounts made before) every calendar syncs */
    int calpick;
    char calon[MAIL_CAL_PICK_MAX][17];
    int ncalon;
    char *password;                 /* in memory only (from the keyring); never written */
    /* "oauth2" (G held): in memory only; the refresh token also in the keyring through lord-server (MR_SECRET) */
    char *refresh, *access;
    int64_t access_exp;             /* CLOCK_REALTIME seconds */
    int token_state;                /* OT_* */
    /* Microsoft Graph (graph.c, Mail roadmap stage 5): "graph": true in the accounts file; tasks: sync To Do (cal and card
     * above say calendars and contacts). The access token for Graph (G held, memory only) and its state (GRAPH_*) */
    int graph, tasks;
    char *graph_access;
    int64_t graph_exp;
    int graph_state;
    int need_auth_sent;
    /* worker */
    pthread_t thread;
    int started, stop;
    int wake;                       /* eventfd */
    pthread_mutex_t qmu;
    struct Job *jobs;
    /* state */
    char status[24];                /* "idle" | "sync" | "offline" | "auth" | "cert" | "error" */
    char last_error[200];
    char told_error[200];           /* the error of the last "status" event sent (acct_status) */
    int status_told;                /* a "status" event was sent for this account */
    int64_t last_sync;
    int initial_done;
};

extern Account *accounts[];
extern int naccounts;
Account *acct_get(const char *id);
void accounts_apply_config(const JVal *cfg);        /* (re)creates workers */
void acct_set_password(Account *a, const char *pw);
void acct_status(Account *a, const char *status, const char *err);   /* + event */
/* The senders the person blocked (the config's "blockedSenders", at most MAIL_BLOCKED_MAX, G held): their new mail in the
 * Inbox goes to Junk after each sync (docs/MAIL.md "Scam warnings"). */
#define MAIL_BLOCKED_MAX 5000
extern FocusSet blocked_senders;

/* ---- Microsoft sign-in (oauthm.c, docs/MAIL.md "OAuth") ---- */
enum { OT_NONE = 0, OT_ASKED, OT_MISSING };      /* no refresh token yet / asked lord-server for it / none: sign in */
/* An access token for IMAP or SMTP (*tok malloc'd: wipe and free it). failed: the token the server just refused (a
 * fresh one is fetched unless another thread already did). 0 ok; -2 the person must sign in (err "oauth-signin",
 * "oauth-admin"…); -4 waiting for the keyring (lord-server answers with MQ_TOKEN); -1 the network. */
int  oauth_access(Account *a, const char *failed, char **tok, char *err, size_t ecap);
void oauth_on_token(const JVal *args);           /* MQ_TOKEN */
void oauth_on_code(const JVal *args);            /* MQ_OAUTH: the exchange runs on its own thread */
void oauth_forget(Account *a);                   /* wipes the tokens (G held) */
/* Graph's access token (graph.c): the same refresh token, Graph's scopes. 0 ok; -2 the person must sign in again to
 * consent to Graph (or the organization must approve it: graph_state says which); -4 waiting for the keyring; -1 network */
enum { GRAPH_OK = 0, GRAPH_CONSENT, GRAPH_ADMIN };
int  oauth_graph_access(Account *a, const char *failed, char **tok, char *err, size_t ecap);
/* the server refused a valid token: the organization turned IMAP or SMTP off for the mailbox (an "auth-failed" event) */
void oauth_mailbox_refused(Account *a, const char *what, const char *text);

/* ---- jobs ---- */
typedef struct Job {
    int kind;
    uint32_t req;                   /* request id to answer (0 = none) */
    int prio;
    char folder[512];
    uint32_t uid;
    uint32_t *uids; int nuids;
    char *arg;                      /* JSON or text */
    size_t arglen;
    int fds[15]; int nfds;
    /* what the request already changed in the cache, before the server did (the list shows it at once): undone by
     * job_free when the job ends without the server having done it (refused, offline, dropped) */
    struct Account *acct;           /* whose cache (set with `pending`) */
    int pending;                    /* JP_LEAVING: `uids` of `folder` are marked F_LEAVING; JP_FLAGS: their flags changed */
    uint64_t fmask, *fold;          /* JP_FLAGS: the bits the request touched, and each uid's flags before it */
    struct Job *next;
} Job;
enum { JP_NONE = 0, JP_LEAVING = 1, JP_FLAGS = 2 };
/* The queue's rule for a long sync (imap.c): between two batches it runs, in place, the waiting jobs someone is
 * looking at. JOB_URGENT: a job the person waits for (a folder they opened and above); JOB_INTERACTIVE: one that never
 * syncs a folder itself (open, flag, move, delete, a draft, a send), safe to run inside any sync. */
#define JOB_URGENT 5
#define JOB_INTERACTIVE 6
#define JOB_PREFETCH 5              /* a body fetched ahead near what the person opened: with the urgent ones, last of them */
int job_is_sync(int kind);
Job *job_take(Job **head, int min_prio, int with_sync);      /* the first waiting job of at least that priority (jobq.c) */
Job *job_take_urgent(Account *a, int min_prio, int with_sync);
int job_drop_prefetch(Job **head, Job **dropped);            /* the queued prefetches out of the queue (jobq.c); → how many */
/* ---- what a sync reads, and what the folder list says meanwhile (jobq.c, pure; tests/mail_test.c) ---- */
/* A full sync reads every folder that can be selected, except the "all mail" archive (the whole mailbox a second time)
 * until the person has opened it in this run. */
int sync_all_takes(const char *special, int noselect, int opened);
/* How many of a folder's `want` new messages one sync brings: all of them when it is the worker's own job, the newest
 * SYNC_NESTED_FIRST when it runs inside another sync (a folder the person opened while the mailbox downloads): the rest
 * comes as a job of its own, so a huge folder never keeps every other click waiting. */
#define SYNC_NESTED_FIRST 1000
size_t sync_part(size_t want, int nested);
/* The folder's index is written again every this many batches (of 250): 1 for a small folder, more as it grows, so
 * downloading n messages writes a few times n lines and not n * n / 500. */
int sync_save_every(int n);
/* "run" being read | "failed" the last try failed | "done" read at least once (now or in an earlier run) | "none" never:
 * an empty list is only "No messages" when it says "done". */
const char *folder_sync_state(int syncing, int failed, int synced, uint32_t uidvalidity);
/* A "status" event is news only when the status or its error differs from the last one sent for the account (told: one
 * was sent). The worker says "idle" every time it goes back to rest; each of those had Mail read and draw again. */
int acct_status_same(const char *had, const char *had_error, int told, const char *status, const char *error);
/* A folder read again from the server changed what a list or the folder pane shows of it (its version counts every
 * message added, removed or marked): only then is "changed" said after the read. */
int folder_view_changed(uint32_t ver0, int n0, int unread0, int synced0, uint32_t ver, int n, int unread, int synced);
/* Seconds to wait before connecting again when the last `fails` connections ended before the account came to rest
 * (0 → at once, then 5, 10, 20 … 300): a mailbox that drops us every time is never hammered, nor shown as syncing. */
int reconnect_wait(int fails);
enum { J_SYNC_ALL = 1, J_SYNC_FOLDER, J_FETCH_BODY, J_FLAGS, J_MOVE, J_DELETE, J_APPEND_DRAFT, J_EXPUNGE_DRAFT,
       J_SEND, J_DAV_SYNC, J_DAV_PUT, J_DAV_DELETE, J_DAV_COLLECTION, J_TEST, J_IMAGE, J_CREATE_FOLDER,
       J_IMPORT, J_EXPORT };   /* Mail stage 7: import (mailimpd.c, lord-mailimport) and export */
void job_push(Account *a, Job *j);                 /* takes ownership */
void job_done(Job *j);                              /* the server did it: nothing to undo */
Job *job_new(int kind, uint32_t req, int prio);
void job_free(Job *j);
Job *job_pop(Account *a);

/* ---- the cache encrypted at rest (cachecrypt.c, docs/MAIL.md "The cache, encrypted") ---- */
enum { CC_PLAIN = 0, CC_KEY = 1, CC_LOCKED = 2 };
#define CC_OVERHEAD 32                              /* "LMC1" + nonce 12 + tag 16 */
void  cc_init(int mode, const uint8_t *key);
int   cc_unlock(int mode, const uint8_t *key);       /* out of CC_LOCKED only (MQ_CACHEKEY); 0 done */
int   cc_mode(void);
const char *cc_state(void);                         /* "encrypted" | "locked" | "plain" */
int   cc_excluded(const char *rel);
int   cc_is_sealed(const char *b, size_t n);
char *cc_seal(const char *rel, const void *data, size_t n, size_t *out);
int   cc_open(const char *rel, char *b, size_t n, size_t *out);
void  cc_migrate_start(void);

/* ---- import and export (mailimpd.c, docs/MAIL.md "Import and export") ---- */
void imp_on_result(uint32_t id, const char *json, size_t len, int *fds, int nfds);     /* MQ_IMPORTRES */
int  imp_format(const char *s);                     /* "mbox" "eml" "pst" → MI_*, else 0 */
int  imp_run(Account *a, Job *j, int (*append)(void *u, const char *msg, size_t len), void *u);
int  imp_export_one(int fd, int eml, const char *raw, size_t len, const char *from, int64_t date);
void imp_progress_export(const char *acct, uint64_t n, int done, const char *err);
void att_list_json(JBuf *b, const char *q, int max);   /* the attachments browser (G held) */
/* Mail stage 7 while Mail is closed (toolsd.c): its lists, the Inbox's new mail by them, and Snooze's timer */
void tools_start(void);
void tools_set(uint32_t id, const JVal *args);
void tools_on_inbox(Account *a);                        /* after an Inbox sync (G not held) */
void att_list_json_in(JBuf *b, Account *const *accts, int nacc, const char *q, int max);   /* attlist.c, pure */

/* ---- mail cache (store.c) ---- */
enum { F_SEEN = 1, F_FLAGGED = 2, F_ANSWERED = 4, F_DELETED = 8, F_DRAFT = 16, F_FORWARDED = 32, F_JUNK = 64,
       F_LABEL1 = 256,              /* $label1..$label6 → F_LABEL1 << 0..5; the other labels: labels.h label_bit (bits 32..63) */
       F_PINNED = 1u << 14,         /* $Pinned: kept on top of its list (Mail roadmap stage 1) */
       /* from the headers when the message arrives, never from or to the server (focus.h): never cleared by FLAGS */
       F_BULK = 1u << 16, F_PRIO_HIGH = 1u << 17, F_PRIO_LOW = 1u << 18,
       F_NOAUTO = 1u << 19,         /* (stage 6) asks for no automatic reply (focus.h FOCUS_NOAUTO) */
       /* on its way out: a move or a delete was asked for and the server hasn't done it yet. Only in memory (never in
        * the index file, never from or to the server). Hidden from every list and count like a deleted message, so
        * the person sees it leave at once; store_leaving puts it back when the server refuses. */
       F_LEAVING = 1u << 20 };
#define F_GONE ((uint64_t)(F_DELETED | F_LEAVING))

typedef struct {
    uint32_t uid;
    uint64_t flags;                 /* F_*, and the labels' bits (labels.h) */
    int64_t date;
    uint32_t size;
    uint16_t att;                   /* has attachments */
    uint16_t body;                  /* the raw message is cached */
    char *from_name, *from_email, *to, *cc, *subject, *msgid, *inreplyto, *refs, *preview;
    char *text;                     /* folded words for search (subject, people, preview, body) */
    int doc;                        /* id in the search index */
} Msg;

typedef struct Folder {
    char name[512];                 /* IMAP name (modified UTF-7) */
    char display[512];              /* UTF-8 */
    char special[12];               /* inbox sent drafts trash junk archive all flagged "" */
    char delim;
    int noselect;
    char dir[20];
    uint32_t uidvalidity, uidnext;
    uint64_t modseq;
    Msg *msgs;
    int n, cap;
    int unread;
    uint32_t version;
    int dirty;
    int sorted;
    int synced;                     /* synced at least once in this run */
    /* what the folder list says of it (jobq.c folder_sync_state): being read now; the last try failed (the server
     * refused it, or answered something that can't be right); the person opened it in this run (sync_all_takes) */
    int syncing, failed, opened;
} Folder;

typedef struct {
    Folder **f;
    int n;
} FolderList;

FolderList *store_folders(Account *a);              /* G held */
Folder *store_folder(Account *a, const char *name, int create);
void store_load(Account *a);
void store_save(Account *a, Folder *f);            /* writes index/state if dirty */
void store_save_folders(Account *a);
Msg *store_msg(Folder *f, uint32_t uid);
Msg *store_add(Account *a, Folder *f, const Msg *m); /* copies strings */
void store_remove(Account *a, Folder *f, uint32_t uid);
int  store_leaving(Folder *f, const uint32_t *uids, int n, int on);     /* F_LEAVING on or off (G held); → how many changed */
int  store_neighbours(Folder *f, uint32_t uid, uint32_t max_size, uint32_t *out, int max);   /* bodies worth fetching ahead (G held) */
int  msgs_leaving(Msg *msgs, int n, const uint32_t *uids, int nuids, int on, int *unread);          /* jobq.c, pure */
int  msgs_neighbours(const Msg *msgs, int n, uint32_t uid, uint32_t max_size, uint32_t *out, int max);
void store_clear(Account *a, Folder *f);
void store_msg_text(Msg *m, const char *body_text);
void store_reindex(Account *a, Folder *f, Msg *m);        /* after store_msg_text */  /* (re)builds m->text and the search index */
/* The person's history with a sender, for the scam warnings (scam.h): known (Contacts, written to, answered), other
 * messages from the address, whether this display name's brand usually writes from this domain, the name's usual other
 * domain, and the registrable domains the person corresponds with (at most SCAM_HIST_FAMILIAR). G held; looks at
 * 300,000 messages at most. */
#define SCAM_HIST_FAMILIAR 1024
typedef struct { int known, seen, brand_learned; char usual[96]; char **familiar; int nfamiliar; } ScamHist;
void store_scam_history(const char *email, const char *name, const Folder *cur, uint32_t cur_uid, ScamHist *h);
void store_scam_history_free(ScamHist *h);
char *store_body_path(Account *a, Folder *f, uint32_t uid, char *out, size_t cap);
/* (stage 6) Contacts, everyone the person wrote to and the senders they answered (focus.h; G held) */
void store_known_senders(FocusSet *s);
void store_drop_account(const char *id);

/* JSON for the UI */
void store_folders_json(JBuf *b);
/* list a folder or the unified inbox ("*:inbox"): threads, filter, window */
void store_list_json(JBuf *b, const JVal *args);
void store_search_json(JBuf *b, const JVal *args);
void store_thread_json(JBuf *b, const JVal *args);           /* one conversation, oldest first */
void store_counts_json(JBuf *b);
void store_autocomplete(const char *q, JBuf *b, int *count, int max);

/* search index (search.c) */
int  search_add(const char *text, int acct_idx, Folder *f, uint32_t uid);
void search_remove(int doc);
typedef struct { int acct; Folder *f; uint32_t uid; } Hit;
int  search_query(const char *q, Hit *out, int max);
void search_fold(const char *in, char *out, size_t cap);   /* lower case, no accents */

/* ---- IMAP (imap.c) ---- */
void *mail_worker(void *arg);
int  imap_append_sent(Account *a, const char *msg, size_t len);

/* ---- SMTP + composing (smtp.c, compose.c) ---- */
void sender_start(void);
void sender_queue(Job *j);
void sender_wake(void);                              /* the outbox changed or a password came: look again now */
char *compose_message(Account *a, const JVal *m, int *fds, int nfds, size_t *olen, char *msgid, size_t mcap, char *err, size_t ecap);
/* the same, with the number of real (not inline) attachments */
char *compose_message_n(Account *a, const JVal *m, int *fds, int nfds, size_t *olen, char *msgid, size_t mcap, int *natt, char *err, size_t ecap);
/* SMTP, then Sent, the original's flag and the draft (m: a send request or an outbox env). 0 ok, -2 no password, -1 */
int  mail_deliver(Account *a, const JVal *m, const char *raw, size_t rl, char *err, size_t ecap);
void sent_event(const char *acct, const char *msgid, const char *subject, int later);

/* ---- outbox, follow-ups and the compose window's small requests (outboxd.c) ---- */
double now_ms(void);
/* 0 and *id; -1 write, -2 src too big, -3 src not an object, -4 outbox full */
int  outbox_put(Account *a, const JVal *m, const char *raw, size_t rl, const char *msgid, double at, int hold, int atts, int *id);
double outbox_run(void);                             /* sends what is due; the next due time (ms) or 0 */
void outbox_drop_account(const char *acct);
void followup_record(Account *a, const char *msgid, const JVal *env, const char *raw, size_t rl);
void followup_run(void);
/* outbox, outbox-*, followups, followup-cancel, replied, tz, tz-zones, image-file, sig-image*; 1 if handled */
int  outbox_handle(uint32_t id, const char *op, const JVal *args, int *fds, int nfds);
/* Microsoft Graph's scheduled send (graph.c): the account's "send later" entries due after `after` (ms) that no server
 * holds yet (their slots), and marking one as held by the server (gid; NULL: not any more) when its time is still `at`;
 * tried: the server refused it once (kept here, never offered again). 0 ok. */
int  outbox_server_candidates(const char *acct, double after, int *ks, int max);
int  outbox_server_set(int k, double at, const char *gid, int tried);
int  outbox_server_done(int k, double at);         /* the server sent it: the local copy goes (a "sent" event) */
int  smtp_send(Account *a, const char *from, const char **rcpt, int nrcpt, const char *msg, size_t len, char *err, size_t ecap);

/* ---- opening a message (msgview.c) ---- */
void msg_open_json(uint32_t id, const JVal *args);           /* may queue a body fetch */
void msg_open_cached(uint32_t id, Account *a, Folder *f, uint32_t uid);
void msg_open_mem(uint32_t id, Account *a, Folder *f, uint32_t uid, char *raw, size_t len);   /* not kept on disk; raw taken */
void msg_attachment(uint32_t id, const JVal *args);
void msg_image(uint32_t id, const JVal *args);
void msg_invite(uint32_t id, const JVal *args);
void msg_invite_respond(uint32_t id, const JVal *args);
char *msg_body_text(const char *raw, size_t len);            /* plain text of a message (search, quoting) */
void msg_preview(const char *hdr, size_t hlen, const char *part, size_t plen, char *out, size_t cap, int *att);
int  https_get(const char *url, char **body, size_t *blen, size_t max, char *err, size_t ecap);
/* the same with another Accept header (RDAP) */
/* ---- Mail roadmap stage 6: rules (rulesd.c), automatic replies (autoreplyd.c), unsubscribe (unsubd.c) ---- */
void rules_on_config(const JVal *cfg);
void rules_after_sync(Account *a);
void rules_run_request(uint32_t id, const JVal *args);
void rules_test_request(uint32_t id, const JVal *args);
void autoreply_on_config(const JVal *cfg);
void autoreply_after_sync(Account *a);
/* what this Inbox sync's sorting already sent away, for the steps that follow in the same thread (imap.c
 * after_inbox_sync: rules, then the screener / receipts / blocked list, then automatic replies). A message a rule
 * moved isn't moved again by the tools; one that went to Trash, Junk or the screener gets no automatic reply. */
enum { AWAY_MOVED = 1, AWAY_DISCARD = 2 };
void away_clear(void);
void away_add(uint32_t uid, int how);
int  away_has(uint32_t uid, int how);
int  msg_unsub_headers(uint32_t id, const JVal *args, char **lu, char **post);
void unsub_request(uint32_t id, const JVal *args);           /* "unsubscribe" (on its own thread) */
void unsub_suggest_request(uint32_t id, const JVal *args);   /* "unsub-suggest" */
/* diskuse.c (#449): "disk-use", what each mail account and folder takes in the cache; G not held */
void diskuse_request(uint32_t id);
int  https_get_accept(const char *url, const char *accept, char **body, size_t *blen, size_t max, char *err, size_t ecap);
/* domain age (rdap.h, rdapd.c): on when the accounts file says "rdapLookups": true */
extern int rdap_on;
int  rdap_cached(const char *domain, int64_t *registered);       /* 1 with a fresh answer (registered may be 0: unknown) */
void rdap_request(uint32_t id, const JVal *args);                 /* "rdap": blocks on the network (its own thread) */
/* signatures (mailsigd.c, docs/MAIL.md "Signatures") */
void sig_on_result(uint32_t id, const char *json, size_t len, int *fd);   /* MQ_SIGRES (+ the verified text's fd, taken) */
void sig_verify_request(uint32_t id, const JVal *args);           /* "sig-verify": waits for lord-server (its own thread) */
void key_import(uint32_t id, const JVal *args, const int *fds, int nfds);
/* the person's public keys for lord-mailpriv: every imported OpenPGP key (smime 0) or certificate (smime 1), one after the
 * other, as a sealed memfd (mailsigd.c) */
int  mail_pubkeys_fd(int smime);
/* signing and encrypting (cryptod.c, docs/MAIL-SIGN-ENCRYPT.md) */
void crypto_on_result(uint32_t id, const char *json, size_t len, int *fds, int nfds);   /* MQ_CRYPTORES */
void crypto_request(uint32_t id, const char *op, const JVal *args);   /* crypto-keys / crypto-create / crypto-lookup (own thread) */
/* the composed message *raw signed and/or encrypted as the send request's "crypto" asks (replaces *raw); 0 ok (also when it
 * asks for nothing), -1 with err */
int  crypto_transform(Account *a, const JVal *m, char **raw, size_t *rl, char *err, size_t ecap);
int  crypto_decrypt(Account *a, int smime, const char *from, const char *cipher, size_t cl, char **plain, size_t *pl, char **ans, char *err, size_t ecap);
void msg_decrypt(uint32_t id, const JVal *args);                   /* "decrypt" (own thread) */
void key_list(uint32_t id);
void key_remove(uint32_t id, const JVal *args);
/* the signed parts of an opened message (msgview.c): 0 with malloc'd copies, or -1 after answering the request */
int  msg_sig_parts(uint32_t id, const JVal *args, int *kind, int *mode, char **data, size_t *dl, char **sig, size_t *sl, char *from, size_t fcap);

/* ---- images (mimg.c, stb_image) ---- */
uint32_t *img_decode(const unsigned char *data, size_t len, int maxw, int maxh, int *w, int *h);
unsigned char *img_thumb_jpeg(const unsigned char *data, size_t len, int max, size_t *olen);

/* ---- CalDAV/CardDAV (dav.c) and the calendars/contacts store (pim.c) ---- */
void *dav_worker(void *arg);
void pim_init(void);
void pim_cache_unlocked(void);                                    /* G held: the cache key came late (#503) */
void pim_changed_all(void);                                       /* G not held: tells the apps everything changed */
void pim_handle(uint32_t id, const char *op, const JVal *args, int *fds, int nfds);   /* cal-*, ev-*, todo-*, book-*, contact-* */
void pim_account_removed(const char *id);
/* DAV sync callbacks */
void pim_dav_sync(Account *a);
void pim_alarms_json(JBuf *b, int64_t from, int64_t to);
int  pim_add_invite(const char *cal, const char *ics, size_t len, const char *partstat, const char *me, char *err, size_t ecap);
void pim_autocomplete(const char *q, JBuf *b, int *count, int max);   /* contacts first */
void pim_contact_emails(FocusSet *s);                               /* every address in the address books */
unsigned pim_version(void);                                         /* changes whenever calendars or contacts change */
int  pim_has_event(const char *uid, char *cal, size_t cap, char *partstat, size_t pcap, const char *me);

#endif
