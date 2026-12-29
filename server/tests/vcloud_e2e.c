/* vcloud_e2e.c — a vault in step with an account, lord-server's side (src/vault/vcloud.c, cloud/cloud_object.c, vplace.c), in a temporary home, against
 * a pretend rclone service that this program is too: an account that answers, doesn't, is full, cuts an upload, has no hashes, forgets the folder, or
 * is written by somebody else at the worst moment. lord-vault is a stand-in with files that begin like a .kdbx and hold a list of letters: joining is
 * having both's. With a real rclone: vcloud_e2e --rclone <program>, its accounts being folders. No real vault, account or network. */
#include "test_home.h"
#include "../src/cloud/cloud_int.h"
#include "../src/cloud/cloud_object.h"
#include "../src/doc/wire.h"
#include "../src/fsops.h"
#include "../src/pkg/crypto.h"
#include "../src/sec/json.h"
#include "../src/vault/vcloud.h"
#include "../src/vault/vplace.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

static int fails, total, real_rclone;
static void state_out(void);
static void ok_(int c, const char *w, int line) { total++; if (!c) { fails++; printf("FAIL line %d: %s\n", line, w); state_out(); } }
#define ok(c, w) ok_(!!(c), w, __LINE__)
static char home[PATH_MAX], adir[PATH_MAX];
#define SIG "\x03\xd9\xa2\x9a\x67\xfb\x4b\xb5"
#define VID "00112233445566778899aabbccddeeff"
static const char *P(const char *rel) { static char b[8][PATH_MAX + 200]; static int i; i = (i + 1) % 8; snprintf(b[i], sizeof b[i], "%s/%s", home, rel); return b[i]; }
static const char *A(const char *rel) { static char b[8][PATH_MAX + 200]; static int i; i = (i + 1) % 8; snprintf(b[i], sizeof b[i], "%s/%s", adir, rel); return b[i]; }

/* ---- the documents: SIG, the vault, what it has, how strong it is made, and a number that no two saves share ---- */
static _Atomic unsigned nth = 1;
typedef struct { char vault, has[80]; int weak; unsigned rev; } Doc;
static int doc_text(const Doc *d, char *o, size_t n) { return snprintf(o, n, SIG "%c %s %d %08u\n%-100s", d->vault, d->has[0] ? d->has : "-", d->weak, d->rev, ""); }
static int doc_of(Doc *d, const char *t, size_t n) {
    char b[300];
    if (n < 60 || n >= sizeof b || memcmp(t, SIG, 8)) return -1;
    memcpy(b, t, n); b[n] = 0;
    if (n < 115 || sscanf(b + 8, "%c %79s %d %u", &d->vault, d->has, &d->weak, &d->rev) != 4) return -1;
    if (d->has[0] == '-') d->has[0] = 0;
    return 0;
}
static int doc_read(const char *path, Doc *d) { char b[300]; int f = open(path, O_RDONLY); ssize_t n = f >= 0 ? read(f, b, sizeof b) : -1; if (f >= 0) close(f); return n < 0 ? -1 : doc_of(d, b, (size_t)n); }
static void put(const char *path, const char *t, size_t n) { char tmp[PATH_MAX + 300]; snprintf(tmp, sizeof tmp, "%s.w", path); int f = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0600); if (f >= 0) { if (write(f, t, n) != (ssize_t)n) { /* */ } close(f); rename(tmp, path); } }
static void doc_put(const char *path, char vault, const char *has, int weak) { Doc d = { .vault = vault, .weak = weak, .rev = nth++ }; char b[300]; snprintf(d.has, sizeof d.has, "%s", has); int n = doc_text(&d, b, sizeof b); put(path, b, (size_t)n); }
static int both(char *o, const char *a, const char *b) { char s[80] = ""; int more = 0; snprintf(s, 79, "%.78s", a); for (; *b; b++) if (!strchr(s, *b)) { size_t l = strlen(s); s[l] = *b; s[l + 1] = 0; more = 1; } snprintf(o, 79, "%.78s", s); return more; }

