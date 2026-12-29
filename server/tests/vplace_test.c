/* vplace_test.c — where the Passwords vault is and saving it there (src/vault/vplace.c), in a temporary home: which places
 * are taken, saving over a file another program changed, moving, converting, going back; a kill at every step of each;
 * the protection of the file (fsops.c); and the thread with the folder's watch. Nothing here is a real vault: files that
 * begin like one. */
#include "test_home.h"
#include "vault/vplace.h"
#include "vault/vwire.h"
#include "fsops.h"
#include "pkg/crypto.h"

#include <sched.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int fails, total;
static void check_(int ok, const char *what, int line) { total++; if (!ok) { fails++; printf("FAIL line %d: %s\n", line, what); } }
#define ok(c, w) check_(!!(c), w, __LINE__)
static char home[PATH_MAX];
static char rep[20000];
static int out = -1;
static char noted[256];
static void note(const char *j) { snprintf(noted, sizeof noted, "%s", j); }

static const char *P(const char *rel) { static char b[8][PATH_MAX + 160]; static int i; i = (i + 1) % 8; snprintf(b[i], sizeof b[i], "%s/%s", home, rel); return b[i]; }
static void put(const char *path, const char *text) { FILE *f = fopen(path, "w"); if (f) { fwrite(text, 1, strlen(text), f); fclose(f); } }
/* contents that begin like a .kdbx (k 1) or a .lvault */
static const char *body(int k, const char *tag) { static char b[8][200]; static int i; i = (i + 1) % 8; snprintf(b[i], sizeof b[i], "%s%-180s", k ? "\x03\xd9\xa2\x9a\x67\xfb\x4b\xb5" : "LORDVLT\x1a", tag); return b[i]; }
static int has(const char *path, const char *text) {
    char b[400] = "";
    FILE *f = fopen(path, "r");
    size_t n = f ? fread(b, 1, sizeof b - 1, f) : 0;
    if (f) fclose(f);
    return f && n == strlen(text) && !memcmp(b, text, n);
}
static int there(const char *path) { struct stat st; return !lstat(path, &st); }
static const char *ask(const char *json) { if (out >= 0) close(out); vplace_handle(json, strlen(json), rep, sizeof rep, &out); return rep; }
static int good(const char *r) { return strstr(r, "\"ok\":true") != NULL; }
static int err(const char *r, const char *c) { char b[64]; snprintf(b, sizeof b, "\"error\":\"%s\"", c); return strstr(r, b) != NULL; }
static int out_is(const char *text) { char b[400] = ""; ssize_t n = out >= 0 ? pread(out, b, sizeof b - 1, 0) : -1; return n == (ssize_t)strlen(text) && !memcmp(b, text, (size_t)n); }

#define VID "00112233445566778899aabbccddeeff"
static int count_kept(void) { char c[PATH_MAX + 100]; int n = -1; snprintf(c, sizeof c, "ls '%s' | wc -l", P(".local/share/lordos/vault/v-" VID "/kept")); FILE *f = popen(c, "r"); if (f) { if (fscanf(f, "%d", &n) != 1) n = -1; pclose(f); } return n; }
/* what lord-vault does: a memory file, filled, and then the request with its size and hash */
static const char *with(const char *op, unsigned to, const char *text) {
    char j[300], hex[65];
    uint8_t h[32];
    ask("{\"op\":\"buf\"}");
    if (out < 0 || write(out, text, strlen(text)) < 0) return "";
    sha256(text, strlen(text), h);
    hex_encode(h, 32, hex);
    snprintf(j, sizeof j, "{\"op\":\"%s\",\"to\":%u,\"size\":%zu,\"sha\":\"%s\"}", op, to, strlen(text), hex);
    return ask(j);
}
static const char *whose = VID;                              /* before "made": a conversion */
static const char *use(unsigned to, const char *kind, const char *before) { char j[260]; snprintf(j, sizeof j, "{\"op\":\"use\",\"to\":%u,\"kind\":\"%s\",\"before\":\"%s\",\"vault\":\"%s\"%s}", to, kind, !strcmp(before, "made") ? "old" : before, whose, !strcmp(before, "made") ? ",\"made\":true" : ""); return ask(j); }
static const char *check_new(unsigned to) { char j[80]; snprintf(j, sizeof j, "{\"op\":\"check\",\"to\":%u}", to); return ask(j); }

static void wipe(const char *dir) { char c[PATH_MAX + 64]; snprintf(c, sizeof c, "find '%s' -mindepth 1 -delete 2>/dev/null", dir); if (system(c)) { /* */ } }
static void fresh(void) {
    wipe(home);
    mkdir(P(".local"), 0700); mkdir(P(".local/share"), 0700); mkdir(P(".local/share/lordos"), 0700); mkdir(P(".local/share/lordos/vault"), 0700);
    mkdir(P("Docs"), 0755);
    fsops_init(home, "tester");
    vplace_test_noswap = 0;
    vplace_test_fs = NULL;
    vplace_step = NULL;
    ok(!vplace_init(home, "tester", note), "init");
}
static unsigned cand(const char *path, int existing) { const char *why; char j[9000]; unsigned t = vplace_candidate(path, existing, &why, j, sizeof j); if (!t) printf("  %s: %s\n", path, why); return t; }

/* a .kdbx in use at Docs/v.kdbx, holding "one" */
static void placed(void) {
    fresh();
    unsigned t = cand(P("Docs/v.kdbx"), 0);
    ok(t && good(with("new", t, body(1, "one"))) && good(check_new(t)) && out_is(body(1, "one")) && good(use(t, "kdbx", "leave")), "made");
}

static const char *why_of(const char *path, int existing) { char r[PATH_MAX]; unsigned w; const char *e = vplace_check(path, existing, r, sizeof r, &w); return e ? e : ""; }

