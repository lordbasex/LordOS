/* mailkeys.h — lord-server's part of Mail's keys (mailkeys.c, docs/MAIL-SIGN-ENCRYPT.md): lord-mailpriv's jobs for
 * lord-maild (MR_CRYPTO) and for lord-vault ({"ev":"mailpriv-job"}), the keys handed from the vault to the helper
 * through pipes it never reads, and the grants: a job that uses a private key runs only on the person's own action. */
#ifndef LORD_MAIL_MAILKEYS_H
#define LORD_MAIL_MAILKEYS_H

#include <stddef.h>

void mailkeys_init(void);       /* registers with mailc.c and vclient.c (mail_oauth_init calls it) */

/* A request Mail sent (desktop: js_mail.c; isolated: sec/brokermail.c), before it goes on to lord-maild. The ones that
 * will use a private key — "send" with "crypto" signing or encrypting, "decrypt", "crypto-create" — give a grant to that
 * account for one job each, for two minutes; while an AI agent owns the input (Hands) they are refused instead.
 * 0: send it on; -1: refused (code: "hands" or "sys.badArgument"). */
int  mailkeys_gate(const char *json, size_t len, int agent_input, const char **code);
/* A request that makes a message leave: "send" (now, held for Undo send, scheduled, a test message), "outbox-send-now",
 * "outbox-reschedule" and "invite-respond" (the answer to an invitation is a message to its organizer). Sending is the
 * person's own (docs/HANDS.md: Send is a final control): while an AI agent owns the input it is refused here, whatever
 * control or key of Mail asked for it (the Send button, Ctrl+Enter, a menu row). -1: refused; 0: send it on.
 * "outbox-cancel" is not one: it stops a message. */
int  mail_send_gate(const char *json, size_t len, int agent_input);
int  mail_op_sends(const char *op);
/* Calendar makes mail leave too, without sending any itself: an event with guests, saved to or deleted from a server
 * that schedules (Microsoft Graph, a CalDAV server with implicit scheduling), has the server write to every guest (an
 * invitation, an update, a cancellation). While an AI agent owns the input:
 *  - a request that itself names guests (an "event" or "todo" with a non-empty "att") is refused here: -1;
 *  - every request lord-maild's calendar and contacts code takes (pim.c: the "ev-", "todo-", "cal-", "book-" and
 *    "contact-" prefixes, a later one included) is sent on marked: mail_agent_mark gives the request with "hands":true
 *    as its first key (malloc'd; NULL for any other request). The guests are the stored item's, which only lord-maild
 *    knows, so pim.c judges the item that is written over or removed, in every instance of it (master and overrides)
 *    and whichever request does it: with guests, it answers "hands.refused"; anything else is done as always
 *    (a reminder request never reaches an event at all, nor the reverse: pim.c item_other_kind). The app can't take the mark off: a
 *    request that already has a "hands" key is refused (-1), and a duplicate key is no JSON to lord-maild.
 *  - a mail "delete" is marked the same way (QA Round 15, HC-1 sweep): lord-maild refuses the one that would remove
 *    for good (in the Trash, in an account without one, "permanent"; maild.c), and moves any other to the Trash. */
int  mail_notify_gate(const char *json, size_t len, int agent_input);
char *mail_agent_mark(const char *json, size_t len, size_t *out_len);

enum { MAILKEYS_G_SIGN = 1, MAILKEYS_G_ENCRYPT = 2, MAILKEYS_G_DECRYPT = 4, MAILKEYS_G_CREATE = 8 };
/* uses one grant of acct for what (one MAILKEYS_G_*): 1 when there was one (mailgate.c) */
int  mailkeys_take_grant(const char *acct, int what);
int  mailkeys_acct_ok(const char *acct);      /* an account id as the accounts file has them */

#endif
