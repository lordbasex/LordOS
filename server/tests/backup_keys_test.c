/* backup_keys_test.c — encrypted backups that open with a password, a security key, both or a recovery key, from Backups' settings to the files that come back
 * (docs/BACKUP-KEYS.md): the real backup.c, bkopen.c and store.c with the real lord-vault and the software security key. Each computer is a process with a home
 * of its own; what they share is the disk.
 *
 *   1  a computer makes the set, changes a disk that had plain backups to encrypted ones, and goes on without the key or a password
 *   2  that computer is lost: a new LordOS with the same name, and only the disk. Each way opens the backups and no other does; everything comes back; and what
 *      was on the disk is the same, byte for byte, whatever is asked of it (without keys, with the password of before, and with keys)
 *   3  the new one goes on: its backups go beside, never among those; both of them write in one folder when a person says so; Lock in the middle of a restore
 *   4  the first one, after all that
 *   5  lordos-backup, the real command on a terminal: which job and destination, and opening them (docs/BACKUP-JOBS.md J9) */
#include "../src/backup/backup.c"
#pragma GCC diagnostic ignored "-Wformat-truncation"
#include "../src/vault/fidodev.h"
#include "../src/vault/vclient.h"
#include "../src/backup/bkcli.h"
#include "../src/backup/bkclisrv.h"
extern int bc_open_ms;                     /* bkclisrv.c, with BKO_TEST */
#include <poll.h>
#include <pty.h>
#include <semaphore.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>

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
static char not_files[400];              /* a folder that Files doesn't open */
int __wrap_fsops_allowed(const char *p) { return !(not_files[0] && !strncmp(p, not_files, strlen(not_files))) && (!strncmp(p, T, strlen(T)) || __real_fsops_allowed(p)); }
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
static int deaf;                            /* the desktop can't tell the person */
static int tellings;                        /* how many times it did */
static void on_event(const char *j) {
    static unsigned was;
    const char *p = strstr(j, "\"fromTerminal\":");
    unsigned n = p ? (unsigned)strtoul(p + 15, NULL, 10) : 0;
    if (deaf) return;
    if (n > was) tellings++;
    was = n;
    backup_keys_told(n);
}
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
    double t0 = now_();
    quiet_(60);
    if (count_of(dest) <= was) snprintf(err, sizeof err, "none was made in %.1f s (%d, %d): %s", now_() - t0, was, count_of(dest), dest_st(dest) ? json_str(json_get(dest_st(dest), "last"), "error") : "-");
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

