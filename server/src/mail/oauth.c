/* oauth.c — see oauth.h. */
#include "oauth.h"
#include "../sec/json.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static void wipe_free(char *s, size_t n) { if (s) { explicit_bzero(s, n); free(s); } }

char *oauth_b64(const unsigned char *in, size_t n, size_t *olen) {
    static const char T[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    if (n > ((size_t)1 << 28)) return NULL;
    size_t ol = (n + 2) / 3 * 4;
    char *o = malloc(ol + 1);
    if (!o) return NULL;
    size_t k = 0;
    for (size_t i = 0; i < n; i += 3) {
        unsigned v = (unsigned)in[i] << 16 | (i + 1 < n ? (unsigned)in[i + 1] << 8 : 0) | (i + 2 < n ? in[i + 2] : 0);
        o[k++] = T[v >> 18 & 63];
        o[k++] = T[v >> 12 & 63];
        o[k++] = i + 1 < n ? T[v >> 6 & 63] : '=';
        o[k++] = i + 2 < n ? T[v & 63] : '=';
    }
    o[k] = 0;
    if (olen) *olen = k;
    return o;
}

static int b64v(int c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+' || c == '-') return 62;
    if (c == '/' || c == '_') return 63;
    return -1;
}

long oauth_unb64(const char *in, size_t n, char *out, size_t cap) {
    if (!cap) return -1;
    unsigned acc = 0;
    int bits = 0;
    size_t k = 0, i = 0;
    for (; i < n && in[i] != '='; i++) {
        int v = b64v((unsigned char)in[i]);
        if (v < 0) return -1;
        acc = (acc << 6) | (unsigned)v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            if (k + 1 >= cap) return -1;
            out[k++] = (char)(acc >> bits & 0xff);
        }
    }
    for (; i < n; i++) if (in[i] != '=') return -1;          /* only padding after the first '=' */
    out[k] = 0;
    return (long)k;
}

/* no control characters, no spaces, no DEL: what a token or an address can hold here */
static int clean(const char *s, size_t max) {
    size_t n = s ? strlen(s) : 0;
    if (!n || n > max) return 0;
    for (size_t i = 0; i < n; i++) { unsigned char c = (unsigned char)s[i]; if (c <= 0x20 || c == 0x7f) return 0; }
    return 1;
}

char *xoauth2_blob(const char *user, const char *token, size_t *olen) {
    if (!clean(user, 320) || !clean(token, OAUTH_TOKEN_MAX)) return NULL;
    size_t ul = strlen(user), tl = strlen(token), n = 5 + ul + 1 + 12 + tl + 2;
    char *raw = malloc(n + 1);
    if (!raw) return NULL;
    size_t k = 0;
    memcpy(raw + k, "user=", 5); k += 5;
    memcpy(raw + k, user, ul); k += ul;
    raw[k++] = 1;
    memcpy(raw + k, "auth=Bearer ", 12); k += 12;
    memcpy(raw + k, token, tl); k += tl;
    raw[k++] = 1;
    raw[k++] = 1;
    char *b = oauth_b64((const unsigned char *)raw, k, olen);
    wipe_free(raw, n + 1);
    return b;
}

static void trim_copy(char *out, size_t cap, const char *s) {
    if (!cap) return;
    snprintf(out, cap, "%s", s ? s : "");
    for (char *p = out; *p; p++) if (*p == '\r' || *p == '\n') { *p = 0; break; }
}

/* the server's error continuation, decoded (base64 JSON), printable ASCII only */
static void cont_error(const char *payload, char *errjson, size_t ecap) {
    if (!errjson || !ecap) return;
    errjson[0] = 0;
    while (*payload == ' ') payload++;
    size_t n = strcspn(payload, "\r\n");
    char tmp[1024];
    long l = oauth_unb64(payload, n, tmp, sizeof tmp);
    if (l <= 0) return;
    size_t k = 0;
    for (long i = 0; i < l && k + 1 < ecap; i++) { unsigned char c = (unsigned char)tmp[i]; errjson[k++] = c >= 0x20 && c < 0x7f ? (char)c : '?'; }
    errjson[k] = 0;
}

