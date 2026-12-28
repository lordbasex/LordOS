/* backup_sched_test.c — Backups with several jobs and destinations (src/backup/backup.c; docs/BACKUP-JOBS.md 16.4, 16.5).
 *
 * today():   lord-server's status has the fields it always had, and the statuses the menu bar item and the window are built
 *            from (tests/fixtures/backup-status-jobs.json) have them too, of the same kind. It stays.
 * not_yet(): NOT WRITTEN YET (piece C of 16.6, which replaces it): without `at` the new functions do what today's do; with one
 *            they are refused, never done to the first destination instead.
 *
 * The real backup.c with its threads, in a home of its own. */
#include "../src/backup/backup.c"
#include <ftw.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)

size_t vm_backup_hold(const char *rel) { (void)rel; return 0; }
int vm_dir_active(const char *dir, int (*alive)(long pid)) { (void)dir; (void)alive; return 0; }

static int rm_cb(const char *p, const struct stat *st, int flag, struct FTW *f) { (void)st; (void)flag; (void)f; return remove(p); }

/* every field of `a` is in `b`, and of the same kind (null where a value may not be known yet) */
static void has_all(const char *where, const JVal *a, const JVal *b) {
    for (const JVal *v = a->kid; v; v = v->next) {
        const JVal *w = json_get(b, v->key);
        CHECK(w, "%s: %s isn't there", where, v->key);
        if (!w) continue;
        CHECK(w->type == v->type || v->type == J_NULL || w->type == J_NULL, "%s: %s is of another kind", where, v->key);
        if (v->type == J_OBJ && w->type == J_OBJ) has_all(v->key, v, w);
    }
}

static void today(void) {
    char *s = backup_status_json(), err[128];
    JDoc st, fx;
    CHECK(s && !json_parse(s, strlen(s), &st, err, sizeof err), "the status is JSON");
    FILE *f = fopen("tests/fixtures/backup-status-jobs.json", "r");
    static char text[1 << 20];
    size_t n = f ? fread(text, 1, sizeof text - 1, f) : 0;
    if (f) fclose(f);
    int ok = s && n && !json_parse(text, n, &fx, err, sizeof err);
    CHECK(ok, "the statuses can be read (run from server/): %s", n ? err : "no file");
    if (!ok) { free(s); return; }
    int cases = 0;
    for (const JVal *c = fx.root->kid; c; c = c->next, cases++) has_all(c->key, st.root, json_get(c, "status"));
    CHECK(cases > 5, "%d cases", cases);
    json_free(&st);
    json_free(&fx);
    free(s);
}

static const char ID[] = "2026-12-28-120000";
static void not_yet(void) {
    char err[256], e2[256], p[PATH_MAX];
    const char *one[1] = { "" };
    static const BkAt ats[] = { { "00000000", "3f0a91c2", 0 }, { "00000000", NULL, 0 }, { NULL, NULL, 1 }, { NULL, NULL, 0 } };
#define REFUSED(x, what) do { err[0] = 0; CHECK((x) && lerr_has(err, "backup.notRunning"), "%s with at %d: %s", what, i, err); } while (0)
    pthread_mutex_lock(&mu);
    unsigned was = wakes;
    int asked = want_run, pause = user_pause, cut = cancel_flag;
    pthread_mutex_unlock(&mu);
    for (int i = 0; i < (int)(sizeof ats / sizeof *ats); i++) {
        const BkAt *at = &ats[i];
        REFUSED(backup_run_now_at(at, err, sizeof err) == -1, "run now");
        REFUSED(backup_pause_at(at, 1, err, sizeof err) == -1, "pause");
        REFUSED(backup_cancel_at(at, err, sizeof err) == -1, "cancel");
        REFUSED(backup_lock_at(at, err, sizeof err) == -1, "lock");
        REFUSED(backup_look_at(at, err, sizeof err) == 0, "look");
        REFUSED(backup_list_json_at(at, err, sizeof err) == NULL, "list");
        REFUSED(backup_ls_json_at(at, ID, "", err, sizeof err) == NULL, "ls");
        REFUSED(backup_restore_list_at(at, ID, one, 1, 0, " (restored)", NULL, err, sizeof err) == -1, "restore");
        REFUSED(backup_delete_at(at, ID, err, sizeof err) == -1, "delete");
        REFUSED(backup_unlock_at(at, "a passphrase", 0, err, sizeof err) == -1, "unlock");
        REFUSED(backup_snapshot_path_at(at, ID, p, sizeof p, err, sizeof err) == -1, "path");
        CHECK(backup_looked_at(at, 1) == 1, "nothing to wait for");
    }
    err[0] = 0;
    CHECK(backup_settings_set("{\"jobs\":[]}", err, sizeof err) == -1 && lerr_has(err, "backup.notRunning"), "settings: %s", err);
    CHECK(!backup_settings_json(), "no settings of jobs");
    pthread_mutex_lock(&mu);
    CHECK(wakes == was && want_run == asked && user_pause == pause && cancel_flag == cut && !rjob.pending && !djob.pending && !ujob.pending, "nothing was done");
    pthread_mutex_unlock(&mu);

    /* without at: today's own answer (there is no destination) */
    CHECK(backup_run_now_at(NULL, err, sizeof err) == backup_run_now(e2, sizeof e2) && !strcmp(err, e2) && lerr_has(err, "backup.noDestination"), "run now: %s, %s", err, e2);
    CHECK(backup_unlock_at(NULL, "a passphrase", 0, err, sizeof err) == backup_unlock("a passphrase", 0, e2, sizeof e2) && !strcmp(err, e2), "unlock: %s, %s", err, e2);
    CHECK(!backup_ls_json_at(NULL, ID, "", err, sizeof err) && !backup_ls_json(ID, "", e2, sizeof e2) && !strcmp(err, e2), "ls: %s, %s", err, e2);
    err[0] = 'x';
    char *l = backup_list_json_at(NULL, err, sizeof err);
    CHECK(l && !strcmp(l, "[]") && !err[0], "list: %s, %s", l ? l : "", err);
    free(l);
    CHECK(!backup_pause_at(NULL, 1, err, sizeof err) && user_pause == 1 && !backup_pause_at(NULL, 0, err, sizeof err) && !user_pause, "pause");
    CHECK(!backup_cancel_at(NULL, err, sizeof err) && cancel_flag, "cancel");
    CHECK(!backup_lock_at(NULL, err, sizeof err) && !have_key, "lock");
    CHECK(backup_snapshot_path_at(NULL, ID, p, sizeof p, err, sizeof err) == -1 && !err[0], "path: there is no such one, and it isn't a failure");
    CHECK(backup_looked_at(NULL, 0) == backup_looked(0) && backup_look_at(NULL, err, sizeof err) == 0 && !err[0], "look");
}

int main(void) {
    const char *base = getenv("TMPDIR");
    char T[512], H[600];
    snprintf(T, sizeof T, "%s/bksched-XXXXXX", base && base[0] ? base : "/tmp");
    if (!mkdtemp(T)) { perror(T); return 2; }
    snprintf(H, sizeof H, "%s/home", T);
    mkdir(H, 0700);
    setenv("HOME", H, 1);
    if (backup_start(H, "ana")) { fprintf(stderr, "backup_start failed\n"); return 2; }
    today();
    not_yet();
    nftw(T, rm_cb, 16, FTW_DEPTH | FTW_PHYS);
    printf("backup-sched-test: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
