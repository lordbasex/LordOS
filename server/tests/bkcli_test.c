/* bkcli_test.c — the lordos-backup command's session channel (src/backup/bkcli.c): every verb and its fields, the
 * formatter against the parser, answers, the field rules against the engine's own (engine.c), the snapshots folder's
 * name parts, the home folder's paths, and a fuzz pass over random and mutated lines. Under ASan and UBSan. */
#include "../src/backup/bkcli.h"
#include "../src/backup/engine.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* parse a line given as a C string (copied: the parser works in place) */
static int parse(const char *s, BkCliReq *r) {
    static char buf[BKCLI_LINE_MAX + 16];
    size_t n = strlen(s);
    if (n > sizeof buf) return -9;
    memcpy(buf, s, n);
    return bkcli_req_parse(buf, n, r);
}

static void good(const char *s, int verb) {
    BkCliReq r;
    int rc = parse(s, &r);
    CHECK(rc == 0 && r.verb == verb, "should parse: %.80s", s);
}
static void bad(const char *s) {
    BkCliReq r;
    CHECK(parse(s, &r) != 0, "should be refused: %.80s", s);
}

/* which job and destination, and opening encrypted backups (docs/BACKUP-JOBS.md J9) */
#define AT "in\t9b1d22f7\t3f0a91c2\t"
static void test_at(void) {
    BkCliReq r;
    char cut[] = "in\t9b1d22f7\t\0f0a91c2\tnow\n";
    CHECK(bkcli_req_parse(cut, sizeof cut - 1, &r), "a NUL isn't a whole job");
    good("jobs\n", BKCLI_JOBS);
    good("now-all\n", BKCLI_NOW_ALL);
    CHECK(!parse(AT "now\n", &r) && r.verb == BKCLI_NOW && !strcmp(r.job, "9b1d22f7") && !strcmp(r.dest, "3f0a91c2"), "a job's destination");
    CHECK(!parse("in\t00000000\t\tnow\n", &r) && !strcmp(r.job, "00000000") && !r.dest[0], "a whole job");
    CHECK(!parse("now\n", &r) && !r.job[0] && !r.dest[0], "none");
    static const char *const yes[] = { "list", "ls\t2026-10-17-235959\tDocs", "stop", "pause", "resume", "lock", "delete\t2026-10-17-235959", "restore\t2026-10-17-235959\t0\t (r)\t\t",
                                       "unlock\t0\ta\tb", "open\tpassword\tp\t", "open\trecovery\tXK4RT" };
    for (size_t i = 0; i < sizeof yes / sizeof *yes; i++) { char l[256]; snprintf(l, sizeof l, AT "%s\n", yes[i]); CHECK(!parse(l, &r) && !strcmp(r.job, "9b1d22f7"), "%s", l); }
    CHECK(!parse(AT "open\tpassword\tpa\tss\n", &r) && !strcmp(r.path, "password") && !strcmp(r.pass, "pa\tss"), "what opens it");
    /* nothing that changes a job, a destination or how it opens can say which one, nor can what isn't about one */
    static const char *const no[] = { "dest\t/m", "dest\t", "interval\tdaily", "exclude-add\tA", "exclude-remove\tA", "battery\ton", "unlock\t1\tlong enough", "status", "config", "jobs", "now-all",
                                      "open-state\t4", "open-cancel\t4", AT "now", "open", "open\tpassword", "open\tpassword\t", "open\trecovery\t",
                                      "open\tkey", "open\tkey\t", "open\tkey\t1234", "open\tkey\t1234\t", "open\tboth\tp", "open\tboth\t1234\tp",   /* never with a security key */
                                      "open\tmake\tp", "open\t\tp", "open\tpassword\tp\x1b", "" };
    for (size_t i = 0; i < sizeof no / sizeof *no; i++) { char l[256]; snprintf(l, sizeof l, AT "%s\n", no[i]); bad(l); }
    bad("open\tpassword\tp\n");                 /* it says whose */
    bad("in\n"); bad("in\tnow\n"); bad("in\t9b1d22f7\tnow\n"); bad("in\t9b1d22f7\t\t\n"); bad("in\t\t\tnow\n"); bad("in\t\t3f0a91c2\tnow\n");
    bad("in\t9B1D22F7\t\tnow\n"); bad("in\t9b1d22f\t\tnow\n"); bad("in\t9b1d22f70\t\tnow\n"); bad("in\t9b1d22f7\t3f0a91c\tnow\n"); bad("in\t9b1d22f7\t3f0a91c20\tnow\n"); bad("in\tPersonal\t\tnow\n");
    CHECK(!parse("open-state\t7\n", &r) && r.op == 7 && !parse("open-cancel\t999999999\n", &r) && r.op == 999999999, "a question's number");
    bad("open-state\n"); bad("open-state\t\n"); bad("open-state\t0\n"); bad("open-state\t-1\n"); bad("open-state\t1000000000\n"); bad("open-state\t1x\n"); bad("open-state\t1\t2\n");
    char sec[BKCLI_SECRET_MAX + 2], l[BKCLI_SECRET_MAX + 64], out[sizeof l];
    memset(sec, 's', sizeof sec);
    for (int over = 0; over < 2; over++) {
        sec[BKCLI_SECRET_MAX + over] = 0;
        snprintf(l, sizeof l, AT "open\tpassword\t%s\n", sec);
        CHECK(!parse(l, &r) == !over, "the longest, and one more (%d)", over);
        sec[BKCLI_SECRET_MAX] = 's';
    }
    /* the formatter's are the parser's, and what it refuses leaves nothing of what was typed */
    BkCliReq q = { .verb = BKCLI_OPEN, .job = "9b1d22f7", .dest = "3f0a91c2", .path = "password", .pass = "pa\tss" };
    CHECK(bkcli_req_format(&q, out, sizeof out) && !strcmp(out, AT "open\tpassword\tpa\tss\n"), "%s", out);
    q.job[0] = 0;
    memset(out, 0, sizeof out);
    CHECK(!bkcli_req_format(&q, out, sizeof out) && !memmem(out, sizeof out, "ss", 2), "open without whose");
    q = (BkCliReq){ .verb = BKCLI_DEST, .job = "9b1d22f7", .path = "/m" };
    CHECK(!bkcli_req_format(&q, out, sizeof out), "a job's destination is never changed from here");
    for (int v = 1; bkcli_verb_name(v); v++) {
        q = (BkCliReq){ .verb = v, .id = "2026-10-17-235959", .job = "9b1d22f7", .dest = "3f0a91c2", .suffix = " (r)", .path = "", .pass = "p", .rels = { "A" }, .nrels = 1, .op = 3 };
        if (v == BKCLI_OPEN) snprintf(q.path, sizeof q.path, "password");
        CHECK(!bkcli_req_format(&q, out, sizeof out) == !bkcli_verb_at(v), "in … %s", bkcli_verb_name(v));
    }
}

