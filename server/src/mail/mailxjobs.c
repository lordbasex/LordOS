/* mailxjobs.c — lord-server's threads for Mail stage 7's cloud link and local search (mailxjobs.h). */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "mailxjobs.h"
#include "mailx.h"
#include "../cloud/cloud.h"
#include "../cloud/cloud_pure.h"
#include "../fsops.h"
#include "../sec/json.h"
#include "../doc/wire.h"

#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

enum { K_FREE, K_CLOUD, K_SEARCH };
enum { S_COPY, S_LINK, S_DONE };

typedef struct {
    int kind, state, id, owner, req, src;
    time_t t0;                     /* when it started: a link whose reply never comes is given up after 10 minutes */
    char acct[CLOUD_NAME_MAX + 1], folder[MX_FOLDER_MAX + 1], name[MX_NAME_MAX + 1], expire[8];
    char q[LF_QUERY_MAX + 1];
    char *result;                  /* the answer, once done */
} Job;

static Job jobs[MX_JOBS];
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static int seq;

static char *err_json(const char *code) {
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"error\":");
    jb_str(&b, code);
    jb_raw(&b, "}");
    return b.oom ? (jb_free(&b), NULL) : b.p;
}

/* mu held */
static void finish(Job *j, char *res) {
    if (!res) res = err_json("failed");
    if (j->owner < 0) { free(res); memset(j, 0, sizeof *j); j->src = -1; return; }   /* its owner went away */
    free(j->result);
    j->result = res;
    j->state = S_DONE;
}

/* cloud_link's reply (cloud.c cloud_dispatch, the main thread): {url, expires} or an error code, nothing else */
static int claim(int req, const char *json) {
    pthread_mutex_lock(&mu);
    Job *j = NULL;
    for (int i = 0; i < MX_JOBS && !j; i++) if (jobs[i].kind == K_CLOUD && jobs[i].state == S_LINK && jobs[i].req == req && req > 0) j = &jobs[i];
    if (!j) { pthread_mutex_unlock(&mu); return 0; }
    JDoc d;
    char *res = NULL;
    if (json && !json_parse(json, strlen(json), &d, NULL, 0)) {
        const char *url = d.root && d.root->type == J_OBJ ? json_str(d.root, "url") : NULL;
        const JVal *ex = d.root && d.root->type == J_OBJ ? json_get(d.root, "expires") : NULL;
        const char *err = d.root && d.root->type == J_OBJ ? json_str(d.root, "error") : NULL;
        JBuf b;
        jb_init(&b);
        if (url && cloud_url_ok(url)) {
            jb_raw(&b, "{\"url\":");
            jb_str(&b, url);
            if (ex && ex->type == J_NUM && ex->num > 0) jb_printf(&b, ",\"expires\":%lld}", (long long)ex->num);
            else jb_raw(&b, ",\"expires\":null}");
        } else {
            jb_raw(&b, "{\"error\":");
            jb_str(&b, err && strlen(err) < 40 ? err : "cloud.linkFailed");
            jb_raw(&b, "}");
        }
        res = b.oom ? (jb_free(&b), NULL) : b.p;
        json_free(&d);
    }
    finish(j, res);
    pthread_mutex_unlock(&mu);
    return 1;
}

void mailx_init(void) { cloud_set_claim(claim); }

