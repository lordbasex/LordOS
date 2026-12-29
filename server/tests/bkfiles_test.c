/* bkfiles_test.c — the key set's files (src/backup/bkfiles.c): every step of a change fails, in four ways, on this computer and on a disk, and there is always a
 * whole one; another computer's stay; names, links and what isn't one of ours. The files are only as bkset.c writes their open part: nothing is opened here. */
#include "backup/bkfiles.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int fails, checks;
#define CHECK(ok, ...) do { checks++; if (!(ok)) { fails++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)
static int at, now, once, how, reads, only_reads;  /* reads: reading fails too, as another step; only_reads: nothing else does */
static int step(const char *what) {
    const int r = !strcmp(what, "read");
    if (r ? !reads : only_reads) return 0;
    now++; return at && (once ? now == at : now >= at) ? how : 0; }

static BkfSet make(uint32_t n, int who) {       /* who: what tells one of the same number from another */
    char t[700];
    BkfSet s;
    int k = snprintf(t, sizeof t, "{\"lordosBackupKeys\":1,\"set\":\"000102030405060708090a0b0c0d0e0f\",\"n\":%u,\"public\":\"%c%.42s=\",\"argon2id\":{\"kib\":65536,\"passes\":3,\"salt\":\"x\"},"
                     "\"ways\":[{\"kind\":\"both\",\"pin\":true},{\"kind\":\"both\",\"pin\":false},{\"kind\":\"recovery\"}],\"sealed\":\"%d\"}", n, 'A' + who, "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA", who);
    CHECK(!bkf_peek(t, (size_t)k, &s), "a set");
    return s;
}
static BkfMine mine(uint32_t n, int who) {
    BkfMine m;
    memset(&m, 0, sizeof m);
    m.s = make(n, who);
    memset(m.seed, 7, 32);
    m.nsigners = 1;
    memset(m.signer[0].pub, 9, 32);
    snprintf(m.signer[0].name, BKF_NAME, "una \"PC\" ñ");
    m.nnames = 3;
    m.name[1].added = -1;
    m.ngone = 2; strcpy(m.gone[0], "La \"de\" ñ"); strcpy(m.gone[1], "otra");
    snprintf(m.name[0].name, BKF_NAME, "Azul %u", n);
    m.made = 1234;
    return m;
}
static void empty(const char *d) { char c[600]; snprintf(c, sizeof c, "find '%s' -mindepth 1 -delete", d); if (system(c)) {} }
static int files(int dir) { BkfSet v[BKF_FILES]; int n = bkf_list(dir, v, BKF_FILES); for (int i = 0; i < n; i++) bkf_free(&v[i]); return n; }
static uint32_t top_of(int dir) { BkfSet v[BKF_FILES]; int n = bkf_list(dir, v, BKF_FILES); uint32_t r = n > 0 ? v[0].n : 0; for (int i = 0; i < n; i++) bkf_free(&v[i]); return r; }
static int count(const char *d, const char *like) { char c[700]; snprintf(c, sizeof c, "find '%s' -name '%s' | wc -l", d, like); FILE *f = popen(c, "r"); int n = -1; if (f) { if (fscanf(f, "%d", &n) != 1) n = -1; pclose(f); } return n; }

