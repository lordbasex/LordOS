/* handsaudit_test.c — the audit trail's store (src/hands/handsaudit.h): appending, the three streams, rotation by size
 * and age, what a crash loses, a torn last line, hostile bodies, the person's settings, clearing, and reading by pages.
 * Everything in a private folder made here. Run by its own Makefile rule (mk/hands.mk) under ASan and UBSan. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "../src/hands/handsaudit.h"

#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

static int passes, fails;
#define CHECK(c, ...) do { if (c) passes++; else { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static char dir[256];
static long long clock_ms = 1796284213482LL;        /* 2026-12-03T07:50:13.482Z */
static long long now_cb(void) { return clock_ms; }

static long size_of(const char *name) {
    char p[400];
    struct stat sb;
    snprintf(p, sizeof p, "%s/%s", dir, name);
    return stat(p, &sb) ? -1 : (long)sb.st_size;
}
static int mode_of(const char *name) {
    char p[400];
    struct stat sb;
    snprintf(p, sizeof p, "%s/%s", dir, name);
    return stat(p, &sb) ? -1 : (int)(sb.st_mode & 0777);
}
static char *slurp(const char *name) {
    char p[400];
    snprintf(p, sizeof p, "%s/%s", dir, name);
    FILE *f = fopen(p, "r");
    if (!f) return strdup("");
    static char b[1 << 20];
    size_t n = fread(b, 1, sizeof b - 1, f);
    fclose(f);
    b[n] = 0;
    return strdup(b);
}
static int count(const char *hay, const char *needle) {
    int n = 0;
    for (const char *p = hay; (p = strstr(p, needle)); p += strlen(needle)) n++;
    return n;
}
/* how many files of a stream there are, and their bytes */
static int files_of(const char *prefix, long *bytes) {
    DIR *d = opendir(dir);
    struct dirent *e;
    int n = 0;
    if (bytes) *bytes = 0;
    while (d && (e = readdir(d))) {
        size_t l = strlen(prefix);
        if (strncmp(e->d_name, prefix, l) || (e->d_name[l] != '.')) continue;
        if (strcmp(e->d_name + strlen(e->d_name) - 6, ".jsonl")) continue;
        n++;
        if (bytes) *bytes += size_of(e->d_name);
    }
    if (d) closedir(d);
    return n;
}
static void age(const char *name, long seconds_old) {
    char p[400];
    snprintf(p, sizeof p, "%s/%s", dir, name);
    struct timeval tv[2] = { { (time_t)(clock_ms / 1000) - seconds_old, 0 }, { (time_t)(clock_ms / 1000) - seconds_old, 0 } };
    utimes(p, tv);
}
static void wipe(void) {
    DIR *d = opendir(dir);
    struct dirent *e;
    while (d && (e = readdir(d))) { char p[600]; snprintf(p, sizeof p, "%s/%s", dir, e->d_name); unlink(p); }
    if (d) closedir(d);
}
/* every record of a stream through handsaudit_read, page by page */
static char *read_all(int stream, long long from, long long to, unsigned long long after, int *pages) {
    static char all[1 << 21];
    all[0] = 0;
    size_t k = 0;
    int seg = 0, done = 0, n = 0;
    long long off = 0;
    while (!done && n < 10000) {
        int ns = 0;
        long long no = 0;
        char *t = handsaudit_read(stream, seg, off, from, to, after, &ns, &no, &done);
        if (!t) break;
        size_t l = strlen(t);
        if (k + l + 1 < sizeof all) { memcpy(all + k, t, l + 1); k += l; }
        free(t);
        seg = ns; off = no;
        n++;
    }
    if (pages) *pages = n;
    return all;
}

