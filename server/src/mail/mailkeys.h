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

enum { MAILKEYS_G_SIGN = 1, MAILKEYS_G_ENCRYPT = 2, MAILKEYS_G_DECRYPT = 4, MAILKEYS_G_CREATE = 8 };
/* uses one grant of acct for what (one MAILKEYS_G_*): 1 when there was one (mailgate.c) */
int  mailkeys_take_grant(const char *acct, int what);
int  mailkeys_acct_ok(const char *acct);      /* an account id as the accounts file has them */

#endif
