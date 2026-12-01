/* rules.c — Mail's rules, the pure part (rules.h, docs/MAIL.md "Rules"). */
#include "rules.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

static int field_of(const char *s) {
    static const struct { const char *n; int v; } t[] = {
        { "from", RF_FROM }, { "to", RF_TO }, { "subject", RF_SUBJECT }, { "body", RF_BODY }, { "any", RF_ANY },
        { "att", RF_ATT }, { "list", RF_LIST } };
    for (size_t i = 0; s && i < sizeof t / sizeof t[0]; i++) if (!strcmp(s, t[i].n)) return t[i].v;
    return 0;
}
static int op_of(const char *s) {
    if (!s || !strcmp(s, "contains")) return RO_CONTAINS;
    if (!strcmp(s, "is")) return RO_IS;
    if (!strcmp(s, "domain")) return RO_DOMAIN;
    if (!strcmp(s, "not")) return RO_NOT;
    return 0;
}

/* a value: printable, no control characters, trimmed, folded to lower case ASCII */
static int value_ok(const char *s, char *out, size_t cap) {
    if (!s) return 0;
    while (*s == ' ' || *s == '\t') s++;
    size_t n = strlen(s);
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t')) n--;
    if (!n || n >= cap) return 0;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x20 || c == 0x7f) return 0;
        out[i] = (char)tolower(c);
    }
    out[n] = 0;
    return 1;
}

static int conds(const JVal *arr, RuleCond *c, int *nc) {
    *nc = 0;
    if (!arr) return 0;
    if (arr->type != J_ARR) return -1;
    for (const JVal *e = arr->kid; e; e = e->next) {
        if (*nc >= RULE_CONDS_MAX || e->type != J_OBJ) return -1;
        RuleCond *k = &c[*nc];
        memset(k, 0, sizeof *k);
        k->field = field_of(json_str(e, "field"));
        k->op = op_of(json_str(e, "op"));
        if (!k->field || !k->op) return -1;
        if (k->field == RF_ATT || k->field == RF_LIST) { k->op = RO_IS; k->value[0] = 0; }
        else if (!value_ok(json_str(e, "value"), k->value, sizeof k->value)) return -1;
        if (k->op == RO_DOMAIN && k->field != RF_FROM && k->field != RF_TO) return -1;
        (*nc)++;
    }
    return 0;
}

/* a folder name as lord-maild keeps it: no control characters, not empty */
static int folder_ok(const char *s) {
    if (!s || !*s || strlen(s) >= 512) return 0;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) if (*p < 0x20 || *p == 0x7f) return 0;
    return 1;
}

static int id_ok(const char *s, size_t cap) {
    if (!s || !*s || strlen(s) >= cap) return 0;
    for (const char *p = s; *p; p++) if (!isalnum((unsigned char)*p) && *p != '-' && *p != '_') return 0;
    return 1;
}

int rule_parse(const JVal *o, Rule *r) {
    memset(r, 0, sizeof *r);
    if (!o || o->type != J_OBJ) return -1;
    const char *id = json_str(o, "id");
    if (!id_ok(id, sizeof r->id)) return -1;
    snprintf(r->id, sizeof r->id, "%s", id);
    const char *acct = json_str(o, "acct");
    if (acct && *acct) { if (!id_ok(acct, sizeof r->acct)) return -1; snprintf(r->acct, sizeof r->acct, "%s", acct); }
    r->on = json_bool(o, "on", 1);
    const JVal *w = json_get(o, "when");
    if (!w) r->when = RW_NEW;
    else if (w->type == J_ARR) {
        for (const JVal *e = w->kid; e; e = e->next) {
            if (e->type != J_STR) return -1;
            if (!strcmp(e->str, "new")) r->when |= RW_NEW;
            else if (!strcmp(e->str, "manual")) r->when |= RW_MANUAL;
            else return -1;
        }
    } else return -1;
    const char *mt = json_str(o, "match");
    r->all = !mt || strcmp(mt, "any");
    if (conds(json_get(o, "if"), r->c, &r->nc) || conds(json_get(o, "unless"), r->x, &r->nx) || !r->nc) return -1;
    const JVal *d = json_get(o, "do");
    if (!d || d->type != J_OBJ) return -1;
    const char *mv = json_str(d, "move");
    if (mv) { if (!folder_ok(mv)) return -1; r->act |= RA_MOVE; snprintf(r->folder, sizeof r->folder, "%s", mv); }
    if (json_bool(d, "trash", 0)) r->act |= RA_TRASH;
    if (json_bool(d, "junk", 0)) r->act |= RA_JUNK;
    if (json_bool(d, "read", 0)) r->act |= RA_READ;
    if (json_bool(d, "flag", 0)) r->act |= RA_FLAG;
    double lb = json_num(d, "label", 0);
    if (lb) { if (lb < 1 || lb > 6 || lb != (int)lb) return -1; r->act |= RA_LABEL; r->label = (int)lb; }
    r->stop = json_bool(d, "stop", 0);
    /* one place to go: a move, Trash or Junk, not two */
    int places = !!(r->act & RA_MOVE) + !!(r->act & RA_TRASH) + !!(r->act & RA_JUNK);
    if (!r->act || places > 1) return -1;
    return 0;
}

