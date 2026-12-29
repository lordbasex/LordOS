/* astore_test.c — the Store's Android section in lord-server (src/droidstore/astore.c, asjobs.c) on the recorded test
 * repository (tests/fixtures/fdroid/testrepo, its own key instead of the pinned one), no network: lord-fetch is faked,
 * build/lord-fdroid is the real one. The folder's names and records, the refresh (signature, replay, the index's hash,
 * another key), the line cache per language, icons and screenshots checked by hash, the install gates and the download's
 * checks (hash, the APK's identity), the removal through a faked admin helper. Run from server/. */
#include "../src/droidstore/asjobs.h"
#include "../src/droidstore/astore.h"
#include "../src/fetch/fdget.h"

#include "../src/sec/netconn.h"
#include "../src/adminjs.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static int bad, good;
#define CHECK(c, ...) do { if (c) good++; else { bad++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define FX "tests/fixtures/fdroid/"
#define T "build/astore-t"

/* never reached (lord-fetch is faked): fetch_connect's socket */
int netconn_socket(NcComponent comp, int fam, int type, const struct sockaddr *to, socklen_t tolen) {
    (void)comp; (void)fam; (void)type; (void)to; (void)tolen;
    errno = EPERM;
    return -1;
}

static void sh(const char *cmd) { if (system(cmd)) printf("(%s failed)\n", cmd); }
static char *slurp(const char *p, size_t *n) {
    FILE *f = fopen(p, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long k = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *b = malloc((size_t)k + 1);
    if (b && fread(b, 1, (size_t)k, f) != (size_t)k) { free(b); b = NULL; }
    fclose(f);
    if (b) { b[k] = 0; if (n) *n = (size_t)k; }
    return b;
}
static int exists(const char *p) { struct stat st; return lstat(p, &st) == 0; }
static int count_dir(const char *p) {
    char c[600];
    snprintf(c, sizeof c, "test $(ls -A %s 2>/dev/null | wc -l) -eq 0", p);
    return system(c) == 0 ? 0 : 1;
}

/* ---- lord-fetch, faked ---- */
static const char *jar = FX "testrepo/entry.jar", *idx = FX "testrepo/index-v2.json";
static int fetched[4], corrupt, fail_net;
static int slow_ms, in_flight, most_in_flight;              /* the parallel pictures' test: each fetch takes slow_ms */
static int timeouts;          /* the next fetches whose connection times out */
static int fake_fetch(int repo, int what, const char *path, uint64_t max, int wfd) {
    (void)repo;
    if (what >= 0 && what <= 3) __atomic_add_fetch(&fetched[what], 1, __ATOMIC_RELAXED);
    if (fail_net) return -1;
    if (timeouts > 0) { __atomic_sub_fetch(&timeouts, 1, __ATOMIC_RELAXED); return ETIMEDOUT; }
    if (slow_ms) {
        int now = __atomic_add_fetch(&in_flight, 1, __ATOMIC_RELAXED);
        for (int m = __atomic_load_n(&most_in_flight, __ATOMIC_RELAXED); now > m && !__atomic_compare_exchange_n(&most_in_flight, &m, now, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED);) {}
        usleep((useconds_t)slow_ms * 1000);
        __atomic_sub_fetch(&in_flight, 1, __ATOMIC_RELAXED);
    }
    char p[600];
    if (what == FDG_ENTRY) snprintf(p, sizeof p, "%s", jar);
    else if (what == FDG_INDEX) snprintf(p, sizeof p, "%s", idx);
    else snprintf(p, sizeof p, FX "testrepo%s", path);
    size_t n = 0;
    char *b = slurp(p, &n);
    if (!b) return -1;
    if (n > max) { free(b); return -1; }
    if ((corrupt & (1 << what)) && n) b[n / 2] ^= 1;
    int ok = write(wfd, b, n) == (ssize_t)n;
    free(b);
    return ok ? 0 : -1;
}

/* ---- the rest of lord-server, faked ---- */
static char lang[16] = "en";
static const char *get_lang(void) { return lang; }
static int ready, running = 1;
static int android_ready(void) { return ready; }
static int android_running(void) { return running; }
static char sent_action[64], sent_arg[400];
static int sent;
static int admin_send(const char *action, const char *arg, size_t len) {
    snprintf(sent_action, sizeof sent_action, "%s", action);
    snprintf(sent_arg, sizeof sent_arg, "%.*s", (int)len, arg);
    sent++;
    return 77;
}

/* the job's last event (its end), after waiting for the workers */
static AsjEvent ends[64];
static int nends;
static void drain(void) {
    AsjEvent e[64];
    for (int k; (k = asj_take(e, 64)) > 0;)
        for (int i = 0; i < k; i++) if (e[i].state && nends < 64) ends[nends++] = e[i];
}
/* How long a job, the queue or an admin request may take. Generous on purpose: the jobs fsync what they write, and under
 * a parallel test run on a busy spinning disk one fsync can take seconds; a fixed 10 s wait once timed out there and the
 * checks after it raced the job still running (acomm-test, PR #472). A wait returns as soon as its condition holds, so a
 * fast machine pays nothing for this. */
#define JOB_WAIT_S 180
static double mono_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + t.tv_nsec / 1e9; }
static const AsjEvent *end_of(int job) {
    for (double end = mono_s() + JOB_WAIT_S; mono_s() < end;) {
        drain();
        for (int i = nends - 1; i >= 0; i--) if (ends[i].job == job) return &ends[i];
        usleep(25000);
    }
    printf("astore-test: job %d didn't end within %d s\n", job, JOB_WAIT_S);
    return NULL;
}
static void wait_idle(const char *what) { CHECK(asj_wait_idle(JOB_WAIT_S * 1000) == 0, "%s: the job queue went idle within %d s", what, JOB_WAIT_S); }
/* until the admin helper got its n-th request (the job's admin step is handed over by asj_poll) */
static void wait_sent(int n, int job) {
    for (double end = mono_s() + JOB_WAIT_S; sent < n && mono_s() < end;) { asj_poll(); usleep(10000); }
    if (sent < n) printf("astore-test: job %d sent no admin request %d within %d s\n", job, n, JOB_WAIT_S);
}
static const char *err_of(int job) { const AsjEvent *e = end_of(job); return !e ? "(no end)" : e->state > 0 ? "" : e->error; }

