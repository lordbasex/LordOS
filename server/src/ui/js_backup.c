/* js_backup.c — lord.backup: Backups (see backup/backup.c and docs/SYSTEM.md). Nothing here waits for a disk.
 *
 *   status()                         status (also pushed by itself: __lordBackup(status))
 *   config() / configure(obj)        { dest, interval: 'hourly'|'daily'|'weekly'|'manual',
 *                                      pauseOnBattery, exclude: ['rel', …], encrypt }; a new dest is checked off this
 *                                      thread: status().choice says how it went
 *   runNow() / pause(bool) / cancel()
 *   list()                           [{ id, time }] oldest first; null while the disk hasn't said (status().checking)
 *   ls(id, rel)                      [{ name, dir, link, size, mtime }] inside a snapshot; null while it is being read: call
 *                                    it again when status().reads changes
 *   path(id)                         real path of the snapshot (to open it in Files)
 *   restore(id, rel | [rel, …], { replace, suffix, to })   rel '' = everything (alone); a list: up to 64 files and
 *                                      folders, each checked as one (#231); runs in the thread, the
 *                                      result arrives in status().restore
 *                                      recover: true instead of those: only the files that weren't protected in an encrypted
 *                                      backup, into a new folder of their own (status().restore.folder)
 *   remove(id)                       delete a snapshot
 *   unlock(pass, create) / lock()    encryption: the key is derived from the passphrase (Argon2id, in
 *                                    the thread) and kept only in memory; result in status().unlock
 *
 * With several jobs (docs/BACKUP-JOBS.md 16.5) which one is a last argument more, at: { job, dest }, { job } or { all: true }
 * (backup.h BkAt). One that doesn't exist is backup.noSuchJob, never the first destination: runNow(at), pause(on, at),
 * cancel(at), list(at), ls(id, rel, at), path(id, at), remove(id, at), unlock(pass, create, at),
 * unlockSecret(h, repeat, create, at), lock(at); in restore, the options job and dest. config({ jobs: true }) and configure of
 * an object with a list of jobs are the settings of them all (config: null while they aren't known).
 * Errors are thrown as exceptions carrying the reason. */
#include "js_backup.h"
#include "js_err.h"
#include "../backup/backup.h"
#include "../secret/secfield.h"
#include "../hw/pkfield.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static JSValue parsed(JSContext *c, char *j, const char *what) {
    if (!j) return JS_NULL;
    JSValue v = JS_ParseJSON(c, j, strlen(j), what);
    free(j);
    return v;
}

static JSValue fail(JSContext *c, const char *err) { return js_throw_line(c, err[0] ? err : "sys.unknown"); }

static JSValue f_status(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    return parsed(c, backup_status_json(), "<backup.status>");
}

/* Which job and destination (backup.h BkAt): p is for the _at functions, NULL when nothing was given. -1: it isn't one, and
 * at_free is for a 0 */
typedef struct { BkAt at; const BkAt *p; } At;
static void at_free(JSContext *c, At *a) {
    if (a->at.job) JS_FreeCString(c, a->at.job);
    if (a->at.dest) JS_FreeCString(c, a->at.dest);
    memset(a, 0, sizeof *a);
}
static int at_get(JSContext *c, JSValueConst o, At *a) {
    memset(a, 0, sizeof *a);
    if (JS_IsUndefined(o) || JS_IsNull(o)) return 0;
    if (!JS_IsObject(o)) return -1;
    int bad = 0;
    const char **to[2] = { &a->at.job, &a->at.dest };
    for (int i = 0; i < 2; i++) {
        JSValue v = JS_GetPropertyStr(c, o, i ? "dest" : "job");
        size_t len = 0;
        if (JS_IsString(v)) *to[i] = JS_ToCStringLen(c, &len, v);
        if (*to[i] ? strlen(*to[i]) != len : !JS_IsUndefined(v) && !JS_IsNull(v)) bad = 1;      /* never the id a cut text happens to be */
        JS_FreeValue(c, v);
    }
    JSValue v = JS_GetPropertyStr(c, o, "all");
    a->at.all = JS_ToBool(c, v) > 0;
    JS_FreeValue(c, v);
    if (bad) { at_free(c, a); return -1; }
    a->p = &a->at;
    return 0;
}
static JSValue no_such(JSContext *c) { return js_throw_code(c, "backup.noSuchJob", NULL); }
static JSValueConst arg(int argc, JSValueConst *argv, int i) { return i < argc ? argv[i] : JS_UNDEFINED; }

