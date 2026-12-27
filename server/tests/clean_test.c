/* clean_test.c — Cleaner's lord-server side and the real lord-clean helper (build/lord-clean, next to
 * this test), in throwaway folders under the system's temporary folder only, never a real home
 * folder: the rule table, the walk (links, `..`, mounts, limits, names, protected paths), what is
 * accepted from the helper, plans, execution against changed files, hard links and cancel. */
#include "clean/clean.h"
#include "clean/clean_admin.h"
#include "clean/cleanfs.h"
#include "clean/cleanproto.h"
#include "clean/rules.h"
#include "fsops.h"
#include "sec/json.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include "stb_image_write.h"

#include <dirent.h>
#include <errno.h>
#include <math.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sched.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static char H[PATH_MAX];

static void path_of(char *out, size_t n, const char *rel) { if ((size_t)snprintf(out, n, "%s/%s", H, rel) >= n) abort(); }

static void mkparents(const char *rel) {
    char p[PATH_MAX * 2];
    path_of(p, sizeof p, rel);
    for (char *s = p + strlen(H) + 1; *s; s++) if (*s == '/') { *s = 0; mkdir(p, 0700); *s = '/'; }
}

static void put(const char *rel, const char *text) {
    char p[PATH_MAX * 2];
    mkparents(rel);
    path_of(p, sizeof p, rel);
    int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0 || write(fd, text, strlen(text)) < 0) abort();
    close(fd);
}

static int exists(const char *rel) {
    char p[PATH_MAX * 2];
    struct stat st;
    path_of(p, sizeof p, rel);
    return !lstat(p, &st);
}

static void link_to(const char *target, const char *rel) {
    char p[PATH_MAX * 2];
    mkparents(rel);
    path_of(p, sizeof p, rel);
    if (symlink(target, p)) abort();
}

static void hardlink(const char *a, const char *b) {
    char p[PATH_MAX * 2], q[PATH_MAX * 2];
    mkparents(b);
    path_of(p, sizeof p, a);
    path_of(q, sizeof q, b);
    if (link(p, q)) abort();
}

static void wipe(void) {
    char cmd[PATH_MAX * 5];
    /* H always comes from mkdtemp under the temporary folder */
    if (strncmp(H, "/tmp/clean-test.", 16)) abort();
    snprintf(cmd, sizeof cmd, "chmod -R u+rwx '%s'/* '%s'/.[a-z]* 2>/dev/null; rm -rf '%s'/* '%s'/.[a-z]*", H, H, H, H);
    if (system(cmd) < 0) abort();
}

/* ---- the job, from the outside ---- */

typedef struct { JDoc d; const JVal *scan, *plan; const char *state, *error; } Poll;

static void poll_free(Poll *p) { json_free(&p->d); memset(p, 0, sizeof *p); }

static void poll_read(Poll *p) {
    char *j = clean_poll(-1);
    memset(p, 0, sizeof *p);
    if (!j || json_parse(j, strlen(j), &p->d, NULL, 0)) abort();
    free(j);
    p->scan = json_get(p->d.root, "scan");
    p->plan = json_get(p->d.root, "plan");
    p->state = json_str(p->d.root, "state");
    p->error = json_str(p->d.root, "error");
}

/* until the job ends; the caller frees p */
static void wait_job(Poll *p) {
    for (int i = 0; i < 4000; i++) {
        poll_read(p);
        if (strcmp(p->state, "running")) return;
        poll_free(p);
        struct timespec ts = { 0, 5 * 1000 * 1000 };
        nanosleep(&ts, NULL);
    }
    fprintf(stderr, "FAIL: the job did not end\n");
    exit(1);
}

static double num(const JVal *o, const char *k) { return json_num(o, k, -1); }
static double skipped(const JVal *scan, const char *k) { return json_num(json_get(scan, "skipped"), k, -1); }
static double count(const JVal *plan, const char *k) { return json_num(json_get(plan, "counts"), k, -1); }

static int run_scan(Poll *p) {
    int id = clean_start();
    CHECK(id > 0);
    wait_job(p);
    return id;
}

/* every candidate id; returns how many */
static int all_ids(uint32_t *ids, int cap) {
    char *j = clean_results(0, 0, cap);
    JDoc d = { 0 };
    int n = 0;
    if (!j || json_parse(j, strlen(j), &d, NULL, 0)) abort();
    for (const JVal *v = json_get(d.root, "items")->kid; v && n < cap; v = v->next) ids[n++] = (uint32_t)json_num(v, "id", 0);
    json_free(&d);
    free(j);
    return n;
}

/* the status of the plan item whose display path ends in tail */
static void item_status(const char *tail, char *out, size_t n) {
    char *j = clean_results(1, 0, CLEAN_PAGE_MAX);
    JDoc d = { 0 };
    out[0] = 0;
    if (!j || json_parse(j, strlen(j), &d, NULL, 0)) abort();
    for (const JVal *v = json_get(d.root, "items")->kid; v; v = v->next) {
        const char *p = json_str(v, "path");
        size_t a = strlen(p), b = strlen(tail);
        if (a >= b && !strcmp(p + a - b, tail)) snprintf(out, n, "%s", json_str(v, "status"));
    }
    json_free(&d);
    free(j);
}

static int has_candidate(const char *tail) {
    char *j = clean_results(0, 0, CLEAN_PAGE_MAX);
    int r = j && strstr(j, tail) != NULL;
    free(j);
    return r;
}

/* builds the plan of every candidate and waits for it */
static int plan_all(int scan, Poll *p) {
    uint32_t ids[CLEAN_PAGE_MAX];
    int n = all_ids(ids, CLEAN_PAGE_MAX);
    int plan = clean_plan(scan, ids, (size_t)n);
    CHECK(plan > 0);
    wait_job(p);
    return plan;
}

#define T ".cache/thumbnails"

static CleanRule base;                              /* one rule to the Trash: most tests below use it */

/* ---- rule table ---- */

static CleanRule good(void) {
    return (CleanRule){ .id = "good", .version = 1, .category = "cache", .root = ".cache/good", .pattern = "*.png",
                        .risk = CLEAN_RISK_REGENERABLE, .action = CLEAN_ACT_TRASH, .text_key = "cleaner.rule.good" };
}

static void test_rules(void) {
    int n;
    char why[128];
    const CleanRule *t = clean_rules(&n);
    CHECK(n >= 30);
    CHECK(!clean_rules_check(t, n, why, sizeof why));
    CHECK(!strcmp(t[0].id, "thumbnails") && !strcmp(t[0].root, T) && t[0].risk == CLEAN_RISK_REGENERABLE && t[0].action == CLEAN_ACT_DELETE);
    for (int i = 0; i < n; i++) {                   /* a real delete only for regenerable rules, the Trash folder never cleaned item by item */
        CHECK(t[i].action != CLEAN_ACT_DELETE || t[i].risk == CLEAN_RISK_REGENERABLE);
        CHECK(strcmp(t[i].root, ".cache"));
        /* browsers: cache folders only, never what holds a person's data */
        for (const char *const *w = (const char *const[]){ "Cookies", "Login", "History", "sessionstore", "places", "Local Storage", NULL }; *w; w++) CHECK(!strstr(t[i].root, *w));
        if (!strcmp(t[i].category, "browser")) CHECK(strstr(t[i].root, "ache") && t[i].lock);
        if (!strcmp(t[i].category, "ai")) CHECK(t[i].explicit_only || t[i].action == CLEAN_ACT_NONE);
        if (!strcmp(t[i].category, "info")) CHECK(t[i].action == CLEAN_ACT_NONE);
    }
    {
        char star[64];
        CHECK(clean_root_fits(".cache/x/*/cache2", ".cache/x/a.default/cache2", star, sizeof star) && !strcmp(star, "a.default"));
        CHECK(!clean_root_fits(".cache/x/*/cache2", ".cache/x/a/b/cache2", star, sizeof star));
        CHECK(!clean_root_fits(".cache/x/*/cache2", ".cache/y/a/cache2", star, sizeof star));
    }
    CleanRule del = good();
    del.risk = CLEAN_RISK_REVIEW; del.action = CLEAN_ACT_DELETE;
    CHECK(clean_rule_check(&del, why, sizeof why));
    CleanRule r = good();
    CHECK(!clean_rule_check(&r, why, sizeof why));
#define BAD(field, value) do { r = good(); r.field = value; CHECK(clean_rule_check(&r, why, sizeof why)); } while (0)
    BAD(id, ""); BAD(id, "Bad_Id"); BAD(id, NULL); BAD(version, 0); BAD(category, "a b");
    BAD(root, ""); BAD(root, "/etc"); BAD(root, "../x"); BAD(root, ".cache/../x"); BAD(root, ".cache//x"); BAD(root, ".cache/x/");
    BAD(root, ".cache");                            /* the whole cache folder is not a rule */
    BAD(root, ".config"); BAD(root, "Documents"); BAD(root, ".local/share");
    BAD(root, ".cache/lordos");                     /* holds a protected path */
    BAD(root, ".config/lordos");
    BAD(root, ".cache/lordos/fwlists");             /* is one */
    BAD(root, ".local/share/lordos/vault/sub");     /* is inside one */
    BAD(pattern, ""); BAD(pattern, "a*b*"); BAD(pattern, "../x"); BAD(pattern, "a/b"); BAD(pattern, "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
    BAD(min_age_days, -1); BAD(text_key, "cleaner.rule.other"); BAD(text_key, NULL);
    BAD(risk, (CleanRisk)9); BAD(action, (CleanAction)9);
    r = good(); r.risk = CLEAN_RISK_PROTECTED;
    CHECK(clean_rule_check(&r, why, sizeof why));   /* a protected rule offers nothing */
    r.action = CLEAN_ACT_NONE;
    CHECK(!clean_rule_check(&r, why, sizeof why));
    static const char *const badex[] = { "a/b", NULL };
    r = good(); r.exclude = badex;
    CHECK(clean_rule_check(&r, why, sizeof why));
    CleanRule two[2] = { good(), good() };
    CHECK(clean_rules_check(two, 2, why, sizeof why));    /* the same id twice */
    two[1].id = "other"; two[1].text_key = "cleaner.rule.other";
    CHECK(clean_rules_check(two, 2, why, sizeof why));    /* the same root twice */
    two[1].root = ".cache/other";
    CHECK(!clean_rules_check(two, 2, why, sizeof why));

    CHECK(clean_glob("*.png", "a.png") && clean_glob("*.png", ".png") && !clean_glob("*.png", "a.pngx") && !clean_glob("*.png", "png"));
    CHECK(clean_glob("a*", "abc") && clean_glob("abc", "abc") && !clean_glob("abc", "abcd") && !clean_glob("ab*bc", "abc"));
    CHECK(clean_name_ok("a b.png") && clean_name_ok("ñandú.png") && clean_name_ok("日本.png"));
    CHECK(!clean_name_ok("") && !clean_name_ok(".") && !clean_name_ok("..") && !clean_name_ok("a/b") && !clean_name_ok("a\nb") && !clean_name_ok("\x7f"));
    CHECK(!clean_name_ok("\xff") && !clean_name_ok("\xc0\xaf") && !clean_name_ok("\xed\xa0\x80") && !clean_name_ok("\xe2\x82") && !clean_name_ok("\xc2\x85"));
    CHECK(clean_relpath_ok("a/b/c.png", 4) && !clean_relpath_ok("a/b/c.png", 1) && !clean_relpath_ok("/a", 4) && !clean_relpath_ok("a/../b", 4) && !clean_relpath_ok("a//b", 4));
}

/* ---- the walk ---- */

static void test_scan(void) {
    wipe();
    put(T "/normal/a.png", "aaaa");
    put(T "/normal/b.png", "bbbbbbbb");
    put(T "/large/c.png", "c");
    put(T "/normal/note.txt", "not a thumbnail");
    put("Documents/secret.png", "secret");
    Poll p;
    int scan = run_scan(&p);
    CHECK(!strcmp(p.state, "done"));
    CHECK(json_bool(p.scan, "complete", 0) == 1);
    CHECK(num(p.scan, "id") == scan);
    CHECK(num(p.scan, "candidates") == 3);
    CHECK(num(p.scan, "logical") == 13);
    CHECK(num(p.scan, "seen") == 6);                /* three thumbnails, one note, two folders */
    CHECK(num(p.scan, "dirs") == 3);
    CHECK(skipped(p.scan, "nomatch") == 1);
    CHECK(has_candidate("~/" T "/normal/a.png"));
    CHECK(!has_candidate("note.txt") && !has_candidate("secret"));
    poll_free(&p);
    /* a scan changes nothing */
    CHECK(exists(T "/normal/a.png") && exists(T "/normal/b.png") && exists(T "/large/c.png") && exists(T "/normal/note.txt"));
    CHECK(!exists(".local/share/Trash"));
}

static void test_absent(void) {
    wipe();
    Poll p;
    run_scan(&p);
    CHECK(!strcmp(p.state, "done") && json_bool(p.scan, "complete", 0) == 1 && num(p.scan, "candidates") == 0);
    poll_free(&p);
}

static void test_symlinks(void) {
    wipe();
    put("Documents/secret.png", "secret");
    put("Documents/inner/deep.png", "deep");
    put(T "/normal/real.png", "real");
    link_to("../../../Documents/secret.png", T "/normal/evil.png");       /* a link named like a thumbnail */
    link_to("../../Documents/inner", T "/linked");                        /* a link to a folder */
    link_to("/etc", T "/etc");
    Poll p;
    int scan = run_scan(&p);
    CHECK(!strcmp(p.state, "done"));
    CHECK(num(p.scan, "candidates") == 1);
    CHECK(skipped(p.scan, "symlinks") == 3);
    CHECK(!has_candidate("evil") && !has_candidate("deep") && !has_candidate("secret"));
    poll_free(&p);
    plan_all(scan, &p);
    poll_free(&p);

    /* the root itself is a link: nothing is read through it */
    wipe();
    put("Documents/x.png", "x");
    mkparents(T);
    link_to("../Documents", T);
    run_scan(&p);
    CHECK(!strcmp(p.state, "done"));
    CHECK(num(p.scan, "candidates") == 0 && json_bool(p.scan, "complete", 1) == 0);
    CHECK(!strcmp(json_str(json_get(p.scan, "rules")->kid, "root"), "changed"));
    poll_free(&p);
}

/* what lord-server takes from the helper: it trusts nothing */
static void test_records(void) {
    wipe();
    struct stat st;
    if (stat(H, &st)) abort();
    char rec[2048];
    unsigned M = (unsigned)(st.st_dev >> 8) & 0xfff, m = (unsigned)(st.st_dev & 0xff) | ((unsigned)(st.st_dev >> 12) & 0xfff00);
#define REC(path, ino, size, dev) (snprintf(rec, sizeof rec, "{\"r\":0,\"p\":\"%s\",\"M\":%u,\"m\":%u,\"i\":\"%s\",\"l\":1,\"s\":%s,\"a\":4096,\"t\":1700000000,\"n\":5,\"u\":%u}", \
                                            path, (dev), m, ino, size, (unsigned)getuid()), rec)
    CHECK(clean_test_record(REC("normal/a.png", "12", "4", M), 1) == 0);
    CHECK(clean_test_record(REC("../../Documents/a.png", "12", "4", M), 1) == -1);
    CHECK(clean_test_record(REC("normal/../../a.png", "12", "4", M), 1) == -1);
    CHECK(clean_test_record(REC("/etc/a.png", "12", "4", M), 1) == -1);
    CHECK(clean_test_record(REC("normal//a.png", "12", "4", M), 1) == -1);
    CHECK(clean_test_record(REC("a\\nb.png", "12", "4", M), 1) == -1);
    CHECK(clean_test_record(REC("", "12", "4", M), 1) == -1);
    CHECK(clean_test_record(REC("normal/a.png", "12x", "4", M), 1) == -1);
    CHECK(clean_test_record(REC("normal/a.png", "99999999999999999999999", "4", M), 1) == -1);
    CHECK(clean_test_record(REC("normal/a.png", "12", "-4", M), 1) == -1);
    CHECK(clean_test_record(REC("normal/a.png", "12", "1.5", M), 1) == -1);
    CHECK(clean_test_record(REC("normal/a.png", "12", "1e300", M), 1) == -1);
    CHECK(clean_test_record(REC("normal/a.png", "12", "4", M + 1), 1) == -1);    /* another device */
    CHECK(clean_test_record("{\"r\":0}", 1) == -1);
    CHECK(clean_test_record("[1]", 1) == -1);
    snprintf(rec, sizeof rec, "{\"r\":7,\"p\":\"a.png\",\"M\":%u,\"m\":%u,\"i\":\"1\",\"l\":1,\"s\":1,\"a\":1,\"t\":1,\"n\":0,\"u\":%u}", M, m, (unsigned)getuid());
    CHECK(clean_test_record(rec, 1) == -1);         /* no such rule */
    CHECK(clean_test_record(REC("normal/note.txt", "12", "4", M), 1) == 1);      /* not what the rule covers */
    snprintf(rec, sizeof rec, "{\"r\":0,\"p\":\"a.png\",\"M\":%u,\"m\":%u,\"i\":\"1\",\"l\":1,\"s\":1,\"a\":1,\"t\":1,\"n\":0,\"u\":%u}", M, m, (unsigned)getuid() + 1);
    CHECK(clean_test_record(rec, 1) == 1);          /* another user's file */
}

