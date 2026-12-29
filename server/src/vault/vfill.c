/* vfill.c — see vfill.h. */
#include "vfill.h"
#include "vclient.h"
#include "vlist.h"
#include "vplace.h"
#include "../sec/json.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LOOKS 4                          /* at once: a bar and a sign-in or two */

typedef struct { char *p; size_t n, cap; int bad; } Buf;
enum { S_ASKED, S_SAID, S_LATE, S_SHUT };
typedef struct { unsigned no, open; uint32_t req; int st; char name[VLIST_NAME]; Buf rows; } One;
typedef struct { uint32_t id; double at; unsigned save; int n; One v[VC_OPEN_MAX]; } Look;
static Look looks[LOOKS];

static int (*alone)(void);
void vfill_set_alone(int (*fn)(void)) { alone = fn; }
static int here(void) { return !alone || alone(); }

static void put(Buf *b, const char *s) {
    size_t n = strlen(s);
    if (b->bad) return;
    if (b->n + n + 1 > b->cap) {
        size_t cap = (b->n + n + 1) * 2 + 1024;
        char *p = realloc(b->p, cap);
        if (!p) { b->bad = 1; return; }
        b->p = p;
        b->cap = cap;
    }
    memcpy(b->p + b->n, s, n + 1);
    b->n += n;
}
/* ,"key":"text", without what doesn't show or turns the text round, and no longer than max bytes */
static void member(Buf *b, const char *key, const char *s, size_t max) {
    char c[520], q[6 * 520 + 8], k[24];
    if (!s) return;
    vlist_clean(s, c, max < sizeof c ? max + 1 : sizeof c);
    if (!c[0]) return;
    json_quote(q, sizeof q, c);
    snprintf(k, sizeof k, ",\"%s\":", key);
    put(b, k);
    put(b, q);
}
static int id_ok(const char *s) {
    size_t n = s ? strlen(s) : 0;
    if (!n || n > 39) return 0;
    for (; *s; s++) if (!((*s >= '0' && *s <= '9') || (*s >= 'a' && *s <= 'f') || *s == '-')) return 0;
    return 1;
}
/* what one said. 0, or -1: it isn't a list */
static int rows(One *o, const char *rep, size_t len) {
    JDoc d;
    if (json_parse(rep, len, &d, NULL, 0)) return -1;
    const JVal *l = json_get(d.root, "entries");
    int ok = json_bool(d.root, "ok", 0) && l && l->type == J_ARR, n = 0;
    for (const JVal *e = ok ? l->kid : NULL; e && n < VFILL_ITEMS; e = e->next) {
        const char *id = json_str(e, "id");
        const JVal *trash = json_get(e, "trash");
        char h[96];
        if (!id_ok(id) || (trash && !(trash->type == J_NUM && trash->num == 0))) continue;
        n++;
        snprintf(h, sizeof h, "%s{\"vault\":%u,\"id\":\"%s\"", o->rows.n ? "," : "", o->no, id);
        put(&o->rows, h);
        member(&o->rows, "cat", json_str(e, "cat"), 40);
        member(&o->rows, "title", json_str(e, "title"), 200);
        member(&o->rows, "sub", json_str(e, "sub"), 320);
        member(&o->rows, "url", json_str(e, "url"), 512);
        member(&o->rows, "host", json_str(e, "host"), 256);
        put(&o->rows, "}");
    }
    json_free(&d);
    return ok && !o->rows.bad ? 0 : -1;
}

static void forget(One *o) { if (o->st == S_ASKED && o->no && o->req) vc_forget(o->req); }
static void end(Look *k) {
    for (int i = 0; i < k->n; i++) { forget(&k->v[i]); if (k->v[i].rows.p) { explicit_bzero(k->v[i].rows.p, k->v[i].rows.n); free(k->v[i].rows.p); } }
    memset(k, 0, sizeof *k);
}

int vfill_several(void) {
    unsigned no[2], save;
    static char name[2][VLIST_NAME];
    return vplace_names(no, name, 2, &save) > 1;
}