static int has_jobs(JSContext *c, JSValueConst o, int list) {
    if (!JS_IsObject(o)) return 0;
    JSValue v = JS_GetPropertyStr(c, o, "jobs");
    int r = list ? JS_IsArray(c, v) > 0 : JS_ToBool(c, v) > 0;
    JS_FreeValue(c, v);
    return r;
}

static JSValue f_config(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (has_jobs(c, arg(argc, argv, 0), 0)) return parsed(c, backup_settings_json(), "<backup.settings>");
    return parsed(c, backup_config_json(), "<backup.config>");
}

static JSValue f_configure(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (argc < 1) return js_throw_code(c, "backup.badConfig", NULL);
    JSValue s = JS_JSONStringify(c, argv[0], JS_UNDEFINED, JS_UNDEFINED);
    const char *j = JS_IsException(s) ? NULL : JS_ToCString(c, s);
    JS_FreeValue(c, s);
    if (!j) return JS_EXCEPTION;
    char err[256] = "";
    int r = has_jobs(c, argv[0], 1) ? backup_settings_set(j, err, sizeof err) : backup_configure(j, err, sizeof err);
    JS_FreeCString(c, j);
    return r ? fail(c, err) : JS_TRUE;
}

static JSValue f_run(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    At at;
    if (at_get(c, arg(argc, argv, 0), &at)) return no_such(c);
    char err[256] = "";
    int r = backup_run_now_at(at.p, err, sizeof err);
    at_free(c, &at);
    return r ? fail(c, err) : JS_TRUE;
}

static JSValue f_pause(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    At at;
    if (at_get(c, arg(argc, argv, 1), &at)) return no_such(c);
    char err[256] = "";
    int r = backup_pause_at(at.p, argc > 0 && JS_ToBool(c, argv[0]) > 0, err, sizeof err);
    at_free(c, &at);
    return r ? fail(c, err) : JS_TRUE;
}

static JSValue f_cancel(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    At at;
    if (at_get(c, arg(argc, argv, 0), &at)) return no_such(c);
    char err[256] = "";
    int r = backup_cancel_at(at.p, err, sizeof err);
    at_free(c, &at);
    return r ? fail(c, err) : JS_TRUE;
}

static JSValue f_list(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    At at;
    if (at_get(c, arg(argc, argv, 0), &at)) return no_such(c);
    char err[256] = "", *j = backup_list_json_at(at.p, err, sizeof err);
    at_free(c, &at);
    return !j && err[0] ? fail(c, err) : parsed(c, j, "<backup.list>");
}

static const char *arg_str(JSContext *c, int argc, JSValueConst *argv, int i) {
    return i < argc && JS_IsString(argv[i]) ? JS_ToCString(c, argv[i]) : NULL;
}

static JSValue f_ls(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    At at;
    if (at_get(c, arg(argc, argv, 2), &at)) return no_such(c);
    const char *id = arg_str(c, argc, argv, 0), *rel = arg_str(c, argc, argv, 1);
    char err[256] = "";
    char *j = id ? backup_ls_json_at(at.p, id, rel ? rel : "", err, sizeof err) : NULL;
    at_free(c, &at);
    if (id) JS_FreeCString(c, id);
    if (rel) JS_FreeCString(c, rel);
    if (!j && id && !err[0]) return JS_NULL;        /* being read */
    if (!j) return fail(c, id ? err : "missing backup id");
    return parsed(c, j, "<backup.ls>");
}

static JSValue f_path(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    At at;
    if (at_get(c, arg(argc, argv, 1), &at)) return no_such(c);
    const char *id = arg_str(c, argc, argv, 0);
    char p[4096], err[256] = "";
    int r = id ? backup_snapshot_path_at(at.p, id, p, sizeof p, err, sizeof err) : -1;
    if (id) JS_FreeCString(c, id);
    at_free(c, &at);
    return r && err[0] ? fail(c, err) : r ? JS_NULL : JS_NewString(c, p);
}