static void test_names(void) {
    wipe();
    put(T "/normal/ok.png", "ok");
    put(T "/normal/bad\xff.png", "bad");
    put(T "/normal/new\nline.png", "bad");
    Poll p;
    run_scan(&p);
    CHECK(!strcmp(p.state, "done"));
    CHECK(num(p.scan, "candidates") == 1 && skipped(p.scan, "names") == 2);
    CHECK(json_bool(p.scan, "complete", 1) == 0);   /* shown as uncertain, not offered */
    poll_free(&p);
}

/* Machines (docs/VIRTUALIZATION.md 6.14): a machine's files are never a candidate, wherever its folder is */
static void test_machines(void) {
    CHECK(clean_machine_path("/home/a/Machines", "/home/a") && clean_machine_path("/home/a/Machines/Debian.lordvm/disks/system.qcow2", "/home/a"));
    CHECK(clean_machine_path("/home/a/Machines/Transfer/x/node_modules", "/home/a"));
    CHECK(clean_machine_path("/media/a/usb/Old.lordvm/disks/d.qcow2", "/home/a") && clean_machine_path("/home/a/x/W.lordgroup/gw.lordvm", "/home/a"));
    CHECK(!clean_machine_path("/home/a/MachinesOld/a.png", "/home/a") && !clean_machine_path("/home/a/Downloads/debian.iso", "/home/a"));
    CHECK(!clean_machine_path("/home/a/.lordvm/x", "/home/a") && !clean_machine_path("/home/a/lordvm/x", "/home/a"));
    CHECK(clean_machine_path("relative/path", "/home/a") && clean_machine_path(NULL, "/home/a"));
    wipe();
    put(T "/normal/ok.png", "ok");
    put(T "/normal/Debian.lordvm/thumb.png", "a machine's");
    Poll p;
    run_scan(&p);
    CHECK(!strcmp(p.state, "done"));
    CHECK(num(p.scan, "candidates") == 1);
    poll_free(&p);
}

static void test_limits(void) {
    wipe();
    char name[64];
    for (int i = 0; i < 10; i++) { snprintf(name, sizeof name, T "/n/%d.png", i); put(name, "x"); }
    clean_test_max_files = 4;
    Poll p;
    run_scan(&p);
    clean_test_max_files = CLEAN_MAX_FILES;
    CHECK(!strcmp(p.state, "done") && !strcmp(json_str(p.scan, "limit"), "files"));
    CHECK(json_bool(p.scan, "complete", 1) == 0 && num(p.scan, "seen") == 4);
    CHECK(num(p.scan, "candidates") <= 4);
    poll_free(&p);

    wipe();
    char rel[1024] = T;
    for (int i = 0; i < CLEAN_MAX_DEPTH + 6; i++) strncat(rel, "/d", sizeof rel - strlen(rel) - 1);
    char file[1100];
    snprintf(file, sizeof file, "%s/deep.png", rel);
    put(file, "deep");
    put(T "/top.png", "top");
    run_scan(&p);
    CHECK(!strcmp(p.state, "done") && !strcmp(json_str(p.scan, "limit"), "depth"));
    CHECK(json_bool(p.scan, "complete", 1) == 0 && num(p.scan, "candidates") == 1);
    CHECK(!has_candidate("deep.png"));
    poll_free(&p);
}

/* ---- protected paths ---- */

static void test_protected(void) {
    /* a table no real build can have: a root that holds a protected path, to prove the walk refuses it */
    static CleanRule wide;
    wide = good();
    wide.root = ".cache/lordos";
    wide.pattern = "*";
    wipe();
    put(".cache/lordos/fwlists/list.png", "blocklist");
    put(".cache/lordos/fwlists/sub/deep.png", "blocklist");
    put(".cache/lordos/plain.png", "fine");
    clean_rules_override(&wide, 1);
    Poll p;
    run_scan(&p);
    CHECK(!strcmp(p.state, "done"));
    CHECK(num(p.scan, "candidates") == 1 && skipped(p.scan, "protected") == 1);
    CHECK(!has_candidate("list.png") && !has_candidate("deep.png"));
    poll_free(&p);

    /* the same record forced past the helper: lord-server drops it by itself */
    struct stat st;
    if (stat(H, &st)) abort();
    char rec[512];
    unsigned M = (unsigned)(st.st_dev >> 8) & 0xfff, m = (unsigned)(st.st_dev & 0xff) | ((unsigned)(st.st_dev >> 12) & 0xfff00);
    snprintf(rec, sizeof rec, "{\"r\":0,\"p\":\"fwlists/list.png\",\"M\":%u,\"m\":%u,\"i\":\"1\",\"l\":1,\"s\":1,\"a\":1,\"t\":1,\"n\":0,\"u\":%u}", M, m, (unsigned)getuid());
    CHECK(clean_test_record(rec, 1) == 1);
    clean_rules_override(&base, 1);

    /* a candidate that became protected: the plan and the execution both refuse it */
    wipe();
    put(T "/a.png", "a");
    put(".cache/lordos/fwlists/a.png", "must stay");
    Poll q;
    int scan = run_scan(&q);
    poll_free(&q);
    static CleanRule moved;
    moved = good();
    moved.root = ".cache/lordos/fwlists";
    clean_rules_override(&moved, 1);
    plan_all(scan, &q);
    CHECK(count(q.plan, "denied") == 1 && count(q.plan, "ready") == 0);
    int plan = (int)num(q.plan, "id");
    poll_free(&q);
    CHECK(clean_execute(plan) == plan);
    wait_job(&q);
    CHECK(count(q.plan, "denied") == 1 && count(q.plan, "done") == 0);
    poll_free(&q);
    clean_rules_override(&base, 1);
    CHECK(exists(".cache/lordos/fwlists/a.png") && exists(T "/a.png"));

    /* a rule that stopped offering the action, and one the file is too new for */
    static CleanRule noact, young;
    noact = good(); noact.root = T; noact.action = CLEAN_ACT_NONE;
    young = good(); young.root = T; young.min_age_days = 3000;
    wipe();
    put(T "/a.png", "a");
    scan = run_scan(&q);
    poll_free(&q);
    clean_rules_override(&noact, 1);
    plan_all(scan, &q);
    CHECK(count(q.plan, "unsupported") == 1);
    poll_free(&q);
    clean_rules_override(&young, 1);
    plan_all(scan, &q);
    CHECK(count(q.plan, "skipped") == 1);
    poll_free(&q);
    clean_rules_override(&base, 1);
    CHECK(exists(T "/a.png"));
}

/* ---- plans and execution ---- */

static void test_execute(void) {
    wipe();
    put(T "/n/keep.png", "keep");
    put(T "/n/grown.png", "grown");
    put(T "/n/touched.png", "touched");
    put(T "/n/replaced.png", "repl");
    put(T "/n/gone.png", "gone");
    put(T "/m/deep.png", "deep");
    put("Documents/deep.png", "personal");
    Poll p;
    int scan = run_scan(&p);
    CHECK(num(p.scan, "candidates") == 6);
    poll_free(&p);
    int plan = plan_all(scan, &p);
    CHECK(!strcmp(json_str(p.plan, "state"), "ready"));
    CHECK(count(p.plan, "ready") == 6 && num(p.plan, "logical") == 28);
    CHECK(num(p.plan, "expiresInS") > 0);
    const JVal *w = json_get(p.plan, "warnings");
    CHECK(w && w->len >= 1 && w->kid->str && !strcmp(w->kid->str, "trashKeepsSpace"));
    poll_free(&p);

    /* between the plan and the execution */
    put(T "/n/grown.png", "grown a lot");
    char f[PATH_MAX * 2];
    path_of(f, sizeof f, T "/n/touched.png");
    struct timespec tm[2] = { { 1000000000, 0 }, { 1000000000, 0 } };
    CHECK(!utimensat(AT_FDCWD, f, tm, 0));
    path_of(f, sizeof f, T "/n/replaced.png");
    CHECK(!unlink(f));
    put(T "/n/replaced.png", "repl");               /* same name and size, another inode */
    path_of(f, sizeof f, T "/n/gone.png");
    CHECK(!unlink(f));
    /* a folder swapped for a link to personal files with the same name inside */
    char a[PATH_MAX * 2], b[PATH_MAX * 2];
    path_of(a, sizeof a, T "/m");
    path_of(b, sizeof b, T "/m.old");
    CHECK(!rename(a, b));
    link_to("../../Documents", T "/m");

    CHECK(clean_execute(plan) == plan);
    wait_job(&p);
    CHECK(!strcmp(p.state, "done"));
    CHECK(!strcmp(json_str(p.plan, "state"), "finished"));
    CHECK(count(p.plan, "done") == 1 && count(p.plan, "changed") == 5 && count(p.plan, "ready") == 0);
    CHECK(num(p.plan, "processed") == 6);
    CHECK(num(p.plan, "freeBefore") > 0 && num(p.plan, "freeAfter") > 0);
    poll_free(&p);
    char st[16];
    item_status("/n/keep.png", st, sizeof st);
    CHECK(!strcmp(st, "done"));
    item_status("/n/grown.png", st, sizeof st);
    CHECK(!strcmp(st, "changed"));
    item_status("/m/deep.png", st, sizeof st);
    CHECK(!strcmp(st, "changed"));
    CHECK(!exists(T "/n/keep.png"));
    CHECK(exists(".local/share/Trash/files/keep.png") && exists(".local/share/Trash/info/keep.png.trashinfo"));
    CHECK(exists(T "/n/grown.png") && exists(T "/n/touched.png") && exists(T "/n/replaced.png"));
    CHECK(exists("Documents/deep.png") && exists(T "/m.old/deep.png"));
    CHECK(!exists(".local/share/Trash/files/deep.png"));

    /* the Trash holds it: it can be restored, nothing was deleted */
    char id[PATH_MAX * 2], err[256];
    path_of(id, sizeof id, ".local/share/Trash/files/keep.png");
    CHECK(!fstrash_restore(id, err, sizeof err));
    CHECK(exists(T "/n/keep.png"));

    /* a plan runs once */
    CHECK(clean_execute(plan) == CLEAN_E_NOPLAN);
}

static void test_changed_before_plan(void) {
    wipe();
    put(T "/a.png", "a");
    put(T "/b.png", "b");
    Poll p;
    int scan = run_scan(&p);
    poll_free(&p);
    put(T "/a.png", "longer");
    plan_all(scan, &p);
    CHECK(count(p.plan, "ready") == 1 && count(p.plan, "changed") == 1 && num(p.plan, "logical") == 1);
    poll_free(&p);
}

/* the name is pointed at another file in the instant between the check and the move */
static char swap_rel[128];
static void swap_file(const char *real) {
    (void)real;
    char p[PATH_MAX * 2], q[PATH_MAX * 2];
    path_of(p, sizeof p, swap_rel);
    path_of(q, sizeof q, "Documents/swapped.png");
    if (unlink(p) || rename(q, p)) abort();
}
static void test_last_moment(void) {
    wipe();
    put(T "/a.png", "a");
    put("Documents/swapped.png", "b");
    Poll p;
    int scan = run_scan(&p);
    poll_free(&p);
    int plan = plan_all(scan, &p);
    poll_free(&p);
    snprintf(swap_rel, sizeof swap_rel, T "/a.png");
    clean_test_before_trash = swap_file;
    CHECK(clean_execute(plan) == plan);
    wait_job(&p);
    clean_test_before_trash = NULL;
    CHECK(count(p.plan, "changed") == 1 && count(p.plan, "done") == 0);
    poll_free(&p);
    CHECK(exists(T "/a.png"));                      /* the other file is back where it was */
    CHECK(!exists(".local/share/Trash/files/a.png") && !exists(".local/share/Trash/info/a.png.trashinfo"));
}

