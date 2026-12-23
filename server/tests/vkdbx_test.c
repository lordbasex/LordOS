/* vkdbx_test.c — changing how a .kdbx vault opens is all or nothing (src/vault/vkdbx.c change_keys, kd_create).
 *
 * lord-vault's own code (vault.c, vkdbx.c, kdbxmap.c, kways.c) and lord-server's (vplace.c, over its socket and thread) in
 * one process. Every change of keys is made with a failure in each place it can fail: each step of either side, each answer
 * that doesn't arrive, memory that ends, the disk that goes away, another program writing the file at that moment, and both
 * killed. After each: who opens the file on the disk, what is in memory and our copy of the ways, and that the vault goes on
 * working. Two answers are right: it was done, and everything is the new; or it wasn't, and everything is the old. */
#include "../src/vault/vkdbx.c"
#include "vault/ctap2.h"
#include "vault/vplace.h"
#include "fsops.h"
#include "monocypher.h"

#include <dirent.h>
#include <ftw.h>
#include <limits.h>
#include <stdarg.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/wait.h>

extern long sm_test_fail;
void vault_test_open(int fd);
void vault_test_request(VMsg *m);

static int fails, total;
static char ctx[200];
static void check_(int ok, const char *what, int line) { total++; if (!ok) { fails++; if (fails < 60) printf("FAIL line %d: %s [%s]\n", line, what, ctx); } }
#define ok(c, w) check_(!!(c), w, __LINE__)

/* ---- the security keys: their credential's first byte is which one ---- */
static int plugged;
static void secret_of(int key, const uint8_t salt[32], uint8_t out[32]) { uint8_t k[32] = { (uint8_t)key, 77 }; crypto_blake2b_keyed(out, 32, k, 32, salt, 32); }
int fido_hmac_secret(int fd, const char *pin, const uint8_t *cred, size_t cl, const uint8_t salt[32], uint8_t out[32], int ms, FidoStatusCb cb, void *ud) {
    (void)fd; (void)pin; (void)ms; (void)cb; (void)ud;
    if (!cl || cred[0] != plugged) return FIDO_ERR_NO_CREDENTIAL;
    secret_of(plugged, salt, out);
    return FIDO_OK;
}
int fido_make_credential(int fd, const char *pin, uint8_t *cred, size_t *cl, int ms, FidoStatusCb cb, void *ud) {
    (void)fd; (void)pin; (void)ms; (void)cb; (void)ud;
    memset(cred, 0, 32); cred[0] = (uint8_t)plugged; vc_random(cred + 1, 31); *cl = 32;
    return FIDO_OK;
}
const char *fido_strerror(int e) { return e ? "error" : "ok"; }

