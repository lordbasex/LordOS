/* vplaces_test.c — several vaults, lord-server's side (src/vault/vplace.c with vlist.c; docs/PASSWORDS-VAULTS.md, 5, 7, 9): what
 * is on the disk with one and with several, adding, copies, removing, the way back from an earlier version, a kill at every
 * step of each, and each vault's own watch. Files that begin like a vault, in a temporary home. */
#include "test_home.h"
#include "vault/vplace.h"
#include "vault/vlist.h"
#include "vault/vwire.h"
#include "fsops.h"
#include "pkg/crypto.h"

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int fails, total;
static void check_(int ok, const char *what, int line) { total++; if (!ok) { fails++; printf("FAIL line %d: %s\n", line, what); } }
#define ok(c, w) check_(!!(c), w, __LINE__)
static char home[PATH_MAX], rep[20000];
static int out = -1;
#define VD ".local/share/lordos/vault"
#define A "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
#define B "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"
#define C "cccccccccccccccccccccccccccccccc"
#define ROOT(x) x x x x x x x x x x x x x x x x

static const char *P(const char *rel) { static char b[12][PATH_MAX + 200]; static int i; i = (i + 1) % 12; snprintf(b[i], sizeof b[i], "%s/%s", home, rel); return b[i]; }
static void put(const char *rel, const char *t, size_t n) { FILE *f = fopen(P(rel), "w"); if (f) { fwrite(t, 1, n, f); fclose(f); } else printf("  can't write %s\n", rel); }
static char *get(const char *rel) { static char b[4][30000]; static int i; i = (i + 1) % 4; FILE *f = fopen(P(rel), "r"); size_t n = f ? fread(b[i], 1, sizeof b[i] - 1, f) : 0; if (f) fclose(f); b[i][n] = 0; return b[i]; }
static int there(const char *rel) { struct stat st; return !lstat(P(rel), &st); }
static const char *body(const char *tag) { static char b[8][200]; static int i; i = (i + 1) % 8; snprintf(b[i], sizeof b[i], "\x03\xd9\xa2\x9a\x67\xfb\x4b\xb5%-180s", tag); return b[i]; }
static void vault(const char *rel, const char *tag) { put(rel, body(tag), strlen(body(tag))); }
static const char *ask(const char *json) { if (out >= 0) close(out); vplace_handle(json, strlen(json), rep, sizeof rep, &out); return rep; }
static int good(const char *r) { return !strncmp(r, "{\"ok\":true", 10); }
static int err(const char *r, const char *c) { char b[64]; snprintf(b, sizeof b, "{\"error\":\"%s\"", c); return !strncmp(r, b, strlen(b)); }
static unsigned cand(const char *rel) { const char *why; char j[9000]; unsigned t = vplace_candidate(P(rel), 1, &why, j, sizeof j); if (!t) printf("  %s: %s\n", rel, why); return t; }
static const char *who(const char *id, int in, const char *root) { char j[300]; snprintf(j, sizeof j, "{\"op\":\"who\",\"vault\":\"%s\",\"in\":%s,\"root\":\"%s\"}", id, in ? "true" : "false", root); return ask(j); }
static const char *use(unsigned to, const char *id) { char j[300]; snprintf(j, sizeof j, "{\"op\":\"check\",\"to\":%u}", to); if (!good(ask(j))) return rep; snprintf(j, sizeof j, "{\"op\":\"use\",\"to\":%u,\"kind\":\"kdbx\",\"before\":\"old\",\"vault\":\"%s\"}", to, id); return ask(j); }
static void wipe(void) { char c[PATH_MAX + 64]; snprintf(c, sizeof c, "find '%s' -mindepth 1 -delete 2>/dev/null", home); if (system(c)) { /* */ } }
static void note(const char *j) { (void)j; }
static void again(void) { fsops_init(home, "tester"); vplace_test_again(); ok(!vplace_init(home, "tester", note), "starts"); }
static void place(const char *rel, const char *id) { char b[PATH_MAX + 200]; int n = snprintf(b, sizeof b, "lordos-vault-place 1\nkind kdbx\npath %s\nvault %s\n", P(rel), id); put(VD "/place", b, (size_t)n); }