static void cancel_now(const char *real) { (void)real; clean_cancel(0); }
static void test_cancel_execute(void) {
    wipe();
    put(T "/a.png", "a");
    put(T "/b.png", "b");
    put(T "/c.png", "c");
    Poll p;
    int scan = run_scan(&p);
    poll_free(&p);
    int plan = plan_all(scan, &p);
    poll_free(&p);
    clean_test_before_trash = cancel_now;
    CHECK(clean_execute(plan) == plan);
    wait_job(&p);
    clean_test_before_trash = NULL;
    CHECK(!strcmp(p.state, "cancelled"));
    CHECK(count(p.plan, "done") == 1 && count(p.plan, "cancelled") == 2);   /* the one in flight finished */
    poll_free(&p);
}

static void test_hardlinks(void) {
    wipe();
    put(T "/a.png", "0123456789");
    hardlink(T "/a.png", T "/b.png");               /* both links inside the root */
    put(T "/c.png", "0123456789");
    hardlink(T "/c.png", "Documents/kept.png");     /* one link outside */
    Poll p;
    int scan = run_scan(&p);
    CHECK(num(p.scan, "candidates") == 3);
    CHECK(num(p.scan, "logical") == 20);            /* a and b count once */
    double alloc = num(p.scan, "allocated"), est = num(p.scan, "estimated");
    CHECK(alloc >= 0 && est == alloc / 2);          /* c's blocks stay with Documents/kept.png */
    poll_free(&p);
    plan_all(scan, &p);
    CHECK(num(p.plan, "logical") == 20);
    CHECK(num(p.plan, "estimated") == est);
    int warned = 0;
    for (const JVal *w = json_get(p.plan, "warnings")->kid; w; w = w->next) warned |= !strcmp(w->str, "linksElsewhere");
    CHECK(warned);
    poll_free(&p);
}

static void test_plan_input(void) {
    wipe();
    put(T "/a.png", "a");
    put(T "/b.png", "b");
    Poll p;
    int scan = run_scan(&p);
    poll_free(&p);
    uint32_t bad[] = { 1, 99 }, zero[] = { 0 }, dup[] = { 1, 1, 1 }, one[] = { 1 };
    CHECK(clean_plan(scan, bad, 2) == CLEAN_E_BADID);
    CHECK(clean_plan(scan, zero, 1) == CLEAN_E_BADID);
    CHECK(clean_plan(scan, one, 0) == CLEAN_E_BADID);
    CHECK(clean_plan(scan + 100, one, 1) == CLEAN_E_NOSCAN);
    CHECK(clean_execute(12345) == CLEAN_E_NOPLAN);
    CHECK(clean_plan(scan, dup, 3) > 0);
    wait_job(&p);
    CHECK(num(p.plan, "items") == 1);
    poll_free(&p);

    clean_test_plan_ttl = 0;
    int plan = clean_plan(scan, one, 1);
    wait_job(&p);
    poll_free(&p);
    clean_test_plan_ttl = CLEAN_PLAN_TTL_S;
    struct timespec ts = { 0, 20 * 1000 * 1000 };
    nanosleep(&ts, NULL);
    CHECK(clean_execute(plan) == CLEAN_E_EXPIRED);  /* an expired plan does nothing */
    CHECK(clean_execute(plan) == CLEAN_E_NOPLAN);
    CHECK(exists(T "/a.png"));
}

static void test_cancel_scan(void) {
    wipe();
    put(T "/a.png", "a");
    clean_test_stop_helper = 1;                     /* a helper that can't finish before the cancel */
    int id = clean_start();
    CHECK(id > 0);
    int pid = 0;
    for (int i = 0; i < 2000 && pid <= 0; i++) {
        pid = clean_test_helper_pid();
        struct timespec ts = { 0, 1000 * 1000 };
        nanosleep(&ts, NULL);
    }
    clean_test_stop_helper = 0;
    CHECK(pid > 0);
    CHECK(clean_start() == CLEAN_E_BUSY);
    clean_cancel(0);
    Poll p;
    wait_job(&p);
    CHECK(!strcmp(p.state, "cancelled"));
    CHECK(num(p.scan, "candidates") == 0 && json_bool(p.scan, "complete", 1) == 0);
    poll_free(&p);
    CHECK(clean_test_helper_pid() == -1);
    CHECK(kill(pid, 0) == -1 && errno == ESRCH);    /* the helper is gone, and reaped */
    CHECK(exists(T "/a.png"));

    /* cancel with forget drops the results */
    run_scan(&p);
    poll_free(&p);
    clean_cancel(1);
    poll_read(&p);
    CHECK(p.scan && p.scan->type == J_NULL && !strcmp(p.state, "idle"));
    poll_free(&p);
}

/* ---- the real delete: real table, throwaway folder ---- */

/* a fingerprint of everything outside the rule's root */
static void outside_sum(char *out, size_t n) {
    char cmd[PATH_MAX * 3];
    snprintf(cmd, sizeof cmd, "cd '%s' && find . -path ./.cache/thumbnails -prune -o -printf '%%p %%y %%s %%T@ %%l\\n' | LC_ALL=C sort | sha256sum", H);
    FILE *f = popen(cmd, "r");
    if (!f || !fgets(out, (int)n, f)) abort();
    pclose(f);
}

static char deepdir[64];
static void swap_folder(const char *real) {         /* the folder becomes a link at the last moment */
    (void)real;
    char a[PATH_MAX * 2], b[PATH_MAX * 2 + 8];
    path_of(a, sizeof a, deepdir);
    snprintf(b, sizeof b, "%s.old", a);
    if (rename(a, b) || symlink("../../Documents", a)) abort();
    clean_test_before_trash = NULL;
}

static void test_delete(void) {
    clean_rules_override(NULL, 0);
    wipe();
    put(T "/n/a.png", "aaaa");
    put(T "/n/b.png", "bbbb");
    put(T "/n/grown.png", "grown");
    put(T "/m/c.png", "cccc");
    put(T "/l/d.png", "dddd");
    put("Documents/c.png", "personal");
    put("Documents/d.png", "personal");
    put("Documents/swapped.png", "other");
    char before[128], after[128];
    outside_sum(before, sizeof before);
    Poll p;
    int scan = run_scan(&p);
    CHECK(num(p.scan, "candidates") == 5);
    poll_free(&p);
    const char *const names[] = { "thumbnails" };
    int plan = clean_plan_rules(scan, names, 1);
    CHECK(plan > 0);
    wait_job(&p);
    CHECK(num(p.plan, "deleteItems") == 5 && num(p.plan, "trashItems") == 0);
    int final = 0;
    for (const JVal *w = json_get(p.plan, "warnings")->kid; w; w = w->next) final |= !strcmp(w->str, "deleteIsFinal");
    CHECK(final);
    poll_free(&p);
    /* after the plan: a changed file, and a folder swapped for a link to personal files of the same name */
    put(T "/n/grown.png", "grown a lot");
    char a[PATH_MAX * 2], b[PATH_MAX * 2];
    path_of(a, sizeof a, T "/m");
    path_of(b, sizeof b, T "/m.old");
    CHECK(!rename(a, b));
    link_to("../../Documents", T "/m");
    /* and one swapped in the instant after its item was checked */
    snprintf(deepdir, sizeof deepdir, T "/l");
    clean_test_before_trash = NULL;
    CHECK(clean_execute(plan) == plan);
    wait_job(&p);
    CHECK(!strcmp(p.state, "done"));
    CHECK(count(p.plan, "changed") == 2 && count(p.plan, "done") == 3);
    poll_free(&p);
    CHECK(!exists(T "/n/a.png") && !exists(T "/n/b.png") && !exists(T "/l/d.png"));
    CHECK(exists(T "/n/grown.png") && exists(T "/m.old/c.png"));
    CHECK(!exists(".local/share/Trash"));           /* deleted, not moved */
    outside_sum(after, sizeof after);
    CHECK(!strcmp(before, after));                  /* nothing outside the root moved */

    /* the folder swapped after its item was checked: only the original folder's file can go */
    wipe();
    put(T "/l/d.png", "dddd");
    put("Documents/d.png", "personal");
    outside_sum(before, sizeof before);
    scan = run_scan(&p);
    poll_free(&p);
    plan = clean_plan_rules(scan, names, 1);
    wait_job(&p);
    poll_free(&p);
    clean_test_before_trash = swap_folder;
    CHECK(clean_execute(plan) == plan);
    wait_job(&p);
    poll_free(&p);
    outside_sum(after, sizeof after);
    CHECK(!strcmp(before, after) && exists("Documents/d.png"));
    CHECK(!exists(T "/l.old/d.png"));

    /* the name pointed at another file at the last moment: that file survives, under its name */
    wipe();
    put(T "/a.png", "a");
    put("Documents/swapped.png", "b");
    scan = run_scan(&p);
    poll_free(&p);
    plan = clean_plan_rules(scan, names, 1);
    wait_job(&p);
    poll_free(&p);
    snprintf(swap_rel, sizeof swap_rel, T "/a.png");
    clean_test_before_trash = swap_file;
    CHECK(clean_execute(plan) == plan);
    wait_job(&p);
    clean_test_before_trash = NULL;
    CHECK(count(p.plan, "changed") == 1 && count(p.plan, "done") == 0);
    poll_free(&p);
    CHECK(exists(T "/a.png"));
    char list[PATH_MAX * 3];
    snprintf(list, sizeof list, "ls -A '%s/" T "' | grep -c lordos-clean", H);
    FILE *f = popen(list, "r");
    int leftovers = -1;
    if (f) { if (fscanf(f, "%d", &leftovers) != 1) leftovers = -1; pclose(f); }
    CHECK(leftovers == 0);                          /* no private name left behind */

    /* a rule's name can't be asked for if it isn't in the table */
    const char *const nope[] = { "../etc" };
    CHECK(clean_plan_rules(scan, nope, 1) == CLEAN_E_BADID);
    /* the Trash rule shows its size and offers no action item by item */
    wipe();
    put(".local/share/Trash/files/old.bin", "old");
    scan = run_scan(&p);
    CHECK(num(p.scan, "candidates") == 1);
    poll_free(&p);
    const char *const tr[] = { "trash" };
    plan = clean_plan_rules(scan, tr, 1);
    wait_job(&p);
    CHECK(count(p.plan, "unsupported") == 1);
    poll_free(&p);
    /* a review rule never gets the real delete, even from a table that asks for it */
    static CleanRule forced[CLEAN_MAX_RULES];
    int nreal;
    const CleanRule *real = clean_rules(&nreal);
    memcpy(forced, real, (size_t)nreal * sizeof *forced);
    for (int i = 0; i < nreal; i++) if (!strcmp(forced[i].id, "trash")) forced[i].action = CLEAN_ACT_DELETE;
    clean_rules_override(forced, nreal);
    plan = plan_all(scan, &p);
    CHECK(count(p.plan, "unsupported") == 1);
    poll_free(&p);
    clean_rules_override(NULL, 0);
    CHECK(exists(".local/share/Trash/files/old.bin"));
    /* the temporary rule's age and the real emptyTrash */
    CHECK(clean_empty_trash() == 0);
    wait_job(&p);
    CHECK(num(json_get(p.d.root, "emptied"), "items") == 1);
    poll_free(&p);
    CHECK(!exists(".local/share/Trash/files/old.bin"));
    wipe();
    put(".cache/tmp/new.bin", "new");
    put(".cache/tmp/old.bin", "old");
    char o[PATH_MAX * 2];
    path_of(o, sizeof o, ".cache/tmp/old.bin");
    struct timespec tm[2] = { { 1000000000, 0 }, { 1000000000, 0 } };
    CHECK(!utimensat(AT_FDCWD, o, tm, 0));
    run_scan(&p);
    CHECK(num(p.scan, "candidates") == 1 && has_candidate("old.bin") && !has_candidate("new.bin"));
    poll_free(&p);
    clean_cancel(1);
    clean_rules_override(&base, 1);
}

/* a mount inside the root, in a user and mount namespace of a child: returns fails, or -1 if the kernel refuses */
static int mount_child(void) {
    clean_rules_override(NULL, 0);
    uid_t uid = getuid();
    gid_t gid = getgid();
    if (unshare(CLONE_NEWUSER | CLONE_NEWNS)) return -1;
    char m[64];
    int fd = open("/proc/self/setgroups", O_WRONLY);
    if (fd >= 0) { if (write(fd, "deny", 4) < 0) return -1; close(fd); }
    fd = open("/proc/self/uid_map", O_WRONLY);
    int n = snprintf(m, sizeof m, "%u %u 1", (unsigned)uid, (unsigned)uid);
    if (fd < 0 || write(fd, m, (size_t)n) < 0) return -1;
    close(fd);
    fd = open("/proc/self/gid_map", O_WRONLY);
    n = snprintf(m, sizeof m, "%u %u 1", (unsigned)gid, (unsigned)gid);
    if (fd < 0 || write(fd, m, (size_t)n) < 0) return -1;
    close(fd);
    if (mount(NULL, "/", NULL, MS_REC | MS_PRIVATE, NULL)) return -1;
    wipe();
    put(T "/plain.png", "p");
    put(T "/over/under.png", "under");
    put(T "/mnt/.keep", "");
    char a[PATH_MAX * 2];
    path_of(a, sizeof a, T "/mnt");
    if (mount("tmpfs", a, "tmpfs", 0, NULL)) return -1;
    put(T "/mnt/inside.png", "inside");
    Poll p;
    int scan = run_scan(&p);
    CHECK(num(p.scan, "candidates") == 2 && skipped(p.scan, "mounts") == 1);
    CHECK(!has_candidate("inside.png"));
    poll_free(&p);
    /* a mount placed over a folder after the scan: its same-named file isn't touched, nor what it hides */
    const char *const names[] = { "thumbnails" };
    int plan = clean_plan_rules(scan, names, 1);
    wait_job(&p);
    poll_free(&p);
    path_of(a, sizeof a, T "/over");
    if (mount("tmpfs", a, "tmpfs", 0, NULL)) return -1;
    put(T "/over/under.png", "under");
    CHECK(clean_execute(plan) == plan);
    wait_job(&p);
    CHECK(count(p.plan, "changed") == 1 && count(p.plan, "done") == 1);
    poll_free(&p);
    CHECK(exists(T "/over/under.png") && exists(T "/mnt/inside.png") && !exists(T "/plain.png"));
    umount(a);
    CHECK(exists(T "/over/under.png"));
    return fails;
}

