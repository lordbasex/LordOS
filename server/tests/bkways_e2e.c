/* bkways_e2e.c — the key set of encrypted backups (src/vault/bkways.c) against the real lord-vault, in its sandbox, through the client lord-server uses: made and
 * opened with a password, a security key (the repository's software one), both and the recovery key; every change; and what is refused. No root, no device. */
#include "vault/vclient.h"
#include "sec/json.h"

#include "vault/vwire.h"

#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern const char *softfido_how;
#include "../src/pkg/crypto.h"
int softfido_pair(const char *pin, const char *seed, pid_t pid[2]);

static int fails, total;
#define check(ok, ...) do { total++; if (!(ok)) { fails++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)
#define PW "correct horse 1"
#define PW2 "otra cosa ñandú 2"
#define PIN "yz-PIN-one"
#define BAD_PIN "yz-PIN-bad"
static const char *const typed[] = { PW, PW2, PIN, BAD_PIN, "zz never this" };
static void look(const char *json, size_t len) { int n = 0; for (size_t i = 0; i < sizeof typed / sizeof *typed; i++) n += memmem(json, len, typed[i], strlen(typed[i])) != NULL; check(!n, "something that was typed is in an answer"); }

/* ---- the security keys ---- */
typedef struct { const char *pin, *seed; } Key;
#define K1 "1111111111111111111111111111111111111111111111111111111111111111"
#define K2 "2222222222222222222222222222222222222222222222222222222222222222"
#define K3 "3333333333333333333333333333333333333333333333333333333333333333"
static Key in[3], fresh;                /* what is plugged in when one is asked for to open; the one that is new */
static int nin, nused, on_touch;        /* on_touch: 1 cancel, 2 the key is taken out */
static int has_it;                      /* the first one that is given as new is one that the set has */
static char steps[512];
static pid_t last[2];
static void on_ev(const char *json, size_t n) {
    JDoc d;
    char j[96];
    if (json_parse(json, n, &d, NULL, 0) || strcmp(json_str(d.root, "ev"), "backup-keys")) return;
    const char *st = json_str(d.root, "st");
    int rid = (int)json_num(d.root, "rid", 0), want = (int)json_num(d.root, "want", 0);
    look(json, n);
    if (strlen(steps) < 480) sprintf(steps + strlen(steps), "%s%.0d%s ", st, want, strcmp(st, "touch") ? "" : json_num(d.root, "left", 0) == 2 ? "/2" : json_num(d.root, "left", 0) == 1 ? "/1" : "/0");
    if (!strcmp(st, "device")) {
        int fd = -1;
        if (want == 1) nused = 0;
        if (want == 3 && has_it) { fd = softfido_pair(in[0].pin, in[0].seed, last); has_it = 0; }
        else if (want == 3) fd = fresh.seed ? softfido_pair(fresh.pin, fresh.seed, last) : -1;
        else if (nused < nin) { fd = softfido_pair(in[nused].pin, in[nused].seed, last); nused++; }
        snprintf(j, sizeof j, "{\"op\":\"backup-keys-device\",\"rid\":%d}", rid);
        vc_ctl_fds(j, &fd, fd >= 0 ? 1 : 0);
    } else if (!strcmp(st, "touch") && on_touch == 1) {
        snprintf(j, sizeof j, "{\"op\":\"backup-keys-cancel\",\"rid\":%d}", rid);
        vc_ctl_fds(j, NULL, 0);
    } else if (!strcmp(st, "touch") && on_touch == 2) kill(last[1], SIGKILL), kill(last[0], SIGKILL);
    json_free(&d);
}

