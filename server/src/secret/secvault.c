/* secvault.c — see secvault.h. */
#include <time.h>
#include "secvault.h"
#include "secuse.h"
#include "../sec/json.h"
#include "../vault/vclient.h"
#include "../vault/vfill.h"
#include "../vault/vplace.h"

#include <stdlib.h>
#include <string.h>

int secvault_owner_ok(const char *owner) {
    static const char *const ok[] = { "settings", "files", "databases", "player", "mail" };
    for (size_t i = 0; owner && i < sizeof ok / sizeof ok[0]; i++) if (!strcmp(owner, ok[i])) return 1;
    return 0;
}

static int why(const JVal *root) {
    const char *e = json_str(root, "error");
    if (!e) return SECVAULT_FAILED;
    return !strcmp(e, "locked") ? SECVAULT_LOCKED : !strcmp(e, "no-keyring") ? SECVAULT_NOKEYRING : !strcmp(e, "not-found") ? SECVAULT_NONE : SECVAULT_FAILED;
}

/* asks, and gives the text at path (member, or member.member2) to use; the answer's copies are wiped */
static int ask(const char *req, size_t n, const char *member, const char *member2, SecVaultUse use, void *ctx) {
    char *rep = NULL;
    size_t rl = 0;
    if (vc_request_wait(req, n, &rep, &rl, SECVAULT_MS) || !rep) { free(rep); return SECVAULT_FAILED; }
    int r = SECVAULT_FAILED;
    JDoc d;
    if (!json_parse(rep, rl, &d, NULL, 0)) {
        const JVal *v = json_get(d.root, member);
        if (v && member2) v = json_get(v, member2);
        if (!json_bool(d.root, "ok", 0)) r = why(d.root);
        else if (!v || v->type != J_STR || !v->len) r = SECVAULT_NONE;
        else { if (use) use(v->str, v->len, ctx); r = SECVAULT_OK; }
        if (v && v->type == J_STR) explicit_bzero((char *)v->str, v->len);     /* the parser's copy (as term/termfill.c) */
        json_free(&d);
    }
    explicit_bzero(rep, rl);
    free(rep);
    return r;
}

enum { W_KEYRING, W_ENTRY, W_SAVE };
#define FIRST (-1)                      /* asked as with one vault; else the vault's number */
static struct { int id, what; time_t at; SecVaultDone done; void *ctx; long no; unsigned open; } waiting[SECVAULT_ASYNC];      /* no, open: of W_ENTRY and W_SAVE */
#define SECVAULT_ASYNC_OLD 30          /* seconds: an answer that never came (lord-vault gone) gives its place back */
static time_t mono(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return ts.tv_sec; }

static int limit(int what) { return what == W_KEYRING ? SECVAULT_ASYNC_OLD : what == W_SAVE ? SECVAULT_SAVE_S : SECVAULT_OF_S; }
static void too_old(int all) {
    for (int i = 0; i < SECVAULT_ASYNC; i++) {
        int what = waiting[i].what;
        if (waiting[i].id && (all || what != W_KEYRING) && mono() - waiting[i].at > limit(what)) {
            SecVaultDone old = waiting[i].done; void *octx = waiting[i].ctx;
            waiting[i].id = 0;
            old(what == W_KEYRING ? SECVAULT_FAILED : SECVAULT_LATE, NULL, 0, octx);
        }
    }
}
static int free_place(void) {
    too_old(1);
    for (int i = 0; i < SECVAULT_ASYNC; i++) if (!waiting[i].id) return i;
    return -1;
}

int secvault_keyring_async(const char *owner, const char *service, const char *account, SecVaultDone done, void *ctx) {
    char j[SECUSE_MAX];
    int slot = free_place();
    if (slot < 0 || !done || !secvault_owner_ok(owner)) return -1;
    int n = secuse_kr_get(j, sizeof j, owner, service, account ? account : "");
    int id = n > 0 ? vc_request_private(j, (size_t)n) : -1;
    if (id <= 0) return -1;
    waiting[slot].id = id; waiting[slot].at = mono(); waiting[slot].done = done; waiting[slot].ctx = ctx;
    waiting[slot].what = W_KEYRING;
    return 0;
}

