/* runsrc.c — see runsrc.h */
#include "runsrc.h"

#include "bkgate.h"
#include "store.h"
#include "../errcode.h"
#include "../fsops.h"

#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct {
    BkpPlace p;
    BkpOpen o;
    ino_t ino;
    int r;                      /* what bkp_open said */
    char err[160], name[256];
} One;
struct BkuRun { int n, alone; BkSrc src[BK_PLACES]; One v[]; };

static const char *last_of(const char *path) { const char *s = strrchr(path, '/'); return s ? s + 1 : path; }
static void place_of_source(const BkjSource *s, BkpPlace *p) {
    memset(p, 0, sizeof *p);
    p->n = s->n;
    p->empty = s->empty;
    p->file = s->file;
    snprintf(p->path, sizeof p->path, "%s", s->path ? s->path : "");
    snprintf(p->uuid, sizeof p->uuid, "%s", s->uuid ? s->uuid : "");
    snprintf(p->sub, sizeof p->sub, "%s", s->sub ? s->sub : "");
}

/* ".lordos-places/<n>…" → n; 0: of the home */
static int number_of(const char *rel) {
    size_t k = strlen(BK_PLACES_DIR);
    char *e;
    if (strncmp(rel, BK_PLACES_DIR "/", k + 1)) return 0;
    long n = strtol(rel + k + 1, &e, 10);
    return n > 0 && n <= BKJ_PLACE_MAX && (!*e || *e == '/') ? (int)n : 0;
}

/* ---- a run ---- */

BkuRun *bku_take(const BkjJob *j, const BkjDest *d) {
    int most = 0;
    for (int i = 0; i < j->nsrc; i++) most += !j->src[i].rel;
    BkuRun *u = calloc(1, sizeof *u + (size_t)most * sizeof *u->v);
    const char **incl = NULL;
    int nincl = 0;
    if (!u) return NULL;
    if (!most) return u;
    if (bkj_effective(j, d, &incl, &nincl)) return u;           /* nothing is left to copy (or no memory): whoever makes the run finds the same, and makes none */
    u->alone = nincl > 0;
    for (int m = 0; m < nincl; m++) {
        int place = 0;
        for (int i = 0; i < j->nsrc && !place; i++) place = !j->src[i].rel && bkj_covers(&j->src[i], incl[m]);
        u->alone &= place;
    }
    for (int i = 0; i < j->nsrc && u->n < BK_PLACES; i++) {
        const BkjSource *s = &j->src[i];
        int in = !s->rel && !nincl;
        for (int m = 0; m < nincl && !in; m++) in = !s->rel && bkj_covers(s, incl[m]);
        /* one that the exclusions leave out whole isn't opened, nor told as not copied: it is what the person asked for */
        for (int e = 0; e < j->nexcl && in; e++) {
            char b[32];
            const char *at = bkj_at(s, b);
            size_t k = strlen(j->excl[e]);
            if (!strncmp(at, j->excl[e], k) && (!at[k] || at[k] == '/')) in = 0;
        }
        if (!in) continue;
        One *o = &u->v[u->n++];
        place_of_source(s, &o->p);
        o->o.fd = -1;
        o->r = BKP_AWAY;
        snprintf(o->name, sizeof o->name, "%s", last_of(o->p.path));
    }
    free(incl);
    return u;
}
int bku_count(const BkuRun *u) { return u->n; }
int bku_alone(const BkuRun *u) { return u->n && u->alone; }

int bku_open(BkuRun *u) {
    int there = 0;
    for (int i = 0; i < u->n; i++) {
        One *o = &u->v[i];
        BkSrc *s = &u->src[i];
        struct stat st;
        if (o->o.fd >= 0) close(o->o.fd);
        o->err[0] = 0;
        o->r = bkp_open(&o->p, 0, &o->o, o->err, sizeof o->err);
        if (o->r == BKP_OK && fstat(o->o.fd, &st)) { close(o->o.fd); o->o.fd = -1; o->r = BKP_AWAY; }
        if (o->r == BKP_OK) o->ino = st.st_ino;
        there += o->r == BKP_OK;
        *s = (BkSrc){ .n = o->p.n, .fd = o->o.fd, .carry = o->r != BKP_OK, .empty = o->p.empty, .dev = o->o.dev, .file = o->p.file ? o->name : NULL, .name = o->name, .path = o->p.path };
    }
    return there;
}
void bku_give(const BkuRun *u, BkRun *r) { r->srcs = u->src; r->nsrcs = u->n; }