/* the vault of somebody who has one, Docs/P.kdbx */
static void one(void) {
    wipe();
    static const char *const d[] = { ".local", ".local/share", ".local/share/lordos", VD, "Docs", "Work", NULL };
    for (int i = 0; d[i]; i++) mkdir(P(d[i]), 0700);
    vplace_step = NULL;
    vault("Docs/P.kdbx", "personal"); vault("Work/T.kdbx", "work"); vault("Work/U.kdbx", "third");
    place("Docs/P.kdbx", A);
    mkdir(P(VD "/v-" A), 0700);
    put(VD "/v-" A "/name", "P.kdbx", 6);
    again();
}
static int add(const char *rel, const char *id) {
    int n = vplace_new("Trabajo", "#0a84ff", "briefcase");
    if (n < 0) return n;
    vplace_test_as((unsigned)n);
    int r = good(who(id, 1, "00112233445566778899aabbccddeeff")) && good(use(cand(rel), id));
    vplace_test_as(0);
    return r ? n : -1;
}
static char *listing(void) { static char *j; free(j); j = vplace_list_json(NULL); return j ? j : (char *)""; }

static void test_add(void) {
    one();
    char was[3000];
    snprintf(was, sizeof was, "%s", get(VD "/place"));
    ok(vplace_count() == 1 && !there(VD "/vaults") && !there(VD "/others"), "with one vault nothing is written");
    ok(good(ask("{\"op\":\"good\",\"vault\":\"" A "\"}")) && !there(VD "/vaults") && !strcmp(was, get(VD "/place")), "nor when it is opened");
    int n = vplace_new("Trabajo", "#0a84ff", "briefcase");
    ok(n == 1 && vplace_count() == 1 && !there(VD "/vaults") && vplace_is_fresh(1), "one being added isn't in the list yet");
    vplace_test_as(1);
    ok(strstr(ask("{\"op\":\"where\"}"), "\"state\":\"none\"") && err(ask("{\"op\":\"read\"}"), "none"), "and it has no file");
    ok(good(who(B, 1, "00112233445566778899aabbccddeeff")) && good(use(cand("Work/T.kdbx"), B)), "opened: it is one of them");
    vplace_test_as(0);
    ok(vplace_count() == 2 && there(VD "/vaults") && !vplace_is_fresh(1), "two");
    ok(!strcmp(was, get(VD "/place")) && !strcmp(get("Docs/P.kdbx"), body("personal")) && !strcmp(get("Work/T.kdbx"), body("work")), "neither file, nor place, changed by a byte");
    ok(there(VD "/others/1/v-" B) && !there(VD "/v-" B), "each has its folder");
    ok(strstr(listing(), "\"title\":\"Trabajo\"") && strstr(listing(), "\"title\":\"P\"") && strstr(listing(), "\"file\":\"T.kdbx\",\"folder\":\"~/Work\""), "listed");
    for (int i = 0; i < 100 && !strstr(listing(), "\"state\":\"ok\""); i++) usleep(20000);
    ok(strstr(listing(), "\"state\":\"ok\"") != NULL, "and its place is looked at, by another thread");
    /* the files are closed to everybody else: in this process, and in one that reads the list by itself */
    ok(fsops_vault(P("Work/T.kdbx")) && !fsops_readable(P("Work/T.kdbx")) && fsops_vault(P("Docs/P.kdbx")) && !fsops_vault(P("Work/U.kdbx")), "protected");
    fsops_protect_file(FSOPS_PF_VAULT_MORE, "");
    fsops_init(home, "tester");
    ok(fsops_vault(P("Work/T.kdbx")), "and for the processes that aren't lord-server");
    /* the same file, by any name */
    ok(!link(P("Work/T.kdbx"), P("Work/same.kdbx")) && vplace_same(cand("Work/same.kdbx")) == 1 && vplace_same(cand("Work/T.kdbx")) == 1 && vplace_same(cand("Docs/P.kdbx")) == 0 && vplace_same(cand("Work/U.kdbx")) == -1, "the same file opens the one there is");
    unlink(P("Work/same.kdbx"));
    /* a copy: the identity says so before anything is kept of it */
    vault("Work/copy.kdbx", "personal, a copy");
    n = vplace_new("Otra", "#30d158", "home");
    vplace_test_as((unsigned)n);
    ok(err(who(A, 1, "00112233445566778899aabbccddeeff"), "copy") && vplace_copy_of((unsigned)n) == 0, "a copy of the principal");
    ok(err(who(B, 1, "00112233445566778899aabbccddeeff"), "copy") && vplace_copy_of((unsigned)n) == 1, "a copy of the other");
    ok(err(use(cand("Work/copy.kdbx"), A), "copy") && vplace_count() == 2, "nor is it used");
    /* one of the two without an identity in its file: the root group says it */
    put(VD "/v-" A "/ways", "LORDWAY2\0\0" "RRRRRRRRRRRRRRRR", 26);
    ok(err(who(C, 1, ROOT("52")), "copy") && vplace_copy_of((unsigned)n) == 0, "the same root group, and one says nothing of who it is");
    put(VD "/v-" A "/ways", "LORDWAY2\0\1" "RRRRRRRRRRRRRRRR", 26);
    ok(good(who(C, 1, ROOT("52"))), "both say who they are, and it isn't the same");
    ok(err(who(C, 0, ROOT("52")), "copy"), "the new one says nothing");
    vplace_test_as(0);
    ok(!vplace_remove((unsigned)n, 0) && vplace_count() == 2 && !there(VD "/others/2"), "given up: nothing is left of it");
    /* the principal isn't changed for another one */
    ok(err(use(cand("Work/U.kdbx"), C), "other") && !strcmp(was, get(VD "/place")), "with several there is no Open Another");
    ok(err(use(cand("Work/T.kdbx"), B), "copy"), "nor for one of the list");
    ok(add("Work/U.kdbx", C) > 0, "a third");
    unsigned bad = (unsigned)vplace_new("x", "#0a84ff", "lock");
    vplace_test_as(bad);
    char j[200];
    snprintf(j, sizeof j, "{\"op\":\"use\",\"to\":%u,\"kind\":\"lvault\",\"before\":\"leave\",\"vault\":\"" ROOT("1a") "\"}", cand("Work/copy.kdbx"));
    ok(err(ask(j), "gone") || err(ask(j), "lvault-main"), "a .lvault can only be the principal");
    vplace_test_as(0);
    vplace_remove(bad, 0);
    again();
    ok(vplace_count() == 3 && fsops_vault(P("Work/U.kdbx")) && strstr(listing(), "\"title\":\"Trabajo\""), "remembered");
    ok(vplace_new("", "#0a84ff", "lock") == -1 && vplace_new("x", "red", "lock") == -1 && vplace_new("x", "#0a84ff", "../x") == -1, "names, colours and icons are looked at");
    int last = 0;
    for (int i = 0; i < 20; i++) { int r = vplace_new("x", "#0a84ff", "lock"); if (r < 0) { last = r; break; } last = r; }
    ok(last == VPLACE_FULL, "sixteen at most");
    again();
    ok(vplace_count() == 3, "those that were never opened are forgotten");
}