/* what is sent to the Trash while the Cleaner empties it stays in it, and can be put back */
static void test_trash_meanwhile(void) {
    wipe();
    char rel[96], p[PATH_MAX * 2], err[256];
    for (int i = 0; i < 20000; i++) {
        snprintf(rel, sizeof rel, "old%05d", i);
        put(rel, "x");
        path_of(p, sizeof p, rel);
        CHECK(!fstrash_put(p, err, sizeof err));
    }
    struct timespec tick = { 0, 20 * 1000 * 1000 };
    nanosleep(&tick, NULL);
    CHECK(clean_empty_trash() == 0);
    tick.tv_nsec = 5 * 1000 * 1000;             /* the clock files are dated with, a tick later */
    nanosleep(&tick, NULL);
    int n = 0;
    for (; n < 2000; n++) {
        snprintf(rel, sizeof rel, "new%04d", n);
        put(rel, "the only copy");
        path_of(p, sizeof p, rel);
        CHECK(!fstrash_put(p, err, sizeof err));
        Poll q;
        poll_read(&q);
        int over = strcmp(q.state, "running");
        poll_free(&q);
        if (over) break;
    }
    Poll r;
    wait_job(&r);
    CHECK(num(json_get(r.d.root, "emptied"), "items") == 20000);
    poll_free(&r);
    int back = 0;
    for (int i = 0; i <= n && i < 2000; i++) {
        snprintf(rel, sizeof rel, ".local/share/Trash/files/new%04d", i);
        path_of(p, sizeof p, rel);
        back += !fstrash_restore(p, err, sizeof err);
    }
    CHECK(back == (n < 2000 ? n + 1 : n));
    CHECK(!exists(".local/share/Trash/files/old00000") && !exists(".local/share/Trash/info/old19999.trashinfo"));
}

static void test_mounts(void) {
    fflush(NULL);
    pid_t pid = fork();
    if (pid == 0) { fails = 0; int r = mount_child(); _exit(r < 0 ? 77 : r ? 1 : 0); }
    int st = 0;
    waitpid(pid, &st, 0);
    if (WIFEXITED(st) && WEXITSTATUS(st) == 77) { printf("clean-test: mount cases skipped: needs user namespaces\n"); return; }
    checks++;
    if (!WIFEXITED(st) || WEXITSTATUS(st)) { fails++; fprintf(stderr, "FAIL: mount cases\n"); }
}

/* ---- the tree: large and old files, the storage map ---- */

static void put_size(const char *rel, size_t n, char fill) {
    char p[PATH_MAX * 2];
    mkparents(rel);
    path_of(p, sizeof p, rel);
    int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    char buf[4096];
    memset(buf, fill, sizeof buf);
    for (size_t off = 0; off < n; off += sizeof buf) if (write(fd, buf, n - off < sizeof buf ? n - off : sizeof buf) < 0) abort();
    close(fd);
}

static int page_total(int scan, const CleanFilter *f) {
    char *j = clean_results_of(scan, 0, CLEAN_PAGE_MAX, f);
    JDoc d = { 0 };
    if (!j || json_parse(j, strlen(j), &d, NULL, 0)) abort();
    int n = (int)json_num(d.root, "total", -1);
    json_free(&d);
    free(j);
    return n;
}

static void set_lock(const char *rel, const char *target) {
    char p[PATH_MAX * 2];
    mkparents(rel);
    path_of(p, sizeof p, rel);
    unlink(p);
    if (symlink(target, p)) abort();
}

static void test_browser(void) {
    clean_rules_override(NULL, 0);
    wipe();
    put(".cache/mozilla/firefox/abc.default/cache2/entries/one", "cached");
    put(".cache/mozilla/firefox/abc.default/cookies.sqlite", "person");
    put(".mozilla/firefox/abc.default/cookies.sqlite", "person");
    put(".mozilla/firefox/abc.default/places.sqlite", "person");
    put(".cache/chromium/Default/Cache/data_1", "cached");
    put(".config/chromium/Default/Cookies", "person");
    put(".config/chromium/Default/GPUCache/data_0", "cached");
    char live[64];
    snprintf(live, sizeof live, "127.0.1.1:+%d", (int)getpid());
    set_lock(".mozilla/firefox/abc.default/lock", live);
    snprintf(live, sizeof live, "host-%d", (int)getpid());
    set_lock(".config/chromium/SingletonLock", live);
    Poll p;
    int scan = run_scan(&p);
    CHECK(num(p.scan, "candidates") == 0);          /* the browsers run: not read */
    int busy = 0;
    for (const JVal *r = json_get(p.scan, "rules")->kid; r; r = r->next) busy += !strcmp(json_str(r, "root"), "busy");
    CHECK(busy >= 3);
    poll_free(&p);
    set_lock(".mozilla/firefox/abc.default/lock", "127.0.1.1:+999999");   /* stale: that process is gone */
    unlink(strcat(strcpy((char[PATH_MAX * 2]){ 0 }, H), "/.config/chromium/SingletonLock"));
    scan = run_scan(&p);
    CHECK(num(p.scan, "candidates") == 3);
    CHECK(!has_candidate("cookies") && !has_candidate("Cookies") && !has_candidate("places"));
    poll_free(&p);
    const char *const names[] = { "firefox-cache", "chromium-cache", "chromium-gpu" };
    int plan = clean_plan_rules(scan, names, 3);
    CHECK(plan > 0);
    wait_job(&p);
    CHECK(count(p.plan, "ready") == 3);
    poll_free(&p);
    /* the browser starts between the plan and the cleanup */
    snprintf(live, sizeof live, "host-%d", (int)getpid());
    set_lock(".config/chromium/SingletonLock", live);
    CHECK(clean_execute(plan) == plan);
    wait_job(&p);
    CHECK(count(p.plan, "done") == 1 && count(p.plan, "skipped") == 2);
    poll_free(&p);
    CHECK(!exists(".cache/mozilla/firefox/abc.default/cache2/entries/one") && exists(".cache/chromium/Default/Cache/data_1"));
    CHECK(exists(".mozilla/firefox/abc.default/cookies.sqlite") && exists(".config/chromium/Default/Cookies"));
    clean_cancel(1);
    clean_rules_override(&base, 1);
}

static void test_rules_on_disk(void) {
    clean_rules_override(NULL, 0);
    wipe();
    /* every rule's kind of place, with what must not be touched next to it */
    put(".cache/pip/http/a", "x");
    put(".npm/_cacache/content/a", "x");
    put(".cache/yarn/v6/a", "x");
    put(".cache/go-build/00/a", "x");
    put(".local/share/pnpm/store/v3/a", "x");
    put(".cache/lordos/thumbs/a.png", "x");
    put(".cache/lordos/fwlists/list", "must stay");
    put(".npm/other", "must stay");
    put(".cargo/registry/cache/a", "x");
    put(".gradle/caches/a", "x");
    put("Downloads/film.part", "x");
    put("Downloads/old.iso", "x");
    put("Downloads/new.iso", "x");
    char f[PATH_MAX * 2];
    struct timespec tm[2] = { { 1000000000, 0 }, { 1000000000, 0 } };
    path_of(f, sizeof f, "Downloads/film.part");
    CHECK(!utimensat(AT_FDCWD, f, tm, 0));
    path_of(f, sizeof f, "Downloads/old.iso");
    CHECK(!utimensat(AT_FDCWD, f, tm, 0));
    Poll p;
    int scan = run_scan(&p);
    CHECK(!strcmp(p.state, "done"));
    CHECK(has_candidate(".cache/pip/http/a") && has_candidate(".npm/_cacache/content/a") && has_candidate(".cache/go-build/00/a"));
    CHECK(has_candidate("thumbs/a.png") && !has_candidate("fwlists") && !has_candidate(".npm/other") && !has_candidate("new.iso"));
    poll_free(&p);
    /* a category-wide cleanup never takes a shown-only rule's files */
    const char *const names[] = { "pip", "npm", "yarn", "go-build", "lordos-thumbnails", "pnpm-store", "partial-downloads" };
    int plan = clean_plan_rules(scan, names, 7);
    CHECK(plan > 0);
    wait_job(&p);
    CHECK(num(p.plan, "deleteItems") == 5 && num(p.plan, "trashItems") == 2);
    poll_free(&p);
    CHECK(clean_execute(plan) == plan);
    wait_job(&p);
    CHECK(count(p.plan, "done") == 7);
    poll_free(&p);
    CHECK(!exists(".cache/pip/http/a") && exists(".local/share/Trash/files/a") && exists(".cargo/registry/cache/a") && exists("Downloads/old.iso"));
    CHECK(exists(".npm/other") && exists(".cache/lordos/fwlists/list"));
    clean_cancel(1);
    clean_rules_override(&base, 1);
}

static void test_models(void) {
    clean_rules_override(NULL, 0);
    wipe();
    put_size(".cache/huggingface/hub/models--org--small/blobs/aaa", 40000, 'a');
    put_size(".cache/huggingface/hub/models--org--small/snapshots/r1/x.bin", 20000, 'b');
    put_size(".cache/huggingface/hub/models--org--big/blobs/ccc.incomplete", 50000, 'c');
    put(".cache/huggingface/hub/version.txt", "1");
    put(".cache/huggingface/hub/datasets--x/blob", "not a model");
    put_size(".lmstudio/models/maker/tiny/m.gguf", 30000, 'd');
    put(".ollama/models/blobs/sha256-a", "shared");
    Poll p;
    int scan = run_scan(&p);
    CHECK(!strcmp(p.state, "done"));
    CHECK(has_candidate("models--org--small") && !has_candidate("/snapshots/") && !has_candidate("datasets--x"));
    CHECK(has_candidate(".lmstudio/models/maker/tiny") && !has_candidate("m.gguf"));
    poll_free(&p);
    /* never by category */
    const char *const hf[] = { "ai-huggingface" }, *const part[] = { "ai-huggingface-partial" }, *const ol[] = { "ai-ollama" };
    CHECK(clean_plan_rules(scan, hf, 1) == CLEAN_E_BADID && clean_plan_rules(scan, part, 1) == CLEAN_E_BADID);
    /* one model, by its id, and its size is the folder's */
    char *j = clean_results(0, 0, CLEAN_PAGE_MAX);
    JDoc d = { 0 };
    CHECK(j && !json_parse(j, strlen(j), &d, NULL, 0));
    uint32_t model = 0, ollama = 0;
    for (const JVal *v = json_get(d.root, "items")->kid; v; v = v->next) {
        if (strstr(json_str(v, "path"), "models--org--small")) { model = (uint32_t)json_num(v, "id", 0); CHECK(json_num(v, "size", 0) == 60000 && json_bool(v, "folder", 0) == 1); }
        if (strstr(json_str(v, "path"), ".ollama")) ollama = (uint32_t)json_num(v, "id", 0);
    }
    json_free(&d);
    free(j);
    CHECK(model && ollama);
    int plan = clean_plan(scan, &model, 1);
    CHECK(plan > 0);
    wait_job(&p);
    CHECK(json_bool(p.plan, "named", 0) == 1 && num(p.plan, "trashItems") == 1);
    poll_free(&p);
    CHECK(clean_execute(plan) == plan);
    wait_job(&p);
    CHECK(count(p.plan, "done") == 1);
    poll_free(&p);
    CHECK(!exists(".cache/huggingface/hub/models--org--small") && exists(".local/share/Trash/files/models--org--small/blobs/aaa"));
    CHECK(clean_restore(plan, model) == 0);
    CHECK(exists(".cache/huggingface/hub/models--org--small/blobs/aaa"));
    /* Ollama shares blobs: measured, nothing offered */
    plan = clean_plan(scan, &ollama, 1);
    wait_job(&p);
    CHECK(count(p.plan, "unsupported") == 1);
    poll_free(&p);
    (void)ol;
    clean_cancel(1);
    clean_rules_override(&base, 1);
}

/* the system actions' folder rules, on throwaway folders (the actions fix the real ones) */
static void test_system_rules(void) {
    wipe();
    put("apt/a_1.0_amd64.deb", "deb");
    put("apt/lock", "");
    put("apt/keep.txt", "");
    put("apt/sub/inner.deb", "deb");
    link_to("../secret.deb", "apt/evil.deb");
    put("secret.deb", "must stay");
    put("apt/partial/half.deb", "half");
    char p[PATH_MAX * 2];
    path_of(p, sizeof p, "apt");
    int fd = open(p, O_RDONLY | O_DIRECTORY);
    double freed = 0;
    CHECK(clean_folder_bytes(fd, 1) > 0);
    CHECK(clean_purge_debs(fd, &freed) == 1);
    close(fd);
    CHECK(!exists("apt/a_1.0_amd64.deb") && exists("apt/lock") && exists("apt/keep.txt") && exists("apt/sub/inner.deb"));
    CHECK(exists("apt/evil.deb") && exists("secret.deb"));
    path_of(p, sizeof p, "apt/partial");
    fd = open(p, O_RDONLY | O_DIRECTORY);
    CHECK(clean_purge_partial(fd, &freed) == 1);
    close(fd);

    put("tmp/old", "o");
    put("tmp/recent", "n");
    put("tmp/inuse", "u");
    put("tmp/linked", "l");
    put("tmp/sub/deep", "d");
    hardlink("tmp/linked", "tmp/sub/other");
    link_to("../secret.deb", "tmp/oldlink");
    time_t future = time(NULL) + 40 * 86400;
    path_of(p, sizeof p, "tmp/inuse");
    int held = open(p, O_RDONLY);
    path_of(p, sizeof p, "tmp");
    fd = open(p, O_RDONLY | O_DIRECTORY);
    /* "now" a little over 30 days ahead makes the files old, the recent one is touched past it */
    char q[PATH_MAX * 2];
    path_of(q, sizeof q, "tmp/recent");
    struct timespec tm[2] = { { future, 0 }, { future, 0 } };
    CHECK(!utimensat(AT_FDCWD, q, tm, 0));
    CHECK(clean_purge_old(fd, getuid() + 1, future + 1, &freed) == 0);        /* another owner's: not root's rule */
    CHECK(clean_purge_old(fd, getuid(), future - 40 * 86400, &freed) == 0);   /* nothing old yet */
    CHECK(clean_purge_old(fd, getuid(), future, &freed) == 1);
    close(fd);
    close(held);
    CHECK(!exists("tmp/old") && exists("tmp/recent") && exists("tmp/inuse") && exists("tmp/linked") && exists("tmp/oldlink") && exists("secret.deb"));
}