static void test_verbs(void) {
    good("status\n", BKCLI_STATUS);
    good("config\n", BKCLI_CONFIG);
    good("list\n", BKCLI_LIST);
    good("now\n", BKCLI_NOW);
    good("stop\n", BKCLI_STOP);
    good("pause\n", BKCLI_PAUSE);
    good("resume\n", BKCLI_RESUME);
    good("lock\n", BKCLI_LOCK);
    bad("status");                      /* no newline */
    bad("status\n\n");
    bad("status\t\n");
    bad("status\tx\n");
    bad("STATUS\n");
    bad("stat\n");
    bad("statusx\n");
    bad(" status\n");
    bad("status \n");
    bad("\n");
    bad("");
    bad("run\n");
    bad("exec\t/bin/sh\n");
    bad("now\r\n");
    BkCliReq r;
    char nul[] = "status\0\n";
    CHECK(bkcli_req_parse(nul, 8, &r) != 0, "a NUL inside the line");
    char two[] = "list\nlist\n";
    CHECK(bkcli_req_parse(two, sizeof two - 1, &r) != 0, "two lines");
}

static void test_ls_delete(void) {
    BkCliReq r;
    CHECK(!parse("ls\t2026-11-29-101500\t\n", &r) && r.verb == BKCLI_LS && !strcmp(r.id, "2026-11-29-101500") && r.nrels == 1 && !strcmp(r.rels[0], ""), "ls top");
    CHECK(!parse("ls\t2026-11-29-101500\tDocuments/Notes y más\n", &r) && !strcmp(r.rels[0], "Documents/Notes y más"), "ls folder");
    good("ls\t2026-11-29-101500\t.config\n", BKCLI_LS);
    bad("ls\t2026-11-29-101500\n");
    bad("ls\t2026-11-29-101500\ta\tb\n");
    bad("ls\t2026-11-29-10150\t\n");
    bad("ls\t2026-11-29-1015000\t\n");
    bad("ls\t2026/11/29-101500\t\n");
    bad("ls\t../../etc\t\n");
    bad("ls\t2026-11-29-101500\t/etc\n");
    bad("ls\t2026-11-29-101500\t..\n");
    bad("ls\t2026-11-29-101500\ta/../b\n");
    bad("ls\t2026-11-29-101500\ta/./b\n");
    bad("ls\t2026-11-29-101500\ta//b\n");
    bad("ls\t2026-11-29-101500\ta/\n");
    bad("ls\t2026-11-29-101500\ta\x1b[31m\n");
    bad("ls\t2026-11-29-101500\ta\x7f\n");
    bad("ls\t2026-11-29-101500\ta\rb\n");
    CHECK(!parse("delete\t2026-11-29-101500\n", &r) && r.verb == BKCLI_DELETE && !strcmp(r.id, "2026-11-29-101500"), "delete");
    bad("delete\n");
    bad("delete\t\n");
    bad("delete\t2026-11-29-101500\tx\n");
    bad("delete\tlatest\n");
    bad("delete\t2026-11-29-10150a\n");
}

