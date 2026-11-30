/* mailprivp.c — lord-mailpriv's request and answer lines (mailprivp.h). */
#include "mailprivp.h"
#include "mailsigp.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const JOBS[MP_JOBS] = {
    NULL, "gen-pgp", "import-pgp", "import-smime", "sign-pgp", "sign-smime", "encrypt-pgp", "encrypt-smime",
    "decrypt-pgp", "decrypt-smime", "backup-pgp", "backup-smime", "revoke-pgp", "lookup-pgp", "lookup-smime",
};
static const char *const SIGS[] = { "none", "valid", "unknown", "invalid" };

const char *mailpriv_job_name(int job) { return job > 0 && job < MP_JOBS ? JOBS[job] : NULL; }

int mailpriv_job_of(const char *name) {
    for (int i = 1; name && i < MP_JOBS; i++) if (!strcmp(JOBS[i], name)) return i;
    return 0;
}

int mailpriv_job_needs_key(int job) {
    return job == MP_SIGN_PGP || job == MP_SIGN_SMIME || job == MP_ENCRYPT_PGP || job == MP_ENCRYPT_SMIME || job == MP_DECRYPT_PGP ||
           job == MP_DECRYPT_SMIME || job == MP_BACKUP_PGP || job == MP_BACKUP_SMIME || job == MP_REVOKE_PGP;
}

int mailpriv_job_smime(int job) {
    return job == MP_IMPORT_SMIME || job == MP_SIGN_SMIME || job == MP_ENCRYPT_SMIME || job == MP_DECRYPT_SMIME || job == MP_BACKUP_SMIME ||
           job == MP_LOOKUP_SMIME;
}

void mailpriv_request_line(int job, int64_t now, char *out, size_t cap) {
    snprintf(out, cap, "%s %lld\n", mailpriv_job_name(job) ? mailpriv_job_name(job) : "?", (long long)now);
}

static int digits(const char *s, size_t n) { if (!n || n > 12) return 0; for (size_t i = 0; i < n; i++) if (s[i] < '0' || s[i] > '9') return 0; return 1; }

int mailpriv_request_parse(const char *line, int *job, int64_t *now) {
    const char *sp = strchr(line, ' '), *nl = strchr(line, '\n');
    if (!sp || !nl || nl < sp || nl[1]) return -1;
    char name[24];
    size_t jl = (size_t)(sp - line);
    if (jl >= sizeof name) return -1;
    memcpy(name, line, jl);
    name[jl] = 0;
    *job = mailpriv_job_of(name);
    if (!*job || !digits(sp + 1, (size_t)(nl - sp - 1))) return -1;
    *now = strtoll(sp + 1, NULL, 10);
    return 0;
}

static int hex_ok(const char *s, size_t n) { for (size_t i = 0; i < n; i++) if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return 0; return 1; }
static int reason_ok(const char *s, size_t n) { if (!n || n > 31) return 0; for (size_t i = 0; i < n; i++) if (!((s[i] >= 'a' && s[i] <= 'z') || s[i] == '-')) return 0; return 1; }

void mailpriv_answer_line(const MailPrivAnswer *a, char *out, size_t cap) {
    switch (a->type) {
    case MPA_KEY:
        snprintf(out, cap, "key %s %s %lld %lld %s\n", a->smime ? "smime" : "pgp", a->id, (long long)a->created, (long long)a->expires,
                 a->email[0] ? a->email : "-");
        break;
    case MPA_OK: snprintf(out, cap, "ok\n"); break;
    case MPA_DEC: snprintf(out, cap, "dec %s %s %s\n", SIGS[a->sig >= 0 && a->sig <= 3 ? a->sig : 0], a->who[0] ? a->who : "-", a->email[0] ? a->email : "-"); break;
    case MPA_HAS: snprintf(out, cap, "has %s\n", a->has); break;
    default: snprintf(out, cap, "error %s\n", reason_ok(a->reason, strlen(a->reason)) ? a->reason : "internal"); break;
    }
}

