/* backup_enc_test.c — what was once encrypted is never written in the clear, and in any doubt no backup is made
 * (src/backup/backup.c, engine.c, crypt.c; docs/SYSTEM.md, "Encryption").
 *
 * The real backup.c with its threads. Every time one of them lets go of `mu` is a point where the world may change, so
 * each backup is made again with the change put at the 1st, the 2nd, the 3rd… of them, until there are no more:
 * Lock, other settings, another destination, the disk unplugged, encryption.json unreadable, empty or gone. After each one
 * the whole destination is searched for the text of the home's files, and a backup that says it ended must come back whole
 * with the right key (a key wiped halfway encrypts with zeros, which is no better). */
#include <pthread.h>
static _Thread_local int in_hook;
static void released(void);
#define pthread_mutex_unlock(m) ((pthread_mutex_unlock)(m), released())
#ifndef BACKUP_C
#define BACKUP_C "../src/backup/backup.c"
#endif
#include BACKUP_C
#undef pthread_mutex_unlock
#pragma GCC diagnostic ignored "-Wformat-truncation"
#include <ftw.h>
#include "fd_path.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; if (fails < 40) { fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } } while (0)

static char T[1024], H[1200], D[1200], D2[1200], B[1300], M[PATH_MAX], INFO[PATH_MAX + 32], info_text[600];
static pthread_t me;
static volatile int info_eio, disk_out;
static const char SECRET[] = "THE-TEXT-NOBODY-MAY-READ";

static int on(const char *p, const char *root) { size_t n = strlen(root); return p && !strncmp(p, root, n) && (!p[n] || p[n] == '/'); }
static int cut(const char *p) {
    char real[PATH_MAX];
    p = fd_path(p, real);
    if ((disk_out && on(p, D)) || (info_eio && p && !strcmp(p, INFO))) { errno = EIO; return 1; }
    return 0;
}
int __real_open(const char *p, int f, ...);
int __wrap_open(const char *p, int f, ...);
int __wrap_open(const char *p, int f, ...) {
    va_list ap;
    va_start(ap, f);
    mode_t m = f & O_CREAT ? (mode_t)va_arg(ap, int) : 0;
    va_end(ap);
    return cut(p) ? -1 : __real_open(p, f, m);
}
int __real_stat(const char *p, struct stat *s);
int __wrap_stat(const char *p, struct stat *s);
int __wrap_stat(const char *p, struct stat *s) { return cut(p) ? -1 : __real_stat(p, s); }
DIR *__real_opendir(const char *p);
DIR *__wrap_opendir(const char *p);
DIR *__wrap_opendir(const char *p) { return cut(p) ? NULL : __real_opendir(p); }
int __real_fsops_allowed(const char *p);
int __wrap_fsops_allowed(const char *p);
int __wrap_fsops_allowed(const char *p) { return on(p, D) || on(p, D2) || on(p, B) || __real_fsops_allowed(p); }
size_t vm_backup_hold(const char *rel) { (void)rel; return 0; }
int vm_dir_active(const char *dir, int (*alive)(long pid)) { (void)dir; (void)alive; return 0; }

static void write_info(const char *text) {
    FILE *f = fopen(INFO, "w");
    if (!f) { perror(INFO); exit(2); }
    fputs(text, f);
    fclose(f);
}

/* ---- the changes ---- */
static int plain_config(const char *dest) {
    char j[PATH_MAX + 200], err[256] = "";
    snprintf(j, sizeof j, "{\"dest\":\"%s\",\"interval\":\"manual\",\"pauseOnBattery\":true,\"encrypt\":false,\"exclude\":[]}", dest);
    return backup_configure(j, err, sizeof err);
}
static void c_none(void) { }
static void c_lock(void) { backup_lock(); }
static void c_config(void) { plain_config(D); }
static void c_lock_config(void) { backup_lock(); plain_config(D); }
static void c_other(void) { plain_config(D2); }
static void c_unplug(void) { disk_out = 1; }
static void c_eio(void) { info_eio = 1; }
static void c_empty(void) { write_info(""); }
static void c_garbage(void) { write_info("{\"v\":2}"); }
static void c_gone(void) { unlink(INFO); }
static void c_gone_lock(void) { unlink(INFO); backup_lock(); }
static const struct { const char *name; void (*fn)(void); } changes[] = {
    { "nothing", c_none }, { "Lock", c_lock }, { "other settings", c_config }, { "Lock and other settings", c_lock_config },
    { "another destination", c_other }, { "unplugged", c_unplug }, { "encryption.json can't be read", c_eio },
    { "encryption.json empty", c_empty }, { "encryption.json of another kind", c_garbage }, { "encryption.json gone", c_gone },
    { "encryption.json gone, and Lock", c_gone_lock },
};

