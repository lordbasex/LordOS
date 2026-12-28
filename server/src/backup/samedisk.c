/* samedisk.c — what jobs.h asks a disk: are two folders on the same physical disk, and is a source on the home's own file system?
 * (docs/BACKUP-JOBS.md 3.3, 16.2.) NOT WRITTEN YET: the first can't be told, and every source is refused. */
#include "jobs.h"
#include "../errcode.h"

int bkj_same_disk(const char *a, const char *b) { (void)a; (void)b; return -1; }

int bkj_source_check(const char *home, const char *rel, char *err, size_t en) {
    (void)home; (void)rel;
    lerr_set(err, en, "backup.notRunning", NULL);
    return -1;
}
