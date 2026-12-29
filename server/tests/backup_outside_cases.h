/* backup_outside_cases.h — a job's folders of other disks and a destination on a disk that the system opens, in the real backup.c with its threads (docs/BACKUP-JOBS.md 17).
 * The harness is tests/backup_sched_test.c's (its disks, its clock, and what it watches in every case: nobody waits for a disk on the interface's thread or with `mu`
 * held); the cases are these, and place.c's functions are made up here: each "file system" is in one of the harness's folders, in another one, or in none. (place.c,
 * which finds real ones, has its own test, and tests/backup_outside_vm.sh has all of it with real disks in a virtual machine.)
 *
 * What they look for: that no backup without one of its folders is told as whole; that a disk that isn't there, another one at its path or the empty folder it left is
 * never read as if it were it, nor written; that a file goes back only where the settings, or the person, say; and that only the person at this computer opens
 * another disk to Backups. */
#include "backup/place.h"
#define BK_TEST "backup-outside-test"
static int stride;

/* the machines of vm/machine.c: NAME.lordvm, on while it has a file "on" */
size_t vm_backup_hold(const char *rel) { size_t n = strlen(rel), t = strlen(".lordvm/disks"); return n > t && !strcmp(rel + n - t, ".lordvm/disks") && rel[n - t - 1] != '/' ? n - strlen("/disks") : 0; }
int vm_dir_active(const char *dir, int (*alive)(long pid)) { char p[PATH_MAX]; (void)alive; snprintf(p, sizeof p, "%s/on", dir); return !access(p, F_OK); }

/* ---- the file systems: "u3" was made in folder 3. in: where it is now, or -1 */
static _Atomic int in[NDISKS] = { 0, 1, 2, 3, 4, 5, 6, 7, 8 };
static const char *_Atomic refuse_[NDISKS];
static int persons;
int bkp_person(const char *h, const char *u) { persons += !strcmp(h, H) && !strcmp(u, "ana"); return 0; }
int bkp_choose(const char *path, int dest, BkpPlace *out, char *e, size_t n) {
    char real[PATH_MAX];
    struct stat st;
    CHECK(!held && !in_api, "a place is looked at by the interface, or with mu held");
    int d = realpath(path, real) ? disk_of(real) : -1;
    const char *no = !realpath(path, real) ? (dest ? "backup.destMissing" : "backup.placeAway") : !strncmp(real, H, strlen(H)) || !strncmp(H, real, strlen(real)) ? (dest ? "backup.destInHome" : "backup.sourceHasHome") :
                     d < 0 ? (dest ? "backup.destOutside" : "backup.sourceSystem") : refuse_[d];
    for (int i = 0; i < NDISKS && !no; i++) if (in[i] == d) {
        snprintf(out->path, sizeof out->path, "%s", real);
        snprintf(out->uuid, sizeof out->uuid, "u%d", i);
        snprintf(out->sub, sizeof out->sub, "%s", real[strlen(T) + 3] ? real + strlen(T) + 4 : "");
        out->file = !stat(real, &st) && S_ISREG(st.st_mode);
        return BKP_OK;
    }
    lerr_set(e, n, no ? no : "backup.diskNoId", NULL);
    return BKP_REFUSED;
}
static int opened_;                         /* how many were asked for */
int bkp_open(const BkpPlace *p, int dest, BkpOpen *out, char *e, size_t n) {
    char at[PATH_MAX];
    struct stat st;
    int u = p->uuid[1] - '0', d = in[u];
    CHECK(!held && !in_api, "a place is opened by the interface, or with mu held");
    ONE_MORE(opened_);
    *out = (BkpOpen){ .fd = -1 };
    snprintf(at, sizeof at, "%s/d%d%s%s", T, d, p->sub[0] ? "/" : "", p->sub);
    if (d >= 0 && refuse_[d]) { lerr_set(e, n, refuse_[d], NULL); return BKP_REFUSED; }
    if (d < 0 || (out->fd = open(at, O_PATH | O_NOFOLLOW | O_CLOEXEC)) < 0 || fstat(out->fd, &st) || !S_ISDIR(st.st_mode) != !!p->file) {
        if (out->fd >= 0) close(out->fd);
        out->fd = -1;
        lerr_set(e, n, dest ? "backup.destMissing" : "backup.placeAway", NULL);
        return BKP_AWAY;
    }
    out->dev = st.st_dev;
    snprintf(out->real, sizeof out->real, "%s", at);
    return BKP_OK;
}
int bkp_dest_folder(const BkpOpen *d, const char *name, int make, char *e, size_t n) {
    if (make) mkdirat(d->fd, BK_DIRNAME, 0700);
    int top = openat(d->fd, BK_DIRNAME, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC), fd = -1, no = errno;
    if (top >= 0) { if (make) mkdirat(top, name, 0700); fd = openat(top, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC); no = errno; close(top); }
    if (fd < 0) lerr_set(e, n, no == ENOENT ? "backup.destMissing" : "backup.destNotYours", NULL);
    return fd;
}