static void test_look(void) {
    one();
    add("Work/T.kdbx", B);
    ok(!vplace_set(1, "Oficina", "#30d158", "bank", 0) && !vplace_set(0, "Personal", "#ff9f0a", "person", 1), "other names");
    ok(vplace_set(1, "\x01", "#30d158", "bank", 0) == -1 && vplace_set(9, "x", "#30d158", "bank", 0) == -1, "not any");
    vplace_used(1); vplace_used(0);
    again();
    char *l = listing(), *p = strstr(l, "\"no\":0"), *q = strstr(l, "\"no\":1");
    ok(p && q && strstr(p, "\"title\":\"Personal\",\"color\":\"#ff9f0a\",\"icon\":\"person\",\"typed\":true") && strstr(q, "\"title\":\"Oficina\",\"color\":\"#30d158\",\"icon\":\"bank\",\"typed\":false"), "kept");
    p = p ? strstr(p, "\"used\":") : NULL; q = q ? strstr(q, "\"used\":") : NULL;
    ok(p && q && atoll(p + 7) > atoll(q + 7), "and which was used last");
}

static void test_remove(void) {
    one();
    add("Work/T.kdbx", B);
    ok(vplace_remove(0, 0) && !strcmp(vplace_remove(0, 0), "main") && !strcmp(vplace_remove(7, 0), "not-found"), "not the principal");
    put(VD "/others/1/v-" B "/pending.kdbx", "x", 1);
    ok(!strcmp(vplace_remove(1, 1), "waiting") && vplace_count() == 2, "not with changes that wait");
    unlink(P(VD "/others/1/v-" B "/pending.kdbx"));
    mkdir(P(VD "/others/1/v-" B "/kept"), 0700);
    put(VD "/others/1/v-" B "/kept/0000000000001-T.kdbx", "x", 1);
    ok(!vplace_remove(1, 0) && vplace_count() == 1 && !there(VD "/vaults") && !there(VD "/vaults.old") && !strcmp(get("Work/T.kdbx"), body("work")) && !fsops_vault(P("Work/T.kdbx")), "out: its file is as it was, and nobody's any more");
    ok(there(VD "/others/1/v-" B "/kept/0000000000001-T.kdbx"), "its versions stay");
    ok(add("Work/T.kdbx", B) == 2, "and its number isn't given to another");
    ok(!vplace_remove(2, 1) && !there(VD "/others/2"), "or go, when the person says so");
    again();
    ok(vplace_count() == 1, "one again");
    ok(add("Work/T.kdbx", B) == 2, "the folder of the first is still there");
}