/* ---- a home, lord-server's side, and lord-vault's ---- */
static char home[1024], tpl[1024];
static int app = -1;
static char *P(const char *p) { static char b[8][1400]; static int i; char *o = b[i++ & 7]; snprintf(o, 1400, "%s/%s", home, p); return o; }
static void sh(const char *f, ...) { char c[4 * PATH_MAX]; va_list a; va_start(a, f); vsnprintf(c, sizeof c, f, a); va_end(a); if (system(c)) { printf("sh: %s\n", c); _exit(8); } }
/* takes away a folder of this test's own, and nothing outside it */
static char root[PATH_MAX];
static int gone(const char *p, const struct stat *st, int f, struct FTW *w) { (void)st; (void)f; (void)w; return strncmp(p, root, strlen(root)) ? -1 : remove(p); }
static void clear(const char *p) { if (root[0] && !strncmp(p, root, strlen(root))) nftw(p, gone, 16, FTW_DEPTH | FTW_PHYS); }
#define VDIR ".local/share/lordos/vault"
#define FILE_ "Docs/v.kdbx"
static void nothing(const char *j) { (void)j; }
static void server_up(void) {
    int s[2], a[2];
    if (vault_place_fd >= 0) close(vault_place_fd);
    fsops_init(home, "nobody-here");
    if (vplace_init(home, "nobody-here", nothing) || socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, s) || vplace_serve(s[1])) _exit(7);
    vault_place_fd = s[0];
    if (app < 0) { if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, a)) _exit(7); app = a[0]; vault_test_open(a[1]); }
    if (vault_dirfd >= 0) close(vault_dirfd);
    vault_dirfd = open(P(VDIR), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
}
static Vault *const V = &vaults[V_MAIN];
static char last[65536];
/* a request and its answer; "" when it was never answered */
static const char *ask_fd(const char *json, int fd) {
    VMsg m = { .kind = VW_REQ, .id = 1, .json = (char *)json, .len = strlen(json), .nfds = fd >= 0 };
    m.fds[0] = fd;
    long f = sm_test_fail;
    vault_test_request(&m);
    (void)f;
    long left = sm_test_fail;
    sm_test_fail = 0;
    if (fd >= 0) close(fd);
    last[0] = 0;
    for (struct pollfd p = { app, POLLIN, 0 }; poll(&p, 1, 0) > 0;) {
        VMsg r;
        if (vw_recv(app, &r, &vw_malloc)) break;
        if (r.kind == VW_REP) snprintf(last, sizeof last, "%s", r.json);
        vw_msg_free(&r, &vw_malloc);
    }
    sm_test_fail = left;
    return last;
}
static const char *ask(const char *json) { return ask_fd(json, -1); }
static const char *askf(const char *f, ...) { static char b[8192]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a); return ask(b); }
static int good_(const char *r) { return strstr(r, "\"ok\":true") != NULL; }
static int bad_(const char *r, const char *c) { char b[80]; snprintf(b, sizeof b, "\"error\":\"%s\"", c); return strstr(r, b) != NULL; }
static int field(const char *r, const char *k, char *o, size_t n) { char b[64]; snprintf(b, sizeof b, "\"%s\":\"", k); const char *p = strstr(r, b); o[0] = 0; if (!p) return 0; p += strlen(b); size_t i = 0; while (p[i] && p[i] != '"' && i + 1 < n) { o[i] = p[i]; i++; } o[i] = 0; return 1; }
static int file_fd(const char *text) { int fd = memfd_create("kf", 0); if (write(fd, text, strlen(text)) < 0) return -1; lseek(fd, 0, SEEK_SET); return fd; }

/* ---- who opens a file: a bit for each ---- */
enum { OLD_PW = 1, NEW_PW = 2, KEY_A = 4, KEY_B = 8, KEY_C = 16, REC_OLD = 32, REC_NEW = 64, FILE_K = 128 };
static char rec_old[48], rec_new[48];
static const char KF[] = "a key file of more than thirty-two bytes, as any of them";
static int opens_with(const uint8_t *b, size_t n, const KWays *w, int type, const VFactors *f) {
    Tries t;
    KdbxDoc d;
    int main = -1, r = 0;
    char e[64];
    tries_of(&t, w, type, f, &main);
    for (int i = 0; i < t.n && !r; i++) if (!kdbxw_open(&d, b, n, t.c[i], e, sizeof e)) { r = 1; kdbxw_free(&d); }
    return r;
}
static int who_file(const char *path, char *title, size_t tn, uint8_t *block, size_t *bn) {
    size_t n = 0, wn = 0;
    int fd = open(path, O_RDONLY), r = 0;
    uint8_t *b = read_all(fd, &n), s[32], h[32];
    if (fd >= 0) close(fd);
    if (title) title[0] = 0;
    if (!b) return -1;
    KWays w;
    memset(&w, 0, sizeof w);
    const uint8_t *x = kdbxw_public_of(b, n, KWAYS_ITEM, &wn);
    if (block) { *bn = x ? wn : 0; if (x) memcpy(block, x, wn); }
    if (x) kways_parse(&w, x, wn);
    r |= opens_with(b, n, &w, VS_PASSWORD, &(VFactors){ .password = "old" }) ? OLD_PW : 0;
    r |= opens_with(b, n, &w, VS_PASSWORD, &(VFactors){ .password = "new" }) ? NEW_PW : 0;
    vf_keyfile_hash((const uint8_t *)KF, sizeof KF - 1, h);
    r |= opens_with(b, n, &w, VS_KEYFILE, &(VFactors){ .keyfile = h, .kraw = (const uint8_t *)KF, .krawn = sizeof KF - 1 }) ? FILE_K : 0;
    r |= opens_with(b, n, &w, VS_RECOVERY, &(VFactors){ .recovery = rec_old }) ? REC_OLD : 0;
    if (rec_new[0]) r |= opens_with(b, n, &w, VS_RECOVERY, &(VFactors){ .recovery = rec_new }) ? REC_NEW : 0;
    for (int k = 1; k <= 3; k++) for (int i = 0; i < w.n; i++) if (w.w[i].type == KW_FIDO2 && w.w[i].cred[0] == k) {
        secret_of(k, w.w[i].salt, s);
        if (opens_with(b, n, &w, VS_FIDO2, &(VFactors){ .fido = s })) r |= KEY_A << (k - 1);
    }
    if (title) {
        const char *const pw[2] = { "old", "new" };
        for (int i = 0; i < 2 && !title[0]; i++) {
            KdbxDoc d;
            uint8_t c[32];
            char e[64];
            VModel m;
            kdbx_composite(pw[i], NULL, 0, c, e, sizeof e);
            if (kdbxw_open(&d, b, n, c, e, sizeof e)) continue;
            if (!kmap_load(&m, &d)) { for (int q = 0; q < m.n; q++) { size_t l = strlen(title); snprintf(title + l, tn - l, "%s;", m.e[q]->title); } vm_free(&m); }
            kdbxw_free(&d);
        }
    }
    free(b);
    return r;
}
static char *who_s(int w) { static char b[4][80]; static int i; char *o = b[i++ & 3]; snprintf(o, 80, "%s%s%s%s%s%s%s%s", w & OLD_PW ? "old " : "", w & NEW_PW ? "new " : "", w & KEY_A ? "A " : "", w & KEY_B ? "B " : "", w & KEY_C ? "C " : "", w & REC_OLD ? "rec " : "", w & REC_NEW ? "rec' " : "", w & FILE_K ? "file " : ""); return o; }

