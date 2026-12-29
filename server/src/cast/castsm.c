/* castsm.c — the ScreenCast portal's sessions (see castsm.h). */
#include "castsm.h"

#include <stdio.h>
#include <string.h>

void csm_init(CastSm *m) { memset(m, 0, sizeof *m); }

void csm_path(const char *obj, const char *what, const char *sender, const char *token, int id, char *out, unsigned n) {
    char who[CSM_SENDER_MAX] = "", tok[65] = "";
    size_t w = 0;
    for (const char *s = sender + (sender[0] == ':'); *s && w + 1 < sizeof who; s++) who[w++] = *s == '.' ? '_' : *s;
    size_t t = 0;
    for (const char *s = token ? token : ""; *s && t + 1 < sizeof tok; s++)
        if ((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == '_') tok[t++] = *s;
    if (!t) snprintf(tok, sizeof tok, "lordos%d", id);
    snprintf(out, n, "%s/%s/%s/%s", obj, what, who, tok);
}

CsSess *csm_by_id(CastSm *m, int id) {
    for (int i = 0; id > 0 && i < CSM_MAX; i++) if (m->s[i].st != CS_FREE && m->s[i].id == id) return &m->s[i];
    return NULL;
}

CsSess *csm_find(CastSm *m, const char *sender, const char *path) {
    if (!sender || !path) return NULL;
    for (int i = 0; i < CSM_MAX; i++)
        if (m->s[i].st != CS_FREE && !strcmp(m->s[i].path, path) && !strcmp(m->s[i].sender, sender)) return &m->s[i];
    return NULL;
}

CsSess *csm_choosing(CastSm *m) {
    for (int i = 0; i < CSM_MAX; i++) if (m->s[i].st == CS_CHOOSING && !m->s[i].line) return &m->s[i];
    return NULL;
}

int csm_up(CastSm *m, CsSess *s) {
    CsSess *o = csm_choosing(m);
    if (s->st != CS_CHOOSING || (o && o != s)) return 0;
    s->line = 0;
    return 1;
}

int csm_create(CastSm *m, const char *sender, const char *token, CsSess **out) {
    if (!sender || !sender[0] || strlen(sender) >= CSM_SENDER_MAX) return CSM_E_ARGS;
    int mine = 0;
    CsSess *free_one = NULL;
    for (int i = 0; i < CSM_MAX; i++) {
        if (m->s[i].st == CS_FREE) { if (!free_one) free_one = &m->s[i]; }
        else mine += !strcmp(m->s[i].sender, sender);
    }
    if (!free_one || mine >= CSM_PER_APP) return CSM_E_FULL;
    if (++m->seq <= 0) m->seq = 1;
    char path[CSM_PATH_MAX];
    csm_path("/org/freedesktop/portal/desktop", "session", sender, token, m->seq, path, sizeof path);
    for (int i = 0; i < CSM_MAX; i++)       /* the same token twice: one object can't be two sessions */
        if (m->s[i].st != CS_FREE && !strcmp(m->s[i].path, path)) return CSM_E_ARGS;
    memset(free_one, 0, sizeof *free_one);
    free_one->id = m->seq;
    free_one->st = CS_CREATED;
    snprintf(free_one->sender, sizeof free_one->sender, "%s", sender);
    snprintf(free_one->path, sizeof free_one->path, "%s", path);
    *out = free_one;
    return CSM_OK;
}

int csm_select(CastSm *m, CsSess *s, uint32_t types, int multiple, uint32_t cursor, uint32_t persist) {
    (void)m;
    if (s->st != CS_CREATED) return CSM_E_STATE;            /* sources are chosen once, before Start */
    if (!types) types = CSM_TYPE_MONITOR;
    if (types & ~(uint32_t)CSM_TYPES) return CSM_E_ARGS;
    if (!cursor) cursor = CSM_CURSOR_HIDDEN;
    /* one mode, and one we offer (AvailableCursorModes) */
    if ((cursor & (cursor - 1)) || (cursor & ~(uint32_t)CSM_CURSORS)) return CSM_E_ARGS;
    if (persist > 2) return CSM_E_ARGS;
    s->types = types;
    s->multiple = !!multiple;
    s->cursor = cursor;
    s->persist = persist;
    s->st = CS_SELECTED;
    return CSM_OK;
}

int csm_start(CastSm *m, CsSess *s, const char *req) {
    if (s->st != CS_SELECTED) return CSM_E_STATE;
    if (!req || !req[0] || strlen(req) >= CSM_PATH_MAX) return CSM_E_ARGS;
    if (csm_choosing(m)) return CSM_E_BUSY;                  /* one question on screen at a time */
    snprintf(s->req, sizeof s->req, "%s", req);
    s->st = CS_CHOOSING;
    s->line = 1;
    return CSM_OK;
}

int csm_chosen(CastSm *m, CsSess *s, const uint32_t *kinds, int n) {
    (void)m;
    if (s->st != CS_CHOOSING) return CSM_E_STATE;
    if (n == 0) { s->st = CS_SELECTED; s->req[0] = 0; return CSM_OK; }
    if (n < 0 || n > CSM_MAX_SOURCES || (n > 1 && !s->multiple)) return CSM_E_ARGS;
    for (int i = 0; i < n; i++)
        if ((kinds[i] != CSM_TYPE_MONITOR && kinds[i] != CSM_TYPE_WINDOW) || !(kinds[i] & s->types)) return CSM_E_ARGS;
    s->st = CS_STARTING;
    return CSM_OK;
}

int csm_started(CsSess *s) {
    if (s->st != CS_STARTING) return CSM_E_STATE;
    s->st = CS_STARTED;
    s->req[0] = 0;
    return CSM_OK;
}

int csm_failed(CsSess *s) {
    if (s->st != CS_STARTING) return CSM_E_STATE;
    s->st = CS_SELECTED;
    s->req[0] = 0;
    return CSM_OK;
}

int csm_request_close(CastSm *m, const char *sender, const char *req, CsSess **out) {
    if (!sender || !req) return CSM_E_NOTFOUND;
    for (int i = 0; i < CSM_MAX; i++) {
        CsSess *s = &m->s[i];
        if ((s->st != CS_CHOOSING && s->st != CS_STARTING) || strcmp(s->req, req) || strcmp(s->sender, sender)) continue;
        s->st = CS_SELECTED;
        s->req[0] = 0;
        *out = s;
        return CSM_OK;
    }
    return CSM_E_NOTFOUND;
}

int csm_may_remote(const CsSess *s) { return s && s->st == CS_STARTED; }

void csm_end(CsSess *s) { memset(s, 0, sizeof *s); }

int csm_gone(CastSm *m, const char *sender, int *ids, int max) {
    int n = 0;
    for (int i = 0; sender && i < CSM_MAX && n < max; i++)
        if (m->s[i].st != CS_FREE && !strcmp(m->s[i].sender, sender)) ids[n++] = m->s[i].id;
    return n;
}

int csm_gate(int identified, int restricted, int restricted_running) {
    if (identified) return restricted ? CSM_GATE_REFUSE : CSM_GATE_APP;
    return restricted_running ? CSM_GATE_REFUSE : CSM_GATE_UNKNOWN;
}

/* ---- restore tokens ---- */

int csm_token_ok(const char *t) {
    if (!t || strlen(t) != 32) return 0;
    for (const char *c = t; *c; c++) if (!((*c >= '0' && *c <= '9') || (*c >= 'a' && *c <= 'f'))) return 0;
    return 1;
}

#define CONN "bus:"
static int is_conn(const char *who) { return !strncmp(who, CONN, sizeof CONN - 1); }

int csm_conn_key(const char *sender, unsigned pid, char *out, size_t n) {
    int w = sender && sender[0] == ':' && sender[1] && !strchr(sender, '/') && pid ? snprintf(out, n, CONN "%s/%u", sender, pid) : -1;
    if (w > 0 && (size_t)w < n) return 0;
    if (n) out[0] = 0;
    return -1;
}

int csm_token_issue(CastSm *m, const char *who, int sess, const void *blob, int len, uint64_t now_ms, const unsigned char rnd[16], char out[33]) {
    if (!who || !who[0] || strlen(who) >= sizeof m->tok[0].who || !blob || len <= 0 || len > CSM_TOKEN_BLOB || !rnd) return CSM_E_ARGS;
    CsToken *t = NULL;
    for (int i = 0; i < CSM_TOKENS; i++) {
        CsToken *c = &m->tok[i];
        if (c->token[0] && c->expires <= now_ms) memset(c, 0, sizeof *c);         /* expired: gone */
        if (!c->token[0]) { if (!t || t->token[0]) t = c; }
        else if (!t || (t->token[0] && c->expires < t->expires)) t = c;           /* else the one that ends first */
    }
    memset(t, 0, sizeof *t);
    for (int i = 0; i < 16; i++) snprintf(t->token + 2 * i, 3, "%02x", rnd[i]);
    snprintf(t->who, sizeof t->who, "%s", who);
    t->sess = sess;
    t->expires = now_ms + CSM_TOKEN_MS;
    t->len = len;
    memcpy(t->blob, blob, (size_t)len);
    memcpy(out, t->token, 33);
    return CSM_OK;
}

int csm_token_take(CastSm *m, const char *who, const char *token, uint64_t now_ms, void *blob, int cap) {
    if (!who || !who[0] || !csm_token_ok(token) || !blob) return -1;
    for (int i = 0; i < CSM_TOKENS; i++) {
        CsToken *c = &m->tok[i];
        if (!c->token[0] || strcmp(c->token, token)) continue;
        if (c->expires <= now_ms) { memset(c, 0, sizeof *c); return -1; }
        if (strcmp(c->who, who) || c->len > cap) return -1;
        int len = c->len;
        memcpy(blob, c->blob, (size_t)len);
        memset(c, 0, sizeof *c);                                                    /* once */
        return len;
    }
    return -1;
}

void csm_token_closed(CastSm *m, int sess, uint64_t now_ms) {
    for (int i = 0; i < CSM_TOKENS; i++) {
        CsToken *c = &m->tok[i];
        if (c->token[0] && c->sess == sess && c->expires > now_ms + CSM_TOKEN_CLOSED_MS) c->expires = now_ms + CSM_TOKEN_CLOSED_MS;
    }
}

int csm_token_gone(CastSm *m, const char *sender) {
    int n = 0;
    size_t len = strlen(sender);
    for (int i = 0; i < CSM_TOKENS; i++) {
        CsToken *c = &m->tok[i];
        const char *name = c->who + sizeof CONN - 1;
        if (!c->token[0] || !is_conn(c->who) || strncmp(name, sender, len) || name[len] != '/') continue;
        memset(c, 0, sizeof *c);
        n++;
    }
    return n;
}

int csm_token_drop(CastSm *m, const char *who) {
    int n = 0;
    for (int i = 0; i < CSM_TOKENS; i++) {
        CsToken *c = &m->tok[i];
        if (!c->token[0] || (who && strcmp(c->who, who))) continue;
        memset(c, 0, sizeof *c);
        n++;
    }
    return n;
}

/* ---- a program that insists ---- */
static int insist_find(const CsInsist *c, const char *who) {
    for (int i = 0; i < c->n; i++) if (!strcmp(c->o[i].who, who)) return i;
    return -1;
}

static void insist_drop(CsInsist *c, int i) { memmove(&c->o[i], &c->o[i + 1], sizeof c->o[0] * (size_t)(--c->n - i)); }

void csm_insist_cancel(CsInsist *c, const char *who, int asked, double now) {
    if (!who || strlen(who) >= CSM_WHO_MAX) return;
    int i = insist_find(c, who);
    if (i < 0) {
        if (c->n == CSM_INSIST_MAX) {       /* one that isn't waiting goes first */
            int k = 0;
            while (k < c->n && now < c->o[k].until) k++;
            insist_drop(c, k < c->n ? k : 0);
        }
        i = c->n++;
        memset(&c->o[i], 0, sizeof c->o[i]);
        snprintf(c->o[i].who, sizeof c->o[i].who, "%s", who);
    }
    CsInsistOne *o = &c->o[i];
    int n = 0;
    for (int k = 0; k < o->n; k++) if (now - o->at[k] < CSM_INSIST_MS) o->at[n++] = o->at[k];
    o->n = n;
    for (int k = asked ? 1 : CSM_INSIST_ASKED; k-- > 0;)
        if (o->n == CSM_INSIST_N * CSM_INSIST_ASKED - 1) { o->n = 0; o->until = now + CSM_INSIST_MS; o->told = 0; break; }
        else o->at[o->n++] = now;
}

int csm_whole(const CsSess *s, int sure, int turned_on, int alone) {
    return s && s->st == CS_CHOOSING && s->types == CSM_TYPE_MONITOR && sure && turned_on && alone;
}

void csm_insist_closed(CsInsist *c, const char *who, double now) {
    if (!who || !who[0]) return;
    csm_insist_cancel(c, who, 0, now);
    int i = insist_find(c, who);
    if (i < 0) return;
    if (c->o[i].until < now + CSM_CLOSED_MS) { c->o[i].until = now + CSM_CLOSED_MS; c->o[i].told = 1; }     /* a moment, not worth a notice; the minute is said */
}

void csm_insist_picked(CsInsist *c, const char *who) { int i = who ? insist_find(c, who) : -1; if (i >= 0) insist_drop(c, i); }

int csm_insist_wait(CsInsist *c, const char *who, double now, int *tell) {
    int i = who ? insist_find(c, who) : -1;
    *tell = 0;
    if (i < 0 || !(now < c->o[i].until)) return 0;
    *tell = !c->o[i].told;
    c->o[i].told = 1;
    return 1;
}