static const char *user_ = "ana";
static void computer(const char *name, int fresh) {
    char p[400];
    snprintf(H, sizeof H, "%s/%s", T, name);
    mkdir(H, 0700);
    setenv("HOME", H, 1);
    setenv("XDG_RUNTIME_DIR", H, 1);        /* never the session's own bus */
    unsetenv("XDG_DATA_HOME");
    unsetenv("DBUS_SESSION_BUS_ADDRESS");
    if (fresh) { snprintf(p, sizeof p, "%s/.config", H); mkdir(p, 0700); snprintf(p, sizeof p, "%s/.config/lordos", H); mkdir(p, 0700); }
    CHECK(!backup_start(H, user_), "Backups started");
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
static const char *restore_one(const char *job, const char *dest, const char *id) {
    static char e[256];
    BkAt at = at_of(job, dest);
    const char *all[] = { "" };
    e[0] = 0;
    if (backup_restore_list_at(&at, id, all, 1, 0, " (r)", NULL, e, sizeof e)) return e;
    quiet_(60);
    const JVal *r = json_get(status(), "restore");
    snprintf(e, sizeof e, "%s", json_get(r, "ok")->num ? "" : json_get(r, "error") && json_get(r, "error")->type == J_STR && json_str(r, "error")[0] ? json_str(r, "error") : "failed");
    return e;
}
static const char *restore_all(const char *job, const char *dest) { char id[BK_ID_LEN]; last_id_of(job, dest, id); return restore_one(job, dest, id); }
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
    /* only where Files lets the person in: the same backups outside of that, behind a link in the home folder, and where LordOS keeps its own */
    {
        const char *const h = getenv("HOME");
        fsops_init(h, "test-user");                     /* what LordOS keeps there is out, as when lord-server starts */
        char out_[400], link_[400], own[400];
        snprintf(out_, sizeof out_, "%s/not-the-persons", T);
        snprintf(not_files, sizeof not_files, "%s", out_);
        snprintf(link_, sizeof link_, "%s/disk", h);
        snprintf(own, sizeof own, "%s/.local/share/lordos/backup/x", h);
        free(sh("mkdir -p '%s' '%s' && cp -a '%s/" BK_DIRNAME "' '%s/' && cp -a '%s/" BK_DIRNAME "' '%s/' && ln -s '%s' '%s'", out_, own, a, out_, a, own, out_, link_));
        const char *no[] = { out_, link_, own, "/etc", "relative", a };
        CHECK(!backup_keys_look(no, 6, e, sizeof e) || e[0], "looked");
        quiet_(20);
        CHECK(!found_folder(out_, 1, 1)[0] && !found_folder(link_, 1, 1)[0] && !found_folder(own, 1, 1)[0] && !found_folder(out_, 0, 0)[0] && !found_folder(own, 0, 0)[0], "nothing is told of a folder that Files can't open");
        const char *yes[] = { out_, link_, own, a };
        CHECK(!backup_keys_look(yes, 4, e, sizeof e), "looked: %s", e);
        quiet_(20);
        CHECK(!found_folder(out_, 1, 1)[0] && !found_folder(link_, 1, 1)[0] && !found_folder(own, 1, 1)[0] && !strcmp(found_folder(a, 1, 1), v2), "and the disk beside them is: '%s' '%s' '%s' '%s', '%s'", strdup(found_folder(out_, 1, 1)), strdup(found_folder(link_, 1, 1)), strdup(found_folder(own, 1, 1)), strdup(found_folder(a, 1, 1)), v2);
        free(sh("find '%s' '%s' '%s' -delete", link_, own, out_));
        CHECK(!backup_keys_look(paths, 2, e, sizeof e), "the look of before: %s", e);
        quiet_(20);
    }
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
    CHECK(!strcmp(no = rescue_job("Lost", a, "", 1, sid, "", "manual"), "backup.openFirst"), "to make backups, being open isn't enough: %s", no);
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

/* ---- 5: the terminal ---- */
/* (who may ask is wl/kbinhibit.c's and wl/dndgate.c's: tests/backup_cli_e2e.py) */
static int from_ssh;                        /* the peer is another session's: here, whoever runs in the first process's control group */
int kbi_peer_proc(int s, int pid) { char p[40]; (void)s; snprintf(p, sizeof p, "/proc/%d", from_ssh ? 1 : pid); return open(p, O_PATH | O_DIRECTORY | O_CLOEXEC); }
int dndg_proc_sandboxed(int fd) { (void)fd; return 0; }
static int who_types;
static int who(void) { return who_types; }
static void serve(int ms) {
    struct pollfd p[1 + BKCLISRV_FDS] = { { backup_fd(), POLLIN, 0 } };
    int n = bkclisrv_pollfds(p + 1, BKCLISRV_FDS);
    if (poll(p, (nfds_t)n + 1, ms) > 0 && p[0].revents) backup_dispatch(on_event);
    bkclisrv_dispatch(p + 1, n);
}
/* one line straight to the channel, and its answer */
static char *raw(const char *line) {
    static char b[65536];
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    snprintf(a.sun_path, sizeof a.sun_path, "%s/" BKCLI_SOCK, getenv("XDG_RUNTIME_DIR"));
    int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    size_t n = 0;
    if (!connect(s, (struct sockaddr *)&a, sizeof a) && send(s, line, strlen(line), MSG_NOSIGNAL) > 0)
        for (int i = 0; i < 3000 && n < sizeof b - 1; i++) {
            ssize_t r = recv(s, b + n, sizeof b - 1 - n, MSG_DONTWAIT);
            if (r == 0) break;
            if (r > 0) n += (size_t)r; else serve(5);
        }
    close(s);
    b[n] = 0;
    return b;
}
/* the real command on a terminal of its own; what is typed: a prompt and its answer, one after the other. tty 0: without one, what is typed goes to its standard
 * input. stop_s: it is killed after that long. Its exit, and what it said in `said_` */
static char said_[65536];
static int term(int tty, double stop_s, const char *const *typed, const char *args) {
    int in = -1, out = -1, pi[2], po[2];
    char c[2000];
    snprintf(c, sizeof c, "exec ./build/lordos-backup %s", args);
    if (!tty && (pipe2(pi, O_CLOEXEC) || pipe2(po, O_CLOEXEC))) return -1;
    pid_t p = tty ? forkpty(&in, NULL, NULL, NULL) : fork();
    if (!p) {
        if (!tty) { setsid(); dup2(pi[0], 0); dup2(po[1], 1); dup2(po[1], 2); }
        setenv("LC_ALL", "C.UTF-8", 1);
        execl("/bin/sh", "sh", "-c", c, (char *)NULL);
        _exit(127);
    }
    if (tty) out = in; else { in = pi[1]; out = po[0]; close(pi[0]); close(po[1]); }
    size_t n = 0, from = 0;
    int st = 0, over = 0;
    double t0 = now_();
    for (;;) {
        serve(5);
        struct pollfd q = { out, POLLIN, 0 };
        ssize_t r = poll(&q, 1, 0) > 0 && n < sizeof said_ - 1 ? read(out, said_ + n, sizeof said_ - 1 - n) : 0;
        if (r > 0) n += (size_t)r;
        said_[n] = 0;
        if (typed && typed[0] && (!tty || strstr(said_ + from, typed[0]))) {
            if (tty) usleep(100000);                                                /* (the echo goes before the prompt comes) */
            from = n;
            if (write(in, typed[1], strlen(typed[1])) < 0 || write(in, "\n", 1) < 0) perror("typing");
            typed += 2;
        }
        if (over && r <= 0) break;
        if (!over && waitpid(p, &st, WNOHANG) == p) over = 1;
        if (!over && (stop_s ? now_() - t0 > stop_s : now_() - t0 > 90)) { kill(p, SIGKILL); if (!stop_s) CHECK(0, "it never ended: %s", args); }
    }
    if (!tty) close(in);
    close(out);
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
#define CLI(want, typed, text, ...) do { char a_[1500]; snprintf(a_, sizeof a_, __VA_ARGS__); int r_ = term(1, 0, typed, a_); \
        CHECK(r_ == (want) && strstr(said_, text), "lordos-backup %s: %d, not %d: %s", a_, r_, want, said_); } while (0)
#define TYPE(...) (const char *const[]){ __VA_ARGS__, NULL }

static void terminal(void) {
    char p[700], enc[40], *r = load("rec");
    computer("one", 0);
    CHECK(!bkclisrv_start(), "the channel");
    snprintf(enc, sizeof enc, "%s", taken("Personal", 0));
    int n = count_of(enc);
    CHECK(n >= 1, "there are some");
    CLI(0, NULL, "/a\r\n", "jobs");
    CHECK(strstr(said_, "Personal") && strstr(said_, "/b\r\n") && !strstr(said_, load("set")), "the jobs: %s", said_);
    CHECK(!term(0, 0, NULL, "jobs --json") && strstr(said_, "\"keys\":true") && strstr(said_, "\"restoreOnly\":false"), "for a program: %s", said_);
    CLI(0, NULL, "lordos-backup unlock", "status");
    /* which one */
    CLI(1, NULL, "more than one", "list --dest a");
    CLI(1, NULL, "No place called", "list --dest c");
    CLI(1, NULL, "No job called", "now --job Trabajo");
    CLI(2, NULL, "--job", "interval daily --job Personal");
    CLI(2, NULL, "--dest", "exclude add Fotos --dest b");
    CLI(2, NULL, "--job", "now --all --job Personal");
    CLI(2, NULL, "NAME", "now --job");
    CLI(0, NULL, "Backups: ", "list --job Personal --dest %s", enc);
    /* made with nothing typed and no key, one and all; the one with a password of before says what it is */
    sleep(1);
    CLI(0, NULL, "is done", "now --wait --job Pers --dest %s", enc);
    CHECK(count_of(enc) == n + 1, "one more: %d", count_of(enc));
    sleep(1);
    CLI(4, NULL, "is done", "now --all --wait");
    CHECK(count_of(enc) == n + 2 && strstr(said_, "/b: "), "all: %d, %s", count_of(enc), said_);
    /* shut */
    CLI(4, NULL, "lordos-backup unlock", "ls latest --dest %s", enc);
    CLI(4, NULL, "lordos-backup unlock", "restore latest carta.txt --dest %s", enc);
    /* opened only from a terminal, only by the person here, and only with what opens it */
    CHECK(term(0, 0, TYPE("", PW), "unlock --recovery") == 2 && strstr(said_, "terminal"), "a pipe: %s", said_);
    CHECK(term(0, 0, TYPE("", PW), "unlock --passphrase-stdin") == 2 && strstr(said_, "terminal"), "nor with that word: %s", said_);
    CLI(2, NULL, "terminal", "unlock --create");
    CLI(2, NULL, "unknown", "unlock --job Personal --create");
    CLI(2, NULL, "unknown", "unlock '" PW "'");
    /* the key's touch is never asked for from here, whoever asks and however */
    plugged = 1;
    CLI(1, NULL, "security key", "unlock");
    char ask_[200];
    const char *const with[] = { "both\t" PIN "\t" PW, "both\t" PW, "key\t", "key\t" PIN "\t" };
    for (size_t i = 0; i < sizeof with / sizeof *with; i++) { snprintf(ask_, sizeof ask_, "in\t%s\t%s\topen\t%s\n", job_id("Personal"), enc, with[i]); CHECK(raw(ask_)[0] == '2', "%s", with[i]); }
    /* from now on, also a password */
    ASK("recovery", .what = "change", .change = "mode", .mode = "password", .set = load("set"), .password = PW, .proof = "both", .proof_password = PW, .proof_pin = PIN);
    CHECK(!backup_keys_noted(op_no) && !strcmp(wait_op(), "done"), "its new recovery key is noted");
    r = strdup(rec);
    plugged = 0;
    backup_away();
    quiet_(20);
    from_ssh = 1;
    CLI(1, TYPE("Password: ", PW), "only at this computer", "unlock");
    CLI(0, NULL, "/a\r\n", "jobs");         /* the rest of the command goes on there as before */
    from_ssh = 0;
    who_types = 1;
    CLI(1, TYPE("Password: ", PW), "remote desktop", "unlock");
    who_types = 2;
    CLI(1, TYPE("Password: ", PW), "lordos-backup: ", "unlock");
    who_types = 0;
    CLI(1, TYPE("Password: ", "not that one"), "Check it", "unlock");
    CLI(1, TYPE("Recovery key: ", "XK4RT-9MWQ2-H7CPD-3VNYB-T8FJA-6ZRGE-W2QKM-5DHXU"), "lordos-backup: ", "unlock --recovery");
    CHECK(term(1, 0, NULL, "ls latest") == 4, "still shut: %s", said_);
    int told = (int)json_num(status(), "fromTerminal", -1);
    /* a viewer or an agent comes, or the screen locks, while it is being opened: it isn't opened, whoever is there afterwards */
    for (int i = 0; i < 3; i++) {
        snprintf(ask_, sizeof ask_, "in\t%s\t%s\topen\tpassword\t" PW "\n", job_id("Personal"), enc);
        char *a_ = raw(ask_);
        for (int k = 0; k < 400 && strstr(a_, "backup.busy"); k++) { serve(20); a_ = raw(ask_); }      /* (the one that was stopped is still being counted) */
        int no_ = 0;
        CHECK(a_[0] == '0' && sscanf(a_, "0 {\"id\":%d}", &no_) == 1, "it is asked: %s", a_);
        if (i < 2) who_types = i + 1; else backup_away();
        for (int k = 0; k < 40; k++) serve(5);
        who_types = 0;
        snprintf(ask_, sizeof ask_, "open-state\t%d\n", no_);
        a_ = raw(ask_);
        for (int k = 0; k < 400 && strstr(a_, "work"); k++) { serve(20); a_ = raw(ask_); }
        CHECK(strstr(a_, "error") && strstr(a_, i == 0 ? "afar" : i == 1 ? "agent" : "\"st\""), "%d: stopped: %s", i, a_);
        CHECK(term(1, 0, NULL, "ls latest") == 4, "%d: and shut: %s", i, said_);
    }
    CHECK(json_num(status(), "fromTerminal", -1) == told, "nobody is told that they were opened");
    CLI(0, TYPE("Password: ", PW), "Open.", "unlock");
    CHECK(!strstr(said_, PW), "what was typed isn't seen: %s", said_);
    CHECK(json_num(status(), "fromTerminal", -1) == told + 1, "the person is told once");
    CLI(0, NULL, "already", "unlock");
    CLI(0, NULL, "open now", "status");
    CLI(0, NULL, "carta.txt", "ls latest");
    CLI(0, NULL, "otra.bin", "ls latest Fotos --job Personal --dest %s", enc);
    snprintf(p, sizeof p, "%s/carta.txt", H);
    CHECK(!unlink(p), "a file is lost");
    CLI(0, NULL, "Restored. Files: 1", "restore latest carta.txt --wait --dest %s", enc);
    char *t = sh("cat '%s'", p);
    CHECK(!strcmp(t, SECRET) && !strstr(said_, "Links"), "it is back: %s, %s", t, said_);
    free(t);
    CLI(0, NULL, "", "lock --job Personal");
    CHECK(term(1, 0, NULL, "ls latest") == 4, "shut again: %s", said_);
    plugged = 0;
    CLI(0, TYPE("Recovery key: ", r), "Open.", "unlock --recovery");
    CHECK(!strstr(said_, r), "nor the recovery key: %s", said_);
    CLI(0, NULL, "carta.txt", "ls latest");
    CLI(0, NULL, "", "lock");
    CHECK(term(1, 0, NULL, "ls latest") == 4, "the word of before shuts them too: %s", said_);

    char *j;
    /* a question of the app's: neither its recovery key nor its end is the channel's */
    char line[80], *a;
    plugged = 1;
    ASK("recovery", .what = "change", .change = "recovery", .set = load("set"), .proof = "password", .proof_password = PW);
    plugged = 0;
    snprintf(line, sizeof line, "open-state\t%d\n", op_no);
    a = raw(line);
    CHECK(a[0] == '1' && rec[0] && !strstr(a, rec) && !strstr(a, "recovery"), "it isn't told: %s", a);
    snprintf(line, sizeof line, "open-cancel\t%d\n", op_no);
    raw(line);
    j = backup_keys_op();
    CHECK(j && strstr(j, "\"st\":\"recovery\""), "nor stopped: %.60s", j);
    free(j);
    backup_keys_cancel(op_no);
    CHECK(!strstr(raw("status\n"), rec) && !strstr(raw("jobs\n"), rec), "and it is in no answer");
    CHECK(raw("in\t00000000\t3f0a91c2\topen\tpassword\tp\n")[0] == '1' && raw("in\t9b1d22f7\t\tnow\n")[0] == '1', "one that isn't there");
}

/* ---- 6: every order in which an opening from the terminal and what stops it can come ---- */
static sem_t at_pt, on_pt;
static int hold_pt;
void bko_point(int n) { if (__atomic_load_n(&hold_pt, __ATOMIC_SEQ_CST) == n) { __atomic_store_n(&hold_pt, 0, __ATOMIC_SEQ_CST); sem_post(&at_pt); sem_wait(&on_pt); } }
int bko_idle(void);
/* no question of before is left: the next one that comes to the point is the one that is asked here */
static void idle(void) { for (int k = 0; k < 1000 && !bko_idle(); k++) serve(10); CHECK(bko_idle(), "nothing of before goes on"); usleep(30000); }
static int is_open_now(const char *sid) { return bko_is_open(sid); }
static void orders(void) {
    computer("one", 0);
    CHECK(!bkclisrv_start(), "the channel");
    char *sid = load("set"), enc[40], ask_[200], state[40], stop[40];
    snprintf(enc, sizeof enc, "%s", taken("Personal", 0));
    snprintf(ask_, sizeof ask_, "in\t%s\t%s\topen\tpassword\t" PW "\n", job_id("Personal"), enc);
    enum { NOTHING, CANCEL, SILENCE, SECOND, STATE, STATE_AGENT, VIEWER, LOCK, CANCEL_STATE, NWHAT };
    static const char *const names[] = { "nothing", "open-cancel", "its command is gone", "a second open", "open-state", "open-state, and an agent comes", "a viewer comes", "the lock", "open-cancel and open-state" };
    for (int what = 0; what < NWHAT; what++) for (int pt = 1; pt <= 6; pt++) {              /* 6: when it has ended and nobody looked yet */
        backup_away();
        for (int k = 0; k < 10; k++) serve(2);
        CHECK(!is_open_now(sid), "shut");
        int before = (int)json_num(status(), "fromTerminal", -1), said = tellings, id = 0, times = 1;
        idle();
        __atomic_store_n(&hold_pt, pt == 6 ? 5 : pt, __ATOMIC_SEQ_CST);
        char *a = raw(ask_);
        for (int k = 0; k < 400 && strstr(a, "backup.busy"); k++) { serve(20); a = raw(ask_); }
        CHECK(sscanf(a, "0 {\"id\":%d}", &id) == 1, "%s at %d: asked: %s", names[what], pt, a);
        snprintf(state, sizeof state, "open-state\t%d\n", id);
        snprintf(stop, sizeof stop, "open-cancel\t%d\n", id);
        sem_wait(&at_pt);
        if (pt == 6) sem_post(&on_pt), usleep(20000);
        char last[200] = "";
        switch (what) {
        case CANCEL: raw(stop); break;
        case CANCEL_STATE: raw(stop); raw(state); break;
        case SILENCE: bc_open_ms = 1500; usleep((useconds_t)(bc_open_ms + 100) * 1000); break;
        case SECOND: a = raw(ask_); CHECK(a[0] == '1' || pt >= 4, "one at a time: %s", a); if (a[0] == '0') { times = 2; sscanf(a, "0 {\"id\":%d}", &id); snprintf(state, sizeof state, "open-state\t%d\n", id); } break;
        case STATE: raw(state); break;
        case STATE_AGENT: who_types = 2; raw(state); break;
        case VIEWER: who_types = 1; for (int k = 0; k < 5; k++) serve(2); break;
        case LOCK: backup_away(); break;
        }
        if (pt != 6) sem_post(&on_pt);
        for (int k = 0; k < 600; k++) { snprintf(last, sizeof last, "%s", raw(state)); if (!strstr(last, "work")) break; serve(10); }
        who_types = 0;
        bc_open_ms = 30000;
        for (int k = 0; k < 40; k++) serve(3);
        int open = is_open_now(sid), n = (int)json_num(status(), "fromTerminal", -1) - before, did = strstr(last, "\"done\"") != NULL, refused = what == CANCEL || what == CANCEL_STATE || what == SILENCE || what == STATE_AGENT || what == VIEWER || what == LOCK;
        CHECK(n == (open ? times : 0) && tellings - said == n, "%s at %d: open %d, told %d, said %d", names[what], pt, open, n, tellings - said);
        /* (at 4 and later the turn of the loop that answers the first word may have opened them: then they are open, and told) */
        CHECK(did == open, "%s at %d: the command hears %s, open %d", names[what], pt, last, open);
        if (refused && pt <= 3) CHECK(!open, "%s at %d: it is shut", names[what], pt);
        if (!refused) CHECK(open, "%s at %d: it is open: %s", names[what], pt, last);
    }
    /* it ends between the turn of the loop that takes a word in and the one that reads it (with BC_LATE the word is answered before anybody looked at the end) */
    for (int what = 0; what < 4; what++) {
        static const char *const said_as[] = { "open-state", "open-cancel", "a second open", "open-state, and an agent is there" };
        backup_away();
        for (int k = 0; k < 10; k++) serve(2);
        int before = (int)json_num(status(), "fromTerminal", -1), said = tellings, id = 0;
        idle();
        __atomic_store_n(&hold_pt, 3, __ATOMIC_SEQ_CST);
        char *a = raw(ask_), last[200] = "";
        for (int k = 0; k < 400 && strstr(a, "backup.busy"); k++) { serve(20); a = raw(ask_); }
        CHECK(sscanf(a, "0 {\"id\":%d}", &id) == 1, "%s, between: asked: %s", said_as[what], a);
        snprintf(state, sizeof state, "open-state\t%d\n", id);
        snprintf(stop, sizeof stop, "open-cancel\t%d\n", id);
        sem_wait(&at_pt);
        struct sockaddr_un to = { .sun_family = AF_UNIX };
        snprintf(to.sun_path, sizeof to.sun_path, "%s/" BKCLI_SOCK, getenv("XDG_RUNTIME_DIR"));
        int c = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        CHECK(!connect(c, (struct sockaddr *)&to, sizeof to), "connected");
        serve(5);                                                   /* taken in */
        const char *line = what == 1 ? stop : what == 2 ? ask_ : state;
        CHECK(send(c, line, strlen(line), MSG_NOSIGNAL) > 0, "sent");
        sem_post(&on_pt);
        for (int k = 0; k < 400; k++) { char *j = backup_keys_op(); int at = j && strstr(j, "\"confirm\""); free(j); if (at) break; usleep(2000); }
        if (what == 3) who_types = 2;
        serve(5);
        for (int k = 0; k < 20; k++) serve(2);
        close(c);
        for (int k = 0; k < 600; k++) { snprintf(last, sizeof last, "%s", raw(state)); if (!strstr(last, "work")) break; serve(10); }
        who_types = 0;
        for (int k = 0, going = 1; going && k < 600; k++) {         /* a second one too, to its end: the next case holds the first that comes to its point */
            char *j = backup_keys_op();
            going = j && (strstr(j, "\"work\"") || strstr(j, "\"confirm\""));
            free(j);
            serve(10);
        }
        for (int k = 0; k < 40; k++) serve(3);
        int open = is_open_now(sid), n = (int)json_num(status(), "fromTerminal", -1) - before;
        /* a second one, asked after the first had ended, opens them once more and is told too */
        CHECK((what == 2 ? open && (n == 1 || n == 2) : n == open) && tellings - said == n && (strstr(last, "\"done\"") != NULL) == open, "%s, between: open %d, told %d, said %d, the command hears %s", said_as[what], open, n, tellings - said, last);
        CHECK(what == 1 || what == 3 || open, "%s, between: open", said_as[what]);
        CHECK(what != 3 || !open, "%s, between: shut", said_as[what]);
    }
    /* nobody can be told: they close by themselves, also while something is looked at */
    deaf = 1;
    bko_told_s = 6;
    backup_away();
    double t0 = now_s();
    char *a = raw(ask_);
    int id = 0;
    CHECK(sscanf(a, "0 {\"id\":%d}", &id) == 1, "asked: %s", a);
    snprintf(state, sizeof state, "open-state\t%d\n", id);
    for (int k = 0; k < 600 && strstr(raw(state), "work"); k++) serve(10);
    CHECK(is_open_now(sid), "open");
    BkoUse *u = bko_use(sid, "job", "state", 1);
    for (int k = 0; k < 600 && is_open_now(sid); k++) { usleep(100000); serve(1); }
    CHECK(now_s() - t0 >= bko_told_s, "for a moment: %.1f s", now_s() - t0);
    CHECK(!is_open_now(sid) && u && *u->stop, "and then shut: %.1f s", now_s() - t0);
    bko_done(u);
    deaf = 0;
    /* told: as long as always */
    a = raw(ask_);
    CHECK(sscanf(a, "0 {\"id\":%d}", &id) == 1, "asked: %s", a);
    snprintf(state, sizeof state, "open-state\t%d\n", id);
    for (int k = 0; k < 600 && strstr(raw(state), "work"); k++) serve(10);
    for (int k = 0; k < (int)(bko_told_s * 10) + 20; k++) { usleep(100000); serve(1); }
    CHECK(is_open_now(sid), "open, and stays");
    bko_told_s = 15;
    backup_away();
}

/* backup-keys-test leave HOME DISK USER: that home's backups go to that disk and open with a password, and there is one (tests/backup_notice_e2e.py, which goes on with the real lord-server) */
static int leave(const char *home, const char *disk, const char *user) {
    char *jobs;
    const char *no;
    snprintf(T, sizeof T, "%.*s", (int)(strrchr(home, '/') - home), home);
    snprintf(D, sizeof D, "%s", disk);
    user_ = user;
    computer(strrchr(home, '/') + 1, 1);
    put("carta.txt", SECRET, 0);
    ASK("recovery", .what = "make", .mode = "password", .password = PW);
    CHECK(!backup_keys_noted(op_no) && !strcmp(wait_op(), "done"), "the set is made");
    if (asprintf(&jobs, "[{\"name\":\"Personal\",\"icon\":\"home\",\"sources\":[\"\"],\"exclude\":[],\"dests\":[{\"path\":\"%s\",\"include\":null,\"interval\":\"manual\",\"at\":null,\"encrypt\":true,\"keys\":\"%s\"}]}]", D, setid) < 0) return 2;
    CHECK(!*(no = set_jobs(jobs)), "the job: %s", no);
    char id[40];
    snprintf(id, sizeof id, "%s", taken("Personal", 0));
    CHECK(id[0] && !*(no = run_at("Personal", id)), "a backup: %s", id[0] ? no : why_not);
    printf("%d checks, %d failed\n", total, fails);
    fflush(stdout);
    _exit(fails != 0);
}

/* ---- 7 to 10: what the window is told when something is wrong, on the disk or in this computer's own copy ---- */
static char enc_[40], at_disk[600], mine_at[600];
static void places_of(void) {
    char *sid = load("set");
    snprintf(mine_at, sizeof mine_at, "%s/one/.local/share/lordos/backup/%s", T, sid);
    free(sid);
}
static void begin_(void) {
    places_of();
    computer("one", 0);
    snprintf(enc_, sizeof enc_, "%s", taken("Personal", 0));
    CHECK(enc_[0], "its destination: %s", why_not);
    char p[600];
    snprintf(p, sizeof p, "%s/say-at-disk", T);
    if (!access(p, F_OK)) { char *f = load("at-disk"); snprintf(at_disk, sizeof at_disk, "%s", f); free(f); }
}
/* the folder that has this computer's last backup, just made (the settings only name it when it isn't the usual one) */
static void find_folder(void) {
    char *f = sh("find '%s' -name '*.use' -printf '%%T@ %%h\\n' | sort -n | tail -1 | sed 's/^[^ ]* //; s,/backups$,,' | tr -d '\\n'", D);
    CHECK(strstr(f, ".v2"), "its folder: '%s'", f);
    save("at-disk", f);
    snprintf(at_disk, sizeof at_disk, "%s", f);
    free(f);
}
static void look_again(void) {
    free(sh("touch '%s/backups'", at_disk));
    pthread_mutex_lock(&mu);
    for (int i = 0; i < ndests; i++) look(dests[i]);
    pthread_mutex_unlock(&mu);
    for (int i = 0; i < 6; i++) turn(50);
    quiet_(20);
}
static int num_(const char *k) { return (int)json_num(dest_st(enc_), k, -1); }
static int is_(const char *k) { return json_bool(dest_st(enc_), k, -1); }
static const char *why_(void) { const JVal *w = json_get(dest_st(enc_), "why"); return w && w->type == J_STR ? w->str : ""; }
static const char *bad_(void) { const JVal *a = json_get(dest_st(enc_), "damaged"); return a && a->type == J_ARR && a->kid ? json_str(a->kid, "id") : ""; }
static const char *bad_left(void) { const JVal *a = json_get(dest_st(enc_), "damaged"); return a && a->kid && json_str(a->kid, "left") ? json_str(a->kid, "left") : ""; }

static void folder_wrong(void) {
    char id[BK_ID_LEN], e[256] = "";
    const char *no;
    begin_();
    CHECK(!*(no = run_at("Personal", enc_)) && !*(no = run_at("Personal", enc_)), "two more: %s", no);
    find_folder();
    look_again();
    CHECK(!bad_()[0] && !num_("newer") && !num_("others") && !is_("older") && !is_("replaced"), "nothing is wrong");
    int n = count_of(enc_);
    char *mid = sh("ls '%s/backups' | grep '[.]use$' | tail -2 | head -1 | sed 's/[.]use$//' | tr -d '\\n'", at_disk);
    snprintf(id, sizeof id, "%s", mid);
    CHECK(bk_id_valid(id), "one of its backups: '%s'", id);
    /* made by a newer LordOS */
    free(sh("cp '%s/backups/%s.use' '%s/kept'; sed -i '1s/ 2$/ 3/' '%s/backups/%s.use'", at_disk, id, T, at_disk, id));
    look_again();
    CHECK(num_("newer") == 1 && !bad_()[0] && !num_("others") && count_of(enc_) == n - 1, "a newer LordOS made it: newer %d, damaged '%s', others %d, count %d of %d", num_("newer"), bad_(), num_("others"), count_of(enc_), n);
    CHECK(!*(no = run_at("Personal", enc_)), "and backups go on: %s", no);
    /* nobody deletes it by its name either, as `lordos-backup delete` could ask (it is this same call) */
    BkAt at = at_of("Personal", enc_);
    CHECK(backup_delete_at(&at, id, e, sizeof e) && strstr(e, "deleteNotKnown"), "a newer LordOS made it: it isn't deleted: %s", e);
    char gone[BK_ID_LEN] = "2019-01-02-030405";
    e[0] = 0;
    CHECK(backup_delete_at(&at, gone, e, sizeof e), "nor one that isn't there: %s", e);
    pthread_mutex_lock(&mu);                    /* and if the list didn't know it yet, the disk is asked before anything goes */
    snprintf(((Dest *)dest_of(NULL, enc_))->del, BK_ID_LEN, "%s", id);
    wake();
    pthread_mutex_unlock(&mu);
    quiet_(30);
    char *still = sh("ls '%s/backups' | grep -c '%s'", at_disk, id);
    CHECK(!strcmp(still, "2"), "its two files are there: %s", still);
    free(still);
    /* it can't be read now: nobody says whose it is nor that it is lost, and it is told that no room is freed */
    free(sh("cp '%s/kept' '%s/backups/%s.use'; chmod 0 '%s/backups/%s.use'", T, at_disk, id, at_disk, id));
    look_again();
    CHECK(num_("unread") == 1 && !num_("others") && !num_("newer") && !bad_()[0] && count_of(enc_) == n, "it can't be read now: unread %d, others %d, damaged '%s', count %d of %d", num_("unread"), num_("others"), bad_(), count_of(enc_), n);
    e[0] = 0;
    CHECK(backup_delete_at(&at, id, e, sizeof e) && strstr(e, "deleteNotKnown"), "and it isn't deleted: %s", e);
    free(sh("chmod 600 '%s/backups/%s.use'", at_disk, id));
    pthread_mutex_lock(&mu);
    for (int i = 0; i < ndests; i++) look(dests[i]);
    pthread_mutex_unlock(&mu);
    for (int i = 0; i < 6; i++) turn(50);
    quiet_(20);
    CHECK(!num_("unread") && count_of(enc_) == n + 1, "read again, by itself: unread %d, count %d of %d", num_("unread"), count_of(enc_), n + 1);
    /* its end is cut, and its head and its list are right: what is left of it is only known by opening it. Shut, it isn't deleted; open, it is */
    free(sh("truncate -s -40 '%s/backups/%s.use'; cp -a '%s/backups' '%s/cut'", at_disk, id, at_disk, T));
    char note[PATH_MAX + 8];                    /* (it is seen when room is freed) */
    pthread_mutex_lock(&mu);
    snprintf(note, sizeof note, "%s/sweep", dest_of(NULL, enc_)->kstate);
    pthread_mutex_unlock(&mu);
    fclose(fopen(note, "w"));
    CHECK(!*(no = run_at("Personal", enc_)), "backups go on: %s", no);
    backup_away();
    look_again();
    quiet_(20);
    e[0] = 0;
    CHECK(!strcmp(bad_(), id) && !strcmp(bad_left(), "unknown"), "shut: damaged '%s', '%s'", bad_(), bad_left());
    CHECK(backup_delete_at(&at, id, e, sizeof e) && strstr(e, "openFirst"), "shut, it isn't deleted: %s", e);
    pthread_mutex_lock(&mu);                    /* nor when it is asked of the disk */
    snprintf(((Dest *)dest_of(NULL, enc_))->del, BK_ID_LEN, "%s", id);
    wake();
    pthread_mutex_unlock(&mu);
    quiet_(30);
    still = sh("ls '%s/backups' | grep -c '%s'", at_disk, id);
    CHECK(!strcmp(still, "2"), "shut, it is there: %s", still);
    free(still);
    ASK("done", .what = "open", .set = setid, .job = job_id("Personal"), .dest = enc_, .proof = "password", .proof_password = PW);
    look_again();
    CHECK(!strcmp(bad_(), id) && !strcmp(bad_left(), "some"), "open, it is looked at again by itself: damaged '%s', '%s'", bad_(), bad_left());
    double until0 = -1, until1 = -2;            /* and that doesn't keep them open longer */
    const JVal *ks = json_get(status(), "keySets");
    if (ks && ks->kid) until0 = json_num(ks->kid, "open", -1);
    sleep(2);
    look_again();
    ks = json_get(status(), "keySets");
    if (ks && ks->kid) until1 = json_num(ks->kid, "open", -2);
    CHECK(until0 > 0 && until1 > 0 && until1 <= until0 - 1, "a look doesn't count as a use: %.0f, %.0f", until0, until1);
    backup_lock();
    CHECK(!strcmp(bad_left(), "unknown"), "locked, it isn't said any more, at once: '%s'", bad_left());
    e[0] = 0;
    CHECK(backup_delete_at(&at, id, e, sizeof e) && strstr(e, "openFirst"), "nor deleted: %s", e);
    quiet_(20);
    ASK("done", .what = "open", .set = setid, .job = job_id("Personal"), .dest = enc_, .proof = "password", .proof_password = PW);
    look_again();
    CHECK(!backup_delete_at(&at, id, e, sizeof e), "open, it can be deleted: %s", e);
    quiet_(30);
    still = sh("ls '%s/backups' | grep -c '%s'", at_disk, id);
    CHECK(!strcmp(still, "0"), "and it goes: %s", still);
    free(still);
    free(sh("cp -a '%s'/cut/%s.* '%s/backups/'", T, id, at_disk));
    backup_away();
    /* damaged */
    free(sh("cp '%s/kept' '%s/backups/%s.use'; truncate -s 20 '%s/backups/%s.use'", T, at_disk, id, at_disk, id));
    look_again();
    CHECK(!num_("newer") && !strcmp(bad_(), id) && !num_("others"), "damaged: newer %d, damaged '%s' of '%s', others %d", num_("newer"), bad_(), id, num_("others"));
    CHECK(!strcmp(bad_left(), "none"), "nothing of it can be read, and it is said: %s", bad_left());
    CHECK(!backup_delete_at(&at, id, e, sizeof e), "it can be deleted: %s", e);
    quiet_(30);
    look_again();
    CHECK(!bad_()[0], "and it isn't told any more: %s", bad_());
    char *left = sh("ls '%s/backups' | grep -c '%s'", at_disk, id);
    CHECK(!strcmp(left, "0"), "it is gone: %s", left);
    free(left); free(mid);
    /* one that this computer hasn't joined, found out when its turn came: nothing is written, and the next session knows why */
    pthread_mutex_lock(&mu);
    Dest *d = (Dest *)dest_of(NULL, enc_);
    int ours = d->ours;
    d->ours = 0;
    do_snapshot(d, 0);
    d->ours = ours;
    pthread_mutex_unlock(&mu);
    bgsave_flush(NULL);
    char *kept = sh("grep '%s' '%s'", enc_, state_path);
    CHECK(strstr(kept, "\"error\":\"backup.notJoined\""), "remembered: %s", kept);
    free(kept);
    CHECK(!*(no = run_at("Personal", enc_)), "and it goes on: %s", no);
    free(sh("cp -a '%s' '%s/mine-kept'", mine_at, T));
}
/* this computer lost its copy of the set */
static void copy_lost(void) {
    const char *no;
    places_of();
    free(sh("find '%s' -delete", mine_at));
    begin_();
    CHECK(!strcmp(why_(), "backup.keysLost") && json_get(dest_st(enc_), "later")->type == J_OBJ && !is_("replaced"), "it is told, and with what they open: %s", why_());
    CHECK(!strcmp(no = run_at("Personal", enc_), "") ? 0 : strstr(no, "keysLost") != NULL, "nothing is copied until then: %s", no);
    ASK("done", .what = "join", .job = job_id("Personal"), .dest = enc_, .proof = "password", .proof_password = PW);
    look_again();
    CHECK(!why_()[0], "it is right again: %s", why_());
    char *known = sh("cat '%s/known.json'", mine_at);
    CHECK(strstr(known, "\"partial\":true") != NULL, "what it had before isn't known: %.200s", known);
    free(known);
    int n = count_of(enc_);
    CHECK(n > 2 && !*(no = run_at("Personal", enc_)), "and it goes on, with the ones there were (%d): %s", n, no);
    ASK("done", .what = "open", .set = setid, .job = job_id("Personal"), .dest = enc_, .proof = "password", .proof_password = PW);
    CHECK(!*(no = restore_all("Personal", enc_)), "which come back: %s", no);
    /* for the next one: the password is changed, and the disk gets the file of before again */
    char *f = sh("cd '%s' && ls keys-*.json | tr -d '\\n'", at_disk);
    free(sh("cp '%s/%s' '%s/old-keys'", at_disk, f, T));
    save("old-keys-name", f);
    free(f);
    ASK("done", .what = "change", .change = "password", .set = setid, .proof = "password", .proof_password = PW, .password = "another password 9");
    look_again();
}
/* its key file is damaged, and the only one on the disk is one that it had replaced */
static void copy_replaced(void) {
    places_of();
    char *name = load("old-keys-name"), *fol = load("at-disk");
    free(sh("cd '%s' && for f in keys-*.json; do truncate -s 50 $f; done; find '%s' -maxdepth 1 -name 'keys-*' -delete; cp '%s/old-keys' '%s/%s'", mine_at, fol, T, fol, name));
    begin_();
    CHECK(!strcmp(why_(), "backup.keysLost") && is_("replaced") == 1, "it is told before anything is asked: %s, %d", why_(), is_("replaced"));
    ASK("replaced", .what = "join", .job = job_id("Personal"), .dest = enc_, .proof = "password", .proof_password = PW);
    CHECK(!strcmp(why_(), "backup.keysLost"), "nothing changed");
    ASK("done", .what = "join", .job = job_id("Personal"), .dest = enc_, .proof = "password", .proof_password = PW, .replaced = 1);
    look_again();
    CHECK(!why_()[0], "with a yes: %s", why_());
    free(name); free(fol);
}
/* it is there and can't be read now */
static void copy_unread(void) {
    const char *no;
    places_of();
    static const char all_[] = "cd '%s' && find . -type f | LC_ALL=C sort | xargs -d '\\n' sha256sum";
    char *before = sh(all_, mine_at);
    free(sh("chmod 0 '%s'/sign", mine_at));
    begin_();
    CHECK(!strcmp(why_(), "backup.keysUnread"), "it is told: %s", why_());
    no = run_at("Personal", enc_);
    CHECK(strstr(no, "keysUnread") != NULL, "nothing is copied: %s", no);
    ASK("unread", .what = "join", .job = job_id("Personal"), .dest = enc_, .proof = "password", .proof_password = PW);
    free(sh("chmod 600 '%s'/sign", mine_at));
    char *after = sh(all_, mine_at);
    CHECK(!strcmp(before, after), "nothing was written: %s, %s", before, after);
    look_again();
    CHECK(!why_()[0] && !*(no = run_at("Personal", enc_)), "and it goes on by itself: %s, %s", why_(), no);
    free(before); free(after);
}

int main(int argc, char **argv) {
    static void (*const parts[])(void) = { first_computer, new_computer, goes_on, first_again, terminal, orders, folder_wrong, copy_lost, copy_replaced, copy_unread };
    enum { N = sizeof parts / sizeof *parts };
    if (argc == 5 && !strcmp(argv[1], "leave")) return leave(argv[2], argv[3], argv[4]);
    if (argc == 3) {
        snprintf(T, sizeof T, "%s", argv[2]);
        snprintf(D, sizeof D, "%s/disk", T);
        signal(SIGPIPE, SIG_IGN);
        alarm(600);
        pthread_t t;
        sem_init(&want_key, 0, 0);
        sem_init(&at_pt, 0, 0);
        sem_init(&on_pt, 0, 0);
        sem_init(&have_key, 0, 0);
        if (pthread_create(&t, NULL, plugger, NULL)) return 2;
        bkclisrv_set_who(who);
        parts[atoi(argv[1]) - 1]();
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