/* ---- a vault like anybody's: a password, two security keys, a recovery key, an item with an attachment ---- */
static void vault_up(void) {
    vault_lock(V);
    clear(P("Docs"));
    clear(P(".local"));
    sh("cp -a '%s/.' '%s/'", tpl, home);
    server_up();
    V->exists = 0;
}
static void make_template(void) {
    char j[2048];
    unsigned w;
    const char *why;
    sh("mkdir -p '%s' '%s'", P(VDIR), P("Docs"));
    server_up();
    unsigned t = vplace_candidate(P(FILE_), 0, &why, j, sizeof j);
    (void)w;
    ok(t && good_(askf("{\"op\":\"prepare\",\"what\":\"create\",\"to\":%u,\"title\":\"T\"}", t)), "prepared");
    ok(good_(ask("{\"op\":\"create\",\"method\":\"password\",\"password\":\"old\"}")) && field(last, "recovery", rec_old, sizeof rec_old), "created");
    ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"one\",\"f\":[{\"k\":\"password\",\"t\":\"hidden\",\"v\":\"s\"}]}}")), "an item");
    char id[40];
    field(last, "id", id, sizeof id);
    ok(good_(ask_fd((snprintf(j, sizeof j, "{\"op\":\"att-add\",\"id\":\"%s\",\"name\":\"f.txt\"}", id), j), file_fd("contents"))), "with an attachment");
    for (plugged = 1; plugged <= 2; plugged++) ok(good_(ask("{\"op\":\"slot-add\",\"method\":\"fido\",\"label\":\"Key\"}")), "a security key");
    vault_lock(V);
    ok(who_file(P(FILE_), NULL, 0, NULL, NULL) == (OLD_PW | KEY_A | KEY_B | REC_OLD), "all four open it");
    sh("mkdir -p '%s'; cp -a '%s/Docs' '%s/.local' '%s/'", tpl, home, home, tpl);
}
static const char *unlock_old(void) { return ask("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"old\"}"); }

/* ---- the changes ---- */
static char slotA[17];
static void find_slot(int key) { slotA[0] = 0; for (int i = 0; V->k && i < V->k->o->w.n; i++) if (V->k->o->w.w[i].cred[0] == key) way_id(&V->k->o->w.w[i], slotA); }
static int touch(int key) { plugged = key; return good_(ask("{\"op\":\"slot-add\",\"method\":\"fido\"}")); }
static void outside_password(void);