static JSValue f_restore(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    At at = { 0 };
    if (argc > 2 && JS_IsObject(argv[2])) {             /* the options hold it: without a job or a dest there is no `at` */
        if (at_get(c, argv[2], &at)) return no_such(c);
        if (!at.at.job && !at.at.dest && !at.at.all) at.p = NULL;
    }
    const char *id = arg_str(c, argc, argv, 0), *rel = arg_str(c, argc, argv, 1);
    int replace = 0;
    const char *suffix = NULL, *to = NULL;
    if (argc > 2 && JS_IsObject(argv[2])) {
        JSValue v = JS_GetPropertyStr(c, argv[2], "replace");
        replace = JS_ToBool(c, v) > 0;
        JS_FreeValue(c, v);
        v = JS_GetPropertyStr(c, argv[2], "recover");
        if (JS_ToBool(c, v) > 0) replace = BACKUP_RECOVER;
        JS_FreeValue(c, v);
        v = JS_GetPropertyStr(c, argv[2], "suffix");
        if (JS_IsString(v)) suffix = JS_ToCString(c, v);
        JS_FreeValue(c, v);
        v = JS_GetPropertyStr(c, argv[2], "to");
        if (JS_IsString(v)) to = JS_ToCString(c, v);
        JS_FreeValue(c, v);
    }
    char err[256] = "";
    /* several files and folders (#231): an array of 1..BACKUP_RESTORE_MAX strings, each checked as one restore is */
    const char *many[BACKUP_RESTORE_MAX] = { 0 };
    int nmany = 0, bad = 0;
    if (argc > 1 && JS_IsArray(c, argv[1])) {
        uint32_t len = 0;
        JSValue lv = JS_GetPropertyStr(c, argv[1], "length");
        if (JS_ToUint32(c, &len, lv)) len = 0;
        JS_FreeValue(c, lv);
        if (len < 1 || len > BACKUP_RESTORE_MAX) bad = 1;
        for (uint32_t i = 0; !bad && i < len; i++) {
            JSValue v = JS_GetPropertyUint32(c, argv[1], i);
            if (JS_IsString(v)) many[nmany++] = JS_ToCString(c, v);
            if (!many[i]) bad = 1;
            JS_FreeValue(c, v);
        }
    }
    int r;
    if (!id) r = -1;
    else if (bad) { snprintf(err, sizeof err, "backup.badPath"); r = -1; }
    else {
        const char *one[1] = { rel ? rel : "" };
        r = backup_restore_list_at(at.p, id, nmany ? many : one, nmany ? nmany : 1, replace, suffix ? suffix : " (restaurado)", to, err, sizeof err);
    }
    at_free(c, &at);
    for (int i = 0; i < nmany; i++) JS_FreeCString(c, many[i]);
    if (id) JS_FreeCString(c, id);
    if (rel) JS_FreeCString(c, rel);
    if (suffix) JS_FreeCString(c, suffix);
    if (to) JS_FreeCString(c, to);
    return r ? fail(c, id ? err : "missing backup id") : JS_TRUE;
}

static JSValue f_remove(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    At at;
    if (at_get(c, arg(argc, argv, 1), &at)) return no_such(c);
    const char *id = arg_str(c, argc, argv, 0);
    char err[256] = "";
    int r = id ? backup_delete_at(at.p, id, err, sizeof err) : -1;
    at_free(c, &at);
    if (id) JS_FreeCString(c, id);
    return r ? fail(c, id ? err : "missing backup id") : JS_TRUE;
}