static int in_docs(const char *dir) { size_t n = strlen(P("Docs")); return !strncmp(dir, P("Docs"), n) && (!dir[n] || dir[n] == '/'); }
static void test_places(void) {
    fresh();
    const char *w;
    char j[9000];
    ok(!strcmp(why_of(P("Docs/a.kdbx"), 0), ""), "a folder of the person's");
    ok(!strcmp(why_of("/tmp/a.kdbx", 0), "temp") || !strcmp(why_of("/tmp/a.kdbx", 0), "outside"), "/tmp");
    ok(!strcmp(why_of("/etc/a.kdbx", 0), "outside"), "the system's");
    ok(!strcmp(why_of(P("none/a.kdbx"), 0), "nofolder") && !strcmp(why_of(P("Docs/.a"), 0), "name") && !strcmp(why_of("rel", 0), "name") && !strcmp(why_of(P("Docs/a\nb"), 0), "name"), "names");
    mkdir(P(".hidden"), 0700); mkdir(P(".local/share/Trash"), 0700); mkdir(P(".local/share/Trash/files"), 0700); mkdir(P("Cloud"), 0755); mkdir(P("Cloud/acc"), 0755); mkdir(P("Android"), 0755);
    ok(!strcmp(why_of(P(".hidden/a.kdbx"), 0), "hidden") && !strcmp(why_of(P(".local/share/Trash/files/a.kdbx"), 0), "trash"), "hidden folders and the Trash");
    put(P("loose.kdbx"), "x");
    ok(!strcmp(why_of(P("a.kdbx"), 0), "home") && !strcmp(why_of(P("loose.kdbx"), 1), "home"), "loose in the home: other apps can't be kept out of it");
    ok(!strcmp(why_of(P("Cloud/acc/a.kdbx"), 0), "cloud") && !strcmp(why_of(P("Android/a.kdbx"), 0), "shared"), "Cloud and Android");
    static const char *const fs[][2] = { { "nfs4", "network" }, { "cifs", "network" }, { "fuse.sshfs", "network" }, { "fuse.rclone", "cloud" }, { "tmpfs", "temp" }, { "9p", "network" }, { "ext4", "" }, { "vfat", "" }, { "exfat", "" }, { "fuseblk", "" } };
    for (size_t i = 0; i < sizeof fs / sizeof *fs; i++) { vplace_test_fs = fs[i][0]; ok(!strcmp(why_of(P("Docs/a.kdbx"), 0), fs[i][1]), fs[i][0]); }
    vplace_test_fs = NULL;
    mkdir(P("open"), 0755); chmod(P("open"), 0777); mkdir(P("ro"), 0755); chmod(P("ro"), 0555);
    ok(!strcmp(why_of(P("open/a.kdbx"), 0), "others"), "a folder anyone can write");
    ok(getuid() == 0 || !strcmp(why_of(P("ro/a.kdbx"), 0), "readonly"), "read only");
    chmod(P("ro"), 0755);
    put(P("Docs/there.kdbx"), body(1, "x"));
    ok(!strcmp(why_of(P("Docs/there.kdbx"), 0), "exists") && !strcmp(why_of(P("Docs/there.kdbx"), 1), "") && !strcmp(why_of(P("Docs"), 1), "notfile") && !strcmp(why_of(P("Docs/gone"), 1), "gone"), "a file that is there");
    char r[PATH_MAX];
    ok(!symlink(P("Docs/there.kdbx"), P("link.kdbx")) && !vplace_check(P("link.kdbx"), 1, r, sizeof r, NULL) && !strcmp(r, P("Docs/there.kdbx")), "a link is followed once, to the file");
    ok(!symlink("/etc", P("etc")) && !strcmp(why_of(P("etc/a.kdbx"), 0), "outside"), "a link out of the home");
    /* a folder a virtual machine has: refused when it is chosen, and again when it is used */
    vplace_set_shared(in_docs);
    ok(!strcmp(why_of(P("Docs/a.kdbx"), 0), "shared") && !strcmp(why_of(P("Docs/there.kdbx"), 1), "shared"), "a folder a machine has");
    vplace_set_shared(NULL);
    vplace_set_safe(in_docs);
    ok(!strcmp(why_of(P("Docs/a.kdbx"), 0), "safe") && !strcmp(why_of(P("Docs/there.kdbx"), 1), "safe"), "in an open safe");
    vplace_set_safe(NULL);
    unsigned c1 = vplace_candidate(P("Docs/there.kdbx"), 1, &w, j, sizeof j), c2 = vplace_candidate(P("Docs/new.kdbx"), 0, &w, j, sizeof j), c3 = vplace_candidate(P("Docs/new2.kdbx"), 0, &w, j, sizeof j);
    ok(c1 && c2 && c3 && good(with("new", c2, body(1, "n"))) && good(check_new(c2)), "chosen, and one made");
    vplace_set_shared(in_docs);
    ok(err(use(c1, "kdbx", "leave"), "shared") && err(use(c2, "kdbx", "leave"), "shared") && err(with("new", c3, body(1, "n")), "shared") && !there(P("Docs/new2.kdbx")), "given to a machine since then: not used, and nothing made in it");
    ok(strstr(ask("{\"op\":\"where\"}"), "\"state\":\"none\"") != NULL, "the vault is where it was");
    vplace_set_shared(NULL);
    unlink(P("Docs/new.kdbx"));
    unsigned t = vplace_suggested("Contraseñas", "Contraseñas.kdbx", &w, j, sizeof j);
    ok(t && strstr(j, "\"folder\":\"~/Contraseñas\"") && !there(P("Contraseñas")), "suggested; nothing made yet");
    ok(!vplace_suggested("../x", "a", &w, j, sizeof j) && !vplace_suggested("a/b", "a", &w, j, sizeof j) && !vplace_suggested(".x", "a", &w, j, sizeof j), "only plain names");
    ok(good(with("new", t, body(1, "s"))) && has(P("Contraseñas/Contraseñas.kdbx"), body(1, "s")), "made when used");
    struct stat st;
    ok(!stat(P("Contraseñas"), &st) && (st.st_mode & 0777) == 0700 && !stat(P("Contraseñas/Contraseñas.kdbx"), &st) && (st.st_mode & 0777) == 0600, "for the person only");
}

