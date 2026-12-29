/* safe_grow_test.c — a safe whose file grows, lord-server's side (src/safe/safegrow.c): how much, when, and what it does with a disk that is full, a
 * file that isn't the safe's any more, an answer that can't be, and closing in the middle. Root, the kernel and what is inside are pretend; the file is real. */
#include "admin.h"
#include "disk/saferoom.h"
#include "safe/safegrow.h"
#include "safe/safewait.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <time.h>
#include <unistd.h>

static int fails, total;
#define check(ok, ...) do { total++; if (!(ok)) { fails++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)
#define MB (1ull << 20)
#define GB (1ull << 30)
#define OFF (16 * MB)
static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6; }

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static SafeOpen one;
static int is_open, holes = SAFE_HOLES, woken, asked, last_id, refuse, waits;
static uint64_t inside_len, used, files = 1000000, below_left = 500 * GB;     /* what its file system has; what is used in it */
static char arg[128], action[32];

int safelist(SafeOpen *o, int max) { pthread_mutex_lock(&mu); int n = is_open && max > 0; if (n) *o = one; pthread_mutex_unlock(&mu); return n; }
int safelist_room(const char *mount, struct statvfs *v) { (void)mount; (void)v; return -1; }
int safelist_find(const SafeId *id, SafeOpen *o) { SafeOpen x; int n = safelist(&x, 1) && safedm_same(&x.id, id); if (n && o) *o = x; return n; }
int safelist_io(const SafeOpen *o, uint64_t *n) { (void)o; static uint64_t v; *n = ++v; return 0; }
static int looked_now;
void safewait_look(void) { looked_now++; }
int safewait_is(const char *real) { (void)real; return waits; }
static int room(const char *f, uint64_t *l, uint64_t *m) { (void)f; pthread_mutex_lock(&mu); *l = below_left; *m = 512 * MB; pthread_mutex_unlock(&mu); return 0; }
int (*safewait_room)(const char *, uint64_t *, uint64_t *) = room;
static int inside(const char *m, uint64_t *u, uint64_t *a, uint64_t *f) { (void)m; pthread_mutex_lock(&mu); *u = used; *a = inside_len > used ? inside_len - used : 0; *f = files; pthread_mutex_unlock(&mu); return 0; }
static int limited = 1;
static int is_limited(unsigned a, unsigned b) { (void)a; (void)b; return limited; }
static int has_holes(const char *f) { (void)f; return holes; }
int admin_send(const char *a, const char *x, size_t n) {
    static int id;
    asked++;
    snprintf(action, sizeof action, "%s", a);
    snprintf(arg, sizeof arg, "%.*s", (int)n, x);
    return last_id = refuse == 2 ? -1 : ++id;
}
static char told[200];
static void tells(const char *what, const SafeOpen *s, double left) { (void)left; size_t l = strlen(told); check(safedm_same(&s->id, &one.id), "which"); snprintf(told + l, sizeof told - l, "%s ", what); }
static void wake(void) { __atomic_store_n(&woken, 1, __ATOMIC_RELEASE); }