static void test_tree(void) {
    wipe();
    put_size("Pictures/a/big.png", 3 << 20, 'a');
    put_size("Pictures/small.png", 1000, 'b');
    put_size("Videos/film.mkv", 2 << 20, 'c');
    hardlink("Videos/film.mkv", "Videos/same-film.mkv");
    put_size("Documents/old.pdf", 2 << 20, 'd');
    char f[PATH_MAX * 2];
    path_of(f, sizeof f, "Documents/old.pdf");
    struct timespec tm[2] = { { 1000000000, 0 }, { 1000000000, 0 } };
    CHECK(!utimensat(AT_FDCWD, f, tm, 0));
    path_of(f, sizeof f, "Documents/sparse.bin");
    int fd = open(f, O_WRONLY | O_CREAT, 0600);
    CHECK(fd >= 0 && !ftruncate(fd, 8 << 20));
    close(fd);
    put(".local/share/lordos/vault/secret.png", "must not be listed");
    put("Skip/hidden.bin", "x");
    put_size("Skip/huge.bin", 2 << 20, 'e');
    CleanOpts o = { .min_size = 1 << 20, .exclude = { "Skip" }, .nexclude = 1 };
    int scan = clean_start_kind(CLEAN_KIND_TREE, &o);
    CHECK(scan > 0);
    Poll p;
    wait_job(&p);
    CHECK(!strcmp(p.state, "done"));
    CHECK(json_bool(p.scan, "complete", 0) == 1);
    CHECK(num(p.scan, "candidates") == 4);          /* big.png, film (one link), old.pdf, sparse.bin */
    CHECK(skipped(p.scan, "protected") >= 1 && skipped(p.scan, "excluded") >= 1);
    const JVal *ty = json_get(p.scan, "types");
    double video_files = -1, image_s = -1;
    for (const JVal *t = ty->kid; t; t = t->next) {
        if (!strcmp(json_str(t, "type"), "video")) video_files = json_num(t, "files", -1);
        if (!strcmp(json_str(t, "type"), "image")) image_s = json_num(t, "logical", -1);
    }
    CHECK(video_files == 1);                        /* a hard link counts once */
    CHECK(image_s == (3 << 20) + 1000);
    poll_free(&p);
    CHECK(page_total(scan, &(CleanFilter){ .type = CLEAN_TYPE_VIDEO }) == 1);
    CHECK(page_total(scan, &(CleanFilter){ .type = -1, .under = "Documents" }) == 2);
    CHECK(page_total(scan, &(CleanFilter){ .type = -1, .min_size = 3 << 20 }) == 2);
    CHECK(page_total(scan, &(CleanFilter){ .type = -1, .older_than = 1200000000 }) == 1);
    /* largest first */
    char *j = clean_results_of(scan, 0, 1, &(CleanFilter){ .type = -1 });
    CHECK(j && strstr(j, "sparse.bin"));
    free(j);
    /* the tree: allocated order, logical and allocated apart */
    j = clean_tree(scan, 0, 50);
    JDoc d = { 0 };
    CHECK(j && !json_parse(j, strlen(j), &d, NULL, 0));
    const JVal *kids = json_get(d.root, "children");
    CHECK(kids && kids->len >= 3);
    CHECK(!strcmp(json_str(kids->kid, "name"), "Pictures") || !strcmp(json_str(kids->kid, "name"), "Videos") || !strcmp(json_str(kids->kid, "name"), "Documents"));
    double last = 1e30, doc_l = 0, doc_a = 1e30;
    int doc = -1;
    for (const JVal *k = kids->kid; k; k = k->next) {
        CHECK(json_num(k, "allocated", 0) <= last);
        last = json_num(k, "allocated", 0);
        CHECK(strcmp(json_str(k, "name"), "Skip"));
        if (!strcmp(json_str(k, "name"), "Documents")) { doc_l = json_num(k, "logical", 0); doc_a = last; doc = (int)json_num(k, "id", -1); }
    }
    CHECK(doc_l == (10 << 20) && doc_a < (3 << 20));/* sparse: 8 MB logical, nothing allocated */
    CHECK(doc > 0);
    json_free(&d);
    free(j);
    j = clean_tree(scan, doc, 10);
    CHECK(j && strstr(j, "\"trail\":[{"));
    free(j);
    CHECK(clean_tree(scan, 99999, 10) == NULL);
    CHECK(clean_tree(scan + 1000, 0, 10) == NULL);
    /* large files go to the Trash, and can come back */
    uint32_t id = 0;
    j = clean_results_of(scan, 0, 1, &(CleanFilter){ .type = CLEAN_TYPE_IMAGE });
    CHECK(!json_parse(j, strlen(j), &d, NULL, 0));
    id = (uint32_t)json_num(json_get(d.root, "items")->kid, "id", 0);
    CHECK(!strcmp(json_str(json_get(d.root, "items")->kid, "action"), "trash"));
    json_free(&d);
    free(j);
    int plan = clean_plan(scan, &id, 1);
    CHECK(plan > 0);
    wait_job(&p);
    poll_free(&p);
    CHECK(clean_execute(plan) == plan);
    wait_job(&p);
    CHECK(count(p.plan, "done") == 1);
    poll_free(&p);
    CHECK(!exists("Pictures/a/big.png") && exists(".local/share/Trash/files/big.png"));
    CHECK(clean_restore(plan, id + 1) == CLEAN_E_BADID);
    CHECK(clean_restore(plan, id) == 0);
    CHECK(exists("Pictures/a/big.png") && !exists(".local/share/Trash/files/big.png"));
    CHECK(clean_restore(plan, id) == CLEAN_E_BADID);/* once */
    poll_read(&p);
    CHECK(count(p.plan, "restored") == 1);
    poll_free(&p);
    /* the history holds counts, never a path */
    j = clean_history();
    CHECK(j && strstr(j, "\"action\":\"clean\"") && !strstr(j, "Pictures") && !strstr(j, H) && !strstr(j, "big.png"));
    free(j);
    char hist[PATH_MAX * 2];
    path_of(hist, sizeof hist, ".local/state/lordos/cleaner-history.json");
    CHECK(exists(".local/state/lordos/cleaner-history.json"));
    clean_history_clear();
    CHECK(!exists(".local/state/lordos/cleaner-history.json"));
    /* options: a volume and a folder C doesn't know */
    CHECK(clean_start_kind(CLEAN_KIND_TREE, &(CleanOpts){ .volume = "mount:9" }) == CLEAN_E_BADFOLDER);
    CHECK(clean_start_kind(CLEAN_KIND_TREE, &(CleanOpts){ .volume = "/etc" }) == CLEAN_E_BADFOLDER);
    CHECK(clean_start_kind(CLEAN_KIND_TREE, &(CleanOpts){ .exclude = { "../x" }, .nexclude = 1 }) == CLEAN_E_BADFOLDER);
    j = clean_volumes();
    CHECK(j && strstr(j, "\"id\":\"root\"") && strstr(j, "\"id\":\"home\""));
    free(j);
}

/* a scan limited to one source: lord-server reports the root as read-only with no action */
static void test_tree_limits(void) {
    wipe();
    for (int i = 0; i < 300; i++) { char n[64]; snprintf(n, sizeof n, "many/d%d/f.bin", i); put(n, "x"); }
    int scan = clean_start_kind(CLEAN_KIND_TREE, &(CleanOpts){ .min_size = 1 });
    CHECK(scan > 0);
    Poll p;
    wait_job(&p);
    CHECK(num(p.scan, "candidates") == 300 && num(p.scan, "dirs") == 302);
    poll_free(&p);
    char *j = clean_tree(scan, 1, 500);
    JDoc d = { 0 };
    CHECK(j && !json_parse(j, strlen(j), &d, NULL, 0) && json_get(d.root, "children")->len == 300);
    json_free(&d);
    free(j);
    j = clean_tree(scan, 1, 10);
    CHECK(j && !json_parse(j, strlen(j), &d, NULL, 0) && json_num(d.root, "more", 0) == 290);
    json_free(&d);
    free(j);
}

/* ---- exact duplicates ---- */

static int member_id(int scan, const char *tail) {
    char *j = clean_groups(scan, 0, 100);
    JDoc d = { 0 };
    int id = 0;
    if (!j || json_parse(j, strlen(j), &d, NULL, 0)) abort();
    for (const JVal *g = json_get(d.root, "groups")->kid; g; g = g->next)
        for (const JVal *m = json_get(g, "members")->kid; m; m = m->next) {
            const char *p = json_str(m, "path");
            size_t a = strlen(p), b = strlen(tail);
            if (a >= b && !strcmp(p + a - b, tail)) id = (int)json_num(m, "id", 0);
        }
    json_free(&d);
    free(j);
    return id;
}

static void make_dups(void) {
    wipe();
    put_size("D/a/one.bin", 100000, 'x');
    put_size("D/b/two.bin", 100000, 'x');
    put_size("D/c/three.bin", 100000, 'x');
    put_size("D/same-size.bin", 100000, 'y');       /* same size, other content */
    /* the first and last 16 KB equal, the middle not: the partial hash matches, the full one must not */
    put_size("D/mid1.bin", 200000, 'm');
    put_size("D/mid2.bin", 200000, 'm');
    char f[PATH_MAX * 2];
    path_of(f, sizeof f, "D/mid2.bin");
    int fd = open(f, O_WRONLY);
    if (fd < 0 || pwrite(fd, "Z", 1, 100000) != 1) abort();
    close(fd);
    put("D/empty1.bin", "");
    put("D/empty2.bin", "");
    put_size("D/link1.bin", 50000, 'l');            /* only hard links: one file, no duplicate */
    hardlink("D/link1.bin", "D/link2.bin");
    put_size("D/h1.bin", 60000, 'h');               /* a copy and a pair of links */
    hardlink("D/h1.bin", "D/h2.bin");
    put_size("D/h3.bin", 60000, 'h');
}

static void test_dups(void) {
    make_dups();
    const CleanOpts o = { .folders = { "D" }, .nfolders = 1 };
    int scan = clean_start_kind(CLEAN_KIND_DUPS, &o);
    CHECK(scan > 0);
    Poll p;
    wait_job(&p);
    CHECK(!strcmp(p.state, "done"));
    CHECK(num(p.scan, "groups") == 2);
    CHECK(num(p.scan, "candidates") == 6);          /* one, two, three; h1, h2, h3 */
    CHECK(num(p.scan, "hashed") >= 5);
    poll_free(&p);
    CHECK(member_id(scan, "same-size.bin") == 0 && member_id(scan, "mid1.bin") == 0 && member_id(scan, "empty1.bin") == 0 && member_id(scan, "link1.bin") == 0);

    /* nothing is selected by itself; choosing the whole group is refused: a copy stays */
    uint32_t all[3] = { (uint32_t)member_id(scan, "one.bin"), (uint32_t)member_id(scan, "two.bin"), (uint32_t)member_id(scan, "three.bin") };
    int plan = clean_plan(scan, all, 3);
    CHECK(plan > 0);
    wait_job(&p);
    CHECK(count(p.plan, "skipped") == 3 && count(p.plan, "ready") == 0);
    int warned = 0;
    for (const JVal *w = json_get(p.plan, "warnings")->kid; w; w = w->next) warned |= !strcmp(w->str, "keepOneCopy");
    CHECK(warned);
    poll_free(&p);
    /* a hard link is not a copy: h1 and h2 are one file, so taking both still keeps h3, taking h3 and h1 keeps nothing else */
    uint32_t links[2] = { (uint32_t)member_id(scan, "h1.bin"), (uint32_t)member_id(scan, "h3.bin") };
    plan = clean_plan(scan, links, 2);
    wait_job(&p);
    CHECK(count(p.plan, "ready") == 1 && count(p.plan, "skipped") == 1);   /* h3 has no other inode left unselected */
    poll_free(&p);

    /* two of three: both go, the third stays */
    plan = clean_plan(scan, all, 2);
    wait_job(&p);
    CHECK(count(p.plan, "ready") == 2);
    poll_free(&p);
    CHECK(clean_execute(plan) == plan);
    wait_job(&p);
    CHECK(count(p.plan, "done") == 2);
    poll_free(&p);
    CHECK(!exists("D/a/one.bin") && !exists("D/b/two.bin") && exists("D/c/three.bin"));

    /* the copy that stays changed, its size, inode and date the same: the byte comparison stops it */
    make_dups();
    scan = clean_start_kind(CLEAN_KIND_DUPS, &o);
    wait_job(&p);
    poll_free(&p);
    uint32_t one = (uint32_t)member_id(scan, "one.bin");
    uint32_t pair[2] = { one, (uint32_t)member_id(scan, "two.bin") };
    plan = clean_plan(scan, pair, 2);
    wait_job(&p);
    CHECK(count(p.plan, "ready") == 2);
    poll_free(&p);
    char f[PATH_MAX * 2];
    struct stat st;
    path_of(f, sizeof f, "D/c/three.bin");
    CHECK(!stat(f, &st));
    int fd = open(f, O_WRONLY);
    CHECK(fd >= 0 && pwrite(fd, "!", 1, 50000) == 1);
    close(fd);
    struct timespec tm[2] = { st.st_atim, st.st_mtim };
    CHECK(!utimensat(AT_FDCWD, f, tm, 0));
    CHECK(clean_execute(plan) == plan);
    wait_job(&p);
    CHECK(count(p.plan, "done") == 0 && count(p.plan, "changed") == 2);
    poll_free(&p);
    CHECK(exists("D/a/one.bin") && exists("D/b/two.bin"));

    /* the copy that stays is gone */
    make_dups();
    scan = clean_start_kind(CLEAN_KIND_DUPS, &o);
    wait_job(&p);
    poll_free(&p);
    uint32_t single = (uint32_t)member_id(scan, "one.bin"), other[1] = { single };
    uint32_t dropped[2] = { other[0], (uint32_t)member_id(scan, "two.bin") };
    plan = clean_plan(scan, dropped, 2);
    wait_job(&p);
    poll_free(&p);
    path_of(f, sizeof f, "D/c/three.bin");
    CHECK(!unlink(f));
    CHECK(clean_execute(plan) == plan);
    wait_job(&p);
    CHECK(count(p.plan, "changed") == 2 && count(p.plan, "done") == 0);
    poll_free(&p);

    /* folders: only under the home folder, no overlap */
    CHECK(clean_start_kind(CLEAN_KIND_DUPS, &(CleanOpts){ .folders = { "../etc" }, .nfolders = 1 }) == CLEAN_E_BADFOLDER);
    CHECK(clean_start_kind(CLEAN_KIND_DUPS, &(CleanOpts){ .folders = { "/etc" }, .nfolders = 1 }) == CLEAN_E_BADFOLDER);
    CHECK(clean_start_kind(CLEAN_KIND_DUPS, &(CleanOpts){ .folders = { "D", "D/a" }, .nfolders = 2 }) == CLEAN_E_BADFOLDER);
    CHECK(clean_start_kind(CLEAN_KIND_DUPS, &(CleanOpts){ .nfolders = 0 }) == CLEAN_E_BADFOLDER);
    /* two folders are compared with each other */
    wipe();
    put_size("X/a.bin", 30000, 'q');
    put_size("Y/b.bin", 30000, 'q');
    scan = clean_start_kind(CLEAN_KIND_DUPS, &(CleanOpts){ .folders = { "X", "Y" }, .nfolders = 2 });
    wait_job(&p);
    CHECK(num(p.scan, "groups") == 1);
    poll_free(&p);
    clean_cancel(1);
}