static void test_restore(void) {
    BkCliReq r;
    CHECK(!parse("restore\t2026-11-29-101500\t0\t (restored)\t\tDocuments/a.txt\tPictures\n", &r) && r.verb == BKCLI_RESTORE &&
          r.flag == 0 && r.nrels == 2 && !strcmp(r.rels[0], "Documents/a.txt") && !strcmp(r.rels[1], "Pictures") && !strcmp(r.suffix, " (restored)") &&
          !r.path[0], "restore two");
    CHECK(!parse("restore\t2026-11-29-101500\t1\t (restaurado)\t/home/x/Restored\t\n", &r) && r.flag == 1 && r.nrels == 1 && !r.rels[0][0] &&
          !strcmp(r.path, "/home/x/Restored"), "restore everything, replace, to");
    bad("restore\t2026-11-29-101500\t0\t (restored)\t\t\tPictures\n");      /* everything only alone */
    bad("restore\t2026-11-29-101500\t0\t (restored)\t\n");                  /* no item */
    bad("restore\t2026-11-29-101500\t3\t (restored)\t\ta\n");
    bad("restore\t2026-11-29-101500\tyes\t (restored)\t\ta\n");
    bad("restore\t2026-11-29-101500\t0\t\t\ta\n");                          /* empty suffix */
    bad("restore\t2026-11-29-101500\t0\t/x\t\ta\n");                        /* '/' in the suffix */
    bad("restore\t2026-11-29-101500\t0\tx\x01\t\ta\n");
    bad("restore\t2026-11-29-101500\t0\t (restored)\trelative/dir\ta\n");    /* to must be absolute */
    bad("restore\t2026-11-29-101500\t0\t (restored)\t/x\x1b\ta\n");
    bad("restore\t2026-11-29-101500\t0\t (restored)\t\t../a\n");
    bad("restore\t2026-11-29-101500\t0\t (restored)\t\t/etc/passwd\n");
    bad("restore\tx\t0\t (restored)\t\ta\n");
    {   /* suffix length */
        char s[400], suf[100];
        memset(suf, 'x', 79); suf[79] = 0;
        snprintf(s, sizeof s, "restore\t2026-11-29-101500\t0\t%s\t\ta\n", suf);
        good(s, BKCLI_RESTORE);
        memset(suf, 'x', 80); suf[80] = 0;
        snprintf(s, sizeof s, "restore\t2026-11-29-101500\t0\t%s\t\ta\n", suf);
        bad(s);
    }
    {   /* 64 items, not 65 */
        static char s[BKCLI_LINE_MAX];
        size_t o = (size_t)snprintf(s, sizeof s, "restore\t2026-11-29-101500\t0\t (restored)\t");
        for (int i = 0; i < 64; i++) o += (size_t)snprintf(s + o, sizeof s - o, "\tf%d", i);
        snprintf(s + o, sizeof s - o, "\n");
        CHECK(!parse(s, &r) && r.nrels == 64 && !strcmp(r.rels[63], "f63"), "64 items");
        s[o] = 0;
        snprintf(s + o, sizeof s - o, "\tf64\n");
        bad(s);
    }
    {   /* the longest item: BKCLI_REL_MAX - 1 bytes, 64 of them */
        static char s[BKCLI_LINE_MAX + 64], item[BKCLI_REL_MAX + 2];
        memset(item, 'a', BKCLI_REL_MAX - 1);
        item[BKCLI_REL_MAX - 1] = 0;
        size_t o = (size_t)snprintf(s, sizeof s, "restore\t2026-11-29-101500\t0\t (restored)\t");
        for (int i = 0; i < 64; i++) { s[o++] = '\t'; memcpy(s + o, item, BKCLI_REL_MAX - 1); o += BKCLI_REL_MAX - 1; }
        s[o++] = '\n';
        s[o] = 0;
        CHECK(o <= BKCLI_LINE_MAX, "the longest restore fits BKCLI_LINE_MAX (%zu)", o);
        CHECK(!parse(s, &r) && r.nrels == 64, "the longest restore parses");
        item[BKCLI_REL_MAX - 1] = 'a';
        item[BKCLI_REL_MAX] = 0;
        snprintf(s, sizeof s, "restore\t2026-11-29-101500\t0\t (restored)\t\t%s\n", item);
        bad(s);
    }
}