/* ---- */
#define PLACE(n, path) "{\"n\":" #n ",\"path\":\"" path "\"}"
#define TO(path, iv, inc) "{\"path\":\"" path "\",\"include\":" inc ",\"interval\":\"" iv "\",\"at\":null,\"encrypt\":false}"
/* the number of the folder that is at <T>/path (they are in the job in the order in which their disks answered) */
static int n_at(const char *path) { for (int k = 0; k < set.j[0].nsrc; k++) if (set.j[0].src[k].path && !strcmp(set.j[0].src[k].path + strlen(T) + 1, path)) return set.j[0].src[k].n; return -1; }
static int n_of(const char *path) { return IN(n_at(path)); }
static const char *rel_of(int n, const char *rest) { static char o[4][300]; static int k; char *r = o[k++ % 4]; snprintf(r, sizeof o[0], ".lordos-places/%d%s%s", n, rest[0] ? "/" : "", rest); return r; }
/* the newest backup of a disk; "" when there is none */
static const char *newest_of(int d) {
    static char o[64];
    char c[2300];
    o[0] = 0;
    snprintf(c, sizeof c, "ls -d '%s/d%d/LordOS-Backups/'*/2*-*-*-?????? 2>/dev/null | sed 's:.*/::' | sort | tail -1", T, d);
    FILE *f = popen(c, "r");
    if (f && fgets(o, sizeof o, f)) o[strcspn(o, "\n")] = 0;
    if (f) pclose(f);
    return o;
}
/* a file of the newest backup of a disk; "" when it isn't there */
static const char *kept(int d, const char *rel) {
    char p[PATH_MAX * 2], c[2300], m[600] = "";
    snprintf(c, sizeof c, "ls -d '%s/d%d/LordOS-Backups/'*/ 2>/dev/null | head -1", T, d);
    FILE *f = popen(c, "r");
    if (f && fgets(m, sizeof m, f)) m[strcspn(m, "\n")] = 0;
    if (f) pclose(f);
    snprintf(p, sizeof p, "%s%s/%s", m, newest_of(d), rel);
    return m[0] ? get(p) : "";
}
/* all that there is in a folder of the test: to see that nothing was made in it */
static const char *inside(const char *rel) {
    static char o[1 << 14];
    char c[2300];
    snprintf(c, sizeof c, "cd '%s/%s' && find . -mindepth 1 | LC_ALL=C sort | tr '\\n' ' '", T, rel);
    FILE *f = popen(c, "r");
    size_t n = f ? fread(o, 1, sizeof o - 1, f) : 0;
    if (f) pclose(f);
    o[n] = 0;
    return o;
}
static int run_(int i, int k) { LATER(2); int r = API(backup_run_now_at(AT(i, k), err, sizeof err)); return r || !WAIT(!busy(), 20) ? -1 : 0; }
static long long num_of(const char *id, const char *key) { char k[40]; snprintf(k, sizeof k, "\"%s\":", key); const char *a = strstr(about(id), k); return a ? atoll(a + strlen(k)) : -1; }
static void refused_(const char *what, const char *code) { CHECK(strstr(status(), code) != NULL, "%s: %s", what, from("\"choices\"")); }
/* the disk of folder d is taken out: the folder stays, empty, as after an unmount */
static void take_out(int u) { int d = in[u]; in[u] = -1; if (d >= 0) sh("mkdir '%s/aside%d'; mv '%s/d%d'/* '%s/aside%d'/", T, u, T, d, T, u); }
static void put_in(int u, int d) { sh("mv '%s/aside%d'/* '%s/d%d'/; rmdir '%s/aside%d'", T, u, T, d, T, u); in[u] = d; }

/* the home, and a folder and a file of two disks, to one destination */
static int two_places(const char *iv) {
    char t[1200];
    sh("mkdir -p '%s/d1/Code' '%s/d2/Photos/2025'; echo code > '%s/d1/Code/x.c'; echo sea > '%s/d2/Photos/2025/sea.jpg'; echo plan > '%s/d2/plan.ods'", T, T, T, T, T);
    snprintf(t, sizeof t, "[" JOB("All", WHOLE "," PLACE(1, "@1/Code") "," PLACE(2, "@2/plan.ods"), TO("@0", "%s", "null")) "]", iv);
    if (set_jobs(t)) { CHECK(0, "%s", err); return -1; }
    int ok = WAIT(!pending() && ndests == 1 && set.j[0].nsrc == 3, 5);
    CHECK(ok, "taken: %s", status());
    return ok ? 0 : -1;
}

static void c_copied(void) {
    start();
    CHECK(persons == 1, "who the person is, is told once");
    if (two_places("manual")) return;
    int a = n_of("d1/Code"), b = n_of("d2/plan.ods");
    CHECK(a >= BKJ_PLACE && b >= BKJ_PLACE && a != b, "numbers of lord-server's own: %d %d", a, b);
    char want[600];
    snprintf(want, sizeof want, "{\"n\":%d,\"path\":\"%s/d1/Code\"}", a, T);
    CHECK(strstr(now_text(), want), "the settings that the window reads: %s", now_text());
    snprintf(want, sizeof want, "{\"n\":%d,\"path\":\"%s/d2/plan.ods\",\"file\":true}", b, T);
    CHECK(strstr(now_text(), want), "and of a file: %s", now_text());
    CHECK(saved_with("\"uuid\": \"u1\""), "and the file has which disk it is: %s", saved());
    CHECK(!run_(0, 0), "%s", err);
    CHECK(!strcmp(kept(0, rel_of(a, "x.c")), "code\n") && !strcmp(kept(0, rel_of(b, "plan.ods")), "plan\n") && !strcmp(kept(0, "Docs/a.txt"), "work\n"), "all of it is there");
    char d[BKJ_ID];
    snprintf(d, sizeof d, "%s", id_of(0, 0));
    snprintf(want, sizeof want, "{\"n\":%d,\"state\":\"copied\",\"why\":\"\",", a);
    CHECK(says(d, want) && num_of(d, "lastOk") > 0 && says(d, "\"machinesStarted\":[]"), "%s", about(d));
    CHECK(!strstr(status(), "x.c") && !strstr(get(in_home(".local/state/lordos/backup-state.json")), "Code"), "no name in the state's file");
    today();
}

