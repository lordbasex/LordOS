/* backup_check_test.c — encrypted backups made wrong before 0.8.10.5 (docs/SYSTEM.md, "Backups made wrong before 0.8.10.5"):
 * files whose key was wiped halfway (the rest of the file, and of the backup, encrypted with 32 zeros), whole backups in
 * the clear, and their hard links in every later backup. They are made here the way it happened: the key wiped in the
 * middle of a file, encryption.json out of the way. Then the real backup.c finds them, the next backup has right copies,
 * a restore gets them back without replacing anything, and the old backups aren't touched. */
#include <pthread.h>
#include "../src/backup/backup.c"
#pragma GCC diagnostic ignored "-Wformat-truncation"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)

static char T[600], H[700], D[700], M[1500], INFO[1600];
int __real_fsops_allowed(const char *p);
int __wrap_fsops_allowed(const char *p);
int __wrap_fsops_allowed(const char *p) { return !strncmp(p, D, strlen(D)) || __real_fsops_allowed(p); }
size_t vm_backup_hold(const char *rel) { (void)rel; return 0; }
int vm_dir_active(const char *dir, int (*alive)(long pid)) { (void)dir; (void)alive; return 0; }

static uint8_t the_key[BKC_KEY], live[BKC_KEY];
static int wipe_at, asked;
static int wiping(BkRun *r) { (void)r; if (++asked == wipe_at) memset(live, 0, sizeof live); return 0; }
static void old_snapshot(time_t t, int wipe, char id[BK_ID_LEN]) {
    memcpy(live, the_key, sizeof live);
    asked = 0;
    wipe_at = wipe;
    char hidden[1700];
    snprintf(hidden, sizeof hidden, "%s.away", INFO);
    if (wipe < 0) rename(INFO, hidden);
    BkRun r = { .home = H, .machine = M, .key = wipe < 0 ? NULL : live, .checkpoint = wiping, .min_free = 1 };
    r.excl[r.nexcl++] = ".config";
    CHECK(!bk_snapshot(&r, t), "an old backup: %s", r.error);
    if (wipe < 0) rename(hidden, INFO);
    memcpy(id, r.id, BK_ID_LEN);
}
static void put(const char *rel, size_t n, int seed) {
    char p[900];
    snprintf(p, sizeof p, "%s/%s", H, rel);
    FILE *f = fopen(p, "w");
    if (!f) exit(2);
    for (size_t i = 0; i < n; i++) fputc('A' + (int)((i * 7 + (size_t)seed + i / 65536) % 26), f);
    fclose(f);
}
static int probe(const char *id, const char *rel, struct stat *st) {
    char p[2300];
    snprintf(p, sizeof p, "%s/%s/%s", M, id, rel);
    int fd = open(p, O_RDONLY);
    int r = fd < 0 || fstat(fd, st) ? -1 : bkc_probe_fd(fd, (uint64_t)st->st_size, the_key);
    if (fd >= 0) close(fd);
    return r;
}
static char *want;
static int until(const char *part, int ms) {
    for (int i = 0; i < ms / 5; i++) {
        free(want);
        want = backup_status_json();
        if (want && strstr(want, part)) return 1;
        usleep(5000);
    }
    return 0;
}
static int same(const char *a, const char *b) {
    char c[3000];
    snprintf(c, sizeof c, "cmp -s '%s' '%s'", a, b);
    return !system(c);
}
#define N 12
static const char *name(int i) { static char b[4][32]; static int k; k = (k + 1) % 4; snprintf(b[k], 32, "Docs/f%02d.txt", i); return b[k]; }

