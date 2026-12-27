/* droidcamhub.c — the computer's camera for Android apps: plain logic (droidcamhub.h). */
#include "droidcamhub.h"
#include "../droid/droidagent.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int droidcam_card(const char *card, uid_t uid) {
    size_t n = sizeof DROIDCAM_CARD - 1;
    if (!card || strncmp(card, DROIDCAM_CARD, n)) return DROIDCAM_NOT;
    if (!card[n]) return DROIDCAM_SHARED;
    char mine[48];
    snprintf(mine, sizeof mine, "%s %u", DROIDCAM_CARD, (unsigned)uid);
    return strcmp(card, mine) ? DROIDCAM_OTHER : DROIDCAM_OWN;
}

int droidcam_card_is_android(const char *card) { return droidcam_card(card, (uid_t)-1) != DROIDCAM_NOT; }

int droidcam_conf(const char *text, size_t n, uid_t uid) {
    if (!text) return 0;
    int any = 0;
    /* only an options line of the module; a comment may name the label too */
    for (size_t i = 0; i < n;) {
        size_t e = i;
        while (e < n && text[e] != '\n') e++;
        static const char head[] = "options v4l2loopback ";
        if (e - i > sizeof head - 1 && !memcmp(text + i, head, sizeof head - 1)) {
            const char *l = text + i, *end = text + e;
            const char *lab = memmem(l, (size_t)(end - l), "card_label=\"", 12);
            for (const char *p = lab ? lab + 12 : end; p < end && *p != '"';) {
                const char *q = p;
                while (q < end && *q != ',' && *q != '"') q++;
                char one[48];
                if ((size_t)(q - p) < sizeof one) {
                    memcpy(one, p, (size_t)(q - p));
                    one[q - p] = 0;
                    int k = droidcam_card(one, uid);
                    if (k == DROIDCAM_OWN || k == DROIDCAM_SHARED) return 1;
                    if (k) any = 1;
                }
                p = q < end && *q == ',' ? q + 1 : q;
            }
        }
        i = e + 1;
    }
    return any ? 2 : 0;
}

int droidcam_lend(const DroidCamIn *in) {
    return !in->gate && in->allowed && !in->restricted && in->device && in->running && !in->failed;
}

int droidcam_writer(const DroidCamIn *in) {
    return !in->gate && in->device && in->running && !in->failed && ((in->allowed && !in->restricted) || in->lent);
}

int droidcam_show(const DroidCamIn *in) {
    if (!droidcam_lend(in) || in->agent || in->others > 0) return DROIDCAM_SHOW_OFF;
    /* without the module's own count nobody can say when to close the camera: it stays closed */
    if (!in->lent || in->frozen || in->readers <= 0) return DROIDCAM_SHOW_IDLE;
    return DROIDCAM_SHOW_CAMERA;
}

int droidcam_use_event(DroidCamUse *u, int count, unsigned seq) {
    int missed = u->have && seq != u->seq + 1;
    int came = count > 0 && (count > u->readers || missed || !u->have);
    int changed = count != u->readers || came;
    u->have = 1;
    u->seq = seq;
    u->readers = count;
    if (came) u->arrived = 1;
    return changed;
}

int droidcam_agent(int agent, int was, int readers, int arrived, int agent_now) {
    if (readers <= 0) return 0;
    return agent || ((readers > was || arrived) && agent_now);
}

int droidagent_rule(int owns, double age_s, int droid_agent) {
    return owns || (age_s >= 0 && age_s < DROIDAGENT_WAIT_S) || droid_agent;
}

const char *droidcam_why(const DroidCamIn *in) {
    if (in->gate) return "gate";
    if (!in->allowed) return "off";
    if (in->restricted) return "restricted";
    if (!in->device) return "device";
    if (!in->running) return "stopped";
    if (in->failed) return "failed";
    if (!in->lent) return "waiting";
    if (in->frozen) return "paused";
    if (in->readers <= 0) return "ready";
    if (in->others > 0) return "shared";
    if (in->agent) return "agent";
    return "reading";
}

int droidcam_name_ok(const char *name) {
    size_t n = name ? strlen(name) : 0;
    if (n < 1 || n > 31) return 0;
    for (size_t i = 0; i < n; i++) if ((unsigned char)name[i] < 0x20 || name[i] == 0x7f || name[i] == '"' || name[i] == '\\') return 0;
    return 1;
}

int droidcam_fit(int sw, int sh, int dw, int dh, int *x, int *y, int *w, int *h) {
    if (sw < 2 || sh < 2 || dw < 2 || dh < 2 || sw > 8192 || sh > 8192 || dw > 8192 || dh > 8192) return -1;
    long bw = dw, bh = (long)dw * sh / sw;
    if (bh > dh) { bh = dh; bw = (long)dh * sw / sh; }
    bw &= ~1L;
    bh &= ~1L;
    if (bw < 2) bw = 2;
    if (bh < 2) bh = 2;
    *w = (int)bw;
    *h = (int)bh;
    *x = (int)((dw - bw) / 2) & ~1;
    *y = (int)((dh - bh) / 2) & ~1;
    return 0;
}

size_t droidcam_jpeg(const unsigned char *p, size_t n, size_t max) {
    if (!p || n < 4 || p[0] != 0xff || p[1] != 0xd8 || p[2] != 0xff) return 0;
    while (n > 4 && p[n - 1] == 0) n--;             /* many webcams pad the frame with zeros */
    if (p[n - 2] != 0xff || p[n - 1] != 0xd9 || n > max) return 0;
    return n;
}