/* ---- similar images ---- */

/* the same picture at any size: blobs of light from sines, plus fine noise so the files aren't tiny */
static double picture(int seed, double x, double y) {
    double a = 1.3 + seed * 2.17, b = 2.9 + seed * 1.31, c = 0.7 + seed * 3.3;
    return 128 + 60 * sin(a * x * 6.28 + c) * cos(b * y * 6.28) + 50 * sin((b + a) * (x + y) * 3.14 + a);
}

static void write_cb(void *ctx, void *data, int size) { if (write(*(int *)ctx, data, (size_t)size) != size) abort(); }

static void put_image(const char *rel, int seed, int w, int h, int jpeg_q, int light) {
    unsigned char *px = malloc((size_t)w * h * 3);
    if (!px) abort();
    unsigned rng = 12345;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        rng = rng * 1103515245 + 12345;
        double v = picture(seed, (double)x / w, (double)y / h) + light + (double)(rng >> 28) - 8;
        unsigned char g = v < 0 ? 0 : v > 255 ? 255 : (unsigned char)v;
        px[(size_t)(y * w + x) * 3] = g;
        px[(size_t)(y * w + x) * 3 + 1] = (unsigned char)(255 - g);
        px[(size_t)(y * w + x) * 3 + 2] = g / 2;
    }
    char p[PATH_MAX * 2];
    mkparents(rel);
    path_of(p, sizeof p, rel);
    int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0) abort();
    if (jpeg_q) stbi_write_jpg_to_func(write_cb, &fd, w, h, 3, px, jpeg_q);
    else stbi_write_png_to_func(write_cb, &fd, w, h, 3, px, w * 3);
    close(fd);
    free(px);
}

/* a PNG whose header claims a size and whose body is padding */
static void put_claiming_png(const char *rel, unsigned w, unsigned h) {
    static const unsigned char head[] = { 0x89, 'P', 'N', 'G', 13, 10, 26, 10, 0, 0, 0, 13, 'I', 'H', 'D', 'R' };
    unsigned char dims[13] = { (unsigned char)(w >> 24), (unsigned char)(w >> 16), (unsigned char)(w >> 8), (unsigned char)w,
                               (unsigned char)(h >> 24), (unsigned char)(h >> 16), (unsigned char)(h >> 8), (unsigned char)h, 8, 2, 0, 0, 0 };
    char p[PATH_MAX * 2];
    mkparents(rel);
    path_of(p, sizeof p, rel);
    int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0 || write(fd, head, sizeof head) < 0 || write(fd, dims, sizeof dims) < 0 || ftruncate(fd, 20000)) abort();
    close(fd);
}

static void make_images(void) {
    wipe();
    put_image("P/a/original.png", 1, 640, 480, 0, 0);
    put_image("P/b/half.png", 1, 320, 240, 0, 0);
    put_image("P/c/recompressed.jpg", 1, 640, 480, 50, 0);
    put_image("P/d/brighter.png", 1, 640, 480, 0, 12);
    put_image("P/other.png", 2, 640, 480, 0, 0);          /* another picture */
    put_image("P/cropped.png", 1, 640, 240, 0, 0);        /* other proportions */
    put_image("P/same-inode.png", 0, 640, 480, 0, 0);     /* only hard links: one file */
    hardlink("P/same-inode.png", "P/same-inode2.png");
    put_size("P/flat.png", 0, 'x');                       /* replaced below */
    put_size("P/text.jpg", 20000, 'x');                   /* a name, not an image */
    put_claiming_png("P/huge.png", 60000, 60000);         /* past the decoder's limit */
    put_claiming_png("P/many.png", 8000, 8000);           /* past ours: never allocated */
    put_size("P/icon.png", 100, 'i');                     /* too small to look at */
    link_to("a/original.png", "P/link.png");
    /* a blank page, with nothing to compare */
    unsigned char *px = malloc(640 * 480 * 3);
    if (!px) abort();
    unsigned rng = 7;
    for (size_t i = 0; i < 640 * 480 * 3; i++) { rng = rng * 1103515245 + 12345; px[i] = (unsigned char)(200 + (rng >> 29)); }
    char p[PATH_MAX * 2];
    path_of(p, sizeof p, "P/flat.png");
    int fd = open(p, O_WRONLY | O_TRUNC);
    if (fd < 0) abort();
    stbi_write_png_to_func(write_cb, &fd, 640, 480, 3, px, 640 * 3);
    close(fd);
    free(px);
}

static void test_images(void) {
    make_images();
    const CleanOpts o = { .folders = { "P" }, .nfolders = 1 };
    int scan = clean_start_kind(CLEAN_KIND_IMAGES, &o);
    CHECK(scan > 0);
    Poll p;
    wait_job(&p);
    CHECK(!strcmp(p.state, "done"));
    CHECK(num(p.scan, "groups") == 1);
    CHECK(num(p.scan, "candidates") == 4);
    CHECK(skipped(p.scan, "undecoded") == 4);           /* flat, text, huge, many */
    CHECK(num(p.scan, "hashed") == 12);                 /* everything but the icon and the link */
    poll_free(&p);
    /* the largest picture comes first, with its size in pixels */
    char *g = clean_groups(scan, 0, 10);
    JDoc d = { 0 };
    CHECK(g && !json_parse(g, strlen(g), &d, NULL, 0));
    const JVal *grp = json_get(d.root, "groups")->kid;
    const JVal *m0 = json_get(grp, "members")->kid;
    CHECK(json_num(m0, "width", 0) == 640 && json_num(m0, "height", 0) == 480);
    json_free(&d);
    free(g);
    CHECK(member_id(scan, "other.png") == 0 && member_id(scan, "cropped.png") == 0 && member_id(scan, "same-inode.png") == 0 && member_id(scan, "link.png") == 0);

    /* nothing is chosen by itself; the whole group is refused, an image stays */
    uint32_t all[4] = { (uint32_t)member_id(scan, "original.png"), (uint32_t)member_id(scan, "half.png"), (uint32_t)member_id(scan, "recompressed.jpg"), (uint32_t)member_id(scan, "brighter.png") };
    CHECK(all[0] && all[1] && all[2] && all[3]);
    int plan = clean_plan(scan, all, 4);
    CHECK(plan > 0);
    wait_job(&p);
    CHECK(count(p.plan, "ready") == 0 && count(p.plan, "skipped") == 4);
    poll_free(&p);

    /* the rest go to the Trash and come back; bytes differ, so no byte comparison stops them */
    plan = clean_plan(scan, all + 1, 3);
    wait_job(&p);
    CHECK(count(p.plan, "ready") == 3 && num(p.plan, "deleteItems") == 0 && num(p.plan, "trashItems") == 3);
    poll_free(&p);
    CHECK(clean_execute(plan) == plan);
    wait_job(&p);
    CHECK(count(p.plan, "done") == 3);
    poll_free(&p);
    CHECK(exists("P/a/original.png") && !exists("P/b/half.png") && exists(".local/share/Trash/files/half.png"));
    CHECK(!clean_restore(plan, all[1]) && exists("P/b/half.png"));

    /* the image that stays is gone by the time of the action: nothing else goes */
    make_images();
    scan = clean_start_kind(CLEAN_KIND_IMAGES, &o);
    wait_job(&p);
    poll_free(&p);
    uint32_t two[1] = { (uint32_t)member_id(scan, "half.png") };
    plan = clean_plan(scan, two, 1);
    wait_job(&p);
    poll_free(&p);
    char f[PATH_MAX * 2];
    static const char *const others[] = { "P/a/original.png", "P/c/recompressed.jpg", "P/d/brighter.png" };
    for (int i = 0; i < 3; i++) { path_of(f, sizeof f, others[i]); CHECK(!unlink(f)); }
    CHECK(clean_execute(plan) == plan);
    wait_job(&p);
    CHECK(count(p.plan, "changed") == 1 && count(p.plan, "done") == 0);
    poll_free(&p);
    CHECK(exists("P/b/half.png"));

    /* a folder of no images */
    wipe();
    put("P/notes.txt", "nothing");
    scan = clean_start_kind(CLEAN_KIND_IMAGES, &o);
    wait_job(&p);
    CHECK(!strcmp(p.state, "done") && num(p.scan, "groups") == 0 && num(p.scan, "candidates") == 0);
    poll_free(&p);

    /* what lord-server refuses from the helper */
    struct stat st;
    CHECK(!stat(H, &st));
    char dev[64];
    snprintf(dev, sizeof dev, "%u,\"m\":%u", major(st.st_dev), minor(st.st_dev));
    char a[320], b[320];
    const char *fmt = "{\"r\":0,\"p\":\"%s\",\"M\":%s,\"i\":\"%s\",\"l\":1,\"s\":%d,\"a\":12288,\"t\":1,\"n\":0,\"u\":0,\"W\":%d,\"H\":%d,\"ph\":\"%s\"}";
    snprintf(a, sizeof a, fmt, "one.png", dev, "1", 10000, 640, 480, "00000000000000ff");
    snprintf(b, sizeof b, fmt, "two.png", dev, "2", 20000, 320, 240, "00000000000000fe");
    CHECK(clean_test_group(a, b) == 0);
    snprintf(b, sizeof b, fmt, "two.png", dev, "2", 20000, 320, 240, "ffffffff00000000");
    CHECK(clean_test_group(a, b) < 0);                  /* a group of different pictures */
    snprintf(b, sizeof b, fmt, "two.png", dev, "2", 20000, 640, 240, "00000000000000fe");
    CHECK(clean_test_group(a, b) < 0);                  /* of other proportions */
    snprintf(b, sizeof b, fmt, "two.png", dev, "2", 20000, 320, 240, "nothexnothexnoth");
    CHECK(clean_test_group(a, b) < 0);
    snprintf(b, sizeof b, fmt, "two.png", dev, "2", 20000, 5, 5, "00000000000000fe");
    CHECK(clean_test_group(a, b) < 0);                  /* smaller than anything decoded */
    snprintf(b, sizeof b, "{\"r\":0,\"p\":\"two.png\",\"M\":%s,\"i\":\"2\",\"l\":1,\"s\":1,\"a\":0,\"t\":1,\"n\":0,\"u\":0}", dev);
    CHECK(clean_test_group(a, b) < 0);                  /* no pixels at all */
    CHECK(clean_similar(0, 0x3f, 4, 3, 8, 6) && !clean_similar(0, 0x7f, 4, 3, 8, 6) && !clean_similar(0, 0, 4, 3, 16, 9) && !clean_similar(0, 0, 0, 3, 4, 3));
    clean_cancel(1);
}

/* ---- the rules added for translated folders, leftovers and /tmp ---- */

static void set_old(const char *rel) {
    char f[PATH_MAX * 2];
    struct timespec tm[2] = { { 1000000000, 0 }, { 1000000000, 0 } };
    path_of(f, sizeof f, rel);
    CHECK(!utimensat(AT_FDCWD, f, tm, AT_SYMLINK_NOFOLLOW));
}

