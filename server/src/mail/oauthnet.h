/* oauthnet.h — one call to the token endpoint over a connection lord-maild already has (TLS started by the caller):
 * POST the form body, read at most 256 KB within 30 s, parse it (oauth.h). Tested against a fake token server over a
 * socketpair (build/mailnet-test). */
#ifndef LORD_MAIL_OAUTHNET_H
#define LORD_MAIL_OAUTHNET_H

#include <stddef.h>
#include "net.h"
#include "oauth.h"

/* 0 tokens in t, 1 an error answer (t->error, t->aadsts), -1 transport or a malformed answer (err says which) */
int oauth_token_http(Conn *c, const char *host, const char *path, const char *body, size_t blen, OauthTok *t, char *err, size_t ecap);

#endif
