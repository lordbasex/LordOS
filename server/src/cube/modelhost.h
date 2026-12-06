/* modelhost.h — lord-server's side of lord-model (docs/CUBE.md "Community models"; AGENTS.md "lord-model").
 *
 * A community theme's .glb is parsed only by the sandboxed helper lord-model (cube/lordmodel.c). lord-server starts it
 * from the fixed path next to its own binary (owned by root or by this user, not writable by group or others), with no
 * arguments and an empty environment, gives it the model as fd 3 (read-only) and reads one answer from a pipe, at
 * most MODELBLOB_MAX bytes. The helper is killed (SIGKILL) at LORDMODEL_TIMEOUT_MS, when it writes more than that,
 * or when the job is cancelled; it is always reaped. The answer goes through modelblob_decode, which re-validates
 * every byte. Official signed assets still use gltf_parse_glb in-process (codesig_load's bytes).
 *
 * Non-blocking: lordmodel_start + lordmodel_poll from the main loop (the job's fd can go in its poll set), or the
 * blocking lordmodel_parse from a loader thread (or a test). Not thread-safe per job. */
#ifndef LORD_CUBE_MODELHOST_H
#define LORD_CUBE_MODELHOST_H

#include "gltf.h"

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

#define LORDMODEL_TIMEOUT_MS 5000
#define LORDMODEL_JOBS_MAX   4          /* helpers running at once (lord-server's side refuses more) */

typedef struct {
    pid_t pid;
    int fd;                 /* the answer pipe's read end (non-blocking), -1 when done */
    uint8_t *buf;
    size_t n, cap;
    double deadline;        /* monotonic ms */
    int over;               /* the helper wrote more than MODELBLOB_MAX */
    int live;               /* started and not reaped yet */
} LordModelJob;

/* Starts lord-model on the model in fd (read-only, a regular file or a memfd; lord-server keeps its own fd). 0 started,
 * -1 not (err says why: no helper, too many running, a bad fd, fork failed). */
int  lordmodel_start(LordModelJob *j, int fd, char *err, size_t errlen);
/* The same with bytes (copied into a sealed memfd). */
int  lordmodel_start_mem(LordModelJob *j, const uint8_t *glb, size_t len, char *err, size_t errlen);
/* Reads what is there; 1 still running, 0 finished with a valid model in out (gltf_free it), -1 failed (err; out is
 * empty and still safe to gltf_free). After 0 or -1 the job is finished: the helper is reaped. */
int  lordmodel_poll(LordModelJob *j, GltfModel *out, char *err, size_t errlen);
/* Kills and reaps the helper if it still runs, frees the buffer. Safe on a finished or zeroed job. */
void lordmodel_cancel(LordModelJob *j);
/* start + poll until done (poll(2) on the pipe, never past the deadline). */
int  lordmodel_parse(const uint8_t *glb, size_t len, GltfModel *out, char *err, size_t errlen);
int  lordmodel_parse_fd(int fd, GltfModel *out, char *err, size_t errlen);
/* Tests only: the helper's path instead of the one next to /proc/self/exe. NULL: back to that one. */
void lordmodel_set_bin(const char *path);
/* Tests only: a shorter timeout (ms); 0: LORDMODEL_TIMEOUT_MS. */
void lordmodel_set_timeout(int ms);

#endif
