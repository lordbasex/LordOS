/* backup_keys_test.c — encrypted backups that open with a password, a security key, both or a recovery key, from Backups' settings to the files that come back
 * (docs/BACKUP-KEYS.md): the real backup.c, bkopen.c and store.c with the real lord-vault and the software security key. Each computer is a process with a home
 * of its own; what they share is the disk.
 *
 *   1  a computer makes the set, changes a disk that had plain backups to encrypted ones, and goes on without the key or a password
 *   2  that computer is lost: a new LordOS with the same name, and only the disk. Each way opens the backups and no other does; everything comes back; and what
 *      was on the disk is the same, byte for byte, whatever is asked of it (without keys, with the password of before, and with keys)
 *   3  the new one goes on: its backups go beside, never among those; both of them write in one folder when a person says so; Lock in the middle of a restore */
#include "../src/backup/backup.c"
#pragma GCC diagnostic ignored "-Wformat-truncation"
#include "../src/vault/fidodev.h"
#include "../src/vault/vclient.h"
#include <poll.h>
#include <semaphore.h>
#include <signal.h>

int softfido_pair(const char *pin, const char *seed, pid_t pid[2]);
static int fails, total;
#define CHECK(ok, ...) do { total++; if (!(ok)) { fails++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); fflush(stdout); } } while (0)
#define PW "correct horse 1"
#define OLDPW "la de antes 9"
#define PIN "yz-PIN-one"
#define SECRET "the-only-text-of-this-file"

/* the test's disk is a folder outside of the test's home */
static char T[200], H[300], D[300];
int __real_fsops_allowed(const char *p);
int __wrap_fsops_allowed(const char *p);
int __wrap_fsops_allowed(const char *p) { return !strncmp(p, T, strlen(T)) || __real_fsops_allowed(p); }
size_t vm_backup_hold(const char *rel) { (void)rel; return 0; }
int vm_dir_active(const char *dir, int (*alive)(long pid)) { (void)dir; (void)alive; return 0; }

/* ---- the security keys: a bit for each that is plugged in ---- */
static volatile int plugged;
static const char *const seeds[] = { "1111111111111111111111111111111111111111111111111111111111111111", "2222222222222222222222222222222222222222222222222222222222222222" };
int fidodev_list(FidoDev *d, int max) {
    int n = 0;
    for (int i = 0; i < 2 && n < max; i++) {
        if (!(plugged & 1 << i)) continue;
        memset(&d[n], 0, sizeof d[n]);
        snprintf(d[n].path, sizeof d[n].path, "/dev/hidraw9%d", i);
        snprintf(d[n++].name, sizeof d[0].name, "Test key %d", i + 1);
    }
    return n;
}
static sem_t want_key, have_key;
static volatile int key_no, key_fd;
static void *plugger(void *arg) { for (;;) { pid_t q[2]; sem_wait(&want_key); key_fd = softfido_pair(PIN, seeds[key_no], q); sem_post(&have_key); } return arg; }
int fidodev_open(const char *p) { key_no = p[12] - '0'; sem_post(&want_key); sem_wait(&have_key); return key_fd; }