static void c_away(void) {
    start();
    if (two_places("hourly")) return;
    CHECK(!run_(0, 0), "%s", err);
    int a = n_of("d1/Code");
    char d[BKJ_ID];
    snprintf(d, sizeof d, "%s", id_of(0, 0));
    char want[200];
    long long ok = num_of(d, "lastOk");
    take_out(1);
    for (int i = 0; i < 6; i++) {
        sh("echo %.*s > '%s/Docs/a.txt'", i + 1, "wwwwwwwwww", H);      /* (another size: all of this is in one second of the files' clock) */
        later(3700);
        CHECK(WAIT(!busy() && DD(0, 0)->last.when > ok + 3700 * (i + 1) - 60, 20), "hour %d: the rest goes on being copied", i);
    }
    CHECK(!strcmp(kept(0, "Docs/a.txt"), "wwwwww\n") && !strcmp(kept(0, rel_of(a, "x.c")), "code\n"), "the home as it is, and what was on the disk as it was: %s%s%s", newest_of(0), kept(0, "Docs/a.txt"), kept(0, rel_of(a, "x.c")));
    snprintf(want, sizeof want, "{\"n\":%d,\"state\":\"kept\",\"why\":\"away\",\"copied\":%lld,", a, ok);
    CHECK(says(d, want), "of when it is: %s", about(d));
    CHECK(num_of(d, "lastOk") == ok && says(d, "\"ok\":1,"), "the last whole one is the first, and nothing failed: %s", about(d));
    CHECK(says(d, "\"late\":false"), "they are being made: %s", about(d));
    CHECK(IN(DD(0, 0)->next) > time(NULL), "and the next one is in an hour, not at once");
    CHECK(!strcmp(inside("d1"), ""), "nothing was made in the folder that the disk left: %s", inside("d1"));
    /* another disk where it was, with a folder of the same name */
    in[5] = 1;
    sh("mkdir '%s/d1/Code'; echo other > '%s/d1/Code/x.c'", T, T);
    CHECK(!run_(0, 0) && !strcmp(kept(0, rel_of(a, "x.c")), "code\n") && num_of(d, "lastOk") == ok, "another disk isn't it: %s", kept(0, rel_of(a, "x.c")));
    /* it comes back, elsewhere */
    in[5] = -1;
    put_in(1, 6);
    sh("echo code2 > '%s/d6/Code/x.c'", T);
    for (int i = 0; i < 3; i++) {
        long long was = IN((long long)DD(0, 0)->last.when);
        CHECK(!run_(0, 0) && IN((long long)DD(0, 0)->last.when) > was, "each one ends after the one before, for whoever waits for it, also in the same second");
    }
    CHECK(!run_(0, 0) && !strcmp(kept(0, rel_of(a, "x.c")), "code2\n"), "found where it is now: %s", kept(0, rel_of(a, "x.c")));
    CHECK(num_of(d, "lastOk") > ok && says(d, "\"state\":\"copied\"") && !says(d, "\"why\":\"away\""), "and it is a whole one: %s", about(d));
}

/* only folders of other disks, and none is there: no backup, and no failure either */
static void c_alone(void) {
    start();
    sh("mkdir '%s/d1/Code'; echo code > '%s/d1/Code/x.c'", T, T);
    CHECK(!set_jobs("[{\"id\":\"00000000\"," "\"name\":\"Work\",\"icon\":\"code\",\"sources\":[" PLACE(1, "@1/Code") "],\"exclude\":[],\"dests\":[" TO("@0", "hourly", "null") "," TO("@3", "manual", "null") "]}]"), "%s", err);
    CHECK(WAIT(!pending() && ndests == 2 && !busy(), 10), "taken: %s", status());
    char d[BKJ_ID], m[BKJ_ID];
    snprintf(d, sizeof d, "%s", id_of(0, 0));       /* (id_of's own places are used again) */
    snprintf(m, sizeof m, "%s", id_of(0, 1));
    later(301);
    CHECK(WAIT(DD(0, 0)->last.when && !busy(), 10), "the first one is made by itself");
    take_out(1);
    long long when = IN((long long)DD(0, 0)->last.when);
    char had[64];
    snprintf(had, sizeof had, "%s", newest_of(0));
    later(3700);
    CHECK(SAYS(d, "\"state\":\"nosource\"", 10), "%s", about(d));
    turn(50);
    never = "\"now\":[{";
    bad_event = 0;
    CHECK(says(d, "\"next\":0") && says(d, "\"progress\":null") && says(d, "\"why\":\"away\"") && says(d, "\"error\":\"\""), "it says which, and nothing failed: %s", about(d));
    CHECK(strstr(jtext, "{\"state\":\"nosource\""), "the first destination's, for the item in the bar: %.200s", jtext);
    CHECK(!strcmp(newest_of(0), had) && IN((long long)DD(0, 0)->last.when) == when, "no backup was made");
    int n = opened_;
    for (int i = 0; i < 3; i++) { later(301); CHECK(WAIT(opened_ > n && !busy(), 10), "asked again in five minutes"); n = opened_; CHECK(says(d, "\"state\":\"nosource\""), "%s", about(d)); }
    CHECK(!bad_event, "looking for the disk isn't a backup that is running: it was told as one %d times", bad_event);
    never = NULL;
    /* the one by hand, which never made one: nothing is made on its disk */
    CHECK(!run_(0, 1), "%s", err);
    CHECK(says(m, "\"state\":\"nosource\"") && !strcmp(inside("d3"), "") && says(m, "\"state\":\"none\""), "%s", about(m));
    n = opened_;
    later(NOSOURCE_TOLD + 5);
    turn(100);
    CHECK(says(m, "\"state\":\"idle\"") && opened_ > n - 1, "by hand it is only said for a while: %s", about(m));
    CHECK(says(d, "\"late\":false"), "a disk that is away isn't late in a day");
    later(9 * 86400);
    LATER(1);
    CHECK(SAYS(d, "\"late\":true", 10), "in nine it is: %s", about(d));
    put_in(1, 1);
    later(301);
    CHECK(WAIT(DD(0, 0)->last.when > when && !busy(), 20) && says(d, "\"state\":\"idle\"") && says(d, "\"late\":false"), "and when it is back it is copied by itself: %s", about(d));
}

/* the disk is pulled out while it is read, and what is left there is an empty folder */
static void c_pulled(void) {
    start();
    if (two_places("manual")) return;
    CHECK(!run_(0, 0), "%s", err);
    int a = n_of("d1/Code");
    char d[BKJ_ID];
    snprintf(d, sizeof d, "%s", id_of(0, 0));
    long long ok = num_of(d, "lastOk");
    sh("for i in $(seq 40); do echo new$i > '%s/d1/Code/n'$i; done", T);
    LATER(2);
    set_mode(1, SILENT);
    CHECK(!API(backup_run_now_at(AT(0, 0), err, sizeof err)) && WAIT(waits(1) > 0, 10), "%s", err);
    take_out(1);
    set_mode(1, FINE);
    CHECK(WAIT(!busy(), 20), "it ends");
    CHECK(!strcmp(kept(0, rel_of(a, "x.c")), "code\n"), "what there was of it is in the new one: '%s'", kept(0, rel_of(a, "x.c")));
    CHECK(num_of(d, "lastOk") == ok && !says(d, "\"why\":\"empty\"") && (says(d, "\"why\":\"lost\"") || says(d, "\"why\":\"away\"")), "and it isn't told as copied, nor as emptied: %s", about(d));
}