typedef struct { const char *name; int was, now, drops; void (*prep)(void); const char *req; int fd; } Change;
static void p_pw(void) { ask("{\"op\":\"prepare\",\"what\":\"change\"}"); touch(2); }
static void p_add(void) { plugged = 3; }
static void p_del(void) { find_slot(1); askf("{\"op\":\"prepare\",\"what\":\"change\",\"slot\":\"%s\"}", slotA); touch(2); }
static void p_rec(void) { ask("{\"op\":\"prepare\",\"what\":\"change\"}"); touch(1); touch(2); }
static void p_main(void) {
    ask("{\"op\":\"prepare\",\"what\":\"prove\"}");
    plugged = 1;
    ask("{\"op\":\"unlock\",\"method\":\"fido\"}");
    p_rec();
}
static void p_none(void) {}
#define ALL0 (OLD_PW | KEY_A | KEY_B | REC_OLD)
static const Change changes[] = {
    { "a new password, one key touched and one not", ALL0, NEW_PW | KEY_B | REC_NEW, 1, p_pw, "{\"op\":\"password-change\",\"old\":\"old\",\"password\":\"new\"}", 0 },
    { "a security key added", ALL0, ALL0 | KEY_C, 0, p_add, "{\"op\":\"slot-add\",\"method\":\"fido\",\"label\":\"Three\"}", 0 },
    { "a key file added", ALL0, ALL0 | FILE_K, 0, p_none, "{\"op\":\"slot-add\",\"method\":\"keyfile\"}", 1 },
    { "a security key taken off", ALL0, OLD_PW | KEY_B | REC_NEW, 1, p_del, NULL, 0 },
    { "a new recovery key", ALL0, OLD_PW | KEY_A | KEY_B | REC_NEW, 1, p_rec, "{\"op\":\"recovery-new\"}", 0 },
    { "a password added in the place of the one there, after proving who it is", ALL0, NEW_PW | KEY_A | KEY_B | REC_NEW, 1, p_main, "{\"op\":\"slot-add\",\"method\":\"password\",\"password\":\"new\"}", 0 },
    { "more work to try a password", ALL0, ALL0, 0, p_none, "{\"op\":\"vault-kdf\",\"level\":\"computers\"}", 0 },
};
static const char *run(const Change *c) {
    static char del[100];
    if (!c->req) { snprintf(del, sizeof del, "{\"op\":\"slot-del\",\"slot\":\"%s\"}", slotA); return ask(del); }
    return ask_fd(c->req, c->fd ? file_fd(KF) : -1);
}

/* what is in memory is what is on the disk, our copy says the same or isn't there, and nothing kept opens with less */
static void same_everywhere(int who, int after_ok, int forget) {
    static uint8_t db[KWAYS_BYTES], mb[KWAYS_BYTES];
    size_t dn = 0, mn;
    who_file(P(FILE_), NULL, 0, db, &dn);
    if (!V->k) { ok(0, "it is still open"); return; }
    mn = kways_write(&V->k->o->w, mb);
    ok(mn == dn && !memcmp(mb, db, mn), "in memory, the ways of the disk");
    size_t cn = 0;
    uint8_t *c = own_read(WAYS_FILE, &cn);
    ok(!c || (cn == dn + 9 && !memcmp(c + 9, db, dn)), "and in our copy");
    free(c);
    if (after_ok && forget) {
        DIR *d = opendir(P(VDIR "/kept"));
        for (struct dirent *e; d && (e = readdir(d));) if (e->d_name[0] != '.') { char p[PATH_MAX + 300]; snprintf(p, sizeof p, "%s/%s", P(VDIR "/kept"), e->d_name); int w = who_file(p, NULL, 0, NULL, NULL); ok((w | REC_NEW) == (who | REC_NEW), "the copies kept here don't open with what was taken away"); }
        if (d) closedir(d);
    }
}
/* the vault goes on: an item is saved, and the same people open it */
static void goes_on(int who) {
    char t[600];
    vkdbx_step = NULL;
    ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"after\",\"f\":[]}}")), "and it goes on saving");
    int w = who_file(P(FILE_), t, sizeof t, NULL, NULL);
    ok(w == who && strstr(t, "one;") && strstr(t, "after;"), "for the same people, with everything in it");
    if (w != who) printf("    %s-> %s\n", who_s(who), who_s(w));
    if (V->k) ok(!V->k->waiting && !V->k->behind, "with nothing waiting");
}

