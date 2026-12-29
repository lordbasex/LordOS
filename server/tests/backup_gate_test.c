/* backup_gate_test.c — a destination that becomes one that only restores, or is taken out of the settings, in the middle of what this computer was
 * writing there (src/backup/bkgate.h): from that moment its folder is the same, byte for byte. And the settings changed, destinations removed, copies,
 * looks, thinning, deletions and restores all at once, for ThreadSanitizer and AddressSanitizer.
 *
 *   backup-gate-test            every kind of backup and of work, at some of the points where something is about to change
 *   backup-gate-test all        at every one of them (minutes)
 *   backup-gate-test open       the same with nothing asked: it has to fail (it is how the test is known to look)
 *   backup-gate-test race S [SEED]   everything at once for S seconds */
#define main keys_main
#include "backup_keys_test.c"
#undef main
#include <stdatomic.h>

enum { K_PLAIN, K_PASS, K_KEYS, KINDS };
enum { W_COPY_, W_DEL, W_CHECKED, W_SETUP, W_SETPUT, WORKS };
enum { TO_ONLY, TO_GONE, CHANGES };
static const char *const kinds[] = { "plain", "a passphrase", "a key set" }, *const works[] = { "copying", "deleting", "checking", "setting encryption up", "writing the key set" }, *const changes[] = { "only restores", "is removed" };

/* ---- the settings changed from wherever this is called: nothing shared with the window's own calls ---- */
static char one_id[40], one_job[40];
static char *dest_json(const char *id, const char *path, const char *folder, int kind, int only_, const char *interval) {
    char *j, fid[80] = "", fol[300] = "";
    if (id && id[0]) snprintf(fid, sizeof fid, "\"id\":\"%s\",", id);
    if (folder && folder[0]) snprintf(fol, sizeof fol, "\"folder\":\"%s\",", folder);
    if (asprintf(&j, "{%s%s\"path\":\"%s\",\"include\":null,\"interval\":\"%s\",\"at\":null,\"encrypt\":%s%s%s%s%s}", fid, fol, path, interval, kind != K_PLAIN ? "true" : "false",
                 kind == K_KEYS ? ",\"keys\":\"" : "", kind == K_KEYS ? setid : "", kind == K_KEYS ? "\"" : "", only_ ? ",\"restoreOnly\":true" : "") < 0) exit(2);
    return j;
}
static const char *job_of_dests(const char *job, const char *dests, char *err, size_t n) {
    char *j, *c = backup_settings_json(), fid[80] = "";
    JDoc d;
    err[0] = 0;
    if (!c || json_parse(c, strlen(c), &d, NULL, 0)) { free(c); return "no settings"; }
    if (job[0]) snprintf(fid, sizeof fid, "\"id\":\"%s\",", job);
    if (asprintf(&j, "{\"version\":1,\"rev\":%.0f,\"off\":false,\"pauseOnBattery\":false,\"jobs\":[{%s\"name\":\"One\",\"icon\":\"home\",\"sources\":[\"docs\"],\"exclude\":[],\"dests\":[%s]}]}",
                 json_num(d.root, "rev", 0), fid, dests) < 0) exit(2);
    json_free(&d);
    free(c);
    if (!backup_settings_set(j, err, n)) err[0] = 0; else if (!err[0]) snprintf(err, n, "refused");
    free(j);
    return err;
}