/* the words of line (exactly n of them, single spaces, then "\n"); 0 ok */
static int words(const char *line, size_t len, char w[][260], int n) {
    if (!len || line[len - 1] != '\n' || memchr(line, 0, len)) return -1;
    size_t i = 0;
    for (int k = 0; k < n; k++) {
        size_t s = i;
        while (i < len - 1 && line[i] != ' ') i++;
        if (i == s || i - s >= 260) return -1;
        memcpy(w[k], line + s, i - s);
        w[k][i - s] = 0;
        if (k < n - 1) { if (i >= len - 1 || line[i] != ' ') return -1; i++; }
    }
    return i == len - 1 ? 0 : -1;
}

int mailpriv_answer_parse(const char *line, size_t n, MailPrivAnswer *a) {
    memset(a, 0, sizeof *a);
    char w[6][260];
    if (n > MAILPRIV_LINE_MAX) return -1;
    if (!words(line, n, w, 1) && !strcmp(w[0], "ok")) { a->type = MPA_OK; return 0; }
    if (!words(line, n, w, 2)) {
        if (!strcmp(w[0], "error") && reason_ok(w[1], strlen(w[1]))) { a->type = MPA_ERROR; snprintf(a->reason, sizeof a->reason, "%s", w[1]); return 0; }
        if (!strcmp(w[0], "has")) {
            size_t l = strlen(w[1]);
            if (!l || l > MAILPRIV_ADDRS_MAX || strspn(w[1], "01") != l) return -1;
            a->type = MPA_HAS;
            memcpy(a->has, w[1], l + 1);
            return 0;
        }
        return -1;
    }
    if (!words(line, n, w, 4) && !strcmp(w[0], "dec")) {
        int s = -1;
        for (int i = 0; i < 4; i++) if (!strcmp(w[1], SIGS[i])) s = i;
        if (s < 0) return -1;
        if (strcmp(w[2], "-")) { if (strlen(w[2]) != 40 || !hex_ok(w[2], 40) || s == MPS_NONE) return -1; memcpy(a->who, w[2], 41); }
        if (strcmp(w[3], "-")) {
            char e[256];
            if (s != MPS_VALID || !mailsig_email_norm(w[3], e, sizeof e) || strcmp(e, w[3])) return -1;
            snprintf(a->email, sizeof a->email, "%s", e);
        }
        a->type = MPA_DEC;
        a->sig = s;
        return 0;
    }
    if (!words(line, n, w, 6) && !strcmp(w[0], "key")) {
        if (!strcmp(w[1], "smime")) a->smime = 1; else if (strcmp(w[1], "pgp")) return -1;
        size_t il = strlen(w[2]);
        if (il != (a->smime ? 64u : 40u) || !hex_ok(w[2], il)) return -1;
        if (!digits(w[3], strlen(w[3])) || !digits(w[4], strlen(w[4]))) return -1;
        if (strcmp(w[5], "-")) { char e[256]; if (!mailsig_email_norm(w[5], e, sizeof e) || strcmp(e, w[5])) return -1; snprintf(a->email, sizeof a->email, "%s", e); }
        a->type = MPA_KEY;
        memcpy(a->id, w[2], il + 1);
        a->created = strtoll(w[3], NULL, 10);
        a->expires = strtoll(w[4], NULL, 10);
        return 0;
    }
    return -1;
}

void mailpriv_answer_json(const MailPrivAnswer *a, char *out, size_t cap) {
    switch (a->type) {
    case MPA_KEY:
        snprintf(out, cap, "{\"kind\":\"%s\",\"id\":\"%s\",\"created\":%lld,\"expires\":%lld,\"email\":\"%s\"}", a->smime ? "smime" : "pgp",
                 a->id, (long long)a->created, (long long)a->expires, a->email);
        break;
    case MPA_OK: snprintf(out, cap, "{\"ok\":true}"); break;
    case MPA_DEC: snprintf(out, cap, "{\"ok\":true,\"sig\":\"%s\",\"who\":\"%s\",\"email\":\"%s\"}", SIGS[a->sig], a->who, a->email); break;
    case MPA_HAS: snprintf(out, cap, "{\"has\":\"%s\"}", a->has); break;
    default: snprintf(out, cap, "{\"error\":\"%s\"}", a->reason[0] ? a->reason : "helper"); break;
    }
}
