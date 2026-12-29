/* vcloudp.c — what comes next for a vault in step with an account (vcloudp.h) */
#include "vcloudp.h"
#include "../pkg/crypto.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const needs[] = { VC_NEEDS, NULL };
static int need_ok(const char *s) { for (int i = 0; needs[i]; i++) if (!strcmp(needs[i], s)) return 1; return 0; }
static void no_brought(VcRec *r) { r->have_brought = 0; memset(r->brought, 0, 32); memset(&r->brought_at, 0, sizeof r->brought_at); r->need[0] = 0; }

int vc_next(VcRec *r, const VcHere *h, const CoStat *s, int open) {
    if (s->there != 1) {
        no_brought(r);
        if (r->have_there) { snprintf(r->need, sizeof r->need, "gone"); return VC_NEED; }
        return !h->have ? VC_AWAY : h->ours ? VC_SEND : VC_OPEN;
    }
    if (!strcmp(r->need, "gone")) r->need[0] = 0;
    if (r->have_brought && !co_same(s, &r->brought_at)) no_brought(r);      /* it is another one by now */
    if (r->have_brought) return r->need[0] ? VC_NEED : open ? VC_JOIN : VC_OPEN;
    r->need[0] = 0;
    if (!r->have_there || !co_same(s, &r->at) || (h->doubt && !s->hash[0])) return VC_BRING;
    if (!h->have) return VC_AWAY;
    if (!memcmp(h->sha, r->there, 32)) return VC_REST;
    return h->ours ? VC_SEND : VC_OPEN;
}
int vc_came(VcRec *r, const VcHere *h, const CoStat *s, const uint8_t sha[32]) {
    int known = r->have_there && !memcmp(sha, r->there, 32), here = h->have && !memcmp(sha, h->sha, 32), sent = r->have_sending && !memcmp(sha, r->sending, 32);
    if (known || here || sent) { vc_sent(r, s, sha); return 0; }
    r->have_brought = 1;
    memcpy(r->brought, sha, 32);
    r->brought_at = *s;
    r->need[0] = 0;
    return 1;
}
void vc_sent(VcRec *r, const CoStat *s, const uint8_t sha[32]) {
    no_brought(r);
    r->have_there = 1;
    memcpy(r->there, sha, 32);
    r->at = *s;
    r->have_sending = 0;
    memset(r->sending, 0, 32);
}
int vc_done(VcRec *r, const char *result) {
    if (!r->have_brought) return -1;
    int joined = !strcmp(result, "joined"), weaker = !strcmp(result, "weaker");
    if (weaker && r->again) { snprintf(r->need, sizeof r->need, "again"); return 0; }      /* it came back: something there saves it so each time */
    if (joined || weaker) {
        CoStat at = r->brought_at;
        uint8_t sha[32];
        memcpy(sha, r->brought, 32);
        vc_sent(r, &at, sha);                                /* that is what is there, and all of it is here */
        r->again = weaker;
        return 0;
    }
    if (!need_ok(result) || !strcmp(result, "gone")) return -1;
    snprintf(r->need, sizeof r->need, "%s", result);
    return 0;
}
int vc_force(VcRec *r, const char *what, const CoStat *s) {
    if (!strcmp(what, "again")) { if (strcmp(r->need, "gone") || s->there != 0) return -1; r->need[0] = 0; r->have_there = r->have_sending = 0; memset(&r->at, 0, sizeof r->at); return 0; }
    if (strcmp(what, "send") || !r->need[0] || !r->have_brought || !co_same(s, &r->brought_at)) return -1;
    CoStat at = r->brought_at;                               /* the person says that it goes: it was read, so what is there isn't lost unseen */
    uint8_t sha[32];
    memcpy(sha, r->brought, 32);
    vc_sent(r, &at, sha);
    r->again = 0;
    return 0;
}