int xo_imap(XoIo *io, const char *tag, int sasl_ir, const char *blob, char *text, size_t tcap, char *errjson, size_t ecap) {
    if (text && tcap) text[0] = 0;
    if (errjson && ecap) errjson[0] = 0;
    size_t tl = strlen(tag), bl = strlen(blob);
    char head[64];
    int hl = snprintf(head, sizeof head, "%s AUTHENTICATE XOAUTH2%s", tag, sasl_ir ? " " : "\r\n");
    if (hl <= 0 || (size_t)hl >= sizeof head || io->send(io->u, head, (size_t)hl)) return -1;
    int sent = 0;
    if (sasl_ir) { if (io->send(io->u, blob, bl) || io->send(io->u, "\r\n", 2)) return -1; sent = 1; }
    int conts = 0;
    for (int n = 0; n < 200; n++) {
        size_t ll;
        char *l = io->line(io->u, &ll);
        if (!l) return -1;
        if (l[0] == '+') {
            int r = 0;
            if (++conts > 2) r = -1;                            /* a server that keeps asking */
            else if (!sent) { r = io->send(io->u, blob, bl) || io->send(io->u, "\r\n", 2) ? -1 : 0; sent = 1; }
            else { cont_error(l + 1, errjson, ecap); r = io->send(io->u, "\r\n", 2) ? -1 : 0; }
            free(l);
            if (r) return -1;
            continue;
        }
        if (ll > tl && !strncmp(l, tag, tl) && l[tl] == ' ') {
            const char *st = l + tl + 1;
            int r = !strncasecmp(st, "OK", 2) ? 0 : 1;
            trim_copy(text, tcap, st);
            free(l);
            return r;
        }
        free(l);                                                /* untagged ("* CAPABILITY …") */
    }
    return -1;
}

/* one SMTP reply (multi-line: "250-…" until "250 …"): its code, its last line's text */
static int smtp_reply(XoIo *io, char *text, size_t tcap) {
    for (int n = 0; n < 100; n++) {
        size_t ll;
        char *l = io->line(io->u, &ll);
        if (!l) return -1;
        if (ll < 3 || !isdigit((unsigned char)l[0]) || !isdigit((unsigned char)l[1]) || !isdigit((unsigned char)l[2])) { free(l); return -1; }
        int code = (l[0] - '0') * 100 + (l[1] - '0') * 10 + (l[2] - '0');
        int more = ll > 3 && l[3] == '-';
        if (!more) { trim_copy(text, tcap, ll > 4 ? l + 4 : ""); free(l); return code; }
        free(l);
    }
    return -1;
}

int xo_smtp(XoIo *io, const char *blob, char *text, size_t tcap, char *errjson, size_t ecap) {
    if (text && tcap) text[0] = 0;
    if (errjson && ecap) errjson[0] = 0;
    if (io->send(io->u, "AUTH XOAUTH2 ", 13) || io->send(io->u, blob, strlen(blob)) || io->send(io->u, "\r\n", 2)) return -1;
    int code = smtp_reply(io, text, tcap);
    if (code == 334) {
        cont_error(text, errjson, ecap);
        if (io->send(io->u, "\r\n", 2)) return -1;
        code = smtp_reply(io, text, tcap);
    }
    if (code < 0) return -1;
    return code == 235 ? 0 : 1;
}

/* ---- the token endpoint ---- */

static char *tok_dup(const char *s) {
    if (!clean(s, OAUTH_TOKEN_MAX)) return NULL;
    return strdup(s);
}

static void find_aadsts(const char *s, char out[16]) {
    const char *p = s ? strstr(s, "AADSTS") : NULL;
    if (!p) return;
    size_t k = 0;
    char tmp[16] = "AADSTS";
    k = 6;
    for (p += 6; isdigit((unsigned char)*p) && k < 14; p++) tmp[k++] = *p;
    tmp[k] = 0;
    if (k > 6) memcpy(out, tmp, k + 1);
}

