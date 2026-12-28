/* backup_include_test.c — what of the home a backup job copies (src/backup/engine.c, BkRun incl and skips; docs/BACKUP-JOBS.md 16.5).
 *
 * NOT WRITTEN YET (piece A of 16.6, which replaces what is here): until then a run with marks is refused before it writes
 * anything, never made as if it had none, which would copy the whole home where only some of it belongs. */
#include "../src/backup/engine.h"
#include "../src/errcode.h"

#include <ftw.h>
#include <sys/stat.h>
#include <unistd.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)

static int rm_cb(const char *p, const struct stat *st, int flag, struct FTW *f) { (void)st; (void)flag; (void)f; return remove(p); }

int main(void) {
    const char *base = getenv("TMPDIR");
    char T[1024], H[1100], M[1100], F[1200];
    snprintf(T, sizeof T, "%s/bkinc-XXXXXX", base && base[0] ? base : "/tmp");
    if (!mkdtemp(T)) { perror(T); return 2; }
    snprintf(H, sizeof H, "%s/home", T);
    snprintf(M, sizeof M, "%s/disk", T);
    snprintf(F, sizeof F, "%s/letter.txt", H);
    mkdir(H, 0700);
    FILE *f = fopen(F, "w");
    if (!f || fputs("text", f) < 0 || fclose(f)) { perror(F); return 2; }

    const char *marks[] = { "Documents" };
    for (int i = 0; i < 2; i++) {
        BkRun r = { .home = H, .machine = M, .min_free = 1, .missing = 7 };
        if (i) { r.skips = marks; r.nskips = 1; } else { r.incl = marks; r.nincl = 1; }
        CHECK(bk_snapshot(&r, time(NULL)) == -1 && lerr_has(r.error, "backup.notRunning"), "%s: refused: %s", i ? "skips" : "incl", r.error);
        CHECK(access(M, F_OK) && !r.id[0] && !r.missing, "%s: nothing written", i ? "skips" : "incl");
    }
    BkRun r = { .home = H, .machine = M, .min_free = 1, .incl = marks, .missing = 7 };      /* nincl 0: everything */
    CHECK(!bk_snapshot(&r, time(NULL)) && r.files == 1 && !r.missing, "without marks, as always: %s", r.error);

    nftw(T, rm_cb, 16, FTW_DEPTH | FTW_PHYS);
    printf("backup-include-test: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