static void test_requests(void) {
    placed();
    ok(err(ask("{\"op\":\"nothing\"}"), "bad-request") && err(ask("x"), "bad-request") && err(ask("[]"), "bad-request"), "bad requests");
    ok(err(with("new", 12345, body(1, "z")), "gone"), "a number nobody chose");
    ok(err(with("save", 0, "not a vault, whatever it says it is, and long enough to be taken for one of them"), "bad-request"), "only a vault is saved");
    ask("{\"op\":\"buf\"}");
    ok(err(ask("{\"op\":\"save\",\"size\":188,\"sha\":\"00\"}"), "bad-request"), "a hash that isn't");
    unsigned t = cand(P("Docs/w.kdbx"), 0);
    put(P("Docs/w.kdbx"), "mine");
    ok(err(with("new", t, body(1, "z")), "exists") && has(P("Docs/w.kdbx"), "mine"), "never over a file that appeared");
    const char *w = ask("{\"op\":\"where\"}");
    ok(good(w) && strstr(w, "\"state\":\"ok\"") && strstr(w, "\"name\":\"v.kdbx\"") && strstr(w, "\"folder\":\"~/Docs\"") && !strstr(w, home), "where, without the path");
}

/* whose the copies are: a vault that hasn't said it keeps none; another one put in the same place has its own */
static int count_of(const char *id) { char c[PATH_MAX + 200]; int n = 0; snprintf(c, sizeof c, "ls '%s/v-%s/kept' 2>/dev/null | wc -l", P(".local/share/lordos/vault"), id); FILE *f = popen(c, "r"); if (f) { if (fscanf(f, "%d", &n) != 1) n = -1; pclose(f); } return n; }
static void test_whose(void) {
    placed();
    with("save", 0, body(1, "a")); with("save", 0, body(1, "b"));
    int n = count_kept();
    put(P("Docs/v.kdbx"), body(1, "another vault"));
    ok(err(ask("{\"op\":\"good\"}"), "io") && err(ask("{\"op\":\"good\",\"vault\":\"../../x\"}"), "io"), "whose, or nothing");
    ask("{\"op\":\"read\"}");
    ok(good(ask("{\"op\":\"good\",\"vault\":\"ffffffffffffffffffffffffffffffff\"}")) && count_of("ffffffffffffffffffffffffffffffff") == 1 && count_kept() == n, "another vault in that place has its own copies");
    int all = n + count_of("ffffffffffffffffffffffffffffffff");
    ok(err(ask("{\"op\":\"forget\"}"), "other") && err(ask("{\"op\":\"forget\",\"vault\":\"\"}"), "other") && err(ask("{\"op\":\"forget\",\"vault\":7}"), "other") && err(ask("{\"op\":\"forget\",\"vault\":\"" VID "\"}"), "other") && count_kept() + count_of("ffffffffffffffffffffffffffffffff") == all, "nothing is cleaned for a vault that isn't the one here, or isn't named");
    ok(strstr(ask("{\"op\":\"forget\",\"vault\":\"ffffffffffffffffffffffffffffffff\"}"), "\"left\":0") && count_kept() == n && count_of("ffffffffffffffffffffffffffffffff") == 1, "and cleaning them doesn't touch the others'");
    ok(strstr(ask("{\"op\":\"where\"}"), "\"vault\":\"ffffffffffffffffffffffffffffffff\""), "it is known the next time");
    ok(!vplace_init(home, "tester", note) && strstr(ask("{\"op\":\"where\"}"), "\"vault\":\"ffffffffffffffffffffffffffffffff\""), "and after starting again");
}

