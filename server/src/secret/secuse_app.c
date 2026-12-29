/* secuse_app.c — see secuse_app.h. */
#include "secuse_app.h"
#include "../sec/json.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define W(n) { n, SUA_WORD, 64 }
#define T(n, max) { n, SUA_TEXT, max }
#define B(n) { n, SUA_BOOL, 0 }

/* THE table. Passwords' are lord-vault's own requests of the same name (vault/vault.c handle_request), with the
 * members apps/passwords sent before; Mail's is the keyring item and lord-maild's "auth" sdk/mail.js sent before. */
static const SuaVerb verbs[] = {
    { "vault.unlock", "passwords", SUA_VAULT, "unlock", { { "password", NULL, 0 }, { "recovery", NULL, 0 }, { "pin", NULL, 0 } }, { W("method"), W("v"), W("anyway") }, 1, NULL },
    { "vault.create", "passwords", SUA_VAULT, "create", { { "password", NULL, 0 }, { "repeat", "password", 0 }, { "pin", NULL, 0 } }, { W("method"), B("newkey") }, 1, NULL },
    { "vault.password-change", "passwords", SUA_VAULT, "password-change", { { "old", NULL, 0 }, { "password", NULL, 0 }, { "repeat", "password", 0 } }, { T("out", 272) }, 0, NULL },
    { "vault.key-pin", "passwords", SUA_VAULT, "key-pin", { { "newPin", NULL, 0 }, { "repeat", "newPin", 0 } }, { { 0 } }, 0, NULL },
    { "vault.slot-add", "passwords", SUA_VAULT, "slot-add", { { "password", NULL, 0 }, { "repeat", "password", 0 }, { "pin", NULL, 0 } }, { W("method"), T("label", 128), B("newkey"), B("new"), T("out", 272) }, 1, NULL },
    { "vault.import", "passwords", SUA_VAULT, "import", { { "password", NULL, 0 } }, { T("name", 255) }, 2, NULL },
    { "vault.import-vault", "passwords", SUA_VAULT, "import-vault", { { "password", NULL, 0 } }, { { 0 } }, 2, ",\"recovery\":\"\"" },
    { "vault.mailkey-backup", "passwords", SUA_VAULT, "mailkey-backup", { { "pass", NULL, 0 }, { "repeat", "pass", 0 } }, { W("eid") }, 1, NULL },
    { "vault.mailkey-import", "passwords", SUA_VAULT, "mailkey-import", { { "pass", NULL, 0 } }, { W("kind") }, 1, NULL },
    { "mail.auth", "mail", SUA_MAIL_AUTH, NULL, { { "password", NULL, 0 } },
      { W("acct"), T("user", 255), T("label", 255), W("strip"), W("alsoAcct"), T("alsoUser", 255), T("alsoLabel", 255) }, 0, NULL },
    { "mail.reauth", "mail", SUA_MAIL_REAUTH, NULL, { { 0 } }, { W("acct"), T("user", 255), W("toAcct"), T("toUser", 255), T("toLabel", 255) }, 0, NULL },
};

int sua_count(void) { return (int)(sizeof verbs / sizeof verbs[0]); }
const SuaVerb *sua_at(int i) { return i >= 0 && i < sua_count() ? &verbs[i] : NULL; }
const SuaVerb *sua_find(const char *verb, const char *app) {
    if (!verb || !app) return NULL;
    for (int i = 0; i < sua_count(); i++) if (!strcmp(verbs[i].verb, verb)) return strcmp(verbs[i].app, app) ? NULL : &verbs[i];
    return NULL;
}

static int secret_index(const SuaVerb *v, const char *name, size_t n) {
    for (int i = 0; i < SUA_FIELDS && v->secret[i].name; i++) if (strlen(v->secret[i].name) == n && !memcmp(v->secret[i].name, name, n)) return i;
    return -1;
}

int sua_handles(const SuaVerb *v, const char *spec, int h[SUA_FIELDS]) {
    if (!v || !spec || !h) return -1;
    for (int i = 0; i < SUA_FIELDS; i++) h[i] = 0;
    if (!spec[0]) return 0;
    for (const char *p = spec;;) {
        const char *eq = strchr(p, '=');
        if (!eq || eq == p) return -1;
        int i = secret_index(v, p, (size_t)(eq - p));
        if (i < 0 || h[i]) return -1;                   /* not this verb's, or named twice */
        long val = 0;
        const char *d = eq + 1;
        if (*d < '1' || *d > '9') return -1;            /* a handle is > 0, in plain digits */
        for (; *d >= '0' && *d <= '9'; d++) { val = val * 10 + (*d - '0'); if (val > 0x3fffffff) return -1; }
        for (int k = 0; k < SUA_FIELDS; k++) if (h[k] == (int)val) return -1;       /* one field, one member */
        h[i] = (int)val;
        if (!*d) return 0;
        if (*d != ',' || !d[1]) return -1;
        p = d + 1;
    }
}

static int word_ok(const char *s, size_t n) {
    if (!n || n > 64) return 0;
    for (size_t i = 0; i < n; i++) if (!((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= '0' && s[i] <= '9') || s[i] == '-')) return 0;
    return 1;
}
static int text_ok(const char *s, size_t n, int max) {
    if (n > (size_t)max || n >= SUA_STR) return 0;
    for (size_t i = 0; i < n; i++) if ((unsigned char)s[i] < 0x20 || s[i] == 0x7f) return 0;
    return 1;
}