static int hex32(const char *s, uint8_t o[32]) { return strlen(s) == 64 && !hex_decode(s, o, 32) ? 0 : -1; }
static int plain(const char *s) { for (; *s; s++) if ((unsigned char)*s < 0x20 || *s == 0x7f) return 0; return 1; }
static int stat_in(CoStat *s, char *a) {                     /* size|when|hash */
    char *b = strchr(a, '|'), *c = b ? strchr(b + 1, '|') : NULL, *e;
    if (!c) return -1;
    *b = *c = 0;
    s->there = 1;
    s->size = strtoll(a, &e, 10);
    if (*e || e == a || s->size < 0 || strlen(b + 1) >= sizeof s->when || strlen(c + 1) >= sizeof s->hash || strchr(c + 1, '|')) return -1;
    snprintf(s->when, sizeof s->when, "%s", b + 1);
    snprintf(s->hash, sizeof s->hash, "%s", c + 1);
    return 0;
}
#define HEAD "lordos-vault-cloud 1\n"
int vc_parse(VcRec *r, const char *text, size_t n) {
    static const char *const once[] = { "account", "object", "there", "at", "brought", "from", "sending", "need", "again", "checked", NULL };
    VcRec v;
    char b[VC_TEXT];
    unsigned seen = 0;
    int ended = 0;
    memset(&v, 0, sizeof v);
    if (n >= sizeof b || n < sizeof HEAD || memcmp(text, HEAD, sizeof HEAD - 1) || memchr(text, 0, n)) return -1;
    memcpy(b, text, n);
    b[n] = 0;
    for (char *l = b + sizeof HEAD - 1, *e; *l; l = e + 1) {
        if (!(e = strchr(l, '\n')) || ended) return -1;
        *e = 0;
        if (!strcmp(l, "end")) { ended = 1; continue; }
        char *a = strchr(l, ' ');
        int k = 0;
        if (!a || !plain(a + 1)) return -1;
        *a++ = 0;
        while (once[k] && strcmp(once[k], l)) k++;
        if (!once[k]) continue;                              /* of a later version */
        if (seen & 1u << k) return -1;
        seen |= 1u << k;
        char *x;
        int bad = 0;
        switch (k) {
        case 0: bad = strlen(a) != 9 || a[0] != 'c' || strspn(a + 1, "0123456789abcdef") != 8; if (!bad) memcpy(v.account, a, 10); break;
        case 1: bad = !a[0] || strlen(a) >= sizeof v.object; if (!bad) snprintf(v.object, sizeof v.object, "%s", a); break;
        case 2: bad = hex32(a, v.there); v.have_there = 1; break;
        case 3: bad = stat_in(&v.at, a); break;
        case 4: bad = hex32(a, v.brought); v.have_brought = 1; break;
        case 5: bad = stat_in(&v.brought_at, a); break;
        case 6: bad = hex32(a, v.sending); v.have_sending = 1; break;
        case 7: bad = !need_ok(a); if (!bad) snprintf(v.need, sizeof v.need, "%s", a); break;
        case 8: v.again = !strcmp(a, "1"); break;
        default: v.checked = strtoll(a, &x, 10); bad = *x || v.checked < 0;
        }
        if (bad) return -1;
    }
    if (!ended || !v.account[0] || !v.object[0] || v.have_there != (v.at.there == 1) || v.have_brought != (v.brought_at.there == 1)) return -1;
    *r = v;
    return 0;
}
int vc_text(const VcRec *r, char *out, size_t cap) {
    size_t o = 0;
    char h[65];
#define PUT(...) do { int k_ = snprintf(out + o, cap - o, __VA_ARGS__); if (k_ < 0 || (size_t)k_ >= cap - o) return -1; o += (size_t)k_; } while (0)
    PUT(HEAD "account %s\nobject %s\n", r->account, r->object);
    if (r->have_there) { hex_encode(r->there, 32, h); PUT("there %s\nat %lld|%s|%s\n", h, r->at.size, r->at.when, r->at.hash); }
    if (r->have_brought) { hex_encode(r->brought, 32, h); PUT("brought %s\nfrom %lld|%s|%s\n", h, r->brought_at.size, r->brought_at.when, r->brought_at.hash); }
    if (r->have_sending) { hex_encode(r->sending, 32, h); PUT("sending %s\n", h); }
    if (r->need[0]) PUT("need %s\n", r->need);
    if (r->again) PUT("again 1\n");
    if (r->checked) PUT("checked %lld\n", r->checked);
    PUT("end\n");
#undef PUT
    return (int)o;
}
int vc_wait(int fails, int open) { return fails <= 0 ? (open ? 300 : 1800) : fails == 1 ? 300 : fails == 2 ? 900 : 3600; }
