/* rdapd.c — lord-maild's domain-age lookups (rdap.h, docs/MAIL.md "Domain age"): a bounded cache on disk
 * ("rdap/cache", one "domain\tregistered\tchecked" line each) and the lookups themselves, on the thread of an "rdap"
 * request. Nothing here runs unless the person turned the lookup on (rdap_on, from the accounts file). */
#include "maild.h"
#include "rdap.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define RDAP_CACHE_MAX 5000
#define RDAP_TTL_OK (7 * 86400)         /* a registration date is looked up again after a week */
#define RDAP_TTL_FAIL 86400             /* an answer without one, or a failure, after a day */

int rdap_on;

typedef struct { char d[96]; int64_t reg, checked; } REnt;
static REnt *cache;
static int ncache, loaded;
static pthread_mutex_t rmu = PTHREAD_MUTEX_INITIALIZER;

static void load(void) {
    if (loaded) return;
    loaded = 1;
    cache = calloc(RDAP_CACHE_MAX, sizeof *cache);
    if (!cache) return;
    size_t n;
    char *t = fs_read("rdap/cache", &n, (size_t)1 << 20);
    for (char *l = t, *e; l && *l && ncache < RDAP_CACHE_MAX; l = e) {
        e = strchr(l, '\n');
        if (e) *e++ = 0; else e = l + strlen(l);
        char d[96];
        long long reg, ch;
        if (sscanf(l, "%95[^\t]\t%lld\t%lld", d, &reg, &ch) == 3 && rdap_domain_ok(d)) {
            REnt *r = &cache[ncache++];
            snprintf(r->d, sizeof r->d, "%s", d);
            r->reg = reg; r->checked = ch;
        }
    }
    free(t);
}

static void save(void) {
    JBuf b;
    jb_init(&b);
    for (int i = 0; i < ncache; i++) jb_printf(&b, "%s\t%lld\t%lld\n", cache[i].d, (long long)cache[i].reg, (long long)cache[i].checked);
    if (!b.oom) { fs_mkdirs("rdap"); fs_write("rdap/cache", b.p ? b.p : "", b.n); }
    jb_free(&b);
}

static REnt *find(const char *d) {
    for (int i = 0; i < ncache; i++) if (!strcmp(cache[i].d, d)) return &cache[i];
    return NULL;
}

int rdap_cached(const char *d, int64_t *reg) {
    int r = 0;
    pthread_mutex_lock(&rmu);
    load();
    REnt *e = cache ? find(d) : NULL;
    int64_t now = time(NULL);
    if (e && now - e->checked < (e->reg ? RDAP_TTL_OK : RDAP_TTL_FAIL)) { *reg = e->reg; r = 1; }
    pthread_mutex_unlock(&rmu);
    return r;
}

static void store(const char *d, int64_t reg) {
    pthread_mutex_lock(&rmu);
    load();
    if (cache) {
        REnt *e = find(d);
        if (!e) {
            if (ncache >= RDAP_CACHE_MAX) {          /* full: the oldest check goes */
                int o = 0;
                for (int i = 1; i < ncache; i++) if (cache[i].checked < cache[o].checked) o = i;
                e = &cache[o];
            } else e = &cache[ncache++];
            snprintf(e->d, sizeof e->d, "%s", d);
        }
        e->reg = reg;
        e->checked = time(NULL);
        save();
    }
    pthread_mutex_unlock(&rmu);
}

/* {"op":"rdap","domains":["a.example",…]}: looks up the ones not in the cache (at most RDAP_MAX_DOMAINS) */
void rdap_request(uint32_t id, const JVal *args) {
    if (!rdap_on) { reply_err(id, "off", ""); return; }
    const JVal *ds = json_get(args, "domains");
    if (!ds || ds->type != J_ARR) { reply_err(id, "bad-args", ""); return; }
    int k = 0, looked = 0;
    for (const JVal *e = ds->kid; e && k < RDAP_MAX_DOMAINS; e = e->next, k++) {
        if (e->type != J_STR || !rdap_domain_ok(e->str)) continue;
        int64_t reg;
        if (rdap_cached(e->str, &reg)) continue;
        char url[512];
        if (rdap_url(e->str, url, sizeof url)) continue;
        char *body = NULL, err[64];
        size_t n = 0;
        int64_t r = 0;
        if (!https_get_accept(url, "application/rdap+json, application/json", &body, &n, RDAP_MAX_BODY, err, sizeof err)) r = rdap_registered(body, n);
        else dbg("rdap: %s: %s", e->str, err);
        free(body);
        store(e->str, r);
        looked++;
    }
    JBuf b;
    jb_init(&b);
    jb_printf(&b, "{\"ok\":true,\"looked\":%d}", looked);
    reply_done(id, &b);
}