/* A descriptor of a disk that was pulled out answers for a while, and what it answers is of no use. So it is looked for again, by its file system: the same folder has to be found */
int bku_there(const BkuRun *u, int i) {
    if (i < 0 || i >= u->n || u->v[i].r != BKP_OK) return 0;
    const One *o = &u->v[i];
    BkpOpen now;
    struct stat st;
    char err[160];
    if (bkp_open(&o->p, 0, &now, err, sizeof err) != BKP_OK) return 0;
    int same = !fstat(now.fd, &st) && st.st_dev == o->o.dev && st.st_ino == o->ino;
    close(now.fd);
    return same;
}
int bku_as(const BkuRun *u, const char *rel, char *as, size_t an, char top[32], size_t *cut) {
    int n = number_of(rel);
    for (int i = 0; u && n && i < u->n; i++) {
        const One *o = &u->v[i];
        char at[32];
        if (o->p.n != n || o->r != BKP_OK || o->p.file) continue;
        bk_place_rel(n, at);
        *cut = strlen(o->name);
        snprintf(top, 32, "/proc/self/fd/%d", o->o.fd);
        return (size_t)snprintf(as, an, "%s%s", o->name, rel + strlen(at)) < an ? 0 : -1;
    }
    return -1;
}
void bku_free(BkuRun *u) {
    if (!u) return;
    for (int i = 0; i < u->n; i++) if (u->v[i].o.fd >= 0) close(u->v[i].o.fd);
    free(u);
}

static void refused(const One *o, BkuTold *t) {
    if (o->r != BKP_REFUSED) return;
    t->why = BKU_REFUSED;
    snprintf(t->error, sizeof t->error, "%.*s", (int)strcspn(o->err, " "), o->err);        /* the code alone: what comes after it may be a path */
    if (!lerr_is(t->error)) snprintf(t->error, sizeof t->error, "sys.unknown");
}
int bku_told(const BkuRun *u, const BkRun *r, BkuTold *out) {
    int n = 0;
    for (int i = 0; i < u->n; i++) {
        const BkPlace *p = &r->places[i];
        if (p->state == BKS_OUT) continue;
        BkuTold *t = &out[n++];
        *t = (BkuTold){ .n = u->v[i].p.n, .state = p->state, .why = p->why, .copied = p->copied };
        /* the engine only knows that it was told to keep it. What isn't there now is told by its reason, whatever it was a moment before */
        if (p->state != BKS_COPIED) {
            if (!t->why) t->why = BKY_AWAY;
            if (t->why == BKY_AWAY) refused(&u->v[i], t);
        }
    }
    return n;
}
int bku_away(const BkuRun *u, const BkuTold *was, int nwas, BkuTold *out) {
    for (int i = 0; i < u->n; i++) {
        const One *o = &u->v[i];
        BkuTold *t = &out[i];
        *t = (BkuTold){ .n = o->p.n, .state = BKS_NONE };
        for (int k = 0; k < nwas; k++) if (was[k].n == t->n && was[k].state != BKS_NONE) {
            t->state = was[k].state == BKS_COPIED ? BKS_KEPT : was[k].state;
            t->copied = was[k].copied;
        }
        t->why = BKY_AWAY;
        refused(o, t);
    }
    return u->n;
}
int bku_whole(const BkuTold *v, int n) {
    for (int i = 0; i < n; i++) if (v[i].state != BKS_COPIED) return 0;
    return 1;
}
int bku_filled(const BkuRun *u, const BkRun *r, int ns[BK_PLACES]) {
    int n = 0;
    for (int i = 0; i < u->n; i++) if (u->v[i].p.empty && r->places[i].state == BKS_COPIED && r->places[i].files) ns[n++] = u->v[i].p.n;
    return n;
}

static const char *const states[] = { "out", "copied", "kept", "part", "left", "none" }, *const whys[] = { "", "away", "lost", "empty", "refused" };
static int name_in(const char *const *v, int n, const char *s) { for (int i = 0; s && i < n; i++) if (!strcmp(v[i], s)) return i; return -1; }