/* ---- no version that is only in one place is ever removed ---- */
static int anywhere(const char *text) {                      /* in the vault's folder or in ours, under whatever name */
    char c[2 * PATH_MAX], h[65];
    uint8_t s[32];
    sha256(text, strlen(text), s);
    hex_encode(s, 32, h);
    snprintf(c, sizeof c, "find '%s' '%s' -type f -exec sha256sum {} + | grep -q %s", P("Docs"), P(".local"), h);
    return system(c) == 0;
}
static int inject_at, die_at, at_n;
static char other[600];
static void inject_die(const char *w) {
    (void)w;
    at_n++;
    if (at_n == inject_at) put(P("Docs/v.kdbx"), other);
    if (at_n == die_at) _exit(0);
}
static void test_only_copy(void) {
    int cases = 0, lost = 0, front = 0;
    snprintf(other, sizeof other, "%s", body(1, "theirs, just written"));
    for (int noswap = 0; noswap < 2; noswap++) for (inject_at = 1; inject_at < 14; inject_at++) for (die_at = inject_at; die_at < 16; die_at++) {
        placed();
        vplace_test_noswap = noswap;
        fflush(stdout);
        pid_t p = fork();
        if (!p) { at_n = 0; vplace_step = inject_die; with("save", 0, body(1, "ours")); _exit(1); }
        int st = 0;
        waitpid(p, &st, 0);
        if (WEXITSTATUS(st)) break;
        if (noswap && inject_at >= 5) continue;              /* over it by name: the gap the document tells, between the last look and the rename */
        cases++;
        ok(!vplace_init(home, "tester", note), "again");
        vplace_test_noswap = noswap;
        ask("{\"op\":\"read\"}");
        int here = anywhere(other);
        front += out_is(other);
        for (int i = 0; i < 6 && here; i++) { char v[24]; snprintf(v, sizeof v, "later%d", i); const char *a = with("save", 0, body(1, v)); if (i == 0 && strstr(a, "changed")) with("save", 0, body(1, v)); if (i == 0) here = anywhere(other); }
        if (!here) { lost++; printf("  lost: written at step %d, killed at %d%s\n", inject_at, die_at, noswap ? ", no swap" : ""); }
    }
    vplace_test_noswap = 0;
    ok(!lost, "another program's version, with both of us killed at any moment");
    printf("  written by another while saving, and killed: %d cases, %d lost, in its place in %d\n", cases, lost, front);
    /* neither the one we know, nor ours, nor in a place where it can go back: beside, protected like the vault, and told */
    placed();
    {
        char t[200], a[65], b[65];
        uint8_t h[32];
        sha256("x", 1, h); hex_encode(h, 32, a); sha256("y", 1, h); hex_encode(h, 32, b);
        snprintf(t, sizeof t, "%s %s\n", a, b);
        put(P(".local/share/lordos/vault/v-" VID "/swap"), t);
        put(P("Docs/v.kdbx.lordos-tmp"), body(1, "whose is this"));
        ask("{\"op\":\"read\"}");
        ok(has(P("Docs/v.kdbx.1.kdbx"), body(1, "whose is this")) && !there(P("Docs/v.kdbx.lordos-tmp")), "one nobody knows is left beside");
        ok(fsops_vault(P("Docs/v.kdbx.1.kdbx")) && !fsops_readable(P("Docs/v.kdbx.1.kdbx")) && !fsops_allowed(P("Docs/v.kdbx.1.kdbx")), "and no app reads or changes it");
        ok(strstr(ask("{\"op\":\"where\"}"), "\"beside\":\"v.kdbx.1.kdbx\"") != NULL, "and it is told");
        ok(cand(P("Docs/v.kdbx.1.kdbx"), 1), "and Passwords can open it");
    }
    /* an old version put back: the later one stays here however many times it is saved after */
    placed();
    for (int i = 0; i < 3; i++) { char v[8]; snprintf(v, sizeof v, "n%d", i); with("save", 0, body(1, v)); }
    put(P("Docs/v.kdbx"), body(1, "n0"));
    ok(strstr(ask("{\"op\":\"read\"}"), "older") && good(ask("{\"op\":\"good\",\"vault\":\"" VID "\"}")), "an old one, put back");
    for (int i = 0; i < 10; i++) { char v[8]; snprintf(v, sizeof v, "m%d", i); with("save", 0, body(1, v)); }
    ok(anywhere(body(1, "n2")) && good(ask("{\"op\":\"read\",\"kept\":true,\"later\":true}")) && out_is(body(1, "n2")), "the later one is still here, and can be opened");
    ok(good(ask("{\"op\":\"read\",\"kept\":true}")) && out_is(body(1, "m9")), "and the last copy is the one of now");
    ok(strstr(ask("{\"op\":\"forget\",\"vault\":\"" VID "\"}"), "\"left\":1") && anywhere(body(1, "n2")), "taking a key away doesn't throw it out: it is said");
    /* somebody's file with our temporary's name where a new one is going */
    unsigned t = cand(P("Docs/z.kdbx"), 0);
    put(P("Docs/z.kdbx.lordos-tmp"), "somebody's");
    ok(err(with("new", t, body(1, "z")), "exists") && has(P("Docs/z.kdbx.lordos-tmp"), "somebody's"), "isn't removed");
    /* moving today's vault: the version before it goes with the last ones */
    fresh();
    put(P(".local/share/lordos/vault/contrasenas.lvault"), "LORDVLT\x1a today's vault, long enough to be one: ........................................");
    put(P(".local/share/lordos/vault/contrasenas.lvault.bak"), "LORDVLT\x1a the version before that one, also long enough: ...............................");
    t = cand(P("Docs/m.lvault"), 0);
    ok(good(with("new", t, "LORDVLT\x1a today's vault, long enough to be one: ........................................")) && good(check_new(t)) && good(use(t, "lvault", "drop")), "moved");
    ok(!there(P(".local/share/lordos/vault/contrasenas.lvault")) && !there(P(".local/share/lordos/vault/contrasenas.lvault.bak")) && anywhere("LORDVLT\x1a the version before that one, also long enough: ..............................."), "nothing of it is lost");
}

/* a change of keys: written beside and read back before it takes the vault's place */
static void test_stage(void) {
    for (int noswap = 0; noswap < 2; noswap++) {
        placed();
        vplace_test_noswap = noswap;
        with("save", 0, body(1, "a")); with("save", 0, body(1, "b"));
        ok(good(with("stage", 0, body(1, "c"))) && out_is(body(1, "c")) && has(P("Docs/v.kdbx"), body(1, "b")), "staged: the vault is the one of before");
        ok(good(ask("{\"op\":\"unstage\"}")) && !there(P("Docs/v.kdbx.lordos-tmp")) && has(P("Docs/v.kdbx"), body(1, "b")), "and given up");
        ok(err(ask("{\"op\":\"commit\"}"), "gone") && has(P("Docs/v.kdbx"), body(1, "b")), "nothing to commit then");
        with("stage", 0, body(1, "c"));
        put(P("Docs/v.kdbx.lordos-tmp"), body(1, "x"));
        ok(err(ask("{\"op\":\"commit\"}"), "gone") && has(P("Docs/v.kdbx"), body(1, "b")), "a staged file somebody changed");
        with("stage", 0, body(1, "c"));
        put(P("Docs/v.kdbx"), body(1, "theirs"));
        const char *r = ask("{\"op\":\"commit\"}");
        ok(good(r) && strstr(r, "changed") && out_is(body(1, "theirs")) && has(P("Docs/v.kdbx"), body(1, "theirs")) && !there(P("Docs/v.kdbx.lordos-tmp")), "changed meanwhile: theirs stays");
        with("stage", 0, body(1, "d"));
        ok(count_kept() > 1 && good(ask("{\"op\":\"commit\"}")) && strstr(ask("{\"op\":\"forget\",\"vault\":\"" VID "\"}"), "\"left\":0") && good(ask("{\"op\":\"forget\",\"vault\":\"" VID "\"}")) && has(P("Docs/v.kdbx"), body(1, "d")) && count_kept() == 1, "committed, and the older copies are gone");
        ok(good(ask("{\"op\":\"read\",\"kept\":true}")) && out_is(body(1, "d")), "the last copy is the new one");
    }
    vplace_test_noswap = 0;
}