int rules_parse(const JVal *arr, Rule *out, int max) {
    int n = 0;
    for (const JVal *e = arr && arr->type == J_ARR ? arr->kid : NULL; e && n < max; e = e->next)
        if (!rule_parse(e, &out[n])) {
            int dup = 0;
            for (int i = 0; i < n && !dup; i++) dup = !strcmp(out[i].id, out[n].id);
            if (!dup) n++;
        }
    return n;
}

/* case-insensitive (ASCII) substring */
static int has(const char *hay, const char *needle) {
    if (!hay) hay = "";
    size_t nl = strlen(needle);
    if (!nl) return 1;
    for (const char *p = hay; *p; p++) if (!strncasecmp(p, needle, nl)) return 1;
    return 0;
}

/* every address of a list ("Ana <ana@x.org>, bo@y.com") is or ends in @value */
static int addr_in(const char *list, const char *v, int domain) {
    if (!list) return 0;
    const char *p = list;
    while (*p) {
        while (*p == ' ' || *p == ',' || *p == '<' || *p == '"') p++;
        const char *s = p;
        while (*p && *p != ',' && *p != ' ' && *p != '<' && *p != '>' && *p != '"') p++;
        size_t n = (size_t)(p - s);
        const char *at = memchr(s, '@', n);
        if (at) {
            if (domain) {
                const char *vd = v[0] == '@' ? v + 1 : v;
                size_t dl = (size_t)(s + n - (at + 1)), vl = strlen(vd);
                /* the domain or one of its subdomains */
                if (dl == vl && !strncasecmp(at + 1, vd, vl)) return 1;
                if (dl > vl && at[1 + dl - vl - 1] == '.' && !strncasecmp(at + 1 + dl - vl, vd, vl)) return 1;
            } else if (strlen(v) == n && !strncasecmp(s, v, n)) return 1;
        }
        if (*p == '>' || *p == '"') p++;
    }
    return 0;
}

static int cond_match(const RuleCond *k, const RuleMsg *m) {
    int r = 0;
    switch (k->field) {
    case RF_ATT: return m->att != 0;
    case RF_LIST: return m->bulk != 0;
    case RF_FROM:
        if (k->op == RO_IS) return addr_in(m->from_email, k->value, 0);
        if (k->op == RO_DOMAIN) return addr_in(m->from_email, k->value, 1);
        r = has(m->from_email, k->value) || has(m->from_name, k->value);
        break;
    case RF_TO:
        if (k->op == RO_IS) return addr_in(m->to, k->value, 0) || addr_in(m->cc, k->value, 0);
        if (k->op == RO_DOMAIN) return addr_in(m->to, k->value, 1) || addr_in(m->cc, k->value, 1);
        r = has(m->to, k->value) || has(m->cc, k->value);
        break;
    case RF_SUBJECT:
        if (k->op == RO_IS) return !strcasecmp(m->subject ? m->subject : "", k->value);
        r = has(m->subject, k->value);
        break;
    case RF_BODY: r = has(m->preview, k->value); break;
    case RF_ANY: r = has(m->subject, k->value) || has(m->from_email, k->value) || has(m->from_name, k->value) || has(m->preview, k->value); break;
    default: return 0;
    }
    return k->op == RO_NOT ? !r : r;
}

int rule_match(const Rule *r, const RuleMsg *m) {
    if (!r->on || !r->nc) return 0;
    int ok = r->all;
    for (int i = 0; i < r->nc; i++) {
        int c = cond_match(&r->c[i], m);
        if (r->all && !c) { ok = 0; break; }
        if (!r->all && c) { ok = 1; break; }
    }
    if (!ok) return 0;
    for (int i = 0; i < r->nx; i++) if (cond_match(&r->x[i], m)) return 0;
    return 1;
}

int rules_decide(const Rule *rs, int n, const RuleMsg *m, RuleDecision *d) {
    memset(d, 0, sizeof *d);
    int hits = 0;
    for (int i = 0; i < n; i++) {
        const Rule *r = &rs[i];
        if (!rule_match(r, m)) continue;
        hits++;
        if (r->act & RA_READ) d->read = 1;
        if (r->act & RA_FLAG) d->flag = 1;
        if ((r->act & RA_LABEL) && r->label >= 1 && r->label <= 6) d->labels |= 1 << (r->label - 1);
        if (!d->place) {
            if (r->act & RA_TRASH) d->place = RA_TRASH;
            else if (r->act & RA_JUNK) d->place = RA_JUNK;
            else if (r->act & RA_MOVE) { d->place = RA_MOVE; d->folder = r->folder; }
        }
        if (r->stop) break;
    }
    return hits;
}