/* ---- what the window does ---- */
static void on_event(const char *j) { (void)j; }
static void turn(int ms) { struct pollfd p = { backup_fd(), POLLIN, 0 }; if (poll(&p, 1, ms) > 0) backup_dispatch(on_event); }
static JDoc sd;
static const JVal *status(void) {
    static char *s;
    json_free(&sd);
    memset(&sd, 0, sizeof sd);
    free(s);
    s = backup_status_json();
    if (!s || json_parse(s, strlen(s), &sd, NULL, 0)) { CHECK(0, "the status isn't JSON: %.200s", s ? s : "-"); return NULL; }
    return sd.root;
}
/* a destination's status, by its place in the settings: "<job>/<n>" is found by id */
static const JVal *dest_st(const char *id) {
    const JVal *r = status(), *js = r ? json_get(r, "jobs") : NULL;
    for (const JVal *j = js ? js->kid : NULL; j; j = j->next) {
        const JVal *ds = json_get(j, "dests");
        for (const JVal *d = ds ? ds->kid : NULL; d; d = d->next) if (!strcmp(json_str(d, "id"), id)) return d;
    }
    return NULL;
}
static int count_of(const char *id) { const JVal *d = dest_st(id); return d ? (int)json_num(d, "count", -1) : -2; }
static char *conf(void) { static char *s; free(s); return s = backup_settings_json(); }
/* the settings, with the jobs given instead of theirs. The code, "" when it was taken */
static const char *set_jobs(const char *jobs) {
    static char err[256];
    char *j = NULL, *c = conf();
    JDoc d;
    err[0] = 0;
    if (json_parse(c, strlen(c), &d, NULL, 0)) return "no settings";
    if (asprintf(&j, "{\"version\":1,\"rev\":%.0f,\"off\":false,\"pauseOnBattery\":false,\"jobs\":%s}", json_num(d.root, "rev", 0), jobs) < 0) return "no memory";
    json_free(&d);
    if (!backup_settings_set(j, err, sizeof err)) err[0] = 0; else if (!err[0]) snprintf(err, sizeof err, "refused");
    free(j);
    return err;
}
/* the last destination of a job, when it is taken: its id and its folder. "": it was refused, and why */
static char dest_id[40], dest_folder[200], why_not[80];
static const char *taken(const char *job, int nth) {
    dest_id[0] = dest_folder[0] = why_not[0] = 0;
    for (int i = 0; i < 1500; i++) {
        turn(10);
        char *c = conf();
        JDoc d;
        if (json_parse(c, strlen(c), &d, NULL, 0)) continue;
        const JVal *js = json_get(d.root, "jobs");
        int waits = 0;
        for (const JVal *j = js ? js->kid : NULL; j; j = j->next) {
            if (strcmp(json_str(j, "name"), job)) continue;
            const JVal *ds = json_get(j, "dests"), *o = ds ? ds->kid : NULL;
            for (int k = 0; o && k < nth; k++) o = o->next;
            if (!o) break;
            const JVal *chk = json_get(o, "checking"), *no = json_get(o, "error");
            waits = chk && chk->type == J_BOOL && chk->num;
            snprintf(dest_id, sizeof dest_id, "%s", json_str(o, "id"));
            snprintf(dest_folder, sizeof dest_folder, "%s", json_get(o, "folder") ? json_str(o, "folder") : "");
            if (no && no->type == J_STR) snprintf(why_not, sizeof why_not, "%s", no->str);
        }
        json_free(&d);
        const JVal *s = waits || !dest_id[0] ? NULL : dest_st(dest_id);
        if (why_not[0]) return "";
        if (s && json_get(s, "checking") && !json_get(s, "checking")->num && json_num(s, "free", -1) >= 0) return dest_id;
    }
    return "";
}
static const char *job_id(const char *name) {
    static char id[40];
    char *c = conf();
    JDoc d;
    id[0] = 0;
    if (json_parse(c, strlen(c), &d, NULL, 0)) return id;
    for (const JVal *j = json_get(d.root, "jobs")->kid; j; j = j->next) if (!strcmp(json_str(j, "name"), name)) snprintf(id, sizeof id, "%s", json_str(j, "id"));
    json_free(&d);
    return id;
}
static BkAt at_of(const char *job, const char *dest) {
    static char j[40], d[40];
    snprintf(j, sizeof j, "%s", job_id(job));
    snprintf(d, sizeof d, "%s", dest);
    return (BkAt){ .job = j, .dest = d };
}
static double now_(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
/* nothing is going on any more */
static void quiet_(double s) {
    double e = now_() + s, since = 0;
    while (now_() < e) {
        turn(20);
        pthread_mutex_lock(&mu);
        int busy = working != NULL || rjob.pending || rescue.busy;
        for (int i = 0; i < ndests; i++) busy |= dests[i]->asked || dests[i]->del[0] || dests[i]->run_look || checking(dests[i]);
        pthread_mutex_unlock(&mu);
        if (busy) since = 0; else if (!since) since = now_(); else if (now_() - since > 0.3) return;
    }
}
/* one backup on that destination: "" or why not */
static const char *run_at(const char *job, const char *dest) {
    static char err[256];
    BkAt at = at_of(job, dest);
    int was = count_of(dest);
    err[0] = 0;
    sleep(1);                               /* (a backup's name is its second) */
    if (backup_run_now_at(&at, err, sizeof err)) return err;
    quiet_(60);
    if (count_of(dest) <= was) snprintf(err, sizeof err, "none was made (%d, %d): %s", was, count_of(dest), dest_st(dest) ? json_str(json_get(dest_st(dest), "last"), "error") : "-");
    return err;
}

static char rec[64], setid[40], op_code[64];
static const char *wait_op(void) {
    for (int i = 0; i < 6000; i++) {
        static char st[32];
        JDoc d;
        char *j = backup_keys_op();
        if (!j || json_parse(j, strlen(j), &d, NULL, 0)) { free(j); return "none"; }
        snprintf(st, sizeof st, "%s", d.root->type == J_OBJ ? json_str(d.root, "st") : "none");
        if (!strcmp(st, "error")) snprintf(op_code, sizeof op_code, "%s", json_str(d.root, "code"));
        if (d.root->type == J_OBJ && json_get(d.root, "set") && json_str(d.root, "set")[0]) snprintf(setid, sizeof setid, "%s", json_str(d.root, "set"));
        if (!strcmp(st, "recovery")) snprintf(rec, sizeof rec, "%s", json_str(d.root, "recovery"));
        json_free(&d);
        free(j);
        if (!strcmp(st, "error")) return op_code;
        if (!strcmp(st, "done") || !strcmp(st, "recovery")) { turn(0); return st; }
        turn(10);
    }
    return "never";
}
static int op_no;
#define ASK(want, ...) do { char e_[256] = ""; op_no = backup_keys_ask(&(BackupKeysAsk){ __VA_ARGS__ }, e_, sizeof e_); const char *s_ = op_no > 0 ? wait_op() : e_; \
        CHECK(!strcmp(s_, want), "wanted %s, got %s", want, s_); } while (0)

