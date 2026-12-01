/* compose.h — building an outgoing message (MIME) for lord-maild, with no account, network or cache of its own, so
 * build/mail-test can compose and parse back every structure (docs/MAIL.md "Compose").
 *
 * Structure: multipart/mixed (only with real attachments) { multipart/related (only with inline parts and HTML)
 * { multipart/alternative { text/plain, text/html [, text/calendar] }, inline parts… }, attachments… }. */
#ifndef LORD_MAIL_COMPOSE_H
#define LORD_MAIL_COMPOSE_H

#include <stddef.h>
#include <time.h>
#include "../sec/json.h"

#define COMPOSE_ATT_MAX   ((size_t)25 << 20)     /* one attachment or inline part */
#define COMPOSE_TOTAL_MAX ((size_t)35 << 20)     /* the whole message, inline parts included */
#define COMPOSE_SIG_MAX   8                      /* sigImages per message */
#define SIGIMG_MAX_BYTES  ((size_t)1 << 20)      /* a stored signature image */
#define SIGIMG_MAX_SIDE   1024

/* An address we put in a header or an envelope: ≤ 254 bytes, one '@', no space, control, <>,;"\ */
int compose_email_ok(const char *e);
/* The message asks for a delivery receipt (m.options.deliveryReceipt of a send request, or "dsn" of an outbox entry's
 * env): mail_deliver then asks the server for one, where it offers DSN (RFC 3461). */
int compose_wants_dsn(const JVal *m);
/* EHLO's answer (lines ending in LF) offers the keyword kw (a line's whole first word, case-insensitive) */
int compose_smtp_cap(const char *caps, const char *kw);
/* A Content-ID we generate parts with: ^[A-Za-z0-9._-]{1,64}$ */
int compose_cid_ok(const char *cid);
/* A stored signature image: ^[0-9a-f]{16}\.(png|jpg|gif)$ */
int sigimg_id_ok(const char *id);
/* "png" | "jpg" | "gif" | "bmp" from the first bytes, NULL for anything else */
const char *img_sniff_ext(const unsigned char *d, size_t n);
/* "<16 hex of a 64-bit FNV-1a of the bytes>.<ext>" (out ≥ 24) */
void sigimg_name(const unsigned char *d, size_t n, const char *ext, char *out, size_t cap);

/* Reads a stored signature image by its (already validated) id; malloc'd, NULL if missing. */
typedef char *(*ComposeSigLoad)(const char *id, size_t *n, void *u);

/* The whole message. m: the send/draft request (to, cc, subject, text, html, calendar, calendarMethod, inReplyTo,
 * references, attachments[i] = {name, type, cid?} for fds[i], sigImages = [{cid, id}], options = {importance,
 * readReceipt, noReactions, replyTo}: compose.c options_hdrs). msgid gets "<rand@domain>".
 * natt (optional) gets the number of real (not inline) attachments. NULL + err on a refusal. */
char *compose_build(const char *full_name, const char *email, const JVal *m, const int *fds, int nfds,
                    ComposeSigLoad sig, void *su, time_t now, size_t *olen, char *msgid, size_t mcap,
                    int *natt, char *err, size_t ecap);

#endif
