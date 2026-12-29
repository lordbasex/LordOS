/* wpgate.h — how often a browser may make LordOS ask, and the six digits that pair one (docs/PASSWORDS-BROWSER.md "Who is
 * calling"). Pure: the time and the random bytes are given (tests/webpw_test.c). */
#ifndef LORD_WEBPW_GATE_H
#define LORD_WEBPW_GATE_H

#include <stdint.h>

#define WG_SPAN    600.0                    /* ten minutes, in seconds */
#define WG_PROMPTS 10                       /* questions for the person in that time: sites and saves */
#define WG_PAIRS   5
#define WG_UNLOCKS 6
#define WG_OPENS   10
#define WG_COPIES  10
#define WG_LOCKS   5
/* messages of any kind in a minute: all of them, one browser's and one site's in it. A page with a lot to say uses up its own, and the
 * other sites, or the other browsers, still have an answer */
#define WG_ASKS    900
#define WG_BROWSER 300
#define WG_SITE    120
#define WG_WHO     8                        /* browsers and sites that are counted at once; one more takes the place of the oldest */
#define WG_SITES   64
#define WG_CODE_S  120.0
#define WG_TRIES   3

enum { WG_PROMPT = 0, WG_PAIR, WG_UNLOCK, WG_OPEN, WG_COPY, WG_LOCK, WG_KINDS };

typedef struct { uint64_t who; double minute; int n; } WgCount;
typedef struct {
    double at[WG_KINDS][WG_PROMPTS];        /* the last ones, a ring each */
    int n[WG_KINDS];
    double minute; int asks;
    WgCount by[WG_WHO], site[WG_SITES];
    int pairing, tries;                     /* six digits are on the screen */
    double until;
    char pair[33], code[7];
} WpGate;

int  wg_ask(WpGate *g, double now, const char *browser);        /* one more message, of that program: 1, or 0 when there are too many */
int  wg_site(WpGate *g, double now, const char *key, const char *origin);     /* the same, about that address in the browser that has that key */
int  wg_take(WpGate *g, int kind, double now);
/* six digits from random bytes, and the number of this pairing. 0; -1: another is on the screen, or too many */
int  wg_pair(WpGate *g, double now, const uint8_t rnd[24]);
int  wg_live(WpGate *g, double now);        /* the digits still count; they are wiped when their time is over */
/* 1: they are the ones (used up); 0: no, try again; -1: no such pairing any more, or that was the last try */
int  wg_code(WpGate *g, double now, const char *pair, const char *code);
void wg_unpair(WpGate *g);

#endif