static JSValue f_unlock(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    At at;
    if (at_get(c, arg(argc, argv, 2), &at)) return no_such(c);
    size_t len = 0;
    const char *pass = argc > 0 && JS_IsString(argv[0]) ? JS_ToCStringLen(c, &len, argv[0]) : NULL;
    int create = argc > 1 && JS_ToBool(c, argv[1]) > 0;
    char err[256] = "";
    int r = pass && strlen(pass) == len ? backup_unlock_at(at.p, pass, create, err, sizeof err) : -1;
    at_free(c, &at);
    if (pass) JS_FreeCString(c, pass);      /* not wiped: it may be the JS string's own memory */
    return r ? fail(c, pass ? err : "missing passphrase") : JS_TRUE;
}

/* lord.backup.unlockSecret(handle, repeatHandle, create): unlock with the passphrase typed into a secret field
 * (secret/secfield.h, docs/TEXT-INPUT-SECRET.md): its text never was in JavaScript. The same backup_unlock as
 * lord.backup.unlock(pass, create), given the field's buffer. repeatHandle (turning encryption on: the passphrase typed
 * twice) must hold the same text, compared here; 0 when there is no second field. Every field named is wiped and
 * closed whatever happens. */
typedef struct { int create, r; char *err; size_t errn; const BkAt *at; } UnlockSecret;
static void unlock_use(const char *text, size_t bytes, void *ctx) {
    UnlockSecret *u = ctx;
    char pass[PKF_MAX + 1];
    if (bytes > PKF_MAX || memchr(text, 0, bytes)) return;
    memcpy(pass, text, bytes);
    pass[bytes] = 0;
    u->r = backup_unlock_at(u->at, pass, u->create, u->err, u->errn);
    explicit_bzero(pass, sizeof pass);
}
static JSValue f_unlock_secret(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    int32_t h = 0, rep = 0;
    if (argc > 0) JS_ToInt32(c, &h, argv[0]);
    if (argc > 1) JS_ToInt32(c, &rep, argv[1]);
    char err[256] = "";
    At at;
    int bad = at_get(c, arg(argc, argv, 3), &at);       /* the fields are wiped and closed all the same */
    UnlockSecret u = { argc > 2 && JS_ToBool(c, argv[2]) > 0, -1, err, sizeof err, at.p };
    int typed = !bad && h > 0 && secfield_chars(h) > 0;
    int same = rep <= 0 || secfield_same(h, rep);
    if (typed && same) secfield_take(h, unlock_use, &u);
    if (h > 0) secfield_close(h);
    if (rep > 0) secfield_close(rep);
    at_free(c, &at);
    if (bad) return no_such(c);
    if (!typed) return fail(c, "missing passphrase");
    if (!same) return JS_FALSE;                 /* the repeat differs: the app says so (it asked lord.secret.same first) */
    return u.r ? fail(c, err) : JS_TRUE;
}

static JSValue f_lock(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    At at;
    if (at_get(c, arg(argc, argv, 0), &at)) return no_such(c);
    char err[256] = "";
    int r = backup_lock_at(at.p, err, sizeof err);
    at_free(c, &at);
    return r ? fail(c, err) : JS_TRUE;
}

static const JSCFunctionListEntry fns[] = {
    JS_CFUNC_DEF("status", 0, f_status),
    JS_CFUNC_DEF("config", 0, f_config),
    JS_CFUNC_DEF("configure", 1, f_configure),
    JS_CFUNC_DEF("runNow", 0, f_run),
    JS_CFUNC_DEF("pause", 1, f_pause),
    JS_CFUNC_DEF("cancel", 0, f_cancel),
    JS_CFUNC_DEF("list", 0, f_list),
    JS_CFUNC_DEF("ls", 2, f_ls),
    JS_CFUNC_DEF("path", 1, f_path),
    JS_CFUNC_DEF("restore", 3, f_restore),
    JS_CFUNC_DEF("remove", 1, f_remove),
    JS_CFUNC_DEF("unlock", 2, f_unlock),
    JS_CFUNC_DEF("unlockSecret", 3, f_unlock_secret),
    JS_CFUNC_DEF("lock", 0, f_lock),
};

void js_backup_register(JSContext *c, JSValue lord) {
    JSValue o = JS_NewObject(c);
    JS_SetPropertyFunctionList(c, o, fns, sizeof fns / sizeof fns[0]);
    JS_SetPropertyStr(c, lord, "backup", o);
}
