/* mailoauth.h — lord-server's side of Mail's Microsoft sign-in (docs/MAIL.md "OAuth"; AGENTS.md, lord-oauthcb,
 * approved by the maintainer on 2026-11-29). A closed action: Mail asks "start Microsoft sign-in for account X" and
 * nothing else; it never passes a URL, a host, a port or a path.
 *
 *   mail_oauth_start(acct, text)   the account must be in the accounts file with auth "oauth2" and oauth "microsoft".
 *                                  Starts lord-oauthcb (fixed path next to lord-server), makes a fresh state and PKCE
 *                                  verifier, builds the authorize address from fixed constants (oauthpkce.h) and opens
 *                                  it in the person's default browser (RFC 8252: never a web view of ours). A thread
 *                                  waits for the helper's answer (5 minutes), compares the state in constant time and
 *                                  hands the code and the verifier to lord-maild (MQ_OAUTH), which exchanges them.
 *                                  text: the page the browser shows at the end (already translated by Mail).
 *                                  Events {"ev":"oauth","acct","phase":"browser"|"exchanging"|"error"|"cancelled",
 *                                  "error"?,"code"?} ("done" comes from lord-maild). Called on the main thread.
 *   mail_oauth_cancel(acct)        stops a sign-in in progress (NULL: any)
 *   mail_oauth_reload(acct)        reads the account's refresh token from the keyring again and hands it to lord-maild
 *                                  (after the keyring was unlocked); nothing comes back to JS
 * The verifier, the code and the tokens never reach JS and are never logged; the refresh token lives in Mail's
 * keyring item ("mail:<id>", owner mail) and in lord-maild's memory. Every caller refuses an AI agent's input
 * (Hands) first. */
#ifndef LORD_MAIL_MAILOAUTH_H
#define LORD_MAIL_MAILOAUTH_H

#include <stddef.h>

void mail_oauth_init(void);         /* registers the token hooks with mailc.c (before lord-maild starts) */
/* 0 started; otherwise -1 and err: "account" (not a Microsoft sign-in account), "helper" (lord-oauthcb missing or
 * failed), "browser" (no default browser), "random" */
int  mail_oauth_start(const char *acct, const char *text, char *err, size_t ecap);
void mail_oauth_cancel(const char *acct);
void mail_oauth_reload(const char *acct);

#endif