static void *cloud_thread(void *arg) {
    int id = (int)(intptr_t)arg;
    pthread_mutex_lock(&mu);
    Job *j = NULL;
    for (int i = 0; i < MX_JOBS && !j; i++) if (jobs[i].id == id && jobs[i].kind == K_CLOUD) j = &jobs[i];
    if (!j) { pthread_mutex_unlock(&mu); return NULL; }
    Job c = *j;                    /* the request, read without the lock while copying */
    j->src = -1;
    pthread_mutex_unlock(&mu);
    char mount[PATH_MAX], code[40] = "", rel[CLOUD_REL_MAX + 1], path[PATH_MAX * 2];
    int ok = !cloud_mail_target(c.acct, mount, sizeof mount, code, sizeof code);
    int root = ok ? open(mount, O_DIRECTORY | O_NOFOLLOW | O_RDONLY | O_CLOEXEC) : -1;
    if (ok && root < 0) { ok = 0; snprintf(code, sizeof code, "cloud.notMounted"); }
    if (ok) ok = !mx_copy_into(root, c.folder, c.name, c.src, MX_FILE_MAX, rel, sizeof rel, code, sizeof code);
    if (root >= 0) close(root);
    close(c.src);
    if (ok && (!cloud_rel_ok(rel) || snprintf(path, sizeof path, "%s/%s", mount, rel) >= (int)sizeof path)) { ok = 0; snprintf(code, sizeof code, "badFolder"); }
    pthread_mutex_lock(&mu);
    j = NULL;
    for (int i = 0; i < MX_JOBS && !j; i++) if (jobs[i].id == id && jobs[i].kind == K_CLOUD) j = &jobs[i];
    if (j && !ok) finish(j, err_json(code[0] ? code : "failed"));
    else if (j && j->owner < 0) finish(j, NULL);               /* Mail went away while copying: no link is made */
    else if (j) {
        /* mu stays held across cloud_link, so its reply (claim, on the main thread) waits until req is stored */
        int req = 0;
        char *e = cloud_link(path, c.expire, &req);
        if (e || req <= 0) finish(j, e ? e : err_json("cloud.linkFailed"));
        else { j->req = req; j->state = S_LINK; }
    }
    pthread_mutex_unlock(&mu);
    return NULL;
}

/* fsops' veto on every path of the walk: inside the user's roots, and not a protected folder */
static int vetoed(const char *real) { return !fsops_allowed(real) || fsops_protected(real); }

static void *search_thread(void *arg) {
    int id = (int)(intptr_t)arg;
    pthread_mutex_lock(&mu);
    Job *j = NULL;
    for (int i = 0; i < MX_JOBS && !j; i++) if (jobs[i].id == id && jobs[i].kind == K_SEARCH) j = &jobs[i];
    char q[LF_QUERY_MAX + 1] = "";
    if (j) snprintf(q, sizeof q, "%s", j->q);
    pthread_mutex_unlock(&mu);
    if (!j) return NULL;
    LfHit *hits = calloc(LF_HITS_MAX, sizeof *hits);
    const char *home = getenv("HOME");
    int n = hits && home ? lf_search(home, q, hits, LF_HITS_MAX, LF_FILES_MAX, vetoed, NULL) : -1;
    JBuf b;
    jb_init(&b);
    if (n < 0) jb_raw(&b, "{\"error\":\"fs.failed\"}");
    else {
        jb_raw(&b, "{\"hits\":[");
        for (int i = 0; i < n; i++) {
            jb_raw(&b, i ? ",{\"name\":" : "{\"name\":");
            jb_str(&b, hits[i].name);
            jb_raw(&b, ",\"path\":");
            jb_str(&b, hits[i].rel);
            jb_raw(&b, ",\"excerpt\":");
            jb_str(&b, hits[i].excerpt);
            jb_raw(&b, "}");
        }
        jb_raw(&b, "]}");
    }
    free(hits);
    pthread_mutex_lock(&mu);
    j = NULL;
    for (int i = 0; i < MX_JOBS && !j; i++) if (jobs[i].id == id && jobs[i].kind == K_SEARCH) j = &jobs[i];
    if (j) finish(j, b.oom ? (jb_free(&b), NULL) : b.p);
    else jb_free(&b);
    pthread_mutex_unlock(&mu);
    return NULL;
}

/* mu held: a free slot, if the owner may start one more of this kind */
static Job *slot(int owner, int kind, int per_owner) {
    int mine = 0;
    Job *free_slot = NULL;
    time_t now = time(NULL);
    for (int i = 0; i < MX_JOBS; i++)
        if (jobs[i].kind == K_CLOUD && jobs[i].state == S_LINK && now - jobs[i].t0 > 600) finish(&jobs[i], err_json("cloud.linkFailed"));
    for (int i = 0; i < MX_JOBS; i++) {
        if (jobs[i].kind == K_FREE) { if (!free_slot) free_slot = &jobs[i]; continue; }
        if (jobs[i].owner == owner && jobs[i].kind == kind && jobs[i].state != S_DONE) mine++;
    }
    return mine < per_owner ? free_slot : NULL;
}