static void write_as(const char *d, const char *name, const char *p, size_t n) { char at_[200]; snprintf(at_, sizeof at_, "%s/%s", d, name); FILE *f = fopen(at_, "w"); if (f) { fwrite(p, 1, n, f); fclose(f); } }
static char *whole_of(const char *d, const char *name) { char p[300]; snprintf(p, sizeof p, "%s/%s", d, name); FILE *f = fopen(p, "r"); char *t = f ? calloc(1, 65536) : NULL; if (t && fread(t, 1, 65535, f)) {} if (f) fclose(f); return t; }
/* names, times and contents */
static char *print(const char *d) { char c[600], *t = calloc(1, 200); snprintf(c, sizeof c, "cd '%s' && { find . -printf '%%P %%s %%T@ %%C@\\n' | sort; find . -type f | sort | xargs sha256sum; } | sha256sum", d); FILE *f = popen(c, "r"); if (f) { if (t && fread(t, 1, 199, f)) {} pclose(f); } return t; }
static int is_here(int dir, const BkfSet *s) { BkfSet v[BKF_FILES]; int n = bkf_list(dir, v, BKF_FILES), r = 0; for (int i = 0; i < n; i++) { r |= v[i].len == s->len && !memcmp(v[i].text, s->text, s->len); bkf_free(&v[i]); } return r; }
/* what a cut left half written goes the next time, whatever its number; what isn't ours stays */
static void parts(const char *D, int disk) {
    empty(D);
    BkfMine m = mine(5, 0);
    int o;
    write_as(D, ".part-keys-3.json", "{", 1);
    write_as(D, ".part-keys-5.json", "", 0);
    write_as(D, ".part-keys-4-0011aabb.json", "x", 1);
    write_as(D, ".part-other", "x", 1);
    CHECK(!bkf_put(disk, &m.s, bkf_had, &m, &o) && count(D, ".part-keys*") == 0 && count(D, ".part-other") == 1 && top_of(disk) == 5, "half written ones");
    write_as(D, ".part-keys-3.json", "{", 1);
    CHECK(!bkf_put(disk, &m.s, bkf_had, &m, &o) && count(D, ".part-keys*") == 0, "also when it was there");
    bkf_mine_free(&m);
    empty(D);
}
/* Whoever can write on the disk takes ours away and leaves something with a higher number: ours goes back beside it, every time, never over it, and a set that this
 * computer doesn't know is never answered as if all were right */
static void later(const char *D, int disk, const BkfMine *m, const BkfSet *theirs) {
    char *made = strdup(theirs->text), *n = strstr(made, "\"n\":5");
    n[4] = '9';                                                                 /* made up: the number is all it has */
    const struct { const char *what, *name, *text; size_t len; int r; } t[] = {
        { "nothing in its place", "note.txt", "", 0, 0 },
        { "one made up", "keys-9.json", made, theirs->len, BKF_LATER },
        { "one that was cut", "keys-9.json", made, theirs->len / 2, 0 },        /* it isn't a set, and it stays: it isn't ours to delete */
        { "an empty one", "keys-9.json", "", 0, 0 },
        { "one of another computer", "keys-5.json", theirs->text, theirs->len, BKF_LATER },
    };
    for (size_t i = 0; i < sizeof t / sizeof *t; i++) for (int had = 0; had < 2; had++) {
        int others = -1;
        empty(D);
        if (had) { CHECK(!bkf_put(disk, &m->s, bkf_had, (void *)(uintptr_t)m, NULL) && is_here(disk, &m->s), "ours was there"); empty(D); }
        write_as(D, t[i].name, t[i].text, t[i].len);
        for (int turn = 0; turn < 2; turn++) {
            int r = bkf_put(disk, &m->s, bkf_had, (void *)(uintptr_t)m, &others);
            CHECK(r == t[i].r && others == (t[i].r == BKF_LATER), "%s: %d, %d others", t[i].what, r, others);
            CHECK(is_here(disk, &m->s), "%s: ours isn't there", t[i].what);
            CHECK(count(D, "*") == 3 && count(D, t[i].name) == 1, "%s: what was there stays", t[i].what);
        }
    }
    free(made);
}