static void test_save(void) {
    for (int noswap = 0; noswap < 2; noswap++) {
        placed();
        vplace_test_noswap = noswap;
        ok(good(with("save", 0, body(1, "two"))) && has(P("Docs/v.kdbx"), body(1, "two")) && !there(P("Docs/v.kdbx.lordos-tmp")), "saved");
        for (int i = 0; i < 6; i++) { char a[8]; snprintf(a, sizeof a, "v%d", i); ok(good(with("save", 0, body(1, a))), "saved again"); }
        FILE *f;
        char c[PATH_MAX + 100];
        int n = -1;
        snprintf(c, sizeof c, "ls '%s' | wc -l", P(".local/share/lordos/vault/v-" VID "/kept"));
        if ((f = popen(c, "r"))) { if (fscanf(f, "%d", &n) != 1) n = -1; pclose(f); }
        ok(n == VPLACE_KEPT, "the last versions are kept, and no more");
        ok(good(ask("{\"op\":\"read\",\"kept\":true}")) && out_is(body(1, "v5")), "the last copy is the vault as it is now");
        const char *o = ask("{\"op\":\"read\"}");
        ok(good(o) && !strstr(o, "older") && out_is(body(1, "v5")), "not an old one");
        put(P("Docs/v.kdbx"), body(1, "v3"));
        o = ask("{\"op\":\"read\"}");
        ok(good(o) && strstr(o, "\"older\":true"), "an old version put back is noticed");
        put(P("Docs/v.kdbx"), body(1, "new"));
        ok(good(ask("{\"op\":\"read\",\"peek\":true}")) && out_is(body(1, "new")) && strstr(with("save", 0, body(1, "ours")), "changed") && has(P("Docs/v.kdbx"), body(1, "new")), "looking at it isn't knowing it: nothing is written over");
        ok(!strstr(ask("{\"op\":\"read\"}"), "older") && good(ask("{\"op\":\"good\",\"vault\":\"" VID "\"}")), "one never seen isn't");
        ask("{\"op\":\"read\",\"kept\":true}");
        ok(out_is(body(1, "new")), "and once opened it is the last copy");
        /* another program changed it: nothing is written, and its version is handed over */
        put(P("Docs/v.kdbx"), body(1, "theirs"));
        const char *r = with("save", 0, body(1, "ours"));
        ok(good(r) && strstr(r, "\"changed\":true") && out_is(body(1, "theirs")) && has(P("Docs/v.kdbx"), body(1, "theirs")), "changed by another program");
        ok(good(with("save", 0, body(1, "merged"))) && has(P("Docs/v.kdbx"), body(1, "merged")), "then the merge is saved");
        /* gone */
        unlink(P("Docs/v.kdbx"));
        ok(err(with("save", 0, body(1, "x")), "missing") && !there(P("Docs/v.kdbx")) && strstr(ask("{\"op\":\"where\"}"), "\"state\":\"missing\""), "not made again by itself");
        char j[300], hex[65];
        uint8_t h[32];
        ask("{\"op\":\"buf\"}");
        const char *b = body(1, "back");
        ok(write(out, b, strlen(b)) > 0, "fill");
        sha256(b, strlen(b), h);
        hex_encode(h, 32, hex);
        snprintf(j, sizeof j, "{\"op\":\"save\",\"again\":true,\"size\":%zu,\"sha\":\"%s\"}", strlen(b), hex);
        ok(good(ask(j)) && has(P("Docs/v.kdbx"), b), "but when the person says so");
        /* the folder replaced by a link: not followed */
        rename(P("Docs"), P("Other"));
        ok(!symlink(P("Other"), P("Docs")) && err(with("save", 0, body(1, "x")), "missing") && has(P("Other/v.kdbx"), b), "a link put in the way isn't followed");
        unlink(P("Docs"));
        rename(P("Other"), P("Docs"));
    }
    /* between the look and the swap */
    placed();
    extern void race(const char *);
    vplace_step = race;
    const char *r = with("save", 0, body(1, "ours"));
    vplace_step = NULL;
    ok(good(r) && strstr(r, "\"changed\":true") && out_is(body(1, "raced")) && has(P("Docs/v.kdbx"), body(1, "raced")), "changed at the last moment: theirs stays");
}
void race(const char *w) { if (!strcmp(w, "tmp-synced")) { put(P("Docs/n"), body(1, "raced")); rename(P("Docs/n"), P("Docs/v.kdbx")); } }

static void test_move(void) {
    /* the vault of always, in our folder */
    fresh();
    put(P(".local/share/lordos/vault/contrasenas.lvault"), body(0, "lv"));
    put(P(".local/share/lordos/vault/contrasenas.lvault.bak"), body(0, "b"));
    ok(strstr(ask("{\"op\":\"where\"}"), "\"state\":\"none\""), "the vault of always has no place");
    unsigned t = cand(P("Docs/m.lvault"), 0);
    ok(good(with("new", t, body(0, "lv"))) && good(check_new(t)) && good(use(t, "lvault", "drop")), "moved");
    ok(has(P("Docs/m.lvault"), body(0, "lv")) && !there(P(".local/share/lordos/vault/contrasenas.lvault")) && !there(P(".local/share/lordos/vault/contrasenas.lvault.bak")), "it is there and not here");
    /* again, to another folder */
    ok(good(ask("{\"op\":\"read\"}")) && out_is(body(0, "lv")), "read");
    mkdir(P("Two"), 0755);
    t = cand(P("Two/n.lvault"), 0);
    ok(good(with("new", t, body(0, "lv"))) && good(use(t, "lvault", "drop")) && has(P("Two/n.lvault"), body(0, "lv")) && !there(P("Docs/m.lvault")), "moved again");
    /* the one there changed meanwhile: it isn't deleted */
    ok(good(ask("{\"op\":\"read\"}")), "read");
    t = cand(P("Docs/o.lvault"), 0);
    ok(good(with("new", t, body(0, "lv"))), "new");
    put(P("Two/n.lvault"), body(0, "changed"));
    ok(strstr(use(t, "lvault", "drop"), "\"left\":true") && has(P("Two/n.lvault"), body(0, "changed")), "one that changed meanwhile stays");
    ok(!vplace_init(home, "tester", note) && strstr(ask("{\"op\":\"where\"}"), "\"name\":\"o.lvault\""), "it is remembered");
}