/* ---- where it fails ---- */
static int count, at;
static char where[64];
static int step_fail(const char *w) { if (++count != at) return 0; snprintf(where, sizeof where, "%.60s", w); return 1; }
static int pcount, pat, pmode;
static uint8_t *theirs; static size_t theirs_n;
static void outside_write(void) {
    int fd = open(P("Docs/.x"), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (write(fd, theirs, theirs_n) < 0 || rename(P("Docs/.x"), P(FILE_))) {}
    close(fd);
}
static void place_fail(const char *w) {
    if (++pcount != pat) return;
    snprintf(where, sizeof where, "%.60s", w);
    if (pmode == 1) rename(P("Docs"), P("Docs-away"));
    if (pmode == 2) outside_write();
    if (pmode == 3) _exit(0);
}

/* another program's version: the same key, one more item */
static void outside_make(void) {
    KdbxDoc d;
    uint8_t c[32], *b;
    size_t n = 0;
    char e[64];
    int fd = open(P(FILE_), O_RDONLY);
    uint8_t *f = read_all(fd, &n);
    close(fd);
    kdbx_composite("old", NULL, 0, c, e, sizeof e);
    if (kdbxw_open(&d, f, n, c, e, sizeof e)) _exit(6);
    free(f);
    XNode *x = kdbxw_entry_add(kdbxw_top(&d), NULL, time(NULL));
    kdbxw_str_set(x, "Title", "theirs", 0);
    if (kdbxw_write(&d, c, &b, &theirs_n, e, sizeof e)) _exit(6);
    theirs = malloc(theirs_n);
    memcpy(theirs, b, theirs_n);
    sm_free(b);
    kdbxw_free(&d);
}

static void after(const Change *c, const char *r, int maybe) {
    char t[600];
    int g = good_(r), forget = c->drops;
    rec_new[0] = 0;
    if (g) field(r, "recovery", rec_new, sizeof rec_new);
    ok(g || r[0], "it answers");
    ok(g || !strstr(r, "recovery"), "a change that wasn't made tells no recovery key");
    if (g && (c->now & REC_NEW)) ok(rec_new[0], "one that was, does");
    int w = who_file(P(FILE_), t, sizeof t, NULL, NULL), want = g ? c->now : c->was;
    if (!g && maybe && w != want) want = c->now & ~REC_NEW;      /* the answer was lost: one or the other, and it knows which */
    ok(w == want, g ? "done: the new ways, and only those" : "not done: the old ones, all of them");
    if (w != want) printf("    want %s, have %s (%s) at %s\n", who_s(want), who_s(w), r, where);
    ok(strstr(t, "one;") != NULL, "with its items");
    same_everywhere(want, g, forget);
    goes_on(w);
}

static int test_change(const Change *c) {
    int n1 = 0, n2 = 0, n3 = 0, n4 = 0, n5 = 0, refused = 0;
    /* it works */
    snprintf(ctx, sizeof ctx, "%s", c->name);
    vault_up(); unlock_old(); c->prep();
    const char *r = run(c);
    ok(good_(r), "it is done");
    if (!good_(r)) printf("    %s\n", r);
    after(c, r, 0);
    if (c->now & REC_NEW) { ok(V->k && V->k->o->rec_new, "a recovery key nobody said they kept is remembered"); ok(good_(ask("{\"op\":\"recovery-seen\"}")) && !V->k->o->rec_new, "until they do"); }
    vault_lock(V);
    /* every step of lord-vault's, and every question that fails or whose answer is lost */
    for (at = 1; at < 400; at++, n1++) {
        vault_up(); unlock_old(); c->prep();
        count = 0; where[0] = 0;
        vkdbx_step = step_fail;
        r = run(c);
        vkdbx_step = NULL;
        if (count < at) break;
        snprintf(ctx, sizeof ctx, "%s; fails: %d %s", c->name, at, where);
        refused += !good_(r);
        int lost = !strcmp(where, "no-answer");
        if (lost && V->k && V->k->behind) kd_place_event("place-changed", "");
        after(c, r, lost);
    }
    /* memory that ends */
    long top = 0;
    for (long k = 1; k < 200000; k = k < 40 ? k + 1 : k + 1 + k / 23) {
        vault_up(); unlock_old(); c->prep();
        if (V->k) ready_join(V->k);
        snprintf(where, sizeof where, "allocation %ld", k);
        snprintf(ctx, sizeof ctx, "%s; no memory at %ld", c->name, k);
        sm_test_fail = k;
        r = run(c);
        top = sm_test_fail;
        sm_test_fail = 0;
        if (top) break;
        refused += !good_(r);
        n2++;
        after(c, r, 0);
    }
    /* the disk goes away, or another program writes the file, between any two things lord-server does with it */
    for (pmode = 1; pmode <= 2; pmode++) for (pat = 1; pat < 60; pat++) {
        vault_up(); unlock_old(); c->prep();
        pcount = 0; where[0] = 0;
        vplace_step = place_fail;
        r = run(c);
        vplace_step = NULL;
        rename(P("Docs-away"), P("Docs"));
        if (pcount < pat) break;
        snprintf(ctx, sizeof ctx, "%s; %s at %d %s", c->name, pmode == 1 ? "disk gone" : "written by another", pat, where);
        refused += !good_(r);
        if (V->k && V->k->behind) kd_place_event("place-state", "ok");
        kd_place_event("place-changed", "");
        if (pmode == 1) { n3++; after(c, r, 0); continue; }
        n4++;
        /* theirs isn't lost: it is in the file, or was merged when it was looked at */
        char t[600];
        rec_new[0] = 0;
        if (good_(r)) field(r, "recovery", rec_new, sizeof rec_new);
        if (V->k->otherkey) {                            /* it wrote its copy over the new file: with the password of before, which is asked */
            ok(good_(r), "only over one that was in place");
            ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"held\",\"f\":[]}}")) && V->k->waiting, "meanwhile what is changed waits");
            ask("{\"op\":\"prepare\",\"what\":\"rekey\"}");
            ok(good_(unlock_old()), "typed once");
        }
        ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"after\",\"f\":[]}}")), "and it goes on saving");
        int w = who_file(P(FILE_), t, sizeof t, NULL, NULL);
        /* written over the new file after it was in place: that program put the old key back, with its version */
        ok(w == c->was || w == c->now, "one state or the other");
        ok(strstr(t, "one;") && strstr(t, "after;") && strstr(t, "theirs;"), "with what each side wrote");
        if (!(strstr(t, "one;") && strstr(t, "after;") && strstr(t, "theirs;")) || (w != c->was && w != c->now)) printf("    %s %s %s\n", t, who_s(w), r);
    }
    /* both killed between any two of those */
    for (pmode = 3, pat = 1; pat < 60; pat++) {
        vault_up();
        fflush(stdout);
        pid_t p = fork();
        if (!p) { server_up(); unlock_old(); c->prep(); pcount = 0; vplace_step = place_fail; run(c); _exit(1); }
        int st = 0;
        waitpid(p, &st, 0);
        if (WEXITSTATUS(st)) break;
        n5++;
        snprintf(ctx, sizeof ctx, "%s; killed at %d", c->name, pat);
        char t[600];
        rec_new[0] = 0;
        int w = who_file(P(FILE_), t, sizeof t, NULL, NULL);
        ok(w == c->was || w == (c->now & ~REC_NEW), "killed: one state or the other, whole");
        if (w != c->was && w != (c->now & ~REC_NEW)) printf("    %s\n", who_s(w));
        ok(strstr(t, "one;") != NULL, "with its items");
        const char *u = askf("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"%s\"}", w & OLD_PW ? "old" : "new");
        ok(good_(u), "and it opens");
        if (w != c->was && (c->now & REC_NEW)) ok(V->k && V->k->o->rec_new, "saying that there is a recovery key nobody has seen");
        same_everywhere(w, 0, 0);
        goes_on(w);
    }
    printf("  %s: %d steps failed, %d allocations, %d with the disk gone, %d with another program, %d kills; %d refused\n", c->name, n1, n2, n3, n4, n5, refused);
    return refused;
}