/* ---- the points: each release of mu by a thread that isn't the interface's ---- */
static pthread_mutex_t hmu = PTHREAD_MUTEX_INITIALIZER;
static int point, at_point;
static void (*change)(void);
static void released(void) {
    if (in_hook || !change || pthread_equal(pthread_self(), me)) return;
    void (*fn)(void) = NULL;
    pthread_mutex_lock(&hmu);
    if (change && ++point == at_point) { fn = change; change = NULL; }
    pthread_mutex_unlock(&hmu);
    if (fn) { in_hook = 1; fn(); in_hook = 0; }
}

/* ---- what is on the disk ---- */
static char clear_at[PATH_MAX];
static int search_cb(const char *p, const struct stat *st, int flag, struct FTW *f) {
    (void)f;
    if (flag != FTW_F || !S_ISREG(st->st_mode)) return 0;
    char b[8192];
    int fd = __real_open(p, O_RDONLY);
    ssize_t n = fd >= 0 ? read(fd, b, sizeof b) : 0;
    if (fd >= 0) close(fd);
    if (n > 0 && memmem(b, (size_t)n, SECRET, sizeof SECRET - 1)) { snprintf(clear_at, sizeof clear_at, "%s", p); return 1; }
    return 0;
}
static int in_the_clear(const char *root) { clear_at[0] = 0; return nftw(root, search_cb, 16, FTW_PHYS) == 1; }

static uint8_t the_key[BKC_KEY];
static int round_no;
static void new_files(void) {
    for (int i = 0; i < 4; i++) {
        char p[PATH_MAX];
        snprintf(p, sizeof p, "%s/f%d.txt", H, i);
        FILE *f = fopen(p, "w");
        if (!f) { perror(p); exit(2); }
        fprintf(f, "%s %d %d%*s", SECRET, round_no, i, round_no % 50 + 1, "");
        fclose(f);
    }
    round_no++;
}
static State state_now(void) { pthread_mutex_lock(&mu); State s = first() ? first()->state : S_IDLE; pthread_mutex_unlock(&mu); return s; }
static int settled(void) {
    pthread_mutex_lock(&mu);
    const Dest *d = first();
    int r = !d || d->state == S_LOCKED || (!d->asked && (d->state == S_IDLE || d->state == S_NODEST));
    pthread_mutex_unlock(&mu);
    return r;
}
#ifndef NO_CONTRACT
#define BACK_NODEST 0
#define LOOK_AGAIN(i) do { if (!((i) % 20)) (void)backup_look(); } while (0)
#else                                       /* the released code: it looks by itself each time it is woken */
#define BACK_NODEST (first()->state == S_NODEST)
#define LOOK_AGAIN(i) do { if (!((i) % 20)) backup_pause(0); } while (0)
#endif
/* the destination, its encryption.json and its key as they were, nothing going on */
static void put_back(int with_key) {
    disk_out = info_eio = 0;
    backup_cancel();
    for (int i = 0; i < 4000 && (state_now() == S_RUNNING || state_now() == S_UNLOCKING); i++) usleep(2000);
    char s[PATH_MAX + 64];                  /* each round finds an encrypted destination with one encrypted backup */
    snprintf(s, sizeof s, "find '%s' -mindepth 1 -maxdepth 1 ! -name " BKC_FILE " ! -name '2020-*' -exec rm -rf {} +", M);
    if (system(s)) exit(2);
    write_info(info_text);
    for (int i = 0; i < 2000; i++) {
        char *c = backup_config_json();
        int here = c && strstr(c, D) && !strstr(c, D2);
        free(c);
        if (!here && !(i % 100)) plain_config(D);
        pthread_mutex_lock(&mu);
        Dest *d = first();
        int r = here && d && !strcmp(d->path, D) && (d->state == S_IDLE || BACK_NODEST) && d->enc;
        if (r) { if (with_key) memcpy(d->sec->key, the_key, sizeof d->sec->key); d->have_key = with_key; d->asked = 0; d->last.id[0] = 0; d->last_error[0] = 0; }
        pthread_mutex_unlock(&mu);
        if (r) return;
        LOOK_AGAIN(i);
        usleep(2000);
    }
    CHECK(0, "the destination didn't come back");
}
static void run_it(void) {
    char err[256] = "";
    if (backup_run_now(err, sizeof err)) return;
    int calm = 0;
    for (int i = 0; i < 6000 && calm < 4; i++) { calm = settled() ? calm + 1 : 0; usleep(1500); }
    CHECK(calm >= 4, "the backup didn't end");
}