/* the main loop: root makes it as large as its file is */
static char file[300];
static uint64_t file_len(void) { struct stat st; return stat(file, &st) ? 0 : (uint64_t)st.st_size; }
static int taken;
static void turn(void) {
    if (!__atomic_exchange_n(&woken, 0, __ATOMIC_ACQ_REL)) { usleep(1000); return; }
    int was = asked;
    safegrow_tick();
    if (asked == was || last_id <= 0) return;
    if (refuse == 1) { check(safegrow_reply(last_id, "ERR", "safe.in-use"), "ours"); return; }
    if (refuse == 3) { check(safegrow_reply(last_id, "OK", "99999999999999999999"), "ours"); return; }
    if (refuse == 4) { check(safegrow_reply(last_id, "OK", "4096"), "ours"); return; }
    char t[32];
    uint64_t n = file_len() - OFF;
    if (n > one.max) n = one.max;
    pthread_mutex_lock(&mu);
    if (n > inside_len) inside_len = n;
    snprintf(t, sizeof t, "%llu", (unsigned long long)inside_len);
    pthread_mutex_unlock(&mu);
    if (safegrow_reply(last_id, "LOG", "frozen")) taken += safegrow_reply(last_id, "OK", t);       /* (one that closed meanwhile has nobody to answer to) */
}
#define UNTIL(c) do { for (double e_ = now_ms() + 5000; !(c) && now_ms() < e_;) turn(); } while (0)
static void pump(int ms) { for (double e = now_ms() + ms; now_ms() < e;) turn(); }
/* it is being made longer now: safegrow.c has its lock meanwhile, until the disk says that it is there */
static int longer(void) {
    struct flock l = { .l_type = F_WRLCK, .l_whence = SEEK_SET };
    int fd = open(file, O_RDONLY | O_CLOEXEC), r = fd >= 0 && !fcntl(fd, F_OFD_GETLK, &l) && l.l_type != F_UNLCK;
    if (fd >= 0) close(fd);
    return r;
}
static void settled(int ms) { for (double e = now_ms() + 60000; longer() && now_ms() < e;) turn(); pump(ms); }     /* nothing is being made any more, however slow the disk is */
static void opened(uint64_t len, uint64_t max) {
    struct stat st;
    is_open = 0; safegrow_look(); pump(320);
    if (truncate(file, (off_t)(OFF + len)) || stat(file, &st)) abort();
    memset(&one, 0, sizeof one);
    one = (SafeOpen){ .id = { major(st.st_dev), minor(st.st_dev), st.st_ino }, .maj = 254, .min = 3, .grows = 1, .off = OFF, .max = max };
    snprintf(one.file, sizeof one.file, "%s", file);
    snprintf(one.mount, sizeof one.mount, "/media/ana/Papers");
    inside_len = len; used = 36 * MB; files = 1000000; below_left = 500 * GB; refuse = asked = waits = 0; holes = SAFE_HOLES;
    is_open = 1;
    safegrow_look();
}
static int stop_;
static int stop_now(const void *p) { (void)p; return __atomic_load_n(&stop_, __ATOMIC_ACQUIRE); }
static volatile int went;                     /* it isn't waiting any more */
static void *wants(void *n) { static double t; t = now_ms(); safegrow_room("/media/ana/Papers/film.mkv", *(uint64_t *)n, stop_now, NULL); t = now_ms() - t; went = 1; return &t; }

static int hurry;
static void *waits_open(void *n) { (void)n; static double t; t = now_ms(); safegrow_opened(&one.id, &hurry); t = now_ms() - t; if (inside_len < 300 * MB && !hurry) t = 1e9; return &t; }

