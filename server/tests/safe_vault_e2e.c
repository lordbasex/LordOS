/* safe_vault_e2e.c — a safe's requests (src/vault/safevault.c) against the real lord-vault, in its sandbox, through the client
 * lord-server uses: making one, opening it with a password, a security key (the repository's software one), its recovery key and
 * Passwords, the ways to open changing, and what is refused. The volume key is only ever in the pipe. No root and no kernel
 * device: what happens to the key after the pipe is tests/safe_e2e.sh's, in a virtual machine. */
#include "test_home.h"
#include "vault/luks2.h"
#include "vault/vclient.h"
#include "vault/vplace.h"
#include "vault/vwire.h"
#include "fsops.h"
#include "sec/json.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

int softfido_pair(const char *pin, const char *seed, pid_t pid[2]);
extern const char *softfido_how;

static int fails, total;
#define check(ok, ...) do { total++; if (!(ok)) { fails++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)
/* What is typed in this test. No answer may hold any of it. None could be there by chance: every one has letters that hexadecimal hasn't (a PIN of four digits, "2468", was
 * once found inside a random identifier) */
#define PW "correct horse 1"
#define PW2 "another one 2"
#define VAULT_PW "what opens the vault"
#define PIN "yz-PIN-one"
#define BAD_PIN "yz-PIN-bad"
static const char *const typed[] = { PW, "Correct horse 1", PW2, VAULT_PW, PIN, BAD_PIN, "never this one" };
static int nanswers;
/* what is around it, without it */
static void show(const char *where, const char *s, const char *at, size_t len) {
    const char *from = at - s > 20 ? at - 20 : s;
    printf("  in %s: ...%.*s<%zu characters that were typed>%.20s...\n", where, (int)(at - from), from, len, at + len);
}
static int found(const char *where, const char *s) {
    int n = 0;
    for (size_t i = 0; i < sizeof typed / sizeof *typed; i++) { const char *at = strstr(s, typed[i]); if (at) { n++; show(where, s, at, strlen(typed[i])); } }
    return n;
}
/* every text of it, as it is once read: what is written with escapes too */
static int within(const JVal *v, const char *where) {
    int n = 0;
    char at[200];
    for (; v; v = v->next) {
        snprintf(at, sizeof at, "%.150s/%.40s", where, v->key ? v->key : "-");
        if (v->type == J_STR) n += found(at, v->str);
        n += within(v->kid, at);
    }
    return n;
}
static int holds(const char *from, const char *json, size_t len) {
    JDoc d;
    char *t = strndup(json, len);
    int n = found(from, t);
    if (!json_parse(json, len, &d, NULL, 0)) { n += within(d.root, from); json_free(&d); }
    free(t);
    return n;
}
static void look(const char *from, const char *json, size_t len) { nanswers++; check(!holds(from, json, len), "a password or a PIN was in an answer"); }
static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }

/* ---- the security keys, handed out as safe.c does ---- */
typedef struct { const char *pin, *seed; int used; const char *how; } Key;          /* the seed is which key it is: 32 bytes */
#define K1 "1111111111111111111111111111111111111111111111111111111111111111"
#define K2 "2222222222222222222222222222222222222222222222222222222222222222"
#define K3 "3333333333333333333333333333333333333333333333333333333333333333"
static Key keys[3];
static int nkeys, nused, cancel_on_touch;
static char steps[512];
static void on_safe(const char *json, size_t n) {
    JDoc d;
    if (json_parse(json, n, &d, NULL, 0)) return;
    const char *st = json_str(d.root, "st");
    look("a step", json, n);
    int rid = (int)json_num(d.root, "rid", 0), want = (int)json_num(d.root, "want", 0);
    char j[96];
    strncat(steps, st, sizeof steps - strlen(steps) - 2);
    strcat(steps, want ? want == 1 ? "1 " : want == 2 ? "2 " : "3 " : " ");
    if (!strcmp(st, "device")) {
        int fd = -1;
        if (want == 1) nused = 0;
        if (nused < nkeys) { pid_t p[2]; softfido_how = keys[nused].how ? keys[nused].how : ""; fd = softfido_pair(keys[nused].pin, keys[nused].seed, p); nused++; }
        snprintf(j, sizeof j, "{\"op\":\"safe-device\",\"rid\":%d}", rid);
        vc_ctl_fds(j, &fd, fd >= 0 ? 1 : 0);
    } else if (!strcmp(st, "touch") && cancel_on_touch) {
        snprintf(j, sizeof j, "{\"op\":\"safe-cancel\",\"rid\":%d}", rid);
        vc_ctl_fds(j, NULL, 0);
    }
    json_free(&d);
}