static void pure(void) {
    /* M2 (microG): the two names only from microG's repository, and nothing else from it; microG's own certificate */
    CHECK(as_repo_index("microg") == AS_REPO_MICROG && AS_REPO_MICROG >= AS_REPOS_PUBLIC, "microG's repository is not public");
    CHECK(as_pkg_allowed(AS_REPO_MICROG, "com.google.android.gms") && as_pkg_allowed(AS_REPO_MICROG, "com.android.vending") &&
          !as_pkg_allowed(AS_REPO_MICROG, "com.google.android.gsf") && !as_pkg_allowed(AS_REPO_MICROG, "org.example.hello"),
          "microG's repository gives its two packages only");
    CHECK(!as_pkg_allowed(0, "com.google.android.gms") && !as_pkg_allowed(1, "com.android.vending") && as_pkg_allowed(0, "org.example.hello") &&
          !as_pkg_allowed(-1, "org.example.hello") && !as_pkg_allowed(AS_ORIGINS, "org.example.hello"), "and nobody else gives them");
    /* the "Comerciales" origin (AS_REPO_COMM, never an FQ_FDROID repository): anything but microG's two names */
    CHECK(as_pkg_allowed(AS_REPO_COMM, "org.example.hello") && !as_pkg_allowed(AS_REPO_COMM, "com.google.android.gms") &&
          !as_pkg_allowed(AS_REPO_COMM, "com.android.vending") && !strcmp(as_origin_id(AS_REPO_COMM), "commercial") &&
          as_repo_index("commercial") == AS_REPO_COMM && !fdg_host(AS_REPO_COMM), "the commercial origin");
    CHECK(as_signer_pin(AS_REPO_MICROG, "com.google.android.gms") && !strcmp(as_signer_pin(AS_REPO_MICROG, "com.android.vending"), AS_MICROG_CERT) &&
          !as_signer_pin(0, "com.google.android.gms") && !as_signer_pin(AS_REPO_MICROG, "org.example.hello"), "the signer pin");
    CHECK(!strcmp(fdg_host(AS_REPO_MICROG), "microg.org") && !strcmp(fdg_fingerprint(AS_REPO_MICROG), AS_MICROG_CERT) &&
          fdg_request_ok(AS_REPO_MICROG, FDG_ENTRY, "/entry.jar", 1024), "X11+: microg.org, its key");
    {
        AsInst in2[3] = { { "com.google.android.gms", "microg", 252432036, 1 }, { "com.android.vending", "fdroid", 90000000, 1 },
                          { "com.android.vending", "microg", 84022636, 1 } };
        CHECK(as_microg_current(in2, 3, "com.google.android.gms", 252432036) && as_microg_current(in2, 3, "com.google.android.gms", 1) &&
              !as_microg_current(in2, 3, "com.google.android.gms", 252432037), "update: gms current, or older");
        CHECK(as_microg_current(in2, 3, "com.android.vending", 84022636) && !as_microg_current(in2, 3, "com.android.vending", 84022637) &&
              !as_microg_current(in2, 2, "com.android.vending", 1), "update: only microG's own record counts");
        CHECK(!as_microg_current(NULL, 0, "com.android.vending", 1), "update: nothing installed");
    }
    /* lord.admin.request (js_sys.c) never sends the Store's actions nor user-verify for JavaScript */
    CHECK(admin_js_refused("android-app-install") && admin_js_refused("android-app-remove") && admin_js_refused("user-verify") &&
          admin_js_refused("android-adb") && !admin_js_refused("android-adb2") && !admin_js_refused("android-start") && !admin_js_refused("android-app-install2") && !admin_js_refused("android-app") &&
          !admin_js_refused(""), "lord.admin.request refuses android-app-install, android-app-remove and user-verify");
    CHECK(as_pkg_ok("org.example.hello") && !as_pkg_ok("hello") && !as_pkg_ok("a..b") && !as_pkg_ok("../x.y") && !as_pkg_ok(""), "packages");
    char p[300];
    memset(p, 'a', sizeof p);
    p[1] = '.';
    p[200] = 0;
    CHECK(as_pkg_ok(p), "200 bytes");
    p[200] = 'a';
    p[201] = 0;
    CHECK(!as_pkg_ok(p), "201 bytes refused");
    CHECK(as_code("1") == 1 && as_code("9223372036854775807") == 9223372036854775807LL && as_code("0") < 0 &&
          as_code("9223372036854775808") < 0 && as_code("01") < 0 && as_code("-1") < 0 && as_code("1a") < 0, "versionCodes");
    CHECK(as_replay_check(100, 0, 0) == 0 && as_replay_check(100, 100, 100) == 0 && as_replay_check(99, 100, 0) != 0 &&
          as_replay_check(99, 0, 100) != 0, "the replay rule");
    char n[300];
    const char *H = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
    CHECK(!as_asset_name(H, "/a/icon.png", n, sizeof n) && !strncmp(n, H, 64) && !strcmp(n + 64, ".png"), "asset name");
    CHECK(!as_asset_name(H, "/a/icon.svg", n, sizeof n) && !strcmp(n, H), "only png/jpg/webp keep an extension (never .svg)");
    CHECK(as_asset_name("0123", "/a/icon.png", n, sizeof n) != 0, "a short hash refused");
    CHECK(!as_apk_name("org.example.hello", 3, n, sizeof n) && !strcmp(n, "org.example.hello_3.apk"), "apk name");
    char pk[AS_PKG_MAX + 1], sg[65], line[1200], lin[FD_LINEAGE_MAX][65];
    long long code = 0;
    int ms = 0, nl = -1;
    const char *O1 = "1111111111111111111111111111111111111111111111111111111111111111";
    const char *O2 = "2222222222222222222222222222222222222222222222222222222222222222";
    snprintf(line, sizeof line, "P\torg.example.hello\t3\t%s\t21\t\n", H);
    CHECK(!as_parse_p(line, strlen(line), pk, &code, sg, &ms, lin, &nl) && !strcmp(pk, "org.example.hello") && code == 3 &&
          !strcmp(sg, H) && ms == 21 && nl == 0, "P line");
    snprintf(line, sizeof line, "P\torg.example.hello\t3\t%s\t-1\t\n", H);
    CHECK(!as_parse_p(line, strlen(line), pk, &code, sg, &ms, lin, &nl) && ms == -1, "P line, no minSdk");
    snprintf(line, sizeof line, "P\torg.example.hello\t3\t%s\t21\n", H);
    CHECK(as_parse_p(line, strlen(line), pk, &code, sg, &ms, lin, &nl) != 0, "the old five-field P line refused");
    snprintf(line, sizeof line, "P\torg.example.hello\t3\t%s\t21\t\nP\tx.y\t1\t%s\t1\t\n", H, H);
    CHECK(as_parse_p(line, strlen(line), pk, &code, sg, &ms, lin, &nl) != 0, "two P lines refused");
    snprintf(line, sizeof line, "V\torg.example.hello\t3\t%s\t21\t\n", H);
    CHECK(as_parse_p(line, strlen(line), pk, &code, sg, &ms, lin, &nl) != 0, "not a P line");
    /* the lineage: older certificates whose rotation to the signer verified, oldest first */
    snprintf(line, sizeof line, "P\torg.example.hello\t3\t%s\t21\t%s,%s\n", H, O1, O2);
    CHECK(!as_parse_p(line, strlen(line), pk, &code, sg, &ms, lin, &nl) && nl == 2 && !strcmp(lin[0], O1) && !strcmp(lin[1], O2) &&
          !strcmp(sg, H), "P line with a lineage");
    CHECK(as_p_signer_ok(H, sg, (const char (*)[65])lin, nl) && as_p_signer_ok(O1, sg, (const char (*)[65])lin, nl) &&
          as_p_signer_ok(O2, sg, (const char (*)[65])lin, nl), "the index's signer matches the signer or a lineage certificate");
    const char *O3 = "3333333333333333333333333333333333333333333333333333333333333333";
    CHECK(!as_p_signer_ok(O3, sg, (const char (*)[65])lin, nl) && !as_p_signer_ok("", sg, (const char (*)[65])lin, nl) &&
          !as_p_signer_ok(O1, sg, (const char (*)[65])lin, 0), "a signer in neither refused (and the lineage only when it came)");
    {
        char big[FD_LINEAGE_MAX * 65 + 70];
        size_t o = 0;
        for (int i = 0; i < FD_LINEAGE_MAX; i++) o += (size_t)snprintf(big + o, sizeof big - o, "%s%064x", i ? "," : "", i + 1);
        snprintf(line, sizeof line, "P\torg.example.hello\t9223372036854775807\t%s\t36\t%s\n", H, big);
        CHECK(!as_parse_p(line, strlen(line), pk, &code, sg, &ms, lin, &nl) && nl == FD_LINEAGE_MAX, "a full lineage (%zu bytes)", strlen(line));
        snprintf(big + o, sizeof big - o, ",%064x", 99);
        snprintf(line, sizeof line, "P\torg.example.hello\t3\t%s\t36\t%s\n", H, big);
        CHECK(as_parse_p(line, strlen(line), pk, &code, sg, &ms, lin, &nl) != 0, "over FD_LINEAGE_MAX refused");
    }
    const char *badlin[] = { "1111", "1111111111111111111111111111111111111111111111111111111111111111,",
        ",1111111111111111111111111111111111111111111111111111111111111111",
        "1111111111111111111111111111111111111111111111111111111111111111;2222222222222222222222222222222222222222222222222222222222222222",
        "1111111111111111111111111111111111111111111111111111111111111111,1111111111111111111111111111111111111111111111111111111111111111",
        "ABCDEF1111111111111111111111111111111111111111111111111111111111", NULL };
    for (int i = 0; badlin[i]; i++) {
        snprintf(line, sizeof line, "P\torg.example.hello\t3\t%s\t21\t%s\n", H, badlin[i]);
        CHECK(as_parse_p(line, strlen(line), pk, &code, sg, &ms, lin, &nl) != 0, "malformed lineage %d refused", i);
    }
    snprintf(line, sizeof line, "P\torg.example.hello\t3\t%s\t21\t%s,%s\n", H, O1, H);
    CHECK(as_parse_p(line, strlen(line), pk, &code, sg, &ms, lin, &nl) != 0, "the signer in its own lineage refused");
    AsInst in[8];
    const char *tsv = "org.example.a\t3\tfdroid\t1700000000000\n../x\t1\tfdroid\t1\norg.example.b\t0\tfdroid\t1\norg.example.c\t5\tizzyondroid\t2\njunk\n";
    int k = as_installed_parse(tsv, strlen(tsv), in, 8);
    CHECK(k == 2 && !strcmp(in[0].pkg, "org.example.a") && in[0].code == 3 && !strcmp(in[1].repo, "izzyondroid"), "installed.tsv: %d good lines", k);
    CHECK(as_repo_index("fdroid") == 0 && as_repo_index("izzyondroid") == 1 && as_repo_index("x") < 0, "repository ids");
}