static int launch(Job *j, void *(*fn)(void *)) {
    pthread_attr_t at;
    pthread_t t;
    pthread_attr_init(&at);
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    int r = pthread_create(&t, &at, fn, (void *)(intptr_t)j->id);
    pthread_attr_destroy(&at);
    return r;
}

int mailx_cloud_start(int owner, int src, const char *acct, const char *folder, const char *name, const char *expire, char *code, size_t cn) {
    char arg[16];
    long long secs;
    const char *bad = !acct || !cloud_name_ok(acct) ? "cloud.badPath" : !mx_folder_ok(folder) ? "badFolder" :
                      cloud_expire(expire, arg, sizeof arg, &secs) ? "cloud.badExpire" : NULL;
    int fl = src >= 0 ? fcntl(src, F_GETFL) : -1;
    if (!bad && (fl < 0 || (fl & O_PATH) || (fl & O_ACCMODE) != O_RDONLY)) bad = "badFile";
    if (bad) { if (src >= 0) close(src); snprintf(code, cn, "%s", bad); return -1; }
    pthread_mutex_lock(&mu);
    Job *j = slot(owner, K_CLOUD, 2);
    if (!j) { pthread_mutex_unlock(&mu); close(src); snprintf(code, cn, "busy"); return -1; }
    memset(j, 0, sizeof *j);
    j->kind = K_CLOUD; j->state = S_COPY; j->owner = owner; j->src = src; j->t0 = time(NULL); j->id = ++seq > 0 ? seq : (seq = 1);
    snprintf(j->acct, sizeof j->acct, "%s", acct);
    snprintf(j->folder, sizeof j->folder, "%s", folder);
    mx_name_clean(name, j->name, sizeof j->name);
    snprintf(j->expire, sizeof j->expire, "%s", expire);
    int id = j->id;
    if (launch(j, cloud_thread)) { close(src); memset(j, 0, sizeof *j); pthread_mutex_unlock(&mu); snprintf(code, cn, "failed"); return -1; }
    pthread_mutex_unlock(&mu);
    return id;
}

int mailx_search_start(int owner, const char *q, char *code, size_t cn) {
    char qq[LF_QUERY_MAX + 1];
    if (!lf_query_ok(q, qq, sizeof qq)) { snprintf(code, cn, "badQuery"); return -1; }
    pthread_mutex_lock(&mu);
    Job *j = slot(owner, K_SEARCH, 1);
    if (!j) { pthread_mutex_unlock(&mu); snprintf(code, cn, "busy"); return -1; }
    memset(j, 0, sizeof *j);
    j->kind = K_SEARCH; j->state = S_COPY; j->owner = owner; j->src = -1; j->id = ++seq > 0 ? seq : (seq = 1);
    snprintf(j->q, sizeof j->q, "%s", qq);
    int id = j->id;
    if (launch(j, search_thread)) { memset(j, 0, sizeof *j); pthread_mutex_unlock(&mu); snprintf(code, cn, "failed"); return -1; }
    pthread_mutex_unlock(&mu);
    return id;
}

char *mailx_take(int owner, int id) {
    pthread_mutex_lock(&mu);
    Job *j = NULL;
    for (int i = 0; i < MX_JOBS && !j; i++) if (jobs[i].kind != K_FREE && jobs[i].id == id && jobs[i].owner == owner) j = &jobs[i];
    char *r = NULL;
    if (!j) r = err_json("unknown");
    else if (j->state == S_DONE) { r = j->result; j->result = NULL; memset(j, 0, sizeof *j); }
    pthread_mutex_unlock(&mu);
    return r;
}

void mailx_drop_owner(int owner) {
    pthread_mutex_lock(&mu);
    for (int i = 0; i < MX_JOBS; i++) {
        if (jobs[i].kind == K_FREE || jobs[i].owner != owner) continue;
        if (jobs[i].state == S_DONE) { free(jobs[i].result); memset(&jobs[i], 0, sizeof jobs[i]); }
        else jobs[i].owner = -1;   /* still running: its thread frees it when it ends */
    }
    pthread_mutex_unlock(&mu);
}

char *mailx_cloud_accounts(void) { return cloud_mail_accounts(); }