int main(void) {
    alarm(300);
    const char *b = getenv("TMPDIR");
    char tt[500], c[4000], err[256] = "", p[2400], q[2400];
    snprintf(tt, sizeof tt, "%s/bkcheck.XXXXXX", b ? b : "/tmp");
    if (!mkdtemp(tt) || !realpath(tt, T)) return 2;
    snprintf(H, sizeof H, "%s/home", T);
    snprintf(D, sizeof D, "%s/disk", T);
    char hn[64] = "", hp[64];
    gethostname(hn, sizeof hn - 1);
    bkcli_host_part(hn, hp, sizeof hp);
    snprintf(M, sizeof M, "%s/" BK_DIRNAME "/%s-tester", D, hp);
    snprintf(INFO, sizeof INFO, "%s/" BKC_FILE, M);
    snprintf(c, sizeof c, "mkdir -p '%s/.config/lordos' '%s/Docs' '%s'", H, H, M);
    if (system(c)) return 2;
    fsops_init(H, "nobody");
    if (bkc_setup(M, "correct horse", the_key)) return 2;
    for (int i = 0; i < N; i++) put(name(i), 200900 + (size_t)i, i);
    put("big", 300077, 3);
    char s1[BK_ID_LEN], s2[BK_ID_LEN], s3[BK_ID_LEN], s4[BK_ID_LEN], s5[BK_ID_LEN];
    time_t t0 = time(NULL) - 5 * 3600;          /* (within a day: retention keeps them all) */
    old_snapshot(t0, 0, s1);
    for (int i = 0; i < N; i++) put(name(i), 201900 + (size_t)i, i);         /* all new: nothing is linked from the first */
    put("big", 300099, 4);
    sleep(3);                                   /* they are from before the next ones begin, as nearly all are: their dates are believed (engine.h bk_doubt) */
    time_t t1 = time(NULL);
    old_snapshot(t1, -1, s4);                                      /* encryption.json couldn't be read */
    /* the key goes at every point: those files, from there on */
    struct stat st, st2;
    int mixed = 0;
    for (int at = 2; at < 200 && !mixed; at++) {
        old_snapshot(t1 + 1, at, s2);
        int wrong = 0, half = -1;
        uint8_t zero[BKC_KEY] = { 0 };
        for (int i = 0; i < N; i++) {
            if (probe(s2, name(i), &st) != BKC_EMPTY) continue;
            wrong++;
            snprintf(p, sizeof p, "%s/%s/%s", M, s2, name(i));
            int in = open(p, O_RDONLY), out = open("/dev/null", O_WRONLY), empty = 0;
            if (bkc_decrypt_fd(in, out, zero, NULL, NULL) == -3) {       /* its beginning is the real key's */
                half = i;
                lseek(in, 0, SEEK_SET);
                CHECK(bkc_decrypt_fd(in, out, the_key, NULL, NULL) == -3, "0.8.10.4 can't open it");
                lseek(in, 0, SEEK_SET);
                CHECK(!bkc_rescue_fd(in, out, the_key, NULL, NULL, &empty) && empty, "the empty key opens the rest");
            }
            close(in); close(out);
        }
        mixed = half >= 0 && wrong > 2 && wrong < N;
        if (!mixed) { snprintf(c, sizeof c, "rm -rf '%s/%s'", M, s2); if (system(c)) return 2; }
    }
    CHECK(mixed, "a file whose key went halfway");
    old_snapshot(t1 + 2, 0, s3);                                       /* the next one, right, links them all again */
    int e2 = 0, e3 = 0, c4 = 0, shared = 0;
    for (int i = 0; i <= N; i++) {
        const char *rel = i == N ? "big" : name(i);
        if (probe(s2, rel, &st) == BKC_EMPTY) e2++;
        if (probe(s3, rel, &st2) == BKC_EMPTY) { e3++; shared += st2.st_ino == st.st_ino; }
        CHECK(probe(s1, rel, &st) == BKC_RIGHT, "%s of the first one is right", rel);
        if (probe(s4, rel, &st) == BKC_CLEAR) c4++;
    }
    CHECK(e2 > 0 && e3 == e2 && shared == e2, "wrong files go on by hard link: %d, %d, %d shared", e2, e3, shared);
    CHECK(c4 == N + 1, "all of that one is in the clear (%d)", c4);

    sleep(3);
    snprintf(p, sizeof p, "%s/.config/lordos/backup.json", H);
    FILE *f = fopen(p, "w");
    if (!f) return 2;
    fprintf(f, "{\"dest\":\"%s\",\"interval\":\"manual\",\"pauseOnBattery\":false,\"encrypt\":true,\"exclude\":[\".config\"]}", D);
    fclose(f);
    CHECK(!backup_start(H, "tester"), "start");
    CHECK(until("\"checking\":false", 5000) && strstr(want, "\"check\":{\"state\":\"none\""), "locked: nothing is checked");
    CHECK(!backup_unlock("correct horse", 0, err, sizeof err) && until("\"unlock\":{\"done\":true,\"ok\":true", 20000), "unlock");
    CHECK(until("\"check\":{\"state\":\"done\"", 20000), "checked by itself: %.200s", strstr(want, "\"check\""));
    char e[600];
    snprintf(e, sizeof e, "\"clear\":%d,\"empty\":%d,\"unknown\":0,\"errors\":0,\"count\":3,\"backups\":[{\"id\":\"%s\",\"clear\":0,\"empty\":%d,\"unknown\":0},{\"id\":\"%s\",\"clear\":0,\"empty\":%d,\"unknown\":0},{\"id\":\"%s\",\"clear\":%d,",
             c4, e2, s3, e3, s2, e2, s4, c4);
    CHECK(strstr(want, e) && strstr(want, s2) && !strstr(strstr(want, "\"check\""), s1), "each file counted once, and where they are: %.600s\nwanted %s", strstr(want, "\"check\""), e);
    snprintf(p, sizeof p, "%s/checked.json", M);
    CHECK(access(p, F_OK), "nothing is said to be right");

    /* the next backup: right copies of what the home still has, and the old backups as they were */
    struct stat was;
    int w = 0;
    while (w < N - 1 && probe(s3, name(w), &was) != BKC_EMPTY) w++;
    CHECK(!backup_run_now(err, sizeof err) && until("\"ok\":1,\"id\":\"2", 20000), "a backup: %s", err);
    snprintf(e, sizeof e, "\"copied\":%d,\"linked\":%d,", e3, N + 1 - e3);
    CHECK(strstr(strstr(want, "\"last\""), e), "only the wrong ones are copied again (%s): %.300s", e, strstr(want, "\"last\""));
    char *j = backup_list_json();
    for (char *x = j; x && (x = strstr(x, "\"id\":\"")); x += 6) snprintf(s5, sizeof s5, "%.17s", x + 6);
    free(j);
    for (int i = 0; i <= N; i++) CHECK(probe(s5, i == N ? "big" : name(i), &st) == BKC_RIGHT, "%s is right in the new one", i == N ? "big" : name(i));
    CHECK(probe(s3, name(w), &st) == BKC_EMPTY && st.st_ino == was.st_ino && st.st_mtime == was.st_mtime && st.st_size == was.st_size, "the old one isn't touched");

    /* restoring wrong ones: never by themselves; apart when the person says so */
    int k = 0;
    while (k < N && probe(s2, name(k), &st) != BKC_EMPTY) k++;
    int k2 = k + 1;
    while (k2 < N && probe(s2, name(k2), &st) != BKC_EMPTY) k2++;
    CHECK(k2 < N, "two of them");
    if (k2 >= N) return 1;
    snprintf(p, sizeof p, "%s/%s", H, name(k));
    snprintf(q, sizeof q, "%s/keep", T);
    snprintf(c, sizeof c, "cp -p '%s' '%s' && rm '%s' && echo mine > '%s/%s'", p, q, p, H, name(k2));
    if (system(c)) return 2;
    const char *two[2] = { name(k), name(k2) };
    CHECK(!backup_restore_list(s2, two, 2, 1, " (r)", NULL, err, sizeof err) && until("\"restore\":{\"done\":true,\"ok\":false", 10000), "a restore is strict: %.600s", strstr(want, "\"restore\""));
    CHECK(strstr(want, "\"emptyKey\":2") && strstr(want, "\"files\":0,\"keptBoth\":0,\"replaced\":0") && strstr(want, "backup.unprotectedFile") && access(p, F_OK), "none restored, and told: %.500s", strstr(want, "\"restore\""));
    /* with the person's yes: apart */
    CHECK(!backup_restore_list(s2, two, 2, BACKUP_RECOVER, " (r)", NULL, err, sizeof err) && until("\"restore\":{\"done\":true,\"ok\":true", 10000), "recover: %.600s", strstr(want, "\"restore\""));
    char got[1500];
    const char *box = strstr(want, "/LordOS-Recovered-");
    snprintf(got, sizeof got, "%s%.*s/%s", H, box ? (int)strcspn(box, "\"") : 0, box ? box : "", name(k));
    CHECK(strstr(want, "\"files\":2") && strstr(want, "LordOS-Recovered-") && same(got, q) && access(p, F_OK), "the lost one is there, the same bytes, and not in its place");
    snprintf(p, sizeof p, "%s/%s", H, name(k2));
    f = fopen(p, "r");
    CHECK(f && fgets(c, sizeof c, f) && !strcmp(c, "mine\n"), "the one that was there stays");
    if (f) fclose(f);
    /* the empty key is for that and nothing else: a byte changed isn't opened by any */
    snprintf(p, sizeof p, "%s/%s/%s", M, s2, name(k));
    int fd = open(p, O_RDWR);
    uint8_t x = 0;
    CHECK(fd >= 0 && pread(fd, &x, 1, 40) == 1, "read");
    x ^= 1;
    CHECK(pwrite(fd, &x, 1, 40) == 1, "write");
    CHECK(bkc_probe_fd(fd, (uint64_t)st.st_size, the_key) == BKC_UNKNOWN || probe(s2, name(k), &st) == BKC_UNKNOWN, "changed: no key opens it");
    close(fd);
    snprintf(p, sizeof p, "%s/%s", H, name(k));
    unlink(p);
    CHECK(!backup_restore(s2, name(k), 0, " (r)", NULL, err, sizeof err) && until("\"done\":true,\"ok\":false", 10000) && strstr(want, "backup.verifyFailed"), "and it isn't restored");

    /* the person deletes the wrong ones: nothing left to say */
    const char *gone[3] = { s2, s3, s4 };
    for (int i = 0; i < 3; i++) {
        until("\"state\":\"idle\"", 5000);
        CHECK(!backup_delete(gone[i], err, sizeof err), "delete: %s", err);
        for (int n = 0; n < 1000; n++) { char *l = backup_list_json(); int in = l && strstr(l, gone[i]); free(l); if (!in) break; usleep(5000); }
    }
    CHECK(until("\"clear\":0,\"empty\":0,\"unknown\":0,\"errors\":0,\"count\":0,\"backups\":[]", 5000), "nothing wrong left: %.300s", strstr(want, "\"check\""));
    /* the next session: all right, and remembered; nobody without the key can say so */
    backup_lock();
    CHECK(until("\"check\":{\"state\":\"none\"", 5000), "locked: forgotten");
    CHECK(!backup_unlock("correct horse", 0, err, sizeof err) && until("\"check\":{\"state\":\"done\"", 20000), "again");
    char through[BK_ID_LEN] = "";
    CHECK(!bkc_checked_read(M, through, sizeof through, the_key) && !strcmp(through, s5), "checked.json: right up to the newest (%s, %s)", through, s5);
    uint8_t other[BKC_KEY] = { 1 };
    CHECK(bkc_checked_read(M, through, sizeof through, other) == -1, "not with another key");
    snprintf(c, sizeof c, "sed -i 's/%.4s/2099/' '%s/checked.json'", s5, M);
    if (system(c)) return 2;
    CHECK(bkc_checked_read(M, through, sizeof through, the_key) == -1, "nor changed by hand");
    until("\"state\":\"idle\"", 5000);
    bgsave_flush(NULL);
    snprintf(c, sizeof c, "rm -rf '%s'", T);
    if (system(c)) { /* left behind */ }
    printf("backup-check: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
