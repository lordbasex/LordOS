/* secvault.c — see secvault.h. */
#include "secvault.h"
#include "secuse.h"
#include "../sec/json.h"
#include "../vault/vclient.h"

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

int secvault_entry_save(const char *entry, size_t entry_n, const char *text, size_t bytes) {
    size_t cap = entry_n + 2 * bytes + 128;
    char *j = cap < (1u << 20) ? malloc(cap) : NULL;
    if (!j) return SECVAULT_BAD;
    int n = secuse_entry_save(j, cap, entry, entry_n, text, bytes), r = SECVAULT_BAD;
    if (n > 0) {
        char *rep = NULL;
        size_t rl = 0;
        if (vc_request_wait(j, (size_t)n, &rep, &rl, SECVAULT_MS) || !rep) r = SECVAULT_FAILED;
        else {
            JDoc d;
            r = SECVAULT_FAILED;
            if (!json_parse(rep, rl, &d, NULL, 0)) { r = json_bool(d.root, "ok", 0) ? SECVAULT_OK : why(d.root); json_free(&d); }
        }
        if (rep) { explicit_bzero(rep, rl); free(rep); }
    }
    explicit_bzero(j, cap);
    free(j);
    return r;
}