/* it is there, and has nothing: asked, never decided */
static void c_emptied(void) {
    start();
    if (two_places("manual")) return;
    CHECK(!run_(0, 0), "%s", err);
    int a = n_of("d1/Code");
    char d[BKJ_ID];
    snprintf(d, sizeof d, "%s", id_of(0, 0));
    char q[100], e[100];
    long long ok = num_of(d, "lastOk");
    sh("rm '%s/d1/Code/x.c'", T);
    CHECK(!run_(0, 0) && says(d, "\"why\":\"empty\"") && num_of(d, "lastOk") == ok, "%s", about(d));
    CHECK(!strcmp(kept(0, rel_of(a, "x.c")), "code\n"), "and what there was stays in the new one");
    /* the person says that it is right; an agent and a viewer can't say it */
    snprintf(q, sizeof q, "{\"n\":%d,\"path\":\"%s/d1/Code\"}", a, T);
    snprintf(e, sizeof e, "{\"n\":%d,\"path\":\"%s/d1/Code\",\"empty\":true}", a, T);
    char *t = now_text(), *p = strstr(t, q), *all = NULL;
    CHECK(p != NULL && asprintf(&all, "%.*s%s%s", (int)(p ? p - t : 0), t, e, p ? p + strlen(q) : "") > 0, "the settings: %s", t);
    for (int who = 1; who < 3; who++) CHECK(API(backup_settings_set_by(who, all, err, sizeof err)) && !strcmp(err, who == 1 ? "backup.keys.afar" : "hands.refused"), "%d: %s", who, err);
    CHECK(!API(backup_settings_set_by(0, all, err, sizeof err)), "%s", err);
    free(all);
    CHECK(!run_(0, 0) && says(d, "\"places\":[{") && !says(d, "\"why\":\"empty\"") && num_of(d, "lastOk") > ok, "then it is copied as it is: %s", about(d));
    CHECK(!strcmp(kept(0, rel_of(a, "x.c")), ""), "with nothing");
    sh("echo again > '%s/d1/Code/y.c'", T);
    CHECK(!run_(0, 0) && !strcmp(kept(0, rel_of(a, "y.c")), "again\n") && !strstr(now_text(), "\"empty\""), "with something in it, that isn't said any more: %s", now_text());
    for (int i = 0; i < 500 && strstr(saved(), "\"empty\""); i++) usleep(10000);
    CHECK(!strstr(saved(), "\"empty\""), "nor in the file");
    ok = num_of(d, "lastOk");
    sh("rm '%s/d1/Code/y.c'", T);
    CHECK(!run_(0, 0) && says(d, "\"why\":\"empty\"") && num_of(d, "lastOk") == ok, "and emptied again, it is asked again");
}

/* who may, and what may be chosen */
static void c_who(void) {
    static const char add[] = "[" JOB("All", WHOLE "," PLACE(1, "@1/Code"), TO("@0", "manual", "null")) "]", here[] = "[" JOB("All", WHOLE, TO("@0", "manual", "null")) "]";
    start();
    sh("mkdir '%s/d1/Code' '%s/d2/In'", T, T);
    CHECK(!set_jobs(here) && WAIT(!pending() && ndests == 1, 5), "%s", err);
    char t[2000], o[4000];
    for (int who = 1; who < 3; who++) {
        snprintf(t, sizeof t, "{\"rev\":%d,\"pauseOnBattery\":false,\"off\":false,\"jobs\":%s}", IN(set.rev), add);
        char *w = o;
        for (const char *p = t; *p; p++) if (*p == '@') w += sprintf(w, "%s/d", T); else *w++ = *p;
        *w = 0;
        CHECK(API(backup_settings_set_by(who, o, err, sizeof err)) && !strcmp(err, who == 1 ? "backup.keys.afar" : "hands.refused") && !IN(pending()), "%d can't add one: %s", who, err);
    }
    /* what each may be, whoever asks */
    set_jobs("[" JOB("All", WHOLE "," PLACE(1, "@7/no"), TO("@0", "manual", "null")) "]");
    CHECK(WAIT(!pending(), 5), "asked");
    refused_("one that isn't there", "backup.placeAway");
    snprintf(o, sizeof o, "[" JOB("All", WHOLE "," PLACE(1, "%s/Docs"), TO("@0", "manual", "null")) "]", H);
    set_jobs(o);
    CHECK(WAIT(!pending(), 5), "asked");
    refused_("the home by another way", "backup.sourceHasHome");
    CHECK(IN(set.j[0].nsrc) == 1, "and nothing of that is in the job: %s", now_text());
    /* twice, by two paths */
    sh("ln -s '%s/d1/Code' '%s/other'", T, T);
    snprintf(o, sizeof o, "[" JOB("All", PLACE(1, "@1/Code") "," PLACE(2, "%s/other"), TO("@0", "manual", "null")) "]", T);
    CHECK(!set_jobs(o) && WAIT(!pending() && set.j[0].nsrc == 1, 5), "%s %s", err, now_text());
    refused_("the same folder", "backup.sourceElsewhere");
    CHECK(!strstr(now_text(), "\"pending\""), "%s", now_text());
    /* the rest of the settings are anybody's as always, and the number stays */
    int a = n_of("d1/Code");
    CHECK(!strcmp(now_text(), now_text()) && !API(backup_settings_set_by(2, now_text(), err, sizeof err)) && n_of("d1/Code") == a, "%s", err);
}

