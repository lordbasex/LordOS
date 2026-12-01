/* mailimpd.c — lord-maild's side of Mail's import and export (docs/MAIL.md "Import and export", Mail roadmap stage 7).
 *
 * Import: the "import" request brings the file the person chose ({"acct","folder","format":"mbox|eml|pst"} + its fd).
 * The account's worker asks lord-server for one chunk at a time (MR_IMPORT + the file's fd; lord-server runs the
 * sandboxed lord-mailimport and answers MQ_IMPORTRES with a sealed memfd of frames) and appends each message to the
 * chosen folder. lord-maild never parses an mbox or a .pst itself: it reads only the frames (mi_frame_next).
 *
 * Export: the "export" request ({"acct","folder"[, "uids"]} + a writable fd the person chose) writes the folder's
 * messages as an mbox (mboxrd); one uid with "format":"eml" writes that message as it is. */
#include "maild.h"
#include "proto.h"
#include "mailimpp.h"

#include <errno.h>
#include <fcntl.h>
#include <time.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#define CHUNK (32u << 20)

typedef struct { uint32_t id; int done, fd; char json[MI_LINE_MAX + 64]; } IPend;
static IPend ipend[4];
static pthread_mutex_t imu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t icv = PTHREAD_COND_INITIALIZER;
static uint32_t inext = 1;

void imp_on_result(uint32_t id, const char *json, size_t len, int *fds, int nfds) {
    pthread_mutex_lock(&imu);
    for (int i = 0; i < 4; i++) {
        if (ipend[i].id != id || ipend[i].done) continue;
        ipend[i].done = 1;
        if (nfds >= 1 && fds[0] >= 0) { ipend[i].fd = fds[0]; fds[0] = -1; }
        snprintf(ipend[i].json, sizeof ipend[i].json, "%.*s", (int)(len < sizeof ipend[i].json ? len : sizeof ipend[i].json - 1), json ? json : "");
    }
    pthread_cond_broadcast(&icv);
    pthread_mutex_unlock(&imu);
}

/* one chunk through lord-server: 0 with *r (and *frames, -1 when empty), -1 on failure */
static int chunk(int file_fd, int fmt, uint64_t cursor, MiResult *r, int *frames) {
    *frames = -1;
    memset(r, 0, sizeof *r);
    snprintf(r->error, sizeof r->error, "helper");
    pthread_mutex_lock(&imu);
    int slot = -1;
    for (int i = 0; i < 4; i++) if (!ipend[i].id) { slot = i; break; }
    uint32_t id = 0;
    if (slot >= 0) { id = 0x40000000u | (inext++ & 0x3FFFFFFF); ipend[slot] = (IPend){ .id = id, .fd = -1 }; }
    pthread_mutex_unlock(&imu);
    if (slot < 0) return -1;
    char j[128];
    snprintf(j, sizeof j, "{\"fmt\":%d,\"cursor\":%llu,\"max\":%u}", fmt, (unsigned long long)cursor, CHUNK);
    int dupfd = fcntl(file_fd, F_DUPFD_CLOEXEC, 3);
    if (dupfd >= 0) { channel_send_fds(MR_IMPORT, id, j, strlen(j), &dupfd, 1); close(dupfd); }
    pthread_mutex_lock(&imu);
    struct timespec until;
    clock_gettime(CLOCK_REALTIME, &until);
    until.tv_sec += 180;
    while (dupfd >= 0 && !ipend[slot].done) if (pthread_cond_timedwait(&icv, &imu, &until) == ETIMEDOUT) break;
    IPend got = ipend[slot];
    ipend[slot] = (IPend){ 0 };
    if (!got.done && got.fd >= 0) close(got.fd);
    pthread_mutex_unlock(&imu);
    if (!got.done) { if (got.fd >= 0) close(got.fd); return -1; }
    JDoc d;
    int rc = -1;
    if (!json_parse(got.json, strlen(got.json), &d, NULL, 0)) {
        const char *e = json_str(d.root, "error");
        if (e && *e) snprintf(r->error, sizeof r->error, "%.23s", e);
        else {
            r->error[0] = 0;
            r->count = (uint64_t)json_num(d.root, "count", 0);
            r->skipped = (uint64_t)json_num(d.root, "skipped", 0);
            r->next = (uint64_t)json_num(d.root, "next", 0);
            r->done = json_bool(d.root, "done", 0);
            rc = 0;
        }
        json_free(&d);
    }
    if (rc == 0) *frames = got.fd;
    else if (got.fd >= 0) close(got.fd);
    return rc;
}