/* ---- the pretend service ---- */
static struct { _Atomic int offline, full, cut, nohash, forget_dir, refuse, slow; _Atomic int sent, brought, blind; void (*_Atomic before_copy)(const char *src, const char *dst); } F;
static void fs_path(char *o, size_t n, const char *fs, const char *rem) {
    if (!strcmp(fs, "c0000000a:")) snprintf(o, n, "%s/%s", adir, rem);
    else snprintf(o, n, "%s/%s", fs, rem);
}
static void sum_file(const char *p, char hex[65], struct stat *st) {
    char b[4096]; uint8_t h[32]; Sha256 s; ssize_t n;
    int f = open(p, O_RDONLY);
    sha256_init(&s);
    fstat(f, st);
    while ((n = read(f, b, sizeof b)) > 0) sha256_update(&s, b, (size_t)n);
    close(f);
    sha256_final(&s, h);
    hex_encode(h, 32, hex);
}
static int serve_one(const char *path, const JVal *j, char *o, size_t n) {
    struct stat st;
    char p[PATH_MAX], q[PATH_MAX + 300], hex[65];
    if (F.refuse) { snprintf(o, n, "{\"error\":\"couldn't fetch token: invalid_grant\",\"status\":500}"); return 500; }
    if (!strcmp(path, "/operations/stat")) {
        fs_path(p, sizeof p, json_str(j, "fs"), json_str(j, "remote"));
        if (lstat(p, &st)) { snprintf(o, n, "{\"item\":null}"); return 200; }
        sum_file(p, hex, &st);
        snprintf(o, n, "{\"item\":{\"Path\":\"x\",\"Size\":%lld,\"ModTime\":\"%lld\",\"IsDir\":%s%s%s%s}}", (long long)st.st_size, (long long)st.st_mtime, S_ISDIR(st.st_mode) ? "true" : "false",
                 F.nohash ? "" : ",\"Hashes\":{\"sha256\":\"", F.nohash ? "" : hex, F.nohash ? "" : "\"}");
        return 200;
    }
    if (!strcmp(path, "/operations/list")) {
        fs_path(p, sizeof p, json_str(j, "fs"), json_str(j, "remote"));
        DIR *d = F.forget_dir ? NULL : opendir(p);
        if (!d) { snprintf(o, n, "{\"error\":\"error in ListJSON: directory not found\",\"status\":404}"); return 404; }
        size_t k = (size_t)snprintf(o, n, "{\"list\":[");
        int c = 0;
        for (struct dirent *e; (e = readdir(d));) if (e->d_name[0] != '.') { snprintf(q, sizeof q, "%s/%s", p, e->d_name); k += (size_t)snprintf(o + k, n - k, "%s{\"Name\":\"%s\",\"IsDir\":%s}", c++ ? "," : "", e->d_name, !stat(q, &st) && S_ISDIR(st.st_mode) ? "true" : "false"); }
        closedir(d);
        snprintf(o + k, n - k, "]}");
        return 200;
    }
    if (!strcmp(path, "/operations/copyfile")) {
        const char *sf = json_str(j, "srcFs"), *df = json_str(j, "dstFs");
        fs_path(p, sizeof p, sf, json_str(j, "srcRemote"));
        fs_path(q, sizeof q, df, json_str(j, "dstRemote"));
        int up = !strncmp(df, "c0", 2);
        void (*bc)(const char *, const char *) = F.before_copy;
        if (bc) { F.before_copy = NULL; bc(p, q); }
        if (up && F.full) { snprintf(o, n, "{\"error\":\"googleapi: Error 403: The user's Drive storage quota has been exceeded., storageQuotaExceeded\"}"); return 500; }
        for (char *s = q + strlen(df[0] == '/' ? df : adir) + 1; up && (s = strchr(s, '/')); s++) { *s = 0; mkdir(q, 0700); *s = '/'; }
        char b[400];
        int f = open(p, O_RDONLY);                           /* follows a link, as rclone would */
        ssize_t r = f >= 0 ? read(f, b, sizeof b) : -1;
        if (f >= 0) close(f);
        if (r < 0) { snprintf(o, n, "{\"error\":\"object not found\"}"); return 404; }
        if (up) F.sent++; else F.brought++;
        if (F.cut && up) { r /= 2; F.cut = 0; int t = open(q, O_WRONLY | O_CREAT | O_TRUNC, 0600); if (write(t, b, (size_t)r)) { /* */ } close(t); return -1; }
        int t = open(q, O_WRONLY | O_CREAT | O_TRUNC, 0600);
        if (t < 0 || write(t, b, (size_t)r) != r) { if (t >= 0) close(t); snprintf(o, n, "{\"error\":\"x\"}"); return 500; }
        close(t);
        snprintf(o, n, "{}");
        return 200;
    }
    snprintf(o, n, "{\"error\":\"no such method\"}");
    F.blind++;                                               /* nothing else may ever be asked for */
    return 404;
}
static void *service(void *arg) {
    int l = *(int *)arg;
    static char b[70000], o[70000];
    for (;;) {
        int s = accept(l, NULL, NULL);
        if (s < 0) return NULL;
        size_t n = 0;
        ssize_t r;
        char *body = NULL, *cl;
        while (n < sizeof b - 1 && (r = read(s, b + n, sizeof b - 1 - n)) > 0) {
            n += (size_t)r; b[n] = 0;
            if ((body = strstr(b, "\r\n\r\n")) && (cl = strstr(b, "Content-Length:")) && n >= (size_t)(body + 4 - b) + (size_t)atol(cl + 15)) break;
        }
        if (F.offline || !body) { close(s); continue; }
        char path[80] = "";
        sscanf(b, "POST %79s", path);
        JDoc d;
        int st = json_parse(body + 4, strlen(body + 4), &d, NULL, 0) ? 400 : serve_one(path, d.root, o, sizeof o);
        if (st > 0) { char h[200]; int k = snprintf(h, sizeof h, "HTTP/1.0 %d X\r\nContent-Length: %zu\r\n\r\n", st, strlen(o)); if (write(s, h, (size_t)k) < 0 || write(s, o, strlen(o)) < 0) { /* */ } }
        if (st != 400) json_free(&d);
        close(s);
    }
}

