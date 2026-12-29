/* vplaces_test.c — several vaults, lord-server's side (src/vault/vplace.c with vlist.c; docs/PASSWORDS-VAULTS.md, 5, 7, 9): what
 * is on the disk with one and with several, adding, copies, removing, the way back from an earlier version, a kill at every
 * step of each, and each vault's own watch. Files that begin like a vault, in a temporary home. */
#include "test_home.h"
#include "vault/vplace.h"
#include "vault/vlist.h"
#include "vault/vwire.h"
#include "fsops.h"
#include "pkg/crypto.h"

#include <poll.h>
#include <sys/socket.h>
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
#define D "dddddddddddddddddddddddddddddddd"
#define ROOT(x) x x x x x x x x x x x x x x x x

static __attribute__((noinline)) const char *P(const char *rel) { static char b[12][PATH_MAX + 200]; static int i; i = (i + 1) % 12; snprintf(b[i], sizeof b[i], "%s/%s", home, rel); return b[i]; }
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

static const char *offered(const char *rel) { static char j[9000]; vplace_offer(rel[0] == '/' ? rel : P(rel), j, sizeof j); return j; }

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
/* one whose identity is in its file */
static const char *use_in(unsigned to, const char *id) { char j[300]; snprintf(j, sizeof j, "{\"op\":\"check\",\"to\":%u}", to); if (!good(ask(j))) return rep; snprintf(j, sizeof j, "{\"op\":\"use\",\"to\":%u,\"kind\":\"kdbx\",\"vault\":\"%s\",\"before\":\"leave\",\"in\":true}", to, id); return ask(j); }
static int err_(const char *r) { return !strncmp(r, "{\"error\"", 8); }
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
    ok(!strcmp(offered("Work/T.kdbx"), "{\"listed\":1}"), "and opened from outside, it is that one");
    ok(strstr(listing(), "\"title\":\"Trabajo\"") && strstr(listing(), "\"title\":\"P\"") && strstr(listing(), "\"file\":\"T.kdbx\",\"folder\":\"~/Work\""), "listed");
    for (int i = 0; i < 100 && !strstr(listing(), "\"state\":\"ok\""); i++) usleep(20000);
    ok(strstr(listing(), "\"state\":\"ok\"") != NULL, "and its place is looked at, by another thread");
    /* the files are closed to everybody else: in this process, and in one that reads the list by itself */
    ok(fsops_vault(P("Work/T.kdbx")) && !fsops_readable(P("Work/T.kdbx")) && fsops_vault(P("Docs/P.kdbx")) && !fsops_vault(P("Work/U.kdbx")), "protected");
    fsops_protect_vault(1, "");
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

#define KEPT_T "/v-" B "/kept/0000000000001-T.kdbx"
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
    ok(add("Work/U.kdbx", C) == 2 && there(VD "/others/1" KEPT_T), "and its number isn't given to another");
    ok(add("Work/T.kdbx", B) == 3 && there(VD "/others/3" KEPT_T) && !there(VD "/others/1"), "but it finds them if it is added again");
    ok(!vplace_remove(2, 1) && !vplace_remove(3, 1) && !there(VD "/others/2") && !there(VD "/others/3"), "or go, when the person says so");
    again();
    ok(vplace_count() == 1, "one again");
}