static void test_settings(void) {
    BkCliReq r;
    CHECK(!parse("dest\t/media/me/Disk\n", &r) && r.verb == BKCLI_DEST && !strcmp(r.path, "/media/me/Disk"), "dest");
    CHECK(!parse("dest\t\n", &r) && r.verb == BKCLI_DEST && !r.path[0], "dest cleared");
    bad("dest\n");
    bad("dest\tDisk\n");
    bad("dest\t/a\x1b\n");
    bad("dest\t/a\t/b\n");
    {
        static char s[BKCLI_PATH_MAX + 32], p[BKCLI_PATH_MAX + 2];
        p[0] = '/';
        memset(p + 1, 'd', BKCLI_PATH_MAX - 2);
        p[BKCLI_PATH_MAX - 1] = 0;
        snprintf(s, sizeof s, "dest\t%s\n", p);
        good(s, BKCLI_DEST);
        p[BKCLI_PATH_MAX - 1] = 'd';
        p[BKCLI_PATH_MAX] = 0;
        snprintf(s, sizeof s, "dest\t%s\n", p);
        bad(s);
    }
    for (int i = 0; i < 4; i++) {
        static const char *const w[] = { "hourly", "daily", "weekly", "manual" };
        char s[64];
        snprintf(s, sizeof s, "interval\t%s\n", w[i]);
        CHECK(!parse(s, &r) && r.verb == BKCLI_INTERVAL && !strcmp(r.path, w[i]), "interval %s", w[i]);
    }
    bad("interval\tyearly\n");
    bad("interval\tHourly\n");
    bad("interval\n");
    CHECK(!parse("exclude-add\tVideos/Large\n", &r) && r.verb == BKCLI_EXCL_ADD && !strcmp(r.rels[0], "Videos/Large"), "exclude-add");
    good("exclude-remove\tVideos/Large\n", BKCLI_EXCL_REMOVE);
    bad("exclude-add\t\n");
    bad("exclude-add\t/home/me\n");
    bad("exclude-add\t..\n");
    bad("exclude-add\n");
    {
        char s[400], e[300];
        memset(e, 'e', 255); e[255] = 0;
        snprintf(s, sizeof s, "exclude-add\t%s\n", e);
        good(s, BKCLI_EXCL_ADD);
        memset(e, 'e', 256); e[256] = 0;
        snprintf(s, sizeof s, "exclude-add\t%s\n", e);
        bad(s);
    }
    CHECK(!parse("restore\t2026-11-29-101500\t2\t (r)\t\tDocs\n", &r) && r.flag == 2 && r.nrels == 1, "a recovery");
    CHECK(parse("restore\t2026-11-29-101500\t2\t (r)\t/home/x/Out\tDocs\n", &r) && parse("restore\t2026-11-29-101500\t21\t (r)\t\tDocs\n", &r), "a recovery to a folder of the caller's: refused");
    CHECK(!parse("battery\ton\n", &r) && r.verb == BKCLI_BATTERY && r.flag == 1, "battery on");
    CHECK(!parse("battery\toff\n", &r) && r.flag == 0, "battery off");
    bad("battery\t1\n");
    bad("battery\n");
}