/* what a version that knows nothing of this leaves: "place" says another file, with what was kept of it beside the principal's */
static void went_back(const char *rel, const char *id, const char *waits) {
    place(rel, id);
    char d[200];
    snprintf(d, sizeof d, VD "/v-%s", id); mkdir(P(d), 0700);
    snprintf(d, sizeof d, VD "/v-%s/kept", id); mkdir(P(d), 0700);
    snprintf(d, sizeof d, VD "/v-%s/pending.kdbx", id); put(d, waits, strlen(waits));
    snprintf(d, sizeof d, VD "/v-%s/kept/0000000000002-T.kdbx", id); put(d, "k", 1);
    snprintf(d, sizeof d, VD "/v-%s/forget", id); put(d, "0123456789abcdef", 16);
}
static void test_back(void) {
    char was[3000];
    one();
    add("Work/T.kdbx", B);
    snprintf(was, sizeof was, "%s", get(VD "/place"));
    went_back("Work/T.kdbx", B, "waiting there");
    put(VD "/others/1/v-" B "/pending.kdbx", "waiting here", 12);
    put(VD "/others/1/v-" B "/forget", "fedcba9876543210", 16);
    again();
    ok(!strcmp(was, get(VD "/place")) && vplace_count() == 2, "one of the list was opened as the vault: the principal is put back");
    ok(!there(VD "/v-" B) && !strcmp(get(VD "/others/1/v-" B "/pending.kdbx"), "waiting here") && !strcmp(get(VD "/others/1/v-" B "/pending-1.kdbx"), "waiting there"), "what waited in each is there");
    ok(there(VD "/others/1/v-" B "/kept/0000000000002-T.kdbx") && !strcmp(get(VD "/others/1/v-" B "/forget"), "fedcba98765432100123456789abcdef"), "and the copies, and both lists");
    /* one the list doesn't know */
    went_back("Work/U.kdbx", C, "third");
    again();
    ok(!strcmp(was, get(VD "/place")) && vplace_count() == 3 && strstr(listing(), "\"title\":\"U\"") && !there(VD "/v-" C) && !strcmp(get(VD "/others/2/v-" C "/pending.kdbx"), "third"), "another one is one of the list from now on");
    /* the principal moved by that version */
    rename(P("Docs/P.kdbx"), P("Docs/Moved.kdbx"));
    place("Docs/Moved.kdbx", A);
    again();
    ok(vplace_count() == 3 && strstr(get(VD "/vaults"), "/Docs/Moved.kdbx") && strstr(get(VD "/place"), "/Docs/Moved.kdbx"), "the principal, in another place, is still it");
    /* the principal's file isn't there: missing, and never the other instead */
    rename(P("Docs/Moved.kdbx"), P("Docs/away"));
    place("Work/T.kdbx", B);
    again();
    ok(strstr(ask("{\"op\":\"where\"}"), "\"state\":\"missing\"") && strstr(rep, "Moved.kdbx"), "missing is said");
    /* the same, opened before there was a list: its folder goes with it when it is added */
    one();
    went_back("Docs/P.kdbx", A, "of the principal");
    mkdir(P(VD "/v-" B), 0700);
    put(VD "/v-" B "/pending.kdbx", "from before", 11);
    int n = add("Work/T.kdbx", B);
    ok(n == 1 && !there(VD "/v-" B) && !strcmp(get(VD "/others/1/v-" B "/pending.kdbx"), "from before") && there(VD "/v-" A "/pending.kdbx"), "what was left waiting of it comes along");
}