/* ---- the pretend lord-vault: what it is told, and what it asks of vplace.c ---- */
static struct { _Atomic int open, jobs, use; char has[80]; char last[16]; char vault; const char *_Atomic say; void (*_Atomic slow)(void); } LV = { .vault = 'V' };
static pthread_mutex_t lv = PTHREAD_MUTEX_INITIALIZER;
static char rep[40000];
static int out = -1;
static int ask(const char *json) { if (out >= 0) close(out); out = -1; vplace_handle(json, strlen(json), rep, sizeof rep, &out); return strstr(rep, "\"ok\":true") != NULL; }
static int lv_with(const char *op, unsigned to, const char *t, size_t n) {
    char j[300], hex[65]; uint8_t h[32];
    if (!ask("{\"op\":\"buf\"}") || out < 0 || write(out, t, n) < 0) return 0;
    sha256(t, n, h); hex_encode(h, 32, hex);
    snprintf(j, sizeof j, "{\"op\":\"%s\",\"to\":%u,\"size\":%zu,\"sha\":\"%s\"}", op, to, n, hex);
    return ask(j);
}
static int lv_save_raw(const char *t, size_t n) { return lv_with("save", 0, t, n) && !strstr(rep, "changed"); }
static int lv_save(void) { Doc d = { .vault = LV.vault, .rev = nth++ }; char b[300]; snprintf(d.has, sizeof d.has, "%s", LV.has); int n = doc_text(&d, b, sizeof b); return lv_save_raw(b, (size_t)n); }
static int lv_open(void) { char b[300]; Doc d; ssize_t n; pthread_mutex_lock(&lv); int r = ask("{\"op\":\"read\"}") && out >= 0 && (n = pread(out, b, sizeof b, 0)) > 0 && !doc_of(&d, b, (size_t)n) && ask("{\"op\":\"good\",\"vault\":\"" VID "\",\"in\":true}"); if (r) { snprintf(LV.has, 80, "%s", d.has); LV.open = 1; } pthread_mutex_unlock(&lv); return r; }
static int lv_add(const char *letters) { pthread_mutex_lock(&lv); both(LV.has, LV.has, letters); int r = lv_save(); pthread_mutex_unlock(&lv); return r; }
static char lv_sum[65];                                      /* of what it was given: it says it back */
static void lv_done(const char *res) { char j[200]; snprintf(LV.last, sizeof LV.last, "%s", res); snprintf(j, sizeof j, "{\"op\":\"cloud-done\",\"result\":\"%s\",\"sum\":\"%s\"}", res, lv_sum); ask(j); }
static void lv_took(const char *b, ssize_t n) { uint8_t h[32]; sha256(b, n > 0 ? (size_t)n : 0, h); hex_encode(h, 32, lv_sum); }
static void *lv_job(void *u) {
    (void)u;
    char b[300];
    Doc d;
    pthread_mutex_lock(&lv);
    if (!LV.open) lv_done("locked");
    else if (!ask("{\"op\":\"read\",\"cloud\":true}") || out < 0) lv_done("io");
    else {
        ssize_t n = pread(out, b, sizeof b, 0);
        lv_took(b, n);
        void (*slow)(void) = LV.slow;
        LV.slow = NULL;
        if (slow) slow();
        const char *say = LV.say;
        if (say && !*say) { /* it was killed: nothing is said */ }
        else if (say) lv_done(say);
        else if (n < 0 || doc_of(&d, b, (size_t)n)) lv_done("damaged");
        else if (d.vault != LV.vault) lv_done("other");
        else if (d.weak == 2 && !LV.use) lv_done("older");      /* an old one, that somebody put back */
        else {
            char all[80];
            int mine = both(all, d.has, LV.has), news = both(all, LV.has, d.has);
            if (!mine && !d.weak) { snprintf(LV.has, 80, "%s", d.has); lv_done(lv_save_raw(b, (size_t)n) ? "joined" : "io"); }
            else if (!news && d.weak && !mine) lv_done("weaker");
            else { snprintf(LV.has, 80, "%s", all); lv_done(!news || lv_save() ? "joined" : "io"); }
        }
    }
    pthread_mutex_unlock(&lv);
    LV.jobs--;
    return NULL;
}
static void note(const char *j) { if (!strstr(j, "place-cloud")) return; LV.use = strstr(j, "\"use\":true") != NULL; LV.jobs++; pthread_t t; if (!pthread_create(&t, NULL, lv_job, NULL)) pthread_detach(t); }

/* ---- looking ---- */
static char now_j[60000];
static const char *list_now(void) { char *l = vplace_list_json(NULL); snprintf(now_j, sizeof now_j, "%s", l ? l : ""); free(l); return now_j; }
static int is(const char *state) { char w[60]; snprintf(w, sizeof w, "\"state\":\"%s\",\"why\"", state); return strstr(list_now(), w) != NULL; }
static int why(const char *s) { char w[60]; snprintf(w, sizeof w, "\"why\":\"%s\"", s); return strstr(list_now(), w) != NULL; }
static int rest(void) { for (int i = 0, k = 0; i < 3000; i++) { usleep(5000); k = vcloud_test_rest(0) && !LV.jobs ? k + 1 : 0; if (k > 6) return 1; } printf("  no rest: %s\n", list_now()); return 0; }
static int has(const char *path, const char *letters) { Doc d; char x[80]; return !doc_read(path, &d) && d.vault == 'V' && !both(x, d.has, letters) && !both(x, letters, d.has); }
static int has_all(const char *l) { for (; *l; l++) if (!strchr(LV.has, *l)) return 0; return has(P("Docs/Personal.kdbx"), LV.has); }
static int same(const char *a, const char *b) { char x[400], y[400]; int f = open(a, O_RDONLY), g = open(b, O_RDONLY); ssize_t n = read(f, x, 400), m = read(g, y, 400); close(f); close(g); return n > 0 && n == m && !memcmp(x, y, (size_t)n); }
static int files_in(const char *dir) { DIR *d = opendir(dir); int n = 0; for (struct dirent *e; d && (e = readdir(d));) n += e->d_name[0] != '.'; if (d) closedir(d); return n; }
static void nudge(void) { vcloud_do(0, "now", NULL); }
static const char *which(void) { static char h[65]; const char *w = strstr(list_now(), "\"which\":\""); h[0] = 0; if (w) { snprintf(h, 65, "%s", w + 9); h[strcspn(h, "\"")] = 0; } return h; }
static int say(const char *what) { return vcloud_do(0, what, which()) != NULL; }