int bku_text(const BkuTold *v, int n, char *out, size_t size) {
    size_t o = 0;
    if (size < 3) return -1;
    out[o++] = '[';
    for (int i = 0; i < n; i++) {
        /* a code has nothing to escape; its text never comes from a disk (lerr_set) */
        const char *e = lerr_is(v[i].error) && !strpbrk(v[i].error, "\"\\") ? v[i].error : "";
        int k = snprintf(out + o, size - o, "%s{\"n\":%d,\"state\":\"%s\",\"why\":\"%s\",\"copied\":%lld,\"error\":\"%s\"}", i ? "," : "", v[i].n,
                         states[v[i].state >= BKS_OUT && v[i].state <= BKS_NONE ? v[i].state : BKS_NONE], whys[v[i].why >= 0 && v[i].why <= BKU_REFUSED ? v[i].why : BKY_AWAY], (long long)v[i].copied, e);
        if (k < 0 || (size_t)k >= size - o) { out[0] = 0; return -1; }
        o += (size_t)k;
    }
    if (o + 2 > size) { out[0] = 0; return -1; }
    out[o++] = ']';
    out[o] = 0;
    return (int)o;
}
int bku_parse(const JVal *a, time_t now, BkuTold *out) {
    int n = 0;
    for (const JVal *o = a && a->type == J_ARR ? a->kid : NULL; o && n < BK_PLACES; o = o->next) {
        const char *e = json_str(o, "error");
        double num = json_num(o, "n", 0), at = json_num(o, "copied", 0);
        int s = name_in(states, BKS_NONE + 1, json_str(o, "state")), w = name_in(whys, BKU_REFUSED + 1, json_str(o, "why")), again = 0;
        if (!(num >= BKJ_PLACE && num <= BKJ_PLACE_MAX) || s <= BKS_OUT || w < 0 || (s != BKS_COPIED && !w)) continue;
        for (int i = 0; i < n; i++) again |= out[i].n == (int)num;
        if (again) continue;
        out[n] = (BkuTold){ .n = (int)num, .state = s, .why = s == BKS_COPIED ? BKY_NO : w, .copied = at > 0 && at <= (double)now ? (time_t)at : 0 };
        if (w == BKU_REFUSED) snprintf(out[n].error, sizeof out[n].error, "%s", e && lerr_is(e) ? e : "sys.unknown");
        n++;
    }
    return n;
}

time_t bku_last_whole(const char *at, char (*ids)[BK_ID_LEN], int n, const uint8_t *key, int closed) {
    if (!n) return 0;
    if (closed) return -1;
    BkSaid *s = malloc(BK_PLACES * sizeof *s);
    time_t t = s ? 0 : -1;
    for (int i = n; s && !t && i-- > 0;) {
        int k = bk_places_said(at, ids[i], key, NULL, s, BK_PLACES), all = 1;
        for (int p = 0; p < k; p++) all &= s[p].state == BKS_COPIED;
        if (!k) {                       /* it has none, or what it says of them can't be read: that isn't "all copied" */
            char p[PATH_MAX];
            struct stat st;
            if ((size_t)snprintf(p, sizeof p, "%s/%s/" BK_PLACES_DIR, at, ids[i]) >= sizeof p || !lstat(p, &st) || errno != ENOENT) all = 0;
        }
        if (all) t = bk_id_time(ids[i]);
    }
    free(s);
    return t;
}

/* ---- a destination ---- */

int bku_dest(const char *path, const char *uuid, const char *sub, const char *name, int make, BkuDest *out) {
    BkpPlace p = { .n = 0 };
    BkpOpen o;
    *out = (BkuDest){ .top = -1, .fd = -1 };
    snprintf(p.path, sizeof p.path, "%s", path);
    snprintf(p.uuid, sizeof p.uuid, "%s", uuid);
    snprintf(p.sub, sizeof p.sub, "%s", sub);
    int r = bkp_open(&p, 1, &o, out->why, sizeof out->why);
    if (r != BKP_OK) { out->refused = r == BKP_REFUSED; errno = out->refused ? EACCES : ENOENT; return -1; }
    out->top = o.fd;
    snprintf(out->path, sizeof out->path, "/proc/self/fd/%d", o.fd);
    snprintf(out->real, sizeof out->real, "%s", o.real);
    if ((out->fd = bkp_dest_folder(&o, name, make, out->why, sizeof out->why)) < 0) {
        out->refused = !lerr_has(out->why, "backup.destMissing");
        if (!out->refused) out->why[0] = 0;
        errno = out->refused ? EACCES : ENOENT;
        return -1;
    }
    snprintf(out->at, sizeof out->at, "/proc/self/fd/%d", out->fd);
    return 0;
}
void bku_shut(BkuDest *d) {
    if (d->fd >= 0) close(d->fd);
    if (d->top >= 0) close(d->top);
    d->fd = d->top = -1;
}