uint32_t vfill_start(double now, int *err) {
    static uint32_t next;
    static const char ask[] = "{\"op\":\"list\",\"look\":true}";
    unsigned no[VLIST_MAX], save = 0;
    static char name[VLIST_MAX][VLIST_NAME];
    *err = 0;
    int n = vplace_names(no, name, VLIST_MAX, &save);
    if (n < 2) return 0;
    if (!here()) { *err = VFILL_WATCHED; return 0; }
    Look *k = NULL;
    for (int i = 0; i < LOOKS; i++) if (!looks[i].id) { k = &looks[i]; break; }
    if (!k) { k = &looks[0]; for (int i = 1; i < LOOKS; i++) if (looks[i].at < k->at) k = &looks[i]; if (now - k->at < 2 * VFILL_MS) { *err = -1; return 0; } }      /* one that nobody took */
    end(k);
    k->id = 0x80000000u | (++next & 0x3fffffffu);           /* never one of vclient.c's */
    k->at = now;
    k->save = save;
    for (int i = 0; i < n && k->n < VC_OPEN_MAX; i++) {
        unsigned open = vc_vault_open(no[i]);
        if (!open) continue;
        One *o = &k->v[k->n++];
        *o = (One){ .no = no[i], .open = open, .st = S_ASKED };
        memcpy(o->name, name[i], VLIST_NAME);
        int r = vc_request_private_of(no[i], ask, sizeof ask - 1, VFILL_BYTES, 0);
        if (r > 0) o->req = (uint32_t)r; else o->st = S_LATE;
    }
    return k->id;
}

int vfill_reply(uint32_t id, const char *rep, size_t len) {
    for (int i = 0; i < LOOKS; i++) for (int j = 0; looks[i].id && j < looks[i].n; j++) {
        One *o = &looks[i].v[j];
        if (!o->req || o->req != id) continue;
        o->req = 0;
        if (o->st != S_ASKED) return 1;
        if (len <= VFILL_BYTES && !rows(o, rep, len)) { o->st = S_SAID; return 1; }
        o->rows.n = 0;
        o->st = len < 64 && strstr(rep, "\"locked\"") ? S_SHUT : S_LATE;
        return 1;
    }
    return 0;
}

int vfill_pending(void) {
    for (int i = 0; i < LOOKS; i++) for (int j = 0; looks[i].id && j < looks[i].n; j++) if (looks[i].v[j].st == S_ASKED) return 1;
    return 0;
}

char *vfill_take(double now, uint32_t *id, size_t *len) {
    for (int i = 0; i < LOOKS; i++) {
        Look *k = &looks[i];
        int waits = 0;
        for (int j = 0; k->id && j < k->n; j++) waits |= k->v[j].st == S_ASKED;
        if (!k->id || (waits && now - k->at < VFILL_MS)) continue;
        Buf b = { 0 };
        char t[64], q[6 * VLIST_NAME + 8];
        int in[VC_OPEN_MAX], n = 0, first = 1;
        /* one that isn't in that same opening any more is out, with what it said; and all the others' if somebody came to look */
        for (int j = 0; j < k->n; j++) in[j] = (!k->v[j].no || here()) && k->v[j].st != S_SHUT && vc_vault_open(k->v[j].no) == k->v[j].open;
        snprintf(t, sizeof t, "{\"ok\":true,\"save\":%u,\"vaults\":[", k->save);
        put(&b, t);
        for (int j = 0; j < k->n; j++) if (in[j]) {
            snprintf(t, sizeof t, "%s{\"no\":%u,\"name\":", n++ ? "," : "", k->v[j].no);
            json_quote(q, sizeof q, k->v[j].name);
            put(&b, t);
            put(&b, q);
            snprintf(t, sizeof t, ",\"open\":%u}", k->v[j].open);
            put(&b, t);
        }
        put(&b, "],\"entries\":[");
        for (int j = 0; j < k->n; j++) if (in[j] && k->v[j].st == S_SAID && k->v[j].rows.n) { if (!first) put(&b, ","); first = 0; put(&b, k->v[j].rows.p); }
        put(&b, "],\"late\":[");
        first = 1;
        for (int j = 0; j < k->n; j++) if (in[j] && k->v[j].st != S_SAID) { snprintf(t, sizeof t, "%s%u", first ? "" : ",", k->v[j].no); first = 0; put(&b, t); }
        put(&b, "]}");
        *id = k->id;
        end(k);
        if (b.bad) { free(b.p); b.p = strdup("{\"error\":\"failed\"}"); b.n = b.p ? strlen(b.p) : 0; }
        *len = b.n;
        return b.p;
    }
    return NULL;
}

int vfill_can(unsigned no) {
    unsigned l[VLIST_MAX], save;
    static char name[VLIST_MAX][VLIST_NAME];
    if (!no) return vc_vault_open(0) ? VFILL_MAY : VFILL_SHUT;
    if (!here()) return VFILL_WATCHED;
    int n = vplace_names(l, name, VLIST_MAX, &save);
    for (int i = 0; i < n; i++) if (l[i] == no) return vc_vault_open(no) ? VFILL_MAY : VFILL_SHUT;
    return VFILL_SHUT;
}