#define OBJ "Passwords/Personal.kdbx"
#define HERE P("Docs/Personal.kdbx")
static void state_out(void) { Doc a = { .has = "?" }, b = { .has = "?" }; doc_read(HERE, &a); doc_read(A(OBJ), &b); const char *l = list_now(), *c = strstr(l, "\"cloud\""); printf("  here %c %s/%u there %c %s/%u sent %d last %s %s\n", a.vault ? a.vault : '?', a.has, a.rev, b.vault ? b.vault : '?', b.has, b.rev, F.sent, LV.last, c ? c : ""); }

/* an answer of before, that comes now */
static void lv_stale(void) { char j[200], h[65]; uint8_t x[32]; sha256("before", 6, x); hex_encode(x, 32, h); snprintf(j, sizeof j, "{\"op\":\"cloud-done\",\"result\":\"joined\",\"sum\":\"%s\"}", h); ask(j); usleep(100000); LV.say = "locked"; }
static char planted[PATH_MAX + 300];
/* somebody who can write in the vault's own folder, and is quick */
static void plant_out(const char *src, const char *dst) { (void)dst; snprintf(planted, sizeof planted, "%s", src); }

static int sv[2];                                            /* the channel of its lord-vault: vplace.c's end, and the other */
static void begin(void) {
    char j[2000];
    const char *e = NULL;
    mkdir(P("Docs"), 0700);
    mkdir(P(".local"), 0700); mkdir(P(".local/share"), 0700); mkdir(P(".local/share/lordos"), 0700); mkdir(P(".local/share/lordos/vault"), 0700); mkdir(P(".local/share/lordos/vault/v-" VID), 0700);
    char w[26] = "LORDWAY2";
    w[9] = 1;
    put(P(".local/share/lordos/vault/v-" VID "/ways"), w, 26);
    ok(!vplace_init(home, "p", note), "the vault's place");
    socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv);
    vplace_serve(sv[0]);
    unsigned to = vplace_candidate(HERE, 0, &e, j, sizeof j);
    snprintf(LV.has, 80, "ab");
    char b[300], u[200];
    Doc d = { .vault = 'V', .has = "ab", .rev = nth++ };
    int n = doc_text(&d, b, sizeof b);
    ok(to && lv_with("new", to, b, (size_t)n), "a vault made");
    snprintf(u, sizeof u, "{\"op\":\"use\",\"to\":%u,\"kind\":\"kdbx\",\"before\":\"leave\",\"vault\":\"" VID "\"}", to);
    ok(ask(u) && lv_open(), "and opened");
}

