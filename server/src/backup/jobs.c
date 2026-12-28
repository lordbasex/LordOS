/* jobs.c — the settings of Backups' jobs (see jobs.h and docs/BACKUP-JOBS.md 16.2). NOT WRITTEN YET: nothing calls it. */
#include "jobs.h"
#include "../errcode.h"

int bkj_parse(const char *text, size_t n, int wire, BkjSet *out, char *err, size_t en) {
    (void)text; (void)n; (void)wire;
    memset(out, 0, sizeof *out);
    lerr_set(err, en, "backup.notRunning", NULL);
    return -1;
}

char *bkj_text(const BkjSet *s) { (void)s; return NULL; }

void bkj_free(BkjSet *s) { memset(s, 0, sizeof *s); }

int bkj_ids(BkjSet *s, const BkjSet *old) { (void)s; (void)old; return -1; }

int bkj_from_old(const char *backup_json, size_t n, BkjSet *out) {
    (void)backup_json; (void)n;
    memset(out, 0, sizeof *out);
    return -1;
}

char *bkj_old_text(const BkjSet *s) { (void)s; return NULL; }

int bkj_adopt(BkjSet *s, const char *backup_json, size_t n) { (void)s; (void)backup_json; (void)n; return -1; }

int bkj_folder(const BkjJob *j, const char *host, const char *user, char *out, size_t n) {
    (void)j; (void)host; (void)user;
    if (n) out[0] = 0;
    return -1;
}

int bkj_effective(const BkjJob *j, const BkjDest *d, const char ***incl, int *n) {
    (void)j; (void)d;
    *incl = NULL;
    *n = 0;
    return -1;
}

time_t bkj_due(int interval, int at, time_t last_ok, time_t last_try, int failed, int nodest, time_t started, time_t now) {
    (void)interval; (void)at; (void)last_ok; (void)last_try; (void)failed; (void)nodest; (void)started; (void)now;
    return 0;
}