static void put(const char *rel, const char *text, size_t pad) {
    char p[700];
    snprintf(p, sizeof p, "%s/%s", H, rel);
    FILE *f = fopen(p, "w");
    if (!f) { perror(p); exit(2); }
    fputs(text, f);
    unsigned x = 7;
    for (size_t i = 0; i < pad; i++) { x = x * 1103515245 + 12345; fputc((int)(x >> 16 & 255), f); }
    fclose(f);
}
static char *sh(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static char *sh(const char *fmt, ...) {
    char c[2000], *out = calloc(1, 65536);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(c, sizeof c, fmt, ap);
    va_end(ap);
    FILE *f = popen(c, "r");
    size_t n = f ? fread(out, 1, 65535, f) : 0;
    if (f) pclose(f);
    while (n && out[n - 1] == '\n') out[--n] = 0;
    return out;
}
/* everything of a folder: its names, kinds, sizes, permissions, times (also of the last change of anything of them) and contents */
static char *print_of(const char *dir) {
    return sh("cd '%s' && { find . -printf '%%P %%y %%s %%m %%n %%T@ %%C@ %%l\\n' | LC_ALL=C sort; find . -type f -print0 | LC_ALL=C sort -z | xargs -0 -r sha256sum; } | sha256sum", dir);
}
#define SAME(was, dir, ...) do { char *n_ = print_of(dir); CHECK(!strcmp(was, n_), __VA_ARGS__); free(n_); } while (0)

static void computer(const char *name, int fresh) {
    char p[400];
    snprintf(H, sizeof H, "%s/%s", T, name);
    mkdir(H, 0700);
    setenv("HOME", H, 1);
    setenv("XDG_RUNTIME_DIR", H, 1);        /* never the session's own bus */
    unsetenv("XDG_DATA_HOME");
    unsetenv("DBUS_SESSION_BUS_ADDRESS");
    if (fresh) { snprintf(p, sizeof p, "%s/.config", H); mkdir(p, 0700); snprintf(p, sizeof p, "%s/.config/lordos", H); mkdir(p, 0700); }
    CHECK(!backup_start(H, "ana"), "Backups started");
    pthread_mutex_lock(&mu);
    started_at -= 1000;                     /* (nothing is made by itself in the first five minutes) */
    pthread_mutex_unlock(&mu);
    quiet_(10);
}
static void save(const char *k, const char *v) { char p[400]; snprintf(p, sizeof p, "%s/say-%s", T, k); FILE *f = fopen(p, "w"); if (f) { fputs(v, f); fclose(f); } }
static char *load(const char *k) { return sh("cat '%s/say-%s'", T, k); }

/* ---- 1 ---- */
static void first_computer(void) {
    char e[256] = "", p[500], *was;
    computer("one", 1);
    put("carta.txt", SECRET, 0);
    snprintf(p, sizeof p, "%s/Fotos", H); mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/Fotos/vacía", H); mkdir(p, 0750);
    put("Fotos/grande ñ.bin", "x", 9u << 20);
    put("Fotos/otra.bin", "y", 300000);
    put("cambia.txt", "uno", 0);
    snprintf(p, sizeof p, "%s/enlace", H);
    CHECK(!symlink("carta.txt", p), "a link");
    /* what there was before: plain backups in one disk, encrypted ones with a password in another folder */
    snprintf(p, sizeof p, "%s/a", D); mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/b", D); mkdir(p, 0755);
    char *jobs;
    if (asprintf(&jobs, "[{\"name\":\"Personal\",\"icon\":\"home\",\"sources\":[\"\"],\"exclude\":[],\"dests\":[{\"path\":\"%s/a\",\"include\":null,\"interval\":\"manual\",\"at\":null,\"encrypt\":false},"
                        "{\"path\":\"%s/b\",\"include\":null,\"interval\":\"manual\",\"at\":null,\"encrypt\":true}]}]", D, D) < 0) exit(2);
    const char *no = set_jobs(jobs);
    CHECK(!no[0], "the job: %s", no);
    char plain[40], old[40];
    snprintf(plain, sizeof plain, "%s", taken("Personal", 0));
    snprintf(old, sizeof old, "%s", taken("Personal", 1));
    CHECK(plain[0] && old[0], "both are taken: %s", why_not);
    CHECK(!*(no = run_at("Personal", plain)), "a plain one: %s", no);
    BkAt at = at_of("Personal", old);
    CHECK(!backup_unlock_at(&at, OLDPW, 1, e, sizeof e), "encryption of before: %s", e);
    quiet_(30);
    CHECK(!*(no = run_at("Personal", old)), "one with a password: %s", no);
    free(jobs);

    /* the set: nothing before the recovery key is noted */
    plugged = 1;
    ASK("recovery", .what = "make", .mode = "both", .password = PW, .pin = PIN);
    CHECK(strlen(rec) == 47 && !backup_keys_noted(op_no) && !strcmp(wait_op(), "done"), "the set is made");
    CHECK(!strstr(backup_status_json(), rec) && strstr(backup_status_json(), "\"mode\":\"both\""), "the recovery key isn't in the status");
    save("rec", rec);
    save("set", setid);
    plugged = 0;                            /* from here on nobody has the key or types a password */
    backup_away();

    /* the same disk, encrypted: a second destination in the same place, and the plain one by hand */
    static const char *const both_ = "[{\"id\":\"%s\",\"name\":\"Personal\",\"icon\":\"home\",\"sources\":[\"\"],\"exclude\":[],\"dests\":[{\"path\":\"%s/a\",\"include\":null,\"interval\":\"hourly\",\"at\":null,\"encrypt\":true,\"keys\":\"%s\"},"
        "{\"id\":\"%s\",\"path\":\"%s/a\",\"include\":null,\"interval\":\"manual\",\"at\":null,\"encrypt\":false},{\"id\":\"%s\",\"path\":\"%s/b\",\"include\":null,\"interval\":\"manual\",\"at\":null,\"encrypt\":true}]}]";
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-nonliteral"
    if (asprintf(&jobs, both_, job_id("Personal"), D, "0123456789abcdef0123456789abcdef", plain, D, old, D) < 0) exit(2);
    CHECK(!strcmp(no = set_jobs(jobs), "backup.openFirst"), "a set that isn't here: %s", no);
    free(jobs);
    snprintf(p, sizeof p, "%s/a/" BK_DIRNAME, D);
    char *names = sh("ls '%s'", p);
    snprintf(p, sizeof p, "%s/a/" BK_DIRNAME "/%s", D, names);
    was = print_of(p);
    if (asprintf(&jobs, both_, job_id("Personal"), D, setid, plain, D, old, D) < 0) exit(2);
#pragma GCC diagnostic pop
    CHECK(!*(no = set_jobs(jobs)), "encrypted, beside the plain ones: %s", no);
    free(jobs);
    char enc[40];
    snprintf(enc, sizeof enc, "%s", taken("Personal", 0));
    CHECK(enc[0] && strcmp(enc, plain), "it is taken: %s", why_not);
    /* by itself, for it is every hour: with no key plugged in and nothing typed */
    for (int i = 0; i < 1500 && count_of(enc) < 1; i++) turn(20);
    quiet_(30);
    CHECK(count_of(enc) == 1, "the first one is made by itself (%d)", count_of(enc));
    const JVal *s = dest_st(enc);
    CHECK(s && !strcmp(json_str(s, "keys"), setid) && json_get(s, "encrypted")->num && !json_get(s, "locked")->num && json_num(s, "used", 0) > 9e6 && json_get(s, "later")->type == J_NULL, "how it is told");
    put("cambia.txt", "dos", 0);
    CHECK(!*(no = run_at("Personal", enc)), "another: %s", no);
    put("nuevo.txt", "tres", 0);
    CHECK(!*(no = run_at("Personal", enc)), "and another: %s", no);
    SAME(was, p, "the plain ones aren't touched by the new ones");
    free(was);
    /* shut: how many and when is seen, what they have isn't */
    char *l = backup_list_json_at(&(BkAt){ .job = job_id("Personal"), .dest = enc }, e, sizeof e), id[BK_ID_LEN] = "";
    const char *q = l ? strstr(l, "\"id\":\"") : NULL;
    if (q) snprintf(id, sizeof id, "%.*s", BK_ID_LEN - 1, q + 6);
    at = at_of("Personal", enc);
    CHECK(id[0] && !backup_ls_json_at(&at, id, "", e, sizeof e) && !strcmp(e, "backup.openFirst"), "shut: %s", e);
    const char *all[] = { "" };
    CHECK(backup_restore_list_at(&at, id, all, 1, 0, " (r)", NULL, e, sizeof e) && !strcmp(e, "backup.openFirst"), "nor restored: %s", e);
    free(l);
    /* nothing of it can be read on the disk */
    char *in = sh("cd '%s/a/" BK_DIRNAME "'/*.v2 && { grep -rlaF -e '" SECRET "' -e 'carta.txt' -e 'grande' . ; find . -name '*carta*'; } | wc -l", D);
    CHECK(!strcmp(in, "0"), "neither a text nor a name is there: %s", in);
    free(in);
    in = sh("find '%s/.local/share/lordos/backup' ! -perm 600 -type f | wc -l", H);
    CHECK(!strcmp(in, "0"), "what is kept here is nobody else's");
    free(in);
    free(names);
}

/* ---- 2 ---- */
static char *found_folder(const char *path, int v2, int enc) {
    static char f[200];
    const JVal *r = status(), *l = r ? json_get(json_get(r, "look"), "list") : NULL;
    f[0] = 0;
    for (const JVal *o = l ? l->kid : NULL; o; o = o->next)
        if (!strcmp(json_str(o, "path"), path) && !!json_get(o, "keys") == v2 && (json_get(o, "encrypted")->num != 0) == enc) snprintf(f, sizeof f, "%s", json_str(o, "folder"));
    return f;
}
/* a job that is only for restoring, as the page makes it. Its destination's id */
static const char *rescue_job(const char *name, const char *path, const char *folder, int enc, const char *keys, const char *flag, const char *every) {
    char one[1500], v[8000];
    snprintf(one, sizeof one, "{\"name\":\"%s\",\"icon\":\"home\",\"sources\":[\"\"],\"exclude\":[],\"dests\":[{\"path\":\"%s\",\"folder\":\"%s\",\"include\":null,\"interval\":\"%s\",\"at\":null,\"encrypt\":%s%s%s%s%s}]}",
        name, path, folder, every, enc ? "true" : "false", keys ? ",\"keys\":\"" : "", keys ? keys : "", keys ? "\"" : "", flag);
    /* with the ones there are */
    char *c = conf(), *a = strstr(c, "\"jobs\":["), *z = strrchr(c, ']');
    snprintf(v, sizeof v, "[%.*s%s%s]", (int)(z - a - 8), a + 8, z - a > 8 ? "," : "", one);
    const char *no = set_jobs(v);
    return no[0] ? no : "";
}
static int same_home(const char *a, const char *b) {
    char *d = sh("diff -r --no-dereference -x .config -x .local -x .cache -x '* (r)*' '%s/%s' '%s/%s' 2>&1 | head -5", T, a, T, b);
    int r = !d[0];
    if (!r) printf("  differ: %s\n", d);
    free(d);
    return r;
}
static void last_id_of(const char *job, const char *dest, char id[BK_ID_LEN]) {
    char e[256], *l = backup_list_json_at(&(BkAt){ .job = job_id(job), .dest = dest }, e, sizeof e);
    id[0] = 0;
    for (const char *q = l; q && (q = strstr(q, "\"id\":\"")); q += 6) snprintf(id, BK_ID_LEN, "%.*s", BK_ID_LEN - 1, q + 6);
    free(l);
}
static const char *restore_all(const char *job, const char *dest) {
    static char e[256];
    char id[BK_ID_LEN];
    last_id_of(job, dest, id);
    BkAt at = at_of(job, dest);
    const char *all[] = { "" };
    e[0] = 0;
    if (backup_restore_list_at(&at, id, all, 1, 0, " (r)", NULL, e, sizeof e)) return e;
    quiet_(60);
    const JVal *r = json_get(status(), "restore");
    snprintf(e, sizeof e, "%s", json_get(r, "ok")->num ? "" : json_get(r, "error") && json_get(r, "error")->type == J_STR && json_str(r, "error")[0] ? json_str(r, "error") : "failed");
    return e;
}
static const char *names_of(const char *job, const char *dest) {
    static char *j;
    char e[256] = "", id[BK_ID_LEN];
    last_id_of(job, dest, id);
    BkAt at = at_of(job, dest);
    for (int i = 0; i < 1000; i++) {
        free(j);
        if ((j = backup_ls_json_at(&at, id, "", e, sizeof e))) return j;
        if (e[0]) { static char k[260]; snprintf(k, sizeof k, "%s", e); return k; }
        turn(10);
    }
    return "never";
}

/* whatever is asked of one that is only for restoring, nothing is written: `dir` is its folder of the disk */
static void only_restores(const char *what, const char *job, const char *id, const char *dir, const char *was) {
    char e[256] = "", bid[BK_ID_LEN];
    BkAt at = at_of(job, id);
    CHECK(json_get(dest_st(id), "restoreOnly")->num, "%s: it is told", what);
    CHECK(backup_run_now_at(&at, e, sizeof e) && !strcmp(e, "backup.restoreOnly"), "%s: a backup there is refused: %s", what, e);
    sleep(1);
    CHECK(backup_run_now_at(&(BkAt){ .all = 1 }, e, sizeof e) && !strcmp(e, "backup.restoreOnly"), "%s: and with them all: %s", what, e);
    quiet_(20);
    SAME(was, dir, "%s: nothing was written there by Back up now", what);
    /* its clock: also when the settings say that it is every hour, and it is late */
    pthread_mutex_lock(&mu);
    Dest *d = dest_of(NULL, id);
    int had = d->cf->interval;
    d->cf->interval = 3600;
    d->last_ok = d->last_try = d->stopped = 0;
    d->asked = ++ask_no;
    wake();
    pthread_mutex_unlock(&mu);
    for (int i = 0; i < 150; i++) turn(20);
    quiet_(20);
    pthread_mutex_lock(&mu);
    d->cf->interval = had;
    d->asked = 0;
    pthread_mutex_unlock(&mu);
    SAME(was, dir, "%s: nor by its clock", what);
    last_id_of(job, id, bid);
    CHECK(backup_delete_at(&at, bid, e, sizeof e) && !strcmp(e, "backup.restoreOnly"), "%s: deleting one is refused: %s", what, e);
    pthread_mutex_lock(&mu);                /* and one that was asked for before */
    snprintf(d->del, sizeof d->del, "%s", bid);
    wake();
    pthread_mutex_unlock(&mu);
    quiet_(20);
    SAME(was, dir, "%s: nor is one deleted", what);
    /* the settings can't take it back, nor put a schedule in it */
    char *c = strdup(conf()), *a = strstr(c, "\"jobs\":["), v[8000], *f;
    snprintf(v, sizeof v, "%.*s", (int)(strrchr(c, ']') - a - 6), a + 7);
    while ((f = strstr(v, ",\"restoreOnly\":true"))) memmove(f, f + 19, strlen(f + 19) + 1);
    const char *no = set_jobs(v);
    CHECK(!no[0] && strstr(conf(), "\"restoreOnly\":true"), "%s: it stays, whatever the settings say: %s", what, no);
    for (f = v; (f = strstr(f, "\"manual\"")); f += 7) memcpy(f, "\"daily\" ", 8);
    CHECK(!strcmp(no = set_jobs(v), "backup.restoreOnly"), "%s: it has no schedule: %s", what, no);
    free(c);
    quiet_(10);
    SAME(was, dir, "%s: the same after all that", what);
}

static void new_computer(void) {
    char e[256] = "", a[320], b[320], dir[3][700], *was[3];
    snprintf(a, sizeof a, "%s/a", D);
    snprintf(b, sizeof b, "%s/b", D);
    char *r = load("rec"), *sid = load("set");
    snprintf(rec, sizeof rec, "%s", r);
    computer("two", 1);
    /* the disk is looked at, and what it has isn't changed by it */
    const char *paths[] = { a, b };
    CHECK(!backup_keys_look(paths, 2, e, sizeof e), "a look: %s", e);
    quiet_(20);
    char v2[200], plain[200], old[200];
    snprintf(v2, sizeof v2, "%s", found_folder(a, 1, 1));
    snprintf(plain, sizeof plain, "%s", found_folder(a, 0, 0));
    snprintf(old, sizeof old, "%s", found_folder(b, 0, 1));
    CHECK(v2[0] && plain[0] && old[0], "the three are found: '%s' '%s' '%s'", v2, plain, old);
    snprintf(dir[0], sizeof dir[0], "%s/" BK_DIRNAME "/%s", a, plain);
    snprintf(dir[1], sizeof dir[1], "%s/" BK_DIRNAME "/%s", b, old);
    snprintf(dir[2], sizeof dir[2], "%s/" BK_DIRNAME "/%s", a, v2);
    for (int i = 0; i < 3; i++) was[i] = print_of(dir[i]);
    CHECK(backup_keys_ask(&(BackupKeysAsk){ .what = "open", .path = a, .folder = "otra-ana.v2", .proof = "recovery", .proof_recovery = rec }, e, sizeof e) < 0, "only what a look found is opened");

    /* each way, and no other */
    plugged = 1;
    ASK("wrong", .what = "open", .path = a, .folder = v2, .proof = "both", .proof_pin = PIN);
    ASK("other-way", .what = "open", .path = a, .folder = v2, .proof = "password", .proof_password = PW);
    ASK("other-way", .what = "open", .path = a, .folder = v2, .proof = "key", .proof_pin = PIN);
    ASK("wrong", .what = "open", .path = a, .folder = v2, .proof = "both", .proof_password = "not that one", .proof_pin = PIN);
    ASK("pin", .what = "open", .path = a, .folder = v2, .proof = "both", .proof_password = PW, .proof_pin = "0000-no");
    plugged = 2;
    ASK("other-key", .what = "open", .path = a, .folder = v2, .proof = "both", .proof_password = PW, .proof_pin = PIN);
    ASK("wrong", .what = "open", .path = a, .folder = v2, .proof = "recovery", .proof_recovery = "AAAAA-AAAAA-AAAAA-AAAAA-AAAAA-AAAAA-AAAAA-AAAAA");
    plugged = 0;
    ASK("done", .what = "open", .path = a, .folder = v2, .proof = "recovery", .proof_recovery = rec);
    SAME(was[2], dir[2], "opening it writes nothing");

    const char *no = rescue_job("Lost", a, v2, 1, sid, ",\"restoreOnly\":true", "daily");
    CHECK(!strcmp(no, "backup.restoreOnly"), "with a schedule it isn't: %s", no);
    CHECK(!*(no = rescue_job("Lost", a, v2, 1, sid, ",\"restoreOnly\":true", "manual")), "with keys: %s", no);
    char lost[40];
    snprintf(lost, sizeof lost, "%s", taken("Lost", 0));
    CHECK(lost[0] && !strcmp(dest_folder, v2) && count_of(lost) == 3, "it is there: %s %s, %d", why_not, dest_folder, count_of(lost));
    CHECK(strstr(names_of("Lost", lost), "carta.txt") != NULL, "what they have is seen: %.200s", names_of("Lost", lost));
    CHECK(!*(no = restore_all("Lost", lost)), "everything is restored: %s", no);
    CHECK(same_home("one", "two"), "and it is what the lost computer had");
    SAME(was[2], dir[2], "nor listing and restoring");
    /* shut and opened with both */
    backup_away();
    turn(50);
    CHECK(!strcmp(names_of("Lost", lost), "backup.openFirst"), "shut again: %s", names_of("Lost", lost));
    plugged = 1;
    ASK("done", .what = "open", .set = sid, .job = job_id("Lost"), .dest = lost, .proof = "both", .proof_password = PW, .proof_pin = PIN);
    CHECK(strstr(names_of("Lost", lost), "carta.txt") != NULL, "with the password and the key: %.200s", names_of("Lost", lost));
    only_restores("with keys", "Lost", lost, dir[2], was[2]);

    CHECK(!*(no = rescue_job("Plain", a, plain, 0, NULL, ",\"restoreOnly\":true", "manual")), "without keys: %s", no);
    char pl[40];
    snprintf(pl, sizeof pl, "%s", taken("Plain", 0));
    CHECK(pl[0] && !strcmp(dest_folder, plain) && count_of(pl) == 1, "it is there: %s, %d", why_not, count_of(pl));
    CHECK(strstr(names_of("Plain", pl), "carta.txt") && !*(no = restore_all("Plain", pl)), "seen and restored: %s", no);
    only_restores("plain", "Plain", pl, dir[0], was[0]);

    CHECK(!*(no = rescue_job("Old", b, old, 1, NULL, ",\"restoreOnly\":true", "manual")), "with the password of before: %s", no);
    char ol[40];
    snprintf(ol, sizeof ol, "%s", taken("Old", 0));
    BkAt at = at_of("Old", ol);
    CHECK(ol[0] && backup_unlock_at(&at, OLDPW "x", 1, e, sizeof e) && !strcmp(e, "backup.restoreOnly"), "nothing is set up there: %s", e);
    CHECK(!backup_unlock_at(&at, OLDPW, 0, e, sizeof e), "opened: %s", e);
    for (int i = 0; i < 1000 && json_get(dest_st(ol), "locked")->num; i++) turn(10);
    quiet_(30);
    CHECK(strstr(names_of("Old", ol), "carta.txt") && !*(no = restore_all("Old", ol)), "seen and restored: %s", no);
    sleep(2);
    quiet_(60);
    only_restores("the password of before", "Old", ol, dir[1], was[1]);

    /* to go on on those disks: beside them, in a folder of its own, also with the same name of computer */
    char v[8000], *c = conf(), *q = strstr(c, "\"jobs\":["), *z = strrchr(c, ']');
    snprintf(v, sizeof v, "[%.*s,{\"name\":\"New\",\"icon\":\"home\",\"sources\":[\"\"],\"exclude\":[],\"dests\":[{\"path\":\"%s\",\"folder\":\"%s\",\"include\":null,\"interval\":\"manual\",\"at\":null,\"encrypt\":false}]}]", (int)(z - q - 8), q + 8, a, plain);
    CHECK(!strcmp(no = set_jobs(v), "backup.restoreOnly"), "among those, no: %s", no);
    for (int i = 0; i < 3; i++) SAME(was[i], dir[i], "folder %d at the end", i);
    for (int i = 0; i < 3; i++) { char k[8]; snprintf(k, sizeof k, "was%d", i); save(k, was[i]); snprintf(k, sizeof k, "dir%d", i); save(k, dir[i]); }
    save("lost", lost);
}

/* ---- 3: the new computer goes on, and the lost one is found again ---- */
static void goes_on(void) {
    char e[256] = "", a[320], v[8000];
    snprintf(a, sizeof a, "%s/a", D);
    char *sid = load("set"), *lost = load("lost"), *r = load("rec"), *was[3], *dir[3];
    snprintf(rec, sizeof rec, "%s", r);
    for (int i = 0; i < 3; i++) { char k[8]; snprintf(k, sizeof k, "was%d", i); was[i] = load(k); snprintf(k, sizeof k, "dir%d", i); dir[i] = load(k); }
    computer("two", 0);
    CHECK(strstr(conf(), "\"restoreOnly\":true") && json_get(dest_st(lost), "restoreOnly")->num, "it is remembered");
    plugged = 1;
    ASK("password-needed", .what = "join", .job = job_id("Lost"), .dest = lost, .proof = "recovery", .proof_recovery = rec);
    ASK("done", .what = "join", .job = job_id("Lost"), .dest = lost, .proof = "both", .proof_password = PW, .proof_pin = PIN);
    quiet_(20);
    SAME(was[2], dir[2], "joining writes nothing among the old ones");
    BkAt at = at_of("Lost", lost);
    CHECK(backup_run_now_at(&at, e, sizeof e) && !strcmp(e, "backup.restoreOnly"), "and they stay to be restored only: %s", e);
    /* new ones on the same disk: beside. One encrypted, and one plain */
    char *c = conf(), *q = strstr(c, "\"jobs\":["), *z = strrchr(c, ']');
    snprintf(v, sizeof v, "[%.*s,{\"name\":\"New\",\"icon\":\"code\",\"sources\":[\"Fotos\"],\"exclude\":[],\"dests\":[{\"path\":\"%s\",\"include\":null,\"interval\":\"manual\",\"at\":null,\"encrypt\":true,\"keys\":\"%s\"},"
             "{\"path\":\"%s\",\"include\":null,\"interval\":\"manual\",\"at\":null,\"encrypt\":false}]}]", (int)(z - q - 8), q + 8, a, sid, a);
    const char *no = set_jobs(v);
    CHECK(!no[0], "the new ones: %s", no);
    char k[40], p[40];
    snprintf(k, sizeof k, "%s", taken("New", 0));
    CHECK(k[0], "taken: %s", why_not);
    snprintf(p, sizeof p, "%s", taken("New", 1));
    CHECK(p[0], "taken: %s", why_not);
    backup_away();
    plugged = 0;
    CHECK(!*(no = run_at("New", k)), "a new one: %s", no);
    CHECK(!*(no = run_at("New", p)), "and a plain one: %s", no);
    CHECK(count_of(k) == 1 && count_of(p) == 1, "they begin again: %d, %d", count_of(k), count_of(p));
    for (int i = 0; i < 3; i++) SAME(was[i], dir[i], "folder %d with new ones beside it", i);
    ASK("done", .what = "open", .set = sid, .job = job_id("New"), .dest = k, .proof = "recovery", .proof_recovery = rec);
    CHECK(strstr(names_of("New", k), "Fotos") != NULL, "and the same recovery key opens them: %.200s", names_of("New", k));

    /* Lock while everything is being restored: it stops, and no file is there with something else in it */
    char *n = sh("cd '%s' && rm -r Fotos carta.txt cambia.txt nuevo.txt && echo gone", H);
    CHECK(!strcmp(n, "gone"), "the files of the new home went");
    free(n);
    char id[BK_ID_LEN];
    last_id_of("Lost", lost, id);
    at = at_of("Lost", lost);
    const char *all[] = { "" };
    CHECK(!backup_restore_list_at(&at, id, all, 1, 0, " (r)", NULL, e, sizeof e), "a restore: %s", e);
    int in = 0;
    for (int i = 0; i < 20000 && !in; i++) { pthread_mutex_lock(&mu); in = working && work == W_RESTORE; pthread_mutex_unlock(&mu); if (!in) usleep(100); }
    usleep(3000);
    backup_away();
    quiet_(30);
    CHECK(in, "it had begun");
    n = sh("cd '%s' && find Fotos carta.txt cambia.txt nuevo.txt -type f 2>/dev/null | while read -r f; do cmp \"$f\" \"%s/one/$f\" 2>&1; done", H, T);
    CHECK(!n[0], "what came back is whole: %s", n);
    free(n);
    CHECK(!strcmp(names_of("Lost", lost), "backup.openFirst"), "and they are shut");
    ASK("done", .what = "open", .set = sid, .job = job_id("Lost"), .dest = lost, .proof = "recovery", .proof_recovery = rec);
    CHECK(!*(no = restore_all("Lost", lost)) && same_home("one", "two"), "asked for again, everything is there: %s", no);
    for (int i = 0; i < 3; i++) SAME(was[i], dir[i], "folder %d at the very end", i);

    /* the disk goes away and comes back */
    n = sh("mv '%s/a' '%s/a-away' && echo gone", D, D);
    free(n);
    char e2[256] = "";
    at = at_of("New", k);
    backup_run_now_at(&at, e2, sizeof e2);
    quiet_(10);
    CHECK(!strcmp(json_str(dest_st(k), "state"), "nodest"), "it isn't there: %s %s", json_str(dest_st(k), "state"), e2);
    n = sh("mv '%s/a-away' '%s/a' && echo back", D, D);
    free(n);
    CHECK(!*(no = run_at("New", k)) && count_of(k) >= 2, "it is back: %s, %d", no, count_of(k));
}

/* the first computer after all that: its own backups go on, and it was the same folder all the time */
static void first_again(void) {
    computer("one", 0);
    const char *no;
    char enc[40];
    snprintf(enc, sizeof enc, "%s", taken("Personal", 0));
    int n = count_of(enc);
    CHECK(n >= 3 && !*(no = run_at("Personal", enc)), "it goes on: %d", n);
    char *sid = load("set");
    plugged = 1;
    ASK("done", .what = "open", .set = sid, .job = job_id("Personal"), .dest = enc, .proof = "both", .proof_password = PW, .proof_pin = PIN);
    CHECK(strstr(names_of("Personal", enc), "carta.txt") != NULL, "and it opens");
    /* deleting one: the others are still whole */
    char id[BK_ID_LEN], e[256] = "";
    last_id_of("Personal", enc, id);
    BkAt at = at_of("Personal", enc);
    n = count_of(enc);
    CHECK(!backup_delete_at(&at, id, e, sizeof e), "one is deleted: %s", e);
    quiet_(30);
    CHECK(count_of(enc) == n - 1, "it is gone: %d", count_of(enc));
    CHECK(!*(no = restore_all("Personal", enc)), "and the one before is restored: %s", no);
}

int main(int argc, char **argv) {
    static void (*const parts[])(void) = { first_computer, new_computer, goes_on, first_again };
    enum { N = sizeof parts / sizeof *parts };
    if (argc == 3) {
        snprintf(T, sizeof T, "%s", argv[2]);
        snprintf(D, sizeof D, "%s/disk", T);
        signal(SIGPIPE, SIG_IGN);
        alarm(600);
        pthread_t t;
        sem_init(&want_key, 0, 0);
        sem_init(&have_key, 0, 0);
        if (pthread_create(&t, NULL, plugger, NULL)) return 2;
        parts[argv[1][0] - '1']();
        printf("  part %s: %d checks, %d failed\n", argv[1], total, fails);
        fflush(stdout);
        _exit(fails != 0);
    }
    const char *b = getenv("TMPDIR");
    char t[180], real[PATH_MAX], c[600];
    snprintf(t, sizeof t, "%s/lordos-bkkeys-XXXXXX", b ? b : "/tmp");
    if (!mkdtemp(t) || !realpath(t, real)) return 2;
    snprintf(c, sizeof c, "%s/disk", real);
    mkdir(c, 0700);
    int bad = 0;
    for (int i = 1; i <= N && !bad; i++) { snprintf(c, sizeof c, "'%s' %d '%s'", argv[0], i, real); fflush(stdout); bad = system(c); }
    if (!getenv("KEEP")) { snprintf(c, sizeof c, "chmod -R u+w '%s'; find '%s' -delete", real, real); if (system(c)) { } }
    puts(bad ? "backup-keys-test: failed" : "backup-keys-test: right");
    return bad != 0;
}