int main(void) {
    char T[] = "/tmp/lordos-bkfiles-XXXXXX", D[64], L[64], sub[128];
    static const char SET[] = "000102030405060708090a0b0c0d0e0f";
    if (!mkdtemp(T)) return 2;
    snprintf(D, sizeof D, "%s/disk", T);
    snprintf(L, sizeof L, "%s/here", T);
    mkdir(D, 0700);
    mkdir(L, 0700);
    snprintf(sub, sizeof sub, "%s/%s", L, SET);
    int disk = open(D, O_RDONLY | O_DIRECTORY), here = open(L, O_RDONLY | O_DIRECTORY), others, dir;
    bkf_step = step;

    /* what is read */
    BkfSet s = make(3, 0), x;
    CHECK(s.n == 3 && s.mode == BKF_BOTH && s.nw == 3 && s.w[0].pin && !s.w[1].pin && s.w[2].kind == BKF_RECOVERY, "the open part");
    static const char *const bad[] = { "", "{}", "[]", "{\"lordosBackupKeys\":2}", "{\"lordosBackupKeys\":1,\"set\":\"00\",\"n\":1}",
        "{\"lordosBackupKeys\":1,\"set\":\"000102030405060708090a0b0c0d0e0f\",\"n\":0,\"public\":\"AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=\",\"ways\":[{\"kind\":\"key\"}],\"sealed\":\"\"}",
        "{\"lordosBackupKeys\":1,\"set\":\"000102030405060708090a0b0c0d0e0f\",\"n\":1.5,\"public\":\"AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=\",\"ways\":[{\"kind\":\"key\"}],\"sealed\":\"\"}",
        "{\"lordosBackupKeys\":1,\"set\":\"000102030405060708090a0b0c0d0e0f\",\"n\":1,\"public\":\"AAA\",\"ways\":[{\"kind\":\"key\"}],\"sealed\":\"\"}",
        "{\"lordosBackupKeys\":1,\"set\":\"000102030405060708090a0b0c0d0e0f\",\"n\":1,\"public\":\"AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=\",\"ways\":[{\"kind\":\"key\"},{\"kind\":\"both\"}],\"sealed\":\"\"}",
        "{\"lordosBackupKeys\":1,\"set\":\"000102030405060708090a0b0c0d0e0f\",\"n\":1,\"public\":\"AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=\",\"ways\":[],\"sealed\":\"\"}" };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) { int r = bkf_peek(bad[i], strlen(bad[i]), &x); CHECK(r, "taken: %s", bad[i]); if (!r) bkf_free(&x); }
    for (size_t i = 0; i < s.len; i++) if (!bkf_peek(s.text, i, &x)) { CHECK(0, "cut at %zu", i); bkf_free(&x); }

    /* a disk: put, again, and what there was before goes */
    BkfMine m = mine(3, 0);
    CHECK(!bkf_put(disk, &m.s, bkf_had, &m, &others) && !others && top_of(disk) == 3, "put");
    CHECK(!bkf_put(disk, &m.s, bkf_had, &m, &others) && files(disk) == 1, "again");
    BkfMine m4 = mine(4, 1);
    m4.had = malloc(32); m4.nhad = 1;
    memcpy(m4.had[0], m.s.sha, 32);
    CHECK(!bkf_put(disk, &m4.s, bkf_had, &m4, &others) && !others && files(disk) == 1 && top_of(disk) == 4, "a change");
    /* another computer's, later: it stays, and the one it took away isn't put back */
    BkfSet o5 = make(5, 2), o4 = make(4, 3), o3 = make(3, 4);
    BkfMine none = mine(1, 9);
    empty(D);
    CHECK(!bkf_put(disk, &o5, bkf_had, &none, &others) && files(disk) == 1, "theirs");
    CHECK(bkf_put(disk, &m4.s, bkf_had, &m4, &others) == BKF_LATER && others == 1 && files(disk) == 2 && top_of(disk) == 5, "it is told, and ours is beside it");
    parts(D, disk);
    later(D, disk, &m4, &o5);
    /* two of the same number */
    empty(D);
    CHECK(!bkf_put(disk, &o4, bkf_had, &none, &others) && bkf_put(disk, &m4.s, bkf_had, &m4, &others) == BKF_LATER && others == 1 && files(disk) == 2 && count(D, "keys-4-????????.json") == 1, "of the same number");
    CHECK(bkf_put(disk, &m4.s, bkf_had, &m4, &others) == BKF_LATER && files(disk) == 2, "and again");
    CHECK(bkf_put(disk, &o3, bkf_had, &none, &others) == BKF_LATER && others == 2 && files(disk) == 3, "a lower one that isn't known stays");
    /* one of another set: nothing is written */
    empty(D);
    char *t = strdup(s.text);
    t[strstr(t, "0001") - t + 1] = '9';
    CHECK(!bkf_peek(t, s.len, &x) && !bkf_put(disk, &x, bkf_had, &none, &others), "another set");
    bkf_free(&x);
    free(t);
    CHECK(bkf_put(disk, &m.s, bkf_had, &m, &others) == -2 && files(disk) == 1, "another set's folder");
    /* names and what isn't a file */
    empty(D);
    char p[200];
    static const char *const names[] = { "keys-3.json", "keys-03.json", "keys-3.json.bak", "keys--3.json", "keys-4.json", "keys-3-1234567.json", "keys-3-ABCDEF01.json", "keys-3-abcdef01.json", "keys-99999999999.json" };
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) { snprintf(p, sizeof p, "%s/%s", D, names[i]); FILE *f = fopen(p, "w"); if (f) { fwrite(s.text, 1, s.len, f); fclose(f); } }
    CHECK(files(disk) == 2, "names: %d", files(disk));                    /* the first, and the one with a hash that looks right */
    empty(D);
    snprintf(p, sizeof p, "%s/away", T);
    FILE *f = fopen(p, "w"); if (f) { fwrite(s.text, 1, s.len, f); fclose(f); }
    char q[200]; snprintf(q, sizeof q, "%s/keys-3.json", D);
    CHECK(!symlink(p, q) && files(disk) == 0, "a link isn't one");
    CHECK(!bkf_put(disk, &m.s, bkf_had, &m, &others) && files(disk) == 1 && count(D, "keys-3-*") == 1, "and isn't written through");

    /* each step of a change on a disk fails: 0 the power, 1 once, 2 no room from there on, 3 no room once */
    int steps = 0;
    for (int mode = 0; mode < 4; mode++) for (int i = 1; !i || i <= (steps ? steps : 99); i++) {
        empty(D);
        at = 0;
        CHECK(!bkf_put(disk, &m.s, bkf_had, &m, NULL), "before");
        now = 0; at = i; once = mode & 1; how = mode < 2 ? EIO : ENOSPC;
        int r = bkf_put(disk, &m4.s, bkf_had, &m4, &others);
        if (!steps && now < i) { steps = i - 1; at = 0; break; }
        at = 0;
        CHECK(files(disk) >= 1 && (top_of(disk) == 3 || top_of(disk) == 4), "mode %d, step %d: there is one", mode, i);
        CHECK(r || (top_of(disk) == 4 && files(disk) == 1), "mode %d, step %d: it said it was done", mode, i);
        CHECK(!bkf_put(disk, &m4.s, bkf_had, &m4, &others) && files(disk) == 1 && top_of(disk) == 4 && !count(D, ".part*"), "mode %d, step %d: the next time", mode, i);
    }
    printf("  a change on a disk: %d steps, each failed in four ways\n", steps);

    /* this computer's copy */
    BkfMine g;
    CHECK(bkf_mine_load(here, SET, &g), "none yet");
    CHECK(!bkf_mine_save(here, &m), "the first: %s", strerror(errno));
    CHECK(!bkf_mine_load(here, SET, &g) && g.s.n == 3 && g.nsigners == 1 && !strcmp(g.signer[0].name, "una \"PC\" ñ") && g.nnames == 3 && !strcmp(g.name[0].name, "Azul 3") && g.name[1].added == -1 && g.ngone == 2 && !strcmp(g.gone[0], "La \"de\" ñ") && !strcmp(g.gone[1], "otra") && g.made == 1234 && !memcmp(g.seed, m.seed, 32), "read");
    bkf_mine_free(&g);
    CHECK(count(sub, "*") == 4, "sign, known.json and one file: %d", count(sub, "*"));
    struct stat st;
    snprintf(p, sizeof p, "%s/sign", sub);
    CHECK(!stat(p, &st) && (st.st_mode & 0777) == 0600 && !stat(sub, &st) && (st.st_mode & 0777) == 0700, "nobody else's");
    int first = 0, failed_[2] = { 0 }, done_[2] = { 0 };
    for (int what = 0; what < 2; what++) for (int mode = 0; mode < 4; mode++) for (int i = 1; i < 99; i++) {
        /* 0: the first one of all; 1: a change */
        empty(L);
        at = 0;
        if (what) CHECK(!bkf_mine_save(here, &m), "before");
        BkfMine w = mine(what ? 4 : 3, what);
        now = 0; at = i; once = mode & 1; how = mode < 2 ? EIO : ENOSPC;
        int r = bkf_mine_save(here, &w), end = now < i;
        at = 0;
        int l = bkf_mine_load(here, SET, &g);
        if (what) {
            CHECK(!l && (g.s.n == 3 || g.s.n == 4) && g.nsigners == 1, "a change, mode %d, step %d: there is one", mode, i);
            CHECK(l || g.nnames == 0 || !strcmp(g.name[0].name, g.s.n == 3 ? "Azul 3" : "Azul 4"), "a change, mode %d, step %d: whose names are these?", mode, i);
            CHECK(l || g.s.n == 3 || bkf_had(&g, m.s.sha), "a change, mode %d, step %d: the one before is remembered", mode, i);
        } else CHECK(r || !l, "the first, mode %d, step %d: it said it was done", mode, i);
        CHECK(l || r || g.s.n == w.s.n, "mode %d, step %d: it said it was done", mode, i);
        /* told as failed, it didn't happen: neither now nor after a restart */
        CHECK(!r || (what ? !l && g.s.n == 3 && !memcmp(g.s.sha, m.s.sha, 32) : l != 0), "%s, mode %d, step %d: it said that nothing was changed", what ? "a change" : "the first", mode, i);
        if (r) failed_[what]++; else if (!end) done_[what]++;
        if (!l) bkf_mine_free(&g);
        CHECK(!bkf_mine_save(here, &w), "mode %d, step %d: the next time: %s", mode, i, strerror(errno));
        CHECK(!bkf_mine_load(here, SET, &g) && g.s.n == w.s.n && g.nnames == 3 && count(sub, "keys-*") == 1 && !count(sub, ".part*"), "mode %d, step %d: and it is right", mode, i);
        bkf_mine_free(&g);
        bkf_mine_free(&w);
        if (end) { if (!mode) { printf("  %s on this computer: %d steps\n", what ? "a change" : "the first", i - 1); first += i; } break; }
    }
    CHECK(first > 10, "steps");
    /* the same when reading fails too: then it may not be known which one counts, and that has its own answer */
    int unsure = 0;
    reads = 1;
    for (int mode = 0; mode < 4; mode++) for (int i = 1; i < 199; i++) {
        empty(L);
        at = 0;
        CHECK(!bkf_mine_save(here, &m), "before");
        BkfMine w = mine(4, 1);
        now = 0; at = i; once = mode & 1; how = mode < 2 ? EIO : ENOSPC;
        int r = bkf_mine_save(here, &w), end = now < i;
        at = 0;
        CHECK(!bkf_mine_load(here, SET, &g) && (r == -2 || g.s.n == (r ? 3 : 4)) && !memcmp(g.seed, m.seed, 32), "also reading, mode %d, step %d: answered %d, and there is %u", mode, i, r, g.s.n);
        CHECK(g.s.n == 3 || bkf_had(&g, m.s.sha) || g.partial, "also reading, mode %d, step %d: the one before is remembered", mode, i);
        unsure += r == -2;
        bkf_mine_free(&g);
        bkf_mine_free(&w);
        if (end) break;
    }
    CHECK(unsure, "sometimes it isn't known");
    printf("  and it isn't known which counts, when nothing can be read or deleted any more: %d\n", unsure);
    /* loading: what can't be read now isn't damaged. Nothing is written, and the next time it is all there */
    only_reads = 1;
    BkfMine six = mine(3, 0);
    for (int k = 0; k < 6; k++) { uint8_t (*p_)[32] = realloc(six.had, 32 * (size_t)(six.nhad + 1)); if (!p_) return 2; six.had = p_; memset(six.had[six.nhad++], 0x40 + k, 32); }
    int nreads = 0;
    for (int mode = 0; mode < 2; mode++) for (int i = 1; i < 99; i++) {
        empty(L);
        at = 0;
        CHECK(!bkf_mine_save(here, &six), "six before it");
        char *was = print(sub);
        now = 0; at = i; once = mode; how = mode ? ENOMEM : EIO;
        int r = bkf_mine_load(here, SET, &g), end = now < i;
        at = 0;
        char *is = print(sub);
        CHECK(end ? !r : r == BKF_UNREAD, "read %d fails: %d", i, r);
        CHECK(!strcmp(was, is), "read %d fails: nothing is written", i);
        if (!r) bkf_mine_free(&g);
        BkfMine rest;
        memset(&rest, 0, sizeof rest);
        now = 0; at = i;
        r = bkf_mine_rest(here, SET, &rest);
        CHECK(now < i ? !r && rest.nhad == 6 : r == BKF_UNREAD, "nor for who begins again: %d, %d", r, rest.nhad);
        at = 0;
        bkf_mine_free(&rest);
        free(is);
        is = print(sub);
        CHECK(!strcmp(was, is), "read %d fails, for who begins again: nothing is written", i);
        CHECK(!bkf_mine_load(here, SET, &g) && !g.partial && g.nhad == 6, "and the next time it is all there: %d", g.nhad);
        bkf_mine_free(&g);
        /* nor is another signing key written over one that couldn't be read */
        BkfMine w = mine(4, 1);
        now = 0; at = i;
        r = bkf_mine_save(here, &w);
        at = 0;
        CHECK(!bkf_mine_load(here, SET, &g) && !memcmp(g.seed, m.seed, 32), "saving over it: %d", r);
        bkf_mine_free(&g);
        bkf_mine_free(&w);
        free(was); free(is);
        if (end) break;
        nreads++;
    }
    reads = only_reads = 0;
    printf("  what can't be read isn't damaged: %d reads failed\n", nreads);
    /* damaged: cut at every length. The original stays beside it, what could be told of it is taken, and it says that it isn't all */
    empty(L);
    CHECK(!bkf_mine_save(here, &six), "six before it");
    snprintf(p, sizeof p, "%s/known.json", sub);
    size_t len = 0;
    char *text = NULL;
    FILE *kf = fopen(p, "r");
    if (kf) { text = calloc(1, 65536); len = text ? fread(text, 1, 65535, kf) : 0; fclose(kf); }
    int most = 0;
    for (size_t cut = 0; cut + 2 < len; cut += cut < 40 || cut > len - 440 ? 1 : 29) {
        empty(sub);
        CHECK(!rmdir(sub) && !bkf_mine_save(here, &six), "again");
        write_as(sub, "known.json", text, cut);
        CHECK(!bkf_mine_load(here, SET, &g) && g.partial && !g.nsigners && !g.nnames && g.s.n == 3 && g.nhad >= most, "cut at %zu: %d of 6", cut, g.nhad);
        for (int k = 0; k < g.nhad; k++) CHECK(g.had[k][0] == 0x40 + k, "cut at %zu: they are right", cut);
        most = g.nhad;
        bkf_mine_free(&g);
        char *d = whole_of(sub, "known.json.damaged");
        CHECK(d && strlen(d) == cut && !memcmp(d, text, cut) && count(sub, "known.json*") == 2, "cut at %zu: the damaged one is there, as it was", cut);
        free(d);
        CHECK(!bkf_mine_load(here, SET, &g) && g.partial && g.nhad == most && count(sub, "known.json*") == 2, "cut at %zu: and the next time it is right, and still says so", cut);
        bkf_mine_free(&g);
    }
    CHECK(most == 6, "%d were told", most);
    /* one in the middle isn't a hash any more: the others are */
    char *mid = strstr(text, "\"4242");
    if (mid) mid[3] = 'x';
    write_as(sub, "known.json", text, len);
    CHECK(mid && !bkf_mine_load(here, SET, &g) && g.partial && g.nhad == 5 && count(sub, "known.json.damaged-2") == 1, "a second one: the five that are right, and it has a name of its own: %d", g.nhad);
    bkf_mine_free(&g);
    /* cut or failing while it is mended: nothing of it is lost */
    for (int mode = 0; mode < 2; mode++) for (int i = 1; i < 40; i++) {
        empty(sub);
        CHECK(!rmdir(sub) && !bkf_mine_save(here, &six), "again");
        write_as(sub, "known.json", text, len);
        now = 0; at = i; once = mode; how = EIO;
        int r = bkf_mine_load(here, SET, &g), end = now < i;
        at = 0;
        CHECK(!r && g.partial && g.nhad == 5, "mending it, step %d fails: %d, %d", i, r, g.nhad);
        if (!r) bkf_mine_free(&g);
        CHECK(!bkf_mine_load(here, SET, &g) && g.partial && g.nhad == 5 && count(sub, "known.json.damaged*") == 1, "and the next time, step %d: %d, %d", i, g.nhad, count(sub, "known.json.damaged*"));
        bkf_mine_free(&g);
        if (end) break;
    }
    free(text);
    /* lost: there was one, because a set's first file goes after it */
    snprintf(p, sizeof p, "%s/known.json", sub);
    CHECK(!unlink(p) && !bkf_mine_load(here, SET, &g) && g.partial && !g.nhad, "without it");
    bkf_mine_free(&g);
    CHECK(!bkf_mine_load(here, SET, &g) && g.partial, "and it is remembered that it was lost");
    bkf_mine_free(&g);
    bkf_mine_free(&six);
    printf("  told as failed, and nothing changed: %d and %d; told as done although a step failed, and it is: %d and %d\n", failed_[0], failed_[1], done_[0], done_[1]);
    CHECK(failed_[0] && failed_[1], "some were told as failed");
    /* what another LordOS of this home did first isn't undone; and another signing key isn't taken for this one's */
    BkfMine w = mine(2, 5);
    CHECK(bkf_mine_save(here, &w) && errno == EEXIST, "an older one over a newer one");
    bkf_mine_free(&w);
    w = mine(5, 5);
    w.seed[0] = 1;
    CHECK(bkf_mine_save(here, &w) && errno == EEXIST, "another signing key");
    bkf_mine_free(&w);
    /* damaged ones: known.json is made again from the file when it is opened; with no key file the signing key is still there; without that one, nothing */
    empty(L);
    CHECK(!bkf_mine_save(here, &m), "from the beginning");
    snprintf(p, sizeof p, "%s/known.json", sub);
    CHECK(!truncate(p, 40) && !bkf_mine_load(here, SET, &g) && g.s.n == m.s.n && !g.nsigners && !g.nnames && g.partial && !memcmp(g.seed, m.seed, 32), "with known.json cut short");
    CHECK(!bkf_mine_save(here, &m) , "it is written again: %s", strerror(errno));
    bkf_mine_free(&g);
    CHECK(!bkf_mine_load(here, SET, &g) && g.nsigners == 1 && g.nnames == 3, "and it is right again");
    bkf_mine_free(&g);
    snprintf(p, sizeof p, "%s/keys-%u.json", sub, m.s.n);
    CHECK(!truncate(p, 100) && bkf_mine_load(here, SET, &g), "with its key file cut short");
    BkfMine rest;
    memset(&rest, 0, sizeof rest);
    CHECK(!bkf_mine_rest(here, SET, &rest) && !memcmp(rest.seed, m.seed, 32) && rest.partial, "its signing key is there");
    bkf_mine_free(&rest);
    CHECK(!bkf_mine_save(here, &m) && !bkf_mine_load(here, SET, &g) && g.s.n == m.s.n, "so it is saved again: %s", strerror(errno));
    bkf_mine_free(&g);
    snprintf(p, sizeof p, "%s/sign", sub);
    CHECK(!truncate(p, 7) && bkf_mine_load(here, SET, &g) && bkf_mine_rest(here, SET, &rest) == -1, "with its signing key cut short");
    snprintf(q, sizeof q, "%s.damaged-1", SET);
    CHECK(!bkf_mine_aside(here, SET, q) && bkf_mine_rest(here, SET, &rest) == 1 && !bkf_mine_save(here, &m) && !bkf_mine_load(here, SET, &g), "put aside, and another one there");
    bkf_mine_free(&g);
    dir = open(sub, O_RDONLY | O_DIRECTORY);
    CHECK(!unlinkat(dir, "sign", 0) && bkf_mine_load(here, SET, &g), "without its signing key it isn't one");
    close(dir);

    bkf_free(&s); bkf_free(&o3); bkf_free(&o4); bkf_free(&o5);
    bkf_mine_free(&m); bkf_mine_free(&m4); bkf_mine_free(&none);
    close(disk); close(here);
    empty(T);
    rmdir(T);
    printf("bkfiles-test: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