/* ---- the point where it happens ---- */
static atomic_int points;
static int at_point, to, kind_now, open_;
static char dir_now[600], path_now[600], what_now[40], change_err[256];
static char *was_then;
static Dest *held_;                      /* the one of the work that is changed: whoever works on it is waited for, also when it isn't one of the destinations any more */
static int skipped_;
static int always(void *ud) { (void)ud; return 1; }
static void on_point(const char *what) {
    if (!bk_gate.may) return;
    if (open_) bk_gate.may = always;            /* (nothing is asked: how it was before) */
    if (atomic_fetch_add(&points, 1) + 1 != at_point) return;
    BkGate mine_ = bk_gate;
    pthread_mutex_lock(&mu);
    (held_ = dests[0])->refs++;
    pthread_mutex_unlock(&mu);
    bk_gate = (BkGate){ 0 };                    /* the change is the window's, not this thread's */
    char *d = dest_json(one_id, path_now, strrchr(dir_now, '/') + 1, kind_now, 1, "manual");
    job_of_dests(one_job, to == TO_ONLY ? d : "", change_err, sizeof change_err);
    free(d);
    /* another folder's is taken after its disk is asked: from there on */
    for (int busy = 1; busy;) { usleep(500); pthread_mutex_lock(&mu); busy = 0; for (const Pend *q = pends; q; q = q->next) busy |= q->st <= P_CHECKING; pthread_mutex_unlock(&mu); }
    snprintf(what_now, sizeof what_now, "%s", what);
    was_then = print_of(dir_now);
    bk_gate = mine_;
}
void (*bk_gate_step)(const char *what) = on_point;

static Dest *the_dest(void) { return dests[0]; }
#define LAP(s) do { if (getenv("LAPS")) printf("%7.3f %s\n", now_() - lap_, s); lap_ = now_(); } while (0)
static double lap_;
static void look_now(void) { char e[200]; backup_look_at(&(BkAt){ .job = one_job, .dest = one_id }, e, sizeof e); }
/* old backups, three of a day in each of two weeks ago long ago: what is thinned */
static void old_ones(int n) {
    Dest *d = the_dest();
    char at[BK_AT], e[256] = "";
    BkoUse *u = keyed(d) ? bko_use(d->keys, d->folder, d->kstate, 0) : NULL;
    int fd = bk_open(d->machine, 1, at);
    if (u) { mkdir(d->kstate, 0700); CHECK(bko_put(d->keys, fd, NULL) >= 0, "the key set: %s", strerror(errno)); }
    if (fd >= 0) close(fd);
    time_t now = time(NULL) - time(NULL) % 86400;
    for (int i = 0; i < n; i++) {
        BkRun *r = calloc(1, sizeof *r);
        const char *docs[] = { "docs" };
        r->home = home; r->machine = d->machine; r->incl = docs; r->nincl = 1; r->thin_later = 1;
        r->key = d->have_key ? d->sec->key : NULL;
        r->sealed = u ? &u->k : NULL;
        put("docs/cada vez.txt", i & 1 ? "uno" : "dos!", 0);
        int s = bk_snapshot(r, now - (i < n / 2 ? 60 : 45) * 86400L + 3600L * (i + 1));
        CHECK(!s, "an old one: %s %s", r->error, e);
        free(r);
    }
    bko_done(u);
}
/* nobody is doing anything: no thread looks, checks or writes */
static void still(double secs) {
    int n = 0;
    for (double e = now_() + secs; n < 3 && now_() < e;) {
        turn(3);
        pthread_mutex_lock(&mu);
        int busy = working != NULL || rjob.pending || nlooks || chk_of || (held_ && held_->gone && held_->refs > 1);
        for (int i = 0; i < ndests; i++) { const Dest *d = dests[i]; busy |= d->asked || d->del[0] || d->run_look || d->open.want || d->open.going || checking(d); }
        pthread_mutex_unlock(&mu);
        n = busy ? 0 : n + 1;
    }
    CHECK(n == 3, "it never ends");
}
static void wait_free(void) { for (int i = 0; i < 1000 && the_dest()->disk.known < 2; i++) turn(5); still(60); }

