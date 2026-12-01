/* oauthpkce.h — lord-server's half of Mail's Microsoft sign-in (docs/MAIL.md, "OAuth"): PKCE S256 (RFC 7636), the
 * state, the loopback redirect address and the authorize address, all built here from fixed constants (oauth.h) and
 * random bytes; JS never supplies a URL, a host or a port. Pure code (SHA-256 from pkg/crypto.c), tested by mail-test. */
#ifndef LORD_MAIL_OAUTHPKCE_H
#define LORD_MAIL_OAUTHPKCE_H

#include <stddef.h>
#include <stdint.h>

/* base64url without padding of n bytes into out (at least 4*ceil(n/3)+1 bytes) */
void oauth_b64url(const uint8_t *in, size_t n, char *out);
/* challenge = base64url(SHA-256(verifier)): 43 characters + NUL. -1 if the verifier isn't 43..128 unreserved characters. */
int  oauth_pkce_challenge(const char *verifier, char out[44]);
/* a fresh verifier (32 random bytes → 43 characters) or state; -1 if the kernel gave no random bytes */
int  oauth_random43(char out[44]);
/* "http://localhost:<port>" — the registered redirect is "http://localhost" (no path): Entra ignores the port of a
 * localhost redirect and matches the rest exactly, so no path is added. -1 for a port out of range. */
int  oauth_redirect_uri(char *out, size_t cap, int port);
/* The authorize address (Microsoft, "common"): client id, response_type=code, the redirect, response_mode=query, the
 * scopes, state, code_challenge (S256), login_hint (optional, the address typed in Mail), prompt=select_account.
 * -1 if something is invalid or it doesn't fit. */
int  oauth_authorize_url(char *out, size_t cap, int port, const char *state, const char *challenge, const char *login_hint);
/* the same; graph: also ask the person to consent to Graph (OAUTH_MS_GRAPH_SCOPES), for an account with "graph": true */
int  oauth_authorize_url_graph(char *out, size_t cap, int port, const char *state, const char *challenge, const char *login_hint, int graph);
/* constant-time comparison of two NUL-terminated strings (lengths are not secret): 1 equal */
int  oauth_ct_equal(const char *a, const char *b);

#endif
