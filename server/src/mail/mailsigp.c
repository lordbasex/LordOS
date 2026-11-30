/* mailsigp.c — the request and answer lines of lord-mailsig (mailsigp.h). */
#include "mailsigp.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const KIND[] = { "", "pgp", "smime" };
static const char *const MODE[] = { "", "detached", "clear", "opaque" };
static const char *const STATUS[] = { "", "valid", "unknown", "invalid", "error" };

int mailsig_email_norm(const char *in, char *out, size_t cap) {
    if (!cap) return 0;
    out[0] = 0;
    size_t n = in ? strlen(in) : 0;
    if (!n || n > 254 || n >= cap) return 0;
    int at = 0;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)in[i];
        if (c == '@') at++;
        else if (!(isalnum(c) || c == '.' || c == '_' || c == '%' || c == '+' || c == '-')) { out[0] = 0; return 0; }
        out[i] = (char)tolower(c);
    }
    out[n] = 0;
    if (at != 1 || out[0] == '@' || out[n - 1] == '@') { out[0] = 0; return 0; }
    return 1;
}

int mailsig_request_parse(const char *line, int *kind, int *mode, int64_t *now, char *from, size_t fcap) {
    char k[8], m[10], f[260];
    long long t;
    char extra;
    if (!line || sscanf(line, "%7s %9s %lld %259s%c", k, m, &t, f, &extra) != 5 || extra != '\n') return -1;
    *kind = !strcmp(k, "pgp") ? MAILSIG_PGP : !strcmp(k, "smime") ? MAILSIG_SMIME : 0;
    *mode = !strcmp(m, "detached") ? MAILSIG_DETACHED : !strcmp(m, "clear") ? MAILSIG_CLEAR : !strcmp(m, "opaque") ? MAILSIG_OPAQUE : 0;
    if (!*kind || !*mode || t <= 0) return -1;
    if (*kind == MAILSIG_SMIME && *mode == MAILSIG_CLEAR) return -1;
    if (*kind == MAILSIG_PGP && *mode == MAILSIG_OPAQUE) return -1;
    if (strcmp(f, "-") && !mailsig_email_norm(f, from, fcap)) return -1;
    if (!strcmp(f, "-") && fcap) from[0] = 0;
    *now = t;
    return 0;
}

void mailsig_request_line(int kind, int mode, int64_t now, const char *from, char *out, size_t cap) {
    char f[256];
    snprintf(out, cap, "%s %s %lld %s\n", KIND[kind == MAILSIG_SMIME ? 2 : 1], MODE[mode >= 1 && mode <= 3 ? mode : 1], (long long)now,
             mailsig_email_norm(from, f, sizeof f) ? f : "-");
}

static int hexid(const char *s) {
    size_t n = strlen(s);
    if (n != 40 && n != 64) return 0;
    for (size_t i = 0; i < n; i++) if (!isdigit((unsigned char)s[i]) && !(s[i] >= 'a' && s[i] <= 'f')) return 0;
    return 1;
}

static int email_ok(const char *s) {
    size_t n = strlen(s);
    if (!n || n > 254 || !strchr(s, '@')) return 0;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (!(isalnum(c) || c == '.' || c == '_' || c == '%' || c == '+' || c == '-' || c == '@')) return 0;
    }
    return 1;
}

static int reason_ok(const char *s) {
    size_t n = strlen(s);
    if (!n || n > 31) return 0;
    for (size_t i = 0; i < n; i++) if (!(s[i] >= 'a' && s[i] <= 'z') && s[i] != '-') return 0;
    return 1;
}

void mailsig_answer_line(const MailSigAnswer *a, char *out, size_t cap) {
    if (a->status == MAILSIG_VALID || a->status == MAILSIG_UNKNOWN) {
        snprintf(out, cap, "%s %s %s %s\n", STATUS[a->status], KIND[a->kind == MAILSIG_SMIME ? 2 : 1], hexid(a->id) ? a->id : "-",
                 email_ok(a->email) ? a->email : "-");
    } else snprintf(out, cap, "%s %s\n", STATUS[a->status == MAILSIG_INVALID ? 3 : 4], reason_ok(a->reason) ? a->reason : "unknown");
}

int mailsig_answer_parse(const char *line, size_t n, MailSigAnswer *a) {
    memset(a, 0, sizeof *a);
    if (!line || n < 2 || n > MAILSIG_LINE_MAX || line[n - 1] != '\n' || memchr(line, '\n', n - 1) || memchr(line, 0, n)) return -1;
    char buf[MAILSIG_LINE_MAX + 1];
    memcpy(buf, line, n - 1);
    buf[n - 1] = 0;
    char *w[5];
    int nw = 0;
    for (char *p = buf, *t; nw < 5 && (t = strsep(&p, " ")); ) w[nw++] = t;
    if (nw < 2) return -1;
    for (int i = 0; i < nw; i++) if (!*w[i]) return -1;
    for (int s = 1; s <= 4; s++) if (!strcmp(w[0], STATUS[s])) a->status = s;
    if (!a->status) return -1;
    if (a->status == MAILSIG_VALID || a->status == MAILSIG_UNKNOWN) {
        if (nw != 4) return -1;
        a->kind = !strcmp(w[1], "pgp") ? MAILSIG_PGP : !strcmp(w[1], "smime") ? MAILSIG_SMIME : 0;
        if (!a->kind) return -1;
        if (strcmp(w[2], "-")) { if (!hexid(w[2])) return -1; snprintf(a->id, sizeof a->id, "%s", w[2]); }
        if (a->kind == MAILSIG_PGP && a->id[0] && strlen(a->id) != 40) return -1;
        if (a->kind == MAILSIG_SMIME && a->id[0] && strlen(a->id) != 64) return -1;
        if (strcmp(w[3], "-")) { if (!email_ok(w[3])) return -1; snprintf(a->email, sizeof a->email, "%s", w[3]); }
        if (a->status == MAILSIG_VALID && !a->id[0]) return -1;
        return 0;
    }
    if (nw != 2 || !reason_ok(w[1])) return -1;
    snprintf(a->reason, sizeof a->reason, "%s", w[1]);
    return 0;
}

void mailsig_answer_json(const MailSigAnswer *a, char *out, size_t cap) {
    snprintf(out, cap, "{\"status\":\"%s\",\"kind\":\"%s\",\"id\":\"%s\",\"email\":\"%s\",\"reason\":\"%s\"}",
             STATUS[a->status >= 1 && a->status <= 4 ? a->status : 4], a->kind == MAILSIG_SMIME ? "smime" : a->kind == MAILSIG_PGP ? "pgp" : "",
             hexid(a->id) ? a->id : "", email_ok(a->email) ? a->email : "", reason_ok(a->reason) ? a->reason : "");
}

char *mailsig_crlf(const char *data, size_t len, size_t *olen) {
    size_t extra = 0;
    for (size_t i = 0; i < len; i++) if (data[i] == '\n' && (!i || data[i - 1] != '\r')) extra++;
    char *o = malloc(len + extra + 1);
    if (!o) return NULL;
    size_t k = 0;
    for (size_t i = 0; i < len; i++) {
        if (data[i] == '\n' && (!i || data[i - 1] != '\r')) o[k++] = '\r';
        o[k++] = data[i];
    }
    o[k] = 0;
    *olen = k;
    return o;
}