int oauth_parse_token(const char *json, size_t len, OauthTok *t) {
    memset(t, 0, sizeof *t);
    t->expires_in = 3600;
    JDoc d;
    if (!json || !len || len > 256 * 1024 || json_parse(json, len, &d, NULL, 0)) return -1;
    int r = -1;
    if (!d.root || d.root->type != J_OBJ) goto out;
    const char *e = json_str(d.root, "error");
    if (e) {
        size_t k = 0;
        for (const char *p = e; *p && k + 1 < sizeof t->error; p++) if (islower((unsigned char)*p) || *p == '_' || isdigit((unsigned char)*p)) t->error[k++] = *p;
        t->error[k] = 0;
        if (!t->error[0]) snprintf(t->error, sizeof t->error, "error");
        find_aadsts(json_str(d.root, "error_description"), t->aadsts);
        const JVal *codes = json_get(d.root, "error_codes");
        if (!t->aadsts[0] && codes && codes->type == J_ARR && codes->kid && codes->kid->type == J_NUM && codes->kid->num > 0 && codes->kid->num < 1e9)
            snprintf(t->aadsts, sizeof t->aadsts, "AADSTS%ld", (long)codes->kid->num);
        r = 1;
        goto out;
    }
    const char *a = json_str(d.root, "access_token"), *rt = json_str(d.root, "refresh_token"), *tt = json_str(d.root, "token_type");
    if (!a || (tt && strcasecmp(tt, "Bearer"))) goto out;
    t->access = tok_dup(a);
    if (!t->access) goto out;
    if (rt) { t->refresh = tok_dup(rt); if (!t->refresh) { oauth_tok_free(t); t->expires_in = 3600; goto out; } }
    const JVal *ex = json_get(d.root, "expires_in");
    double v = -1;
    if (ex && ex->type == J_NUM) v = ex->num;
    else if (ex && ex->type == J_STR) { char *end; v = strtod(ex->str, &end); if (end == ex->str || *end) v = -1; }
    if (v >= 60 && v <= 30 * 86400.0) t->expires_in = (long)v;
    r = 0;
out:
    json_free(&d);
    return r;
}

void oauth_tok_free(OauthTok *t) {
    if (t->access) wipe_free(t->access, strlen(t->access));
    if (t->refresh) wipe_free(t->refresh, strlen(t->refresh));
    t->access = t->refresh = NULL;
}

const char *oauth_error_kind(const char *error, const char *aadsts) {
    static const char *const admin_codes[] = { "AADSTS65001", "AADSTS90094", "AADSTS90095", "AADSTS65004" };
    if (aadsts) for (size_t i = 0; i < sizeof admin_codes / sizeof admin_codes[0]; i++) if (!strcmp(aadsts, admin_codes[i])) return !strcmp(aadsts, "AADSTS65004") ? "denied" : "admin";
    if (!error || !*error) return "error";
    if (!strcmp(error, "consent_required") || !strcmp(error, "admin_consent_required")) return "admin";
    if (!strcmp(error, "access_denied")) return "denied";
    if (!strcmp(error, "invalid_grant") || !strcmp(error, "login_required")) return "signin";
    return "error";
}

int oauth_pct(char *out, size_t cap, const char *s) {
    size_t k = strlen(out);
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        if (isalnum(*p) || *p == '-' || *p == '.' || *p == '_' || *p == '~') { if (k + 1 >= cap) return -1; out[k++] = (char)*p; }
        else { if (k + 3 >= cap) return -1; snprintf(out + k, 4, "%%%02X", *p); k += 3; }
    }
    out[k] = 0;
    return 0;
}

/* "k=v&k=v…" from pairs (NULL-terminated), every value percent-encoded */
static char *form(const char *const *kv, size_t *olen) {
    size_t cap = 64;
    for (size_t i = 0; kv[i]; i += 2) cap += strlen(kv[i]) + 2 + 3 * strlen(kv[i + 1]);
    char *b = calloc(1, cap);
    if (!b) return NULL;
    for (size_t i = 0; kv[i]; i += 2) {
        size_t k = strlen(b);
        snprintf(b + k, cap - k, "%s%s=", i ? "&" : "", kv[i]);
        if (oauth_pct(b, cap, kv[i + 1])) { wipe_free(b, cap); return NULL; }
    }
    if (olen) *olen = strlen(b);
    return b;
}

char *oauth_form_code(const char *code, const char *verifier, const char *redirect, size_t *olen) {
    if (!clean(code, OAUTH_CODE_MAX) || !clean(verifier, 128) || !clean(redirect, 128)) return NULL;
    const char *kv[] = { "client_id", OAUTH_MS_CLIENT_ID, "grant_type", "authorization_code", "code", code, "redirect_uri", redirect,
                         "code_verifier", verifier, "scope", OAUTH_MS_SCOPES, NULL };
    return form(kv, olen);
}