static int all_points;
/* backs up with `what` at every point of it; */
static void every_point(int what) {
    int k = 1, ended = 0, limit = 400;
    for (; k <= limit; k++) {
        put_back(1);
        new_files();
        pthread_mutex_lock(&hmu);
        point = 0; at_point = k; change = changes[what].fn;
        pthread_mutex_unlock(&hmu);
        run_it();
        pthread_mutex_lock(&hmu);
        int hit = !change;
        change = NULL;
        pthread_mutex_unlock(&hmu);
        CHECK(!in_the_clear(D), "%s at point %d: %s is in the clear", changes[what].name, k, clear_at);
        CHECK(!in_the_clear(D2) , "%s at point %d: %s, on the other disk, is in the clear though encryption was on", changes[what].name, k, clear_at);
        /* a backup that says it is done comes back whole with the key */
        pthread_mutex_lock(&mu);
        const Last *l = &first()->last;
        int done = l->ok == 1 && l->id[0] && !l->errors;
        char id[BK_ID_LEN];
        snprintf(id, sizeof id, "%s", l->id);
        pthread_mutex_unlock(&mu);
        char s[2800];
        struct stat st;
        snprintf(s, sizeof s, "%s/%s", M, id);
        disk_out = info_eio = 0;
        if (done && !stat(s, &st)) {
            BkRestore o = { .key = the_key };
            snprintf(s, sizeof s, "rm -rf '%s'; mkdir -p '%s'", B, B);
            if (system(s)) exit(2);
            bk_restore(M, id, "", B, 1, " (r)", &o);
            CHECK(!o.errors && o.files >= 4, "%s at point %d: the backup made can't be read with its key (%llu errors, %s)", changes[what].name, k,
                  (unsigned long long)o.errors, o.error);
            ended++;
        }
        if (!hit) break;                    /* there is no such point: all of them were tried */
    }
    if (!what) all_points = k - 1;
    CHECK(k - 1 >= all_points * 3 / 4 && k > 10 && k < limit, "%s: every point was tried (%d of %d)", changes[what].name, k - 1, all_points);
    printf("  %-34s at %3d points, %3d backups made and read back\n", changes[what].name, k - 1, ended);
}

/* the same before the backup starts: none is made, and the reason is told */
static void before(const char *name, void (*fn)(void), int with_key, const char *says) {
    put_back(with_key);
    new_files();
    fn();
    run_it();
    char *j = backup_status_json();
    CHECK(j && strstr(j, says), "%s: the status says why (%s): %.1200s", name, says, j ? j : "");
    CHECK(!in_the_clear(D), "%s: %s is in the clear", name, clear_at);
    CHECK(strstr(says, "nodest") || state_now() == S_LOCKED || first()->last.ok == 0, "%s: no backup", name);
    free(j);
}