/* why nothing may come from that vault now, or be saved in it, or OK: asked when the person presses and when it answers */
static int closed(long no, unsigned open) {
    int can = no == FIRST ? VFILL_MAY : vfill_can((unsigned)no);
    return can == VFILL_WATCHED ? SECVAULT_WATCHED : can != VFILL_MAY || (no != FIRST && vc_vault_open((unsigned)no) != open) ? SECVAULT_LOCKED : SECVAULT_OK;
}
static int send_of(long no, unsigned open, int what, const char *j, int n, SecVaultDone done, void *ctx) {
    int slot = free_place(), shut = closed(no, open);
    if (slot < 0 || !done || n <= 0) return SECVAULT_BAD;
    if (shut) return shut;
    int id = no == FIRST ? vc_request_private(j, (size_t)n) : vc_request_private_of((unsigned)no, j, (size_t)n, VC_ANSWER, what == W_SAVE);
    if (id <= 0) return SECVAULT_FAILED;
    waiting[slot].id = id; waiting[slot].at = mono(); waiting[slot].done = done; waiting[slot].ctx = ctx;
    waiting[slot].what = what; waiting[slot].no = no; waiting[slot].open = open;
    return SECVAULT_OK;
}
int secvault_entry_of(unsigned no, unsigned open, const char *entry, SecVaultDone done, void *ctx) {
    char j[160];
    return send_of((long)no, open, W_ENTRY, j, secuse_entry_reveal(j, sizeof j, entry), done, ctx);
}
static int save_of(long no, unsigned open, const char *entry, size_t entry_n, const char *text, size_t bytes, SecVaultDone done, void *ctx) {
    size_t cap = entry_n + 2 * bytes + 128;
    char *j = cap < (1u << 20) ? malloc(cap) : NULL;
    if (!j) return SECVAULT_BAD;
    int r = send_of(no, open, W_SAVE, j, secuse_entry_save(j, cap, entry, entry_n, text, bytes), done, ctx);
    explicit_bzero(j, cap);
    free(j);
    return r;
}
int secvault_entry_save_of(unsigned no, unsigned open, const char *entry, size_t entry_n, const char *text, size_t bytes, SecVaultDone done, void *ctx) { return save_of((long)no, open, entry, entry_n, text, bytes, done, ctx); }
int secvault_entry_save(const char *entry, size_t entry_n, const char *text, size_t bytes, SecVaultDone done, void *ctx) { return save_of(FIRST, 0, entry, entry_n, text, bytes, done, ctx); }
int secvault_pending(void) { for (int i = 0; i < SECVAULT_ASYNC; i++) if (waiting[i].id && waiting[i].what != W_KEYRING) return 1; return 0; }
void secvault_tick(void) { too_old(0); }
int secvault_wait(void) {
    struct timespec ts;
    int w = -1;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    for (int i = 0; i < SECVAULT_ASYNC; i++) {
        if (!waiting[i].id || waiting[i].what == W_KEYRING) continue;
        long left = (long)(waiting[i].at + limit(waiting[i].what) + 1 - ts.tv_sec) * 1000 - ts.tv_nsec / 1000000 + 1;      /* too_old's whole seconds */
        if (left < 0) left = 0;
        if (w < 0 || left < w) w = (int)left;
    }
    return w;
}

int secvault_reply(unsigned id, const char *rep, size_t len) {
    int k = -1;
    for (int i = 0; i < SECVAULT_ASYNC && k < 0; i++) if (waiting[i].id > 0 && (unsigned)waiting[i].id == id) k = i;
    if (k < 0) return 0;
    SecVaultDone done = waiting[k].done;
    void *ctx = waiting[k].ctx;
    int what = waiting[k].what;
    waiting[k].id = 0;
    int r = SECVAULT_FAILED;
    JDoc d;
    if (rep && !json_parse(rep, len, &d, NULL, 0)) {
        const JVal *v = what == W_KEYRING ? json_get(json_get(d.root, "item"), "secret") : what == W_ENTRY ? json_get(d.root, "value") : NULL;
        const char *e = json_str(d.root, "error");
        int shut = what == W_ENTRY ? closed(waiting[k].no, waiting[k].open) : SECVAULT_OK;      /* locked while it was asked, or somebody else is here by now */
        if (what == W_SAVE && e && (!strcmp(e, "gone") || !strcmp(e, "crash"))) r = SECVAULT_LATE;      /* its process ended without a word: it may be saved */
        else if (!json_bool(d.root, "ok", 0)) r = why(d.root);
        else if (what == W_SAVE) { r = SECVAULT_OK; if (waiting[k].no != FIRST) vplace_saved_in((unsigned)waiting[k].no); }
        else if (shut) r = shut;
        else if (!v || v->type != J_STR || !v->len) r = SECVAULT_NONE;
        else r = SECVAULT_OK;
        done(r, r == SECVAULT_OK && v ? v->str : NULL, r == SECVAULT_OK && v ? v->len : 0, ctx);
        if (v && v->type == J_STR) explicit_bzero((char *)v->str, v->len);
        json_free(&d);
    } else done(r, NULL, 0, ctx);
    return 1;
}

int secvault_keyring(const char *owner, const char *service, const char *account, SecVaultUse use, void *ctx) {
    char j[SECUSE_MAX];
    if (!secvault_owner_ok(owner)) return SECVAULT_BAD;
    int n = secuse_kr_get(j, sizeof j, owner, service, account ? account : "");
    return n > 0 ? ask(j, (size_t)n, "item", "secret", use, ctx) : SECVAULT_BAD;
}

int secvault_entry(const char *entry, SecVaultUse use, void *ctx) {
    char j[160];
    int n = secuse_entry_reveal(j, sizeof j, entry);
    return n > 0 ? ask(j, (size_t)n, "value", NULL, use, ctx) : SECVAULT_BAD;
}

int secvault_keyring_set(const char *owner, const char *service, const char *account, const char *label, const char *text, size_t bytes) {
    char j[SECUSE_MAX * 2];
    if (!secvault_owner_ok(owner)) return -1;
    int n = secuse_kr_set(j, sizeof j, owner, service, account ? account : "", label ? label : "", text, bytes);
    int id = n > 0 ? vc_request_private(j, (size_t)n) : -1;     /* its answer reaches nobody (brokerkr_tick drops it) */
    explicit_bzero(j, sizeof j);
    return id > 0 ? 0 : -1;
}