/* a mark inside a folder of another disk, of the window's number, and an exclusion */
static void c_marks(void) {
    start();
    sh("mkdir -p '%s/d1/Code/a' '%s/d1/Code/b'; echo a > '%s/d1/Code/a/f'; echo b > '%s/d1/Code/b/f'; echo no > '%s/d1/Code/b/no'", T, T, T, T, T);
    CHECK(!set_jobs("[{\"name\":\"W\",\"icon\":\"code\",\"sources\":[\"Docs\"," PLACE(7, "@1/Code") "],\"exclude\":[\".lordos-places/7/b/no\"],\"dests\":[" TO("@0", "manual", "[\".lordos-places/7/b\"]") "," TO("@3", "manual", "null") "]}]"), "%s", err);
    CHECK(WAIT(!pending() && ndests == 2, 5), "%s", status());
    int a = n_of("d1/Code");
    CHECK(strstr(now_text(), rel_of(a, "b\"")) && strstr(now_text(), rel_of(a, "b/no")), "they are of its number: %s", now_text());
    CHECK(!run_(0, 0) && !run_(0, 1), "%s", err);
    CHECK(!strcmp(kept(0, rel_of(a, "b/f")), "b\n") && !strcmp(kept(0, rel_of(a, "a/f")), "") && !strcmp(kept(0, "Docs/a.txt"), "") && !strcmp(kept(0, rel_of(a, "b/no")), ""), "only that: %s", kept(0, rel_of(a, "b/no")));
    CHECK(!strcmp(kept(3, rel_of(a, "a/f")), "a\n") && !strcmp(kept(3, "Docs/a.txt"), "work\n") && !strcmp(kept(3, rel_of(a, "b/no")), ""), "and there, everything of the job but what is excluded");
    /* taken off the job: its mark goes with it, and nothing left to copy isn't everything */
    char q[300];
    int last = IN(set.j[0].src[1].rel == NULL);
    snprintf(q, sizeof q, "%s{\"n\":%d,\"path\":\"%s/d1/Code\"}%s", last ? "," : "", a, T, last ? "" : ",");
    CHECK(API(backup_settings_set_by(2, now_text(), err, sizeof err)) == 0, "%s", err);
    CHECK(resend(q, "") && strstr(err, "backup.badPath"), "a mark of nothing is refused: %s", err);
}

/* ---- a destination on a disk that the system opens (/srv/copies): folder 4 is no place of lord.fs's ---- */
static void c_dest(void) {
    lord_no[4] = lord_no[6] = lord_no[1] = 1;
    start();
    char o[4000], t[2000];
    sh("mkdir '%s/d4/mine'; echo theirs > '%s/d4/other'; ln -s '%s/d4/mine' '%s/way'", T, T, T, T);
    static const char jobs[] = "[" JOB("All", WHOLE, TO("@4/mine", "hourly", "null")) "]";
    /* only for the person here; today's window and the command can't, either */
    for (int who = 1; who < 3; who++) {
        snprintf(t, sizeof t, "{\"rev\":%d,\"pauseOnBattery\":false,\"off\":false,\"jobs\":%s}", IN(set.rev), jobs);
        char *w = o;
        for (const char *p = t; *p; p++) if (*p == '@') w += sprintf(w, "%s/d", T); else *w++ = *p;
        *w = 0;
        CHECK(!API(backup_settings_set_by(who, o, err, sizeof err)) && WAIT(!pending(), 5), "%s", err);
        refused_("not by an agent nor a viewer", "backup.destOutside");
    }
    snprintf(o, sizeof o, "{\"dest\":\"%s/d4/mine\",\"interval\":\"manual\",\"pauseOnBattery\":false,\"exclude\":[],\"encrypt\":false}", T);
    CHECK(!API(backup_configure(o, err, sizeof err)) && WAIT(!pending(), 5), "%s", err);
    refused_("nor by the old call, which the command has", "backup.destOutside");
    CHECK(IN(ndests) == 0 && !strcmp(inside("d4"), "./mine ./other "), "and nothing was made: %s", inside("d4"));
    CHECK(!set_jobs(jobs) && WAIT(!pending() && ndests == 1, 5), "%s: %s", err, status());
    later(301);
    CHECK(WAIT(DD(0, 0)->last.when && !busy(), 20) && !strncmp(inside("d4"), "./mine ./mine/LordOS-Backups ./mine/LordOS-Backups/", 45), "a backup: %.300s", inside("d4"));
    char d[BKJ_ID];
    snprintf(d, sizeof d, "%s", id_of(0, 0));
    CHECK(says(d, "\"available\":true") && num_of(d, "count") == 1 && num_of(d, "free") > 0, "%s", about(d));
    CHECK(IN(!strncmp(DD(0, 0)->machine, "/dev/null/", 10)), "what forgets to open it by its disk gets nowhere");
    /* the same one by another path, in the same job */
    snprintf(o, sizeof o, "[{\"id\":\"%s\"," "\"name\":\"All\",\"icon\":\"folder\",\"sources\":[\"\"],\"exclude\":[],\"dests\":[{\"id\":\"%s\",\"path\":\"@4/mine\",\"include\":null,\"interval\":\"hourly\",\"at\":null,\"encrypt\":false}," TO("%s/way", "manual", "null") "]}]", id_of(0, -1), d, T);
    CHECK(!set_jobs(o) && WAIT(!pending(), 5), "%s", err);
    refused_("twice", "backup.destTwice");
    char id[64];
    id[0] = 0;
    char *l = API(backup_list_json_at(AT(0, 0), err, sizeof err));
    CHECK(l && strstr(l, "\"id\":\""), "listed: %s", l ? l : err);
    snprintf(id, sizeof id, "%.17s", l && strstr(l, "\"id\":\"") ? strstr(l, "\"id\":\"") + 6 : "");
    free(l);
    /* its disk is taken out: every operation, and the folder that it left stays empty */
    take_out(4);
    long k = API(backup_look_at(AT(0, 0), err, sizeof err));
    CHECK(k > 0 && WAIT(DD(0, 0)->disk.seq >= k, 5) && says(d, "\"state\":\"nodest\"") && says(d, "\"available\":false"), "%s", about(d));
    (void)API(backup_run_now_at(AT(0, 0), err, sizeof err));
    CHECK(WAIT(!DD(0, 0)->asked && work == W_NONE, 10), "a run");
    const char *all[] = { "" };
    (void)API(backup_restore_places_at(AT(0, 0), id, all, 1, 0, " (r)", NULL, NULL, err, sizeof err));
    CHECK(WAIT(rres.done, 10) && !IN(rres.ok), "a restore ends, and says that nothing was: %s", from("\"restore\""));
    (void)API(backup_delete_at(AT(0, 0), id, err, sizeof err));
    CHECK(WAIT(work == W_NONE && !DD(0, 0)->del[0], 10), "a deletion");
    (void)API(backup_unlock_at(AT(0, 0), "a long passphrase", 1, err, sizeof err));
    CHECK(WAIT(!opening(DD(0, 0)) && work == W_NONE, 10), "encryption");
    later(3700);
    CHECK(WAIT(!DD(0, 0)->run_look && work == W_NONE, 10), "its time");
    CHECK(!strcmp(inside("d4"), ""), "nothing of all that wrote where the disk was: %s", inside("d4"));
    /* another disk there */
    in[5] = 4;
    later(3700);
    CHECK(WAIT(!DD(0, 0)->run_look && work == W_NONE, 10) && !strcmp(inside("d4"), "") && says(d, "\"available\":false"), "nor on another disk: %s", inside("d4"));
    /* and it comes back in another place */
    in[5] = -1;
    put_in(4, 6);
    long long was = IN((long long)DD(0, 0)->last.when);
    CHECK(!run_(0, 0) && WAIT(DD(0, 0)->last.when > was, 10) && says(d, "\"available\":true") && !strcmp(inside("d4"), ""), "found where it is now: %s", about(d));
    CHECK(num_of(d, "count") >= 1 && !strcmp(get(strcat(strcpy(o, T), "/d6/other")), "theirs\n"), "%s", about(d));
    /* it can't be used any more: it says why, and nothing is written */
    char had[1 << 14];
    snprintf(had, sizeof had, "%s", inside("d6"));
    refuse_[6] = "backup.destNotYours";
    k = API(backup_look_at(AT(0, 0), err, sizeof err));
    CHECK(WAIT(DD(0, 0)->disk.seq >= k, 5) && says(d, "\"state\":\"refused\",\"why\":\"backup.destNotYours\""), "%s", about(d));
    (void)API(backup_run_now_at(AT(0, 0), err, sizeof err));
    CHECK(WAIT(!busy(), 10) && !strcmp(had, inside("d6")), "and nothing more is there");
}

