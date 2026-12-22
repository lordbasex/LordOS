/* fssearch.h — lord.fs.searchAsync: Files' search by name, off the interface's thread and in slices (see fssearch.c).
 *
 *   int id  = fssearch_start(folder, text, limit, depth, ms, err, sizeof err);   // > 0, or -1 with a code line in err
 *   int req = fssearch_next(id, err, sizeof err);    // one slice on an fsasync.c worker; answer via fsasync_dispatch:
 *     { "hits": [{ path, name, dir, size, mtime }], "done": bool, "stopped": null | "limit" | "entries" | "time" |
 *       "cancelled", "count": hits so far, "ms": since the start }   or   { "error": "<code line>" } (then done)
 *   fssearch_cancel(id);                              // a new text, or the search view left: the walk stops and is freed
 *
 * After an answer with done (or an error) the id is gone; until then the caller asks for the next slice. */
#ifndef LORD_FSSEARCH_H
#define LORD_FSSEARCH_H

#include <stddef.h>

#define FSS_MAX 4                /* searches at once (a worker each while a slice runs); more: fs.busy */
#define FSS_DEFAULT_MS 10000     /* a search stops after this long (stopped: "time") */
#define FSS_MAX_MS 30000
#define FSS_SLICE_MS 120         /* a slice answers after this long, or FSS_SLICE_HITS hits, whichever first */
#define FSS_SLICE_HITS 100
#define FSS_IDLE_MS 5000         /* a search nobody asked a slice of for this long may be dropped for a new one */
#define FSS_LIMIT_MAX 1000       /* as lord.fs.search's limit */

int  fssearch_start(const char *path, const char *needle, int limit, int depth, double ms, char *err, size_t errlen);
int  fssearch_next(int id, char *err, size_t errlen);
void fssearch_cancel(int id);
int  fssearch_active(void);      /* searches held (tests) */

#ifdef FSSEARCH_TEST
extern double (*fssearch_test_clock)(void);     /* milliseconds, monotonic: the tests move time on by hand */
#endif

#endif