int sua_args(const SuaVerb *v, const char *json, size_t len, SuaArgs *out) {
    if (!v || !json || !out || len > SUA_ARGS_MAX) return -1;
    memset(out, 0, sizeof *out);
    JDoc d;
    if (json_parse(json, len, &d, NULL, 0)) return -1;           /* strict: a duplicate member is refused there */
    int ok = d.root && d.root->type == J_OBJ;
    for (const JVal *m = ok ? d.root->kid : NULL; ok && m; m = m->next) {
        const SuaPlain *p = NULL;
        for (int i = 0; i < SUA_PLAIN && v->plain[i].name; i++) if (m->key && !strcmp(m->key, v->plain[i].name)) p = &v->plain[i];
        if (!p || out->n >= SUA_PLAIN) { ok = 0; break; }       /* a member that is not the verb's (a field's name too) */
        if (p->kind == SUA_BOOL) { if (m->type != J_BOOL) ok = 0; else out->m[out->n].yes = m->num != 0; }
        else if (m->type != J_STR || strlen(m->str) != m->len) ok = 0;
        else if (p->kind == SUA_WORD ? !word_ok(m->str, m->len) : !text_ok(m->str, m->len, p->max)) ok = 0;
        else memcpy(out->m[out->n].str, m->str, m->len + 1);
        if (ok) out->m[out->n++].p = p;
    }
    json_free(&d);
    if (!ok) memset(out, 0, sizeof *out);
    return ok ? 0 : -1;
}

const char *sua_arg(const SuaArgs *a, const char *name) {
    for (int i = 0; a && i < a->n; i++) if (!strcmp(a->m[i].p->name, name) && a->m[i].p->kind != SUA_BOOL) return a->m[i].str;
    return NULL;
}

typedef struct { char *out; size_t cap, n; int bad; } Out;
static void put(Out *o, const char *s, size_t n) {
    if (o->bad || n > o->cap - o->n) { o->bad = 1; return; }
    memcpy(o->out + o->n, s, n);
    o->n += n;
}
static void puts_(Out *o, const char *s) { put(o, s, strlen(s)); }
/* the inside of a JSON string: ", \ and control characters escaped; the bytes above 0x7f as they are (UTF-8) */
static void jtext(Out *o, const char *s, size_t n) {
    for (size_t i = 0; i < n; i++) {
        unsigned char ch = (unsigned char)s[i];
        if (ch == '"' || ch == '\\') { char e[2] = { '\\', (char)ch }; put(o, e, 2); }
        else if (ch < 0x20 || ch == 0x7f) { char e[8]; snprintf(e, sizeof e, "\\u%04x", ch); put(o, e, 6); }
        else put(o, (const char *)&ch, 1);
    }
}
static void member(Out *o, const char *name, const char *s, size_t n) {
    puts_(o, ",\"");
    puts_(o, name);
    puts_(o, "\":\"");
    jtext(o, s, n);
    puts_(o, "\"");
}
static int done(const Out *o) { return o->bad ? -1 : (int)o->n; }

int sua_vault_request(const SuaVerb *v, const SuaArgs *a, const char *const *text, const size_t *bytes, char *out, size_t cap) {
    Out o = { out, cap, 0, 0 };
    if (!v || v->dest != SUA_VAULT || !a || !text || !bytes || !out) return -1;
    puts_(&o, "{\"op\":\"");
    puts_(&o, v->op);
    puts_(&o, "\"");
    for (int i = 0; i < a->n; i++) {
        if (a->m[i].p->kind == SUA_BOOL) { puts_(&o, ",\""); puts_(&o, a->m[i].p->name); puts_(&o, a->m[i].yes ? "\":true" : "\":false"); }
        else member(&o, a->m[i].p->name, a->m[i].str, strlen(a->m[i].str));
    }
    int typed = 0;
    for (int i = 0; i < SUA_FIELDS && v->secret[i].name; i++) {
        if (v->secret[i].repeat_of) continue;
        if (text[i] && bytes[i]) {
            if (memchr(text[i], 0, bytes[i])) return -1;
            member(&o, v->secret[i].name, text[i], bytes[i]);
            typed++;
        } else if (v->secret[i].may_be_empty) member(&o, v->secret[i].name, "", 0);
    }
    if (!typed) return -1;
    if (v->extra) puts_(&o, v->extra);
    puts_(&o, "}");
    return done(&o);
}

int sua_vault_ctl(char *out, size_t cap, unsigned tag, uint32_t rid, const char *req, size_t req_n) {
    Out o = { out, cap, 0, 0 };
    char head[96];
    if (!out || !req || !req_n || !tag || !rid || rid > 0x7fffffff) return -1;
    snprintf(head, sizeof head, "{\"op\":\"app-req\",\"tag\":%u,\"rid\":%u,\"req\":\"", tag, (unsigned)rid);
    puts_(&o, head);
    jtext(&o, req, req_n);
    puts_(&o, "\"}");
    return done(&o);
}

int sua_mail_auth(char *out, size_t cap, const char *acct, const char *pass, size_t pass_n) {
    Out o = { out, cap, 0, 0 };
    if (!out || !acct || !word_ok(acct, strlen(acct)) || !pass || !pass_n || memchr(pass, 0, pass_n)) return -1;
    puts_(&o, "{\"op\":\"auth\",\"acct\":\"");
    puts_(&o, acct);
    puts_(&o, "\",\"password\":\"");
    jtext(&o, pass, pass_n);
    puts_(&o, "\"}");
    return done(&o);
}

int sua_strip_spaces(char *out, size_t cap, const char *pass, size_t pass_n) {
    size_t n = 0;
    if (!out || !pass) return -1;
    for (size_t i = 0; i < pass_n; i++) {
        if (pass[i] == ' ') continue;
        if (n >= cap) return -1;
        out[n++] = pass[i];
    }
    return (int)n;
}
