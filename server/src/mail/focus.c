/* focus.c — Mail's Focused / Other rules and a message's importance (focus.h, docs/MAIL.md "Focused and Other"). */
#include "focus.h"
#include "mime.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* the value, trimmed and folded to lower case ASCII, into out */
static int header_low(const char *h, size_t hl, const char *name, char *out, size_t cap) {
    if (!mime_header(h, hl, name, out, cap)) return 0;
    char *s = out;
    while (*s == ' ' || *s == '\t') s++;
    if (s != out) memmove(out, s, strlen(s) + 1);
    size_t n = strlen(out);
    while (n && (out[n - 1] == ' ' || out[n - 1] == '\t' || out[n - 1] == '\r' || out[n - 1] == '\n')) out[--n] = 0;
    for (char *p = out; *p; p++) *p = (char)tolower((unsigned char)*p);
    return 1;
}

uint32_t focus_header_hints(const char *h, size_t hl) {
    if (!h || !hl) return 0;
    uint32_t f = 0;
    char v[512];
    if (header_low(h, hl, "List-Unsubscribe", v, sizeof v) && v[0]) f |= FOCUS_BULK;
    if (header_low(h, hl, "List-Id", v, sizeof v) && v[0]) f |= FOCUS_BULK;
    if (header_low(h, hl, "Precedence", v, sizeof v) && (!strcmp(v, "bulk") || !strcmp(v, "list") || !strcmp(v, "junk"))) f |= FOCUS_BULK;
    if (header_low(h, hl, "Auto-Submitted", v, sizeof v) && v[0] && strncmp(v, "no", 2)) f |= FOCUS_BULK;
    /* (Mail roadmap stage 6) mail that asks for no automatic reply: a bounce's empty Return-Path, Exchange's suppress list */
    if (header_low(h, hl, "Return-Path", v, sizeof v) && (!strcmp(v, "<>") || !strcmp(v, "< >"))) f |= FOCUS_NOAUTO;
    if (header_low(h, hl, "X-Auto-Response-Suppress", v, sizeof v) && (strstr(v, "all") || strstr(v, "oof") || strstr(v, "autoreply"))) f |= FOCUS_NOAUTO;
    /* importance: the first field that says something wins (X-Priority, then Importance, then Priority) */
    if (header_low(h, hl, "X-Priority", v, sizeof v) && v[0] >= '1' && v[0] <= '5') {
        if (v[0] <= '2') f |= FOCUS_PRIO_HIGH; else if (v[0] >= '4') f |= FOCUS_PRIO_LOW;
    } else if (header_low(h, hl, "Importance", v, sizeof v) && v[0]) {
        if (!strcmp(v, "high")) f |= FOCUS_PRIO_HIGH; else if (!strcmp(v, "low")) f |= FOCUS_PRIO_LOW;
    } else if (header_low(h, hl, "Priority", v, sizeof v) && v[0]) {
        if (!strcmp(v, "urgent")) f |= FOCUS_PRIO_HIGH; else if (!strcmp(v, "non-urgent")) f |= FOCUS_PRIO_LOW;
    }
    return f;
}

/* ---- the address set: open addressing, FNV-1a on the folded address ---- */

static uint64_t hash(const char *s) {
    uint64_t h = 1469598103934665603ull;
    for (; *s; s++) { h ^= (unsigned char)*s; h *= 1099511628211ull; }
    return h;
}

/* folds e (up to its end or `end`) into out; 0 when it is not an address */
static int fold(const char *e, const char *end, char *out, size_t cap) {
    while (e < end && (*e == ' ' || *e == '\t' || *e == '<')) e++;
    size_t n = 0;
    int at = 0;
    for (; e < end && *e && *e != '>' && *e != ' ' && *e != ',' && n + 1 < cap; e++) {
        if (*e == '@') at++;
        out[n++] = (char)tolower((unsigned char)*e);
    }
    out[n] = 0;
    return n > 2 && at == 1 && out[0] != '@' && out[n - 1] != '@';
}

void focus_set_init(FocusSet *s) { memset(s, 0, sizeof *s); }

void focus_set_free(FocusSet *s) {
    for (size_t i = 0; i < s->cap; i++) free(s->slot[i]);
    free(s->slot);
    memset(s, 0, sizeof *s);
}

static int grow(FocusSet *s) {
    size_t nc = s->cap ? s->cap * 2 : 256;
    char **ns = calloc(nc, sizeof *ns);
    if (!ns) return -1;
    for (size_t i = 0; i < s->cap; i++) {
        if (!s->slot[i]) continue;
        size_t k = (size_t)hash(s->slot[i]) & (nc - 1);
        while (ns[k]) k = (k + 1) & (nc - 1);
        ns[k] = s->slot[i];
    }
    free(s->slot);
    s->slot = ns;
    s->cap = nc;
    return 0;
}

static void add_folded(FocusSet *s, const char *a) {
    if (s->n >= FOCUS_SET_MAX) return;
    if ((s->n + 1) * 2 > s->cap && grow(s)) return;
    size_t k = (size_t)hash(a) & (s->cap - 1);
    while (s->slot[k]) { if (!strcmp(s->slot[k], a)) return; k = (k + 1) & (s->cap - 1); }
    if (!(s->slot[k] = strdup(a))) return;
    s->n++;
}

void focus_set_add(FocusSet *s, const char *email) {
    char a[320];
    if (email && fold(email, email + strlen(email), a, sizeof a)) add_folded(s, a);
}

int focus_set_has(const FocusSet *s, const char *email) {
    char a[320];
    if (!s->cap || !email || !fold(email, email + strlen(email), a, sizeof a)) return 0;
    size_t k = (size_t)hash(a) & (s->cap - 1);
    while (s->slot[k]) { if (!strcmp(s->slot[k], a)) return 1; k = (k + 1) & (s->cap - 1); }
    return 0;
}

void focus_set_add_list(FocusSet *s, const char *list) {
    if (!list) return;
    /* each entry is "Name <addr>" or a bare address, separated by commas (a name never holds '<') */
    const char *p = list;
    while (*p) {
        const char *end = strchr(p, ',');
        if (!end) end = p + strlen(p);
        const char *lt = memchr(p, '<', (size_t)(end - p));
        char a[320];
        if (fold(lt ? lt + 1 : p, end, a, sizeof a)) add_folded(s, a);
        p = *end ? end + 1 : end;
    }
}

int focus_is_focused(uint32_t hints, const char *from_email, const FocusSet *known) {
    if (!(hints & FOCUS_BULK)) return 1;
    return known && focus_set_has(known, from_email);
}

int focus_decide(uint32_t hints, const char *from_email, const FocusSet *known, const FocusSet *yes, const FocusSet *no) {
    if (no && focus_set_has(no, from_email)) return 0;
    if (yes && focus_set_has(yes, from_email)) return 1;
    return focus_is_focused(hints, from_email, known);
}
