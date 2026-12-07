/* graphp.h — the pure part of Mail's Microsoft Graph support (Mail roadmap stage 5, docs/MAIL.md "Microsoft accounts
 * in full"; approved by the maintainer on 2026-11-30). No network, no account, no cache: build/graph-test feeds every
 * reader hostile input.
 *
 * Graph's answers are the server's word: every reader is bounded (GRAPH_BODY_MAX, GRAPH_PAGE_MAX items, field lengths),
 * goes through the strict JSON reader (sec/json.h), and only ever produces text our own parsers read again (an
 * iCalendar object for ical.c, a vCard for vcard.c). A link the server hands back (@odata.nextLink, @odata.deltaLink)
 * is followed only when it is an https address of graph.microsoft.com's /v1.0/ with nothing odd in it
 * (graph_link_path): the access token never goes anywhere else.
 *
 * What lord-maild keeps: an event, a to-do or a contact as the same .ics/.vcf the CalDAV/CardDAV collections keep, its
 * href "graph:<id>" and its ETag the item's changeKey (pim.c). */
#ifndef LORD_MAIL_GRAPHP_H
#define LORD_MAIL_GRAPHP_H

#include <stddef.h>
#include <stdint.h>
#include "../doc/wire.h"
#include "../sec/json.h"
#include "ical.h"

#define GRAPH_BODY_MAX   ((size_t)8 << 20)    /* one answer */
#define GRAPH_PAGE_MAX   1000                 /* items of one page */
#define GRAPH_ID_MAX     250                  /* an item id (they are ~150 bytes; an Item keeps 255) */
#define GRAPH_PATH_MAX   4096                 /* a path with its query (a delta link's token) */
#define GRAPH_HREF_PREFIX "graph:"

enum { GRAPH_CAL = 1, GRAPH_BOOK, GRAPH_TODO };

/* An item id as Graph writes them: [A-Za-z0-9+/=_-], 1..GRAPH_ID_MAX bytes. 1 ok. */
int  graph_id_ok(const char *id);
/* "/v1.0/me/events/<id>" style paths: appends s percent-encoded (everything but unreserved) to b. */
void graph_path_id(JBuf *b, const char *id);
/* A link from Graph → its path and query (from "/v1.0/"), for a request to graph.microsoft.com. 0 ok; -1 when it is not
 * exactly "https://graph.microsoft.com/v1.0/…" (another host, a port, user info, "..", a control byte or a space). */
int  graph_link_path(const char *url, char *path, size_t cap);

/* "2026-11-30T13:00:00.0000000" in zone tz ("UTC", an IANA name, or a Windows name ical.c maps) → Unix seconds.
 * 0 ok. allday: the civil day count (ic_days_from_civil) of the date part instead (no zone). */
int  graph_time(const char *dt, const char *tz, int64_t *t, int *days);
/* Unix seconds → "2026-11-30T13:00:00" (UTC) */
void graph_fmt_utc(int64_t t, char *out, size_t cap);

/* ---- collections: GET /me/calendars, /me/contactFolders, /me/todo/lists ---- */
typedef struct {
    char id[GRAPH_ID_MAX + 1];
    char name[200];
    char color[16];         /* "#rrggbb" or "" */
    int can_edit, is_default;
} GraphColl;
/* value[] of a collections answer. Returns the count (malloc'd *out, at most GRAPH_PAGE_MAX) or -1. next: the nextLink's
 * path ("" when none). */
int  graph_parse_colls(const char *json, size_t len, int kind, GraphColl **out, char *next, size_t ncap);

/* ---- a delta page ---- */
typedef struct {
    char id[GRAPH_ID_MAX + 1];
    char etag[256];         /* changeKey ("" when none) */
    int removed;
    char *text;             /* the .ics / .vcf (malloc), NULL when removed or unreadable */
    size_t len;
    char uid[256];          /* the UID written in text */
    int occurrence;         /* an event that belongs to a series (occurrence or exception): no RRULE of its own */
    int organizer;          /* an event the person organizes (isOrganizer) */
} GraphItem;
/* value[] of a delta (or list) answer. Returns the count (malloc'd *out) or -1; next / delta get the
 * @odata.nextLink / @odata.deltaLink paths ("" when absent; a link that fails graph_link_path makes the page -1). */
int  graph_parse_delta(const char *json, size_t len, int kind, GraphItem **out, char *next, size_t ncap, char *delta, size_t dcap);
void graph_items_free(GraphItem *it, int n);

/* One Graph object → our text (the converters graph_parse_delta uses). malloc'd, NULL when it is not one. */
char *graph_event_ics(const JVal *ev, size_t *olen, char *uid, size_t ucap);
char *graph_task_ics(const JVal *task, size_t *olen, char *uid, size_t ucap);
char *graph_contact_vcf(const JVal *c, size_t *olen, char *uid, size_t ucap);

/* ---- writes: our objects → Graph's JSON ---- */
/* An event: subject, body (text), start/end (UTC; all-day as dates), location, reminder, categories, show-as from STATUS,
 * attendees (when attendees, and only on an event the person organizes or creates), recurrence (when recurrence and the
 * RRULE has a Graph form). 0 ok, -1 an RRULE Graph can't express (the event then goes without it, see the caller). */
