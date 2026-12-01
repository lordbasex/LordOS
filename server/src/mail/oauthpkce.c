/* oauthpkce.c — see oauthpkce.h. */
#include "oauthpkce.h"
#include "oauth.h"
#include "../pkg/crypto.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <sys/random.h>

void oauth_b64url(const uint8_t *in, size_t n, char *out) {
    static const char T[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    size_t k = 0;
    for (size_t i = 0; i < n; i += 3) {
        unsigned v = (unsigned)in[i] << 16 | (i + 1 < n ? (unsigned)in[i + 1] << 8 : 0) | (i + 2 < n ? in[i + 2] : 0);
        out[k++] = T[v >> 18 & 63];
        out[k++] = T[v >> 12 & 63];
        if (i + 1 < n) out[k++] = T[v >> 6 & 63];
        if (i + 2 < n) out[k++] = T[v & 63];
    }
    out[k] = 0;
}

static int unreserved(const char *s, size_t lo, size_t hi) {
    size_t n = strlen(s);
    if (n < lo || n > hi) return 0;
    for (size_t i = 0; i < n; i++) if (!isalnum((unsigned char)s[i]) && !strchr("-._~", s[i])) return 0;
    return 1;
}

int oauth_pkce_challenge(const char *verifier, char out[44]) {
    if (!verifier || !unreserved(verifier, 43, 128)) return -1;
    uint8_t h[32];
    sha256(verifier, strlen(verifier), h);
    oauth_b64url(h, 32, out);
    return 0;
}

int oauth_random43(char out[44]) {
    uint8_t r[32];
    if (getrandom(r, sizeof r, 0) != (ssize_t)sizeof r) return -1;
    oauth_b64url(r, sizeof r, out);
    explicit_bzero(r, sizeof r);
    return 0;
}

int oauth_redirect_uri(char *out, size_t cap, int port) {
    if (port < 1024 || port > 65535) return -1;
    int n = snprintf(out, cap, "http://localhost:%d", port);
    return n > 0 && (size_t)n < cap ? 0 : -1;
}

int oauth_authorize_url(char *out, size_t cap, int port, const char *state, const char *challenge, const char *login_hint) {
    return oauth_authorize_url_graph(out, cap, port, state, challenge, login_hint, 0);
}

int oauth_authorize_url_graph(char *out, size_t cap, int port, const char *state, const char *challenge, const char *login_hint, int graph) {
    char redir[40];
    if (!cap || oauth_redirect_uri(redir, sizeof redir, port) || !state || !unreserved(state, 16, 128) || !challenge || !unreserved(challenge, 43, 43)) return -1;
    if (login_hint) {
        size_t n = strlen(login_hint);
        if (n > 254 || !strchr(login_hint, '@')) login_hint = NULL;
        for (size_t i = 0; login_hint && i < n; i++) if ((unsigned char)login_hint[i] <= 0x20 || login_hint[i] == 0x7f) login_hint = NULL;
    }
    int n = snprintf(out, cap, "https://" OAUTH_MS_HOST OAUTH_MS_AUTH_PATH "?client_id=" OAUTH_MS_CLIENT_ID "&response_type=code&redirect_uri=");
    if (n <= 0 || (size_t)n >= cap) return -1;
    if (oauth_pct(out, cap, redir)) return -1;
    size_t k = strlen(out);
    if ((size_t)snprintf(out + k, cap - k, "&response_mode=query&scope=") >= cap - k) return -1;
    if (oauth_pct(out, cap, graph ? OAUTH_MS_SCOPES " " OAUTH_MS_GRAPH_RES : OAUTH_MS_SCOPES)) return -1;
    k = strlen(out);
    if ((size_t)snprintf(out + k, cap - k, "&state=%s&code_challenge=%s&code_challenge_method=S256&prompt=select_account", state, challenge) >= cap - k) return -1;
    if (login_hint) {
        k = strlen(out);
        if ((size_t)snprintf(out + k, cap - k, "&login_hint=") >= cap - k || oauth_pct(out, cap, login_hint)) return -1;
    }
    return 0;
}

int oauth_ct_equal(const char *a, const char *b) {
    if (!a || !b) return 0;
    size_t n = strlen(a);
    if (n != strlen(b)) return 0;
    unsigned char d = 0;
    for (size_t i = 0; i < n; i++) d |= (unsigned char)(a[i] ^ b[i]);
    return d == 0;
}