static void progress(const char *acct, const char *kind, uint64_t n, uint64_t skipped, int done, const char *err) {
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"ev\":\"");
    jb_raw(&b, kind);
    jb_raw(&b, "\",\"acct\":");
    jb_str(&b, acct);
    jb_printf(&b, ",\"count\":%llu,\"skipped\":%llu,\"done\":%s", (unsigned long long)n, (unsigned long long)skipped, done ? "true" : "false");
    if (err && *err) { jb_raw(&b, ",\"error\":"); jb_str(&b, err); }
    jb_raw(&b, "}");
    send_event(&b);
}

int imp_format(const char *s) {
    return s && !strcmp(s, "mbox") ? MI_MBOX : s && !strcmp(s, "eml") ? MI_EML : s && !strcmp(s, "pst") ? MI_PST : 0;
}

/* the worker's import job: chunks until the file ends; append(u, msg, len) 0 ok, >0 refused, <0 offline */
int imp_run(Account *a, Job *j, int (*append)(void *u, const char *msg, size_t len), void *u) {
    JDoc d;
    int fmt = 0;
    if (j->arg && !json_parse(j->arg, j->arglen, &d, NULL, 0)) { fmt = imp_format(json_str(d.root, "format")); json_free(&d); }
    if (!fmt || j->nfds != 1) { reply_err(j->req, "bad-request", ""); return 0; }
    uint64_t cursor = 0, count = 0, skipped = 0;
    int rc = 0;
    char err[32] = "";
    for (int round = 0; round < 100000; round++) {
        MiResult r;
        int frames = -1;
        if (chunk(j->fds[0], fmt, cursor, &r, &frames)) { snprintf(err, sizeof err, "%s", r.error[0] ? r.error : "helper"); break; }
        skipped += r.skipped;
        if (frames >= 0) {
            struct stat st;
            const uint8_t *buf = NULL;
            size_t n = 0;
            if (!fstat(frames, &st) && st.st_size > 0) {
                n = (size_t)st.st_size;
                void *m = mmap(NULL, n, PROT_READ, MAP_PRIVATE, frames, 0);
                if (m != MAP_FAILED) buf = m;
            }
            close(frames);
            size_t pos = 0;
            const uint8_t *msg;
            size_t ml;
            char folder[MI_FOLDER_MAX + 1];
            int fr;
            while (buf && (fr = mi_frame_next(buf, n, &pos, &msg, &ml, folder, sizeof folder)) == 0) {
                int ar = append(u, (const char *)msg, ml);
                if (ar < 0) { rc = -1; snprintf(err, sizeof err, "offline"); break; }
                if (ar > 0) skipped++;
                else count++;
            }
            if (buf && !err[0] && fr < 0) snprintf(err, sizeof err, "frames");
            if (buf) munmap((void *)buf, n);
        }
        if (err[0]) break;
        progress(a->id, "import", count, skipped, r.done, NULL);
        if (r.done || r.next <= cursor) break;
        cursor = r.next;
    }
    if (err[0]) { progress(a->id, "import", count, skipped, 1, err); reply_err(j->req, "import", err); }
    else {
        JBuf b;
        jb_init(&b);
        jb_printf(&b, "{\"ok\":true,\"count\":%llu,\"skipped\":%llu}", (unsigned long long)count, (unsigned long long)skipped);
        reply_done(j->req, &b);
    }
    return rc;
}