/* ---- a restore ---- */

typedef struct { BkpPlace p; int fd; dev_t dev; ino_t ino; char base[PATH_MAX], as[256 + 16], file[256]; } Where;
struct BkuTo { int n, all, nw, asked[BK_PLACES], nasked; BkPlaceTo to[BK_PLACES]; Where w[BK_PLACES]; };

BkuTo *bku_to_take(const BkjJob *j, const char *const *rels, int nrels) {
    BkuTo *t = calloc(1, sizeof *t);
    if (!t) return NULL;
    for (int i = 0; i < nrels; i++) {
        int n = number_of(rels[i]), had = !n;
        t->all |= !rels[i][0];
        for (int k = 0; k < t->nasked && !had; k++) had = t->asked[k] == n;
        if (!had && t->nasked < BK_PLACES) t->asked[t->nasked++] = n;
    }
    for (int i = 0; j && i < j->nsrc && t->n < BK_PLACES; i++) {
        if (j->src[i].rel) continue;
        int in = t->all;
        for (int k = 0; k < t->nasked && !in; k++) in = t->asked[k] == j->src[i].n;
        if (!in) continue;
        t->w[t->n].fd = -1;
        place_of_source(&j->src[i], &t->w[t->n++].p);
    }
    return t;
}
/* a name for a folder of what the person picked: one that means nothing to LordOS nor to a shell, whoever wrote it */
static int name_ok(const char *s) { return s[0] && s[0] != '.' && strlen(s) < 256 && bk_rel_valid(s) && !strchr(s, '/'); }
/* …that nothing else of this restore has: two folders called Code, of two disks, are never made one */
static void name_for(const BkuTo *t, Where *w, const char *name, int (*in_home)(void *, const char *), void *ud) {
    char base[256];
    snprintf(base, sizeof base, "%s", name_ok(name) ? name : "");
    if (!base[0]) snprintf(base, sizeof base, "%d", w->p.n);
    for (int k = 1;; k++) {
        if (k == 1) snprintf(w->as, sizeof w->as, "%s", base); else snprintf(w->as, sizeof w->as, "%s (%d)", base, k);
        int taken = in_home && in_home(ud, w->as);
        for (const Where *o = t->w; o < w && !taken; o++) taken = !strcasecmp(o->as, w->as);      /* (as exFAT would see them) */
        if (!taken) return;
    }
}
void bku_to_open(BkuTo *t, const char *into, const BkSaid *said, int nsaid, int (*in_home)(void *, const char *), void *ud) {
    t->nw = 0;
    if (into) {                         /* also the ones that these settings don't have: the person said where */
        for (int i = 0; i < nsaid && t->n < BK_PLACES; i++) {
            int in = t->all, had = 0;
            for (int k = 0; k < t->nasked && !in; k++) in = t->asked[k] == said[i].n;
            for (int k = 0; k < t->n; k++) had |= t->w[k].p.n == said[i].n;
            if (!in || had) continue;
            Where *w = &t->w[t->n++];
            w->fd = -1;
            w->p.n = said[i].n;
            snprintf(w->p.path, sizeof w->p.path, "/%s", name_ok(said[i].name) ? said[i].name : "");
        }
        for (int k = 0; k < t->nasked && t->n < BK_PLACES; k++) {       /* and nobody says what they were called */
            int had = 0;
            for (int i = 0; i < t->n; i++) had |= t->w[i].p.n == t->asked[k];
            if (had) continue;
            Where *w = &t->w[t->n++];
            w->fd = -1;
            w->p.n = t->asked[k];
        }
        struct stat st;
        if (stat(into, &st) || !S_ISDIR(st.st_mode)) return;
        for (int i = 0; i < t->n; i++) {
            Where *w = &t->w[i];
            const char *own = last_of(w->p.path);
            name_for(t, w, own, in_home, ud);
            snprintf(w->base, sizeof w->base, "%s", into);
            /* a file goes there as it is; the second of the same name, in a folder */
            int file = w->p.file && !strcmp(own, w->as);
            t->to[t->nw++] = (BkPlaceTo){ .n = w->p.n, .base = w->base, .as = file ? NULL : w->as, .file = file ? w->as : NULL, .dev = st.st_dev, .ino = st.st_ino };
        }
        return;
    }
    for (int i = 0; i < t->n; i++) {
        Where *w = &t->w[i];
        BkpPlace p = w->p;
        BkpOpen o;
        struct stat st;
        char err[160], real[PATH_MAX];
        if (p.file) {                   /* its folder: the file may not be there, and that is why it is being restored */
            if (snprintf(w->file, sizeof w->file, "%s", last_of(p.path)) >= (int)sizeof w->file) continue;
            char *a = strrchr(p.path, '/'), *b = strrchr(p.sub, '/');
            if (!a || a == p.path || strcmp(last_of(p.sub), w->file)) continue;
            *a = 0;
            if (b) *b = 0; else p.sub[0] = 0;
            p.file = 0;
        }
        if (bkp_open(&p, 0, &o, err, sizeof err) != BKP_OK) continue;
        w->fd = o.fd;
        snprintf(w->base, sizeof w->base, "/proc/self/fd/%d", o.fd);
        /* what a disk of the system's has can be read by a backup, and written by nobody here: the person says where */
        if (fstat(o.fd, &st) || !realpath(w->base, real) || !fsops_allowed(real) || fsops_protected(real)) continue;
        t->to[t->nw++] = (BkPlaceTo){ .n = w->p.n, .base = w->base, .file = w->p.file ? w->file : NULL, .dev = st.st_dev, .ino = st.st_ino };
    }
}
void bku_to_give(const BkuTo *t, BkRestore *r) { r->to = t->to; r->nto = t->nw; }
void bku_to_free(BkuTo *t) {
    if (!t) return;
    for (int i = 0; i < t->n; i++) if (t->w[i].fd >= 0) close(t->w[i].fd);
    free(t);
}