/* ---- a list that isn't the last one: nobody gets the folder of another, and nothing of another is removed ---- */
static void copies(unsigned no, const char *id, const char *what) {
    char d[200];
    snprintf(d, sizeof d, VD "/others/%u", no); mkdir(P(d), 0700);
    snprintf(d, sizeof d, VD "/others/%u/v-%s", no, id); mkdir(P(d), 0700);
    snprintf(d, sizeof d, VD "/others/%u/v-%s/kept", no, id); mkdir(P(d), 0700);
    snprintf(d, sizeof d, VD "/others/%u/v-%s/kept/0000000000001-T.kdbx", no, id); put(d, what, strlen(what));
}
static unsigned no_of(const char *id) {                          /* its number in the list on the disk; 0: it isn't in it */
    unsigned no = 0;
    for (char *s = get(VD "/vaults"), *e; (e = strchr(s, '\n')); s = e + 1) { *e = 0; if (!strncmp(s, "vault ", 6)) no = (unsigned)atoi(s + 6); if (!strncmp(s, "id ", 3) && !strcmp(s + 3, id)) return no; }
    return 0;
}
static int is_in(unsigned no, const char *id) { char d[200]; snprintf(d, sizeof d, VD "/others/%u/v-%s/kept/0000000000001-T.kdbx", no, id); return there(d); }
/* a third vault comes, by the way given, and goes with its versions: T's are where they were */
static void comes_and_goes(int back, const char *what) {
    char was[3000];
    snprintf(was, sizeof was, "%s", get(VD "/place"));
    unsigned n;
    if (back) { place("Work/U.kdbx", C); again(); ok(!strcmp(was, get(VD "/place")), "the principal is put back"); n = no_of(C); } else n = (unsigned)add("Work/U.kdbx", C);
    ok(n > 0 && !is_in(n, B), what);
    copies(n, C, "of the third");
    char d[64];
    snprintf(d, sizeof d, VD "/others/%u", n);
    ok(!vplace_remove(n, 1) && !there(d), "it goes with what is kept of it");
}
static void one_w(void) { one(); vault("Work/W.kdbx", "fourth"); }
static void test_folders(void) {
    static VList l;
    char old[6000];
    for (int back = 0; back < 2; back++) {
        /* the list was deleted */
        one_w(); add("Work/T.kdbx", B); copies(1, B, "of T");
        unlink(P(VD "/vaults")); unlink(P(VD "/vaults.old"));
        again();
        if (back) { put(VD "/vaults", "", 0); unlink(P(VD "/vaults")); }
        comes_and_goes(0, "the list deleted: another folder");
        ok(!strcmp(get(VD "/others/1" KEPT_T), "of T"), "and T's copies are all there");
        /* an old list put back, whose next number is the folder of one added after it */
        one_w(); add("Work/W.kdbx", ROOT("1d"));
        snprintf(old, sizeof old, "%s", get(VD "/vaults"));
        ok(add("Work/T.kdbx", B) == 2, "one that the old list hasn't"); copies(2, B, "of T");
        put(VD "/vaults", old, strlen(old));
        again();
        ok(vplace_count() == 2 && no_of(ROOT("1d")) == 1, "the old list");
        comes_and_goes(back, "the old list: not that folder");
        ok(!strcmp(get(VD "/others/2" KEPT_T), "of T"), "and T's copies are all there");
        /* the same, one that was taken off and left its versions */
        one_w(); add("Work/W.kdbx", ROOT("1d"));
        snprintf(old, sizeof old, "%s", get(VD "/vaults"));
        add("Work/T.kdbx", B); copies(2, B, "of T");
        ok(!vplace_remove(2, 0), "taken off, and its versions stay");
        put(VD "/vaults", old, strlen(old));
        again();
        comes_and_goes(back, "nor the one of who was taken off");
        ok(!strcmp(get(VD "/others/2" KEPT_T), "of T"), "and T's copies are all there");
        /* the list says a number that is another's folder now: T was 1, went with all its versions, and U is 1 */
        one_w(); add("Work/T.kdbx", B);
        snprintf(old, sizeof old, "%s", get(VD "/vaults"));
        ok(!vplace_remove(1, 1), "gone");
        again();
        ok(add("Work/W.kdbx", ROOT("1d")) == 1, "its number is free"); copies(1, ROOT("1d"), "of W");
        put(VD "/vaults", old, strlen(old));
        again();
        unsigned t = no_of(B);
        ok(vplace_count() == 2 && t > 1 && !is_in(t, ROOT("1d")), "the folder says whose it is, not the list");
        copies(t, B, "of T");
        ok(!vplace_remove(t, 1) && is_in(1, ROOT("1d")), "T goes with its versions, and W's stay");
        comes_and_goes(0, "and another isn't given it");
        ok(is_in(1, ROOT("1d")), "still");
        /* and T's things are in another folder: they are found */
        one_w(); add("Work/T.kdbx", B);
        snprintf(old, sizeof old, "%s", get(VD "/vaults"));
        vplace_remove(1, 1); again(); add("Work/W.kdbx", ROOT("1d")); copies(1, ROOT("1d"), "of W");
        copies(7, B, "of T"); put(VD "/others/7/v-" B "/pending.kdbx", "waits", 5);
        put(VD "/vaults", old, strlen(old));
        again();
        ok(no_of(B) == 7 && !strcmp(vplace_remove(7, 1), "waiting") && !strcmp(get(VD "/others/7/v-" B "/pending.kdbx"), "waits"), "with what waits to be saved");
        ok(add("Work/U.kdbx", C) == 8, "the next number is after it");
        /* a home put back whole from a copy: its list and its folders are of the same day, and the files' are not */
        one_w(); add("Work/T.kdbx", B); copies(1, B, "of T");
        { char c[3 * PATH_MAX]; snprintf(c, sizeof c, "cp -a '%s' '%s'", P(VD), P("copy")); ok(!system(c), "a copy of the home"); }
        vplace_remove(1, 1); again(); add("Work/W.kdbx", ROOT("1d")); copies(1, ROOT("1d"), "of W");
        { char c[3 * PATH_MAX]; snprintf(c, sizeof c, "rm -r '%s' && mv '%s' '%s'", P(VD), P("copy"), P(VD)); ok(!system(c), "put back"); }
        again();
        ok(no_of(B) == 1 && is_in(1, B), "it is as it was that day");
        comes_and_goes(back, "home put back: another folder");
        ok(is_in(1, B), "and T's copies are all there");
        /* over the one there was, without taking away what was made since: both are in the same folder */
        copies(1, ROOT("1d"), "of W");
        again();
        ok(no_of(B) == 1 && !vplace_remove(1, 1) && !is_in(1, B) && !strcmp(get(VD "/others/1/v-" ROOT("1d") "/kept/0000000000001-T.kdbx"), "of W"), "with two in one folder, only its own go");
        ok(add("Work/U.kdbx", C) > 1, "and the folder isn't given to anybody");
        /* a folder that says nobody's name */
        one_w(); add("Work/W.kdbx", ROOT("1d"));
        mkdir(P(VD "/others/2"), 0700); put(VD "/others/2/something", "x", 1);
        comes_and_goes(back, "a folder without an owner isn't given either");
        ok(there(VD "/others/2/something"), "nor touched");
    }
    /* a number given to one of the list with nothing in its folder yet goes on being its */
    one_w(); add("Work/T.kdbx", B);
    { char c[2 * PATH_MAX]; snprintf(c, sizeof c, "rm -r '%s'", P(VD "/others/1")); ok(!system(c), "its folder deleted"); }
    again();
    ok(no_of(B) == 1 && there(VD "/others/1"), "made again");
    ok(!vlist_parse(&l, get(VD "/vaults"), strlen(get(VD "/vaults"))) && l.next == 2, "with the list as it was");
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

/* What is kept of a vault, and what waits to be saved, may be nowhere else (the review of 2026-12-29) */
static int count_(const char *cmd) {                         /* cmd has one %s: our folder */
    char q[2 * PATH_MAX + 200];
    int n = -1;
    snprintf(q, sizeof q, cmd, P(VD));
    FILE *f = popen(q, "r");
    if (f) { if (fscanf(f, "%d", &n) != 1) n = -1; pclose(f); }
    return n;
}
static int waits_(const char *text) { char c[300]; snprintf(c, sizeof c, "find '%%s' -name 'pending*' -exec grep -lx '%s' {} + 2>/dev/null | wc -l", text); return count_(c); }
static void before_(const char *dir, const char *id, const char *waits, const char *kept) {      /* what "Open Another…" left of it with one vault, or a vault that was in the list */
    char d[200];
    mkdir(P(VD "/others"), 0700);
    mkdir(P(dir), 0700);
    snprintf(d, sizeof d, "%s/v-%s", dir, id); mkdir(P(d), 0700);
    if (waits) { snprintf(d, sizeof d, "%s/v-%s/pending.kdbx", dir, id); put(d, waits, strlen(waits)); }
    snprintf(d, sizeof d, "%s/v-%s/kept", dir, id); mkdir(P(d), 0700);
    snprintf(d, sizeof d, "%s/v-%s/kept/%s", dir, id, kept); put(d, kept, strlen(kept));
}
static void test_last_copies(void) {
    char d[300];
    /* 1: it was being added, and the person left: what came along with it isn't deleted */
    for (int how = 0; how < 3; how++) {
        one();
        before_(VD, B, how == 1 ? NULL : "passwords of today", "0000000000003-T.kdbx");
        int n = vplace_new("Trabajo", "#0a84ff", "briefcase");
        vplace_test_as((unsigned)n);
        ok(n == 1 && good(who(B, 1, "00112233445566778899aabbccddeeff")), "who it is");
        if (how == 2) { mkdir(P(VD "/vaults.tmp"), 0700); ok(err(use(cand("Work/T.kdbx"), B), "io"), "the list can't be written"); }
        vplace_test_as(0);
        ok(!vplace_remove((unsigned)n, 1), "left");
        ok(waits_("passwords of today") == (how != 1), "what waited is there");
        ok(count_("find '%s' -name '0000000000003-T.kdbx' | wc -l") == 1, "and its versions");
        if (how == 2) rmdir(P(VD "/vaults.tmp"));
        int m = add("Work/T.kdbx", B);
        snprintf(d, sizeof d, VD "/others/%d/v-" B "/pending.kdbx", m);
        ok(m > 0 && (how == 1 || !strcmp(get(d), "passwords of today")), "added after all, it has them");
        if (how == 1) {                                      /* no version, but what was taken away of it */
            one();
            mkdir(P(VD "/v-" B), 0700); put(VD "/v-" B "/forget", "0123456789abcdef", 16);
            n = vplace_new("Trabajo", "#0a84ff", "briefcase");
            vplace_test_as((unsigned)n); who(B, 1, "00112233445566778899aabbccddeeff"); vplace_test_as(0);
            ok(!vplace_remove((unsigned)n, 1) && count_("find '%s' -name forget | wc -l") == 1, "the list of what was taken away stays too");
        }
        /* a new one with nothing of anybody's leaves nothing */
        n = vplace_new("Otra", "#0a84ff", "briefcase");
        snprintf(d, sizeof d, VD "/others/%d", n);
        ok(n > 0 && there(d) && !vplace_remove((unsigned)n, 1) && !there(d), "nothing in it: nothing stays");
    }
    /* 2: a vault that is added again finds what waits in the folder it had, or in each of the ones it had */
    one();
    add("Work/T.kdbx", B);
    before_(VD "/others/1", B, "passwords of today", "0000000000003-T.kdbx");
    unlink(P(VD "/vaults")); unlink(P(VD "/vaults.old"));
    again();
    int n = add("Work/T.kdbx", B);
    snprintf(d, sizeof d, VD "/others/%d/v-" B "/pending.kdbx", n);
    ok(n > 0 && !strcmp(get(d), "passwords of today") && waits_("passwords of today") == 1, "the list was lost: what waited is with the vault again");
    snprintf(d, sizeof d, VD "/others/%d/v-" B "/kept/0000000000003-T.kdbx", n);
    ok(there(d) && (n == 1 || !there(VD "/others/1")), "and its versions, and the folder it had isn't there any more");
    one();
    add("Work/U.kdbx", C);
    before_(VD "/others/4", B, "one", "0000000000003-T.kdbx");
    before_(VD "/others/7", B, "two", "0000000000004-T.kdbx");
    before_(VD "/others/9", B, "three", "0000000000003-T.kdbx");
    put(VD "/others/9/v-" B "/kept/0000000000003-T.kdbx", "another with that name", 22);
    before_(VD "/others/9", ROOT("1d"), "of somebody else", "0000000000003-W.kdbx");
    before_(VD, B, "four", "0000000000005-T.kdbx");
    put(VD "/others/4/v-" B "/forget", "fedcba9876543210", 16); put(VD "/others/7/v-" B "/forget", "0123456789abcdef", 16);
    n = add("Work/T.kdbx", B);
    static const char *const each[] = { "one", "two", "three", "four", NULL };
    for (int i = 0; each[i]; i++) {
        int in = 0;
        for (int k = 0; k < 5; k++) { if (k) snprintf(d, sizeof d, VD "/others/%d/v-" B "/pending-%d.kdbx", n, k); else snprintf(d, sizeof d, VD "/others/%d/v-" B "/pending.kdbx", n); in += !strcmp(get(d), each[i]); }
        ok(n > 0 && in == 1 && waits_(each[i]) == 1, each[i]);
    }
    snprintf(d, sizeof d, "ls '%%s/others/%d/v-" B "/kept' | wc -l", n);
    ok(count_(d) == 4, "the versions of all of them: two with one name and other bytes are two");
    snprintf(d, sizeof d, VD "/others/%d/v-" B "/forget", n);
    ok(strlen(get(d)) == 32, "and what was taken away in each");
    ok(!there(VD "/others/4") && !there(VD "/others/7") && !there(VD "/others/9/v-" B) && !strcmp(get(VD "/others/9/v-" ROOT("1d") "/pending.kdbx"), "of somebody else"), "nobody else's is touched");
    ok(!there(VD "/others/1/v-" B), "nor put in another's folder");
    /* the same, found at the start: it is in the list, and an old folder of its is there too */
    one();
    add("Work/T.kdbx", B);
    before_(VD "/others/1", B, "here", "0000000000003-T.kdbx");
    before_(VD "/others/5", B, "there", "0000000000004-T.kdbx");
    again();
    ok(no_of(B) == 1 && !strcmp(get(VD "/others/1/v-" B "/pending.kdbx"), "here") && !strcmp(get(VD "/others/1/v-" B "/pending-1.kdbx"), "there") && !there(VD "/others/5"), "at the start too");
    /* 3: the principal's file has another identity, and "place" knows it: it isn't a second vault */
    one();
    add("Work/T.kdbx", B);
    before_(VD, C, "of the principal", "0000000000003-P.kdbx");
    place("Docs/P.kdbx", C);
    for (int i = 0; i < 3; i++) {
        again();
        ok(vplace_count() == 2 && no_of(B) == 1 && !strcmp(get(VD "/v-" C "/pending.kdbx"), "of the principal") && strstr(get(VD "/vaults"), "id " C), "it is the principal, with what waits of it");
    }
    /* 5: with its file out of reach, what is kept here may be all there is of it */
    static const char *const gone[] = { "deleted", "empty", "another thing in its place", "its folder can't be looked at", NULL };
    for (int i = 0; gone[i]; i++) {
        one();
        add("Work/T.kdbx", B);
        before_(VD "/others/1", B, NULL, "0000000000003-T.kdbx");
        if (!i) unlink(P("Work/T.kdbx")); else if (i < 3) put("Work/T.kdbx", "a letter, longer than a header", i == 1 ? 0 : 30); else chmod(P("Work"), 0);
        const char *w = vplace_remove(1, 1);
        chmod(P("Work"), 0700);
        ok(w && !strcmp(w, "no-file") && vplace_count() == 2 && there(VD "/others/1/v-" B "/kept/0000000000003-T.kdbx"), gone[i]);
        ok((!w || !vplace_remove(1, 0)) && vplace_count() == 1 && there(VD "/others/1/v-" B "/kept/0000000000003-T.kdbx"), "without the versions, it goes");
    }
}

/* what lord-vault writes of a vault: whether its identity is in its file, and its root group (vkdbx.c copy_write) */
#define ROOT_T "00112233445566778899aabbccddeeff"
static void ways_(const char *dir, const char *id, int in, int other) {
    char d[200], b[26] = "LORDWAY2";
    b[9] = (char)in;
    for (int i = 0; i < 16; i++) b[10 + i] = (char)(i * 0x11 + other);
    snprintf(d, sizeof d, "%s/v-%s/ways", dir, id);
    put(d, b, sizeof b);
}
static const char *in_(int n, const char *id, const char *f) { static char b[4][300]; static int i; i = (i + 1) % 4; snprintf(b[i], 300, VD "/others/%d/v-%s/%s", n, id, f); return b[i]; }
/* chosen, given to lord-vault, opened, and asked who it is */
static const char *asks_(int n, const char *rel, const char *id, int in, unsigned *t) {
    char j[60];
    vplace_test_as((unsigned)n);
    *t = cand(rel);
    snprintf(j, sizeof j, "{\"op\":\"check\",\"to\":%u}", *t);
    ok(good(ask(j)), "chosen");
    return who(id, in, ROOT_T);
}
static void test_no_identity(void) {
    static const char *const at[] = { VD, VD "/others/4" };
    unsigned t;
    char d[300];
    for (int i = 0; i < 2; i++) {
        /* the very file that was here: with the identity it was given then, and all that was kept under it */
        for (int main = 0; main < 2; main++) {
            one();
            before_(at[i], B, "passwords of today", "0000000000003-T.kdbx");
            snprintf(d, sizeof d, "%s/v-" B "/kept/0000000000003-T.kdbx", at[i]); vault(d, "older");
            snprintf(d, sizeof d, "%s/v-" B "/kept/0000000000004-T.kdbx", at[i]); vault(d, "work");
            ways_(at[i], B, 0, 0);
            int n = main ? 0 : vplace_new("Trabajo", "#0a84ff", "briefcase");
            ok(strstr(asks_(n, "Work/T.kdbx", C, 0, &t), "\"as\":\"" B "\"") != NULL, "it is that vault");
            const char *p = main ? VD "/v-" B "/pending.kdbx" : in_(n, B, "pending.kdbx");
            ok(!strcmp(get(p), "passwords of today") && waits_("passwords of today") == 1, "what waited is with it");
            ok(main || (good(use(t, B)) && there(in_(n, B, "kept/0000000000003-T.kdbx"))), "and its versions");
            vplace_test_as(0);
        }
        /* a file with its root group that isn't that version: the same one changed since, or a copy. It isn't that vault without asking; what waits comes, apart */
        static const char *const differs[] = { "changed since", "the newest kept is another", "it says who it is now", NULL };
        for (int k = 0; differs[k]; k++) {
            one();
            before_(at[i], B, "passwords of today", "0000000000003-T.kdbx");
            snprintf(d, sizeof d, "%s/v-" B "/kept/0000000000003-T.kdbx", at[i]); vault(d, k ? "work" : "before");
            if (k == 1) { snprintf(d, sizeof d, "%s/v-" B "/kept/0000000000009-T.kdbx", at[i]); vault(d, "after"); }
            ways_(at[i], B, 0, 0);
            int n = vplace_new("Trabajo", "#0a84ff", "briefcase");
            const char *r = asks_(n, "Work/T.kdbx", C, k == 2, &t);
            ok(good(r) && !strstr(r, "\"as\""), differs[k]);
            ok(!strcmp(get(in_(n, B, "pending.kdbx")), "passwords of today") && there(in_(n, B, "kept/0000000000003-T.kdbx")) && !there(in_(n, C, "pending.kdbx")) && waits_("passwords of today") == 1, "in its folder, and not as its own");
            ok(good(use(t, C)) && !strcmp(get(in_(n, B, "pending.kdbx")), "passwords of today"), "and there it stays");
            vplace_test_as(0);
        }
        /* nothing to ask, or nothing of it: it stays where it is */
        static const char *const not[] = { "only versions of another one", "another root group", "the identity is in its file", NULL };
        for (int k = 0; not[k]; k++) {
            one();
            before_(at[i], B, k ? "passwords of today" : NULL, "0000000000003-T.kdbx");
            if (k) { snprintf(d, sizeof d, "%s/v-" B "/kept/0000000000003-T.kdbx", at[i]); vault(d, "work"); }
            ways_(at[i], B, k == 2, k == 1);
            int n = vplace_new("Trabajo", "#0a84ff", "briefcase");
            const char *r = asks_(n, "Work/T.kdbx", C, 0, &t);
            snprintf(d, sizeof d, "%s/v-" B "/kept/0000000000003-T.kdbx", at[i]);
            ok(good(r) && !strstr(r, "\"as\"") && there(d) && !there(in_(n, B, "")), not[k]);
            vplace_test_as(0);
        }
    }
    /* one of the list that never said who it is, and its file was moved: chosen where it is now, it is that one. Not a different one */
    for (int k = 0; k < 2; k++) {
        one();
        int n = vplace_new("Trabajo", "#0a84ff", "briefcase");
        ok(good(asks_(n, "Work/T.kdbx", B, 0, &t)) && good(use(t, B)), "in the list");
        snprintf(d, sizeof d, VD "/others/%d", n); before_(d, B, "passwords of today", "0000000000003-T.kdbx");
        ways_(d, B, 0, k);
        rename(P("Work/T.kdbx"), P("Docs/T.kdbx"));
        const char *r = asks_(n, "Docs/T.kdbx", C, 0, &t);
        ok(good(r) && (strstr(r, "\"as\":\"" B "\"") != NULL) == !k, k ? "another root group" : "its file, somewhere else");
        ok(k ? err(use(t, C), "other") : good(use(t, B)) && !strcmp(get(in_(n, B, "pending.kdbx")), "passwords of today"), k ? "refused" : "and it has what waits");
        vplace_test_as(0);
    }
    /* the first copy of a file was told of the changes and they were left for another: that one, when it is added, finds them there. What the first has of its own isn't touched */
    one();
    int n = vplace_new("Trabajo", "#0a84ff", "briefcase");
    ok(good(asks_(n, "Work/T.kdbx", C, 0, &t)) && good(use(t, C)), "the first copy is in the list");
    snprintf(d, sizeof d, VD "/others/%d", n);
    before_(d, C, "its own", "0000000000003-T.kdbx"); ways_(d, C, 1, 0);        /* LordOS has saved it: it says who it is now */
    before_(d, B, "passwords of today", "0000000000003-T.kdbx"); ways_(d, B, 0, 0);
    int m = vplace_new("Otra", "#0a84ff", "briefcase");
    ok(good(asks_(m, "Work/U.kdbx", D, 1, &t)) && !strcmp(get(in_(m, B, "pending.kdbx")), "passwords of today") && there(in_(m, B, "kept/0000000000003-T.kdbx")) && waits_("passwords of today") == 1, "the second one is told of them");
    ok(!strcmp(get(in_(n, C, "pending.kdbx")), "its own") && !there(in_(m, C, "")) && good(use(t, D)), "and the first keeps its own");
    vplace_test_as((unsigned)n);
    ok(good(who(C, 1, ROOT_T)) && there(in_(m, B, "pending.kdbx")) && !there(in_(n, B, "")), "opening the first again doesn't take them back");
    vplace_test_as(0);
    /* several identities given to one file: the first that is it, and the others apart */
    one();
    before_(VD, B, "one", "0000000000003-T.kdbx"); vault(VD "/v-" B "/kept/0000000000003-T.kdbx", "work"); ways_(VD, B, 0, 0);
    before_(VD "/others/4", ROOT("1d"), "two", "0000000000003-T.kdbx"); vault(VD "/others/4/v-" ROOT("1d") "/kept/0000000000003-T.kdbx", "work"); ways_(VD "/others/4", ROOT("1d"), 0, 0);
    n = vplace_new("Trabajo", "#0a84ff", "briefcase");
    ok(strstr(asks_(n, "Work/T.kdbx", C, 0, &t), "\"as\":\"" B "\"") && !strcmp(get(in_(n, B, "pending.kdbx")), "one") && !strcmp(get(in_(n, ROOT("1d"), "pending.kdbx")), "two"), "both are here, each with its own");
    vplace_test_as(0);
}
/* What waits of a vault that isn't in the list is beside the principal's, where its lord-vault says so (vkdbx.c strays) */
static void test_told(void) {
    one();
    before_(VD, B, "passwords of today", "0000000000003-T.kdbx");
    int n = vplace_new("Trabajo", "#0a84ff", "briefcase");
    vplace_test_as((unsigned)n);
    ok(good(who(B, 1, ROOT_T)) && !strcmp(get(in_(n, B, "pending.kdbx")), "passwords of today"), "it is being added");
    vplace_test_as(0);
    ok(!vplace_remove((unsigned)n, 1) && !strcmp(get(VD "/v-" B "/pending.kdbx"), "passwords of today") && there(VD "/v-" B "/kept/0000000000003-T.kdbx"), "the person left: it is where it was");
    ok(!there(in_(n, B, "")), "and nothing is left of the number");
    n = add("Work/T.kdbx", B);
    ok(n > 0 && !strcmp(get(in_(n, B, "pending.kdbx")), "passwords of today") && !there(VD "/v-" B), "added after all");
    /* the list is lost, all of it or only that vault; and lord-server ended in the middle of an add */
    unlink(P(VD "/vaults")); unlink(P(VD "/vaults.old"));
    again();
    ok(!strcmp(get(VD "/v-" B "/pending.kdbx"), "passwords of today") && !there(in_(n, B, "")), "the list was lost: it is told");
    ok(add("Work/T.kdbx", B) > 0 && add("Work/U.kdbx", C) > 0, "both");
    before_(VD "/others/7", ROOT("1d"), "a third", "0000000000003-W.kdbx");
    before_(VD "/others/8", ROOT("2e"), NULL, "0000000000003-W.kdbx");
    again();
    ok(!strcmp(get(VD "/v-" ROOT("1d") "/pending.kdbx"), "a third") && !there(VD "/others/7") && there(VD "/others/8/v-" ROOT("2e") "/kept/0000000000003-W.kdbx"), "one that isn't in the list; one with nothing that waits stays");
    ok(waits_("passwords of today") == 1 && !strcmp(get(in_((int)no_of(B), B, "pending.kdbx")), "passwords of today"), "and those of the list are not touched");
}
/* another vault where the file of one of the list was: nothing is brought for it */
static void test_in_its_place(void) {
    static const char *const how[] = { "it has an identity", "it has one, and the listed vault's is only here", "it has none", NULL };
    for (int k = 0; how[k]; k++) for (int in_main = 0; in_main < 2; in_main++) {
        one();
        ok(add("Work/T.kdbx", B) == 1, "in the list");
        if (k == 1) {
            static char l[9000];
            snprintf(l, sizeof l, "%s", get(VD "/vaults"));
            char *q = strstr(l, "in-file 1\n");
            if (q) { memmove(q, q + 10, strlen(q + 10) + 1); put(VD "/vaults", l, strlen(l)); }
        }
        const char *from = in_main ? VD : VD "/others/6";
        mkdir(P(VD "/others/1/v-" B), 0700);
        ways_(VD "/others/1", B, k != 1, 0);
        again();
        before_(from, C, "of the other one", "0000000000003-U.kdbx");
        ways_(from, C, k != 2, 5);
        vault("Work/T.kdbx", "third");
        vplace_test_as(1);
        ask("{\"op\":\"read\"}");
        ok(good(who(C, k != 2, "05162738495a6b7c8d9eafc0d1e2f304")), how[k]);
        char d[200];
        snprintf(d, sizeof d, "%s/v-" C "/pending.kdbx", from);
        ok(!strcmp(get(d), "of the other one") && !there(VD "/others/1/v-" C), "what waits of it is where it was");
        char j[120];
        snprintf(j, sizeof j, "{\"op\":\"good\",\"vault\":\"" C "\"%s}", k != 2 ? ",\"in\":true" : "");
        ok(err(ask(j), "other") && strstr(get(VD "/vaults"), "id " B), "and it isn't the one of the list");
        vplace_test_as(0);
    }
}
/* one of the list had its file moved, and the .lvault was converted to a new one with that name */
static void as_place(const char *rel, const char *id, const char *more) {      /* the .lvault is the one from before */
    char b[2 * PATH_MAX + 400];
    int l = snprintf(b, sizeof b, "lordos-vault-place 1\nkind kdbx\npath %s\nvault %s\nold-kind lvault\nold-path %s\nold-date 1766000000\n%s", P(rel), id, P(VD "/contrasenas.lvault"), more);
    put(VD "/place", b, (size_t)l);
}
static void with_lvault(void) {
    one();
    unlink(P(VD "/place")); vault(VD "/contrasenas.lvault", "of always");
    again();
}
static int gone_is(const char *n) { char q[200]; snprintf(q, sizeof q, "\"gone\":\"%s\"", n); return strstr(listing(), n[0] ? q : "\"gone\"") != NULL; }
static void test_converted(void) {
    const char *lv = VD "/contrasenas.lvault";
    /* a conversion that says so */
    with_lvault();
    ok(add("Work/T.kdbx", B) == 1, "the .lvault, and a second one");
    as_place("Docs/P.kdbx", C, "old-made " C "\n");
    again();
    ok(vplace_count() == 2 && strstr(ask("{\"op\":\"where\"}"), "\"vault\":\"" C "\"") && strstr(rep, "\"made\":true") && !gone_is(""), "converted: it is the principal, and the second one is there");
    /* in the place of the .lvault and without the mark of a conversion: both are in the list */
    with_lvault();
    add("Work/T.kdbx", B);
    as_place("Work/U.kdbx", C, "");
    again();
    ok(vplace_count() == 3 && strstr(ask("{\"op\":\"where\"}"), "\"state\":\"none\"") && !strstr(rep, "\"old\"") && strstr(listing(), "\"title\":\"U\""), "nobody says it: the .lvault is the principal, and the other one is in the list");
    ok(err_(ask("{\"op\":\"old-delete\"}")) && !strcmp(get(lv), body("of always")) && !strstr(get(VD "/place"), "old-"), "and nothing offers to delete it");
    again();
    ok(vplace_count() == 3 && !strcmp(get(lv), body("of always")) && !gone_is(""), "nor the next time");
    /* on one of the list whose file never said who it is: it is that one, under the identity the list has */
    with_lvault();
    int n = vplace_new("Trabajo", "#0a84ff", "briefcase");
    vplace_test_as((unsigned)n);
    ok(good(who(B, 0, "00112233445566778899aabbccddeeff")) && good(use(cand("Work/T.kdbx"), B)), "one that doesn't say who it is");
    vplace_test_as(0);
    as_place("Work/T.kdbx", C, "");
    again();
    ok(vplace_count() == 2 && strstr(ask("{\"op\":\"where\"}"), "\"state\":\"none\"") && !strstr(rep, "\"old\"") && strstr(listing(), "\"title\":\"Trabajo\"") && !gone_is("") && strstr(get(VD "/vaults"), "id " B), "it is that one, with its name, and the .lvault is the principal");
    ok(err_(ask("{\"op\":\"old-delete\"}")) && !strcmp(get(lv), body("of always")), "which nothing offers to delete");
    /* with the file of one of the list, whose own was moved: that one leaves the list, and it is told until it is seen */
    for (int made = 0; made < 2; made++) {
        with_lvault();
        n = vplace_new("Trabajo", "#0a84ff", "briefcase");
        vplace_test_as((unsigned)n);
        ok(good(who(B, 1, "00112233445566778899aabbccddeeff")) && good(use_in(cand("Work/T.kdbx"), B)), "one whose file says who it is");
        vplace_test_as(0);
        add("Work/U.kdbx", D);
        before_(VD "/others/1", B, "passwords of today", "0000000000003-T.kdbx");
        rename(P("Work/T.kdbx"), P("Docs/T.kdbx"));
        vault("Work/T.kdbx", "converted");
        as_place("Work/T.kdbx", C, made ? "old-made " C "\n" : "");
        again();
        ok(gone_is("Trabajo") && !strstr(listing(), "\"no\":1,") && !strcmp(get(lv), body("of always")), "the one whose file isn't there leaves the list, and its name is told");
        if (made) ok(vplace_count() == 2 && strstr(ask("{\"op\":\"where\"}"), "\"vault\":\"" C "\""), "the converted one is the principal");
        else ok(vplace_count() == 3 && strstr(ask("{\"op\":\"where\"}"), "\"state\":\"none\"") && !strstr(rep, "\"old\"") && strstr(listing(), "/Work\"") && strstr(get(VD "/vaults"), "id " C), "the .lvault is the principal and the new one is in the list");
        ok(!strcmp(get(VD "/v-" B "/pending.kdbx"), "passwords of today"), "what waits of the one that left is told");
        again();
        ok(gone_is("Trabajo"), "it is said until it is seen");
        vplace_told();
        ok(!gone_is(""), "seen");
        again();
        ok(!gone_is(""), "and not said again");
        n = add("Docs/T.kdbx", B);
        ok(n > 0 && !strcmp(get(in_(n, B, "pending.kdbx")), "passwords of today") && there(in_(n, B, "kept/0000000000003-T.kdbx")), "found where it is now, it has all of it");
    }
    /* with several, the principal isn't changed for another vault; for the one it is converted to, it is */
    with_lvault();
    add("Work/T.kdbx", B);
    ok(err_(use(cand("Work/U.kdbx"), C)) && strstr(ask("{\"op\":\"where\"}"), "\"state\":\"none\""), "with several, another one is added, never put in the place of the .lvault");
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
    static const char *const names[] = { "add", "add, with what was left of it", "remove", "come back from an earlier version", "the same, into a folder with things", "add, with what was left of it in three places",
        "another one in the place of the .lvault", "the same, with the file of one of the list" };
    for (int kind = 0; kind < 8; kind++) {
        int steps = 0, bad = 0;
        for (int k = 1; k < 200; k++) {
            one();
            if (kind > 5) {
                with_lvault();
                int t = vplace_new("Trabajo", "#0a84ff", "briefcase");
                vplace_test_as((unsigned)t);
                who(B, 1, "00112233445566778899aabbccddeeff"); use_in(cand("Work/T.kdbx"), B);
                vplace_test_as(0);
                as_place(kind == 6 ? "Work/U.kdbx" : "Work/T.kdbx", C, "");
                mkdir(P(VD "/v-" C), 0700); put(VD "/v-" C "/pending.kdbx", "waits", 5);
            }
            if (kind == 1) { mkdir(P(VD "/v-" B), 0700); put(VD "/v-" B "/pending.kdbx", "waits", 5); }
            if (kind >= 2 && kind < 5) add("Work/T.kdbx", B);
            if (kind == 5) { before_(VD "/others/3", B, "waits", "0000000000003-T.kdbx"); before_(VD "/others/6", B, "waits too", "0000000000004-T.kdbx"); before_(VD, B, "and this", "0000000000003-T.kdbx"); }
            if (kind == 3 || kind == 4) went_back("Work/T.kdbx", B, "waits");
            if (kind == 4) put(VD "/others/1/v-" B "/pending.kdbx", "waits too", 9);
            if (kind == 3) { char c[2 * PATH_MAX]; snprintf(c, sizeof c, "rm -r '%s'", P(VD "/others/1/v-" B)); if (system(c)) { /* */ } }
            fflush(stdout);
            pid_t p = fork();
            if (!p) {
                left = k;
                vplace_step = step;
                if (kind < 2 || kind == 5) add("Work/T.kdbx", B);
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
            if (kind > 5) {                                   /* the .lvault is the principal and nothing offers to delete it, and the other one is in the list with what waited */
                int fine = c == (kind == 6 ? 3 : 2) && strstr(ask("{\"op\":\"where\"}"), "\"state\":\"none\"") && !strstr(rep, "\"old\"") && !strcmp(get(VD "/contrasenas.lvault"), body("of always")) &&
                           strstr(get(VD "/vaults"), "id " C) && gone_is(kind == 6 ? "" : "Trabajo") != (kind == 6) && !strcmp(get(VD "/others/2/v-" C "/pending.kdbx"), "waits");
                if (!fine) { bad++; printf("  %s: killed at step %d: %d vaults, %s\n%s\n", names[kind], k, c, get(VD "/place"), get(VD "/vaults")); }
                if (!killed) break;
                continue;
            }
            int fine = strstr(get(VD "/place"), "/Docs/P.kdbx") && !strcmp(get("Docs/P.kdbx"), body("personal")) && !strcmp(get("Work/T.kdbx"), body("work")) && (c == 2 || (c == 1 && (kind < 3 || kind == 5)));
            if (fine && c == 1) fine = add("Work/T.kdbx", B) > 0;         /* it can be added, still */
            if (kind == 1 || kind >= 3) {
                char q[2 * PATH_MAX + 80];
                int n = 0;
                snprintf(q, sizeof q, "find '%s' -name 'pending*' | wc -l", P(VD));
                FILE *f = popen(q, "r");
                if (f) { if (fscanf(f, "%d", &n) != 1) n = -1; pclose(f); }
                fine = fine && n == (kind == 5 ? 3 : kind == 4 ? 2 : 1) && !there(VD "/v-" B);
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

/* The protection of each vault's file goes with its number, whoever sets it: this module, or fsops_init, which reads the list by
 * itself and is called again with the vaults open when another theme is loaded */
static int closed(const char *rel) { return fsops_vault(P(rel)) && !fsops_readable(P(rel)) && !fsops_allowed(P(rel)); }
static void test_protected(void) {
    one();
    int a = add("Work/T.kdbx", B), b = add("Work/U.kdbx", C);
    ok(a > 0 && b > 0 && !vplace_remove((unsigned)a, 1), "two, and the first of them taken out");
    fsops_init(home, "tester");
    ok(closed("Work/U.kdbx") && closed("Docs/P.kdbx") && !closed("Work/T.kdbx"), "another theme: the one left is closed");
    vault("Work/W.kdbx", "fourth");
    int c = add("Work/W.kdbx", ROOT("1d"));
    ok(c > 0 && closed("Work/W.kdbx") && closed("Work/U.kdbx") && closed("Docs/P.kdbx"), "and with another one added both are");
    fsops_init(home, "tester");
    ok(closed("Work/W.kdbx") && closed("Work/U.kdbx"), "another theme");
    /* one of them moves */
    vplace_test_as((unsigned)b);
    mkdir(P("Docs/new"), 0700);
    vault("Docs/new/U.kdbx", "third");
    ok(good(use(cand("Docs/new/U.kdbx"), C)), "moved");
    vplace_test_as(0);
    ok(closed("Docs/new/U.kdbx") && closed("Work/W.kdbx") && !closed("Work/U.kdbx"), "the new place and the other one");
    fsops_init(home, "tester");
    ok(closed("Docs/new/U.kdbx") && closed("Work/W.kdbx"), "another theme");
    again();
    ok(vplace_count() == 3 && closed("Docs/new/U.kdbx") && closed("Work/W.kdbx") && closed("Docs/P.kdbx"), "the next start");
    fflush(stdout);
    pid_t p = fork();                                        /* a process that isn't lord-server: only the list */
    if (!p) { for (unsigned i = 0; i < 20; i++) fsops_protect_vault(i + 1, ""); fsops_init(home, "tester"); _exit(!(closed("Docs/new/U.kdbx") && closed("Work/W.kdbx") && closed("Docs/P.kdbx"))); }
    int st = 1;
    ok(p > 0 && waitpid(p, &st, 0) == p && !st, "and another process");
    /* a list that can't be read takes no protection off */
    char *l = strdup(get(VD "/vaults"));
    ok(!chmod(P(VD "/vaults"), 0), "closed");
    fsops_init(home, "tester");
    ok(geteuid() == 0 || (closed("Docs/new/U.kdbx") && closed("Work/W.kdbx")), "a list that can't be read");
    chmod(P(VD "/vaults"), 0600);
    ok(!chmod(P(VD "/place"), 0), "closed");
    fsops_init(home, "tester");
    ok(geteuid() == 0 || closed("Docs/P.kdbx"), "a record that can't be read");
    chmod(P(VD "/place"), 0600);
    static const char odd[] = "vault 7\npath /nowhere/x.kdbx\nvault 7\npath /nowhere/y.kdbx\n";
    put(VD "/vaults", odd, sizeof odd - 1);
    fsops_init(home, "tester");
    ok(closed("Docs/new/U.kdbx") && closed("Work/W.kdbx") && fsops_vault("/nowhere/x.kdbx") && fsops_vault("/nowhere/y.kdbx"), "nor one that somebody else wrote: what it says is closed too");
    put(VD "/vaults", l, strlen(l));
    free(l);
    /* all of them, in and out in any order */
    int no[16] = { 0 }, n = 0;
    char f[16][40];
    srand(7);
    one();
    for (int i = 0; i < 16; i++) { snprintf(f[i], sizeof f[i], "Work/n%02d.kdbx", i); vault(f[i], f[i]); }
    int wrong = 0;
    for (int turn = 0; turn < 300; turn++) {
        int i = rand() % 16;
        char id[33];
        for (int k = 0; k < 16; k++) snprintf(id + 2 * k, 3, "%02x", 0x40 + i);
        if (no[i]) { wrong += vplace_remove((unsigned)no[i], 1) != NULL; no[i] = 0; n--; }
        else { no[i] = add(f[i], id); if (no[i] < 0) { wrong += n < 15; no[i] = 0; } else n++; }
        if (rand() % 3 == 0) fsops_init(home, "tester");
        if (rand() % 9 == 0) again();
        for (int k = 0; k < 16; k++) wrong += !!no[k] != !!fsops_vault(P(f[k]));
        wrong += !closed("Docs/P.kdbx");
    }
    ok(!wrong, "300 changes: those of the list, and no other, are closed");
}

/* a vault's own lord-vault writes in others/<no>: a link there leads nowhere of anybody else's */
static void test_links(void) {
    one();
    mkdir(P(VD "/v-" A "/kept"), 0700);
    for (int i = 0; i < 5; i++) { char n[120]; snprintf(n, sizeof n, VD "/v-" A "/kept/000000000%d000-P.kdbx", 1000 + i); vault(n, "kept"); }
    int a = add("Work/T.kdbx", B), left = 0;
    char c[PATH_MAX + 300], *names;
    snprintf(c, sizeof c, "cd '%s' && find v-" A " -type f -exec sha256sum {} + | sort > ../before", P(VD));
    ok(a == 1 && !system(c), "two");
    names = strdup(get(".local/share/lordos/before"));
    snprintf(c, sizeof c, "cd '%s/others/1' && rm -rf v-" B " && ln -s ../../v-" A " v-" B, P(VD));
    ok(!system(c), "a link where its own folder was");
    vplace_test_as(1);
    ask("{\"op\":\"read\"}");
    ok(!good(ask("{\"op\":\"good\",\"vault\":\"" B "\"}")), "it isn't followed");
    ask("{\"op\":\"forget\",\"vault\":\"" B "\"}");
    ask("{\"op\":\"read\",\"kept\":true}");
    ok(out < 0, "nor to read what is kept");
    int f = good(ask("{\"op\":\"buf\"}")) ? out : -1;
    if (f >= 0) { if (write(f, body("mine"), 180) == 180) ask("{\"op\":\"save\",\"size\":180}"); }
    vplace_test_as(0);
    snprintf(c, sizeof c, "cd '%s' && find v-" A " -type f -exec sha256sum {} + | sort > ../before", P(VD));
    left = !system(c) && !strcmp(names, get(".local/share/lordos/before"));
    ok(left, "the principal's folder is as it was");
    ok(!vplace_remove(1, 1) && there(VD "/v-" A "/kept") && !there(VD "/others/1"), "removed with its versions: the link, and not what it led to");
    /* bringing what was kept of it: neither end is followed */
    one();
    a = add("Work/T.kdbx", B);
    snprintf(c, sizeof c, "cd '%s' && rm -rf others/1/v-" B " && mkdir -p out/kept v-" B "/kept && ln -s ../../out others/1/v-" B " && echo x > v-" B "/mine && echo y > v-" B "/kept/0000000000001-T.kdbx", P(VD));
    ok(a == 1 && !system(c), "something of it in the principal's folder, and a link in its own");
    vplace_test_as(1);
    ask("{\"op\":\"who\",\"vault\":\"" B "\",\"in\":true,\"root\":\"" ROOT("55") "\"}");
    vplace_test_as(0);
    ok(!there(VD "/out/mine") && !there(VD "/out/kept/0000000000001-T.kdbx") && there(VD "/v-" B "/mine"), "isn't brought through it");
    free(names);
}

/* whose a vault is: said when it is added; once its file says so, it never changes */
static void test_whose(void) {
    one();
    int n = add("Work/T.kdbx", B);
    vplace_test_as((unsigned)n);
    ask("{\"op\":\"read\"}");
    ok(err(ask("{\"op\":\"good\",\"vault\":\"" C "\"}"), "other") && !there(VD "/others/1/v-" C) && strstr(get(VD "/vaults"), "id " B), "another one is refused");
    ok(good(ask("{\"op\":\"good\",\"vault\":\"" C "\",\"in\":true}")) && strstr(get(VD "/vaults"), "id " C), "but the one its file says, when what it had was only given here");
    ok(err(ask("{\"op\":\"good\",\"vault\":\"" B "\",\"in\":true}"), "other") && err(ask("{\"op\":\"good\",\"vault\":\"" B "\"}"), "other") && strstr(get(VD "/vaults"), "id " C), "once");
    ok(good(ask("{\"op\":\"good\",\"vault\":\"" C "\",\"in\":true}")), "the same one");
    again();
    vplace_test_as((unsigned)n);
    ask("{\"op\":\"read\"}");
    ok(err(ask("{\"op\":\"good\",\"vault\":\"" B "\",\"in\":true}"), "other") && good(ask("{\"op\":\"good\",\"vault\":\"" C "\"}")), "at the next start too");
    vplace_test_as(0);
    /* what was kept goes with it, none lost; and with a cut at each step the next time ends it */
    for (int cut = 0; cut < 2; cut++) {
        one();
        n = add("Work/T.kdbx", B);
        char k[PATH_MAX + 400];
        snprintf(k, sizeof k, "cd '%s/others/1' && mkdir -p v-" B "/kept v-" C "/kept && echo one > v-" B "/kept/2026-01-01.kdbx && echo two > v-" B "/kept/2026-01-02.kdbx && echo ours > v-" C "/kept/2026-01-03.kdbx%s", P(VD),
                 cut ? " && mv v-" B "/kept/2026-01-01.kdbx v-" C "/kept/" : "");
        ok(!system(k), "versions of before");
        again();
        vplace_test_as((unsigned)n);
        ask("{\"op\":\"read\"}");
        ok(good(ask("{\"op\":\"good\",\"vault\":\"" C "\",\"in\":true}")), "taken");
        ok(there(VD "/others/1/v-" C "/kept/2026-01-01.kdbx") && there(VD "/others/1/v-" C "/kept/2026-01-02.kdbx") && there(VD "/others/1/v-" C "/kept/2026-01-03.kdbx") && !there(VD "/others/1/v-" B "/kept"), "with every version, those there were too");
        vplace_test_as(0);
    }
    /* an identity that is another's, listed or only kept, isn't taken */
    static const char *const at[] = { "v-" C, "others/7/v-" C };
    for (int i = 0; i < 2; i++) {
        one();
        n = add("Work/T.kdbx", B);
        char k[PATH_MAX + 200];
        snprintf(k, sizeof k, "cd '%s' && mkdir -p %s/kept && echo x > %s/kept/theirs.kdbx", P(VD), at[i], at[i]);
        ok(!system(k), "kept of another");
        vplace_test_as((unsigned)n);
        ask("{\"op\":\"read\"}");
        ok(err(ask("{\"op\":\"good\",\"vault\":\"" C "\",\"in\":true}"), "other") && strstr(get(VD "/vaults"), "id " B) && !there(VD "/others/1/v-" C), "kept in another's folder: refused");
        snprintf(k, sizeof k, VD "/%s/kept/theirs.kdbx", at[i]);
        ok(there(k), "and that one is as it was");
        vplace_test_as(0);
    }
    one();
    n = add("Work/T.kdbx", B);
    ok(add("Work/U.kdbx", C) > 0, "a second one");
    vplace_test_as((unsigned)n);
    ask("{\"op\":\"read\"}");
    ok(err(ask("{\"op\":\"good\",\"vault\":\"" C "\",\"in\":true}"), "copy") && strstr(get(VD "/vaults"), "id " B), "of the list: refused, told as a copy");
    vplace_test_as(0);
    /* its folder can't be made: it isn't that vault's */
    one();
    n = add("Work/T.kdbx", B);
    ok(n == 1 && !system(("true")), "again");
    char c[PATH_MAX + 200];
    snprintf(c, sizeof c, "cd '%s/others/1' && echo x > v-" C, P(VD));
    ok(!system(c), "a file in the way");
    vplace_test_as(1);
    ask("{\"op\":\"read\"}");
    ok(!good(ask("{\"op\":\"good\",\"vault\":\"" C "\",\"in\":true}")) && strstr(ask("{\"op\":\"where\"}"), "\"vault\":\"" B "\""), "refused, and it goes on being the one it was");
    vplace_test_as(0);
}

/* a lord-vault that has gone, whose thread here ends late: the one that took its place goes on as if nothing (it left a change waiting:
 * the file being handed over was closed under it) */
static const char *over(int s, const char *j, int *fd) {
    static char b[4096];
    static uint32_t id;
    VMsg m;
    snprintf(b, sizeof b, "no answer");
    if (fd) *fd = -1;
    struct pollfd p = { s, POLLIN, 0 };
    if (vw_send(s, VW_REQ, ++id, j, strlen(j), NULL, 0) || poll(&p, 1, 10000) != 1 || vw_recv(s, &m, &vw_malloc)) return b;
    snprintf(b, sizeof b, "%.*s", (int)m.len, m.json);
    if (fd && m.nfds > 0) { *fd = m.fds[0]; m.fds[0] = -1; }
    vw_msg_free(&m, &vw_malloc);
    return b;
}
static void test_late(void) {
    one();
    int n = add("Work/T.kdbx", B), a[2], b[2], fd = -1;
    ok(!socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, a) && !socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, b), "two");
    ok(!vplace_serve_of((unsigned)n, a[1]), "one");
    over(a[0], "{\"op\":\"read\"}", NULL);
    ok(!vplace_serve_of((unsigned)n, b[1]), "and the one that takes its place");
    over(b[0], "{\"op\":\"read\"}", NULL);
    ok(good(over(b[0], "{\"op\":\"buf\"}", &fd)) && fd >= 0, "a file to fill");
    const char *t = body("changed");
    ok(write(fd, t, strlen(t)) == (ssize_t)strlen(t), "filled");
    close(fd);
    close(a[0]);
    usleep(300000);                                      /* the first one's thread is over */
    uint8_t h[32];
    char x[65], j[300];
    sha256((const uint8_t *)t, strlen(t), h);
    for (int i = 0; i < 32; i++) snprintf(x + 2 * i, 3, "%02x", h[i]);
    snprintf(j, sizeof j, "{\"op\":\"save\",\"size\":%zu,\"sha\":\"%s\"}", strlen(t), x);
    const char *r = over(b[0], j, NULL);
    ok(good(r) && !strcmp(get("Work/T.kdbx"), t), "saved");
    if (!good(r)) printf("    %s\n", r);
    close(b[0]);
    usleep(300000);
}

/* a vault takes a place in the table: only that place's own descriptor may be closed, never one somebody else has by now */
static int still(int fd, const struct stat *was) { struct stat n; return !fstat(fd, &n) && n.st_dev == was->st_dev && n.st_ino == was->st_ino; }
static void test_fds(void) {
    int o[64];
    struct stat zero, null;
    if (fcntl(0, F_GETFD) < 0) ok(open("/dev/null", O_RDONLY) == 0, "there is a 0");
    fstat(0, &zero);
    stat("/dev/null", &null);
    for (int turn = 0; turn < 3; turn++) {
        one();                                               /* the table made anew: what was in it is closed */
        for (int i = 0; i < 64; i++) o[i] = open("/dev/null", O_RDONLY | O_CLOEXEC);
        int a = vplace_new("One", "#0a84ff", "lock"), b = vplace_new("Two", "#0a84ff", "lock"), live = still(0, &zero);
        ok(a > 0 && b > 0, "two new ones");
        for (int i = 0; i < 64; i++) live &= still(o[i], &null);
        ok(live, "nobody else's descriptor is closed");
        vplace_remove((unsigned)a, 0);
        ok(vplace_new("Three", "#0a84ff", "lock") > 0, "in the place of one that went");
        for (int i = 0; i < 64; i++) { live &= still(o[i], &null); close(o[i]); }
        ok(live && still(0, &zero), "nor then");
    }
}

/* a file opened from outside Passwords (V7): told what it is, and nothing else happens */
static int refused(const char *rel, const char *why, const char *name) { char w[300]; snprintf(w, sizeof w, "{\"why\":\"%s\",\"name\":\"%s\"}", why, name); return !strcmp(offered(rel), w); }
static char *tree(void) { static char b[2][60000]; static int i; i ^= 1; char c[PATH_MAX + 200]; snprintf(c, sizeof c, "cd '%s' && find . -printf '%%p %%s %%T@ %%i %%m\\n' | sort", home); FILE *f = popen(c, "r"); size_t n = f ? fread(b[i], 1, sizeof b[i] - 1, f) : 0; if (f) pclose(f); b[i][n] = 0; return b[i]; }
static void test_offer(void) {
    static const char OLD[] = "\x03\xd9\xa2\x9a\x65\xfb\x4b\xb5 KeePass 1", OTHER[] = "\x03\xd9\xa2\x9a\x66\xfb\x4b\xb5 what";
    one();
    put("Docs/empty.kdbx", "", 0); put("Docs/text.kdbx", "just some text here", 19); put("Docs/short.kdbx", "\x03\xd9\xa2\x9a\x67\xfb\x4b\xb5", 8);
    put("Docs/old.kdb", OLD, sizeof OLD - 1); put("Docs/pre.kdbx", OTHER, sizeof OTHER - 1);
    vault("Docs/we \"ird\".kdbx", "w"); vault("Docs/no extension", "n"); vault("loose.kdbx", "l"); vault(".local/hidden.kdbx", "h");
    mkdir(P("Docs/folder.kdbx"), 0700); mkfifo(P("Docs/pipe.kdbx"), 0600); mkdir(P("Cloud"), 0700); vault("Cloud/c.kdbx", "c");
    if (symlink(P("Work/T.kdbx"), P("Docs/link.kdbx")) || link(P("Docs/P.kdbx"), P("Work/same.kdbx")) || symlink(P("Docs/nothing"), P("Docs/broken.kdbx"))) ok(0, "links");
    char *was = strdup(tree());
    const char *r = offered("Work/T.kdbx");
    unsigned t = 0;
    ok(sscanf(r, "{\"token\":%u,\"name\":\"T.kdbx\",\"folder\":\"~/Work\"", &t) == 1 && t && !strstr(r, home), "one that isn't in the list: its name and folder, a token and no path");
    ok(vplace_same(t) == -1, "the token is that file's");
    ok(strstr(offered("Docs/link.kdbx"), "\"name\":\"T.kdbx\",\"folder\":\"~/Work\"") != NULL, "a link: the file it leads to");
    ok(strstr(offered("Docs/no extension"), "\"token\"") && strstr(offered("Docs/we \"ird\".kdbx"), "we \\\"ird\\\".kdbx"), "by what it is, not by its name");
    ok(!strcmp(offered("Docs/P.kdbx"), "{\"listed\":0}") && !strcmp(offered("Work/same.kdbx"), "{\"listed\":0}"), "the one there is, by any of its names");
    ok(refused("Docs/empty.kdbx", "empty", "empty.kdbx") && refused("Docs/text.kdbx", "notvault", "text.kdbx") && refused("Docs/short.kdbx", "notvault", "short.kdbx") && refused("Docs/pre.kdbx", "notvault", "pre.kdbx"), "what isn't one");
    ok(refused("Docs/old.kdb", "kdb1", "old.kdb"), "KeePass 1");
    ok(refused("Docs/gone.kdbx", "gone", "gone.kdbx") && refused("Docs/broken.kdbx", "gone", "broken.kdbx") && refused("Docs/folder.kdbx", "notfile", "folder.kdbx") && refused("Docs/pipe.kdbx", "notfile", "pipe.kdbx"), "what isn't a file, without waiting for it");
    ok(refused("Cloud/c.kdbx", "cloud", "c.kdbx") && refused("loose.kdbx", "home", "loose.kdbx") && refused(".local/hidden.kdbx", "hidden", "hidden.kdbx"), "the places where one can't be");
    ok(refused("", "gone", "") || strstr(offered(""), "\"why\""), "the home itself");
    vplace_offer("relative.kdbx", rep, sizeof rep); ok(strstr(rep, "\"why\":\"name\"") != NULL, "a path that isn't one");
    ok(!strcmp(was, tree()), "nothing was written, nor any date changed");
    free(was);
    /* one loose in the home, chosen in the dialog, is the one that is moved, though another is opened meanwhile */
    vault("other.kdbx", "o");
    char bj[1024];
    const char *bw = NULL;
    ok(!cand("loose.kdbx") && refused("other.kdbx", "home", "other.kdbx") && strstr(offered("Work/T.kdbx"), "token") && vplace_bring("Brought", &bw, bj, sizeof bj) && strstr(bj, "loose.kdbx"), "another loose file opened meanwhile isn't the one moved");
    ok(!access(P("other.kdbx"), F_OK) && !access(P("Brought/loose.kdbx"), F_OK), "that one stays where it was");
    /* six opened in the same second: the last ones are kept, and a name being typed for a new vault doesn't push them out */
    unsigned six[6];
    const char *sw;
    for (int i = 0; i < 6; i++) sscanf(offered("Work/T.kdbx"), "{\"token\":%u", &six[i]);
    for (int i = 0; i < 9; i++) { char nm[20], sj[9000]; snprintf(nm, sizeof nm, "N%d.kdbx", i); vplace_suggested("Passwords", nm, &sw, sj, sizeof sj); }
    int kept = 0;
    for (int i = 0; i < 6; i++) { char u[80]; snprintf(u, sizeof u, "{\"op\":\"check\",\"to\":%u}", six[i]); kept += good(ask(u)); }
    ok(kept == 5 && !good(ask("{\"op\":\"check\",\"to\":1}")), "the last five are still there");
    sscanf(offered("Work/T.kdbx"), "{\"token\":%u", &t);
    /* the answer: only the person's, at this computer. A file they chose in the dialog has nothing to do with it */
    r = offered("Work/T.kdbx");
    char j[200];
    snprintf(j, sizeof j, "{\"op\":\"check\",\"to\":%u}", sscanf(r, "{\"token\":%u", &t) == 1 ? t : 0);
    vplace_set_alone(0);
    ok(err(ask(j), "remote") && out < 0, "with a remote viewer, or an agent: its contents aren't read");
    for (const char *const *o = (const char *const[]){ "use", "undo", "new", "back", "old-delete", NULL }; *o; o++) {
        char u[200];
        snprintf(u, sizeof u, "{\"op\":\"%s\",\"to\":%u,\"kind\":\"kdbx\",\"before\":\"leave\",\"in\":false}", *o, t);
        ok(err(ask(u), "remote"), "nor is anything else done with it");
    }
    unsigned d = cand("Work/T.kdbx");
    char q[200];
    snprintf(q, sizeof q, "{\"op\":\"check\",\"to\":%u}", d);
    ok(good(ask(q)), "one chosen in the dialog, as always");
    vplace_set_alone(1);
    ok(good(ask(j)) && out >= 0, "and with the person alone, yes");
}

int main(void) {
    const char *t = test_home("vplaces-test");
    if (!t || !realpath(t, home)) return 1;
    test_fds();                                              /* first: no place of the table was used yet */
    test_offer();
    test_add();
    test_look();
    test_remove();
    test_folders();
    test_back();
    test_last_copies();
    test_no_identity();
    test_told();
    test_in_its_place();
    test_converted();
    test_bad();
    test_kills();
    test_protected();
    test_links();
    test_whose();
    test_late();
    test_watch();
    wipe();
    rmdir(home);
    printf("vplaces-test: %d/%d\n", total - fails, total);
    return fails ? 1 : 0;
}
