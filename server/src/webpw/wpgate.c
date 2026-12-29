/* wpgate.c — see wpgate.h. */
#include "wpgate.h"

#include <stdio.h>
#include <string.h>

static uint64_t name_of(const char *a, const char *b) {
    uint64_t h = 1469598103934665603u;
    for (; *a; a++) h = (h ^ (unsigned char)*a) * 1099511628211u;
    for (h = (h ^ 256) * 1099511628211u; *b; b++) h = (h ^ (unsigned char)*b) * 1099511628211u;
    return h ? h : 1;
}
static int one_more(WgCount *c, int size, uint64_t who, double now, int most) {
    WgCount *w = c;
    for (int i = 0; i < size; i++) {
        if (c[i].who == who) { w = &c[i]; break; }
        if (!c[i].who ? w->who != 0 : w->who && c[i].minute < w->minute) w = &c[i];
    }
    if (w->who != who || now - w->minute >= 60 || now < w->minute) *w = (WgCount){ who, now, 0 };
    return w->n < most ? ++w->n : 0;
}
int wg_ask(WpGate *g, double now, const char *browser) {
    if (now - g->minute >= 60 || now < g->minute) { g->minute = now; g->asks = 0; }
    if (g->asks >= WG_ASKS || !one_more(g->by, WG_WHO, name_of(browser, ""), now, WG_BROWSER)) return 0;
    return ++g->asks;
}
int wg_site(WpGate *g, double now, const char *key, const char *origin) { return one_more(g->site, WG_SITES, name_of(key, origin), now, WG_SITE); }

int wg_take(WpGate *g, int kind, double now) {
    static const int most[WG_KINDS] = { WG_PROMPTS, WG_PAIRS, WG_UNLOCKS, WG_OPENS, WG_COPIES, WG_LOCKS };
    int i = g->n[kind] % most[kind];
    if (g->n[kind] >= most[kind] && now - g->at[kind][i] < WG_SPAN) return 0;
    g->at[kind][i] = now;
    /* (kept small, and still "full" once it was) */
    g->n[kind] = g->n[kind] + 1 >= 2 * most[kind] ? most[kind] : g->n[kind] + 1;
    return 1;
}

void wg_unpair(WpGate *g) {
    g->pairing = g->tries = 0;
    explicit_bzero(g->code, sizeof g->code);
    explicit_bzero(g->pair, sizeof g->pair);
}

int wg_live(WpGate *g, double now) {
    if (g->pairing && now >= g->until) wg_unpair(g);
    return g->pairing;
}

int wg_pair(WpGate *g, double now, const uint8_t rnd[24]) {
    if (wg_live(g, now) || !wg_take(g, WG_PAIR, now)) return -1;
    uint64_t v = 0;
    for (int i = 0; i < 8; i++) v = v << 8 | rnd[16 + i];           /* 2^64 over a million: no code is likelier by anything that matters */
    snprintf(g->code, sizeof g->code, "%06u", (unsigned)(v % 1000000));
    for (int i = 0; i < 16; i++) snprintf(g->pair + 2 * i, 3, "%02x", rnd[i]);
    g->pairing = 1;
    g->tries = WG_TRIES;
    g->until = now + WG_CODE_S;
    return 0;
}

int wg_code(WpGate *g, double now, const char *pair, const char *code) {
    if (!wg_live(g, now) || strcmp(pair, g->pair)) return -1;
    int ok = !strcmp(code, g->code);
    if (ok || --g->tries <= 0) wg_unpair(g);
    return ok ? 1 : g->pairing ? 0 : -1;
}