/* SAFE_SLOW_MS=600: all of it on a disk that takes that long each time */
int main(void) {
    if (getenv("SAFE_SLOW_MS")) safegrow_slow = atoi(getenv("SAFE_SLOW_MS"));
    /* ---- how much: whatever is asked, it is never shorter, never past the maximum, whole sectors, and enough ---- */
    unsigned seed = 7;
#define RND(n) ((((uint64_t)rand_r(&seed) << 31) ^ (uint64_t)rand_r(&seed)) % (n))
    for (int i = 0; i < 400000; i++) {
        uint64_t max = (RND(16384) + 1) * 64 * MB, len = (RND(max / 4096) + 1) * 4096, us = RND(len + 1), av = RND(len - us + 1), fi = RND(3) ? 1000000 : RND(9000), want = RND(3) ? 0 : RND(200 * GB), rush = RND(2) ? 0 : RND(6 * GB);
        int ex = !RND(4);
        uint64_t to = safegrow_target(len, max, us, av, fi, want, rush, RND(3), ex), most = us / 8 < 768 * MB ? 768 * MB : us / 8 < 2 * GB ? us / 8 : 2 * GB;
        if (to < len || to > max || to % 4096) { check(0, "len %llu max %llu -> %llu", (unsigned long long)len, (unsigned long long)max, (unsigned long long)to); break; }
        if (to < max && av + (to - len) < want + (ex ? 32 * MB : 128 * MB)) { check(0, "not enough: %llu + %llu, %llu wanted", (unsigned long long)av, (unsigned long long)(to - len), (unsigned long long)want); break; }
        if (to > len && fi >= 4096 && av + (to - len) > want + most + 16 * MB) { check(0, "more than it may keep: %llu", (unsigned long long)(av + (to - len)) / MB); break; }
        if (to < max && fi < 4096 && to < len + 256 * MB) { check(0, "no room for more files"); break; }
    }
    total++;
#define T_(len, used, avail, rush) safegrow_target(len, 500 * GB, used, avail, 1000000, 0, rush, SAFE_HOLES, 0)
    check(T_(128 * MB, 36 * MB, 92 * MB, 0) == 368 * MB, "a new one: %llu", (unsigned long long)T_(128 * MB, 36 * MB, 92 * MB, 0) / MB);
    check(T_(368 * MB, 100 * MB, 200 * MB, 0) == 368 * MB, "and nothing while there is some");
    check(T_(368 * MB, 100 * MB, 200 * MB, 200 * MB) == 368 * MB + 528 * MB, "filled fast: twice what goes in before it is noticed: %llu", (unsigned long long)(T_(368 * MB, 100 * MB, 200 * MB, 200 * MB) - 368 * MB) / MB);
    check(T_(4 * GB, 3 * GB, 500 * MB, 4 * GB) <= 4 * GB + 300 * MB, "and never more than 768 MB, however fast");
    check(T_(20 * GB, 16 * GB, GB, 9 * GB) == 21 * GB, "or an eighth of what is in it: %llu", (unsigned long long)T_(20 * GB, 16 * GB, GB, 9 * GB) / GB);

    char dir[] = "/var/tmp/lordos-safegrow-XXXXXX";
    if (!mkdtemp(dir)) return 1;
    snprintf(file, sizeof file, "%s/Papers.safe", dir);
    FILE *f = fopen(file, "w");
    if (!f || fclose(f)) return 1;
    safegrow_inside = inside; safegrow_holes = has_holes; safegrow_limited = is_limited;
    safegrow_start(wake, tells);
    check(safegrow_more("/media/ana/Papers") == 0, "none is open");

    /* it is said to be open once there is room ahead, and at once when it has it */
    opened(128 * MB, 100 * GB);
    { pthread_t w; void *ms; pthread_create(&w, NULL, waits_open, NULL); UNTIL(inside_len > 128 * MB); pthread_join(w, &ms); check(inside_len == 368 * MB && *(double *)ms < 1500, "%.0f ms", *(double *)ms); }

    /* one that was left open and full, when a session begins: a small save waits for the first look at it, and no more than that */
    for (int k = 0; k < 3; k++) {
        static uint64_t small = MB;
        pthread_t w; void *ms;
        opened(36 * MB, 100 * GB); refuse = k == 1; went = 0;
        if (k == 2) { UNTIL(inside_len > 36 * MB); settled(120); }
        pthread_create(&w, NULL, wants, &small); UNTIL(went); pthread_join(w, &ms);
        if (k == 1) check(inside_len == 36 * MB && *(double *)ms > 2000 && *(double *)ms < 3000, "root doesn't make it larger: it is written all the same, and fails: %.0f ms", *(double *)ms);
        else check(inside_len >= used + small && *(double *)ms < (k ? 60 : 1500), "%d: %.0f ms", k, *(double *)ms);
    }

    /* a lock, a sleep or a sign-out: it isn't waited for one moment more, whether it came before or in the middle */
    for (int k = 0; k < 2; k++) {
        opened(128 * MB, 100 * GB); refuse = 1; hurry = 0;
        if (!k) safegrow_hurry(&hurry);
        pthread_t w; void *ms;
        pthread_create(&w, NULL, waits_open, NULL);
        pump(k ? 300 : 20);
        double h0 = now_ms();
        if (k) safegrow_hurry(&hurry);
        pthread_join(w, &ms);
        check(now_ms() - h0 < 60 && *(double *)ms < 400, "%d: %.0f ms", k, *(double *)ms);
    }
    hurry = 0;

    /* while root is asked, who writes there may have to wait: said, and until it ends, however it does */
    static const char *const ends[][2] = { { "LOG", "thawed" }, { "ERR", "safe.failed" }, { "OK", "4096" } };
    for (int k = 0; k < 3; k++) {
        opened(128 * MB, 100 * GB);
        check(!safegrow_waits("/home/ana") && !safegrow_waits("/media/ana/Papers2"), "not elsewhere");
        for (double e = now_ms() + 3000; !__atomic_load_n(&woken, __ATOMIC_ACQUIRE) && now_ms() < e;) usleep(500);
        check(safegrow_waits("/media/ana/Papers/a"), "from before root is asked");
        __atomic_store_n(&woken, 0, __ATOMIC_RELEASE); told[0] = 0;
        safegrow_tick();
        safegrow_reply(last_id, "LOG", "freezing"); safegrow_reply(last_id, "LOG", "frozen");
        check(!strcmp(told, "growing ") && safegrow_waits("/media/ana/Papers"), "%s", told);
        safegrow_reply(last_id, ends[k][0], ends[k][1]);
        check(!strcmp(told, "growing grown "), "%d: %s", k, told);
        if (!k) safegrow_reply(last_id, "ERR", "safe.failed");
        check(!strcmp(told, "growing grown ") && !safegrow_waits("/media/ana/Papers"), "%d: once, and over: %s", k, told);
    }

    /* it grows while it is filled, by itself, and says what is left up to its maximum */
    opened(128 * MB, 100 * GB);
    UNTIL(inside_len > 128 * MB);
    check(file_len() == OFF + 368 * MB && inside_len == 368 * MB && !strcmp(action, "safe-grow"), "%llu", (unsigned long long)file_len());
    char want[64]; snprintf(want, sizeof want, "%u.%u.%llu", one.id.maj, one.id.min, (unsigned long long)one.id.ino);
    check(!strcmp(arg, want), "root is told which, and nothing else: %s", arg);
    pump(100);
    double more = safegrow_more("/media/ana/Papers/a/b");
    check(more > 96.0 * (double)GB && more < 98.0 * (double)GB && !safegrow_more("/media/ana/Papers2") && !safegrow_more("/home/ana") && !safegrow_more(NULL), "%.0f", more);
    int n = asked;
    pump(400);
    check(asked == n, "with room nothing is asked: %d", asked - n);
    used = inside_len - 100 * MB;
    UNTIL(inside_len >= 500 * MB);
    check(inside_len >= 500 * MB && file_len() == OFF + inside_len, "again when little is left");
    files = 100; uint64_t l = inside_len; used = 40 * MB;
    UNTIL(inside_len > l);
    check(inside_len > l, "and when it is the list of files that fills");
    /* up to its maximum and no more */
    opened(128 * MB, 3 * GB); used = 100 * MB;
    for (double e = now_ms() + 40000; inside_len < 3 * GB && now_ms() < e;) { pthread_mutex_lock(&mu); used = inside_len; pthread_mutex_unlock(&mu); uint64_t w = inside_len; UNTIL(inside_len > w); }
    used = inside_len; n = asked; pump(300);
    check(inside_len == 3 * GB && file_len() == OFF + 3 * GB && asked == n && safegrow_more("/media/ana/Papers") == 0, "full is full: %llu MB inside, file %llu, asked %d more, more %.0f", (unsigned long long)inside_len / MB, (unsigned long long)(file_len() - OFF) / MB, asked - n, safegrow_more("/media/ana/Papers"));

    /* root has taken all of the longer file, and the disk hasn't said yet that it is there: with little left inside, root isn't asked again and again meanwhile. And when it couldn't take
     * it, it is asked once more after that */
    const int slow = safegrow_slow;
    for (int k = 0; k < 2; k++) {
        opened(128 * MB, 368 * MB); safegrow_slow = 1500; refuse = k;
        pthread_mutex_lock(&mu); used = inside_len - 20 * MB; pthread_mutex_unlock(&mu);
        if (k) { UNTIL(asked && longer()); n = asked; settled(0); refuse = 0; UNTIL(inside_len == 368 * MB); check(n > 0 && inside_len == 368 * MB, "taken after root couldn't: %d", n); continue; }
        UNTIL(inside_len == 368 * MB);
        pthread_mutex_lock(&mu); used = inside_len; pthread_mutex_unlock(&mu);
        n = asked;
        const int on = longer();
        settled(100);
        check(on && inside_len == 368 * MB && asked == n, "asked %d times more while the disk writes (%d)", asked - n, on);
    }
    safegrow_slow = slow;

    /* room for a large file, before it is written */
    opened(128 * MB, 100 * GB);
    pump(200);
    uint64_t big = 30 * GB;
    pthread_t t; void *took;
    pthread_create(&t, NULL, wants, &big);
    UNTIL(inside_len > 30 * GB);
    pthread_join(t, &took);
    check(inside_len - used >= 30 * GB && *(double *)took < 2000, "it waited %.0f ms and there is %llu GB", *(double *)took, (unsigned long long)(inside_len / GB));
    /* nobody wants it any more: Cancel, a sleep, a sign-out */
    big = 60 * GB; refuse = 1; pthread_create(&t, NULL, wants, &big); pump(150); __atomic_store_n(&stop_, 1, __ATOMIC_RELEASE); double s0 = now_ms(); pthread_join(t, &took); check(now_ms() - s0 < 400, "it doesn't wait for room any more: %.0f ms", now_ms() - s0);
    stop_ = 0; refuse = 0; pump(400);
    big = 200 * GB; pthread_create(&t, NULL, wants, &big); pump(50); pthread_join(t, &took);
    check(*(double *)took < 100, "more than it can ever hold: writing it will say so (%.0f ms)", *(double *)took);

    /* a disk that keeps holes, and is about to fill: it isn't made longer, so that who writes can be made to wait for the disk (the same lock) */
    opened(400 * MB, 100 * GB); UNTIL(asked == 0); pump(200);
    pthread_mutex_lock(&mu); below_left = 500 * MB; used = inside_len - 20 * MB; pthread_mutex_unlock(&mu);
    n = asked; l = file_len(); looked_now = 0; pump(500); check(asked == n && file_len() == l, "asked %d times with its disk about to fill", asked - n);
    check(looked_now >= 2 && looked_now <= 6, "and who makes them wait is told at once, not many times: %d", looked_now);
    pthread_mutex_lock(&mu); below_left = 20 * GB; pthread_mutex_unlock(&mu);
    UNTIL(file_len() > l); check(file_len() > l, "and when there is room, it is");

    /* a stick: root is asked first when little is left, and again when the file is longer; its disk is full */
    opened(400 * MB, 3 * GB); holes = 0; is_open = 0; safegrow_look(); pump(300); is_open = 1; safegrow_look();
    used = 390 * MB; asked = 0;
    UNTIL(inside_len >= 640 * MB);
    int tight = 0;
    check(asked >= 1 && inside_len >= 640 * MB && safegrow_solid(&one.id, &tight), "%d asked, %llu", asked, (unsigned long long)inside_len / MB);
    /* and a large file there: a piece of the room for it, and not all of it written before it begins */
    pump(400); used = inside_len - 300 * MB; big = 2 * GB; { uint64_t was_ = inside_len; pthread_create(&t, NULL, wants, &big); pump(300); pthread_join(t, &took); check(inside_len < was_ + 700 * MB && *(double *)took < 1500, "%llu MB more for one of 2 GB, in %.0f ms", (unsigned long long)(inside_len - was_) / MB, *(double *)took); }
    settled(400);
    pthread_mutex_lock(&mu); below_left = 520 * MB; used = inside_len - 20 * MB; pthread_mutex_unlock(&mu);
    l = file_len(); n = asked; pump(500);
    check(file_len() == l && asked == n && safegrow_solid(&one.id, &tight) && tight, "no room below: its file stays, and it says that little is left");
    big = 500 * MB; pthread_create(&t, NULL, wants, &big); pump(300); pthread_join(t, &took);
    check(*(double *)took < 1000, "nobody waits for room that can't be: %.0f ms", *(double *)took);
    pthread_mutex_lock(&mu); below_left = 20 * GB; pthread_mutex_unlock(&mu);
    UNTIL(file_len() > l);
    check(file_len() > l, "and it goes on when there is");

    /* on a stick with a kernel that doesn't take the limit on what waits to be written: said once as it opens; on a disk with holes it isn't needed */
    for (int k = 0; k < 4; k++) {
        limited = k & 1; opened(400 * MB, 3 * GB); holes = k & 2 ? SAFE_HOLES : 0; is_open = 0; safegrow_look(); pump(200); told[0] = 0; is_open = 1; safegrow_look(); pump(300); safegrow_look(); pump(100);
        check(!!strstr(told, "nolimit ") == (k == 0) && (k || !strstr(strstr(told, "nolimit ") + 1, "nolimit ")), "%d: %s", k, told);
    }
    limited = 1;

    /* the disk below has errors (a stick that was pulled out): its file can't be opened to write, or can't be made longer. It doesn't grow, that is said once and is nobody's lack of space, and
     * who waits for room there (Files, Make It Smaller) goes on at once and is told: not after five minutes */
    static const int errs[] = { EROFS, EIO, ENODEV };
    for (int k = 0; k < 6; k++) {
        int *const how_ = k < 3 ? &safegrow_fails : &safegrow_fails_late;
        opened(400 * MB, 3 * GB); holes = 0; is_open = 0; safegrow_look(); pump(300); is_open = 1; safegrow_look(); pump(100);
        check(!safegrow_broken("/media/ana/Papers") && safegrow_more("/media/ana/Papers") > 0, "it is fine");
        *how_ = errs[k % 3]; told[0] = 0;
        pthread_mutex_lock(&mu); used = inside_len - 20 * MB; pthread_mutex_unlock(&mu);
        UNTIL(strstr(told, "broken"));
        check(!strcmp(told, "broken ") && safegrow_broken("/media/ana/Papers/a") && !safegrow_broken("/media/ana") && safegrow_more("/media/ana/Papers") == 0, "%s: %s", strerror(errs[k % 3]), told);
        pump(400); check(!strcmp(told, "broken "), "once: %s", told);
        went = 0; big = 500 * MB; pthread_create(&t, NULL, wants, &big); pump(1500);
        check(went, "%s: who waits for room there goes on", strerror(errs[k % 3]));
        *how_ = 0; UNTIL(went); pthread_join(t, &took);
    }

    /* root can't, or says something that can't be */
    static const char *const how[] = { "", "in use", "no helper", "a number that isn't one", "less than there was" };
    for (int r = 1; r <= 4; r++) {
        opened(128 * MB, 100 * GB); refuse = r;
        UNTIL(asked >= 2);
        check(asked >= 2 && inside_len == 128 * MB && safegrow_more("/media/ana/Papers") > 97.0 * (double)GB, "%s: it isn't taken for larger, and asked again", how[r]);
        refuse = 0;
        UNTIL(inside_len > 128 * MB);
        check(inside_len == 368 * MB, "%s: and then it grows", how[r]);
    }
    check(!safegrow_reply(0, "OK", "1") && !safegrow_reply(987654, "OK", "1"), "somebody else's answer");

    /* its file was moved and another one is at its path: that one is never touched */
    char aside[320], other[320];
    snprintf(aside, sizeof aside, "%s/aside", dir);
    opened(128 * MB, 100 * GB); refuse = 1; pump(100);
    if (rename(file, aside) || !(f = fopen(file, "w")) || fclose(f)) return 1;
    used = inside_len; refuse = 0;
    pump(700);
    check(file_len() == 0, "the other file: %llu", (unsigned long long)file_len());
    snprintf(other, sizeof other, "%s/x", dir);
    if (unlink(file) || symlink(aside, file)) return 1;
    struct stat a0, a1; stat(aside, &a0); pump(600); stat(aside, &a1);
    check(a0.st_size == a1.st_size, "nor through a link");
    if (unlink(file) || rename(aside, file)) return 1;

    /* closing: from hold on its file stays as it is; if it didn't close it goes on */
    opened(128 * MB, 100 * GB);
    UNTIL(inside_len == 368 * MB);
    safegrow_hold(&one.id);
    l = file_len(); used = inside_len; pump(500);
    check(file_len() == l, "held: %llu", (unsigned long long)file_len());
    big = 5 * GB; pthread_create(&t, NULL, wants, &big); pump(50); pthread_join(t, &took);
    check(*(double *)took < 200, "who asks for room isn't kept");
    safegrow_go(&one.id);
    UNTIL(file_len() > l);
    check(file_len() > l, "it didn't close: it goes on");
    /* and its file is never made shorter */
    safegrow_hold(&one.id);
    l = file_len(); is_open = 0; safegrow_look(); pump(300);
    check(file_len() == l, "closed: as long as it was");
    /* one of the other kind, or opened only to be read, is never followed */
    for (int k = 0; k < 3; k++) {
        opened(128 * MB, 100 * GB); is_open = 0; safegrow_look(); pump(300);
        if (truncate(file, (off_t)(OFF + 128 * MB))) return 1;
        if (k == 0) one.grows = 0; else if (k == 1) one.readonly = 1; else one.max = 0;
        used = inside_len = 128 * MB; is_open = 1; asked = 0; safegrow_look(); pump(400);
        check(!asked && file_len() == OFF + 128 * MB && !safegrow_more("/media/ana/Papers"), "%d: left alone", k);
    }
    check(taken > 10, "root's answers are taken: %d", taken);
    unlink(file); rmdir(dir);
    printf("safe-grow-test: %d checks, %d failed\n", total, fails);
    return fails != 0;
}