static void test_unlock(void) {
    BkCliReq r;
    CHECK(!parse("unlock\t0\tcorrect horse\n", &r) && r.verb == BKCLI_UNLOCK && r.flag == 0 && !strcmp(r.pass, "correct horse"), "unlock");
    CHECK(!parse("unlock\t1\ttab\tinside\n", &r) && r.flag == 1 && !strcmp(r.pass, "tab\tinside"), "a TAB in the passphrase");
    bad("unlock\n");
    bad("unlock\t0\n");
    bad("unlock\t0\t\n");
    bad("unlock\t2\tx\n");
    bad("unlock\tx\n");
    bad("unlock\t0\tbad\x01\n");
    bad("unlock\t0\tbad\rx\n");
    char s[400], p[300];
    memset(p, 'p', 255); p[255] = 0;
    snprintf(s, sizeof s, "unlock\t0\t%s\n", p);
    good(s, BKCLI_UNLOCK);
    memset(p, 'p', 256); p[256] = 0;
    snprintf(s, sizeof s, "unlock\t0\t%s\n", p);
    bad(s);
}

/* what format writes, parse takes back the same; and what format refuses, it never writes */
static void test_format(void) {
    static char line[BKCLI_LINE_MAX];
    BkCliReq q, back;
    memset(&q, 0, sizeof q);
    q.verb = BKCLI_RESTORE;
    snprintf(q.id, sizeof q.id, "2026-11-29-101500");
    q.flag = 1;
    snprintf(q.suffix, sizeof q.suffix, " (restaurado)");
    snprintf(q.path, sizeof q.path, "/home/me/Out");
    q.nrels = 2;
    q.rels[0] = "Documents/a.txt";
    q.rels[1] = "Pictures/Trip 2026";
    size_t n = bkcli_req_format(&q, line, sizeof line);
    CHECK(n > 0 && line[n - 1] == '\n', "restore formats");
    CHECK(n && !bkcli_req_parse(line, n, &back) && back.verb == BKCLI_RESTORE && back.flag == 1 && back.nrels == 2 &&
          !strcmp(back.rels[1], "Pictures/Trip 2026") && !strcmp(back.path, "/home/me/Out") && !strcmp(back.suffix, " (restaurado)"), "and parses back");
    q.rels[1] = "../etc";
    CHECK(!bkcli_req_format(&q, line, sizeof line), "a bad item is never written");
    q.rels[1] = "";
    CHECK(!bkcli_req_format(&q, line, sizeof line), "everything is never written with another item");
    q.rels[1] = "ok";
    snprintf(q.id, sizeof q.id, "latest");
    CHECK(!bkcli_req_format(&q, line, sizeof line), "a bad id is never written");
    memset(&q, 0, sizeof q);
    q.verb = BKCLI_UNLOCK;
    q.pass = "pass\nstatus";
    CHECK(!bkcli_req_format(&q, line, sizeof line), "a newline in the passphrase is never written");
    q.pass = "fine pass";
    n = bkcli_req_format(&q, line, sizeof line);
    CHECK(n == strlen("unlock\t0\tfine pass\n") && !memcmp(line, "unlock\t0\tfine pass\n", n), "unlock formats");
    CHECK(!bkcli_req_format(&q, line, 10), "too small a buffer");
    memset(&q, 0, sizeof q);
    q.verb = 999;
    CHECK(!bkcli_req_format(&q, line, sizeof line), "an unknown verb");
    q.verb = BKCLI_STATUS;
    n = bkcli_req_format(&q, line, sizeof line);
    CHECK(n == 7 && !memcmp(line, "status\n", 7), "status");
    for (int v = 1; v <= BKCLI_OPEN_CANCEL; v++) CHECK(bkcli_verb_name(v) != NULL, "verb %d has a name", v);
    CHECK(!bkcli_verb_name(0) && !bkcli_verb_name(BKCLI_OPEN_CANCEL + 1) && !bkcli_verb_name(-1), "no other verb");
}