char *oauth_form_refresh(const char *refresh, size_t *olen) {
    if (!clean(refresh, OAUTH_TOKEN_MAX)) return NULL;
    const char *kv[] = { "client_id", OAUTH_MS_CLIENT_ID, "grant_type", "refresh_token", "refresh_token", refresh, "scope", OAUTH_MS_SCOPES, NULL };
    return form(kv, olen);
}

char *oauth_form_refresh_graph(const char *refresh, size_t *olen) {
    if (!clean(refresh, OAUTH_TOKEN_MAX)) return NULL;
    const char *kv[] = { "client_id", OAUTH_MS_CLIENT_ID, "grant_type", "refresh_token", "refresh_token", refresh, "scope", OAUTH_MS_GRAPH_SCOPES, NULL };
    return form(kv, olen);
}

/* ---- where the token may go (oauth.h) ---- */

static const struct { int smtp; const char *host; int port, tls; } MS_SERVERS[] = {
    { 0, "outlook.office365.com", 993, OAUTH_TLS_SSL },
    { 1, "smtp-mail.outlook.com", 587, OAUTH_TLS_STARTTLS },
    { 1, "smtp.office365.com", 587, OAUTH_TLS_STARTTLS },
};

int oauth_ms_server_ok(int smtp, const char *host, int port, int tls) {
    if (!host) return 0;
    for (size_t i = 0; i < sizeof MS_SERVERS / sizeof MS_SERVERS[0]; i++)
        if (MS_SERVERS[i].smtp == !!smtp && MS_SERVERS[i].port == port && MS_SERVERS[i].tls == tls && !strcasecmp(MS_SERVERS[i].host, host))
            return 1;
    return 0;
}

int oauth_tls_of(const char *security) {
    if (!security || !strcmp(security, "ssl")) return OAUTH_TLS_SSL;
    if (!strcmp(security, "starttls")) return OAUTH_TLS_STARTTLS;
    return !strcmp(security, "none") ? OAUTH_TLS_NONE : OAUTH_TLS_SSL;     /* lord-maild reads anything else as ssl */
}

/* host, port and TLS of one server object, with lord-maild's defaults (maild.c server_from) */
static void server_of(const JVal *o, int defport, const char **host, int *port, int *tls) {
    *host = o && o->type == J_OBJ ? json_str(o, "host") : NULL;
    double p = o && o->type == J_OBJ ? json_num(o, "port", defport) : defport;
    *port = p > 0 && p <= 65535 ? (int)p : defport;
    *tls = oauth_tls_of(o && o->type == J_OBJ ? json_str(o, "security") : NULL);
}

int oauth_account_ok(const JVal *a) {
    if (!a || a->type != J_OBJ) return 0;
    const char *au = json_str(a, "auth");
    if (!au || strcmp(au, "oauth2")) return 1;
    const char *kind = json_str(a, "kind"), *op = json_str(a, "oauth");
    if ((kind && strcmp(kind, "mail")) || !op || strcmp(op, "microsoft")) return 0;
    const char *h;
    int port, tls;
    server_of(json_get(a, "imap"), 993, &h, &port, &tls);
    if (!oauth_ms_server_ok(0, h, port, tls)) return 0;
    server_of(json_get(a, "smtp"), 465, &h, &port, &tls);
    if (!oauth_ms_server_ok(1, h, port, tls)) return 0;
    /* a certificate trusted by hand would let another server pass the check */
    const JVal *trust = json_get(a, "trust");
    const char *ti = json_str(trust, "imap"), *ts = json_str(trust, "smtp");
    if ((ti && *ti) || (ts && *ts)) return 0;
    return 1;
}

int oauth_binding(const JVal *a, char *out, size_t cap) {
    if (!a || a->type != J_OBJ || !cap) return -1;
    const char *u = json_str(a, "user"), *ih, *sh;
    int ip, it, sp, st;
    server_of(json_get(a, "imap"), 993, &ih, &ip, &it);
    server_of(json_get(a, "smtp"), 465, &sh, &sp, &st);
    int n = snprintf(out, cap, "%s\n%s:%d:%d\n%s:%d:%d", u ? u : "", ih ? ih : "", ip, it, sh ? sh : "", sp, st);
    return n < 0 || (size_t)n >= cap ? -1 : 0;
}