/* ---- what isn't a failure of the machine ---- */
static void test_rules(void) {
    snprintf(ctx, sizeof ctx, "rules");
    vault_up(); unlock_old();
    ok(bad_(ask("{\"op\":\"password-change\",\"old\":\"wrong\",\"password\":\"new\"}"), "bad-key"), "the wrong password");
    ok(bad_(ask("{\"op\":\"password-change\",\"password\":\"new\"}"), "prove"), "none");
    ok(bad_(ask("{\"op\":\"slot-add\",\"method\":\"password\",\"password\":\"new\"}"), "prove"), "a password isn't put in the place of another without the one there");
    ok(bad_(ask_fd("{\"op\":\"slot-add\",\"method\":\"passkey\",\"password\":\"new\"}", file_fd(KF)), "prove"), "nor with a key file");
    ask("{\"op\":\"prepare\",\"what\":\"prove\"}");
    ok(bad_(ask("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"wrong\"}"), "bad-key") && bad_(ask("{\"op\":\"slot-add\",\"method\":\"password\",\"password\":\"new\"}"), "prove"), "proving with the wrong one proves nothing");
    ok(bad_(ask("{\"op\":\"password-change\",\"old\":\"old\",\"password\":\"new\"}"), "prepare"), "keys that would be lost are said first");
    find_slot(1);
    ok(bad_(askf("{\"op\":\"slot-del\",\"slot\":\"%s\"}", slotA), "prepare"), "when one is taken off too");
    askf("{\"op\":\"prepare\",\"what\":\"change\",\"slot\":\"%s\"}", slotA);
    plugged = 1;
    ok(bad_(ask("{\"op\":\"slot-add\",\"method\":\"fido\"}"), "that-key"), "the key taken off isn't one to keep");
    ok(bad_(ask("{\"op\":\"recovery-new\"}"), "prepare"), "prepared for one thing, not another");
    plugged = 3;
    ok(!good_(ask("{\"op\":\"slot-add\",\"method\":\"fido\"}")), "nor one that never opened it");
    ok(bad_(ask("{\"op\":\"slot-del\",\"slot\":\"0000006d61696e00\"}"), "last-slot"), "the file's own key can't be taken off");
    ok(who_file(P(FILE_), NULL, 0, NULL, NULL) == ALL0, "nothing of that changed anything");
    /* the disk isn't there: refused, not left waiting */
    rename(P("Docs"), P("Docs-away"));
    p_pw();
    ok(!good_(ask("{\"op\":\"password-change\",\"old\":\"old\",\"password\":\"new\"}")) && !V->k->waiting, "without the disk, refused and nothing waits");
    ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"waits\",\"f\":[]}}")) && V->k->waiting, "an item does wait");
    ask("{\"op\":\"prepare\",\"what\":\"\"}");
    plugged = 3;
    ok(bad_(ask("{\"op\":\"slot-add\",\"method\":\"fido\"}"), "waiting"), "and with something waiting, refused");
    vault_lock(V);
    rename(P("Docs-away"), P("Docs"));
    char t[600];
    ok(good_(unlock_old()) && who_file(P(FILE_), t, sizeof t, NULL, NULL) == ALL0 && strstr(t, "waits;"), "opened again: what waited is in the file, and the keys are the same");
    /* today's answer was "done" for a change that only waited */
}

