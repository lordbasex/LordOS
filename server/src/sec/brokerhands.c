/* brokerhands.c — Hands' rule for the broker's requests (broker.h brokersrv_hands_refuses, docs/HANDS.md) */
#include "broker.h"

/* Hands (hands.h): what an isolated app asks that changes or reads a secret never runs on an AI agent's input: the
 * keyring, the vault's FIDO key, a secret to the clipboard; and the clipboard holding a secret is nobody's while an agent
 * is connected. 1 refused. */
int brokersrv_hands_refuses(int op, int agent_owns, int active, int sensitive) {
    if ((op == BOP_KEYRING || op == BOP_VAULT_FIDO || op == BOP_CLIP_SECRET) && agent_owns) return 1;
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
        if (num(&s, end, 1, 2, &k) || num(&s, end, 0, 32767, &x) || num(&s, end, 0, 32767, &y) || num(&s, end, 1, 32767, &bw) || num(&s, end, 1, 32767, &bh))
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
/* the windows a window of that size may be: those of its size, else all of them; key -1 (a message refused: the whole
 * app is the person's) always */
static int sized(const BrokerHandsWin *wins, int max, int lw, int lh) {
    for (int i = 0; i < max; i++) if (wins[i].used && wins[i].w == lw && wins[i].h == lh) return 1;
    return 0;
}
int brokerhands_point(const BrokerHandsWin *wins, int max, int lw, int lh, double x, double y) {
    if (!wins) return 0;
    int only = sized(wins, max, lw, lh), why = 0;
    for (int i = 0; i < max; i++) {
        const BrokerHandsWin *w = &wins[i];
        if (!w->used || (only && w->key >= 0 && (w->w != lw || w->h != lh))) continue;
        for (int j = 0; j < w->n; j++)
            if (x >= w->b[j][0] && y >= w->b[j][1] && x < w->b[j][0] + w->b[j][2] && y < w->b[j][1] + w->b[j][3]) {
                if (w->k[j] == 1) return 1;
                why = 2;
            }
    }
    return why;
}
int brokerhands_keys(const BrokerHandsWin *wins, int max, int lw, int lh) {
    if (!wins) return 0;
    int only = sized(wins, max, lw, lh);
    for (int i = 0; i < max; i++) {
        const BrokerHandsWin *w = &wins[i];
        if (!w->used || (only && w->key >= 0 && (w->w != lw || w->h != lh))) continue;
        for (int j = 0; j < w->n; j++) if (w->k[j] == 1) return 1;
    }
    return 0;
}