int main(void) {
    snprintf(dir, sizeof dir, "/tmp/handsaudit-test-XXXXXX");
    if (!mkdtemp(dir)) { perror("mkdtemp"); return 1; }
    chmod(dir, 0700);
    HandsAuditTest t = { .acts_seg = 1 << 20, .reads_seg = 1 << 20, .control_seg = 1024, .floor_s = 86400, .now_ms = now_cb };

    /* ---- no store: every call is a no-op ---- */
    handsaudit_open(NULL, &t);
    CHECK(!handsaudit_ready() && handsaudit_append(HANDSAUDIT_ACTS, "\"type\":\"call\"") == 0, "no folder: no store, nothing written");
    handsaudit_open("relative/path", &t);
    CHECK(!handsaudit_ready(), "a relative folder is refused");

    /* ---- appending ---- */
    handsaudit_open(dir, &t);
    CHECK(handsaudit_ready(), "the store opens in its folder");
    unsigned long long s1 = handsaudit_append(HANDSAUDIT_ACTS, "\"type\":\"call\",\"call\":\"pointer\",\"result\":\"ok\"");
    clock_ms += 7;
    unsigned long long s2 = handsaudit_append(HANDSAUDIT_ACTS, "\"type\":\"person\",\"what\":\"on\"");
    CHECK(s1 == 1 && s2 == 2, "seq starts at 1 and grows by one (%llu, %llu)", s1, s2);
    char *a = slurp("audit.jsonl");
    CHECK(count(a, "\n") == 2 && !strncmp(a, "{\"v\":1,\"seq\":1,\"t\":1796284213482,\"ts\":\"2026-12-03T07:50:13.482Z\",\"session\":\"s", 76) &&
          strstr(a, "\",\"type\":\"call\",\"call\":\"pointer\",\"result\":\"ok\"}\n{\"v\":1,\"seq\":2,\"t\":1796284213489,\"ts\":\"2026-12-03T07:50:13.489Z\""),
          "a line: the head (schema, seq, ms, UTC with ms, session), then the body: %s", a);
    free(a);
    CHECK(mode_of("audit.jsonl") == 0600, "the file is 0600 (%o)", mode_of("audit.jsonl"));
    /* a body with raw control bytes and a line break: one line whatever came */
    handsaudit_append(HANDSAUDIT_ACTS, "\"type\":\"call\",\"name\":\"a\nb\rc\x1b[2J\x7f\"");
    a = slurp("audit.jsonl");
    CHECK(count(a, "\n") == 3 && strstr(a, "\"name\":\"a b c [2J \"}"), "control bytes in a body are replaced: one record, one line");
    free(a);
    {   /* a body that can't fit a line is dropped whole and counted */
        static char big[HANDSAUDIT_LINE + 100];
        memset(big, 'x', sizeof big - 1);
        HandsAuditInfo i;
        CHECK(handsaudit_append(HANDSAUDIT_ACTS, big) == 0, "a body longer than a line is not written");
        handsaudit_info(&i);
        CHECK(i.dropped == 1 && i.last_seq == 3, "it is counted, and takes no seq (%lu, %llu)", i.dropped, i.last_seq);
    }

    /* ---- looks are buffered; a crash loses at most the buffer, never an action ---- */
    for (int k = 0; k < 10; k++) handsaudit_append(HANDSAUDIT_READS, "\"type\":\"call\",\"call\":\"read\",\"result\":\"ok\"");
    CHECK(size_of("audit-reads.jsonl") <= 0 && handsaudit_timeout() >= 0 && handsaudit_timeout() <= HANDSAUDIT_BUF_MS, "ten looks wait in memory (and the loop is asked to wake within a second: %.0f ms)", handsaudit_timeout());
    clock_ms += HANDSAUDIT_BUF_MS + 1;
    handsaudit_tick();
    a = slurp("audit-reads.jsonl");
    CHECK(count(a, "\n") == 10 && handsaudit_timeout() < 0, "a second later they are written (%d)", count(a, "\n"));
    free(a);
    for (int k = 0; k < HANDSAUDIT_BUF_RECS + 5; k++) handsaudit_append(HANDSAUDIT_READS, "\"type\":\"call\",\"call\":\"find\",\"result\":\"ok\"");
    a = slurp("audit-reads.jsonl");
    CHECK(count(a, "\"find\"") == HANDSAUDIT_BUF_RECS, "the buffer is written when it holds %d looks (%d on disk)", HANDSAUDIT_BUF_RECS, count(a, "\"find\""));
    free(a);
    unsigned long long before_crash = handsaudit_append(HANDSAUDIT_ACTS, "\"type\":\"call\",\"call\":\"type\",\"result\":\"refused\",\"refusal\":\"policy\"");
    a = slurp("audit-reads.jsonl");
    CHECK(count(a, "\"find\"") == HANDSAUDIT_BUF_RECS + 5, "an action's record writes the looks that came before it first (%d)", count(a, "\"find\""));
    free(a);
    for (int k = 0; k < 20; k++) handsaudit_append(HANDSAUDIT_READS, "\"type\":\"call\",\"call\":\"shot\",\"result\":\"ok\"");
    unsigned long long refusal = handsaudit_append(HANDSAUDIT_ACTS, "\"type\":\"call\",\"call\":\"key\",\"result\":\"refused\",\"refusal\":\"password\"");
    for (int k = 0; k < 30; k++) handsaudit_append(HANDSAUDIT_READS, "\"type\":\"call\",\"call\":\"lost\",\"result\":\"ok\"");
    handsaudit_test_crash();                    /* lord-server dies here */
    handsaudit_open(dir, &t);
    a = slurp("audit.jsonl");
    char *rd = slurp("audit-reads.jsonl");
    CHECK(strstr(a, "\"refusal\":\"policy\"") && strstr(a, "\"refusal\":\"password\"") && refusal == before_crash + 21, "after a crash every action and refusal is in the file");
    CHECK(count(rd, "\"shot\"") == 20 && count(rd, "\"lost\"") == 0, "and at most the last buffer of looks is lost (30 here, never more than %d): %d kept, %d lost", HANDSAUDIT_BUF_RECS, count(rd, "\"shot\""), 30 - count(rd, "\"lost\""));
    free(a);
    free(rd);
    HandsAuditInfo info;
    handsaudit_info(&info);
    CHECK(info.last_seq == refusal, "the new session goes on from the last seq that reached a file (%llu, %llu)", info.last_seq, refusal);
    unsigned long long next = handsaudit_append(HANDSAUDIT_ACTS, "\"type\":\"person\",\"what\":\"on\"");
    CHECK(next == refusal + 1, "its first record is the next number");

    /* ---- a torn last line (the machine lost power in the middle of a write) ---- */
    {
        char p[400];
        snprintf(p, sizeof p, "%s/audit.jsonl", dir);
        FILE *f = fopen(p, "a");
        fputs("{\"v\":1,\"seq\":999,\"t\":17962842", f);
        fclose(f);
        handsaudit_open(dir, &t);
        unsigned long long s = handsaudit_append(HANDSAUDIT_ACTS, "\"type\":\"person\",\"what\":\"off\"");
        a = slurp("audit.jsonl");
        const char *last = strrchr(a, '{');
        CHECK(s == 1000 && last && last > a && last[-1] == '\n' && strstr(last, "\"what\":\"off\""), "a torn line gets its line break: the next record starts a line of its own, and never takes a number the torn one had (%llu)", s);
        free(a);
    }

    /* ---- rotation: reads can't push actions out ---- */
    wipe();
    t.acts_seg = 4096;
    t.reads_seg = 2048;
    handsaudit_open(dir, &t);
    for (int k = 0; k < 40; k++) handsaudit_append(HANDSAUDIT_ACTS, "\"type\":\"call\",\"call\":\"pointer\",\"note\":\"an input that matters, with some words so that the line has a size\"");
    long acts_bytes = 0, reads_bytes = 0;
    int acts_files = files_of("audit", &acts_bytes);
    for (int k = 0; k < 5000; k++) { handsaudit_append(HANDSAUDIT_READS, "\"type\":\"call\",\"call\":\"read\",\"result\":\"ok\",\"title\":\"a look, one of thousands\""); clock_ms += 3; }
    handsaudit_flush();
    long acts_after = 0;
    int acts_files2 = files_of("audit", &acts_after), reads_files = files_of("audit-reads", &reads_bytes);
    CHECK(acts_files2 == acts_files && acts_after == acts_bytes, "5000 looks later the actions' files are as they were (%d files, %ld bytes)", acts_files2, acts_after);
    CHECK(reads_files == HANDSAUDIT_READS_SEGS && reads_bytes <= HANDSAUDIT_READS_SEGS * 2048 + 512, "the looks rotate among themselves: %d files, %ld bytes", reads_files, reads_bytes);
    a = slurp("audit.jsonl");
    char *a1 = slurp("audit.1.jsonl");
    CHECK(count(a, "an input that matters") + count(a1, "an input that matters") == 40, "every action is still there");
    free(a);
    free(a1);

    /* ---- the actions' own cap: a day's floor, then the hard cap ---- */
    for (int k = 0; k < 4000; k++) handsaudit_append(HANDSAUDIT_ACTS, "\"type\":\"call\",\"call\":\"type\",\"note\":\"a flood of inputs, each a line of some size to fill segments\"");
    acts_files = files_of("audit", &acts_bytes);
    CHECK(acts_files == HANDSAUDIT_ACTS_SEGS * HANDSAUDIT_HARD && acts_bytes <= (long)HANDSAUDIT_ACTS_SEGS * HANDSAUDIT_HARD * 4096 + 512,
          "a flood of inputs within a day stops at the hard cap: %d files, %ld bytes", acts_files, acts_bytes);
    /* the same segments a day later: over the share, they go down to it at the next rotation */
    for (int n = 1; n < HANDSAUDIT_ACTS_SEGS * HANDSAUDIT_HARD; n++) { char nm[64]; snprintf(nm, sizeof nm, "audit.%d.jsonl", n); age(nm, 2 * 86400); }
    for (int k = 0; k < 60; k++) handsaudit_append(HANDSAUDIT_ACTS, "\"type\":\"call\",\"call\":\"type\",\"note\":\"a flood of inputs, each a line of some size to fill segments\"");
    acts_files = files_of("audit", &acts_bytes);
    CHECK(acts_files <= HANDSAUDIT_ACTS_SEGS + 1 && acts_files >= 2, "older than a day and over the share: dropped down to the share (%d files)", acts_files);

    /* ---- age: what is past the person's days goes; the control stream never ---- */
    wipe();
    handsaudit_open(dir, &t);
    handsaudit_append(HANDSAUDIT_ACTS, "\"type\":\"call\",\"call\":\"old\"");
    handsaudit_append(HANDSAUDIT_CONTROL, "\"type\":\"trail\",\"what\":\"record-input\",\"detail\":\"on\"");
    handsaudit_append(HANDSAUDIT_READS, "\"type\":\"call\",\"call\":\"oldread\"");
    handsaudit_flush();
    age("audit.jsonl", 31L * 86400);
    age("audit-reads.jsonl", 31L * 86400);
    age("audit-control.jsonl", 400L * 86400);
    handsaudit_open(dir, &t);
    CHECK(size_of("audit.jsonl") < 0 && size_of("audit-reads.jsonl") < 0 && size_of("audit-control.jsonl") > 0, "after 31 days (30 kept): the actions and looks are gone, the control record stays");
    handsaudit_info(&info);
    CHECK(info.last_seq == 3, "and the seq goes on from the last one written, whatever went (%llu)", info.last_seq);
    handsaudit_open(dir, &t);
    handsaudit_info(&info);
    CHECK(info.last_seq == 2, "at the start after, from what the control stream still holds (%llu): a gap in the numbers is a record that went", info.last_seq);

    /* ---- the person's settings ---- */
    HandsAuditConf c = *handsaudit_conf();
    CHECK(c.inputs == 0 && c.days == HANDSAUDIT_DAYS_DEF && c.mb == HANDSAUDIT_MB_DEF, "the defaults: typed text not recorded, %d days, %d MiB", c.days, c.mb);
    c.inputs = 1; c.days = 90; c.mb = 256;
    CHECK(!handsaudit_set(&c) && mode_of("audit.conf") == 0600, "set and written 0600");
    handsaudit_open(dir, &t);
    CHECK(handsaudit_conf()->inputs == 1 && handsaudit_conf()->days == 90 && handsaudit_conf()->mb == 256, "and read back at the next start");
    c.days = 0;
    CHECK(handsaudit_set(&c) == -1 && handsaudit_conf()->days == 90, "a value out of range is refused, nothing changes");
    c.days = 90; c.mb = 5;
    CHECK(handsaudit_set(&c) == -1, "so is a size below the smallest");
    c.mb = 256; c.inputs = 7;
    CHECK(handsaudit_set(&c) == -1, "and a switch that isn't 0 or 1");
    {   /* a file that is not exactly what lord-server writes is the defaults: typed text never recorded from it */
        static const char *const bad[] = { "v=1\ninputs=1\ndays=90\nmb=256\nextra=1\n", "inputs=1\n", "v=2\ninputs=1\ndays=30\nmb=64\n", "v=1\ninputs=1\ndays=99999\nmb=64\n",
                                           "v=1\ninputs=2\ndays=30\nmb=64\n", "\x01\x02garbage", "" };
        int ok = 1;
        for (size_t k = 0; k < sizeof bad / sizeof bad[0]; k++) {
            char p[400];
            snprintf(p, sizeof p, "%s/audit.conf", dir);
            FILE *f = fopen(p, "w");
            fputs(bad[k], f);
            fclose(f);
            handsaudit_open(dir, &t);
            ok &= handsaudit_conf()->inputs == 0 && handsaudit_conf()->days == HANDSAUDIT_DAYS_DEF && handsaudit_conf()->mb == HANDSAUDIT_MB_DEF;
        }
        CHECK(ok, "a settings file in any other form is read as the defaults");
        char p[400], q[400];
        snprintf(p, sizeof p, "%s/audit.conf", dir);
        snprintf(q, sizeof q, "%s/elsewhere", dir);
        FILE *f = fopen(q, "w");
        fputs("v=1\ninputs=1\ndays=30\nmb=64\n", f);
        fclose(f);
        unlink(p);
        CHECK(!symlink(q, p), "a link planted as the settings file");
        handsaudit_open(dir, &t);
        CHECK(handsaudit_conf()->inputs == 0, "is not followed");
        unlink(p);
        unlink(q);
    }

    /* ---- a link planted as a segment is not written through ---- */
    wipe();
    {
        char p[400], q[400];
        snprintf(p, sizeof p, "%s/audit.jsonl", dir);
        snprintf(q, sizeof q, "%s/victim", dir);
        FILE *f = fopen(q, "w");
        fputs("mine\n", f);
        fclose(f);
        CHECK(!symlink(q, p), "a link planted as audit.jsonl");
        handsaudit_open(dir, &t);
        CHECK(handsaudit_append(HANDSAUDIT_ACTS, "\"type\":\"call\"") == 0 && size_of("victim") == 5, "nothing is written through it");
        handsaudit_info(&info);
        CHECK(info.dropped >= 1, "the write is counted as dropped");
        unlink(p);
        unlink(q);
    }

    /* ---- clearing: the actions and the looks go, the control stream and the seq stay ---- */
    wipe();
    handsaudit_open(dir, &t);
    for (int k = 0; k < 200; k++) handsaudit_append(HANDSAUDIT_ACTS, "\"type\":\"call\",\"call\":\"pointer\",\"note\":\"to be cleared, with some words to fill a segment or two\"");
    for (int k = 0; k < 50; k++) handsaudit_append(HANDSAUDIT_READS, "\"type\":\"call\",\"call\":\"read\"");
    handsaudit_append(HANDSAUDIT_CONTROL, "\"type\":\"trail\",\"what\":\"retention\",\"detail\":\"days=30\"");
    {
        char p[400];
        snprintf(p, sizeof p, "%s/actions.log", dir);
        FILE *f = fopen(p, "w");
        fputs("2026-12-01T10:00:00Z claude full pointer left_click write ok\n", f);
        fclose(f);
    }
    int gone = handsaudit_clear();
    unsigned long long after_clear = handsaudit_append(HANDSAUDIT_CONTROL, "\"type\":\"trail\",\"what\":\"clear\",\"detail\":\"files=4\"");
    a = slurp("audit-control.jsonl");
    CHECK(gone >= 3 && files_of("audit", NULL) == 0 && files_of("audit-reads", NULL) == 0 && size_of("actions.log") < 0, "Clear: every action and look is gone (%d files), the old actions.log too", gone);
    CHECK(strstr(a, "\"what\":\"retention\"") && strstr(a, "\"what\":\"clear\"") && after_clear == 252, "the control stream keeps what was there and the clearing itself; the seq goes on (%llu)", after_clear);
    free(a);
    handsaudit_clear();
    a = slurp("audit-control.jsonl");
    CHECK(strstr(a, "\"what\":\"clear\""), "clearing again does not clear the record of the clearing");
    free(a);
    {   /* the control stream is bounded too: two segments */
        for (int k = 0; k < 400; k++) handsaudit_append(HANDSAUDIT_CONTROL, "\"type\":\"trail\",\"what\":\"export\",\"detail\":\"records=10 format=jsonl system=1 typed=0\"");
        long cb = 0;
        int cf = files_of("audit-control", &cb);
        CHECK(cf == 2 && cb <= 2 * 1024 + 512, "the control stream holds two segments (%d files, %ld bytes)", cf, cb);
    }

    /* ---- reading by pages ---- */
    wipe();
    t.acts_seg = 64 * 1024;
    handsaudit_open(dir, &t);
    long long t_first = clock_ms;
    for (int k = 0; k < 3000; k++) {
        char b[160];
        snprintf(b, sizeof b, "\"type\":\"call\",\"call\":\"pointer\",\"n\":%d,\"note\":\"a record to page through, padded with words\"", k);
        handsaudit_append(HANDSAUDIT_ACTS, b);
        clock_ms += 10;
    }
    int pages = 0;
    char *all = read_all(HANDSAUDIT_ACTS, 0, 0, 0, &pages);
    CHECK(count(all, "\n") == 3000 && pages >= 2, "3000 records over several segments read back whole, in %d pages (%d)", pages, count(all, "\n"));
    all = read_all(HANDSAUDIT_ACTS, t_first + 10000, t_first + 19990, 0, NULL);
    CHECK(count(all, "\n") == 1000 && strstr(all, "\"n\":1000,") && strstr(all, "\"n\":1999,") && !strstr(all, "\"n\":999,") && !strstr(all, "\"n\":2000,"), "a time range gives only its records (%d)", count(all, "\n"));
    all = read_all(HANDSAUDIT_ACTS, 0, 0, 2990, NULL);
    CHECK(count(all, "\n") == 10 && strstr(all, "\"seq\":3000,"), "after a seq: only the newer ones (%d)", count(all, "\n"));
    {
        int ns = 0, done = 0;
        long long no = 0;
        char *one = handsaudit_read(HANDSAUDIT_ACTS, 0, 0, 0, 0, 0, &ns, &no, &done);
        CHECK(one && strlen(one) <= HANDSAUDIT_PAGE && one[strlen(one) - 1] == '\n', "a page is bounded and ends on a whole line (%zu bytes)", one ? strlen(one) : 0);
        free(one);
        CHECK(handsaudit_read(7, 0, 0, 0, 0, 0, &ns, &no, &done) == NULL && handsaudit_read(HANDSAUDIT_ACTS, -1, 0, 0, 0, 0, &ns, &no, &done) == NULL, "a stream or a segment that isn't one: nothing");
        one = handsaudit_read(HANDSAUDIT_ACTS, 500, 0, 0, 0, 0, &ns, &no, &done);
        CHECK(one && !one[0] && done, "past the last segment: empty, done");
        free(one);
        /* a file that is not ours as written (no line of the right head) gives no record */
        char p[400];
        snprintf(p, sizeof p, "%s/audit-reads.jsonl", dir);
        FILE *f = fopen(p, "w");
        fputs("{\"v\":2,\"seq\":1,\"t\":5}\nnot json\n{\"v\":1,\"seq\":x}\n{\"v\":1,\"seq\":77,\"t\":1796284213482,\"type\":\"call\"}\n", f);
        fclose(f);
        one = handsaudit_read(HANDSAUDIT_READS, 0, 0, 0, 0, 0, &ns, &no, &done);
        CHECK(one && count(one, "\n") == 1 && strstr(one, "\"seq\":77"), "lines without the store's head are skipped: %s", one ? one : "");
        free(one);
    }
    handsaudit_info(&info);
    CHECK(info.bytes[HANDSAUDIT_ACTS] > 300000 && info.session[0] == 's' && strlen(info.session) == 13, "info: the bytes held and the session's id (%s)", info.session);

    wipe();
    rmdir(dir);
    printf("handsaudit-test: %d passed, %d failed\n", passes, fails);
    return fails ? 1 : 0;
}