static void test_convert(void) {
    fresh();
    static char lv[PATH_MAX];
    snprintf(lv, sizeof lv, "%s", P(".local/share/lordos/vault/contrasenas.lvault"));
    put(lv, body(0, "lv"));
    unsigned t = cand(P("Docs/c.kdbx"), 0);
    ok(good(with("new", t, body(1, "k"))) && good(use(t, "kdbx", "made")), "converted");
    const char *w = ask("{\"op\":\"where\"}");
    ok(has(lv, body(0, "lv")) && strstr(w, "\"old\":{\"kind\":\"lvault\"") && strstr(w, "\"own\":true"), "the one from before stays, and is said");
    ok(good(ask("{\"op\":\"read\",\"old\":true}")) && out_is(body(0, "lv")), "and can be read");
    ok(strstr(ask("{\"op\":\"where\"}"), "\"made\":true") && good(ask("{\"op\":\"read\",\"old\":true,\"over\":true}")), "it is known that this one was made from it");
    ok(good(ask("{\"op\":\"back\"}")) && strstr(ask("{\"op\":\"where\"}"), "\"state\":\"none\"") && has(P("Docs/c.kdbx"), body(1, "k")) && has(lv, body(0, "lv")), "back; both files are there");
    ok(err(ask("{\"op\":\"back\"}"), "missing") && err(ask("{\"op\":\"old-delete\"}"), "missing"), "nothing to go back to");
    t = cand(P("Docs/d.kdbx"), 0);
    ok(good(with("new", t, body(1, "k2"))) && good(use(t, "kdbx", "made")), "again");
    /* opening another file doesn't make it forget the one that waits; and that one wasn't made from it */
    put(P("Docs/e.kdbx"), body(1, "e"));
    t = cand(P("Docs/e.kdbx"), 1);
    whose = "ffeeddccbbaa99887766554433221100";
    ok(good(check_new(t)) && out_is(body(1, "e")) && good(use(t, "kdbx", "old")) && strstr(ask("{\"op\":\"where\"}"), "\"old\":{\"kind\":\"lvault\"") && has(P("Docs/d.kdbx"), body(1, "k2")), "another file the person has");
    whose = VID;
    ok(strstr(ask("{\"op\":\"where\"}"), "\"made\":false") && err(ask("{\"op\":\"old-delete\"}"), "other") && has(lv, body(0, "lv")), "with another vault in use, the one from before can't be deleted");
    ok(err(ask("{\"op\":\"read\",\"old\":true,\"over\":true}"), "other") && good(ask("{\"op\":\"read\",\"old\":true}")) && out_is(body(0, "lv")), "nor written with what this one has; it is read");
    /* the converted one again: it is known, and its conversion still counts after moving it */
    t = cand(P("Docs/d.kdbx"), 1);
    ok(good(check_new(t)) && good(use(t, "kdbx", "leave")) && strstr(ask("{\"op\":\"where\"}"), "\"made\":true"), "the converted one, opened again");
    ok(good(ask("{\"op\":\"read\"}")), "read");
    t = cand(P("Docs/d2.kdbx"), 0);
    ok(good(with("new", t, body(1, "k2"))) && good(use(t, "kdbx", "drop")) && strstr(ask("{\"op\":\"where\"}"), "\"made\":true"), "and moved");
    fsops_init(home, "tester");
    ok(!vplace_init(home, "tester", note) && strstr(ask("{\"op\":\"where\"}"), "\"made\":true"), "it is remembered");
    ok(good(ask("{\"op\":\"old-delete\"}")) && !there(lv) && !strstr(ask("{\"op\":\"where\"}"), "\"old\""), "deleted by the person");
    /* in the place of the .lvault, without the mark of a conversion */
    fresh();
    put(lv, body(0, "lv"));
    put(P("Docs/e.kdbx"), body(1, "e"));
    t = cand(P("Docs/e.kdbx"), 1);
    ok(good(check_new(t)) && good(use(t, "kdbx", "old")) && strstr(ask("{\"op\":\"where\"}"), "\"made\":false") && err(ask("{\"op\":\"old-delete\"}"), "other") && has(lv, body(0, "lv")), "a file opened from the .lvault isn't a conversion of it");
    ok(good(ask("{\"op\":\"back\"}")) && strstr(ask("{\"op\":\"where\"}"), "\"state\":\"none\"") && has(lv, body(0, "lv")) && has(P("Docs/e.kdbx"), body(1, "e")), "and there is a way back");
    /* taking back a file just made */
    t = cand(P("Docs/u.kdbx"), 0);
    char j[60];
    snprintf(j, sizeof j, "{\"op\":\"undo\",\"to\":%u}", t);
    ok(good(with("new", t, body(1, "u"))) && good(ask(j)) && !there(P("Docs/u.kdbx")), "undone");
    t = cand(P("Docs/u.kdbx"), 0);
    snprintf(j, sizeof j, "{\"op\":\"undo\",\"to\":%u}", t);
    ok(good(with("new", t, body(1, "u"))), "new");
    put(P("Docs/u.kdbx"), "person's now");
    ok(err(ask(j), "io") && there(P("Docs/u.kdbx")), "but not one that isn't ours any more");
}