int main(void) {
    alarm(900);
    const char *b = getenv("TMPDIR");
    char tt[900], p[PATH_MAX], err[256] = "";
    snprintf(tt, sizeof tt, "%s/bkenc.XXXXXX", b ? b : "/tmp");
    if (!mkdtemp(tt) || !realpath(tt, T)) { perror(tt); return 2; }
    me = pthread_self();
    snprintf(H, sizeof H, "%s/home", T);
    snprintf(D, sizeof D, "%s/disk", T);
    snprintf(D2, sizeof D2, "%s/other", T);
    snprintf(B, sizeof B, "%s/back", T);
    snprintf(p, sizeof p, "mkdir -p '%s/.config/lordos' '%s' '%s'", H, D, D2);
    if (system(p)) return 2;
    fsops_init(H, "nobody");
    char hn[64] = "";
    gethostname(hn, sizeof hn - 1);
    bkcli_host_part(hn, host, sizeof host);
    snprintf(M, sizeof M, "%s/" BK_DIRNAME "/%s-tester", D, host);
    snprintf(INFO, sizeof INFO, "%s/" BKC_FILE, M);
    snprintf(p, sizeof p, "mkdir -p '%s'", M);
    if (system(p)) return 2;
    /* an encrypted disk of before, chosen by somebody whose settings don't say "encrypt" */
    if (bkc_setup(M, "correct horse battery", the_key)) return 2;
    int fd = open(INFO, O_RDONLY);
    ssize_t n = fd >= 0 ? read(fd, info_text, sizeof info_text - 1) : -1;
    if (fd >= 0) close(fd);
    if (n <= 0) return 2;
    snprintf(p, sizeof p, "%s/.config/lordos/backup.json", H);
    FILE *f = fopen(p, "w");
    if (!f) return 2;
    fprintf(f, "{\"dest\":\"%s\",\"interval\":\"manual\",\"pauseOnBattery\":true,\"encrypt\":false,\"exclude\":[]}", D);
    fclose(f);

    new_files();
    {
        BkRun r = { .home = H, .machine = M, .key = the_key };
        CHECK(!bk_snapshot(&r, 1577934245), "the first backup, of 2020: %s", r.error);
    }
#ifndef NO_CONTRACT
    /* the engine by itself: whatever it is told, not without the key of what is there */
    {
        new_files();
        uint8_t other[BKC_KEY] = { 7 };
        BkRun r = { .home = H, .machine = M };
        CHECK(bk_snapshot(&r, time(NULL)) == -1 && !strncmp(r.error, "backup.locked", 13), "the engine without a key: %s", r.error);
        BkRun r2 = { .home = H, .machine = M, .key = other };
        CHECK(bk_snapshot(&r2, time(NULL)) == -1 && !strncmp(r2.error, "backup.locked", 13), "with another key: %s", r2.error);
        info_eio = 1;
        BkRun r3 = { .home = H, .machine = M };
        CHECK(bk_snapshot(&r3, time(NULL)) == -1 && !strncmp(r3.error, "backup.encUnreadable", 20), "encryption.json unreadable: %s", r3.error);
        info_eio = 0;
        unlink(INFO);
        BkRun r4 = { .home = H, .machine = M, .key = the_key };
        CHECK(bk_snapshot(&r4, time(NULL)) == -1 && !strncmp(r4.error, "backup.encUnreadable", 20), "a key and no encryption.json: %s", r4.error);
        write_info(info_text);
        CHECK(!in_the_clear(D), "%s is in the clear", clear_at);
    }
#endif
    CHECK(!backup_start(H, "tester"), "start");
    before("the first backup, locked", c_none, 0, "\"state\":\"locked\"");
#ifndef NO_CONTRACT
    char *j = backup_config_json();
    CHECK(j && strstr(j, "\"encrypt\": true"), "a disk seen encrypted is remembered: %s", j ? j : "");
    free(j);
#endif
    before("not unlocked, encryption.json gone", c_gone, 0, "\"state\":\"locked\"");
    before("not unlocked, encryption.json unreadable", c_eio, 0, "\"error\":\"backup.encUnreadable\"");
    before("unlocked, encryption.json unreadable", c_eio, 1, "\"error\":\"backup.encUnreadable\"");
    before("unlocked, encryption.json empty", c_empty, 1, "\"error\":\"backup.encUnreadable\"");
    before("unlocked, encryption.json gone", c_gone, 1, "\"state\":\"locked\"");
    before("unlocked, unplugged", c_unplug, 1, "\"state\":\"nodest\"");
#ifndef NO_CONTRACT
    /* setting encryption up again over what can't be read would lose every backup there */
    put_back(0);
    write_info("");
    CHECK(!backup_unlock("a new passphrase", 1, err, sizeof err), "asked: %s", err);
    for (int i = 0; i < 3000 && !first()->ures.done; i++) usleep(2000);
    CHECK(!first()->ures.ok && !strcmp(first()->ures.error, "backup.encUnreadable"), "not set up again: %s", first()->ures.error);
    char now[8] = "";
    fd = open(INFO, O_RDONLY);
    CHECK(fd >= 0 && read(fd, now, 7) == 0, "encryption.json is left alone");
    if (fd >= 0) close(fd);
#endif
    for (int i = 0; i < (int)(sizeof changes / sizeof *changes); i++) every_point(i);
    put_back(1);
    bgsave_flush(NULL);
    snprintf(p, sizeof p, "rm -rf '%s'", T);
    if (system(p)) { /* left behind */ }
    printf("backup-enc: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