static void test_downloads(void) {
    clean_rules_override(NULL, 0);
    wipe();
    put("Descargas/film.part", "x");
    put("Downloads/other.part", "x");
    set_old("Descargas/film.part");
    set_old("Downloads/other.part");
    /* no user-dirs.dirs: the English name */
    Poll p;
    run_scan(&p);
    CHECK(has_candidate("Downloads/other.part") && !has_candidate("Descargas"));
    poll_free(&p);
    /* the user's folder, a value with quotes and comments around it */
    put(".config/user-dirs.dirs", "# written by xdg-user-dirs\nXDG_DESKTOP_DIR=\"$HOME/Escritorio\"\nXDG_DOWNLOAD_DIR=\"$HOME/Descargas\"\n");
    int scan = run_scan(&p);
    CHECK(has_candidate("Descargas/film.part") && !has_candidate("other.part"));
    poll_free(&p);
    const char *const names[] = { "partial-downloads" };
    int plan = clean_plan_rules(scan, names, 1);
    CHECK(plan > 0);
    wait_job(&p);
    CHECK(count(p.plan, "ready") == 1);
    poll_free(&p);
    /* the folder's setting moves between the plan and the action: nothing goes */
    put(".config/user-dirs.dirs", "XDG_DOWNLOAD_DIR=\"$HOME/Downloads\"\n");
    CHECK(clean_execute(plan) == plan);
    wait_job(&p);
    CHECK(count(p.plan, "done") == 0);
    poll_free(&p);
    CHECK(exists("Descargas/film.part"));
    /* a real run */
    put(".config/user-dirs.dirs", "XDG_DOWNLOAD_DIR=\"$HOME/Descargas\"\n");
    scan = run_scan(&p);
    poll_free(&p);
    plan = clean_plan_rules(scan, names, 1);
    wait_job(&p);
    poll_free(&p);
    CHECK(clean_execute(plan) == plan);
    wait_job(&p);
    CHECK(count(p.plan, "done") == 1);
    poll_free(&p);
    CHECK(!exists("Descargas/film.part") && exists(".local/share/Trash/files/film.part"));
    /* a value that couldn't be a rule's root falls back to the English name, never a wider place */
    static const char *const bad[] = { "XDG_DOWNLOAD_DIR=\"$HOME/../other\"\n", "XDG_DOWNLOAD_DIR=\"$HOME/.cache\"\n", "XDG_DOWNLOAD_DIR=\"$HOME/\"\n",
                                       "XDG_DOWNLOAD_DIR=\"$HOME/.config/lordos/mail\"\n", "XDG_DOWNLOAD_DIR=\"/etc\"\n", "XDG_DOWNLOAD_DIR=\"$HOME/a\"b\"\n", NULL };
    put(".cache/x.part", "x");
    put(".config/lordos/mail/x.part", "x");
    set_old(".cache/x.part");
    set_old(".config/lordos/mail/x.part");
    for (int i = 0; bad[i]; i++) {
        put(".config/user-dirs.dirs", bad[i]);
        run_scan(&p);
        CHECK(has_candidate("Downloads/other.part") && !has_candidate(".cache/x.part") && !has_candidate("mail/x.part"));
        poll_free(&p);
    }
    /* a pipe as the settings file doesn't hold up the scan's start, which runs on the desktop's thread */
    char fifo[PATH_MAX * 2];
    path_of(fifo, sizeof fifo, ".config/user-dirs.dirs");
    unlink(fifo);
    CHECK(!mkfifo(fifo, 0600));
    run_scan(&p);
    CHECK(has_candidate("Downloads/other.part"));
    poll_free(&p);
    /* the settings file as a link is not read */
    char f[PATH_MAX * 2];
    path_of(f, sizeof f, ".config/user-dirs.dirs");
    unlink(f);
    put("elsewhere", "XDG_DOWNLOAD_DIR=\"$HOME/Descargas\"\n");
    link_to("../elsewhere", ".config/user-dirs.dirs");
    put("Descargas/again.part", "x");
    set_old("Descargas/again.part");
    run_scan(&p);
    CHECK(has_candidate("Downloads/other.part") && !has_candidate("Descargas"));
    poll_free(&p);
    clean_cancel(1);
    clean_rules_override(&base, 1);
}

static void test_leftovers(void) {
    clean_rules_override(NULL, 0);
    wipe();
    char sys[PATH_MAX * 2];
    path_of(sys, sizeof sys, "assets");
    clean_set_sysapps(sys);
    put("assets/sysapps/passwords/manifest.json", "{}");
    put_size(".local/share/lordos/appdata/gone-app/data.bin", 30000, 'a');
    put(".local/share/lordos/appdata/gone-app/sub/more", "x");
    put(".local/share/lordos/appdata/installed-app/data", "keep");
    put(".local/share/lordos/apps/installed-app/manifest.json", "{}");
    put(".local/share/lordos/appdata/passwords/state", "keep");
    put(".local/share/lordos/appdata/Not_An_Id/data", "keep");
    put(".local/share/lordos/appdata/loose-file", "keep");
    Poll p;
    int scan = run_scan(&p);
    CHECK(!strcmp(p.state, "done"));
    CHECK(has_candidate("appdata/gone-app") && !has_candidate("installed-app") && !has_candidate("passwords") && !has_candidate("Not_An_Id") && !has_candidate("loose-file"));
    poll_free(&p);
    /* never by category; only by name */
    const char *const names[] = { "app-leftovers" };
    CHECK(clean_plan_rules(scan, names, 1) == CLEAN_E_BADID);
    uint32_t ids[8];
    int n = all_ids(ids, 8);
    uint32_t want = 0;
    char *j = clean_results(0, 0, CLEAN_PAGE_MAX);
    JDoc d = { 0 };
    CHECK(j && !json_parse(j, strlen(j), &d, NULL, 0));
    for (const JVal *v = json_get(d.root, "items")->kid; v; v = v->next) if (strstr(json_str(v, "path"), "gone-app")) { want = (uint32_t)json_num(v, "id", 0); CHECK(json_bool(v, "folder", 0) == 1); }
    json_free(&d);
    free(j);
    CHECK(want && n >= 1);
    int plan = clean_plan(scan, &want, 1);
    wait_job(&p);
    CHECK(count(p.plan, "ready") == 1 && json_bool(p.plan, "named", 0) == 1 && num(p.plan, "deleteItems") == 0);
    poll_free(&p);
    /* the app comes back between the plan and the action: its folder stays */
    put(".local/share/lordos/apps/gone-app/manifest.json", "{}");
    CHECK(clean_execute(plan) == plan);
    wait_job(&p);
    CHECK(count(p.plan, "done") == 0 && count(p.plan, "skipped") == 1);
    poll_free(&p);
    CHECK(exists(".local/share/lordos/appdata/gone-app/data.bin"));
    char f[PATH_MAX * 2];
    path_of(f, sizeof f, ".local/share/lordos/apps/gone-app/manifest.json");
    CHECK(!unlink(f));
    path_of(f, sizeof f, ".local/share/lordos/apps/gone-app");
    CHECK(!rmdir(f));
    /* to the Trash, whole, and back */
    scan = run_scan(&p);
    poll_free(&p);
    n = all_ids(ids, 8);
    plan = clean_plan(scan, &want, 1);
    wait_job(&p);
    poll_free(&p);
    CHECK(clean_execute(plan) == plan);
    wait_job(&p);
    CHECK(count(p.plan, "done") == 1);
    poll_free(&p);
    CHECK(!exists(".local/share/lordos/appdata/gone-app") && exists(".local/share/Trash/files/gone-app/sub/more") && exists(".local/share/lordos/appdata/passwords/state"));
    CHECK(!clean_restore(plan, want) && exists(".local/share/lordos/appdata/gone-app/data.bin"));
    /* a theme without the folder of system apps can't tell either, and passwords would look removed */
    char empty[PATH_MAX * 2];
    path_of(empty, sizeof empty, "no-such-assets");
    clean_set_sysapps(empty);
    run_scan(&p);
    CHECK(!has_candidate("gone-app") && !has_candidate("passwords"));
    poll_free(&p);
    /* without knowing where the system's apps are, nothing is offered */
    clean_set_sysapps(NULL);
    run_scan(&p);
    CHECK(!has_candidate("gone-app"));
    poll_free(&p);
    clean_cancel(1);
    clean_rules_override(&base, 1);
}

static void test_system_tmp(void) {
    clean_rules_override(NULL, 0);
    wipe();
    char tmp[PATH_MAX * 2];
    path_of(tmp, sizeof tmp, "faketmp");
    clean_test_tmp = tmp;
    put("faketmp/old.dat", "x");
    put("faketmp/new.dat", "x");
    put("faketmp/dir/old2.dat", "x");
    set_old("faketmp/old.dat");
    set_old("faketmp/dir/old2.dat");
    link_to("old.dat", "faketmp/link");
    Poll p;
    int scan = run_scan(&p);
    CHECK(!strcmp(p.state, "done"));
    CHECK(has_candidate("faketmp/old.dat") && has_candidate("faketmp/dir/old2.dat") && !has_candidate("new.dat"));
    poll_free(&p);
    /* measured only: no plan can take it, by rule or by id */
    const char *const names[] = { "system-tmp" };
    int plan = clean_plan_rules(scan, names, 1);
    CHECK(plan > 0);
    wait_job(&p);
    CHECK(count(p.plan, "unsupported") == 2 && count(p.plan, "ready") == 0);
    poll_free(&p);
    CHECK(clean_execute(plan) == plan);
    wait_job(&p);
    CHECK(count(p.plan, "done") == 0);
    poll_free(&p);
    CHECK(exists("faketmp/old.dat") && exists("faketmp/dir/old2.dat"));
    clean_test_tmp = "/nonexistent-clean-tmp";
    clean_cancel(1);
    /* the table refuses any other system root, and any action on one */
    CleanRule r = good();
    r.root = "tmp"; r.system_root = 1; r.action = CLEAN_ACT_NONE; r.risk = CLEAN_RISK_REVIEW;
    char why[160];
    CHECK(!clean_rule_check(&r, why, sizeof why));
    r.action = CLEAN_ACT_TRASH;
    CHECK(clean_rule_check(&r, why, sizeof why));
    r.action = CLEAN_ACT_NONE; r.root = "etc";
    CHECK(clean_rule_check(&r, why, sizeof why));
    CleanRule l = good();
    l.leftover = 1;
    CHECK(clean_rule_check(&l, why, sizeof why));
    clean_rules_override(&base, 1);
}

/* ---- build outputs of projects ---- */

#define PROJECT_RULE(i, pat, k, age) { .id = i, .version = 1, .category = "projects", .root = ".", .pattern = pat, .risk = CLEAN_RISK_REVIEW, \
                                       .action = CLEAN_ACT_TRASH, .text_key = "cleaner.rule." i, .explicit_only = 1, .project = k, .min_age_days = age }

static const CleanRule project_rules[] = {
    PROJECT_RULE("project-node", "node_modules", 1, 60), PROJECT_RULE("project-rust", "target", 2, 0), PROJECT_RULE("project-maven", "target", 3, 0),
    PROJECT_RULE("project-js", ".next", 4, 0), PROJECT_RULE("project-python-tools", ".pytest_cache", 5, 0), PROJECT_RULE("project-venv", ".venv", 6, 0),
    PROJECT_RULE("project-gradle", "build", 7, 0), PROJECT_RULE("project-dart", "build", 8, 0),
};

static void set_age(const char *rel, int days) {
    char f[PATH_MAX * 2];
    time_t t = time(NULL) - (time_t)days * 86400;
    struct timespec tm[2] = { { t, 0 }, { t, 0 } };
    path_of(f, sizeof f, rel);
    CHECK(!utimensat(AT_FDCWD, f, tm, AT_SYMLINK_NOFOLLOW));
}

/* the folder, every file and every folder in it */
static void age_all(const char *rel, int days) {
    char f[PATH_MAX * 2];
    path_of(f, sizeof f, rel);
    DIR *d = opendir(f);
    if (d) {
        struct dirent *e;
        while ((e = readdir(d))) {
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
            char sub[PATH_MAX];
            if ((size_t)snprintf(sub, sizeof sub, "%s/%s", rel, e->d_name) >= sizeof sub) abort();
            age_all(sub, days);
        }
        closedir(d);
    }
    set_age(rel, days);
}

/* the id of the candidate whose path ends in tail, 0 if none */
static uint32_t candidate_id(const char *tail) {
    char *j = clean_results(0, 0, CLEAN_PAGE_MAX);
    JDoc d = { 0 };
    uint32_t id = 0;
    if (!j || json_parse(j, strlen(j), &d, NULL, 0)) abort();
    for (const JVal *v = json_get(d.root, "items")->kid; v; v = v->next) {
        const char *q = json_str(v, "path");
        size_t a = strlen(q), b = strlen(tail);
        if (a >= b && !strcmp(q + a - b, tail)) id = (uint32_t)json_num(v, "id", 0);
    }
    json_free(&d);
    free(j);
    return id;
}

static void make_node_project(const char *dir) {
    char f[256];
    snprintf(f, sizeof f, "%s/package.json", dir);
    put(f, "{}");
    snprintf(f, sizeof f, "%s/node_modules/dep/index.js", dir);
    put(f, "x");
    snprintf(f, sizeof f, "%s/src/a/b/main.js", dir);
    put(f, "x");
}