/* ---- the list of a backup, and restoring ---- */
static const char *ls_(const char *id, const char *rel) {
    static char o[1 << 14];
    char *j = NULL;
    err[0] = 0;
    for (double e = now_s() + 10; !j && !err[0] && now_s() < e;) if (!(j = API(backup_ls_json_at(AT(0, 0), id, rel, err, sizeof err)))) turn(3);
    snprintf(o, sizeof o, "%s", j ? j : err);
    free(j);
    return o;
}
static int back(const char *id, const char *const *rels, int n, const char *into) {
    int r = API(backup_restore_places_at(AT(0, 0), id, rels, n, 0, " (r)", NULL, into, err, sizeof err));
    return r || !WAIT(rres.done && work == W_NONE, 20) ? -1 : 0;
}
static char *at_(const char *rel) { static char p[4][PATH_MAX]; static int k; char *o = p[k++ % 4]; snprintf(o, PATH_MAX, "%s/%s", T, rel); return o; }
static void c_restore(void) {
    lord_no[2] = 1;                         /* the second one is a disk that the system opens: read by Backups, and written by nobody */
    start();
    if (two_places("manual")) return;
    CHECK(!run_(0, 0), "%s", err);
    int a = n_of("d1/Code"), b = n_of("d2/plan.ods");
    char id[64], want[400], bad[300];
    snprintf(id, sizeof id, "%s", newest_of(0));
    const char *l = ls_(id, "");
    JDoc j;
    CHECK(!json_parse(l, strlen(l), &j, NULL, 0) && !strstr(l, "\"name\":\".lordos-places\""), "the folder they are in isn't listed: %s", l);
    json_free(&j);
    snprintf(want, sizeof want, "\"place\":{\"n\":%d,\"name\":\"Code\",\"path\":\"%s/d1/Code\",\"state\":\"copied\",", a, T);
    const char *p = strstr(l, want);
    CHECK(p && strstr(p, "\"away\":false}}"), "%s", l);
    snprintf(want, sizeof want, "{\"name\":\"%s\",\"dir\":false,\"link\":false,\"size\":5,", rel_of(b, ""));
    CHECK(strstr(l, want) && strstr(strstr(l, want), "\"away\":true}}"), "a file, that LordOS can't put back by itself: %s", l);
    CHECK(strstr(ls_(id, rel_of(a, "")), "\"name\":\"x.c\""), "and one is opened: %s", ls_(id, rel_of(a, "")));
    /* a file, to its disk */
    const char *one[] = { rel_of(a, "x.c") }, *all[] = { "" }, *two[] = { rel_of(a, ""), rel_of(b, ""), "Docs" };
    sh("rm '%s/d1/Code/x.c'", T);
    CHECK(!back(id, one, 1, NULL) && IN(rres.ok) && !strcmp(get(at_("d1/Code/x.c")), "code\n"), "%s", from("\"restore\""));
    /* the command doesn't: it has nothing more than it had */
    sh("rm '%s/d1/Code/x.c'", T);
    CHECK(!API(backup_restore_list_at(AT(0, 0), id, one, 1, 0, " (r)", NULL, err, sizeof err)) && WAIT(rres.done && work == W_NONE, 10) && !IN(rres.ok) && access(at_("d1/Code/x.c"), F_OK), "%s", status());
    CHECK(strstr(status(), "backup.placeAway"), "and it is told: %s", from("\"restore\""));
    /* everything: what can't go back by itself is told */
    sh("rm '%s/Docs/a.txt' '%s/d2/plan.ods'", H, T);
    CHECK(!back(id, all, 1, NULL) && !IN(rres.ok) && !strcmp(get(at_("d1/Code/x.c")), "code\n") && !strcmp(get(in_home("Docs/a.txt")), "work\n"), "%s", from("\"restore\""));
    snprintf(want, sizeof want, "\"failedCount\":1,\"failed\":[{\"rel\":\"%s\",\"error\":\"backup.placeAway\"}]", rel_of(b, ""));
    CHECK(strstr(status(), want) && access(at_("d2/plan.ods"), F_OK), "%s", from("\"restore\""));
    CHECK(access(in_home(".lordos-places"), F_OK), "nothing of that in the home");
    /* its disk isn't there, or it is another one: never the folder it left */
    take_out(1);
    CHECK(!back(id, one, 1, NULL) && !IN(rres.ok) && !strcmp(inside("d1"), ""), "%s", inside("d1"));
    in[5] = 1;
    CHECK(!back(id, one, 1, NULL) && !IN(rres.ok) && !strcmp(inside("d1"), ""), "%s", inside("d1"));
    in[5] = -1;
    /* the person says where */
    sh("mkdir '%s/Back'", H);
    CHECK(!back(id, two, 3, in_home("Back")) && IN(rres.ok), "%s", from("\"restore\""));
    CHECK(!strcmp(inside("home/Back"), "./Code ./Code/x.c ./Docs ./Docs/a.txt ./plan.ods "), "each by its name: %s", inside("home/Back"));
    /* never where lord.fs can't write, by whatever way */
    snprintf(bad, sizeof bad, "%s/d2", T);
    CHECK(!back(id, two, 3, bad) && !IN(rres.ok) && strstr(status(), "backup.destNotAllowed") && !strstr(inside("d2"), "Code"), "%s", inside("d2"));
    sh("mkdir -p '%s/.config/autostart'", H);
    CHECK(!back(id, two, 3, in_home(".config/autostart")) && !IN(rres.ok) && !strcmp(inside("home/.config/autostart"), ""), "%s", inside("home/.config/autostart"));
    CHECK(API(backup_restore_places_at(AT(0, 0), id, two, 3, 0, " (r)", "/tmp", in_home("Back"), err, sizeof err)), "not both");
    /* taken off the job: what the backups have of it stays, and is only given where the person says */
    snprintf(bad, sizeof bad, ",{\"n\":%d,\"path\":\"%s/d1/Code\"}", a, T);
    CHECK(!resend(bad, ""), "%s", err);
    put_in(1, 1);
    snprintf(want, sizeof want, "\"place\":{\"n\":%d,\"name\":\"Code\",", a);
    l = ls_(id, "");
    CHECK(strstr(l, want) && strstr(strstr(l, want), "\"away\":true}}"), "still listed: %s", l);
    sh("rm '%s/d1/Code/x.c'", T);
    CHECK(!back(id, one, 1, NULL) && !IN(rres.ok) && access(at_("d1/Code/x.c"), F_OK), "the path that the backup says is never one to write in");
    CHECK(!says(id_of(0, 0), rel_of(a, "") + 15), "nor is it told as one of the job's: %s", about(id_of(0, 0)));
}