static void test_answer(void) {
    char out[256];
    size_t n = bkcli_answer_format(BKCLI_OK, "{\"a\":1}", out, sizeof out);
    CHECK(n == 10 && !memcmp(out, "0 {\"a\":1}\n", 10), "ok answer");
    int code;
    const char *pl;
    CHECK(!bkcli_answer_parse(out, n, &code, &pl) && code == 0 && !strcmp(pl, "{\"a\":1}"), "parses back");
    n = bkcli_answer_format(BKCLI_FAILED, "two\nlines\x1b", out, sizeof out);
    CHECK(n && !memchr(out, '\x1b', n) && !memchr(out, '\n', n - 1), "controls become spaces");
    CHECK(!bkcli_answer_format(10, "", out, sizeof out) && !bkcli_answer_format(-1, "", out, sizeof out), "one digit");
    CHECK(!bkcli_answer_format(0, "0123456789", out, 12), "too small");
    n = bkcli_answer_format(BKCLI_USAGE, NULL, out, sizeof out);
    CHECK(n == 3 && !memcmp(out, "2 \n", 3), "empty");
    char a1[] = "0x\n", a2[] = "0 x", a3[] = "x x\n", a4[] = "0 a\nb\n", a5[] = "\n";
    CHECK(bkcli_answer_parse(a1, 3, &code, &pl), "no space");
    CHECK(bkcli_answer_parse(a2, 3, &code, &pl), "no newline");
    CHECK(bkcli_answer_parse(a3, 4, &code, &pl), "no digit");
    CHECK(bkcli_answer_parse(a4, 6, &code, &pl), "two lines");
    CHECK(bkcli_answer_parse(a5, 1, &code, &pl), "too short");
}

/* the rules agree with the engine's (what the command lets through, lord-server's engine would take) */
static void test_rules(void) {
    static const char *const ids[] = { "2026-11-29-101500", "0000-00-00-000000", "2026-11-29-10150", "2026-11-29-1015000", "2026-11-29 101500",
                                       "2026-11-29-10150x", "9999-12-31-235959", "2026-02-29-101500", "2028-02-29-101500", "2100-02-29-000000", "2000-02-29-000000",
                                       "1970-01-01-000000", "1969-12-31-235959", "3000-12-31-235959", "3001-01-01-000000", "2026-11-31-101500", "2026-00-10-101500", "2026-10-00-101500",
                                       "2026-11-29-240000", "2026-11-29-236000", "2026-11-29-235960", "", "latest", "../2026-11-29-1", NULL };
    for (int i = 0; ids[i]; i++) CHECK(!!bkcli_id_valid(ids[i]) == !!bk_id_valid(ids[i]), "id rule agrees: %s", ids[i]);
    static const char *const rels[] = { "", "a", "a/b", "a/b/c.txt", ".config", "..a", "a..", "/a", "a/", "a//b", "./a", "a/.", "..", "a/../b", "a\tb",
                                        "a\nb", "a\x7f", "ñandú/ü", " spaced ", NULL };
    for (int i = 0; rels[i]; i++) CHECK(!!bkcli_rel_valid(rels[i]) == !!bk_rel_valid(rels[i]), "rel rule agrees: %s", rels[i]);
    {
        static char longrel[BKCLI_REL_MAX + 4];
        memset(longrel, 'a', BKCLI_REL_MAX - 1); longrel[BKCLI_REL_MAX - 1] = 0;
        CHECK(bkcli_rel_valid(longrel) && bk_rel_valid(longrel), "the longest rel both take");
        longrel[BKCLI_REL_MAX - 1] = 'a'; longrel[BKCLI_REL_MAX] = 0;
        CHECK(!bkcli_rel_valid(longrel) && !bk_rel_valid(longrel), "one more: neither");
    }
    /* random bytes: the id and rel rules agree with the engine's on every one */
    srand(7);
    char s[64];
    for (int k = 0; k < 200000; k++) {
        int n = rand() % 20;
        for (int i = 0; i < n; i++) {
            int c = rand() % 8;
            s[i] = c == 0 ? '/' : c == 1 ? '.' : c == 2 ? '-' : c == 3 ? (char)('0' + rand() % 10) : c == 4 ? (char)(rand() % 256 ? rand() % 256 : 1) : 'a';
        }
        s[n] = 0;
        CHECK(!!bkcli_rel_valid(s) == !!bk_rel_valid(s), "random rel agrees");
        CHECK(!!bkcli_id_valid(s) == !!bk_id_valid(s), "random id agrees");
        snprintf(s, sizeof s, "%04d-%02d-%02d-%02d%02d%02d", 1960 + rand() % 1060, rand() % 14, rand() % 34, rand() % 25, rand() % 62, rand() % 62);
        CHECK(!!bkcli_id_valid(s) == !!bk_id_valid(s), "random date agrees: %s", s);
        if (fails > 20) return;
    }
    CHECK(bkcli_abs_valid("/") && bkcli_abs_valid("/media/me/Disk 2") && !bkcli_abs_valid("media") && !bkcli_abs_valid("") &&
          !bkcli_abs_valid("/a\nb") && !bkcli_abs_valid(NULL), "absolute paths");
    CHECK(bkcli_suffix_valid(" (restored)") && bkcli_suffix_valid(" (restaurado)") && !bkcli_suffix_valid("") && !bkcli_suffix_valid("a/b") &&
          !bkcli_suffix_valid("a\tb"), "suffixes");
}

