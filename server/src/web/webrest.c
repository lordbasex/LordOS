/* webrest.c — the tiers of a web app out of sight (webrest.h). */
#include "webrest.h"

/* what keeps a page running whatever the switch says: a call, music, a voice note being recorded, a sign-in on another
 * site, a download or a menu waiting */
static int kept(const WebRestIn *in) { return in->audio || in->capture || in->outside || in->busy; }
static double after(const WebRestIn *in) { return in->discard_ms > 0 ? in->discard_ms : WEBREST_DISCARD_MS; }

int webrest_tier(const WebRestIn *in, double now) {
    if (!in || in->visible) return WEBREST_SHOWN;
    double away = now - in->hidden_since;
    if (away < 0) away = 0;
    if (in->discard && !kept(in) && away >= after(in)) return WEBREST_DISCARD;
    return WEBREST_HIDDEN;
}

double webrest_next(const WebRestIn *in, double now) {
    if (!in || in->visible || !in->discard || kept(in)) return -1;
    return webrest_tier(in, now) == WEBREST_HIDDEN ? in->hidden_since + after(in) : -1;
}

const char *webrest_name(int tier) {
    switch (tier) {
    case WEBREST_SHOWN: return "shown";
    case WEBREST_HIDDEN: return "hidden";
    case WEBREST_DISCARD: return "discarded";
    default: return "?";
    }
}
