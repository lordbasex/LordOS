/* backup_jobs_test.c — the settings of Backups' jobs (src/backup/jobs.c, samedisk.c; docs/BACKUP-JOBS.md 16.2).
 *
 * NOT WRITTEN YET (piece B of 16.6, which replaces what is here): until then each function answers that it couldn't, and leaves
 * nothing in what it was given to fill in. */
#include "../src/backup/engine.h"
#include "../src/backup/jobs.h"
#include "../src/errcode.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)

/* the job's exclusions and LordOS's own (backup.c default_excl) fit in a run */
_Static_assert(BKJ_EXCLUDES + 8 <= BK_MAX_EXCL, "a job's exclusions fit in the engine");
_Static_assert(sizeof BKJ_FIRST == BKJ_ID, "the first job's id is one");

int main(void) {
    static BkjSet s;
    static BkjJob j = { .id = BKJ_FIRST, .ndests = 1 };
    char err[256] = "", out[64] = "x";
    const char **incl = (const char **)&j;
    int n = 7;
    memset(&s, 0x55, sizeof s);
    CHECK(bkj_parse("{}", 2, 1, &s, err, sizeof err) == -1 && lerr_has(err, "backup.notRunning") && !s.njobs && !s.j, "parse: %s", err);
    bkj_free(&s);
    memset(&s, 0x55, sizeof s);
    CHECK(bkj_from_old("{}", 2, &s) == -1 && !s.njobs && !s.j, "from_old");
    CHECK(!bkj_text(&s) && !bkj_old_text(&s), "no text");
    CHECK(bkj_ids(&s, &s) == -1 && bkj_adopt(&s, "{}", 2) == -1, "ids, adopt");
    CHECK(bkj_folder(&j, "pc", "ana", out, sizeof out) == -1 && !out[0], "folder: %s", out);
    CHECK(bkj_effective(&j, &j.d[0], &incl, &n) == -1 && !incl && !n, "effective: never \"everything\" by mistake");
    CHECK(bkj_due(3600, -1, 1, 1, 0, 0, 1, 1000000) == 0, "due: never by itself");
    CHECK(bkj_same_disk("/", "/") == -1, "same disk: it can't be told");
    err[0] = 0;
    CHECK(bkj_source_check("/", "tmp", err, sizeof err) == -1 && lerr_has(err, "backup.notRunning"), "source: %s", err);
    printf("backup-jobs-test: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