/* ---- a kill at every step ---- */

static int left_steps;
static void killer(const char *w) { (void)w; if (!--left_steps) _exit(9); }

/* what the child does, by kind; the parent then looks at what is left. → 1 when it was killed */
static int killed_at(int kind, int step, unsigned t) {
    fflush(stdout);
    pid_t p = fork();
    if (!p) {
        left_steps = step;
        vplace_step = killer;
        if (kind == 0) with("save", 0, body(1, "two"));
        if (kind == 1 || kind == 2) { with("new", t, kind == 1 ? body(0, "lv") : body(1, "k")); check_new(t); use(t, kind == 1 ? "lvault" : "kdbx", kind == 1 ? "drop" : "made"); }
        if (kind == 3) ask("{\"op\":\"back\"}");
        if (kind == 4) ask("{\"op\":\"old-delete\"}");
        _exit(0);
    }
    int st;
    waitpid(p, &st, 0);
    return WIFEXITED(st) && WEXITSTATUS(st) == 9;
}

static void test_kills(void) {
    static const char *const names[] = { "save", "move", "convert", "go back", "delete the old one" };
    for (int noswap = 0; noswap < 2; noswap++) for (int kind = 0; kind < 5; kind++) {
        int steps = 0, bad = 0;
        const char *lv;
        for (int step = 1; step < 200; step++) {
            unsigned t = 0;
            if (kind == 0) placed();
            else {
                fresh();
                put(P(".local/share/lordos/vault/contrasenas.lvault"), body(0, "lv"));
                t = cand(P("Docs/c"), 0);
                if (kind > 2) { with("new", t, body(1, "k")); use(t, "kdbx", "made"); }
            }
            vplace_test_noswap = noswap;
            int killed = killed_at(kind, step, t);
            /* a new session */
            fsops_init(home, "tester");
            vplace_init(home, "tester", note);
            const char *w = ask("{\"op\":\"where\"}");
            char ws[2000];
            snprintf(ws, sizeof ws, "%.1999s", w);
            lv = P(".local/share/lordos/vault/contrasenas.lvault");
            int now_c = strstr(ws, "\"state\":\"ok\"") && strstr(ws, "\"name\":\"c\"");
            int is_default = strstr(ws, "\"state\":\"none\"") != NULL;
            if (kind == 0) {
                int one = has(P("Docs/v.kdbx"), body(1, "one")), two = has(P("Docs/v.kdbx"), body(1, "two"));
                if (!(one || two) || (!killed && !two)) bad++;
                /* and it can be saved again, whatever was left */
                if (!good(ask("{\"op\":\"read\"}")) || !good(with("save", 0, body(1, "three"))) || !has(P("Docs/v.kdbx"), body(1, "three")) || there(P("Docs/v.kdbx.lordos-tmp"))) bad++;
            } else if (kind == 1) {
                /* one place or the other, and there is a whole vault there */
                if (now_c ? !has(P("Docs/c"), body(0, "lv")) : !is_default || !has(lv, body(0, "lv"))) bad++;
                if (!killed && (!now_c || there(lv))) bad++;
            } else if (kind == 2) {
                if (!has(lv, body(0, "lv"))) bad++;                            /* the one from before is never touched */
                if (now_c ? !has(P("Docs/c"), body(1, "k")) || !strstr(ws, "\"made\":true") : !is_default) bad++;
                if (!killed && !now_c) bad++;
            } else if (kind == 3) {
                if (!has(lv, body(0, "lv")) || !has(P("Docs/c"), body(1, "k")) || (now_c ? !strstr(ws, "\"old\"") : !is_default)) bad++;
            } else if (!now_c || !has(P("Docs/c"), body(1, "k")) || (!killed && (there(lv) || strstr(ws, "\"old\"")))) bad++;
            if (!killed) break;
            steps++;
        }
        ok(!bad && steps > 0, names[kind]);
        printf("  %s%s: killed at each of %d steps, %d bad\n", names[kind], noswap ? " (a disk that can't swap names)" : "", steps, bad);
    }
}

static void test_protect(void) {
    placed();
    char v[PATH_MAX];                                        /* P()'s texts are reused */
    snprintf(v, sizeof v, "%s", P("Docs/v.kdbx"));
    ok(!fsops_allowed(v) && !fsops_readable(v) && fsops_protected(v), "nobody else reads or writes it");
    ok(!fsops_allowed(P("Docs/v.kdbx.lordos-tmp")) && !fsops_readable(P("Docs/v.kdbx.bak")), "nor what is written beside it");
    ok(fsops_protected_resolved(P("Docs")) && fsops_protected_below(P("Docs")) && !fsops_protected(P("Docs")) && fsops_allowed(P("Docs/other.txt")), "its folder can't be lent; the other files are as always");
    ok(!fsops_readable(P(".local/share/lordos/vault/contrasenas.lvault")) && !fsops_readable(P(".local/share/lordos/vault/kept/x")) && !fsops_allowed(P(".local/share/lordos/vault")) && !fsops_readable(P(".local/share/lordos/vault-cloud/x/out.kdbx")) && !fsops_allowed(P(".local/share/lordos/vault-cloud/x")) && fsops_protected(P(".local/share/lordos/vault-cloud")), "nor our own folder");
    char e[200], o[PATH_MAX], d[PATH_MAX];
    int down;
    ok(fsops_rename(P("Docs"), P("Docs2"), e, sizeof e) == -1 && fsops_rename(v, P("x"), e, sizeof e) == -1 && there(v), "nor is it renamed, nor its folder");
    ok(fsops_resolve_target(v, o, sizeof o, d, sizeof d, &down) == -2 && fsops_resolve_target(P(".local/share/lordos/vault/x"), o, sizeof o, d, sizeof d, &down) == -2 && fsops_resolve_readable(v, o, &down) == -2, "said as protected");
    /* another process, that only knows the home */
    pid_t p = fork();
    if (!p) { fsops_protect_file(FSOPS_PF_VAULT, ""); int was = fsops_allowed(v); fsops_init(home, "tester"); _exit(was && !fsops_allowed(v) && !fsops_readable(v) ? 0 : 1); }
    int st;
    waitpid(p, &st, 0);
    ok(!st, "another process finds it by itself");
    /* what it was before a conversion is protected too; after going back, the .kdbx is the person's file again */
    fresh();
    put(P(".local/share/lordos/vault/contrasenas.lvault"), body(0, "lv"));
    unsigned t = cand(P("Docs/c.kdbx"), 0);
    with("new", t, body(1, "k")); use(t, "kdbx", "old");
    ok(!fsops_allowed(P("Docs/c.kdbx")), "in use");
    ask("{\"op\":\"back\"}");
    ok(fsops_allowed(P("Docs/c.kdbx")), "not in use");
}