/* signing in again: what is known of the last ones, and with the state lost, what the backups say */
static void c_kept(void) {
    start();
    if (two_places("hourly")) return;
    CHECK(!run_(0, 0), "%s", err);
    take_out(1);
    CHECK(!run_(0, 0), "%s", err);
}
static void c_kept_again(void) {
    in[1] = -1;
    later(86400);           /* (the clock of the session before went on by itself) */
    set_mode(0, OUT);
    start();
    char d[BKJ_ID];
    snprintf(d, sizeof d, "%s", id_of(0, 0));
    CHECK(SAYS(d, "\"available\":false", 5) && says(d, "\"state\":\"kept\",\"why\":\"away\"") && says(d, "\"state\":\"copied\""), "with the destination away too: %s", about(d));
    CHECK(num_of(d, "made") > num_of(d, "lastOk") && says(d, "\"last\":{\"when\":0"), "when the last one was made is known, and that it isn't a whole one: %s", about(d));
    sh("rm '%s/.local/state/lordos/backup-state.json'", H);
}
static void c_kept_lost(void) {
    in[1] = -1;
    start();
    char d[BKJ_ID];
    snprintf(d, sizeof d, "%s", id_of(0, 0));
    CHECK(WAIT(ndests == 1 && DD(0, 0)->disk.known == 2, 5) && num_of(d, "count") == 2, "%s", about(d));
    CHECK(num_of(d, "lastOk") == (long long)IN((long long)bk_id_time(DD(0, 0)->disk.ids[0])), "the last whole one is the first, not the newest: %s", about(d));
}

/* a machine in a folder of another disk that is on isn't copied; the same one, off, is */
static void c_machine(void) {
    start();
    sh("mkdir -p '%s/d1/VMs/Deb.lordvm/disks' '%s/d1/VMs/Off.lordvm/disks'; echo img > '%s/d1/VMs/Deb.lordvm/disks/a.qcow2'; echo img > '%s/d1/VMs/Off.lordvm/disks/a.qcow2'; echo 1 > '%s/d1/VMs/Deb.lordvm/on'", T, T, T, T, T);
    CHECK(!set_jobs("[" JOB("W", PLACE(1, "@1/VMs") "," PLACE(2, "@1/VMs/Deb.lordvm"), TO("@0", "manual", "null")) "]") && WAIT(!pending() && ndests == 1, 5), "%s", err);
    int a = n_of("d1/VMs"), b = n_of("d1/VMs/Deb.lordvm");
    CHECK(!run_(0, 0), "%s", err);
    CHECK(!strcmp(kept(0, rel_of(a, "Off.lordvm/disks/a.qcow2")), "img\n") && !strcmp(kept(0, rel_of(a, "Deb.lordvm/disks/a.qcow2")), ""), "the one inside: %s", kept(0, rel_of(a, "Deb.lordvm/disks/a.qcow2")));
    CHECK(!strcmp(kept(0, rel_of(b, "disks/a.qcow2")), ""), "and the one that is the folder itself");
    CHECK(says(id_of(0, 0), "\"machinesBusy\":"), "%s", about(id_of(0, 0)));
}