int  graph_event_json(JBuf *b, const IcEvent *e, int attendees, int recurrence);
/* RRULE → Graph's patternedRecurrence (start date: the event's start day). 0 ok and written, -1 no Graph form. */
int  graph_recurrence_json(JBuf *b, const char *rrule, int start_days);
int  graph_task_json(JBuf *b, const IcEvent *t);
/* A contact (vcard.h's JSON object) → Graph's contact. */
int  graph_contact_json(JBuf *b, const JVal *c);

/* ---- automatic replies (GET/PATCH /me/mailboxSettings) ---- */
enum { GRAPH_AR_OFF = 0, GRAPH_AR_ON, GRAPH_AR_SCHEDULED };
enum { GRAPH_AUD_NONE = 0, GRAPH_AUD_CONTACTS, GRAPH_AUD_ALL };
#define GRAPH_AR_TEXT_MAX (64 * 1024)
typedef struct {
    int status, audience;
    int64_t start, end;     /* GRAPH_AR_SCHEDULED: UTC */
    char *internal, *external;   /* malloc'd (may be "") */
} GraphAutoReply;
/* automaticRepliesSetting of a mailboxSettings answer. 0 ok (free with graph_autoreply_free), -1 not one. */
int  graph_parse_autoreply(const char *json, size_t len, GraphAutoReply *r);
void graph_autoreply_free(GraphAutoReply *r);
/* the app's object {"status":"off"|"on"|"scheduled","audience":"none"|"contacts"|"all","start","end"(ms),"internal",
 * "external"} → r (strings point into o). 0 ok, -1 invalid (a scheduled reply needs start < end). */
int  graph_autoreply_from_app(const JVal *o, GraphAutoReply *r);
/* the PATCH body {"automaticRepliesSetting":{…}} / the app's JSON of r */
int  graph_autoreply_patch(JBuf *b, const GraphAutoReply *r);
void graph_autoreply_app_json(JBuf *b, const GraphAutoReply *r);

/* ---- server rules (GET/POST/PATCH/DELETE /me/mailFolders/inbox/messageRules) ----
 * Only these conditions and actions are read or written; a rule the server holds with anything else (forwarding,
 * redirecting, permanent deletion, other conditions) is shown read-only ("locked"): Mail never forwards mail
 * anywhere, so a rule can't be made to send the mailbox out. */
#define GRAPH_RULES_MAX 256
#define GRAPH_RULE_WORDS 16
typedef struct {
    char id[GRAPH_ID_MAX + 1];
    char name[256];
    int sequence, enabled, locked;
    /* conditions (any of the words matches) */
    char from[GRAPH_RULE_WORDS][256]; int nfrom;           /* senderContains */
    char subject[GRAPH_RULE_WORDS][256]; int nsubject;     /* subjectContains */
    char body[GRAPH_RULE_WORDS][256]; int nbody;           /* bodyContains */
    /* actions */
    char move_to[GRAPH_ID_MAX + 1];                        /* a folder id */
    int mark_read, importance;                             /* importance: 0 none, 1 low, 2 normal, 3 high */
    char category[128];
    int delete_it, stop;
} GraphRule;
/* value[] of a rules answer. count, -1 not one. */
int  graph_parse_rules(const char *json, size_t len, GraphRule **out);
/* the app's object {"name","enabled","from":[],"subject":[],"body":[],"moveTo","markRead","importance","category",
 * "delete","stop"} → r. 0 ok, -1 invalid (no condition, no action, a word too long, an id that isn't one). */
int  graph_rule_from_app(const JVal *o, GraphRule *r);
int  graph_rule_json(JBuf *b, const GraphRule *r);           /* the POST/PATCH body */
void graph_rules_app_json(JBuf *b, const GraphRule *r, int n);

/* ---- mail folders (for a rule's "move to") ---- */
typedef struct { char id[GRAPH_ID_MAX + 1]; char name[256]; } GraphFolder;
int  graph_parse_folders(const char *json, size_t len, GraphFolder **out, char *next, size_t ncap);

/* ---- scheduled send ---- */
/* The PATCH body that sets a draft's deferred send time (PidTagDeferredSendTime) and its Bcc recipients (a message
 * made from MIME keeps only the header's): {"singleValueExtendedProperties":[…],"bccRecipients":[…]}. bcc: JSON array of
 * {"email","name"} or NULL. */
int  graph_defer_json(JBuf *b, int64_t when, const JVal *bcc);
/* A message Graph keeps as it is: not signed or encrypted (Exchange rebuilds the MIME, which would break the signature).
 * 1 when raw's top-level Content-Type is neither multipart/signed, multipart/encrypted nor application/pkcs7-mime. */
int  graph_mime_plain(const char *raw, size_t n);

/* ---- invitations ---- */
/* May an invitation from a message be answered through the server's copy of the event (the same UID in a Graph
 * calendar)? Only an iTIP REQUEST whose ORGANIZER is the stored event's organizer (case-insensitive address, "mailto:"
 * dropped): a forged invitation that reuses a real event's UID never answers somebody else's meeting. 1 yes. */
int  graph_invite_matches(const char *method, const char *invite_organizer, const char *stored_organizer);
/* "ACCEPTED" | "DECLINED" | "TENTATIVE" → "accept" | "decline" | "tentativelyAccept" (NULL otherwise) */
const char *graph_respond_verb(const char *partstat);

#endif