static void test_all(void) {
    struct stat st;
    ok(!strstr(list_now(), "\"cloud\""), "off until the person chooses");
    ok(vcloud_do(0, "now", NULL) && vcloud_off(0), "nothing to do on one that is off");
    static const char *const bad[] = { "", "x", "a.txt", ".kdbx", "a/.kdbx", "../a.kdbx", "/a.kdbx", "a//b.kdbx", "a/../b.kdbx", "a\nb.kdbx", NULL };
    for (int i = 0; bad[i]; i++) { const char *e = vcloud_on(0, "c0000000a", bad[i]); ok(e && !strcmp(e, "name"), bad[i]); }
    ok(!strcmp(vcloud_on(0, "c0000000b", OBJ), "removed") && !strcmp(vcloud_on(0, "../x", OBJ), "removed") && !strcmp(vcloud_on(9, "c0000000a", OBJ), "none"), "an account, and a vault, that there are");
    char *ac = vcloud_accounts();
    ok(ac && strstr(ac, "\"id\":\"c0000000a\"") && strstr(ac, "me@example.org") && !strstr(ac, "SECRET") && !strstr(ac, adir), "the accounts: name, provider and address; no token, no path");
    free(ac);

    ok(!vcloud_on(0, "c0000000a", OBJ) && rest() && is("ok"), "on");
    ok(same(HERE, A(OBJ)) && F.sent == 1, "it was sent, once, as it is here");
    ok(!stat(P(".local/share/lordos/vault-cloud/" VID "/state"), &st) && (st.st_mode & 077) == 0 && files_in(P(".local/share/lordos/vault-cloud/" VID)) == 1, "nothing stays on the way");
    ok(fsops_protected(P(".local/share/lordos/vault-cloud/" VID "/state")) && !fsops_readable(P(".local/share/lordos/vault-cloud/" VID "/out.kdbx")), "and nobody's to read or write there");
    int s = F.sent, b = F.brought;
    nudge(); ok(rest() && F.sent == s && F.brought <= b + 1, "nothing new: nothing goes");

    ok(lv_add("c") && rest() && has(A(OBJ), "abc") && same(HERE, A(OBJ)), "a change here goes");
    lv_add("d"); lv_add("e"); lv_add("f");
    ok(rest() && F.sent <= s + 2 && has(A(OBJ), "abcdef"), "several saves together are one upload");

    doc_put(A(OBJ), 'V', "abcdefg", 0);                      /* the phone */
    nudge(); s = F.sent;
    ok(rest() && has(HERE, "abcdefg") && same(HERE, A(OBJ)) && F.sent == s, "what a phone added comes, as it is, and nothing goes back");
    doc_put(A(OBJ), 'V', "abcdefgh", 0);
    lv_add("i"); nudge();
    ok(rest() && has(HERE, "abcdefghi") && same(HERE, A(OBJ)), "both changed: both, in both");
    doc_put(A(OBJ), 'V', "abcdefghi", 1);
    nudge(); s = F.sent;
    ok(rest() && F.sent == s + 1 && same(HERE, A(OBJ)), "the same, easier to guess: ours goes over it");
    doc_put(A(OBJ), 'V', "abcdefghi", 1);
    nudge();
    ok(rest() && is("need") && why("again") && F.sent == s + 1, "it came back: the person is told, and it isn't for ever");
    ok(!say("send") && rest() && is("ok") && same(HERE, A(OBJ)), "and says so");

    LV.open = 0;
    doc_put(A(OBJ), 'V', "abcdefghij", 0);
    nudge(); s = F.sent;
    ok(rest() && is("open") && why("theirs") && has(HERE, "abcdefghi") && F.sent == s, "locked: it waits, and nothing is sent over it");
    ok(lv_open() && rest() && is("ok") && has(HERE, "abcdefghij"), "opened: joined");

    F.offline = 1; lv_add("k"); nudge();
    ok(rest() && is("wait") && why("network") && has(HERE, "abcdefghijk") && has(A(OBJ), "abcdefghij"), "no network: saved here, and it waits");
    F.offline = 0; nudge();
    ok(rest() && is("ok") && has(A(OBJ), "abcdefghijk"), "it is back: it goes");
    F.full = 1; lv_add("l"); nudge();
    ok(rest() && is("wait") && why("full"), "a full account");
    F.full = 0; F.refuse = 1; nudge();
    ok(rest() && is("wait") && why("signin"), "signed out");
    F.refuse = 0; nudge();
    ok(rest() && is("ok") && same(HERE, A(OBJ)), "solved");
    F.cut = 1; lv_add("m"); nudge();
    ok(rest() && !is("ok") && !same(HERE, A(OBJ)), "an upload cut in half isn't taken for sent");
    LV.say = "damaged"; nudge();
    ok(rest() && is("need") && why("damaged") && has(HERE, "abcdefghijklm"), "the half isn't joined");
    LV.say = NULL;
    ok(!say("send") && rest() && is("ok") && same(HERE, A(OBJ)), "and ours goes over it when the person says");

    unlink(A(OBJ)); nudge(); s = F.sent;
    ok(rest() && is("need") && why("gone") && F.sent == s && has(HERE, "abcdefghijklm"), "deleted there: the one here stays, and it isn't sent again by itself");
    lv_add("n"); nudge();
    ok(rest() && why("gone") && F.sent == s, "nor after a change");
    ok(!vcloud_do(0, "again", NULL) && rest() && is("ok") && same(HERE, A(OBJ)), "until the person says it");
    F.forget_dir = 1; unlink(A(OBJ)); nudge();
    ok(rest() && !is("ok") && F.sent == s + 1, "a folder that doesn't answer isn't an empty one");
    F.forget_dir = 0;
    nudge(); rest(); vcloud_do(0, "again", NULL);
    ok(rest() && is("ok"), "sent again");

    doc_put(A(OBJ), 'X', "zzz", 0); nudge(); s = F.sent;
    ok(rest() && is("need") && why("other") && F.sent == s && has(HERE, "abcdefghijklmn"), "another vault with that name: not joined, not replaced");
    lv_add("o"); nudge();
    ok(rest() && why("other") && F.sent == s, "nor when this one changes");
    doc_put(A(OBJ), 'V', "ab!", 2); nudge();
    ok(rest() && is("need") && why("older"), "an old version that somebody put back is told");
    ok(!say("use") && rest() && has(HERE, "abcdefghijklmno!"), "use that one: its vault's to do");
    /* what the person said was about the one they were told of */
    doc_put(A(OBJ), 'X', "zzz", 0); nudge(); rest();
    char w0[65];
    snprintf(w0, sizeof w0, "%s", which());
    doc_put(A(OBJ), 'V', "abQ!", 2); s = F.sent;
    vcloud_do(0, "send", w0);
    ok(rest() && F.sent == s && has(A(OBJ), "abQ!") && is("need") && why("older"), "another one came after the yes: nothing goes over it");
    ok(vcloud_do(0, "send", w0) && vcloud_do(0, "use", w0) && vcloud_do(0, "use", NULL), "nor is a yes of before taken");
    snprintf(w0, sizeof w0, "%s", which());
    doc_put(A(OBJ), 'V', "abR!", 2);
    vcloud_do(0, "use", w0);
    ok(rest() && is("need") && why("older") && !strchr(LV.has, 'Q') && !strchr(LV.has, 'R'), "nor an older one that nobody was asked about used");
    ok(!say("use") && rest() && is("ok") && strchr(LV.has, 'R'), "and this one is");
    /* the other password: said later, without being asked, and of the file that it opened */
    LV.say = "key"; doc_put(A(OBJ), 'V', "ab5", 0); nudge();
    ok(rest() && is("need") && why("key"), "it has another password there");
    char k0[65];
    snprintf(k0, sizeof k0, "%s", which());
    doc_put(A(OBJ), 'V', "ab56", 0); nudge();                 /* and before the person gives it, somebody saves there again */
    ok(rest() && why("key") && strcmp(k0, which()), "another one came");
    snprintf(lv_sum, sizeof lv_sum, "%s", k0);
    lv_done("joined"); nudge();
    ok(rest() && is("need") && why("key") && !strchr(LV.has, '6'), "the answer about the one before doesn't make this one joined");
    snprintf(lv_sum, sizeof lv_sum, "%s", which());
    lv_done("joined"); nudge();                              /* what a vault that lies would say of itself: it only loses its own */
    ok(rest() && !why("key"), "and the one about this one does");
    LV.say = NULL; doc_put(A(OBJ), 'V', "ab56", 0); nudge();
    ok(rest() && is("ok") && strchr(LV.has, '6'), "with its password known, it is joined");
    /* lord-vault's answer is about the file it was given */
    LV.slow = lv_stale; doc_put(A(OBJ), 'V', "ab8", 0); nudge();
    ok(rest() && !is("ok") && !strchr(LV.has, '8'), "an answer about another file is nobody's: what came still waits");
    LV.say = NULL; lv_open();
    ok(rest() && is("ok") && strchr(LV.has, '8') && same(HERE, A(OBJ)), "and is joined when the vault says so of that one");
    /* its lord-vault is killed while it joins: with another one there already, and with none */
    for (int again = 1; again >= 0; again--) {
        int old = sv[1], i = 0;
        LV.say = "";
        doc_put(A(OBJ), 'V', again ? "ab7" : "ab9", 0);
        nudge();
        while (i++ < 400 && !(is("join") && !LV.jobs)) usleep(5000);
        usleep(50000);
        ok(is("join"), "it is being joined");
        if (again && !socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv)) vplace_serve(sv[0]);
        usleep(50000);
        close(old);
        for (i = 0; i < 400 && is("join"); i++) usleep(5000);
        ok(again ? is("wait") && why("later") : is("open") && why("theirs"), again ? "another one is there: soon" : "none: when it is opened");
        LV.say = NULL;
        if (!again && !socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv)) vplace_serve(sv[0]);
        ok(lv_open() && rest() && is("ok") && strchr(LV.has, again ? '7' : '9') && same(HERE, A(OBJ)), "and it is joined");
    }
    mkdir(A("d.kdbx"), 0700);
    vcloud_off(0);
    ok(!vcloud_on(0, "c0000000a", "d.kdbx") && rest() && is("wait") && files_in(A("d.kdbx")) == 0, "a folder with that name isn't a vault");
    rmdir(A("d.kdbx"));

    /* the first time, with one there already */
    vcloud_off(0);
    ok(!strstr(list_now(), "\"cloud\"") && access(P(".local/share/lordos/vault-cloud/" VID), F_OK) && !access(A(OBJ), F_OK), "off: what is in the account stays, and nothing of it here");
    doc_put(A("Otra/Casa.kdbx"), 'X', "zz", 0); mkdir(A("Otra"), 0700); doc_put(A("Otra/Casa.kdbx"), 'X', "zz", 0);
    s = F.sent;
    ok(!vcloud_on(0, "c0000000a", "Otra/Casa.kdbx") && rest() && is("need") && why("other") && F.sent == s, "another's file is never replaced");
    vcloud_off(0);
    doc_put(A("Otra/Mia.kdbx"), 'V', "pq", 0);
    ok(!vcloud_on(0, "c0000000a", "Otra/Mia.kdbx") && rest() && is("ok") && strchr(LV.has, 'q') && same(HERE, A("Otra/Mia.kdbx")), "the same vault from another computer is joined");
    vcloud_off(0);

    /* an account without hashes, whose dates are of one second */
    F.nohash = 1;
    ok(!vcloud_on(0, "c0000000a", OBJ) && rest() && is("ok"), "no hashes");
    for (int i = 0; i < 6; i++) {
        char l[2] = { (char)('A' + i), 0 }, m[2] = { (char)('0' + i), 0 }, all[80];
        lv_add(l); rest();
        Doc d;
        doc_read(A(OBJ), &d);
        both(all, d.has, m);
        doc_put(A(OBJ), 'V', all, 0);                        /* in the same second as ours */
        nudge(); rest();
        ok(has(HERE, all) || !doc_read(HERE, &d), "read");
    }
    nudge();
    ok(rest() && is("ok") && has_all("abcdefghijklmno!pqABCDEF012345") && same(HERE, A(OBJ)), "changes of the same second aren't lost");
    F.nohash = 0;


    /* a copy that a service left beside it */
    doc_put(A("Passwords/Personal (conflicted copy).kdbx"), 'V', "ab7", 0);
    doc_put(A("Passwords/Another.kdbx"), 'V', "zz", 0);
    nudge(); rest();
    ok(strstr(list_now(), "Personal (conflicted copy).kdbx") && !strstr(now_j, "Another"), "a copy beside it is told; nothing else of the folder is");
    ok(vcloud_do(0, "join", "Another.kdbx") && vcloud_do(0, "join", "../x") && !vcloud_do(0, "join", "Personal (conflicted copy).kdbx"), "only one that was told can be joined");
    ok(rest() && has_all("abcdefghijklmno!pqABCDEF0123457") && same(HERE, A(OBJ)) && has(A("Passwords/Personal (conflicted copy).kdbx"), "ab7"), "joined, and the copy stays");

    /* the folder of the way isn't the vault's: a link put where lord-vault can write changes nothing */
    put(P("secret.txt"), "not a vault, and nobody else's business", 39);
    mkdir(P(".local/share/lordos/vault/cloud"), 0700);
    if (symlink(P("secret.txt"), P(".local/share/lordos/vault/cloud/out.kdbx"))) { /* */ }
    F.before_copy = plant_out; lv_add("r"); rest();
    ok(planted[0] && strstr(planted, "/vault-cloud/" VID "/") && !strstr(planted, "/lordos/vault/"), "what goes is read from lord-server's own folder");
    /* and in its own folder a link is never followed, nor a file with two names taken */
    char dir[PATH_MAX + 64], why_[16];
    snprintf(dir, sizeof dir, "%s", P(".local/share/lordos/vault-cloud/" VID));
    char ln[PATH_MAX + 100];
    snprintf(ln, sizeof ln, "%s/out.kdbx", dir);
    if (symlink(P("secret.txt"), ln)) { /* */ }
    s = F.sent;
    ok(co_send("c0000000a", VID, "Passwords/leak.kdbx", why_) && F.sent == s && access(A("Passwords/leak.kdbx"), F_OK), "a link isn't sent");
    unlink(ln);
    ok(!link(P("secret.txt"), ln) && co_send("c0000000a", VID, "Passwords/leak.kdbx", why_) && F.sent == s, "nor a file that has another name");
    unlink(ln);
    snprintf(ln, sizeof ln, "%s/in.kdbx.part", dir);
    if (symlink(P("secret.txt"), ln)) { /* */ }
    ok(!co_bring("c0000000a", OBJ, VID, CO_IN, 1 << 20, why_) && !stat(P("secret.txt"), &st) && st.st_size == 39, "what comes isn't written through one");
    co_drop(VID, -1);
    int fd = open(P("secret.txt"), O_RDONLY); uint8_t m[32];
    ok(co_put(VID, fd, 10, m) && !co_put(VID, fd, 100, m), "nor more than what may be");
    close(fd);
    ok(!link(P("secret.txt"), P("two.txt")) && (fd = open(P("two.txt"), O_RDONLY)) >= 0 && co_put(VID, fd, 100, m), "a file with two names isn't a vault's");
    close(fd);
    co_drop(VID, -1);
    chmod(dir, 0755);
    ok(co_open(VID, CO_IN, 100, m) < 0 && co_bring("c0000000a", OBJ, VID, CO_IN, 1 << 20, why_), "nor a folder that others can look at");
    chmod(dir, 0700);
    ok(co_bring("c0000000a", OBJ, VID, CO_OUT, 1 << 20, why_) && co_bring("c0000000a", OBJ, "../x", CO_IN, 1 << 20, why_) && co_bring("c0000000a", "../../x", VID, CO_IN, 1 << 20, why_), "nor any other place");

    /* many cuts: each of the service's failures, at random, while both sides change */
    srand(7);
    for (int i = 0; i < 150; i++) {
        int k = rand() % 9;
        F.offline = k == 0; F.cut = k == 1; F.full = k == 2; F.nohash = rand() % 2;
        if (k == 3) LV.open = 0;
        if (k == 4) lv_open();
        Doc d;
        char l[2] = { (char)("stuvwxyzGHIJKLM"[rand() % 15]), 0 }, all[80];
        if (rand() % 2 && LV.open) lv_add(l);
        else if (!doc_read(A(OBJ), &d)) { both(all, d.has, l); doc_put(A(OBJ), 'V', all, rand() % 3 == 0); }
        if (rand() % 3) { nudge(); usleep(20000); }
        if (is("need") && !why("gone")) say("send");
    }
    F.offline = F.cut = F.full = F.nohash = 0;
    lv_open();
    for (int i = 0; i < 8; i++) { nudge(); rest(); if (is("need")) say(why("gone") ? "again" : "send"); rest(); }
    ok(is("ok") && same(HERE, A(OBJ)), "it ends in step");
    { Doc d; char x[80]; ok(!doc_read(HERE, &d) && !both(x, d.has, "abcdefghijklmno!pqABCDEF0123457r"), "and nothing of before is lost"); }
    ok(!F.blind, "nothing was asked of rclone but to look, to list and to copy");

}
static char came[8000];
static _Atomic int came_n;
static void on_came(void *u, const char *j) { (void)u; snprintf(came, sizeof came, "%s", j); came_n++; }
static void wait_came(int n) { for (int i = 0; i < 2000 && came_n < n; i++) usleep(5000); }
static void test_fetch(void) {
    doc_put(A("Passwords/Work.kdbx"), 'V', "ab", 0);
    vcloud_fetch("c0000000a", "Passwords/Work.kdbx", "Passwords", on_came, NULL); wait_came(1);
    ok(strstr(came, "\"token\":") && same(P("Passwords/Work.kdbx"), A("Passwords/Work.kdbx")), "brought, and it is one to open");
    doc_put(A("Passwords/Work.kdbx"), 'V', "abc", 0);
    vcloud_fetch("c0000000a", "Passwords/Work.kdbx", "Passwords", on_came, NULL); wait_came(2);
    ok(strstr(came, "\"exists\"") && has(P("Passwords/Work.kdbx"), "ab"), "never over one that is there");
    vcloud_fetch("c0000000a", "Passwords/Nope.kdbx", "Passwords", on_came, NULL); wait_came(3);
    ok(strstr(came, "\"gone\"") && access(P("Passwords/Nope.kdbx"), F_OK), "one that isn't there");
    vcloud_fetch("c0000000a", "Passwords/Work.kdbx", "../x", on_came, NULL); wait_came(4);
    ok(strstr(came, "\"name\""), "nor to another place");
    ok(files_in(P(".local/share/lordos/vault-cloud/new")) == 0, "nothing stays on the way");
}