static void test_bad(void) {
    one();
    add("Work/T.kdbx", B);
    add("Work/U.kdbx", C);
    put(VD "/vaults", "lordos-vaults 1\nnot this\n", 25);
    again();
    ok(vplace_count() == 2 && fsops_vault(P("Work/T.kdbx")), "a damaged list: the one before");
    put(VD "/vaults", "x", 1);
    put(VD "/vaults.old", "y", 1);
    again();
    ok(vplace_count() == 1 && strstr(ask("{\"op\":\"where\"}"), "P.kdbx") && !strcmp(get(VD "/vaults.bad"), "x"), "neither: the principal opens as always");
    ok(!strcmp(get("Work/T.kdbx"), body("work")) && add("Work/T.kdbx", B) > 0, "and the others are added again");
}

/* a kill at every step: whatever was being done, the next start finds the principal as it was, every file as it was, and what
 * waited once and only once */
static int left;
static void step(const char *w) { (void)w; if (!--left) _exit(9); }
static void test_kills(void) {
    static const char *const names[] = { "add", "add, with what was left of it", "remove", "come back from an earlier version", "the same, into a folder with things" };
    for (int kind = 0; kind < 5; kind++) {
        int steps = 0, bad = 0;
        for (int k = 1; k < 200; k++) {
            one();
            if (kind == 1) { mkdir(P(VD "/v-" B), 0700); put(VD "/v-" B "/pending.kdbx", "waits", 5); }
            if (kind >= 2) add("Work/T.kdbx", B);
            if (kind >= 3) went_back("Work/T.kdbx", B, "waits");
            if (kind == 4) put(VD "/others/1/v-" B "/pending.kdbx", "waits too", 9);
            if (kind == 3) { char c[2 * PATH_MAX]; snprintf(c, sizeof c, "rm -r '%s'", P(VD "/others/1/v-" B)); if (system(c)) { /* */ } }
            fflush(stdout);
            pid_t p = fork();
            if (!p) {
                left = k;
                vplace_step = step;
                if (kind < 2) add("Work/T.kdbx", B);
                else if (kind == 2) vplace_remove(1, 1);
                else { vplace_test_again(); vplace_init(home, "tester", note); }
                _exit(0);
            }
            int st = 0;
            waitpid(p, &st, 0);
            int killed = WIFEXITED(st) && WEXITSTATUS(st) == 9;
            if (killed) steps++;
            again();
            int c = vplace_count();
            int fine = strstr(get(VD "/place"), "/Docs/P.kdbx") && !strcmp(get("Docs/P.kdbx"), body("personal")) && !strcmp(get("Work/T.kdbx"), body("work")) && (c == 2 || (c == 1 && kind < 3));
            if (fine && c == 1) fine = add("Work/T.kdbx", B) > 0;         /* it can be added, still */
            if (kind == 1 || kind >= 3) {
                char q[2 * PATH_MAX + 80];
                int n = 0;
                snprintf(q, sizeof q, "find '%s' -name 'pending*' | wc -l", P(VD));
                FILE *f = popen(q, "r");
                if (f) { if (fscanf(f, "%d", &n) != 1) n = -1; pclose(f); }
                fine = fine && n == (kind == 4 ? 2 : 1) && !there(VD "/v-" B);
            }
            if (!fine) { bad++; printf("  %s: killed at step %d: %d vaults, %s\n", names[kind], k, c, get(VD "/place")); }
            if (!killed) break;
        }
        ok(steps > 0 && !bad, names[kind]);
        printf("  %s: killed at each of %d steps, %d bad\n", names[kind], steps, bad);
    }
    vplace_step = NULL;
}