/* one of them: at point `at` of the work (0: never), the change. How many points there were */
static int one(int kind, int work_, int change, int at) {
    static int nth;
    char err[256] = "", job[40], *j, tag[200], p[700];
    snprintf(tag, sizeof tag, "%s, %s, point %d, it %s%s", kinds[kind], works[work_], at, changes[change], nth & 1 ? "" : ", a folder by its name");
    snprintf(path_now, sizeof path_now, "%s/g%d", D, nth++);
    mkdir(path_now, 0755);
    bk_gate_step = NULL;
    /* (a folder by its name, not its job's own: the settings are changed under the same Dest. Without it, there is another one from then on) */
    int named_ = nth & 1;
    const char *folder_ = kind == K_KEYS ? "casa-ana.v2" : "casa-ana";
    if (work_ == W_SETUP) named_ = 0;
    if (named_) {                               /* with one backup in it: there is something to go on with */
        uint8_t key[BKC_KEY];
        snprintf(p, sizeof p, "%s/" BK_DIRNAME, path_now); mkdir(p, 0755);
        snprintf(p, sizeof p, "%s/" BK_DIRNAME "/%s", path_now, folder_); mkdir(p, 0700);
        int fd = open(p, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (kind == K_KEYS) CHECK(bko_put(setid, fd, NULL) >= 0, "%s: the key set", tag);
        else if (kind == K_PASS) CHECK(!bkc_setup(p, OLDPW, key), "%s: a passphrase", tag);
        close(fd);
        if (kind != K_KEYS) { strcat(p, "/2001-02-03-040506"); mkdir(p, 0700); strcat(p, "/docs"); mkdir(p, 0700); }
    }
    job_of_dests("", j = dest_json(NULL, path_now, named_ ? folder_ : NULL, kind, 0, "manual"), err, sizeof err);
    free(j);
    CHECK(!err[0], "%s: the settings: %s", tag, err);
    snprintf(one_id, sizeof one_id, "%s", taken("One", 0));
    snprintf(job, sizeof job, "%s", job_id("One"));
    snprintf(one_job, sizeof one_job, "%s", job);
    CHECK(one_id[0] && ndests == 1, "%s: it is taken: %s, %s", tag, why_not, one_id[0] ? "" : conf());
    if (!one_id[0]) return 0;
    snprintf(dir_now, sizeof dir_now, "%s", the_dest()->machine);
    LAP("taken");
    BkAt a = { .job = job, .dest = one_id };
    if (kind == K_PASS && work_ != W_SETUP) { CHECK(!backup_unlock_at(&a, OLDPW, !named_, err, sizeof err), "%s: %s", tag, err); still(60); CHECK(the_dest()->have_key, "%s: encrypted", tag); }
    if (work_ != W_SETUP && work_ != W_SETPUT) old_ones(work_ == W_CHECKED ? 1 : 6);
    LAP("old");
    if (work_ == W_CHECKED) { backup_lock_at(&a, err, sizeof err); still(10); }
    look_now();
    wait_free();
    LAP("look");
    int n = the_dest()->disk.n;
    put("docs/cada vez.txt", "tres..", 0);
    if (work_ == W_SETPUT) { snprintf(p, sizeof p, "%s/" BK_DIRNAME, path_now); mkdir(p, 0755); mkdir(dir_now, 0700); free(sh("rm -f '%s'/keys-*", dir_now)); }
    points = 0;
    at_point = at;
    to = change;
    kind_now = kind;
    was_then = NULL;
    change_err[0] = 0;
    bk_gate_step = on_point;
    char id[BK_ID_LEN];
    err[0] = 0;
    switch (work_) {
    case W_COPY_: backup_run_now_at(&a, err, sizeof err); break;
    case W_DEL: snprintf(id, sizeof id, "%s", the_dest()->disk.ids[1]); backup_delete_at(&a, id, err, sizeof err); break;
    case W_CHECKED: backup_unlock_at(&a, OLDPW, 0, err, sizeof err); break;
    case W_SETUP: backup_unlock_at(&a, OLDPW, 1, err, sizeof err); break;
    case W_SETPUT: look_now(); break;
    }
    LAP("ask");
    CHECK(!err[0], "%s: it is asked for: %s", tag, err);
    still(60);
    LAP("work");
    bk_gate_step = NULL;
    int all = points;
    if (!at) {
        CHECK(ndests == 1, "%s: it is still there", tag);
        Dest *d = the_dest();
        char *s;
        if (work_ == W_COPY_) CHECK(d->disk.n == 3 + (named_ && kind != K_KEYS) && !d->failed, "%s: the new one and one of each week: %d, %s", tag, d->disk.n, d->last_error);
        if (work_ == W_DEL) CHECK(d->disk.n == n - 1, "%s: one less: %d", tag, d->disk.n);
        if (work_ == W_CHECKED) { snprintf(p, sizeof p, "%s/checked.json", dir_now); CHECK(!access(p, F_OK), "%s: it is written down", tag); }
        if (work_ == W_SETUP) { snprintf(p, sizeof p, "%s/encryption.json", dir_now); CHECK(!access(p, F_OK) && d->have_key, "%s: it is set up", tag); }
        if (work_ == W_SETPUT) { s = sh("ls '%s' | grep -c '^keys-'", dir_now); CHECK(!strcmp(s, "1"), "%s: it is there: %s", tag, s); free(s); }
    } else if (!was_then && at > 4) skipped_++;         /* (one that goes on with other backups has a point or two less) */
    else {
        CHECK(was_then && !change_err[0], "%s: it happened: %s", tag, change_err);
        if (was_then) SAME(was_then, dir_now, "%s (about to %s): its folder is as it was then", tag, what_now);
        CHECK(ndests == (to == TO_ONLY), "%s: %d left", tag, ndests);
        if (to == TO_ONLY && ndests) {
            Dest *d = the_dest();
            CHECK((strcmp(d->id, one_id) == 0) == named_, "%s: %s", tag, named_ ? "the same one" : "another one");
            snprintf(one_id, sizeof one_id, "%s", d->id);
            CHECK(only(d) && !d->failed && (d->state == S_IDLE || d->state == S_LOCKED), "%s: nothing failed: %d %s", tag, d->state, d->last_error);
            /* and nothing asked for later writes there */
            char *was = print_of(dir_now);
            CHECK(backup_run_now_at(&a, err, sizeof err) && !strcmp(err, "backup.restoreOnly"), "%s: another: %s", tag, err);
            look_now();
            wait_free();
            SAME(was, dir_now, "%s: nor when it is looked at", tag);
            free(was);
        }
    }
    LAP("after");
    free(was_then);
    was_then = NULL;
    pthread_mutex_lock(&mu);
    let_go(held_);
    held_ = NULL;
    pthread_mutex_unlock(&mu);
    job_of_dests(job, "", err, sizeof err);
    still(10);
    free(sh("chmod -R u+w '%s'; find '%s' -delete", path_now, path_now));
    return all;
}
static void middle(int every) {
    for (int k = 0; k < KINDS; k++) for (int w = 0; w < WORKS; w++) {
        if ((w == W_CHECKED || w == W_SETUP) && k != K_PASS) continue;
        if (w == W_SETPUT && k != K_KEYS) continue;
        int n = one(k, w, 0, 0), done = 0;
        CHECK(n > 2, "%s, %s: only %d points", kinds[k], works[w], n);
        /* (what only restores has backups already: there is no encryption to set up) */
        for (int c = w == W_SETUP ? TO_GONE : 0; c < CHANGES; c++)
            for (int i = 1; i <= n; i += every ? 1 : i < 3 || i >= n - 2 ? 1 : n / 7 + 1 < n - 2 - i ? n / 7 + 1 : n - 2 - i ? n - 2 - i : 1) { one(k, w, c, i); done++; }
        printf("  %s, %s: %d points, changed at %d\n", kinds[k], works[w], n, done);
        fflush(stdout);
    }
}

/* ---- all at once ---- */
#ifdef __SANITIZE_THREAD__
/* mktime takes a lock of the C library's own, which isn't seen from here */
const char *__tsan_default_suppressions(void);
const char *__tsan_default_suppressions(void) { return "race:bk_id_time\n"; }
#endif
static unsigned seed_;
static unsigned rnd(unsigned n) { seed_ = seed_ * 1103515245u + 12345u; return (seed_ >> 16) % n; }
static void race(double secs) {
    enum { R = 4 };
    char job[40] = "", err[256], path[R][600];
    unsigned long did[12] = { 0 }, took = 0;
    for (int i = 0; i < R; i++) { snprintf(path[i], sizeof path[i], "%s/r%d", D, i); mkdir(path[i], 0755); }
    bk_gate_step = NULL;
    for (double e = now_() + secs; now_() < e;) {
        turn((int)rnd(3) * 4);
        unsigned op = rnd(12);
        char ids[R][40] = { "" }, fol[R][300], pa[R][600];
        int nd = 0, kind[R], onl[R];
        /* what there is now, from the settings, as the window has it */
        char *c = backup_settings_json();
        JDoc d;
        if (!json_parse(c, strlen(c), &d, NULL, 0)) {
            const JVal *js = json_get(d.root, "jobs"), *j = js ? js->kid : NULL, *ds = j ? json_get(j, "dests") : NULL;
            snprintf(job, sizeof job, "%s", j ? json_str(j, "id") : "");
            for (const JVal *o = ds ? ds->kid : NULL; o && nd < R; o = o->next) {
                const JVal *chk = json_get(o, "checking"), *f = json_get(o, "folder");
                if ((chk && chk->type == J_BOOL && chk->num) ) continue;
                const JVal *k = json_get(o, "keys"), *r = json_get(o, "restoreOnly"), *en = json_get(o, "encrypt");
                snprintf(ids[nd], sizeof *ids, "%s", json_str(o, "id"));
                snprintf(fol[nd], sizeof *fol, "%s", f && f->type == J_STR ? f->str : "");
                snprintf(pa[nd], sizeof *pa, "%s", json_str(o, "path"));
                kind[nd] = k && k->type == J_STR && k->str[0] ? K_KEYS : en && en->num ? K_PASS : K_PLAIN;
                onl[nd++] = r && r->num != 0;
            }
            json_free(&d);
        }
        free(c);
        int i = nd ? (int)rnd((unsigned)nd) : 0;
        BkAt a = { .job = job, .dest = nd ? ids[i] : "" };
        char id[BK_ID_LEN] = "";
        if (nd && op >= 5) {
            char *l = backup_list_json_at(&a, err, sizeof err), *q = l ? strstr(l, "\"id\":\"") : NULL;
            for (unsigned k = rnd(4); q && k && strstr(q + 6, "\"id\":\""); k--) q = strstr(q + 6, "\"id\":\"");
            if (q) snprintf(id, sizeof id, "%.*s", BK_ID_LEN - 1, q + 6);
            free(l);
        }
        did[op]++;
        switch (op) {
        case 0: case 1: case 2: {               /* one more, one less, one that only restores, another hour: in any order */
            char *all = strdup("");
            int less = op == 1 && rnd(3) == 0 ? (int)rnd(R) : -1, more = op == 0;
            for (int k = 0; k < nd; k++) {
                if (k == less) continue;
                int o = onl[k] || (op == 2 && k == i && rnd(3) == 0);
                if (o && !fol[k][0]) {              /* its job's own, by its name */
                    pthread_mutex_lock(&mu);
                    for (int m = 0; m < ndests; m++) if (!strcmp(dests[m]->id, ids[k])) snprintf(fol[k], sizeof *fol, "%s", dests[m]->folder);
                    pthread_mutex_unlock(&mu);
                }
                char *one_ = dest_json(ids[k], pa[k], fol[k], kind[k], o, o ? "manual" : rnd(2) ? "hourly" : "manual"), *t;
                if (asprintf(&t, "%s%s%s", all, all[0] ? "," : "", one_) < 0) exit(2);
                free(all); free(one_);
                all = t;
            }
            if (more && nd < R) {
                char *one_ = dest_json(NULL, path[rnd(R)], NULL, (int)rnd(KINDS), 0, "hourly"), *t;
                if (asprintf(&t, "%s%s%s", all, all[0] ? "," : "", one_) < 0) exit(2);
                free(all); free(one_);
                all = t;
            }
            job_of_dests(job, all, err, sizeof err);
            free(all);
            break;
        }
        case 3: case 4: backup_run_now_at(nd ? &a : &(BkAt){ .all = 1 }, err, sizeof err); break;
        case 5: { const char *r[] = { "docs" }; if (id[0] && !backup_restore_list_at(&a, id, r, 1, (int)rnd(2), " (r)", NULL, err, sizeof err)) took++; break; }
        case 6: free(backup_ls_json_at(&a, id, "docs", err, sizeof err)); break;
        case 7: if (id[0]) backup_delete_at(&a, id, err, sizeof err); break;
        case 8: if (nd) { if (kind[i] == K_PASS) backup_unlock_at(&a, OLDPW, rnd(2) != 0, err, sizeof err); else if (rnd(4) == 0) backup_lock_at(&a, err, sizeof err); } break;
        case 9: backup_look_at(&a, err, sizeof err); break;
        case 10: if (rnd(2)) backup_cancel_at(&a, err, sizeof err); else { backup_pause_at(&a, 1, err, sizeof err); turn(3); backup_pause_at(&a, 0, err, sizeof err); } break;
        case 11:
            if (rnd(2)) free(sh("rm -f '%s'/" BK_DIRNAME "/*.v2/keys-*", path[rnd(R)]));         /* the next look puts it there again */
            put("docs/cada vez.txt", "otra", rnd(90000)); free(backup_status_json()); break;
        }
        if (rnd(40) == 0) { for (int k = 0; k < 60; k++) turn(5); }
        /* the hour goes by: what is due starts */
        if (rnd(12) == 0) { pthread_mutex_lock(&mu); for (int k = 0; k < ndests; k++) dests[k]->last_ok -= 4000, dests[k]->last_try -= 4000; wake(); pthread_mutex_unlock(&mu); }
    }
    job_of_dests(job, "", err, sizeof err);
    still(60);
    printf("  settings %lu, copies asked %lu, restores %lu, folders read %lu, deletions %lu, looks %lu\n", did[0] + did[1] + did[2], did[3] + did[4], took, did[6], did[7], did[9]);
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    const char *b = getenv("TMPDIR"), *what = argc > 1 ? argv[1] : "";
    char t[180], real[PATH_MAX], p[700];
    snprintf(t, sizeof t, "%s/lordos-bkgate-XXXXXX", b ? b : "/tmp");
    if (!mkdtemp(t) || !realpath(t, real)) return 2;
    snprintf(T, sizeof T, "%s", real);
    snprintf(D, sizeof D, "%s/disk", T);
    mkdir(D, 0700);
    signal(SIGPIPE, SIG_IGN);
    pthread_t th;
    sem_init(&want_key, 0, 0);
    sem_init(&have_key, 0, 0);
    if (pthread_create(&th, NULL, plugger, NULL)) return 2;
    computer("one", 1);
    snprintf(p, sizeof p, "%s/docs", H); mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/docs/más", H); mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/docs/más/vacía", H); mkdir(p, 0500);
    put("docs/grande.bin", "x", 2u << 20);
    put("docs/más/otra.bin", "y", 30000);
    put("docs/carta.txt", SECRET, 0);
    put("docs/cada vez.txt", "cero", 0);
    snprintf(p, sizeof p, "%s/docs/enlace", H);
    CHECK(!symlink("carta.txt", p), "a link");
    bk_gate_step = NULL;
    ASK("recovery", .what = "make", .mode = "password", .password = PW);
    CHECK(!backup_keys_noted(op_no) && !strcmp(wait_op(), "done"), "the set is made");
    if (!strcmp(what, "race")) {
        seed_ = argc > 3 ? (unsigned)strtoul(argv[3], NULL, 0) : 1;
        ASK("done", .what = "open", .set = setid, .proof = "password", .proof_password = PW);
        race(argc > 2 ? atof(argv[2]) : 10);
    } else { open_ = !strcmp(what, "open"); middle(!strcmp(what, "all")); CHECK(skipped_ < 12, "%d points weren't there", skipped_); }
    snprintf(p, sizeof p, "chmod -R u+w '%s'; find '%s' -delete", T, T);
    fflush(stdout);
    if (!getenv("KEEP") && system(p)) { }
    printf("backup-gate-test: %d checks, %d failed\n", total, fails);
    fflush(stdout);
    _exit(fails != 0);
}