static char ans[1 << 16], file[600], all[1 << 20];
static JDoc doc;
static uint8_t vk[64];
static int got_vk;

/* one request on the safe's file; way/pipe: also gives the pipe and reads the key from it */
static const char *req(int with_pipe, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static int file_how = O_RDWR;                  /* how the safe's file is handed over */
static const char *req(int with_pipe, const char *fmt, ...) {
    static int rid;
    char body[4096], j[4400], *rep = NULL;
    size_t rn = 0;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(body, sizeof body, fmt, ap);
    va_end(ap);
    int n = snprintf(j, sizeof j, "{\"rid\":%d,%s}", ++rid, body), p[2] = { -1, -1 };
    int fds[2] = { open(file, file_how | O_CLOEXEC), -1 }, nf = 1;
    if (with_pipe && !pipe2(p, O_CLOEXEC)) { fds[1] = p[1]; nf = 2; }
    steps[0] = 0;
    nused = 0;
    got_vk = 0;
    memset(vk, 0, sizeof vk);
    json_free(&doc);
    memset(&doc, 0, sizeof doc);
    if (vc_request_wait_fds(j, (size_t)n, fds, nf, &rep, &rn, 120000)) snprintf(ans, sizeof ans, "{\"error\":\"none\"}");
    else { snprintf(ans, sizeof ans, "%.*s", (int)rn, rep); free(rep); }
    if (p[0] >= 0) {
        uint8_t b[128];
        ssize_t r = read(p[0], b, sizeof b);             /* lord-vault closed its end: the key and the end, or only the end */
        got_vk = r == 64;
        check(r == 64 || r == 0, "%zd bytes in the pipe", r);
        if (got_vk) memcpy(vk, b, 64);
        close(p[0]);
    }
    strncat(all, ans, sizeof all - strlen(all) - 1);
    look("a safe's answer", ans, strlen(ans));
    json_parse(ans, strlen(ans), &doc, NULL, 0);
    const char *e = doc.root ? json_str(doc.root, "error") : "bad";
    return e ? e : "ok";
}
static int slot_of(const char *kind, int nth) {
    const JVal *s = json_get(doc.root, "slots");
    for (s = s ? s->kid : NULL; s; s = s->next) if (!strcmp(json_str(s, "kind"), kind) && !nth--) return (int)json_num(s, "slot", -1);
    return -1;
}
static int count(void) { const JVal *s = json_get(doc.root, "slots"); return s ? (int)s->len : -1; }
/* the key is this file's */
static int fits(void) {
    L2Io io;
    L2 *l;
    int fd = open(file, O_RDWR | O_CLOEXEC), r = -1;
    if (fd >= 0 && !luks2_io_fd(&io, fd) && !luks2_load(&io, 0, &l, NULL)) { r = luks2_check_vk(l, vk); luks2_free(l); }
    close(fd);
    return got_vk && r == LUKS2_OK;
}
static void new_file(off_t size) { int fd = open(file, O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0600); if (fd < 0 || ftruncate(fd, size)) abort(); close(fd); }
#define IS(want, ...) do { const char *a_ = req(__VA_ARGS__); check(!strcmp(a_, want), "wanted %s, got %s", want, ans); } while (0)
static volatile int opened;
static void *slow_open(void *a) { (void)a; req(1, "\"op\":\"safe-open\",\"way\":\"password\",\"password\":\"" PW "\""); opened = 1; return NULL; }

static int main_vault(const char *json) {
    char *rep = NULL;
    size_t n;
    int r = vc_request_wait(json, strlen(json), &rep, &n, 60000), ok = !r && strstr(rep, "\"error\"") == NULL;
    if (rep) look("the vault's answer", rep, n);
    if (!ok) printf("%s -> %s\n", json, rep ? rep : "-");
    free(rep);
    return ok;
}

/* the channel of the Passwords app, the only one that may choose where the vault goes and how it opens */
static int app = -1;
static int asks(const char *want, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static int asks(const char *want, const char *fmt, ...) {
    static uint32_t id;
    static const VwAlloc al = { malloc, realloc, free };
    char j[1024], got[2048] = "none";
    VMsg m;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(j, sizeof j, fmt, ap);
    va_end(ap);
    if (app < 0) app = vc_attach_app(NULL);
    int r = app < 0 || vw_send(app, VW_REQ, ++id, j, strlen(j), NULL, 0);
    while (!r && !(r = vw_recv(app, &m, &al))) {
        int mine = m.kind == VW_REP && m.id == id;
        if (m.kind == VW_REP && m.json) look("an answer to the Passwords app", m.json, m.len);
        if (mine) snprintf(got, sizeof got, "%.*s", (int)m.len, m.json ? m.json : "");
        vw_msg_free(&m, &al);
        if (mine) break;
    }
    if (!strstr(got, want)) printf("%s -> %s\n", j, got);
    return strstr(got, want) != NULL;
}
static void *slow_kept(void *a) { (void)a; req(1, "\"op\":\"safe-open\",\"way\":\"passwords\""); return NULL; }
/* the vault as a .kdbx in a folder of the person's (docs/PASSWORDS-KDBX.md) and safes: each one goes on opening with Passwords,
 * after converting, moving and going back, and its password is only ever in the vault */
static void on_kdbx(const char *home, off_t size) {
    char was[sizeof file], first[sizeof file], second[sizeof file], place[1024];
    const char *why = NULL;
    snprintf(was, sizeof was, "%s", file);
    snprintf(first, sizeof first, "%s/First.safe", home);
    snprintf(second, sizeof second, "%s/Second.safe", home);
    fsops_init(home, "ana");
    snprintf(file, sizeof file, "%s", first);
    new_file(size);
    IS("ok", 1, "\"op\":\"safe-create\",\"password\":\"" PW "\",\"keep\":true,\"title\":\"First\",\"where\":\"/home/ana/First.safe\"");
    unsigned to = vplace_suggested("Boveda", "v.kdbx", &why, place, sizeof place);
    check(to && asks("\"ok\":true", "{\"op\":\"prepare\",\"what\":\"convert\",\"to\":%u,\"title\":\"T\"}", to), "a place: %s", why ? why : "-");
    check(asks("\"ok\":true", "{\"op\":\"create\",\"method\":\"password\",\"password\":\"" VAULT_PW "\"}"), "converted");
    check(asks("\"format\":\"kdbx\"", "{\"op\":\"status\"}"), "a .kdbx");
    IS("ok", 1, "\"op\":\"safe-open\",\"way\":\"passwords\"");
    check(fits(), "the first one, after converting");
    snprintf(file, sizeof file, "%s", second);
    new_file(size);
    IS("ok", 1, "\"op\":\"safe-create\",\"password\":\"" PW2 "\",\"keep\":true,\"title\":\"Second\",\"where\":\"/home/ana/Second.safe\"");
    check(json_num(doc.root, "kept", 0) == 1, "%s", ans);
    for (int turn = 0; turn < 3; turn++) {
        if (turn == 1) {
            to = vplace_suggested("Otra", "v.kdbx", &why, place, sizeof place);
            check(to && asks("\"ok\":true", "{\"op\":\"place-move\",\"to\":%u,\"leave\":false}", to), "moved: %s", why ? why : "-");
        }
        if (turn == 2) {
            check(asks("\"ok\":true", "{\"op\":\"prepare\",\"what\":\"back\"}") && asks("\"ok\":true", "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"" VAULT_PW "\"}"), "back, with what changed since");
            check(!asks("\"format\":\"kdbx\"", "{\"op\":\"status\"}"), "today's vault");
        }
        asks("\"ok\":true", "{\"op\":\"lock\"}");
        for (int i = 0; i < 2; i++) {
            snprintf(file, sizeof file, "%s", i ? second : first);
            IS("vault-locked", 1, "\"op\":\"safe-open\",\"way\":\"passwords\"");
            IS("ok", 0, "\"op\":\"safe-info\"");
            check(json_num(doc.root, "kept", 0) == -1, "%s", ans);
        }
        IS("ok", 1, "\"op\":\"safe-open\",\"way\":\"password\",\"password\":\"" PW2 "\"");
        check(fits(), "with Passwords locked its own password opens it");
        check(asks("\"ok\":true", "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"" VAULT_PW "\"}"), "unlocked");
        for (int i = 0; i < 2; i++) {
            snprintf(file, sizeof file, "%s", i ? second : first);
            IS("ok", 1, "\"op\":\"safe-open\",\"way\":\"passwords\"");
            check(fits(), "turn %d, safe %d", turn, i);
        }
        /* locked while a safe is being opened with it */
        pthread_t t;
        pthread_create(&t, NULL, slow_kept, NULL);
        usleep(20000);
        asks("\"ok\":true", "{\"op\":\"lock\"}");
        pthread_join(t, NULL);
        check((strstr(ans, "\"ok\":true") && fits()) || (strstr(ans, "vault-locked") && !got_vk), "locked meanwhile: %s", ans);
        check(asks("\"ok\":true", "{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"" VAULT_PW "\"}"), "unlocked again");
    }
    snprintf(file, sizeof file, "%s", was);
}

int main(void) {
    char home[180];                                  /* not /tmp: a .kdbx is refused in memory */
    const char *made = test_home("lordos-safe-e2e");
    if (!made || strlen(made) >= sizeof home) return 1;
    snprintf(home, sizeof home, "%s", made);
    setenv("HOME", home, 1);
    unsetenv("DBUS_SESSION_BUS_ADDRESS");
    unsetenv("XDG_RUNTIME_DIR");
    snprintf(file, sizeof file, "%s/Papers.safe", home);
    signal(SIGPIPE, SIG_IGN);
    signal(SIGCHLD, SIG_IGN);
    if (!vc_available()) { printf("safe-vault-e2e: skipped: needs build/lord-vault\n"); return 77; }
    vc_set_safe_hook(on_safe);
    const off_t SIZE = 64 << 20;

    /* the software key keeps nothing of this process's open, or whoever waits for the end of a pipe here waits for ever; and unplugged, it goes:
     * one that stayed took a whole processor until this test ended (2026-12-23: a suite that never did) */
    {
        int q[2];
        pid_t k[2];
        if (pipe2(q, O_CLOEXEC)) return 1;
        int h = softfido_pair(NULL, K1, k);
        close(q[1]);
        struct pollfd e = { q[0], POLLIN, 0 };
        check(poll(&e, 1, 2000) == 1, "a pipe of this process's is open in the key's");
        close(h);
        int there = 1;
        for (int i = 0; i < 40 && there; i++) { usleep(50000); there = !kill(k[0], 0) || !kill(k[1], 0); }
        check(!there, "unplugged, and it is still running");
        if (there) { kill(k[0], SIGKILL); kill(k[1], SIGKILL); }
        close(q[0]);
    }

    /* made with a password */
    new_file(SIZE);
    IS("ok", 1, "\"op\":\"safe-create\",\"password\":\"" PW "\"");
    char rec[64], uuid[64], first[64];
    snprintf(rec, sizeof rec, "%s", json_str(doc.root, "recovery") ? json_str(doc.root, "recovery") : "");
    snprintf(uuid, sizeof uuid, "%s", json_str(doc.root, "uuid") ? json_str(doc.root, "uuid") : "");
    check(strlen(rec) == 47 && strlen(uuid) == 36, "%s", ans);
    check(json_num(doc.root, "off", 0) == 16777216 && json_num(doc.root, "len", 0) == (double)(SIZE - 16777216), "%s", ans);
    check(count() == 2 && slot_of("password", 0) == 0 && slot_of("recovery", 0) == 1, "%s", ans);
    check(fits(), "the key in the pipe opens the file");
    uint8_t orig[64];
    memcpy(orig, vk, 64);
    /* opened */
    IS("ok", 1, "\"op\":\"safe-open\",\"way\":\"password\",\"password\":\"" PW "\"");
    check(fits() && !memcmp(orig, vk, 64) && !json_str(doc.root, "recovery"), "the same key");
    check(!strcmp(steps, ""), "no security key was asked for: %s", steps);
    IS("wrong", 1, "\"op\":\"safe-open\",\"way\":\"password\",\"password\":\"Correct horse 1\"");
    check(!got_vk, "nothing in the pipe after a wrong password");
    IS("wrong", 1, "\"op\":\"safe-open\",\"way\":\"password\"");
    IS("ok", 1, "\"op\":\"safe-open\",\"way\":\"recovery\",\"recovery\":\"%s\"", rec);
    check(fits(), "the recovery key opens it");
    for (char *c = rec; *c; c++) if (*c >= 'A' && *c <= 'Z') *c += 32;
    IS("ok", 1, "\"op\":\"safe-open\",\"way\":\"recovery\",\"recovery\":\"%s\"", rec);
    IS("other-key", 1, "\"op\":\"safe-open\",\"way\":\"key\"");
    IS("failed", 1, "\"op\":\"safe-open\",\"way\":\"magic\",\"password\":\"" PW "\"");
    IS("ok", 0, "\"op\":\"safe-info\"");
    check(json_num(doc.root, "kept", 0) == -1 && count() == 2, "Passwords is locked: not known. %s", ans);

    /* a second password; the proof is needed, and is one that stays */
    IS("wrong", 0, "\"op\":\"safe-add\",\"kind\":\"password\",\"password\":\"" PW2 "\",\"proof\":\"password\",\"proofPassword\":\"never this one\"");
    IS("ok", 0, "\"op\":\"safe-add\",\"kind\":\"password\",\"password\":\"" PW2 "\",\"proof\":\"password\",\"proofPassword\":\"" PW "\"");
    int two = (int)json_num(doc.root, "made", -1);
    check(count() == 3 && two == 2, "%s", ans);
    IS("ok", 1, "\"op\":\"safe-open\",\"way\":\"password\",\"password\":\"" PW2 "\"");
    IS("wrong", 0, "\"op\":\"safe-remove\",\"slot\":0,\"proof\":\"password\",\"proofPassword\":\"" PW "\"");       /* the one that goes proves nothing */
    IS("ok", 0, "\"op\":\"safe-remove\",\"slot\":0,\"proof\":\"password\",\"proofPassword\":\"" PW2 "\"");
    check(count() == 2, "%s", ans);
    IS("wrong", 1, "\"op\":\"safe-open\",\"way\":\"password\",\"password\":\"" PW "\"");
    IS("last-way", 0, "\"op\":\"safe-remove\",\"slot\":2,\"proof\":\"recovery\",\"proofRecovery\":\"%s\"", rec);
    IS("failed", 0, "\"op\":\"safe-remove\",\"slot\":1,\"proof\":\"password\",\"proofPassword\":\"" PW2 "\"");       /* the recovery key is replaced, not removed */
    IS("failed", 0, "\"op\":\"safe-remove\",\"slot\":9,\"proof\":\"password\",\"proofPassword\":\"" PW2 "\"");
    /* a new recovery key: the old one stops working */
    snprintf(first, sizeof first, "%s", rec);
    IS("ok", 0, "\"op\":\"safe-recovery\",\"proof\":\"password\",\"proofPassword\":\"" PW2 "\"");
    snprintf(rec, sizeof rec, "%s", json_str(doc.root, "recovery"));
    check(count() == 2, "%s", ans);
    IS("wrong", 1, "\"op\":\"safe-open\",\"way\":\"recovery\",\"recovery\":\"%s\"", first);
    IS("ok", 1, "\"op\":\"safe-open\",\"way\":\"recovery\",\"recovery\":\"%s\"", rec);

    /* a security key */
    keys[0] = (Key){ NULL, K1, 0, NULL };
    IS("no-key", 0, "\"op\":\"safe-add\",\"kind\":\"key\",\"key\":true,\"proof\":\"password\",\"proofPassword\":\"" PW2 "\"");
    nkeys = 1; nused = 0;
    IS("ok", 0, "\"op\":\"safe-add\",\"kind\":\"key\",\"key\":true,\"proof\":\"password\",\"proofPassword\":\"" PW2 "\"");
    check(!strcmp(steps, "device3 touch touch work "), "%s", steps);
    IS("ok", 1, "\"op\":\"safe-open\",\"way\":\"key\"");
    check(fits() && !strcmp(steps, "device1 touch work "), "%s", steps);
    {   /* what other systems read of it: systemd's token, its own relying party, touch and no PIN */
        L2Io io; L2 *l; L2Fido f;
        int fd = open(file, O_RDWR);
        check(!luks2_io_fd(&io, fd) && !luks2_load(&io, 0, &l, NULL), "load");
        IS("ok", 0, "\"op\":\"safe-info\"");
        check(!luks2_slot_fido(l, slot_of("key", 0), &f) && !strcmp(f.rp, "io.systemd.cryptsetup") && f.pin == 0 && f.up == 1 && f.uv == 0 && f.salt_len == 32, "the token (%s)", f.rp);
        luks2_free(l);
        close(fd);
    }
    /* a stranger's key; and with both plugged in, the second is tried */
    keys[0] = (Key){ NULL, K2, 0, NULL };
    IS("other-key", 1, "\"op\":\"safe-open\",\"way\":\"key\"");
    check(!got_vk, "nothing");
    keys[1] = (Key){ NULL, K1, 0, NULL };
    nkeys = 2;
    IS("ok", 1, "\"op\":\"safe-open\",\"way\":\"key\"");
    check(strstr(steps, "device1") && strstr(steps, "device2"), "%s", steps);
    /* it can prove it too, and then the new key is another one */
    keys[0] = (Key){ NULL, K1, 0, NULL }; keys[1] = (Key){ PIN, K3, 0, NULL };
    IS("pin-needed", 0, "\"op\":\"safe-add\",\"kind\":\"key\",\"key\":true,\"proof\":\"key\"");
    IS("pin", 0, "\"op\":\"safe-add\",\"kind\":\"key\",\"key\":true,\"proof\":\"key\",\"pin\":\"" BAD_PIN "\"");
    IS("ok", 0, "\"op\":\"safe-add\",\"kind\":\"key\",\"key\":true,\"proof\":\"key\",\"pin\":\"" PIN "\"");
    keys[0] = (Key){ PIN, K3, 0, NULL };
    nkeys = 1;
    IS("pin-needed", 1, "\"op\":\"safe-open\",\"way\":\"key\"");
    IS("ok", 1, "\"op\":\"safe-open\",\"way\":\"key\",\"pin\":\"" PIN "\"");
    check(fits(), "with its PIN");
    /* cancelled while it waits for a finger: no key in the pipe */
    cancel_on_touch = 1;
    IS("cancelled", 1, "\"op\":\"safe-open\",\"way\":\"key\",\"pin\":\"" PIN "\"");
    check(!got_vk, "cancelled: nothing in the pipe");
    cancel_on_touch = 0;
    {   /* A PIN typed for a key that has none makes nothing and says so, before any touch: never a way that opens with a touch while who made it thinks that it asks for
         * a PIN. And a key that can't be asked what it is isn't taken for one without a PIN */
        static const char *const how[] = { "\"key\":true", "\"key\":true,\"password\":\"" PW "\"" };
        for (int i = 0; i < 2; i++) for (int bad = 0; bad < 2; bad++) {
            new_file(SIZE);
            keys[0] = (Key){ bad ? PIN : NULL, K1, 0, bad ? "--no-info" : NULL };
            IS(bad ? "failed" : "pin-unset", 1, "\"op\":\"safe-create\",%s,\"pin\":\"" PIN "\"", how[i]);
            check(!strcmp(steps, "device3 ") && !got_vk, "before any touch: %s", steps);
            IS("not-safe", 0, "\"op\":\"safe-info\"");                                     /* nothing was written */
        }
        new_file(SIZE);
        keys[0] = (Key){ NULL, K1, 0, NULL };
        IS("ok", 1, "\"op\":\"safe-create\",\"key\":true,\"password\":\"" PW "\"");
        IS("ok", 1, "\"op\":\"safe-open\",\"way\":\"key\",\"pin\":\"" PIN "\"");               /* to open it, one too many weakens nothing */
        keys[0] = (Key){ NULL, K2, 0, NULL };
        IS("pin-unset", 0, "\"op\":\"safe-add\",\"kind\":\"key\",\"key\":true,\"pin\":\"" PIN "\",\"proof\":\"password\",\"proofPassword\":\"" PW "\"");
        check(!strstr(steps, "touch"), "%s", steps);
        keys[0] = (Key){ PIN, K2, 0, "--no-info" };
        IS("failed", 0, "\"op\":\"safe-add\",\"kind\":\"key\",\"key\":true,\"pin\":\"" PIN "\",\"proof\":\"password\",\"proofPassword\":\"" PW "\"");
        check(!strstr(steps, "touch"), "%s", steps);
        IS("ok", 0, "\"op\":\"safe-info\"");
        check(count() == 3, "nothing was added: %s", ans);
    }
    /* a safe that opens only with a key */
    new_file(SIZE);
    keys[0] = (Key){ NULL, K1, 0, NULL };
    IS("ok", 1, "\"op\":\"safe-create\",\"key\":true");
    check(fits() && count() == 2 && slot_of("key", 0) == 0, "%s", ans);
    IS("ok", 1, "\"op\":\"safe-open\",\"way\":\"key\"");
    new_file(SIZE);
    IS("ok", 1, "\"op\":\"safe-create\",\"key\":true,\"password\":\"" PW "\"");
    check(fits() && count() == 3 && slot_of("password", 0) == 0 && slot_of("key", 0) == 1, "%s", ans);
    nkeys = 0;
    new_file(SIZE);
    IS("no-key", 1, "\"op\":\"safe-create\",\"key\":true");
    IS("failed", 1, "\"op\":\"safe-create\"");
    IS("not-safe", 1, "\"op\":\"safe-open\",\"way\":\"password\",\"password\":\"" PW "\"");

    /* Passwords */
    new_file(SIZE);
    IS("vault-locked", 1, "\"op\":\"safe-create\",\"password\":\"" PW "\",\"keep\":true,\"title\":\"Papers\",\"where\":\"/home/ana/Papers.safe\"");
    check(main_vault("{\"op\":\"create\",\"method\":\"password\",\"password\":\"" VAULT_PW "\",\"targetMs\":100}"), "Passwords' vault");
    new_file(SIZE);
    IS("ok", 1, "\"op\":\"safe-create\",\"password\":\"" PW "\",\"keep\":true,\"title\":\"Papers\",\"where\":\"/home/ana/Papers.safe\"");
    check(json_num(doc.root, "kept", 0) == 1, "%s", ans);
    IS("ok", 1, "\"op\":\"safe-open\",\"way\":\"passwords\"");
    check(fits(), "with what Passwords keeps");
    char moved[600];
    snprintf(moved, sizeof moved, "%s/Elsewhere.safe", home);
    check(!rename(file, moved) && !rename(moved, file), "moved");
    char *rep = NULL;
    size_t rn;
    vc_request_wait("{\"op\":\"list\"}", 13, &rep, &rn, 10000);
    if (rep) look("the vault's list", rep, rn);
    check(rep && strstr(rep, "\"cat\":\"safe\"") && strstr(rep, "\"title\":\"Papers\"") && !strstr(rep, PW), "%s", rep ? rep : "-");
    free(rep);
    main_vault("{\"op\":\"lock\"}");
    IS("vault-locked", 1, "\"op\":\"safe-open\",\"way\":\"passwords\"");
    check(main_vault("{\"op\":\"unlock\",\"method\":\"password\",\"password\":\"" VAULT_PW "\"}"), "unlocked");
    IS("ok", 0, "\"op\":\"safe-info\"");
    check(json_num(doc.root, "kept", 0) == 1, "%s", ans);
    new_file(SIZE);
    IS("ok", 1, "\"op\":\"safe-create\",\"password\":\"" PW "\"");
    check(json_num(doc.root, "kept", 9) == 0, "%s", ans);
    IS("not-kept", 1, "\"op\":\"safe-open\",\"way\":\"passwords\"");

    /* a file from elsewhere: 512-byte sectors; more memory than lord-vault gives */
    for (int big = 0; big < 2; big++) {
        new_file(SIZE);
        L2Io io; L2 *l = NULL; uint8_t k[64];
        int fd = open(file, O_RDWR);
        L2Kdf kdf = { big ? 600u << 10 : 32768, 2, 1 };
        L2Key key = { .kind = L2K_PASSWORD, .data = PW, .len = strlen(PW) };
        check(!luks2_io_fd(&io, fd) && !luks2_create(&io, big ? 4096 : 512, &key, &kdf, k, &l), "made with the library");
        luks2_free(l);
        close(fd);
        IS("settings", 1, "\"op\":\"safe-open\",\"way\":\"password\",\"password\":\"" PW "\"");
        check(!got_vk, "nothing");
    }
    /* one whose file grows says its maximum, in every answer; a longer file, all of it; never less than there is; and one without it says nothing */
    new_file(SIZE);
    IS("ok", 1, "\"op\":\"safe-create\",\"password\":\"" PW "\",\"max\":107374182400");
    check(json_num(doc.root, "max", 0) == 107374182400.0, "%s", ans);
    { double was = json_num(doc.root, "len", 0); check(!truncate(file, (off_t)SIZE + (8 << 20)), "longer");
      IS("ok", 1, "\"op\":\"safe-open\",\"way\":\"password\",\"password\":\"" PW "\"");
      check(json_num(doc.root, "len", 0) == was + (8 << 20) && json_num(doc.root, "max", 0) == 107374182400.0, "%s", ans); }
    new_file(SIZE);
    IS("failed", 1, "\"op\":\"safe-create\",\"password\":\"" PW "\",\"max\":4096");
    IS("failed", 1, "\"op\":\"safe-create\",\"password\":\"" PW "\",\"max\":107374182401");
    new_file(SIZE);
    IS("ok", 1, "\"op\":\"safe-create\",\"password\":\"" PW "\"");
    check(json_num(doc.root, "max", -1) == -1, "%s", ans);
    /* a second file with the same ways (Make it smaller): one key for both, each to its own pipe, and the first isn't written */
    {
        char other[sizeof file + 8];
        struct stat a0, a1;
        int f[4], p1[2], p2[2];
        uint8_t k1[65], k2[65];
        new_file(SIZE);
        IS("ok", 1, "\"op\":\"safe-create\",\"password\":\"" PW "\"");
        snprintf(other, sizeof other, "%s.two", file);
        for (int bad = 2; bad >= 0; bad--) {
            f[0] = open(file, O_RDONLY | O_CLOEXEC); f[2] = open(other, O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
            check(f[0] >= 0 && f[2] >= 0 && !ftruncate(f[2], (16 << 20) + (1 << 20)) && !pipe2(p1, O_CLOEXEC | O_NONBLOCK) && !pipe2(p2, O_CLOEXEC | O_NONBLOCK) && !fstat(f[0], &a0), "files");
            f[1] = p1[1]; f[3] = p2[1];
            if (bad == 2) { close(f[3]); }
            char j[300], *rep = NULL;
            size_t n = 0;
            snprintf(j, sizeof j, "{\"op\":\"safe-twin\",\"rid\":7,\"way\":\"password\",\"password\":\"%s\"}", bad == 1 ? "never this one" : PW);
            check(!vc_request_wait_fds(j, strlen(j), f, bad == 2 ? 3 : 4, &rep, &n, 60000) && rep, "asked");
            if (rep) look("a second file's answer", rep, n);
            ssize_t n1 = read(p1[0], k1, 65), n2 = read(p2[0], k2, 65);
            if (bad) check(rep && strstr(rep, bad == 1 ? "\"wrong\"" : "\"failed\"") && n1 <= 0 && n2 <= 0, "%d: %s, no key", bad, rep ? rep : "-");
            else check(rep && strstr(rep, "\"len2\":1048576") && n1 == 64 && n2 == 64 && !memcmp(k1, k2, 64), "%s: %zd %zd", rep ? rep : "-", n1, n2);
            free(rep);
            close(p1[0]); close(p2[0]);
            check(!stat(file, &a1) && a0.st_mtim.tv_sec == a1.st_mtim.tv_sec && a0.st_mtim.tv_nsec == a1.st_mtim.tv_nsec && a0.st_size == a1.st_size, "the first isn't written");
        }
        char keep[sizeof file];
        snprintf(keep, sizeof keep, "%s", file);
        snprintf(file, sizeof file, "%.*s", (int)sizeof file - 1, other);
        IS("ok", 1, "\"op\":\"safe-open\",\"way\":\"password\",\"password\":\"" PW "\"");
        check(fits() && json_num(doc.root, "max", 0) == (double)(SIZE - (16 << 20)), "the new one opens with the same password, and may get as large as the first: %s", ans);
        unlink(file);
        snprintf(file, sizeof file, "%s", keep);
    }
    /* a cut left one copy of the header: opening puts it back */
    new_file(SIZE);
    IS("ok", 1, "\"op\":\"safe-create\",\"password\":\"" PW "\"");
    { int fd = open(file, O_RDWR); char z[512] = { 0 }; check(pwrite(fd, z, sizeof z, 0) == sizeof z, "cut"); close(fd); }
    IS("ok", 1, "\"op\":\"safe-open\",\"way\":\"password\",\"password\":\"" PW "\"");
    { int fd = open(file, O_RDWR); char m[6]; check(pread(fd, m, 6, 0) == 6 && !memcmp(m, "LUKS\xba\xbe", 6), "both copies again"); close(fd); }

    /* never from JavaScript, nor from the Passwords app: only a request of lord-server's own code */
    {
        int fds[2] = { open(file, O_RDWR | O_CLOEXEC), -1 }, p[2];
        check(!pipe2(p, O_CLOEXEC), "pipe");
        fds[1] = p[1];
        const char *j = "{\"op\":\"safe-open\",\"rid\":1,\"way\":\"password\",\"password\":\"" PW "\"}";
        int id = vc_request(j, strlen(j), fds, 2);
        char *s = NULL;
        double t0 = now_ms();
        int refused = 0;
        while (!refused && now_ms() - t0 < 10000) { if (!(s = vc_poll())) { usleep(2000); continue; } look("an answer to JavaScript", s, strlen(s)); refused = strstr(s, "unknown-op") != NULL; vc_poll_free(s); }
        uint8_t b[8];
        check(id > 0 && refused && read(p[0], b, 8) == 0, "a request of JavaScript's is refused");
        close(p[0]);
    }
    /* lord-vault goes on answering while a password is tried */
    {
        pthread_t t;
        double t0 = now_ms();
        pthread_create(&t, NULL, slow_open, NULL);
        usleep(30000);
        int answered = main_vault("{\"op\":\"strength\",\"password\":\"x\"}"), during = !opened;
        pthread_join(t, NULL);
        check(answered && during && fits(), "answered while it opened (%.0f ms)", now_ms() - t0);
    }
    on_kdbx(home, SIZE);
    {   /* and that is seen, plain or written with escapes, and nothing else is */
        const char *plain = "{\"a\":[1,{\"b\":\"x " PIN "\"}]}", *escaped = "{\"a\":[1,{\"b\":\"x yz-PIN-\\u006fne\"}]}", *none = "{\"a\":[1,{\"b\":\"24682468 yz-PIN\"}]}";
        printf("two that hold it, on purpose:\n");
        check(holds("plain", plain, strlen(plain)) == 2 && holds("escaped", escaped, strlen(escaped)) == 1 && !holds("none", none, strlen(none)) && nanswers > 100, "%d answers looked at", nanswers);
    }
    char hex[17];
    for (int i = 0; i < 8; i++) snprintf(hex + i * 2, 3, "%02x", orig[i]);
    check(!strstr(all, hex), "the volume key was in an answer");
    printf("safe-vault-e2e: %d checks, %d failed\n", total, fails);
    vc_lock_all("logout");
    char cmd[260];
    snprintf(cmd, sizeof cmd, "find '%s' -depth -delete", home);
    if (system(cmd)) { /* a leftover in /tmp */ }
    return fails != 0;
}
