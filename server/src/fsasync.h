/* fsasync.h — lord.fs calls that may wait on a slow file system, off the interface's thread (see fsasync.c).
 *
 *   int req = fsasync_submit(FSA_LIST, path, err, sizeof err);   // > 0, or -1 with a code line in err
 *   ... poll fsasync_fd() with the main loop; when readable:
 *   fsasync_dispatch(fn, ud);                                     // fn(ud, req, json) once per finished request
 *
 * The answer is JSON: { "entries": [...], "truncated"? } (list), { "stat": {...} } (stat), { "ok": true } (trash, mkdir, rename),
 * { "total", "free" } (free),
 * { "size", "files", "dirs", "complete", "remote" } (du, as lord.fs.du), or { "error": "<code line>" } (errcode.h). Paths are resolved and checked on the worker
 * by the same fsops.c functions lord.fs's synchronous calls use: nothing is checked less because it runs later. */
#ifndef LORD_FSASYNC_H
#define LORD_FSASYNC_H

#include <stddef.h>

enum { FSA_LIST = 1, FSA_STAT, FSA_TRASH, FSA_FREE, FSA_MKDIR, FSA_RENAME, FSA_DU, FSA_FN, FSA_WRITE, FSA_RESTORE, FSA_REMOVE, FSA_EMPTY, FSA_REPLACE };

#define FSA_THREADS 6            /* at most this many requests wait on file systems at once */
#define FSA_QUEUE 256            /* queued plus running; more is refused at once with fs.busy */
#define FSA_LIST_MAX 5000        /* as lord.fs.list: listAsync(path) for the desktop, the Dock, Spotlight... */
/* listAsync(path, { all: true }) (Files): the whole folder, up to this many entries or this much JSON, past which the
 * answer says "truncated": true (and so does any answer cut at FSA_LIST_MAX). The ceiling is the desktop's JS heap
 * (256 MB for the shell and every app, js.c): Files on 50 000 entries peaks at about 35 MB more and draws in about half
 * a second; at 100 000 a second window ran it out of memory (tests/files_bigdir_scene) */
#define FSA_LIST_ALL_MAX 50000
#define FSA_LIST_ALL_BYTES (24 * 1024 * 1024)
#define FSA_DU_MAX_MS 10000      /* a size walk stops after this long (lord.fs.du: 3000, on the interface's thread) */

int  fsasync_submit(int op, const char *path, char *err, size_t errlen);
/* FSA_RENAME takes a second path (the new name), as lord.fs.rename(from, to), and so does FSA_REPLACE (lord.fs.replaceAsync): a trash
 * and a rename in one request, so that nothing ends between the two (fsops_replace_at) */
int  fsasync_submit2(int op, const char *path, const char *path2, char *err, size_t errlen);
/* FSA_LIST: all = 0 lists at most FSA_LIST_MAX entries, all = 1 at most FSA_LIST_ALL_MAX (FSA_LIST_ALL_BYTES); lean (with
 * all) leaves out mode, user, group, atime and ctime: only what lord.fs.list gives */
int  fsasync_submit_list(const char *path, int all, int lean, char *err, size_t errlen);
/* FSA_DU: the folder's size, walked for at most ms (FSA_DU_MAX_MS) */
int  fsasync_submit_du(const char *path, double ms, char *err, size_t errlen);
/* FSA_WRITE: lord.fs.write on a worker (lord.fs.writeAsync): the same resolution and checks, a temporary file next to it, fsync
 * and rename; its folder is opened now and used later (fsasync.c). data is copied (at most FSA_WRITE_MAX). -1 when it is refused
 * at once, fs.busy among the reasons: more than FSA_WRITE_BYTES would wait. */
#define FSA_WRITE_MAX (32 * 1024 * 1024)
#define FSA_WRITE_BYTES (64 * 1024 * 1024)
#define FSA_DEV_WRITERS 2        /* workers that change something on one disk at once: a dead one never takes them all */
int  fsasync_submit_write(const char *path, const char *data, size_t len, char *err, size_t errlen);
/* waits until no write to this resolved file is queued or running (lord.fs.write calls it first, so a synchronous
 * save never lands before an older asynchronous one that is still on a worker) */
void fsasync_wait_write(const char *target);
/* FSA_RESTORE, FSA_REMOVE (path: the Trash's id) and FSA_EMPTY (path: anything) are lord.fs.restore, removeFromTrash and
 * emptyTrash; the last two are the person's own: hands.c refuses their calls to an agent. */
/* How many requests that change something (a write, a new folder, a rename, to the Trash and back) haven't ended; and the wait for them,
 * at most ms: how many were left. main.c, before the session ends. Their answers come with the next fsasync_dispatch. */
int  fsasync_pending(void);
int  fsasync_finish(double ms);
/* The same for what is below a folder (a safe that is about to close), on any thread: how many were left. */
int  fsasync_wait_below(const char *dir, double ms);
/* How many files are still being written, and how many ended badly since the start. */
int  fsasync_unsaved(unsigned *bad);
/* FSA_FN: one of lord-server's own functions (never anything JS names) run on a worker: fn(arg) returns the answer as
 * malloc'd JSON (NULL: out of memory). For a native call that may wait on a device and touches no lord-server state
 * (media.c: lord.media.camerasAsync, which opens every /dev/video*). arg is copied; it may be "". */
typedef char *(*FsaFn)(const char *arg);
int  fsasync_submit_fn(FsaFn fn, const char *arg, char *err, size_t errlen);
int  fsasync_fd(void);           /* -1 until the first request */
typedef void (*FsaReplyFn)(void *ud, int req, const char *json);
int  fsasync_dispatch(FsaReplyFn fn, void *ud);   /* answers delivered */

/* tests only (tests/fsasync_test.c builds with -DFSASYNC_TEST): runs on the worker before each request */
#ifdef FSASYNC_TEST
extern void (*fsasync_test_hook)(int op, const char *path);
#endif

#endif