int main(void) {
    char cwd[400], home[600], fdroid[600], fp[80], other[80], path[900];
    if (!getcwd(cwd, sizeof cwd)) return 1;
    pure();

    size_t n = 0;
    char *f = slurp(FX "fingerprint.txt", &n);
    snprintf(fp, sizeof fp, "%.64s", f ? f : "");
    free(f);
    f = slurp(FX "other-fingerprint.txt", &n);
    snprintf(other, sizeof other, "%.64s", f ? f : "");
    free(f);
    sh("rm -rf " T " && mkdir -p " T "/home");
    snprintf(home, sizeof home, "%s/" T "/home", cwd);
    snprintf(fdroid, sizeof fdroid, "%s/build/lord-fdroid", cwd);
    if (!exists(fdroid)) { printf("astore-test: skipped: needs build/lord-fdroid\n"); return 0; }
    /* leftovers of an earlier session are swept at the start */
    sh("mkdir -p " T "/home/.local/share/lordos/android/store/apk && chmod -R 700 " T "/home/.local");
    sh("echo x > " T "/home/.local/share/lordos/android/store/apk/old.apk");
    asj_set_fetch(fake_fetch);
    asj_set_fingerprint(0, fp);
    AsjCfg cfg = { .home = home, .fetch_bin = "", .fdroid_bin = fdroid, .lang = get_lang, .android_ready = android_ready, .android_running = android_running, .admin_send = admin_send };
    CHECK(asj_init(&cfg) == 0, "init");
    CHECK(!exists(T "/home/.local/share/lordos/android/store/apk/old.apk"), "apk/ swept at the start");
    CHECK(asj_set_repo(1, 0) == 0, "IzzyOnDroid off");
    wait_idle("IzzyOnDroid off");
    AsjRepo rs;
    asj_repo(1, &rs);
    CHECK(!rs.on, "its switch kept");
    asj_repo(0, &rs);
    CHECK(rs.on && rs.updated == 0 && rs.apps == 0, "F-Droid on, never fetched");

    /* ---- the refresh ---- */
    int job = asj_refresh();
    CHECK(job > 0, "refresh job");
    CHECK(!strcmp(err_of(job), ""), "refresh ok: %s", err_of(job));
    asj_repo(0, &rs);
    CHECK(rs.updated > 0 && rs.apps >= 5 && !rs.error[0], "F-Droid: %lld, %d apps, '%s'", rs.updated, rs.apps, rs.error);
    asj_lock();
    const AsCatalog *c = asj_catalog();
    const AsApp *a = as_find(c, 0, "org.example.hello");
    CHECK(a && !strcmp(a->name, "Hello") && a->nv == 2, "hello in the catalog");
    CHECK(a && as_find_version(a, 3) && !as_find_version(a, 4), "its versions");
    CHECK(!as_find(c, 0, "bad..name") && !as_find(c, 1, "org.example.hello"), "a bad package isn't there; IzzyOnDroid is off");
    a = as_find(c, 0, "org.example.armgame");
    CHECK(a && a->nv == 1 && as_compat(&a->v[0], AS_SDK) == AS_INCOMPATIBLE, "ARM only: incompatible");
    a = as_find(c, 0, "org.example.huge");
    CHECK(a && a->nv == 1 && as_compat(&a->v[0], AS_SDK) == AS_TOO_BIG, "3 GiB: too big");
    a = as_find(c, 0, "org.example.x86app");
    CHECK(a && a->nv == 1 && as_compat(&a->v[0], AS_SDK) == AS_OK, "x86_64: compatible");
    asj_unlock();
    CHECK(exists(T "/home/.local/share/lordos/android/store/fdroid/index-v2.json") &&
          exists(T "/home/.local/share/lordos/android/store/fdroid/lines-en"), "the pair and the line cache kept");
    CHECK(count_dir(T "/home/.local/share/lordos/android/store/tmp") == 0, "tmp/ empty");
    int idx_before = fetched[FDG_INDEX];
    job = asj_refresh();
    CHECK(!strcmp(err_of(job), "") && fetched[FDG_INDEX] == idx_before, "the same entry: the index isn't fetched again");
    /* ws237 e2e: a refresh's connection that timed out is tried once more (and only once) */
    {
        int ent = fetched[FDG_ENTRY];
        timeouts = 1;
        job = asj_refresh();
        CHECK(!strcmp(err_of(job), "") && fetched[FDG_ENTRY] == ent + 2, "a timed-out connection tried once more: '%s', %d fetches",
              err_of(job), fetched[FDG_ENTRY] - ent);
        ent = fetched[FDG_ENTRY];
        timeouts = 2;
        job = asj_refresh();
        CHECK(!strcmp(err_of(job), "android.net") && fetched[FDG_ENTRY] == ent + 2, "timed out twice: android.net, no third try (%d)",
              fetched[FDG_ENTRY] - ent);
        timeouts = 0;
        job = asj_refresh();
        CHECK(!strcmp(err_of(job), ""), "then it works again: %s", err_of(job));
    }

    /* the language: another line cache from the same pair */
    snprintf(lang, sizeof lang, "es");
    job = asj_ensure_loaded();
    CHECK(job > 0 && !strcmp(err_of(job), ""), "load in es");
    asj_lock();
    a = as_find(asj_catalog(), 0, "org.example.hello");
    CHECK(a && !strcmp(a->name, "Hola"), "Spanish names: %s", a ? a->name : "-");
    asj_unlock();
    CHECK(exists(T "/home/.local/share/lordos/android/store/fdroid/lines-es"), "lines-es kept");

    /* ---- icons and screenshots ---- */
    char err[ASJ_ERR_MAX];
    job = asj_asset(0, "org.example.hello", 0, 0, err);
    const AsjEvent *e = end_of(job);
    CHECK(job > 0 && e && e->state > 0 && strstr(e->file, "/assets/a5854739"), "icon: %s", e ? e->file : "-");
    if (e && e->state > 0) {
        char *got = slurp(e->file, &n), *want = slurp(FX "testrepo/org.example.hello/en-US/icon.png", NULL);
        CHECK(got && want && n == 123 && !memcmp(got, want, n), "the icon's bytes");
        free(got);
        free(want);
    }
    job = asj_asset(0, "org.example.hello", 1, 1, err);
    CHECK(job > 0 && !strcmp(err_of(job), ""), "the second Spanish screenshot");
    CHECK(asj_asset(0, "org.example.hello", 1, 5, err) == 0 && !strcmp(err, "android.unknownApp"), "no such screenshot");
    CHECK(asj_asset(0, "org.example.nothere", 0, 0, err) == 0, "no such app");
    corrupt = 1 << FDG_FILE;
    job = asj_asset(0, "org.example.hello", 1, 0, err);
    CHECK(job > 0 && !strcmp(err_of(job), "android.hash"), "a changed screenshot refused: %s", err_of(job));
    corrupt = 0;
    /* ws235: an app page's pictures don't wait behind the cards' icons: ASJ_ASSET_WORKERS fetches at a time, each one
     * checked by size and SHA-256 as before (the cache emptied first, so every one is fetched) */
    {
        CHECK(system("rm -f " T "/home/.local/share/lordos/android/store/assets/*") == 0, "assets emptied");
        slow_ms = 300;
        int jobs[3] = { asj_asset(0, "org.example.hello", 0, 0, err), asj_asset(0, "org.example.hello", 1, 0, err), asj_asset(0, "org.example.hello", 1, 1, err) };
        int good = 0;
        for (int i = 0; i < 3; i++) { const AsjEvent *x = jobs[i] > 0 ? end_of(jobs[i]) : NULL; good += x && x->state > 0 && x->file[0]; }
        CHECK(good == 3, "three pictures at once: %d fetched and checked", good);
        CHECK(most_in_flight >= 2 && most_in_flight <= ASJ_ASSET_WORKERS, "fetched in parallel: %d at most", most_in_flight);
        corrupt = 1 << FDG_FILE;
        CHECK(system("rm -f " T "/home/.local/share/lordos/android/store/assets/*") == 0, "assets emptied again");
        int bad1 = asj_asset(0, "org.example.hello", 0, 0, err), bad2 = asj_asset(0, "org.example.hello", 1, 1, err);
        CHECK(!strcmp(err_of(bad1), "android.hash") && !strcmp(err_of(bad2), "android.hash"), "in parallel, a changed picture is still refused");
        corrupt = 0;
        slow_ms = 0;
        CHECK(count_dir(T "/home/.local/share/lordos/android/store/tmp") == 0, "no .part left");
    }

    /* ---- install: the gates ---- */
    CHECK(asj_install(0, "org.example.armgame", 7, err) == 0 && !strcmp(err, "android.incompatible"), "ARM: %s", err);
    CHECK(asj_install(0, "org.example.huge", 1, err) == 0 && !strcmp(err, "android.tooBig"), "huge: %s", err);
    CHECK(asj_install(0, "org.example.hello", 4, err) == 0 && !strcmp(err, "android.unknownApp"), "no such version: %s", err);
    CHECK(asj_install(0, "org.example.nothere", 1, err) == 0 && !strcmp(err, "android.unknownApp"), "no such app: %s", err);
    CHECK(asj_install(1, "org.example.hello", 3, err) == 0 && !strcmp(err, "android.unknownApp"), "IzzyOnDroid is off: %s", err);
    /* M2: microG's repository never through install(), its names never from another repository */
    CHECK(asj_install(AS_REPO_MICROG, "com.google.android.gms", 1, err) == 0 && !strcmp(err, "android.unknownApp"), "microg repo via install: %s", err);
    CHECK(asj_install(0, "com.google.android.gms", 1, err) == 0 && !strcmp(err, "android.unknownApp"), "gms from F-Droid: %s", err);
    CHECK(asj_install(0, "com.android.vending", 1, err) == 0 && !strcmp(err, "android.unknownApp"), "vending from F-Droid: %s", err);
    /* the microG job against a repository with other apps (the test one under its key): nothing of it is taken */
    {
        asj_set_fingerprint(AS_REPO_MICROG, fp);
        int mj = asj_microg(1, err);
        CHECK(mj > 0, "microG job queued: %s", err);
        CHECK(!strcmp(err_of(mj), "android.unknownApp"), "a repository without microG's packages: %s", err_of(mj));
        asj_lock();
        const AsCatalog *cc = asj_catalog();
        int leaked = 0;
        for (int i = 0; i < cc->napps; i++) if (cc->apps[i].repo == AS_REPO_MICROG) leaked = 1;
        asj_unlock();
        CHECK(!leaked, "microG's repository never in the Store's catalog");
        AsjRepo mr;
        asj_repo(AS_REPO_MICROG, &mr);
        CHECK(!mr.on, "and never one of the person's switches");
        CHECK(asj_set_repo(AS_REPO_MICROG, 1) != 0, "its switch can't be turned on");
        asj_set_fingerprint(AS_REPO_MICROG, NULL);
        mj = asj_microg(0, err);
        CHECK(mj > 0 && !strcmp(err_of(mj), ""), "microG off with nothing installed: %s", err_of(mj));
    }
    CHECK(asj_install(0, "../x.y", 1, err) == 0, "a bad package");
    /* the server's APK isn't the index's: refused by its hash, nothing kept */
    job = asj_install(0, "org.example.x86app", 1, err);
    CHECK(job > 0 && !strcmp(err_of(job), "android.hash"), "tampered APK: %s", err_of(job));
    CHECK(count_dir(T "/home/.local/share/lordos/android/store/apk") == 0, "apk/ empty after a refusal");
    /* hello 3's file has the index's hash but isn't an APK (the fixture is padding): lord-fdroid --apk refuses it */
    job = asj_install(0, "org.example.hello", 3, err);
    CHECK(job > 0 && !strcmp(err_of(job), "android.apkMismatch"), "not the APK the index names: %s", err_of(job));
    CHECK(count_dir(T "/home/.local/share/lordos/android/store/apk") == 0, "apk/ empty");
    CHECK(sent == 0, "no admin request for a refused APK");
    fail_net = 1;
    job = asj_install(0, "org.example.hello", 3, err);
    CHECK(job > 0 && !strcmp(err_of(job), "android.net"), "no network: %s", err_of(job));
    fail_net = 0;
    /* updates only from the origin it was installed from (security review L1): an app the commercial origin installed
     * is refused from F-Droid before anything is fetched; another origin's record (IzzyOnDroid) is not this rule's */
    {
        int st = as_open_dir(home);
        CHECK(st >= 0 && !as_installed_set(st, "org.example.hello", 2, "commercial", 1), "a commercial record");
        int files = fetched[FDG_FILE];
        job = asj_install(0, "org.example.hello", 3, err);
        CHECK(job > 0 && !strcmp(err_of(job), "android.otherOrigin"), "installed by the commercial origin: refused from F-Droid: %s", err_of(job));
        CHECK(fetched[FDG_FILE] == files, "nothing downloaded");
        CHECK(!as_installed_set(st, "org.example.hello", 2, "izzyondroid", 1), "an IzzyOnDroid record");
        job = asj_install(0, "org.example.hello", 3, err);
        CHECK(job > 0 && !strcmp(err_of(job), "android.apkMismatch") && fetched[FDG_FILE] == files + 1, "another public origin goes on (refused later, as before): %s", err_of(job));
        CHECK(!as_installed_set(st, "org.example.hello", 0, NULL, 0), "the record gone");
        if (st >= 0) close(st);
    }

    /* ---- remove ---- */
    CHECK(asj_remove("com.android.settings", 1, err) == 0 && !strcmp(err, "android.removeRefused"), "a system app");
    CHECK(asj_remove("org.lordos.thing", 1, err) == 0 && !strcmp(err, "android.removeRefused"), "LordOS's own");
    CHECK(asj_remove("org.example.hello", 0, err) == 0 && !strcmp(err, "android.notInstalled"), "not installed");
    int store = as_open_dir(home);
    CHECK(store >= 0 && as_installed_set(store, "org.example.hello", 3, "fdroid", 1) == 0, "a record");
    ready = 1;
    job = asj_remove("org.example.hello", 0, err);
    CHECK(job > 0, "remove job: %s", err);
    wait_sent(1, job);
    CHECK(sent == 1 && !strcmp(sent_action, "android-app-remove") && !strcmp(sent_arg, "org.example.hello"), "the admin request: %s %s", sent_action, sent_arg);
    CHECK(asj_admin_reply(76, "OK", "android.removed") == 0, "another id isn't ours");
    CHECK(asj_admin_reply(77, "OK", "android.removed") == 1, "ours");
    CHECK(!strcmp(err_of(job), ""), "removed");
    AsInst in[4];
    CHECK(as_installed_load(store, in, 4) == 0, "the record is gone");
    CHECK(as_installed_set(store, "org.example.hello", 3, "fdroid", 1) == 0, "a record again");
    job = asj_remove("org.example.hello", 0, err);
    wait_sent(2, job);
    asj_admin_reply(77, "ERR", "android.busy");
    CHECK(!strcmp(err_of(job), "android.busy") && as_installed_load(store, in, 4) == 1, "busy: %s", err_of(job));
    job = asj_remove("org.example.hello", 0, err);
    wait_sent(3, job);
    asj_admin_reply(77, "ERR", "fs.something else");
    CHECK(!strcmp(err_of(job), "android.removeFailed"), "an unknown code: %s", err_of(job));
    /* ws237 e2e: Android stopped by the person while a job waited for it: android.notRunning within seconds (not after
     * ASJ_WAIT_ANDROID_S), and nothing sent to the admin helper */
    {
        ready = 0;
        running = 1;
        int before = sent;
        struct timespec t0, t1;
        clock_gettime(CLOCK_MONOTONIC, &t0);
        job = asj_remove("org.example.hello", 1, err);
        usleep(700000);
        running = 0;
        const char *why = err_of(job);
        clock_gettime(CLOCK_MONOTONIC, &t1);
        double took = (double)(t1.tv_sec - t0.tv_sec) + (double)(t1.tv_nsec - t0.tv_nsec) / 1e9;
        CHECK(job > 0 && !strcmp(why, "android.notRunning") && took < ASJ_GONE_S + 3, "stopped while waiting: %s after %.1f s", why, took);
        CHECK(sent == before, "nothing sent to the admin helper");
        /* never started at all: after the start grace */
        asj_set_start_grace(2);
        job = asj_remove("org.example.hello", 1, err);
        CHECK(job > 0 && !strcmp(err_of(job), "android.notRunning"), "never started: %s", err_of(job));
        asj_set_start_grace(0);
        /* frozen (running) and then ready: the job goes on */
        running = 1;
        job = asj_remove("org.example.hello", 1, err);
        usleep(600000);
        ready = 1;
        wait_sent(before + 1, job);
        asj_admin_reply(77, "OK", "android.removed");
        CHECK(sent == before + 1 && !strcmp(err_of(job), ""), "running, then ready: removed (%s)", err_of(job));
    }
    /* QA ws239 M-3: microG off tries both removals, whatever the first gave; the job fails with the first error and
     * installed.tsv keeps what is still there */
    {
        ready = 1;
        running = 1;
        CHECK(as_installed_set(store, "com.google.android.gms", 252432036, "microg", 1) == 0 &&
              as_installed_set(store, "com.android.vending", 84022636, "microg", 1) == 0, "microG's two recorded");
        int before = sent;
        int mj = asj_microg(0, err);
        CHECK(mj > 0, "microG off job: %s", err);
        wait_sent(before + 1, mj);
        CHECK(sent == before + 1 && !strcmp(sent_arg, "com.android.vending"), "Companion first: %s", sent_arg);
        asj_admin_reply(77, "ERR", "android.removeRefused");
        wait_sent(before + 2, mj);
        CHECK(sent == before + 2 && !strcmp(sent_action, "android-app-remove") && !strcmp(sent_arg, "com.google.android.gms"),
              "Services tried too after Companion was refused: %s", sent_arg);
        asj_admin_reply(77, "OK", "android.removed");
        CHECK(!strcmp(err_of(mj), "android.removeRefused"), "the job says the refusal: %s", err_of(mj));
        AsInst left[8];
        int k = as_installed_load(store, left, 8), hasv = 0, hasg = 0;
        for (int i = 0; i < k; i++) { hasv |= !strcmp(left[i].pkg, "com.android.vending"); hasg |= !strcmp(left[i].pkg, "com.google.android.gms"); }
        CHECK(hasv && !hasg, "installed.tsv keeps Companion only");
        as_installed_set(store, "com.android.vending", 0, NULL, 0);
    }
    /* (QA 0.8.10.3 R5) Android removed: the record of its apps goes, but never under a job that writes it */
    {
        CHECK(as_installed_set(store, "org.example.hello", 3, "fdroid", 1) == 0, "a record before the removal");
        int before = sent, rj = asj_remove("org.example.hello", 0, err);
        wait_sent(before + 1, rj);
        AsInst left[2];
        CHECK(!asj_forget_installed() && as_installed_load(store, left, 2) == 1, "kept while a job runs");
        asj_admin_reply(77, "ERR", "android.busy");
        CHECK(!strcmp(err_of(rj), "android.busy"), "the job ended");
        CHECK(asj_forget_installed() && as_installed_load(store, left, 2) == 0 && asj_installed(left, 2) == 0, "forgotten");
        CHECK(!asj_forget_installed(), "nothing left to forget");
    }
    close(store);

    /* ---- the refresh's refusals ---- */    close(store);

    /* ---- the refresh's refusals ---- */
    jar = FX "jars/older.jar";
    job = asj_refresh();
    CHECK(!strcmp(err_of(job), "android.replay"), "an older signed entry: %s", err_of(job));
    asj_repo(0, &rs);
    CHECK(!strcmp(rs.error, "android.replay") && rs.apps >= 5, "the error shown, the cached catalog kept");
    jar = FX "testrepo/entry.jar";
    asj_set_fingerprint(0, other);
    job = asj_refresh();
    CHECK(!strcmp(err_of(job), "android.signature"), "another key: %s", err_of(job));
    asj_set_fingerprint(0, fp);
    /* the index changed on the server (a fresh folder: nothing cached) */
    wait_idle("before a fresh folder");
    asj_reset();
    sh("rm -rf " T "/home/.local");
    CHECK(asj_init(&cfg) == 0, "init again");
    asj_set_repo(1, 0);
    corrupt = 1 << FDG_INDEX;
    job = asj_refresh();
    CHECK(!strcmp(err_of(job), "android.hash"), "a changed index: %s", err_of(job));
    corrupt = 0;
    snprintf(path, sizeof path, T "/home/.local/share/lordos/android/store/fdroid/index-v2.json");
    CHECK(!exists(path), "no index kept");
    job = asj_refresh();
    CHECK(!strcmp(err_of(job), ""), "then a good one: %s", err_of(job));

    wait_idle("the end");
    sh("rm -rf " T);
    printf("astore-test: %d ok, %d failed\n", good, bad);
    return bad ? 1 : 0;
}