static void test_projects(void) {
    clean_rules_override(project_rules, (int)(sizeof project_rules / sizeof *project_rules));
    wipe();
    make_node_project("idle");
    make_node_project("recent");
    make_node_project("edited");
    age_all("idle", 90);
    age_all("edited", 90);
    set_age("edited/src/a/b/main.js", 0);           /* edited in place: its folders keep their old time */
    put("rusty/Cargo.toml", "x");
    put("rusty/target/debug/app", "x");
    put("bare/target/thing", "x");
    put("tagged/target/CACHEDIR.TAG", "x");
    put(".hidden/deep/Cargo.toml", "x");
    put(".hidden/deep/target/thing", "x");
    put("go/src/Cargo.toml", "x");
    put("go/src/target/thing", "x");
    put("py-good/pyproject.toml", "x");
    put("py-good/.venv/pyvenv.cfg", "x");
    put("py-nocfg/requirements.txt", "x");
    put("py-nocfg/.venv/lib/x", "x");
    put("py-nomanifest/.venv/pyvenv.cfg", "x");
    Poll p;
    int scan = run_scan(&p);
    CHECK(!strcmp(p.state, "done"));
    poll_free(&p);
    CHECK(has_candidate("idle/node_modules"));
    CHECK(!has_candidate("recent/node_modules"));
    CHECK(!has_candidate("edited/node_modules"));
    CHECK(has_candidate("rusty/target"));
    CHECK(!has_candidate("bare/target"));
    CHECK(has_candidate("tagged/target"));
    CHECK(!has_candidate(".hidden/") && !has_candidate("go/src"));
    CHECK(has_candidate("py-good/.venv"));
    CHECK(!has_candidate("py-nocfg") && !has_candidate("py-nomanifest"));
    /* chosen one by one, never by category */
    const char *const names[] = { "project-node" };
    CHECK(clean_plan_rules(scan, names, 1) == CLEAN_E_BADID);
    /* what proved it is gone after the scan */
    uint32_t id = candidate_id("idle/node_modules");
    CHECK(id > 0);
    put("idle/keep.txt", "x");
    age_all("idle/keep.txt", 90);
    char f[PATH_MAX * 2];
    path_of(f, sizeof f, "idle/package.json");
    CHECK(!unlink(f));
    int plan = clean_plan(scan, &id, 1);
    CHECK(plan > 0);
    wait_job(&p);
    CHECK(count(p.plan, "changed") == 1 && count(p.plan, "ready") == 0);
    poll_free(&p);
    CHECK(exists("idle/node_modules/dep/index.js"));
    /* or between the plan and the action */
    put("idle/package.json", "{}");
    age_all("idle/package.json", 90);       /* the proof comes back, the project stays idle */
    plan = clean_plan(scan, &id, 1);
    CHECK(plan > 0);
    wait_job(&p);
    CHECK(count(p.plan, "ready") == 1);
    poll_free(&p);
    CHECK(!unlink(f));
    CHECK(clean_execute(plan) == plan);
    wait_job(&p);
    CHECK(count(p.plan, "done") == 0);
    poll_free(&p);
    CHECK(exists("idle/node_modules/dep/index.js"));
    /* a real run: to the Trash, whole, and back */
    put("idle/package.json", "{}");
    age_all("idle/package.json", 90);       /* the proof comes back, the project stays idle */
    plan = clean_plan(scan, &id, 1);
    wait_job(&p);
    CHECK(count(p.plan, "ready") == 1);
    poll_free(&p);
    CHECK(clean_execute(plan) == plan);
    wait_job(&p);
    CHECK(count(p.plan, "done") == 1);
    poll_free(&p);
    CHECK(!exists("idle/node_modules") && exists(".local/share/Trash/files/node_modules/dep/index.js"));
    CHECK(!clean_restore(plan, id) && exists("idle/node_modules/dep/index.js"));
    clean_cancel(1);

    /* the table */
    char why[160];
    CleanRule r = project_rules[0];
    CHECK(!clean_rule_check(&r, why, sizeof why));
    r.action = CLEAN_ACT_DELETE;
    CHECK(clean_rule_check(&r, why, sizeof why));
    r = project_rules[0];
    r.explicit_only = 0;
    CHECK(clean_rule_check(&r, why, sizeof why));
    r = project_rules[0];
    r.min_age_days = 59;
    CHECK(clean_rule_check(&r, why, sizeof why));
    r = project_rules[0];
    r.project = CLEAN_PROJECT_KINDS + 1;
    CHECK(clean_rule_check(&r, why, sizeof why));
    r.project = -1;
    CHECK(clean_rule_check(&r, why, sizeof why));
    r = project_rules[0];
    r.pattern = "target";                           /* a name that kind doesn't have */
    CHECK(clean_rule_check(&r, why, sizeof why));

    /* the home folder's walk doesn't use up what the other roots get, and a kind no rule takes is left alone */
    static const CleanRule both[] = {
        PROJECT_RULE("project-node", "node_modules", 1, 60),
        { .id = "app-cache", .version = 1, .category = "cache", .root = ".var/app/*/cache", .pattern = "*", .risk = CLEAN_RISK_REVIEW, .action = CLEAN_ACT_TRASH, .text_key = "cleaner.rule.app-cache" },
    };
    clean_rules_override(both, 2);
    wipe();
    for (int i = 0; i < 60; i++) { char n[64]; snprintf(n, sizeof n, "big/f%d", i); put(n, "x"); }
    put("rusty/Cargo.toml", "x");
    put("rusty/target/app", "x");
    put(".var/app/one/cache/blob", "x");
    clean_test_max_files = 40;
    run_scan(&p);
    CHECK(!strcmp(p.state, "done") && !*json_str(p.scan, "limit") && json_bool(p.scan, "complete", 0) == 1);
    CHECK(has_candidate("one/cache/blob") && !has_candidate("rusty/target"));
    poll_free(&p);
    clean_test_max_files = CLEAN_MAX_FILES;
    /* more folders than a scan takes: said, and nothing else goes wrong */
    for (int i = 0; i < CLEAN_MAX_ROOTS + 8; i++) { char n[64]; snprintf(n, sizeof n, ".var/app/a%d/cache/blob", i); put(n, "x"); }
    run_scan(&p);
    CHECK(!strcmp(p.state, "done") && json_bool(p.scan, "complete", 1) == 0);
    CHECK(num(p.scan, "candidates") > 0 && num(p.scan, "candidates") < CLEAN_MAX_ROOTS);
    poll_free(&p);
    clean_cancel(1);

    /* more names, and a size */
    clean_rules_override(NULL, 0);
    wipe();
    put("Downloads/old.iso", "x");
    put("Downloads/young.iso", "x");
    put("Downloads/other.txt", "x");
    set_age("Downloads/old.iso", 40);
    set_age("Downloads/young.iso", 5);
    set_age("Downloads/other.txt", 40);
    put("Desktop/small.mkv", "x");
    set_age("Desktop/small.mkv", 10);
    put("Desktop/big.mkv", "");
    path_of(f, sizeof f, "Desktop/big.mkv");
    CHECK(!truncate(f, 120 << 20));
    set_age("Desktop/big.mkv", 10);
    run_scan(&p);
    poll_free(&p);
    CHECK(has_candidate("Downloads/old.iso") && !has_candidate("young.iso") && !has_candidate("other.txt"));
    CHECK(has_candidate("Desktop/big.mkv") && !has_candidate("small.mkv"));
    clean_cancel(1);
    clean_rules_override(&base, 1);
}

/* ---- the storage map: what can be given back, and what is kept between sessions ---- */

static double allocated_of(const char *rel) {
    char f[PATH_MAX * 2];
    struct stat st;
    path_of(f, sizeof f, rel);
    CHECK(!stat(f, &st));
    return (double)st.st_blocks * 512;
}

/* a folder of the tree: its node and the id of its child of that name, or -1 */
static long tree_node(int scan, long id, const char *child, double *safe, double *review, double *alloc) {
    char *j = clean_tree(scan, id, CLEAN_PAGE_MAX);
    JDoc d = { 0 };
    long found = -1;
    if (!j || json_parse(j, strlen(j), &d, NULL, 0)) abort();
    const JVal *n = json_get(d.root, "node");
    *safe = json_num(n, "safe", -1);
    *review = json_num(n, "review", -1);
    if (alloc) *alloc = json_num(n, "allocated", -1);
    for (const JVal *k = json_get(d.root, "children")->kid; k; k = k->next)
        if (child && !strcmp(json_str(k, "name"), child)) found = (long)json_num(k, "id", -1);
    json_free(&d);
    free(j);
    return found;
}

static int tree_scan(const CleanOpts *o, Poll *p) {
    int id = clean_start_kind(CLEAN_KIND_TREE, o);
    CHECK(id > 0);
    wait_job(p);
    return id;
}

/* an idle project that is used again after the scan is left alone: the time is judged again, not only the proof */
static void test_project_wakes(void) {
    clean_rules_override(project_rules, (int)(sizeof project_rules / sizeof *project_rules));
    wipe();
    make_node_project("woke");
    age_all("woke", 90);
    Poll p;
    int scan = run_scan(&p);
    poll_free(&p);
    uint32_t id = candidate_id("woke/node_modules");
    CHECK(id > 0);
    put("woke/src/deep/new.txt", "x");
    CHECK(clean_plan(scan, &id, 1) > 0);
    wait_job(&p);
    CHECK(count(p.plan, "skipped") == 1 && count(p.plan, "ready") == 0);
    poll_free(&p);
    clean_rules_override(&base, 1);
}

static void test_map(void) {
    static const CleanRule rules[] = {
        { .id = "thumbs", .version = 1, .category = "cache", .root = T, .pattern = "*.png", .risk = CLEAN_RISK_REGENERABLE, .action = CLEAN_ACT_TRASH, .text_key = "cleaner.rule.thumbs" },
        { .id = "temporary", .version = 1, .category = "temporary", .root = ".cache/tmp", .pattern = "*", .risk = CLEAN_RISK_REVIEW, .action = CLEAN_ACT_TRASH, .text_key = "cleaner.rule.temporary" },
        { .id = "measured", .version = 1, .category = "info", .root = "Measured/only", .pattern = "*", .risk = CLEAN_RISK_REVIEW, .action = CLEAN_ACT_NONE, .text_key = "cleaner.rule.measured" },
    };
    clean_rules_override(rules, 3);
    wipe();
    put_size(T "/a.png", 40000, 'a');
    put_size(T "/sub/b.png", 90000, 'b');
    put_size(".cache/tmp/c.bin", 70000, 'c');
    put_size("Measured/only/d.bin", 50000, 'd');
    double safe = allocated_of(T "/a.png") + allocated_of(T "/sub/b.png"), review = allocated_of(".cache/tmp/c.bin");
    CHECK(safe > 0 && review > 0);
    Poll p;
    run_scan(&p);
    poll_free(&p);
    int tree = tree_scan(&(CleanOpts){ 0 }, &p);
    poll_free(&p);
    double s = -1, r = -1;
    long cache = tree_node(tree, 0, ".cache", &s, &r, NULL);
    CHECK(s == safe && r == review);
    CHECK(cache > 0);
    long tmp = tree_node(tree, cache, "tmp", &s, &r, NULL);
    CHECK(s == safe && r == review && tmp > 0);
    tree_node(tree, tmp, NULL, &s, &r, NULL);
    CHECK(s == 0 && r == review);
    long measured = tree_node(tree, 0, "Measured", &s, &r, NULL);
    tree_node(tree, measured, NULL, &s, &r, NULL);
    CHECK(measured > 0 && s == 0 && r == 0);        /* nothing offered there */
    /* the other order: the rules scan after the tree */
    int scan2 = run_scan(&p);
    poll_free(&p);
    CHECK(scan2 > 0);
    tree_node(tree, 0, NULL, &s, &r, NULL);
    CHECK(s == safe && r == review);
    clean_cancel(1);

    /* a map kept between sessions */
    wipe();
    char *j = clean_saved();
    CHECK(j && !strcmp(j, "null"));
    free(j);
    put_size("Docs/a/file.bin", 60000, 'a');
    put_size("Docs/ b space/file.bin", 30000, 'b');
    tree = tree_scan(&(CleanOpts){ .remember = 1, .min_size = 1 }, &p);
    CHECK(!strcmp(p.state, "done") && num(p.scan, "candidates") == 2);
    poll_free(&p);
    double total = -1, sa = -1, re = -1, kept = -1;
    long docs = tree_node(tree, 0, "Docs", &sa, &re, &total);
    CHECK(total > 0 && docs > 0);
    char f[PATH_MAX * 2];
    struct stat st;
    path_of(f, sizeof f, ".cache/lordos/cleaner-map.txt");
    CHECK(!stat(f, &st) && (st.st_mode & 07777) == 0600);
    time_t before = time(NULL);
    j = clean_saved();
    JDoc d = { 0 };
    CHECK(j && !json_parse(j, strlen(j), &d, NULL, 0));
    CHECK(json_num(d.root, "at", 0) > 0 && json_num(d.root, "at", 0) <= (double)before);
    CHECK(json_str(d.root, "volume") && !strcmp(json_str(d.root, "volume"), "home"));
    json_free(&d);
    free(j);
    int back = tree_scan(&(CleanOpts){ .saved = 1 }, &p);
    CHECK(!strcmp(p.state, "done"));
    CHECK(num(p.scan, "savedAt") > 0 && num(p.scan, "candidates") == 0);
    poll_free(&p);
    long docs2 = tree_node(back, 0, "Docs", &sa, &re, &kept);
    CHECK(kept == total && docs2 == docs);
    CHECK(tree_node(back, docs2, " b space", &sa, &re, &kept) > 0);  /* a name stays as it was */
    uint32_t any = 1;
    CHECK(clean_plan(back, &any, 1) == CLEAN_E_BADID);
    /* damaged: the same as none, never partly read */
    static const char *const bad[] = {
        "lordos-cleaner-map 1 100 1 home\n/home/x\n0 -1 1 1 1 \n1 0 1 1 1 a/b\n",     /* a name that can't be one */
        "lordos-cleaner-map 1 100 1 home\n/home/x\n0 -1 1 1 1 \n1 5 1 1 1 name\n",    /* up >= id */
        "lordos-cleaner-map 1 100 1 home\n/home/x\n0 -1 1 1 1 \n1 1 1 1 1 name\n",
        "lordos-cleaner-map 1 100 1 home\n/home/x\n1 0 1 1 1 name\n",                 /* no root */
        "lordos-cleaner-map 1 100 1 home\n/home/x\n0 -1 1 1 1 \n3 0 1 1 1 name\nnot a line\n",
    };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        put(".cache/lordos/cleaner-map.txt", bad[i]);
        clean_start_kind(CLEAN_KIND_TREE, &(CleanOpts){ .saved = 1 });
        wait_job(&p);
        CHECK(!strcmp(p.state, "failed") && p.error && !strcmp(p.error, "nosaved"));
        poll_free(&p);
    }
    put(".cache/lordos/cleaner-map.txt", "something else\n");
    j = clean_saved();
    CHECK(j && !strcmp(j, "null"));
    free(j);
    clean_forget_saved();
    CHECK(!exists(".cache/lordos/cleaner-map.txt"));
    clean_start_kind(CLEAN_KIND_TREE, &(CleanOpts){ .saved = 1 });
    wait_job(&p);
    CHECK(!strcmp(p.state, "failed") && p.error && !strcmp(p.error, "nosaved"));
    poll_free(&p);
    /* the setting is off: nothing stays */
    tree_scan(&(CleanOpts){ .remember = 1 }, &p);
    poll_free(&p);
    CHECK(exists(".cache/lordos/cleaner-map.txt"));
    tree_scan(&(CleanOpts){ 0 }, &p);
    poll_free(&p);
    CHECK(!exists(".cache/lordos/cleaner-map.txt"));
    clean_cancel(1);
    clean_rules_override(&base, 1);
}

int main(void) {
    if (syscall(SYS_landlock_create_ruleset, NULL, 0U, 1U) < 1) { printf("clean-test: skipped: needs Landlock\n"); return 0; }
    char tmpl[] = "/tmp/clean-test.XXXXXX";
    if (!mkdtemp(tmpl) || !realpath(tmpl, H)) return 1;
    fsops_init(H, "clean-test");
    CHECK(clean_available());
    test_rules();
    base = good();
    base.root = T;
    base.pattern = "*.png";
    base.text_key = "cleaner.rule.good";
    clean_rules_override(&base, 1);
    test_scan();
    test_absent();
    test_symlinks();
    test_records();
    test_names();
    test_machines();
    test_limits();
    test_protected();
    test_execute();
    test_changed_before_plan();
    test_last_moment();
    test_cancel_execute();
    test_hardlinks();
    test_plan_input();
    test_cancel_scan();
    test_delete();
    test_trash_meanwhile();
    test_mounts();
    test_browser();
    test_rules_on_disk();
    test_models();
    test_system_rules();
    test_tree();
    test_tree_limits();
    test_dups();
    test_images();
    test_downloads();
    test_leftovers();
    test_system_tmp();
    test_projects();
    test_project_wakes();
    test_map();
    wipe();
    rmdir(H);
    printf("clean-test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