/* another program: its password, and dropping our ways */
static void outside_password(void) {
    KdbxDoc d;
    uint8_t c[32], *b;
    size_t n = 0;
    char e[64];
    int fd = open(P(FILE_), O_RDWR);
    uint8_t *f = read_all(fd, &n);
    kdbx_composite("old", NULL, 0, c, e, sizeof e);
    if (kdbxw_open(&d, f, n, c, e, sizeof e)) _exit(6);
    free(f);
    kdbx_composite("new", NULL, 0, c, e, sizeof e);
    if (kdbxw_write(&d, c, &b, &n, e, sizeof e) || ftruncate(fd, 0) || pwrite(fd, b, n, 0) != (ssize_t)n) _exit(6);
    close(fd);
    sm_free(b);
    kdbxw_free(&d);
}
static void test_outside(void) {
    snprintf(ctx, sizeof ctx, "another program changes the password");
    for (at = 0; at < 60; at++) {
        vault_up(); unlock_old();
        outside_password();
        rec_new[0] = 0;
        ok(who_file(P(FILE_), NULL, 0, NULL, NULL) == NEW_PW, "the ways lead to the password of before: none opens it");
        kd_place_event("place-changed", "");
        ok(V->k->otherkey, "it is noticed");
        ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"mine\",\"f\":[]}}")) && V->k->waiting, "what is changed here waits, and nothing is written over it");
        ask("{\"op\":\"prepare\",\"what\":\"rekey\"}");
        ok(bad_(ask("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"old\"}"), "bad-key") || !good_(last), "the old one doesn't do");
        count = 0;
        vkdbx_step = at ? step_fail : NULL;
        const char *r = ask("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"new\"}");
        vkdbx_step = NULL;
        if (at && count < at) break;
        snprintf(ctx, sizeof ctx, "another program's password; fails: %d %s", at, where);
        char t[600];
        int w = who_file(P(FILE_), t, sizeof t, NULL, NULL);
        ok(w == NEW_PW || w == (NEW_PW | KEY_A | KEY_B | REC_OLD), "either only the password, or everything put right");
        if (!at) ok(good_(r) && w != NEW_PW && strstr(t, "mine;") && strstr(t, "one;"), "typed once: merged, and every way opens it again");
        /* whatever failed, the next time it opens it is right */
        vault_lock(V);
        ok(good_(ask("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"new\"}")), "it opens");
        w = who_file(P(FILE_), t, sizeof t, NULL, NULL);
        ok(w == (NEW_PW | KEY_A | KEY_B | REC_OLD) && strstr(t, "mine;") && strstr(t, "one;"), "and everything is right by then");
        if (w != (NEW_PW | KEY_A | KEY_B | REC_OLD) || !strstr(t, "mine;")) printf("    %s %s\n", who_s(w), t);
    }
    printf("  another program's password: %d steps failed\n", at - 1);
    snprintf(ctx, sizeof ctx, "locked, and another program changes the password");
    vault_up();
    outside_password();
    plugged = 1;
    ok(bad_(ask("{\"op\":\"unlock\",\"method\":\"fido\"}"), "ways-stale"), "a security key says that the password was changed");
    ok(bad_(askf("{\"op\":\"unlock\",\"method\":\"recovery\",\"recovery\":\"%s\"}", rec_old), "ways-stale"), "and the recovery key");
    ok(bad_(unlock_old(), "bad-key"), "the old password is only wrong");
    /* it drops the ways: ours are put back; a way taken off elsewhere isn't */
    snprintf(ctx, sizeof ctx, "another program drops the ways");
    vault_up();
    unlock_old();
    ok(!kdbxw_public_set(&V->k->d, KWAYS_ITEM, NULL, 0), "");
    uint8_t *b;
    size_t n;
    char e[64];
    if (kdbxw_write(&V->k->d, V->k->o->comp, &b, &n, e, sizeof e)) _exit(6);
    vault_lock(V);
    int fd = open(P(FILE_), O_WRONLY | O_TRUNC);
    if (write(fd, b, n) < 0) _exit(6);
    close(fd);
    sm_free(b);
    plugged = 2;
    ok(good_(ask("{\"op\":\"unlock\",\"method\":\"fido\"}")), "the copy here opens it");
    ok(good_(ask("{\"op\":\"save\",\"entry\":{\"cat\":\"internet\",\"title\":\"x\",\"f\":[]}}")) && who_file(P(FILE_), NULL, 0, NULL, NULL) == ALL0, "and they are in the file again");
}