static int write_all(int fd, const void *p, size_t n) {
    const char *s = p;
    while (n) {
        ssize_t w = write(fd, s, n);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) return -1;
        s += w;
        n -= (size_t)w;
    }
    return 0;
}

/* one message of an export: the cached raw message (the worker fetched it first) written to fd */
int imp_export_one(int fd, int eml, const char *raw, size_t len, const char *from, int64_t date) {
    if (eml) return write_all(fd, raw, len);
    size_t ol;
    char *e = mi_mbox_entry(raw, len, from, date, &ol);
    if (!e) return -1;
    int r = write_all(fd, e, ol);
    free(e);
    return r;
}

void imp_progress_export(const char *acct, uint64_t n, int done, const char *err) { progress(acct, "export", n, 0, done, err); }

/* ---- the attachments browser (Mail stage 7): every cached message with attachments, newest first ----
 * {"items":[{acct,folder,uid,date,from,email,subject}…]} from the in-memory cache (G held by the caller); q filters by
 * subject or sender (case-insensitive substring); at most max (≤ 1000). Opening one goes through the usual requests. */
typedef struct { const Account *a; const Folder *f; const Msg *m; } AttHit;

static int att_cmp(const void *x, const void *y) {
    const AttHit *a = x, *b = y;
    return a->m->date < b->m->date ? 1 : a->m->date > b->m->date ? -1 : 0;
}

static int has_ci(const char *s, const char *q) { return !q || !*q || (s && strcasestr(s, q)); }

void att_list_json(JBuf *b, const char *q, int max) {
    if (max < 1 || max > 1000) max = 200;
    if (q && strlen(q) > 200) q = NULL;
    size_t cap = 4096, n = 0;
    AttHit *h = malloc(cap * sizeof *h);
    for (int i = 0; h && i < naccounts; i++) {
        Account *a = accounts[i];
        if (!a || a->stop || strcmp(a->kind, "mail")) continue;
        FolderList *fl = store_folders(a);
        for (int k = 0; fl && k < fl->n; k++) {
            const Folder *f = fl->f[k];
            if (!strcmp(f->special, "trash") || !strcmp(f->special, "junk")) continue;
            for (int j = 0; j < f->n; j++) {
                const Msg *m = &f->msgs[j];
                if (!m->att || (!has_ci(m->subject, q) && !has_ci(m->from_name, q) && !has_ci(m->from_email, q))) continue;
                if (n == cap) {
                    if (cap >= 200000) break;
                    AttHit *g = realloc(h, cap * 2 * sizeof *h);
                    if (!g) break;
                    h = g;
                    cap *= 2;
                }
                h[n++] = (AttHit){ a, f, m };
            }
        }
    }
    if (h) qsort(h, n, sizeof *h, att_cmp);
    jb_raw(b, "{\"items\":[");
    for (size_t i = 0; h && i < n && i < (size_t)max; i++) {
        const Msg *m = h[i].m;
        if (i) jb_raw(b, ",");
        jb_raw(b, "{\"acct\":"); jb_str(b, h[i].a->id);
        jb_raw(b, ",\"folder\":"); jb_str(b, h[i].f->name);
        jb_printf(b, ",\"uid\":%u,\"date\":%lld", m->uid, (long long)m->date * 1000);
        jb_raw(b, ",\"from\":"); jb_str(b, m->from_name ? m->from_name : "");
        jb_raw(b, ",\"email\":"); jb_str(b, m->from_email ? m->from_email : "");
        jb_raw(b, ",\"subject\":"); jb_str(b, m->subject ? m->subject : "");
        jb_raw(b, "}");
    }
    jb_printf(b, "],\"total\":%zu}", n);
    free(h);
}