static void test_names(void) {
    char o[64];
    bkcli_host_part("my-PC.local", o, sizeof o);
    CHECK(!strcmp(o, "my-PC_local"), "host: %s", o);
    bkcli_user_part("Ana.B", o, sizeof o);
    CHECK(!strcmp(o, "_na__"), "user: %s", o);
    bkcli_user_part("ana_b-2", o, sizeof o);
    CHECK(!strcmp(o, "ana_b-2"), "user kept: %s", o);
    bkcli_user_part("José", o, sizeof o);
    CHECK(!strcmp(o, "_os__"), "user, capitals and UTF-8 bytes: %s", o);
    char lng[200];
    memset(lng, 'h', 199); lng[199] = 0;
    bkcli_host_part(lng, o, sizeof o);
    CHECK(strlen(o) == 63, "host cut to fit");
    bkcli_host_part(NULL, o, sizeof o);
    CHECK(!o[0], "no host");
}

static void test_user_rel(void) {
    char o[BKCLI_REL_MAX];
    const char *h = "/home/ana";
    CHECK(!bkcli_user_rel("Documents/a.txt", h, o, sizeof o) && !strcmp(o, "Documents/a.txt"), "relative");
    CHECK(!bkcli_user_rel("/home/ana/Documents/a.txt", h, o, sizeof o) && !strcmp(o, "Documents/a.txt"), "absolute");
    CHECK(!bkcli_user_rel("~/Pictures/", h, o, sizeof o) && !strcmp(o, "Pictures"), "~ and a trailing /");
    CHECK(!bkcli_user_rel("./a//b/./c", h, o, sizeof o) && !strcmp(o, "a/b/c"), "./ and //");
    CHECK(!bkcli_user_rel("/home/ana", h, o, sizeof o) && !o[0], "home itself");
    CHECK(!bkcli_user_rel("/home/ana/", "/home/ana/", o, sizeof o) && !o[0], "home with a trailing /");
    CHECK(!bkcli_user_rel("~", h, o, sizeof o) && !o[0], "~");
    CHECK(!bkcli_user_rel(".", h, o, sizeof o) && !o[0], ".");
    CHECK(!bkcli_user_rel("", h, o, sizeof o) && !o[0], "nothing");
    CHECK(bkcli_user_rel("/home/anabel/x", h, o, sizeof o), "another home that starts the same");
    CHECK(bkcli_user_rel("/etc/passwd", h, o, sizeof o), "outside");
    CHECK(bkcli_user_rel("../ana2/x", h, o, sizeof o), "..");
    CHECK(bkcli_user_rel("a/../../x", h, o, sizeof o), ".. inside");
    CHECK(bkcli_user_rel("~ana/x", h, o, sizeof o) == 0 && !strcmp(o, "~ana/x"), "~name is a name in home");
    CHECK(bkcli_user_rel("a\x1b", h, o, sizeof o), "a control character");
    char small[4];
    CHECK(bkcli_user_rel("abcdef", h, small, sizeof small), "too long for out");
}