static int listen_on(const char *p) { struct sockaddr_un a = { .sun_family = AF_UNIX }; int l = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0); snprintf(a.sun_path, sizeof a.sun_path, "%s", p); return bind(l, (struct sockaddr *)&a, sizeof a) || listen(l, 16) ? -1 : l; }

int main(int argc, char **argv) {
    static const CloudKind kind = { .kind = "drive", .type = "drive", .label = "Google Drive", .group = "oauth" };
    char sock[] = "/tmp/vcloud-e2e-XXXXXX", sp[64];
    setvbuf(stdout, NULL, _IOLBF, 0);
    signal(SIGPIPE, SIG_IGN);
    const char *h = test_home("vcloud-e2e");
    if (!h || !mkdtemp(sock) || !realpath(h, home)) return 1;
    char hh[PATH_MAX];
    snprintf(hh, sizeof hh, "%.4000s", home);
    snprintf(adir, sizeof adir, "%.4000s/account", hh);
    mkdir(adir, 0700);
    snprintf(home, sizeof home, "%.4000s/home", hh);
    mkdir(home, 0700);
    fsops_init(home, "p");
    snprintf(sp, sizeof sp, "%s/rc", sock);
    snprintf(cl_rc.sock, sizeof cl_rc.sock, "%s", sp);
    snprintf(cl_rc.auth, sizeof cl_rc.auth, "eDp5");
    pid_t rp = 0;
    if (argc > 2 && !strcmp(argv[1], "--rclone")) {          /* a real one: the account is a folder */
        real_rclone = 1;
        if (!(rp = fork())) {
            setenv("RCLONE_CONFIG_C0000000A_TYPE", "alias", 1); setenv("RCLONE_CONFIG_C0000000A_REMOTE", adir, 1);
            setenv("RCLONE_CONFIG", "/dev/null", 1); setenv("HOME", home, 1);
            char ad[80]; snprintf(ad, sizeof ad, "unix://%s", sp);
            execl(argv[2], "rclone", "rcd", "--rc-addr", ad, "--rc-user", "x", "--rc-pass", "y", "--log-level", "NOTICE", (char *)NULL);
            _exit(127);
        }
        for (int i = 0; i < 400 && access(sp, F_OK); i++) usleep(25000);
        usleep(200000);
    } else {
        static int l;
        pthread_t t;
        l = listen_on(sp);
        pthread_create(&t, NULL, service, &l);
    }
    cl_running = 1;
    Acc *a = &cl_acc[0];
    a->used = a->configured = a->mounted = 1;
    snprintf(a->id, sizeof a->id, "c0000000a");
    snprintf(a->name, sizeof a->name, "Personal Drive");
    a->k = &kind;
    snprintf(a->p.kv[0].key, 65, "user"); a->p.kv[0].val = strdup("me@example.org");
    snprintf(a->p.kv[1].key, 65, "token"); a->p.kv[1].val = strdup("SECRET");
    a->p.n = 2;
    vplace_test_fs = "ext4";                                 /* where the test runs may be memory */
    vcloud_test_pace = 25;
    begin();
    ok(!vcloud_init(home, NULL), "ready");
    /* a record that says another place than one a person can choose is no record */
    static const char *const odd[] = { "Passwords/Personal.kdbx", "../Personal.kdbx", "a/../../x.kdbx", "/etc/x.kdbx", "a//b.kdbx", "Passwords/notes.txt", ".kdbx", "a/.kdbx", "./x.kdbx", "Passwords/", NULL };
    mkdir(P(".local/share/lordos/vault-cloud"), 0700);
    mkdir(P(".local/share/lordos/vault-cloud/aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"), 0700);
    for (int i = 0; odd[i]; i++) {
        FILE *f = fopen(P(".local/share/lordos/vault-cloud/aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa/state"), "w");
        if (f) { fprintf(f, "lordos-vault-cloud 1\naccount c0000000a\nobject %s\nend\n", odd[i]); fclose(f); }
        ok(!vcloud_test_state("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa") == !i, odd[i]);
    }
    if (real_rclone) {
        ok(!vcloud_on(0, "c0000000a", OBJ) && rest() && is("ok") && same(HERE, A(OBJ)), "rclone: sent");
        ok(lv_add("c") && rest() && same(HERE, A(OBJ)), "rclone: a change");
        doc_put(A(OBJ), 'V', "abcd", 0); nudge();
        ok(rest() && has(HERE, "abcd") && same(HERE, A(OBJ)), "rclone: a phone's change");
        unlink(A(OBJ)); nudge();
        ok(rest() && is("need") && why("gone"), "rclone: gone");
        ok(!vcloud_do(0, "again", NULL) && rest() && same(HERE, A(OBJ)), "rclone: again");
        rename(A("Passwords"), A("Else")); nudge();
        ok(rest() && is("need") && why("gone"), "rclone: its folder gone");
        doc_put(A("Else/Personal (1).kdbx"), 'V', "abcd9", 0); rename(A("Else"), A("Passwords")); nudge();
        ok(rest() && is("ok") && strstr(list_now(), "Personal (1).kdbx"), "rclone: back, and a copy beside it");
        a->disabled = 1; nudge(); ok(rest() && is("wait") && why("off"), "an account switched off");
        a->disabled = 0; nudge(); ok(rest() && is("ok"), "and on");
        test_fetch();
        kill(rp, SIGTERM); waitpid(rp, NULL, 0);
        lv_add("e"); nudge(); ok(rest() && is("wait") && why("network"), "rclone: not running");
    } else {
        test_all();
        test_fetch();
        a->disabled = 1; nudge(); ok(rest() && is("wait") && why("off"), "an account switched off");
        a->disabled = 0; a->used = 0; nudge(); ok(rest() && is("wait") && why("removed"), "one removed in Settings");
        lv_add("s"); ok(has(HERE, LV.has), "the vault goes on as always");
    }
    char c[PATH_MAX + 40];
    snprintf(c, sizeof c, "rm -rf '%s' '%s'", hh, sock);
    if (system(c)) { /* */ }
    printf("vcloud-e2e: %d/%d\n", total - fails, total);
    return fails != 0;
}