/* ---- the list of a backup ---- */

char *bku_entries(const BkuTo *t, const BkSaid *said, int nsaid, int (*look)(void *, const char *, struct stat *), void *ud) {
    size_t most = 1, o = 0;
    for (int i = 0; i < nsaid; i++) most += (strlen(said[i].name) + strlen(said[i].path)) * 6 + 300;
    for (int i = 0; t && i < t->n; i++) most += strlen(t->w[i].p.path) * 12 + 300;
    char *s = malloc(most), *q = malloc(most);
    if (!s || !q) { free(s); free(q); return NULL; }
    s[0] = 0;
    for (int i = 0; i < nsaid + (t ? t->n : 0); i++) {
        const BkSaid *b = i < nsaid ? &said[i] : NULL;
        int own = i - nsaid;
        const Where *w = own >= 0 ? &t->w[own] : NULL;
        int n = b ? b->n : w->p.n, away = 1, had = 0;
        for (int k = 0; b && t && k < t->n; k++) if (t->w[k].p.n == n) w = &t->w[k];
        for (int k = 0; !b && k < nsaid; k++) had |= said[k].n == n;
        for (int k = 0; t && k < t->nw; k++) if (t->to[k].n == n) away = 0;
        if (had) continue;
        /* one that isn't in the backup: told when it says so itself, for there it is why */
        struct stat st = { .st_mode = S_IFDIR };
        char rel[32], in[PATH_MAX + 40];
        bk_place_rel(n, rel);
        if (look(ud, rel, &st) && !b) continue;
        int file = w && w->p.file;
        if (file) { snprintf(in, sizeof in, "%s/%s", rel, last_of(w->p.path)); if (look(ud, in, &st)) file = 0; }
        const char *path = w ? w->p.path : b->path;             /* where these settings say, before what the disk does */
        json_quote(q, most, w ? last_of(path) : b->name);
        o += (size_t)snprintf(s + o, most - o, ",{\"name\":\"%s\",\"dir\":%s,\"link\":false,\"size\":%.0f,\"mtime\":%lld,\"place\":{\"n\":%d,\"name\":%s", rel, file ? "false" : "true",
                              (double)st.st_size, (long long)st.st_mtim.tv_sec, n, q);
        json_quote(q, most, path);
        o += (size_t)snprintf(s + o, most - o, ",\"path\":%s,\"state\":\"%s\",\"copied\":%lld,\"away\":%s}}", q, states[b ? b->state : BKS_PART], (long long)(b ? b->copied : 0), away ? "true" : "false");
    }
    free(q);
    return s;
}