/* every part in a process of its own, a few at a time: together they are some minutes of work */
static int all(const char *self) {
    static const char *const part[] = { "0", "1", "2", "3", "4", "5", "6", "outside", "rules" };
    int left = 0, bad = 0, next = 0, n = (int)(sizeof part / sizeof *part), cpus = (int)sysconf(_SC_NPROCESSORS_ONLN) / 2;
    if (cpus < 1) cpus = 1;
    while (next < n || left) {
        if (next < n && left < cpus) { fflush(stdout); pid_t p = fork(); if (!p) { execl(self, self, part[next], (char *)NULL); _exit(9); } if (p < 0) return 1; next++; left++; continue; }
        int st = 0;
        if (wait(&st) < 0) break;
        left--;
        bad |= st != 0;
    }
    return bad;
}

int main(int argc, char **argv) {
    if (argc < 2) return all(argv[0]);
    char d[] = "build/vkdbx-test-XXXXXX";                    /* not in /tmp: a vault isn't kept there */
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (!mkdtemp(d) || !realpath(d, root)) return 1;
    snprintf(home, sizeof home, "%.1000s/home", root);
    snprintf(tpl, sizeof tpl, "%.1000s/tpl", root);
    mkdir(home, 0700);
    snprintf(ctx, sizeof ctx, "template");
    make_template();
    vault_up();
    outside_make();
    if (!strcmp(argv[1], "rules")) test_rules();
    for (size_t i = 0; i < sizeof changes / sizeof *changes; i++) if ((argv[1][0] >= '0' && argv[1][0] <= '9' && atoi(argv[1]) == (int)i)) test_change(&changes[i]);
    if (!strcmp(argv[1], "outside")) test_outside();
    vault_lock(V);
    free(theirs);
    clear(root);
    printf("vkdbx-test %s: %d/%d\n", argv[1], total - fails, total);
    return fails ? 1 : 0;
}