static char noted[400];
static _Atomic unsigned noted_no;
static void note_of(unsigned no, const char *j) { snprintf(noted, sizeof noted, "%s", j); noted_no = no + 1; }
static void test_watch(void) {
    one();
    add("Work/T.kdbx", B);
    add("Work/U.kdbx", C);
    vplace_set_notify(note_of);
    int s[2][2], fd = -1;
    for (int i = 0; i < 2; i++) ok(!socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, s[i]) && !vplace_serve_of((unsigned)i + 1, s[i][0]), "served");
    for (int i = 0; i < 2; i++) {
        VMsg m;
        const char *q = "{\"op\":\"read\"}";
        ok(!vw_send(s[i][1], VW_REQ, 7, q, strlen(q), NULL, 0) && !vw_recv(s[i][1], &m, &vw_malloc), "each answers");
        fd = m.nfds ? m.fds[0] : -1;
        char b[200] = "";
        ok(fd >= 0 && pread(fd, b, 199, 0) > 0 && !strcmp(b, body(i ? "third" : "work")), "with its own file");
        if (fd >= 0) close(fd);
        vw_msg_free(&m, &vw_malloc);
    }
    usleep(150000);
    noted_no = 0;
    vault("Work/U.kdbx", "changed by another");
    for (int i = 0; i < 300 && !noted_no; i++) usleep(10000);
    ok(noted_no == 3 && strstr(noted, "place-changed"), "a change in one is told to that one");
    close(s[0][1]);
    usleep(300000);
    noted_no = 0;
    vault("Work/U.kdbx", "changed once more");
    for (int i = 0; i < 300 && !noted_no; i++) usleep(10000);
    ok(noted_no == 3, "and one that ends does nothing to the other");
    close(s[1][1]);
    usleep(300000);
}

int main(void) {
    const char *t = test_home("vplaces-test");
    if (!t || !realpath(t, home)) return 1;
    test_add();
    test_look();
    test_remove();
    test_back();
    test_bad();
    test_kills();
    test_watch();
    wipe();
    rmdir(home);
    printf("vplaces-test: %d/%d\n", total - fails, total);
    return fails ? 1 : 0;
}
