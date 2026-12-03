/* seckeep.c — see seckeep.h. */
#include "seckeep.h"
#include "../hw/pkfield.h"

#include <string.h>

typedef struct { PkField f; int have_page, token, forever; char tag[SECKEEP_TAG], target[SECKEEP_TARGET]; double at; } Kept;
static Kept kept[SECKEEP_MAX];
static int last;
static double (*now_fn)(void);

static double now(void) { return now_fn ? now_fn() : 0; }
void seckeep_init(double (*now_ms)(void)) { now_fn = now_ms; }

static int tag_ok(const char *t) {
    size_t n = t ? strlen(t) : 0;
    if (!n || n >= SECKEEP_TAG) return 0;
    for (size_t i = 0; i < n; i++) if (t[i] < 'a' || t[i] > 'z') return 0;
    return 1;
}
static int target_ok(const char *t) {
    size_t n = t ? strlen(t) : 0;
    if (!n || n >= SECKEEP_TARGET) return 0;
    for (size_t i = 0; i < n; i++) if ((unsigned char)t[i] < 0x20 || t[i] == 0x7f) return 0;
    return 1;
}
static void drop(Kept *k) {
    if (k->have_page) pkf_wipe(&k->f);
    k->token = 0;
    k->tag[0] = 0;
    memset(k->target, 0, sizeof k->target);
}
static int is_for(const Kept *k, const char *tag, const char *target) { return k && tag && target && !strcmp(k->tag, tag) && !strcmp(k->target, target); }
static int expired(const Kept *k) { return !k->forever && now() - k->at >= SECKEEP_MS; }
static Kept *find(int token) {
    if (token <= 0) return NULL;
    for (int i = 0; i < SECKEEP_MAX; i++) {
        if (kept[i].token != token) continue;
        if (expired(&kept[i])) { drop(&kept[i]); return NULL; }     /* its time is up, whether or not the tick came */
        return &kept[i];
    }
    return NULL;
}

int seckeep_put(const char *tag, const char *target, const char *text, size_t bytes, int forever) {
    if (!tag_ok(tag) || !target_ok(target) || !text || !bytes || bytes >= PKF_MAX || memchr(text, 0, bytes) || last >= 0x3fffffff) return -1;
    seckeep_tick();
    for (int i = 0; i < SECKEEP_MAX; i++) {
        Kept *k = &kept[i];
        if (k->token) continue;
        if (!k->have_page) { if (pkf_open(&k->f)) return -1; k->have_page = 1; }
        pkf_wipe(&k->f);
        memcpy(k->f.buf, text, bytes);
        k->f.len = bytes;
        k->token = ++last;                  /* never reused in a session */
        k->forever = !!forever;
        k->at = now();
        memcpy(k->tag, tag, strlen(tag) + 1);
        memcpy(k->target, target, strlen(target) + 1);
        return k->token;
    }
    return -1;
}

int seckeep_is(int token, const char *tag, const char *target) { return is_for(find(token), tag, target); }

int seckeep_use(int token, const char *tag, const char *target, void (*use)(const char *text, size_t bytes, void *ctx), void *ctx) {
    Kept *k = find(token);
    if (!is_for(k, tag, target) || !use) return -1;
    use(k->f.buf, k->f.len, ctx);
    return 0;
}

int seckeep_drop(int token) {
    for (int i = 0; token > 0 && i < SECKEEP_MAX; i++) if (kept[i].token == token) { drop(&kept[i]); return 0; }
    return -1;
}

void seckeep_wipe_all(void) { for (int i = 0; i < SECKEEP_MAX; i++) if (kept[i].token) drop(&kept[i]); }
void seckeep_tick(void) { for (int i = 0; i < SECKEEP_MAX; i++) if (kept[i].token && expired(&kept[i])) drop(&kept[i]); }
int seckeep_count(void) { int n = 0; for (int i = 0; i < SECKEEP_MAX; i++) if (kept[i].token) n++; return n; }

size_t seckeep_test_bytes(void) { size_t n = 0; for (int i = 0; i < SECKEEP_MAX; i++) if (kept[i].token) n += kept[i].f.len; return n; }
int seckeep_test_clean(void) {
    for (int s = 0; s < SECKEEP_MAX; s++) {
        if (!kept[s].have_page) continue;
        for (size_t i = 0; i < PKF_MAX; i++) if (kept[s].f.buf[i]) return 0;
    }
    return 1;
}
