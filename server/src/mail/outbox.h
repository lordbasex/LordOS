/* outbox.h — the pure pieces of lord-maild's "send later" outbox and follow-ups (docs/MAIL.md "Compose"): reading
 * and writing their entries, Message-ID tokens, the resent copy's headers, wall times and the zone list. No account,
 * network or cache here, so build/mail-test feeds every reader hostile input.
 *
 * Files under the cache folder:
 *   outbox/<n>.json      {"acct","sendAt"(ms),"msgid","hold","atts","env":{subject,to,cc,bcc,original,draftUid,
 *                         draftFolder,noSent,dsn,followUp},"src":{…}?,"raw":"…"}       n in [0, OUTBOX_MAX)
 *   followup/<n>.json    {"acct","msgid","subject","to":["a@b"],"due"(ms),"resend","env":{to,cc,bcc}?}
 *   followup/<n>.eml     the delivered message, when resend                         n in [0, FOLLOWUP_MAX) */
#ifndef LORD_MAIL_OUTBOX_H
#define LORD_MAIL_OUTBOX_H

#include <stddef.h>
#include <stdint.h>
#include "../sec/json.h"
#include "../doc/wire.h"
#include "mime.h"

#define OUTBOX_MAX      1000
#define FOLLOWUP_MAX    500
#define OUTBOX_SRC_MAX  ((size_t)2 << 20)                /* the compose window's own state, re-serialized */
#define OUTBOX_AHEAD_MS (5.0 * 366 * 86400 * 1000)       /* a send time at most ~5 years ahead */
#define FOLLOWUP_AHEAD_MS (366.0 * 86400 * 1000)         /* a follow-up at most a year ahead */
#define MID_MAX         998                              /* one "<…>" token, brackets included */
#define REPLIED_MAX     200                              /* items in one `replied` request */
#define TZ_ZONES_MAX    700

/* JSON text of a parsed value (depth ≤ 40); 0 ok, -1 too deep or broken. Numbers keep their precision. */
int jv_write(JBuf *b, const JVal *v, int depth);

/* An account id as lord-maild keeps them: [a-z0-9_-]{1,32} */
int mail_acct_id_ok(const char *id);

/* An integer id in [0, max) from args[key]; 0 ok. */
int outbox_id_get(const JVal *args, const char *key, int max, int *id);
/* ms is a finite time after now_ms and at most ahead_ms later */
int outbox_time_ok(double ms, double now_ms, double ahead_ms);

typedef struct {
    JDoc doc;
    const char *acct, *msgid, *raw;
    size_t rawlen;
    double send_at;         /* ms */
    const JVal *env;        /* an object */
    const JVal *src;        /* an object or NULL */
    int hold, atts;         /* atts: -1 when the file does not say */
} OutboxEntry;

/* 0 and a usable entry (free it with outbox_entry_free); -1 when the file is not one (nothing to free). */
int  outbox_entry_parse(const char *text, size_t n, OutboxEntry *e);
void outbox_entry_free(OutboxEntry *e);
/* The entry for request m (send): env keeps the recipients (email, name), subject, original, draftUid, draftFolder,
 * noSent and followUp; src (an object or NULL) is re-serialized. 0 ok, -1 memory, -2 src too big, -3 src not an
 * object. */
int  outbox_entry_write(JBuf *b, const char *acct, double send_at, const char *msgid, const JVal *m, const char *raw,
                        size_t rl, const JVal *src, int hold, int atts);

/* Message-ID tokens: the next "<…>" in [*p, end) (no whitespace, control or '<' inside, ≤ MID_MAX bytes). 1 found. */
int mid_next(const char **p, const char *end, const char **tok, size_t *tl);
/* One id from the app ("<a@b>" or "a@b") → "<a@b>"; 0 ok. */
int mid_norm(const char *in, char *out, size_t cap);
/* Does list (In-Reply-To or References text) hold exactly the token id ("<…>")? At most 500 tokens are looked at. */
int mid_list_has(const char *list, const char *id);

/* {y,mo,d,h,mi} → seconds of that wall time as if it were UTC; 0 ok (years 1970..2200, real dates only). */
int tz_wall_parse(const JVal *wall, int64_t *out);
/* The zone names (third column) of a zone1970.tab text, valid names only, sorted; returns how many. */
int tz_tab_parse(const char *txt, size_t n, char (*names)[64], int max);

/* Is this part of a stored message a file to give back to the compose window (an attachment or an inline image)? */
int outbox_file_part(const MimePart *p);

/* ---- follow-ups ---- */
typedef struct {
    JDoc doc;
    const char *acct, *msgid, *subject;
    const JVal *to;         /* array of strings (only valid addresses are used) */
    const JVal *env;        /* resend: the envelope {to,cc,bcc}, or NULL */
    double due;             /* ms */
    int resend;
} FollowEntry;
int  followup_entry_parse(const char *text, size_t n, FollowEntry *e);
void followup_entry_free(FollowEntry *e);
/* fu: the request's followUp {due, resend}; 0 ok, -1 not an object / bad due / resend not a bool */
int  followup_req_ok(const JVal *fu, double now_ms, double *due, int *resend);
/* the entry for a delivered message (env: the request or an outbox env) */
int  followup_entry_write(JBuf *b, const char *acct, const char *msgid, const JVal *env, double due, int resend);
/* The copy sent again: our own raw message with its Date, Message-ID, In-Reply-To and References replaced (every
 * other header and the body kept as they are). newid and orig must each be one clean "<…>" token and date one line;
 * NULL otherwise. malloc. */
char *followup_rewrite(const char *raw, size_t n, const char *newid, const char *date, const char *orig, size_t *olen);

/* ---- recovery copies: what a compose window holds, kept on this computer until its draft is on the server ----
 * (docs/MAIL.md "Drafts never lose text"). At most RECOVER_SLOTS of them, each the compose window's own state as one
 * JSON object, re-serialized here; lord-maild keeps them as recovery/<slot> in its cache, sealed like the rest. */
#define RECOVER_SLOTS 16
#define RECOVER_MAX   ((size_t)3 << 20)
/* a request's "slot": 0 … RECOVER_SLOTS-1, or -1 */
int recover_slot(const JVal *args);
/* the entry's text from a request's "data": 0 ok, -1 memory, -2 too big, -3 not an object */
int recover_entry_write(JBuf *b, const JVal *data);
/* appends {"slot":N,"data":{…}} (after a comma when *first is 0) from a stored entry read strictly: 0 ok, -1 not an
 * entry (nothing appended) */
int recover_entry_list(JBuf *out, int *first, int slot, const char *raw, size_t len);

#endif