static char *ans;
static uint8_t got[300][32];            /* what came through the pipe */
static int nkeys;
static JDoc doc;
static char set[40000], rec[64];        /* the set of now, as it goes in a request, and its recovery key */
#define SIGNER "AQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQE="
#define SIGNER2 "AgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgI="
static const char *ask(const char *op, int file, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static const char *ask(const char *op, int file, const char *fmt, ...) {
    static int rid;
    static char body[4096], j[sizeof set + 4096];
    size_t rn = 0;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(body, sizeof body, fmt, ap);
    va_end(ap);
    int n = snprintf(j, sizeof j, "{\"op\":\"backup-keys-%s\",\"rid\":%d%s%s%s%s}", op, ++rid, file ? ",\"file\":" : "", file ? set : "", body[0] ? "," : "", body);
    steps[0] = 0;
    json_free(&doc);
    memset(&doc, 0, sizeof doc);
    free(ans);
    ans = NULL;
    int p[2] = { -1, -1 }, open_ = !strcmp(op, "open");
    if (open_ && pipe2(p, O_CLOEXEC)) return "none";
    int r = vc_request_wait_fds(j, (size_t)n, open_ ? &p[1] : NULL, open_, &ans, &rn, 120000);
    nkeys = 0;
    if (open_) {
        ssize_t k = 0, g;
        while ((g = read(p[0], (char *)got + k, sizeof got - (size_t)k)) > 0) k += g;
        close(p[0]);
        nkeys = k % 32 ? -1 : (int)(k / 32);
    }
    if (r || !ans) return "none";
    look(ans, rn);
    if (json_parse(ans, rn, &doc, NULL, 0)) return "bad";
    const char *e = json_str(doc.root, "error");
    if (open_) check(e ? !nkeys : nkeys > 0 && nkeys == (int)json_num(doc.root, "keys", 0), "%d keys in the pipe, %s", nkeys, ans);
    return e ? e : "ok";
}
#define IS(want, ...) do { const char *a_ = ask(__VA_ARGS__); check(!strcmp(a_, want), "wanted %s, got %s (%s)", want, a_, steps); } while (0)
/* what the way in that place of the set is called: worked out here from the file, as lord-server does it. "": it isn't a security key's */
static const char *W(int at) {
    static char out[4][33];
    static int k;
    char *id = out[k++ & 3], *q = NULL;
    uint8_t h[32];
    JDoc d, f;
    id[0] = 0;
    if (asprintf(&q, "{\"f\":%s}", set) < 0 || json_parse(q, strlen(q), &d, NULL, 0)) { free(q); return id; }
    const char *t = json_str(d.root, "f");
    if (t && !json_parse(t, strlen(t), &f, NULL, 0)) {
        const JVal *w = json_get(f.root, "ways");
        for (w = w ? w->kid : NULL; w && at > 0; at--) w = w->next;
        const char *c = w ? json_str(w, "credential") : NULL;
        if (c && *c) { sha256(c, strlen(c), h); for (int i = 0; i < 16; i++) sprintf(id + 2 * i, "%02x", h[i]); }
        json_free(&f);
    }
    json_free(&d);
    free(q);
    return id;
}
/* the answer's file is the set from now on */
static void take(void) {
    const char *f = json_str(doc.root, "file"), *r = json_str(doc.root, "recovery");
    if (!f || !*f) { check(0, "no file in the answer"); return; }
    json_quote(set, sizeof set, f);
    if (r && *r) snprintf(rec, sizeof rec, "%s", r);
}
static int count(const char *k) { const JVal *a = json_get(doc.root, k); return a && a->type == J_ARR ? (int)a->len : -1; }
static int kinds(const char *kind) { const JVal *a = json_get(doc.root, "ways"); int n = 0; for (a = a ? a->kid : NULL; a; a = a->next) n += !strcmp(json_str(a, "kind"), kind); return n; }
static const char *text(const char *k) { const char *s = json_str(doc.root, k); return s ? s : ""; }
static int has(const uint8_t k[32]) { int n = 0; for (int i = 0; i < nkeys; i++) n += !memcmp(got[i], k, 32); return n; }

static void *asker(void *a) {           /* two at once */
    char *rep = NULL, *j = a;
    size_t n = 0;
    int p[2];
    if (pipe2(p, O_CLOEXEC)) return NULL;
    int r = vc_request_wait_fds(j, strlen(j), &p[1], 1, &rep, &n, 120000);
    char b[64];
    void *ok = !r && rep && read(p[0], b, sizeof b) == 32 ? a : NULL;
    close(p[0]);
    free(rep);
    return ok;
}

int main(void) {
    char dir[] = "/tmp/lordos-bkways-XXXXXX", old[sizeof set], oldrec[64], pub[64];
    uint8_t k1[32], k2[32];
    if (!mkdtemp(dir)) return 2;
    setenv("HOME", dir, 1);
    unsetenv("XDG_DATA_HOME");
    unsetenv("DBUS_SESSION_BUS_ADDRESS");
    setenv("XDG_RUNTIME_DIR", dir, 1);        /* never the session's own bus */
    signal(SIGPIPE, SIG_IGN);
    vc_set_backup_hook(on_ev);
    if (vc_start()) { puts("lord-vault didn't start"); return 2; }

    /* a password */
    IS("ok", "make", 0, "\"mode\":\"password\",\"password\":\"" PW "\",\"signer\":\"" SIGNER "\",\"signerName\":\"pc\"");
    take();
    check(strlen(rec) == 47 && kinds("password") == 1 && kinds("recovery") == 1 && count("ways") == 2 && !json_get(doc.root, "keys"), "made: %s", rec);
    check(json_num(doc.root, "n", 0) == 1 && count("signers") == 1 && strlen(text("set")) == 32 && strlen(text("public")) == 44, "what it is");
    IS("ok", "open", 1, "\"proof\":\"password\",\"proofPassword\":\"" PW "\"");
    memcpy(k1, got[0], 32);
    check(nkeys == 1 && !json_get(doc.root, "file") && !json_get(doc.root, "recovery"), "opened");
    IS("wrong", "open", 1, "\"proof\":\"password\",\"proofPassword\":\"" PW2 "\"");
    IS("wrong", "open", 1, "\"proof\":\"password\",\"proofPassword\":\"\"");
    IS("ok", "open", 1, "\"proof\":\"recovery\",\"proofRecovery\":\"%s\"", rec);
    check(!memcmp(got[0], k1, 32), "the same key with the recovery key");
    IS("wrong", "open", 1, "\"proof\":\"recovery\",\"proofRecovery\":\"ABCDE-FGHJK-MNPQR-STVWX-YZ012-34567-89ABC-DEFGH\"");
    IS("wrong", "open", 1, "\"proof\":\"recovery\",\"proofRecovery\":\"nothing\"");
    IS("other-way", "open", 1, "\"proof\":\"key\"");

    fresh = (Key){ NULL, K1 };
    IS("other-way", "change", 1, "\"what\":\"add\",\"proof\":\"password\",\"proofPassword\":\"" PW "\"");

    /* a new password: the old one doesn't open it, what is copied from then on has another key, and the old copies' key is kept */
    memcpy(old, set, sizeof set);
    IS("wrong", "change", 1, "\"what\":\"password\",\"proof\":\"password\",\"proofPassword\":\"no\",\"password\":\"" PW2 "\"");
    IS("ok", "change", 1, "\"what\":\"password\",\"proof\":\"password\",\"proofPassword\":\"" PW "\",\"password\":\"" PW2 "\"");
    check(!json_get(doc.root, "recovery") && json_num(doc.root, "n", 0) == 2, "no new recovery key");
    take();
    IS("wrong", "open", 1, "\"proof\":\"password\",\"proofPassword\":\"" PW "\"");
    IS("ok", "open", 1, "\"proof\":\"password\",\"proofPassword\":\"" PW2 "\"");
    memcpy(k2, got[0], 32);
    check(nkeys == 2 && memcmp(k1, k2, 32) && has(k1), "both keys, the new one first");
    IS("ok", "open", 1, "\"proof\":\"recovery\",\"proofRecovery\":\"%s\"", rec);
    /* the password was forgotten: with the recovery key, a new one */
    IS("password-needed", "change", 1, "\"what\":\"recovery\",\"proof\":\"recovery\",\"proofRecovery\":\"%s\"", rec);
    snprintf(oldrec, sizeof oldrec, "%s", rec);
    IS("ok", "change", 1, "\"what\":\"recovery\",\"proof\":\"password\",\"proofPassword\":\"" PW2 "\"");
    take();
    check(strcmp(rec, oldrec) != 0, "a new recovery key");
    IS("wrong", "open", 1, "\"proof\":\"recovery\",\"proofRecovery\":\"%s\"", oldrec);
    IS("ok", "open", 1, "\"proof\":\"recovery\",\"proofRecovery\":\"%s\"", rec);
    check(nkeys == 3, "three keys");
    IS("ok", "change", 1, "\"what\":\"password\",\"proof\":\"recovery\",\"proofRecovery\":\"%s\",\"password\":\"" PW "\"", rec);
    take();
    /* one more computer: the same pair */
    snprintf(pub, sizeof pub, "%s", text("public"));
    IS("ok", "change", 1, "\"what\":\"signer\",\"proof\":\"password\",\"proofPassword\":\"" PW "\",\"signer\":\"" SIGNER2 "\",\"signerName\":\"nueva ñ\"");
    take();
    check(count("signers") == 2 && !strcmp(pub, text("public")), "the same pair, two computers");

    /* no key plugged in; one without a PIN and one typed; one with a PIN and none typed */
    memcpy(old, set, sizeof set);
#define TO_BOTH "\"what\":\"mode\",\"mode\":\"both\",\"key\":true,\"keyName\":\"Azul\",\"proof\":\"password\",\"proofPassword\":\"" PW "\""
    fresh = (Key){ NULL, NULL };
    IS("no-key", "change", 1, TO_BOTH);
    fresh = (Key){ NULL, K1 };
    IS("pin-unset", "change", 1, TO_BOTH ",\"pin\":\"" PIN "\"");
    fresh = (Key){ PIN, K1 };
    IS("pin-needed", "change", 1, TO_BOTH);
    IS("pin", "change", 1, TO_BOTH ",\"pin\":\"" BAD_PIN "\"");
    on_touch = 1;
    IS("cancelled", "change", 1, TO_BOTH ",\"pin\":\"" PIN "\"");
    on_touch = 2;
    { const char *a = ask("change", 1, TO_BOTH ",\"pin\":\"" PIN "\""); check(!strcmp(a, "no-key") || !strcmp(a, "no-touch") || !strcmp(a, "failed"), "taken out while it is made: %s", a); printf("  taken out while it is made: %s\n", a); }
    on_touch = 0;
    IS("key-needed", "change", 1, "\"what\":\"mode\",\"mode\":\"both\",\"proof\":\"password\",\"proofPassword\":\"" PW "\"");
    IS("ok", "open", 1, "\"proof\":\"password\",\"proofPassword\":\"" PW "\"");

    /* both */
    snprintf(oldrec, sizeof oldrec, "%s", rec);
    IS("ok", "change", 1, TO_BOTH ",\"pin\":\"" PIN "\"");
    printf("  a key added: %s\n", steps);
    check(strstr(steps, "touch/2") && strstr(steps, "touch/1") && strstr(steps, "touch/0"), "three touches: %s", steps);
    take();
    check(kinds("both") == 1 && kinds("password") == 0 && kinds("recovery") == 1 && strcmp(rec, oldrec), "both and a new recovery key");
    in[0] = (Key){ PIN, K1 };
    nin = 1;
    IS("ok", "open", 1, "\"proof\":\"both\",\"proofPassword\":\"" PW "\",\"proofPin\":\"" PIN "\"");
    check(nkeys == 5, "%d keys", nkeys);
    IS("wrong", "open", 1, "\"proof\":\"both\",\"proofPassword\":\"" PW2 "\",\"proofPin\":\"" PIN "\"");
    IS("pin", "open", 1, "\"proof\":\"both\",\"proofPassword\":\"" PW "\",\"proofPin\":\"" BAD_PIN "\"");
    IS("pin-needed", "open", 1, "\"proof\":\"both\",\"proofPassword\":\"" PW "\"");
    IS("other-way", "open", 1, "\"proof\":\"password\",\"proofPassword\":\"" PW "\"");
    IS("other-way", "open", 1, "\"proof\":\"key\",\"proofPin\":\"" PIN "\"");
    IS("wrong", "open", 1, "\"proof\":\"recovery\",\"proofRecovery\":\"%s\"", oldrec);
    IS("ok", "open", 1, "\"proof\":\"recovery\",\"proofRecovery\":\"%s\"", rec);
    IS("last-way", "change", 1, "\"what\":\"remove\",\"way\":\"%s\",\"proof\":\"both\",\"proofPassword\":\"" PW "\",\"proofPin\":\"" PIN "\"", W(0));
    IS("failed", "change", 1, "\"what\":\"remove\",\"way\":\"%s\",\"proof\":\"both\",\"proofPassword\":\"" PW "\",\"proofPin\":\"" PIN "\"", W(1));      /* the recovery key has no name */
    IS("failed", "change", 1, "\"what\":\"remove\",\"way\":0,\"proof\":\"both\",\"proofPassword\":\"" PW "\",\"proofPin\":\"" PIN "\"");
    IS("changed", "change", 1, "\"what\":\"remove\",\"way\":\"0123456789abcdef0123456789abcdef\",\"proof\":\"both\",\"proofPassword\":\"" PW "\",\"proofPin\":\"" PIN "\"");
    check(!strstr(steps, "touch"), "before any touch: %s", steps);
    on_touch = 1;
    IS("cancelled", "open", 1, "\"proof\":\"both\",\"proofPassword\":\"" PW "\",\"proofPin\":\"" PIN "\"");
    on_touch = 0;
    nin = 0;
    IS("no-key", "open", 1, "\"proof\":\"both\",\"proofPassword\":\"" PW "\",\"proofPin\":\"" PIN "\"");
    /* a second key, without a PIN. The first one proves who it is */
    nin = 1;
    fresh = (Key){ NULL, K2 };
#define BOTH_PROOF "\"proof\":\"both\",\"proofPassword\":\"" PW "\",\"proofPin\":\"" PIN "\""
    IS("ok", "change", 1, "\"what\":\"add\",\"keyName\":\"Verde\"," BOTH_PROOF);
    take();
    check(kinds("both") == 2, "two keys");
    in[0] = (Key){ NULL, K2 };
    IS("ok", "open", 1, "\"proof\":\"both\",\"proofPassword\":\"" PW "\"");
    in[0] = (Key){ NULL, K3 }; in[1] = (Key){ PIN, K1 }; nin = 2;
    IS("ok", "open", 1, BOTH_PROOF);
    check(strstr(steps, "device2"), "the other one that is plugged in: %s", steps);
    check(strstr(steps, "touch/0") && !strstr(strstr(steps, "device"), "touch/0 device"), "the one that isn't ours isn't touched: %s", steps);
    /* a stranger with a PIN of its own: it isn't asked for anything, and it is told nothing */
    in[0] = (Key){ "qw-another-PIN", K3 };
    IS("ok", "open", 1, BOTH_PROOF);
    nin = 1;
    IS("other-key", "open", 1, BOTH_PROOF);
    check(!strstr(steps, "touch"), "it was asked for a touch: %s", steps);
    in[0] = (Key){ NULL, K3 };
    IS("other-key", "open", 1, BOTH_PROOF);
    /* one that the set has isn't a new one */
    in[0] = (Key){ PIN, K1 };
    fresh = (Key){ NULL, K3 };
    has_it = 1;
    IS("ok", "change", 1, "\"what\":\"add\",\"keyName\":\"Tercera\"," BOTH_PROOF);
    check(!has_it && strstr(steps, "device3 device3") && kinds("both") == 3, "it is passed over: %s", steps);

    /* the spare key isn't here (the ways are the first key, the recovery key and the spare one): with each kind of change it goes on, and it opens the backups of before too */
    {
        static const struct { const char *what, *open; int more; } every[] = {
            { "\"what\":\"password\",\"password\":\"" PW2 "\"," BOTH_PROOF, "\"proof\":\"both\",\"proofPassword\":\"" PW2 "\"", 1 },
            { "\"what\":\"recovery\"," BOTH_PROOF, "\"proof\":\"both\",\"proofPassword\":\"" PW "\"", 1 },
            { "\"what\":\"mode\",\"mode\":\"key\"," BOTH_PROOF, "\"proof\":\"key\"", 1 },
            { "\"what\":\"signer\",\"signer\":\"" SIGNER2 "\",\"signerName\":\"x\"," BOTH_PROOF, "\"proof\":\"both\",\"proofPassword\":\"" PW "\"", 0 },
            { "\"what\":\"add\",\"keyName\":\"Tercera\"," BOTH_PROOF, "\"proof\":\"both\",\"proofPassword\":\"" PW "\"", 0 },
        };
        memcpy(old, set, sizeof set);
        snprintf(oldrec, sizeof oldrec, "%s", rec);
        for (size_t i = 0; i < sizeof every / sizeof *every; i++) {
            in[0] = (Key){ PIN, K1 }; nin = 1;
            IS("ok", "open", 1, BOTH_PROOF);
            int had = nkeys;
            memcpy(k1, got[had - 1], 32);
            IS("ok", "change", 1, "%s", every[i].what);
            int same = i != 1 && i != 2;                /* (another way of opening, or another recovery key, makes a new one) */
            check(same ? !json_str(doc.root, "recovery") : json_str(doc.root, "recovery") != NULL, "%d: a new recovery key or the same one", (int)i);
            take();
            in[0] = (Key){ NULL, K2 };
            IS("ok", "open", 1, "%s", every[i].open);
            check(nkeys == had + every[i].more && has(k1), "%d: the spare one opens those of now and of before: %d of %d", (int)i, nkeys, had);
            IS("ok", "open", 1, "\"proof\":\"recovery\",\"proofRecovery\":\"%s\"", rec);
            IS(same ? "ok" : "wrong", "open", 1, "\"proof\":\"recovery\",\"proofRecovery\":\"%s\"", oldrec);
            if (i == 2) {               /* from the key alone to both, with the spare one away */
                in[0] = (Key){ PIN, K1 };
                IS("ok", "change", 1, "\"what\":\"mode\",\"mode\":\"both\",\"password\":\"" PW "\",\"proof\":\"key\",\"proofPin\":\"" PIN "\"");
                take();
                in[0] = (Key){ NULL, K2 };
                IS("ok", "open", 1, "\"proof\":\"both\",\"proofPassword\":\"" PW "\"");
            }
            memcpy(set, old, sizeof set);
            snprintf(rec, sizeof rec, "%s", oldrec);
        }
    }
    /* left out: lost, or stolen. It opens nothing of the new file, those of before included, and what is made from then on is sealed to another pair */
#define NEW_PW "\"what\":\"password\",\"password\":\"" PW2 "\"," BOTH_PROOF
#define WITH_PW2 "\"proof\":\"both\",\"proofPassword\":\"" PW2 "\",\"proofPin\":\"" PIN "\""
    in[0] = (Key){ PIN, K1 }; nin = 1;
    IS("ok", "open", 1, BOTH_PROOF);
    snprintf(pub, sizeof pub, "%s", text("public"));
    IS("ok", "change", 1, "\"what\":\"signer\",\"signer\":\"" SIGNER2 "\",\"signerName\":\"x\",\"out\":\"%s\"," BOTH_PROOF, W(2));
    check(kinds("both") == 1 && strcmp(pub, text("public")), "another pair");
    IS("ok", "change", 1, NEW_PW ",\"out\":\"%s\"", W(2));
    check(kinds("both") == 1 && kinds("recovery") == 1 && !strcmp(json_str(json_get(doc.root, "ways")->kid, "name"), "Azul"), "who is in: %s", ans);
    take();
    IS("ok", "open", 1, WITH_PW2);
    in[0] = (Key){ NULL, K2 };
    IS("other-key", "open", 1, WITH_PW2);
    memcpy(set, old, sizeof set);
    /* both plugged in, and the one that is left out answers first: it isn't asked for anything, and the other one confirms */
    in[0] = (Key){ PIN, K1 }; in[1] = (Key){ NULL, K2 }; nin = 2;
    IS("ok", "change", 1, NEW_PW ",\"out\":\"%s\"", W(0));
    check(strstr(steps, "device1 device2 touch/0") != NULL, "the first one wasn't touched: %s", steps);
    check(kinds("both") == 1 && !strcmp(json_str(json_get(doc.root, "ways")->kid->next, "name"), "Verde"), "who is in: %s", ans);
    take();
    nin = 1;
    IS("other-key", "open", 1, WITH_PW2);
    in[0] = (Key){ NULL, K2 };
    IS("ok", "open", 1, WITH_PW2);
    memcpy(set, old, sizeof set);
    /* that one alone: refused, by its way, before its PIN (a wrong one costs it nothing) and before a touch. Nothing is made */
    in[0] = (Key){ PIN, K1 };
    for (int i = 0; i < 2; i++) {
        IS("key-out", "change", 1, "\"what\":\"password\",\"password\":\"" PW2 "\",\"proof\":\"both\",\"proofPassword\":\"" PW "\",\"proofPin\":\"%s\",\"out\":\"%s\"", i ? BAD_PIN : PIN, W(0));
        check(!strcmp(text("way"), W(0)) && !json_str(doc.root, "file") && !strstr(steps, "touch"), "which one, and nothing else: %s (%s)", ans, steps);
    }
    IS("failed", "open", 1, BOTH_PROOF ",\"out\":\"%s\"", W(0));      /* nobody is left out by opening */
    in[0] = (Key){ NULL, K3 }; in[1] = (Key){ PIN, K1 }; nin = 2;
    IS("key-out", "change", 1, NEW_PW ",\"out\":\"%s\"", W(0));
    /* with the recovery key: one left out and nobody here; all of them, which leaves none; and all of them with a new one */
    nin = 0;
#define BY_REC "\"proof\":\"recovery\",\"proofRecovery\":\"%s\",\"password\":\"" PW "\""
    IS("key-needed", "change", 1, "\"what\":\"password\",\"out\":\"%s,%s\"," BY_REC, W(0), W(2), rec);
    check(!json_str(doc.root, "file"), "nothing is made");
    IS("ok", "change", 1, "\"what\":\"password\",\"out\":\"%s\"," BY_REC, W(0), rec);
    check(kinds("both") == 1, "one of them");
    IS("ok", "change", 1, "\"what\":\"mode\",\"mode\":\"both\",\"key\":true,\"keyName\":\"Tercera\",\"out\":\"%s,%s\"," BY_REC, W(2), W(0), rec);
    check(kinds("both") == 1 && !strcmp(json_str(json_get(doc.root, "ways")->kid, "name"), "Tercera"), "only the new one: %s", ans);
    for (int i = 0; i < 5; i++) IS("failed", "change", 1, "\"what\":\"password\",\"out\":\"%s%s\"," BY_REC, i > 2 ? W(0) : "", ((const char *const[]){ "0", "02", "0123456789ABCDEF0123456789ABCDEF", ",", "0" })[i], rec);
    IS("changed", "change", 1, "\"what\":\"password\",\"out\":\"%s,0123456789abcdef0123456789abcdef\"," BY_REC, W(0), rec);
    /* the file is another one since it was looked at, and what was in that place isn't: by its name of its own, never the one that is there now */
    {
        char first[33], spare[33];
        snprintf(first, sizeof first, "%s", W(0));
        snprintf(spare, sizeof spare, "%s", W(2));
        in[0] = (Key){ PIN, K1 }; nin = 1;
        IS("ok", "change", 1, NEW_PW ",\"out\":\"%s\"", spare);
        take();
        IS("changed", "change", 1, "\"what\":\"recovery\",\"out\":\"%s\"," WITH_PW2, spare);
        in[0] = (Key){ NULL, K2 };
        memcpy(set, old, sizeof set);
        IS("ok", "change", 1, NEW_PW ",\"out\":\"%s\"", first);
        take();
        check(!strcmp(W(0), spare) || !strcmp(W(1), spare), "the spare one is in another place now, with the same name of its own");
        IS("changed", "change", 1, "\"what\":\"remove\",\"way\":\"%s\"," WITH_PW2, first);
        /* two with the same name: the one that was said, and not the other */
        fresh = (Key){ NULL, K3 };
        IS("ok", "change", 1, "\"what\":\"add\",\"keyName\":\"Verde\"," WITH_PW2);
        take();
        int twin = 0;
        for (int i = 0; i < 3; i++) if (W(i)[0] && strcmp(W(i), spare)) twin = i;
        IS("ok", "change", 1, "\"what\":\"recovery\",\"out\":\"%s\"," WITH_PW2, W(twin));
        take();
        IS("ok", "open", 1, WITH_PW2);
        in[0] = (Key){ NULL, K3 };
        IS("other-key", "open", 1, WITH_PW2);
        memcpy(set, old, sizeof set);
        snprintf(rec, sizeof rec, "%s", oldrec);
        nin = 0;
    }
    /* two ways swapped on the disk, each one whole: the set is refused, whoever asks and whatever for */
    {
        char *a = strstr(set, "{\\\"kind\\\":\\\"both\\\""), *b = a ? strstr(a + 1, "{\\\"kind\\\":\\\"both\\\"") : NULL, *ae = a ? strchr(a, '}') : NULL, *be = b ? strchr(b, '}') : NULL;
        check(a && b && ae && be, "two of them");
        if (a && b && ae && be) {
            static char s2[sizeof set];
            snprintf(s2, sizeof s2, "%.*s%.*s%.*s%.*s%s", (int)(a - set), set, (int)(be + 1 - b), b, (int)(b - ae - 1), ae + 1, (int)(ae + 1 - a), a, be + 1);
            check(strlen(s2) == strlen(set) && strcmp(s2, set), "swapped");
            memcpy(set, s2, sizeof set);
            in[0] = (Key){ PIN, K1 }; nin = 1;
            IS("not-set", "open", 1, BOTH_PROOF);
            IS("not-set", "change", 1, NEW_PW);
            IS("not-set", "change", 1, NEW_PW ",\"out\":\"%s\"", W(0));
            nin = 0;
            IS("not-set", "open", 1, "\"proof\":\"recovery\",\"proofRecovery\":\"%s\"", rec);
            memcpy(set, old, sizeof set);
        }
    }
    IS("ok", "open", 1, "\"proof\":\"recovery\",\"proofRecovery\":\"%s\"", rec);
    /* somebody who has the disk changed the spare one's way, or took it off: it isn't kept, and which one it was is told */
    {
        char *a = NULL, *b = NULL;                          /* the last of them */
        for (char *q = set; (q = strstr(q, "\\\"both\\\"")); q++) a = q;
        if (a) while (a > set && *a != '{') a--;
        if (a) b = strchr(a, '}');
        check(a && b, "the spare one's way");
        in[0] = (Key){ PIN, K1 }; nin = 1;
        if (a && b) {
            char *pin = strstr(a, "false");
            check(pin && pin < b, "its PIN");
            if (pin) { memmove(pin + 4, pin + 5, strlen(pin + 5) + 1); memcpy(pin, "true", 4); }
            IS("ok", "open", 1, BOTH_PROOF);
            const JVal *w = json_get(doc.root, "ways")->kid->next->next;
            check(json_get(w, "odd") && !strcmp(json_str(w, "name"), "Verde") && !json_get(doc.root, "gone"), "it is told by its name: %s", ans);
            snprintf(pub, sizeof pub, "%s", text("public"));
            IS("ok", "change", 1, "\"what\":\"signer\",\"signer\":\"" SIGNER2 "\",\"signerName\":\"x\"," BOTH_PROOF);
            check(kinds("both") == 1 && strcmp(pub, text("public")), "it isn't kept, and there is another pair: %s", ans);
            IS("ok", "change", 1, "\"what\":\"remove\",\"way\":\"%s\"," BOTH_PROOF, W(2));
            memcpy(set, old, sizeof set);
            memmove(a - 1, b + 1, strlen(b + 1) + 1);           /* (with the comma in front) */
            IS("ok", "open", 1, BOTH_PROOF);
            const JVal *g = json_get(doc.root, "gone");
            check(count("ways") == 2 && count("gone") == 1 && g && g->kid->str && !strcmp(g->kid->str, "Verde"), "and one that isn't there: %s", ans);
            memcpy(set, old, sizeof set);
        }
    }

    /* the password of both, with one key there: the other goes on */
    in[0] = (Key){ PIN, K1 };
    IS("ok", "change", 1, "\"what\":\"password\",\"password\":\"" PW2 "\"," BOTH_PROOF);
    take();
    in[0] = (Key){ NULL, K2 };
    IS("wrong", "open", 1, "\"proof\":\"both\",\"proofPassword\":\"" PW "\"");
    IS("ok", "open", 1, "\"proof\":\"both\",\"proofPassword\":\"" PW2 "\"");
    /* the first key is taken off, with the second */
    memcpy(old, set, sizeof set);
    IS("ok", "change", 1, "\"what\":\"remove\",\"way\":\"%s\",\"proof\":\"both\",\"proofPassword\":\"" PW2 "\"", W(0));
    take();
    check(kinds("both") == 1, "one is left");
    in[0] = (Key){ PIN, K1 };
    IS("other-key", "open", 1, "\"proof\":\"both\",\"proofPassword\":\"" PW2 "\",\"proofPin\":\"" PIN "\"");
    in[0] = (Key){ NULL, K2 };

    /* the key alone, and back to a password */
    IS("ok", "change", 1, "\"what\":\"mode\",\"mode\":\"key\",\"proof\":\"both\",\"proofPassword\":\"" PW2 "\"");
    take();
    check(kinds("key") == 1 && kinds("both") == 0 && count("ways") == 2, "the key alone");
    IS("ok", "open", 1, "\"proof\":\"key\"");
    int before = nkeys;
    on_touch = 2;
    { const char *a = ask("open", 1, "\"proof\":\"key\""); check(strcmp(a, "ok"), "taken out while it opens"); printf("  taken out while it opens: %s\n", a); }
    on_touch = 0;
    IS("password-needed", "change", 1, "\"what\":\"mode\",\"mode\":\"password\",\"proof\":\"key\"");
    IS("ok", "change", 1, "\"what\":\"mode\",\"mode\":\"password\",\"password\":\"" PW "\",\"proof\":\"key\"");
    take();
    IS("ok", "open", 1, "\"proof\":\"password\",\"proofPassword\":\"" PW "\"");
    check(nkeys == before + 1 && has(k1), "every earlier key is still inside");

    /* a set with keys from the start */
    fresh = (Key){ NULL, K3 };
    IS("ok", "make", 0, "\"mode\":\"key\",\"keyName\":\"Roja\",\"signer\":\"" SIGNER "\",\"signerName\":\"pc\"");
    take();
    in[0] = fresh;
    IS("ok", "open", 1, "\"proof\":\"key\"");
    IS("ok", "make", 0, "\"mode\":\"both\",\"password\":\"" PW "\",\"keyName\":\"Roja\",\"signer\":\"" SIGNER "\"");
    take();
    /* made without a PIN; the key got one later, and it is locked now (no tries left): it goes on opening with a touch, whatever is typed as its PIN */
    for (int both = 1; both >= 0; both--) {
        const char *pw = both ? ",\"proofPassword\":\"" PW "\"" : "", *how = both ? "both" : "key";
        if (!both) {
            softfido_how = "";
            IS("ok", "make", 0, "\"mode\":\"key\",\"keyName\":\"Roja\",\"signer\":\"" SIGNER "\"");
            take();
        }
        softfido_how = "--retries 0";
        in[0] = (Key){ PIN, K3 };
        IS("ok", "open", 1, "\"proof\":\"%s\"%s", how, pw);
        IS("ok", "open", 1, "\"proof\":\"%s\"%s,\"proofPin\":\"" PIN "\"", how, pw);
        IS("ok", "open", 1, "\"proof\":\"%s\"%s,\"proofPin\":\"0000\"", how, pw);
        IS("ok", "change", 1, "\"what\":\"recovery\",\"proof\":\"%s\"%s", how, pw);
        fresh = in[0];
        IS("pin-locked", "make", 0, "\"mode\":\"key\",\"pin\":\"" PIN "\",\"keyName\":\"Roja\",\"signer\":\"" SIGNER "\"");
        fresh = (Key){ NULL, K3 };
    }
    softfido_how = "";
    IS("password-needed", "make", 0, "\"mode\":\"both\",\"keyName\":\"Roja\",\"signer\":\"" SIGNER "\"");

    /* two at once: one after the other. And what isn't a request */
    static char q[2][sizeof set + 200];
    IS("ok", "make", 0, "\"mode\":\"password\",\"password\":\"" PW "\",\"signer\":\"" SIGNER "\"");
    take();
    pthread_t t[2];
    for (int i = 0; i < 2; i++) { snprintf(q[i], sizeof q[i], "{\"op\":\"backup-keys-open\",\"rid\":%d,\"file\":%s,\"proof\":\"password\",\"proofPassword\":\"" PW "\"}", 900 + i, set); pthread_create(&t[i], NULL, asker, q[i]); }
    for (int i = 0; i < 2; i++) { void *r; pthread_join(t[i], &r); check(r != NULL, "two at once: %d", i); }
    IS("failed", "make", 0, "\"mode\":\"password\",\"password\":\"" PW "\"");
    IS("failed", "make", 0, "\"mode\":\"recovery\",\"password\":\"" PW "\",\"signer\":\"" SIGNER "\"");
    IS("failed", "make", 0, "\"mode\":\"password\",\"password\":\"" PW "\",\"signer\":\"AAAA\"");
    IS("failed", "open", 0, "\"proof\":\"password\",\"proofPassword\":\"" PW "\"");
    IS("failed", "open", 1, "\"proofPassword\":\"" PW "\"");
    IS("failed", "change", 1, "\"what\":\"nothing\",\"proof\":\"password\",\"proofPassword\":\"" PW "\"");
    IS("unknown-op", "nothing", 1, "\"proof\":\"password\"");
    char *at = strstr(set, "sealed");
    at[16] = at[16] == 'A' ? 'B' : 'A';
    IS("not-set", "open", 1, "\"proof\":\"password\",\"proofPassword\":\"" PW "\"");
    IS("not-set", "open", 1, "\"proof\":\"recovery\",\"proofRecovery\":\"%s\"", rec);
    snprintf(set, sizeof set, "\"{}\"");
    IS("not-set", "open", 1, "\"proof\":\"password\",\"proofPassword\":\"" PW "\"");
    /* neither JavaScript's channel nor an app's */
    static const char js[] = "{\"op\":\"backup-keys-open\",\"rid\":1,\"file\":\"x\",\"proof\":\"password\"}";
    int id = vc_request(js, sizeof js - 1, NULL, 0);
    char *p = NULL;
    for (int i = 0; id > 0 && i < 200 && !(p && strstr(p, "unknown-op")); i++) { vc_poll_free(p); usleep(20000); p = vc_poll(); }
    check(p && strstr(p, "unknown-op"), "from the queue JavaScript uses: %.300s", p ? p : "-");
    check(!p || !strstr(p, "backup-keys"), "an event of these is in the queue JavaScript reads");
    vc_poll_free(p);
    json_free(&doc);
    /* nor an isolated app's */
    static const VwAlloc al = { malloc, realloc, free };
    int app = vc_attach_app(NULL);
    VMsg m = { 0 };
    char no[200] = "";
    if (app >= 0 && !vw_send(app, VW_REQ, 7, js, sizeof js - 1, NULL, 0)) while (!no[0] && !vw_recv(app, &m, &al)) { if (m.kind == VW_REP && m.id == 7) snprintf(no, sizeof no, "%.*s", (int)m.len, m.json); vw_msg_free(&m, &al); }
    check(strstr(no, "unknown-op") != NULL, "an app asked, and got %s", no);
    close(app);
    char cmd[128];
    snprintf(cmd, sizeof cmd, "find '%s' -delete", dir);
    if (!fails && system(cmd)) {}
    printf("bkways-e2e: %d checks, %d failed\n", total, fails);
    return fails != 0;
}