/* a passphrase: what was on other disks is as closed as the rest, and is listed once it is open */
static void c_sealed(void) {
    start();
    if (two_places("manual")) return;
    CHECK(!API(backup_unlock_at(AT(0, 0), "a long passphrase", 1, err, sizeof err)) && WAIT(DD(0, 0)->ures.done, 60) && IN(DD(0, 0)->ures.ok), "%s", about(id_of(0, 0)));
    sh("echo '%s' > '%s/d1/Code/x.c'", SECRET, T);
    CHECK(!run_(0, 0) && says(id_of(0, 0), "\"state\":\"copied\""), "%s", about(id_of(0, 0)));
    CHECK(in_the_clear(0) == 0 && nfiles > 3, "%s is in the clear", found);
    char id[64], want[300];
    int a = n_of("d1/Code");
    snprintf(id, sizeof id, "%s", newest_of(0));
    snprintf(want, sizeof want, "\"place\":{\"n\":%d,\"name\":\"Code\",\"path\":\"%s/d1/Code\",\"state\":\"copied\"", a, T);
    CHECK(strstr(ls_(id, ""), want) && strstr(ls_(id, ""), "\"dir\":false,\"link\":false,\"size\":5,"), "%s", ls_(id, ""));
    sh("rm '%s/d1/Code/x.c'", T);
    const char *one[] = { rel_of(a, "") };
    CHECK(!back(id, one, 1, NULL) && IN(rres.ok) && strstr(get(at_("d1/Code/x.c")), SECRET), "%s", from("\"restore\""));
}

/* a passphrase in a destination on a disk that the system opens: its keys are read and written by the disk too, never by the path */
static void c_sealed_dest(void) {
    lord_no[4] = lord_no[6] = 1;
    start();
    sh("mkdir '%s/d4/mine'; echo '%s' > '%s/home/Docs/a.txt'", T, SECRET, T);
    char o[4000], *w = o;
    for (const char *p = "[" JOB("All", WHOLE, TO("@4/mine", "manual", "null")) "]"; *p; p++) if (*p == '@') w += sprintf(w, "%s/d", T); else *w++ = *p;
    *w = 0;
    CHECK(!set_jobs(o) && WAIT(!pending() && ndests == 1, 5), "%s: %s", err, status());
    char d[BKJ_ID], id[64];
    snprintf(d, sizeof d, "%s", id_of(0, 0));
    CHECK(!API(backup_unlock_at(AT(0, 0), "a long passphrase", 1, err, sizeof err)) && WAIT(DD(0, 0)->ures.done, 60) && IN(DD(0, 0)->ures.ok), "%s", about(d));
    CHECK(says(d, "\"encrypted\":true") && !strncmp(inside("d4"), "./mine ./mine/LordOS-Backups ", 29), "its keys are there: %s", inside("d4"));
    CHECK(!run_(0, 0) && num_of(d, "count") == 1, "%s", about(d));
    CHECK(in_the_clear(4) == 0 && nfiles > 3, "%s is in the clear", found);
    char *l = API(backup_list_json_at(AT(0, 0), err, sizeof err));
    snprintf(id, sizeof id, "%.17s", l && strstr(l, "\"id\":\"") ? strstr(l, "\"id\":\"") + 6 : "");
    free(l);
    /* taken out: opening it, or closing it with a new one, makes nothing where it was */
    take_out(4);
    long k = API(backup_look_at(AT(0, 0), err, sizeof err));
    CHECK(WAIT(DD(0, 0)->disk.seq >= k, 5) && says(d, "\"available\":false"), "%s", about(d));
    for (int make = 0; make < 2; make++) {
        (void)API(backup_unlock_at(AT(0, 0), "another long one", make, err, sizeof err));
        CHECK(WAIT(!opening(DD(0, 0)) && work == W_NONE, 60) && !strcmp(inside("d4"), ""), "nothing: %s", inside("d4"));
    }
    /* back, in another place: the same keys open it, and what it had comes back */
    put_in(4, 6);
    k = API(backup_look_at(AT(0, 0), err, sizeof err));
    CHECK(WAIT(DD(0, 0)->disk.seq >= k, 5) && says(d, "\"available\":true") && says(d, "\"encrypted\":true"), "%s", about(d));
    if (says(d, "\"locked\":true")) CHECK(!API(backup_unlock_at(AT(0, 0), "a long passphrase", 0, err, sizeof err)) && WAIT(DD(0, 0)->ures.done, 60) && IN(DD(0, 0)->ures.ok), "%s", about(d));
    CHECK(strstr(ls_(id, "Docs"), "\"name\":\"a.txt\""), "listed: %s", ls_(id, "Docs"));
    sh("rm '%s/home/Docs/a.txt'", T);
    const char *one[] = { "Docs/a.txt" };
    CHECK(!back(id, one, 1, NULL) && IN(rres.ok) && strstr(get(at_("home/Docs/a.txt")), SECRET), "%s", from("\"restore\""));
    CHECK(!run_(0, 0) && num_of(d, "count") == 2 && !strcmp(inside("d4"), ""), "and the next one goes there: %s", about(d));
}

static const struct { const char *name; void (*fn)(void); int same; } cases[] = {
    { "copied", c_copied, 0 }, { "away", c_away, 0 }, { "alone", c_alone, 0 }, { "pulled", c_pulled, 0 }, { "emptied", c_emptied, 0 }, { "who", c_who, 0 }, { "marks", c_marks, 0 }, { "dest", c_dest, 0 },
    { "restore", c_restore, 0 }, { "kept", c_kept, 0 }, { "kept-again", c_kept_again, 1 }, { "kept-lost", c_kept_lost, 1 }, { "machine", c_machine, 0 }, { "sealed", c_sealed, 0 }, { "sealed-dest", c_sealed_dest, 0 },
};
