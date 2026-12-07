/* autoreply.h — automatic replies for IMAP accounts (Mail roadmap stage 6, docs/MAIL.md "Automatic replies"): whether a
 * new message gets one. Pure (no I/O), shared by lord-maild (autoreplyd.c) and tests/mail_test.c.
 *
 * An account's "autoReply" in the accounts file: { "on":true, "from":<ms>|0, "until":<ms>|0, "days":1..30 (4),
 * "subject":"…", "text":"…", "knownOnly":false }. The text is the person's own; nothing else is ever sent.
 *
 * Loop protection (RFC 3834): never to mail a program sent to many people or that is itself automatic (List-Id,
 * List-Unsubscribe, Precedence bulk/list/junk, Auto-Submitted other than "no": lord-maild's F_BULK), to mail that asks
 * for none (Return-Path <>, X-Auto-Response-Suppress: lord-maild's F_NOAUTO), to no-reply, mailer-daemon, postmaster,
 * bounce or list-request addresses, to the person's own address, to mail that doesn't name the person in To or Cc
 * (a list or a Bcc), to Junk, or to mail older than two days; and once per sender every `days` days. The reply goes
 * out with "Auto-Submitted: auto-replied" so the other side's software doesn't answer it. */
#ifndef LORD_MAIL_AUTOREPLY_H
#define LORD_MAIL_AUTOREPLY_H

#include <stdint.h>

#define AUTOREPLY_TEXT_MAX 8000
#define AUTOREPLY_SUBJECT_MAX 200
#define AUTOREPLY_SEEN_MAX 5000

typedef struct {
    int on, days, known_only;
    int64_t from, until;                    /* seconds; 0 open */
} AutoReplyCfg;

typedef struct {
    const char *from_email, *to, *cc;
    int64_t date;                           /* seconds */
    int bulk, noauto, junk, known;          /* known: a sender the person knows (Contacts, wrote to, answered) */
} AutoReplyMsg;

/* 1 when this message gets an automatic reply now; last: when this sender last got one (0 never). */
int autoreply_should(const AutoReplyCfg *c, const AutoReplyMsg *m, const char *own_email, int64_t now, int64_t last);
/* 1 for an address no person reads (no-reply, mailer-daemon, postmaster, bounces, list -request / -owner) */
int autoreply_robot(const char *email);

#endif