/* over the socket, with the folder watched */
static int rpc(int s, const char *j, char *r, size_t n, int *fd) {
    VMsg m;
    if (vw_send(s, VW_REQ, 1, j, strlen(j), NULL, 0) || vw_recv(s, &m, &vw_malloc)) return -1;
    snprintf(r, n, "%s", m.json ? m.json : "");
    *fd = m.nfds ? m.fds[0] : -1;
    m.nfds = 0;
    vw_msg_free(&m, &vw_malloc);
    return 0;
}
static int noted_in(const char *w, int ms) { for (int i = 0; i < ms / 20; i++) { if (strstr(noted, w)) return 1; usleep(20000); } return 0; }

/* a disk mounted over the folder that was being looked at (unplugged and plugged again): what changes there is told. In a
 * namespace of its own; where one can't be made, it isn't tried */
static int covered(void) {
    char m[64];
    unsigned u = getuid(), g = getgid();
    if (unshare(CLONE_NEWUSER | CLONE_NEWNS)) return 2;
    int f = open("/proc/self/setgroups", O_WRONLY); if (f >= 0) { if (write(f, "deny", 4) != 4) return 2; close(f); }
    snprintf(m, sizeof m, "%u %u 1", u, u); f = open("/proc/self/uid_map", O_WRONLY); if (f < 0 || write(f, m, strlen(m)) < 0) return 2;
    close(f);
    snprintf(m, sizeof m, "%u %u 1", g, g); f = open("/proc/self/gid_map", O_WRONLY); if (f < 0 || write(f, m, strlen(m)) < 0) return 2;
    close(f);
    placed();
    mkdir(P("Disk"), 0700);
    char b[1024];
    snprintf(b, sizeof b, "cp '%s' '%s'", P("Docs/v.kdbx"), P("Disk/v.kdbx"));
    if (system(b) || mount(NULL, "/", NULL, MS_REC | MS_PRIVATE, NULL)) return 2;
    int sv[2], fd = -1;
    char r[3000];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv) || vplace_serve(sv[0]) || rpc(sv[1], "{\"op\":\"read\"}", r, sizeof r, &fd)) return 3;
    usleep(200000);
    if (mount(P("Disk"), P("Docs"), NULL, MS_BIND, NULL)) return 2;
    usleep(2600000);                                         /* the next look */
    noted[0] = 0;
    put(P("Docs/v.kdbx"), body(1, "theirs, on the disk"));
    return noted_in("place-changed", 4000) ? 0 : 1;
}

static void test_thread(void) {
    fflush(stdout);
    pid_t p = fork();
    if (!p) { int c = covered(); _exit(c); }
    int st = 0;
    waitpid(p, &st, 0);
    if (WEXITSTATUS(st) == 2) printf("  no namespace of its own here: a disk mounted over the folder isn't tried\n");
    else ok(!WEXITSTATUS(st), "a change on a disk mounted over the folder is told");
    placed();
    int sv[2], fd = -1;
    char r[3000];
    ok(!socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv) && !vplace_serve(sv[0]), "serve");
    ok(!rpc(sv[1], "{\"op\":\"read\"}", r, sizeof r, &fd) && good(r) && fd >= 0, "read over the socket");
    if (fd >= 0) close(fd);
    usleep(100000);
    noted[0] = 0;
    put(P("Docs/other"), "x");
    ok(!noted_in("place-changed", 700), "another file in the folder says nothing");
    put(P("Docs/v.kdbx"), body(1, "theirs"));
    ok(noted_in("place-changed", 3000), "a change by another program is told");
    ok(!rpc(sv[1], "{\"op\":\"read\"}", r, sizeof r, &fd) && good(r), "read again");
    if (fd >= 0) close(fd);
    noted[0] = 0;
    /* as most programs save: a new file over the old */
    put(P("Docs/tmp1"), body(1, "theirs2"));
    rename(P("Docs/tmp1"), P("Docs/v.kdbx"));
    ok(noted_in("place-changed", 3000), "saved by a rename");
    noted[0] = 0;
    unlink(P("Docs/v.kdbx"));
    ok(noted_in("\"state\":\"missing\"", 4000), "taken away is told");
    put(P("Docs/v.kdbx"), body(1, "theirs2"));
    ok(noted_in("\"state\":\"ok\"", 4000), "and back");
    close(sv[1]);
    usleep(100000);
}

int main(void) {
    const char *t = test_home("vplace-test");
    if (!t || !realpath(t, home)) return 1;
    test_places();
    test_requests();
    test_save();
    test_stage();
    test_whose();
    test_only_copy();
    test_move();
    test_convert();
    test_kills();
    test_protect();
    test_thread();
    wipe(home);
    rmdir(home);
    printf("vplace-test: %d/%d\n", total - fails, total);
    return fails ? 1 : 0;
}
