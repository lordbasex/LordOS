/* brokerhands.c — Hands' rule for the broker's requests (broker.h brokersrv_hands_refuses, docs/HANDS.md) */
#include "broker.h"

#include <string.h>

/* Hands (hands.h): what an isolated app asks that changes or reads a secret never runs on an AI agent's input: the
 * keyring, the vault's FIDO key, a secret to the clipboard; and the clipboard holding a secret is nobody's while an agent
 * is connected. 1 refused. */
int brokersrv_hands_refuses(int op, int agent_owns, int active, int sensitive) {
    if ((op == BOP_KEYRING || op == BOP_VAULT_FIDO || op == BOP_VAULT_PLACE || op == BOP_CLIP_SECRET) && agent_owns) return 1;
    if (op == BOP_CLIP_GET && active && sensitive) return 1;
    return 0;
}

/* ---- an isolated app's handsDeny and protected boxes (BOP_HANDS_MARKS) ----
 * The app's own engine knows which of its nodes are handsDeny or protected; lord-server only sees its window. The app
 * says where they are, before the frame that shows them, and lord-server refuses an agent's input there. An app that
 * says nothing (or lies) only keeps its own window reachable, as any Linux app's is: it gains nothing. */
static int num(const char **s, const char *end, long lo, long hi, long *v) {
    const char *p = *s;
    while (p < end && *p == ' ') p++;
    int neg = 0;
    if (p < end && *p == '-') { neg = 1; p++; }
    if (p >= end || *p < '0' || *p > '9') return -1;
    long x = 0;
    for (int d = 0; p < end && *p >= '0' && *p <= '9'; p++) { if (++d > 6) return -1; x = x * 10 + (*p - '0'); }
    if (neg) x = -x;
    if (x < lo || x > hi || (p < end && *p != ' ')) return -1;
    *v = x;
    *s = p;
    return 0;
}
int brokerhands_parse(const char *p, size_t len, BrokerHandsWin *out) {
    if (!p || !out || len > 4096) return -1;
    const char *s = p, *end = p + len;
    long key, w, h, n;
    BrokerHandsWin r = { 0 };
    if (num(&s, end, 0, 1 << 20, &key) || num(&s, end, 1, 32767, &w) || num(&s, end, 1, 32767, &h) || num(&s, end, 0, BH_BOXES, &n)) return -1;
    r.used = 1; r.key = (int)key; r.w = (int)w; r.h = (int)h; r.n = (int)n;
    for (int i = 0; i < r.n; i++) {
        long k, x, y, bw, bh;
        if (num(&s, end, 1, 3, &k) || num(&s, end, 0, 32767, &x) || num(&s, end, 0, 32767, &y) || num(&s, end, 1, 32767, &bw) || num(&s, end, 1, 32767, &bh))
            return -1;
        r.k[i] = (uint8_t)k;
        r.b[i][0] = (int16_t)x; r.b[i][1] = (int16_t)y; r.b[i][2] = (int16_t)(bw > 32767 - x ? 32767 - x : bw); r.b[i][3] = (int16_t)(bh > 32767 - y ? 32767 - y : bh);
    }
    while (s < end && *s == ' ') s++;
    if (s != end) return -1;
    *out = r;
    return 0;
}
int brokerhands_store(BrokerHandsWin *wins, int max, const BrokerHandsWin *w) {
    if (!wins || !w) return -1;
    int at = -1;
    for (int i = 0; i < max; i++) if (wins[i].used && wins[i].key == w->key) { at = i; break; }
    if (!w->n) { if (at >= 0) wins[at].used = 0; return 0; }
    for (int i = 0; i < max && at < 0; i++) if (!wins[i].used) at = i;
    if (at < 0) return -1;
    wins[at] = *w;
    wins[at].used = 1;
    return 0;
}
/* (step 2 of the Hands plan) the agent whose action is looked at is at level `full`: a person-only box (kind 1) is its to
 * reach and to see; a protected one (2) and a never one (3: handsDeny 'never', or a whole-window mark made because the
 * boxes couldn't be told) stay closed. Not open: 3 is told as 1, as before. */
