/* wpgate.c — see wpgate.h. */
#include "wpgate.h"

#include <stdio.h>
#include <string.h>

int wg_ask(WpGate *g, double now) {
    if (now - g->minute >= 60 || now < g->minute) { g->minute = now; g->asks = 0; }
    return g->asks < WG_ASKS ? ++g->asks : 0;
}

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