/* whose terminal it is: by its control group */
static void test_group(void) {
    static const char S[] = "/system.slice/lordos.service/lordos-session-1000";
    static const struct { const char *mine, *its; int in; } v[] = {
        { "/server", "/lordos-net-terminal.scope", 1 }, { "/server", "/server", 1 }, { "/server", "/app-lordos-code.scope/x", 1 }, { "/server", "", 1 }, { "/server", "0/x", 0 }, { "", "/x", 1 },
    };
    char a[200], b[200];
    for (size_t i = 0; i < sizeof v / sizeof *v; i++) { snprintf(a, sizeof a, "%s%s", S, v[i].mine); snprintf(b, sizeof b, "%s%s", S, v[i].its); CHECK(bkcli_same_session(a, b) == v[i].in, "%s, %s", a, b); }
    snprintf(a, sizeof a, "%s/server", S);
    static const char *const no[] = { "/user.slice/user-1000.slice/session-12.scope", "/user.slice/user-1000.slice/user@1000.service/app.slice/x.service", "/system.slice/ssh.service", "/system.slice/lordos.service",
                                      "/system.slice/lordos.service/lordos-session-1001/x", "/", "", "/server", "/x/system.slice/lordos.service/lordos-session-1000/x" };
    for (size_t i = 0; i < sizeof no / sizeof *no; i++) CHECK(!bkcli_same_session(a, no[i]), "%s", no[i]);
    CHECK(!bkcli_same_session("", "/x") && !bkcli_same_session("/", "/x") && !bkcli_same_session("/server", "/x") && !bkcli_same_session("", ""), "its own isn't known: nobody's");
}

/* random lines and mutations of good ones: never a crash (ASan), and whatever parses formats back to the same line */
static void test_fuzz(void) {
    static const char *const seeds[] = {
        "status\n", "ls\t2026-11-29-101500\tDocuments\n", "delete\t2026-11-29-101500\n",
        "restore\t2026-11-29-101500\t1\t (restored)\t/home/x\ta\tb/c\n", "dest\t/media/x\n", "interval\tdaily\n",
        "exclude-add\tVideos\n", "battery\toff\n", "unlock\t1\tsecret pass\n",
        AT "restore\t2026-11-29-101500\t1\t (r)\t/home/x\ta\tb/c\n", AT "open\tpassword\tpa\tss\n", AT "open\trecovery\tXK4RT\n", "in\t00000000\t\tnow\n", "open-state\t12\n", "now-all\n",
    };
    static char buf[512], again[BKCLI_LINE_MAX];
    srand(11);
    int parsed = 0;
    for (int k = 0; k < 300000; k++) {
        size_t n;
        if (k % 3 == 0) {
            n = (size_t)(rand() % 64) + 1;
            for (size_t i = 0; i < n; i++) buf[i] = (char)(rand() % 4 ? "abcdefgilnoprstuvwxy-\t/.012"[rand() % 28] : rand() % 256);
        } else {
            const char *s = seeds[rand() % (int)(sizeof seeds / sizeof seeds[0])];
            n = strlen(s);
            memcpy(buf, s, n);
            int muts = 1 + rand() % 3;
            for (int m = 0; m < muts; m++) {
                int op = rand() % 3;
                size_t at = (size_t)rand() % n;
                if (op == 0) buf[at] = (char)(rand() % 256);
                else if (op == 1 && n + 1 < sizeof buf) { memmove(buf + at + 1, buf + at, n - at); buf[at] = (char)"\t/.\n\0a"[rand() % 6]; n++; }
                else if (n > 1) { memmove(buf + at, buf + at + 1, n - at - 1); n--; }
            }
        }
        BkCliReq r;
        static char work[512];
        memcpy(work, buf, n);
        if (bkcli_req_parse(work, n, &r)) continue;
        parsed++;
        /* what parsed must format back to exactly the same bytes */
        size_t m = bkcli_req_format(&r, again, sizeof again);
        CHECK(m == n && !memcmp(again, buf, n), "round trip: %.*s", (int)n, buf);
        CHECK(memchr(buf, '\n', n) == buf + n - 1, "one line");
        if (fails > 20) return;
    }
    printf("fuzz: %d of 300000 lines parsed, all formatted back the same\n", parsed);
}

int main(void) {
    test_verbs();
    test_at();
    test_group();
    test_ls_delete();
    test_restore();
    test_settings();
    test_unlock();
    test_format();
    test_answer();
    test_rules();
    test_names();
    test_user_rel();
    test_fuzz();
    printf("bkcli: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