static int bh_open;
void brokerhands_open(int open) { bh_open = !!open; }
int brokerhands_point(const BrokerHandsWin *wins, int max, double x, double y) {
    if (!wins) return 0;
    int why = 0;
    for (int i = 0; i < max; i++) {
        const BrokerHandsWin *w = &wins[i];
        if (!w->used) continue;
        for (int j = 0; j < w->n; j++)
            if (x >= w->b[j][0] && y >= w->b[j][1] && x < w->b[j][0] + w->b[j][2] && y < w->b[j][1] + w->b[j][3]) {
                if (w->k[j] == 3) return bh_open ? 3 : 1;
                if (w->k[j] == 1) { if (bh_open) continue; return 1; }
                why = 2;
            }
    }
    return why;
}
int brokerhands_rects(const BrokerHandsWin *wins, int max, double ox, double oy, double cx, double cy, double cw, double ch,
                      float out[][4], int outmax) {
    if (!wins || !out || outmax < 0 || !(cw > 0) || !(ch > 0)) return 0;
    int n = 0;
    for (int i = 0; i < max; i++) {
        const BrokerHandsWin *w = &wins[i];
        if (!w->used) continue;
        for (int j = 0; j < w->n && j < BH_BOXES; j++) {
            if (w->k[j] < 1 || w->k[j] > 3 || (w->k[j] == 1 && bh_open)) continue;
            double x0 = ox + w->b[j][0], y0 = oy + w->b[j][1], x1 = x0 + w->b[j][2], y1 = y0 + w->b[j][3];
            if (x0 < cx) x0 = cx;
            if (y0 < cy) y0 = cy;
            if (x1 > cx + cw) x1 = cx + cw;
            if (y1 > cy + ch) y1 = cy + ch;
            if (!(x1 > x0) || !(y1 > y0)) continue;
            if (n >= outmax) return -1;
            out[n][0] = (float)x0; out[n][1] = (float)y0; out[n][2] = (float)(x1 - x0); out[n][3] = (float)(y1 - y0);
            n++;
        }
    }
    return n;
}
int brokerhands_keys(const BrokerHandsWin *wins, int max) {
    if (!wins) return 0;
    int why = 0;
    for (int i = 0; i < max; i++) {
        const BrokerHandsWin *w = &wins[i];
        if (!w->used) continue;
        for (int j = 0; j < w->n; j++) {
            if (w->k[j] == 3) return bh_open ? 3 : 1;
            if (w->k[j] == 1) { if (bh_open) continue; return 1; }
            why = 2;
        }
    }
    return why;
}
int brokerhands_ack(const char *p, size_t len, uint32_t *seq) {
    int kind = p && len >= 4 && !memcmp(p, "ack ", 4) ? 1 : p && len >= 5 && !memcmp(p, "busy ", 5) ? 2 : 0;
    if (!kind) return 0;
    const char *s = p + (kind == 1 ? 4 : 5), *end = p + len;
    long v;
    if (num(&s, end, 1, 999999, &v) || s != end) return -1;
    *seq = (uint32_t)v;
    return kind;
}

/* ---- an isolated system app's answer to "hands-ask" (BOP_HANDS_TREE) ---- */
int brokerhands_reply(const char *p, size_t len, uint32_t *seq, const char **json, size_t *jlen) {
    if (!p || !seq || !json || !jlen || len < 4 || len > BH_REPLY_MAX) return -1;
    size_t i = 0;
    uint32_t v = 0;
    while (i < len && i < 6 && p[i] >= '0' && p[i] <= '9') { v = v * 10 + (uint32_t)(p[i] - '0'); i++; }
    if (i == 0 || v < 1 || v > 999999 || p[0] == '0' || i >= len || p[i] != ' ') return -1;
    i++;
    if (i >= len || p[i] != '{' || p[len - 1] != '}') return -1;
    /* valid UTF-8, no NUL, no control character (a JSON text has none outside its strings' escapes) */
    for (size_t k = i; k < len;) {
        unsigned char c = (unsigned char)p[k];
        if (c < 0x20 || c == 0x7f) return -1;
        size_t n = c < 0x80 ? 1 : (c & 0xe0) == 0xc0 ? 2 : (c & 0xf0) == 0xe0 ? 3 : (c & 0xf8) == 0xf0 ? 4 : 0;
        if (!n || k + n > len) return -1;
        uint32_t cp = n == 1 ? c : n == 2 ? (c & 0x1fu) : n == 3 ? (c & 0x0fu) : (c & 0x07u);
        for (size_t j = 1; j < n; j++) {
            unsigned char t = (unsigned char)p[k + j];
            if ((t & 0xc0) != 0x80) return -1;
            cp = (cp << 6) | (t & 0x3fu);
        }
        if ((n == 2 && cp < 0x80) || (n == 3 && cp < 0x800) || (n == 4 && cp < 0x10000) || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) return -1;
        k += n;
    }
    *seq = v;
    *json = p + i;
    *jlen = len - i;
    return 0;
}
