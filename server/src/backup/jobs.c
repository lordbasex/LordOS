/* jobs.c — the settings of Backups' jobs (see jobs.h and docs/BACKUP-JOBS.md 16.2).
 *
 * What is read is never trusted: the file may be damaged, cut, or another program's of the same person. A text is taken whole or
 * not at all, and "not at all" is never "no jobs": whoever reads it gets a failure and an empty set. bkj_text reads what it wrote
 * before it gives it, so no file is written that the next start would call damaged. */
#include "jobs.h"
#include "engine.h"
#include "../errcode.h"
#include "../sec/json.h"

#include <stdint.h>
#include <sys/random.h>

#define REV_MAX   1000000000            /* a file's rev beyond it begins again: counting from there never overflows */
#define WIRE_ROOM (64u << 10)           /* of BKJ_TEXT, left free by configure: for the ids, and for what bkj_adopt may add */
#define EXCL_MAX  255                   /* bytes of an exclusion: what an older LordOS takes */
#define DAY       86400

int bkj_outside;

static int refuse(char *err, size_t en, const char *code) { lerr_set(err, en, code, NULL); return -1; }

/* a is b or is in it: rels, and "" is the whole home */
static int within(const char *a, const char *b) {
    size_t n = strlen(b);
    return !n || (!strncmp(a, b, n) && (!a[n] || a[n] == '/'));
}
static int id_ok(const char *s) { return s && strlen(s) == BKJ_ID - 1 && strspn(s, "0123456789abcdef") == BKJ_ID - 1; }
static int excl_ok(const char *s) { return s[0] && strlen(s) <= EXCL_MAX && bk_rel_valid(s); }
static int path_ok(const char *s) { return s[0] == '/' && strlen(s) < PATH_MAX && bk_rel_valid(s + 1); }     /* as an older LordOS reads it */
/* the same of a job's paths: ".lordos-places/…" isn't in the home, though it goes beside what is of it */
static int covers(const char *of, const char *rel) { return within(rel, of) && (of[0] || !within(rel, BK_PLACES_DIR)); }
const char *bkj_at(const BkjSource *s, char b[32]) {
    if (s->rel) return s->rel;
    bk_place_rel(s->n, b);
    return b;
}
int bkj_covers(const BkjSource *s, const char *rel) { char b[32]; return covers(bkj_at(s, b), rel); }
static int uuid_ok(const char *s) {     /* a name of /dev/disk/by-uuid */
    size_t n = strlen(s);
    for (size_t i = 0; i < n; i++) if ((unsigned char)s[i] <= 0x20 || s[i] == 0x7f || s[i] == '/') return 0;
    return n && n < sizeof ((BkjDest *)0)->uuid && s[0] != '.';
}
static int whole_home(const BkjJob *j) {
    for (int i = 0; i < j->nsrc; i++) if (j->src[i].rel && !j->src[i].rel[0]) return 1;
    return 0;
}

int bkj_is_v2(const char *s) { size_t n = strlen(s), e = sizeof BKJ_V2 - 1; return n > e && !strcmp(s + n - e, BKJ_V2); }
int bkj_folder_ok(const char *name) {
    char s[BKJ_FOLDER];
    size_t n = strlen(name);
    if (n >= sizeof s) return 0;
    memcpy(s, name, n + 1);
    if (bkj_is_v2(s)) s[n - (sizeof BKJ_V2 - 1)] = 0;
    size_t k = strspn(s, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_");
    const char *dash = strchr(s, '-');
    return dash && dash > s && dash + 1 < s + k && (!s[k] || (s[k] == '~' && id_ok(s + k + 1)));
}
static int same_place(const BkjDest *a, const BkjDest *b) { return !strcmp(a->path, b->path) || (a->uuid[0] && !strcmp(a->uuid, b->uuid) && !strcmp(a->sub, b->sub)); }
int bkj_same(const BkjDest *a, const BkjDest *b) { return same_place(a, b) && !strcmp(a->folder, b->folder) && !a->keys[0] == !b->keys[0]; }
static int keys_ok(const char *s) { return strlen(s) == 32 && strspn(s, "0123456789abcdef") == 32; }

/* characters of a name: UTF-8 as it must be, without control characters. -1: it isn't */
static int name_len(const char *s) {
    const unsigned char *p = (const unsigned char *)s;
    int n = 0;
    while (*p) {
        unsigned c = *p++;
        int more = c < 0x80 ? 0 : c >= 0xc2 && c < 0xe0 ? 1 : c >= 0xe0 && c < 0xf0 ? 2 : c >= 0xf0 && c < 0xf5 ? 3 : -1;
        if (more < 0) return -1;
        unsigned v = more ? c & (0x3fu >> more) : c;
        for (int i = 0; i < more; i++, p++) { if ((*p & 0xc0) != 0x80) return -1; v = v << 6 | (*p & 0x3fu); }
        if ((more == 2 && v < 0x800) || (more == 3 && (v < 0x10000 || v > 0x10ffff)) || (v >= 0xd800 && v < 0xe000)) return -1;
        if (v < 0x20 || (v >= 0x7f && v < 0xa0)) return -1;
        n++;
    }
    return n;
}

static const struct { const char *word; int s; } intervals[] = { { "hourly", 3600 }, { "daily", DAY }, { "weekly", 7 * DAY }, { "manual", 0 } };
static int interval_of(const char *w) {
    for (size_t i = 0; w && i < sizeof intervals / sizeof *intervals; i++) if (!strcmp(w, intervals[i].word)) return intervals[i].s;
    return -1;
}
static const char *interval_word(int s) {
    for (size_t i = 0; i < sizeof intervals / sizeof *intervals; i++) if (s == intervals[i].s) return intervals[i].word;
    return "";                          /* bkj_text doesn't read it back, and gives nothing */
}

/* ---- memory ---- */

static void list_free(char **v, int n) {
    for (int i = 0; v && i < n; i++) free(v[i]);
    free(v);
}
static void src_free(BkjSource *s) { free(s->rel); free(s->path); free(s->uuid); free(s->sub); }
static void job_free(BkjJob *j) {
    for (int i = 0; i < j->nsrc; i++) src_free(&j->src[i]);
    free(j->src);
    list_free(j->excl, j->nexcl);
    for (int i = 0; i < j->ndests; i++) { list_free(j->d[i].incl, j->d[i].nincl); list_free(j->d[i].want, j->d[i].nwant); }
}
void bkj_free(BkjSet *s) {
    for (int i = 0; s->j && i < s->njobs; i++) job_free(&s->j[i]);
    free(s->j);
    memset(s, 0, sizeof *s);
}

/* ---- reading ---- */

/* a list of texts, each one ok. Never NULL when it is there: an empty list of marks isn't "everything" */
static int list_read(const JVal *a, int max, int (*ok)(const char *), char ***out, int *n, const char *bad, const char *many, char *err, size_t en) {
    if (!a || a->type != J_ARR) return refuse(err, en, "backup.badConfig");
    if (a->len > (size_t)max) return refuse(err, en, many);
    if (!(*out = calloc(a->len + 1, sizeof **out))) return refuse(err, en, "backup.badConfig");
    for (const JVal *e = a->kid; e; e = e->next) {
        if (e->type != J_STR || !ok(e->str)) return refuse(err, en, bad);
        if (!((*out)[*n] = strdup(e->str))) return refuse(err, en, "backup.badConfig");
        ++*n;
    }
    return 0;
}
static int bool_read(const JVal *o, const char *key, int *out);
/* an outside source (17.1) */
static int place_read(const JVal *e, int wire, BkjSource *s, char *err, size_t en) {
    const JVal *p = json_get(e, "path");
    const char *id = json_str(e, "uuid"), *sub = json_str(e, "sub");
    const JVal *n = json_get(e, "n");
    if (!n || n->type != J_NUM || n->num < (wire ? 1 : BKJ_PLACE) || n->num > BKJ_PLACE_MAX || n->num != (int)n->num) return refuse(err, en, "backup.badConfig");
    s->n = (int)n->num;
    if ((json_get(e, "empty") && bool_read(e, "empty", &s->empty)) || (!wire && json_get(e, "file") && bool_read(e, "file", &s->file))) return refuse(err, en, "backup.badConfig");
    if (p || !wire) {
        if (!p || p->type != J_STR || !path_ok(p->str)) return refuse(err, en, "backup.badPath");
        if (!(s->path = strdup(p->str))) return refuse(err, en, "backup.badConfig");
    }
    if (wire) return 0;                 /* the rest isn't the window's to say (bkj_fill) */
    if (!id || !uuid_ok(id) || !sub || !bk_rel_valid(sub)) return refuse(err, en, "backup.badConfig");
    s->uuid = strdup(id);
    s->sub = strdup(sub);
    return s->uuid && s->sub ? 0 : refuse(err, en, "backup.badConfig");
}
static int sources_read(const JVal *a, int wire, BkjJob *j, char *err, size_t en) {
    if (!a || a->type != J_ARR) return refuse(err, en, "backup.badConfig");
    if (a->len + (size_t)j->nsrc > BKJ_SOURCES) return refuse(err, en, "backup.tooManyJobs");
    if (!j->src && !(j->src = calloc(BKJ_SOURCES, sizeof *j->src))) return refuse(err, en, "backup.badConfig");
    for (const JVal *e = a->kid; e; e = e->next) {
        if (e->type == J_OBJ && !bkj_outside) return refuse(err, en, "backup.sourceOutside");
        if (e->type == J_OBJ) {
            BkjSource *s = &j->src[j->nsrc++];
            if (place_read(e, wire, s, err, en)) return -1;
            for (int i = 0; i < j->nsrc - 1; i++) if (j->src[i].n == s->n) return refuse(err, en, "backup.badConfig");
            continue;
        }
        if (e->type != J_STR) return refuse(err, en, "backup.badConfig");
        if (!bk_rel_valid(e->str) || within(e->str, BK_PLACES_DIR)) return refuse(err, en, "backup.badPath");
        if (!(j->src[j->nsrc].rel = strdup(e->str))) return refuse(err, en, "backup.badConfig");
        j->nsrc++;
    }
    return 0;
}
/* one of the home inside another, or twice, is dropped. (Not an outside one: inside the folder of another there may be a disk, or a Btrfs subvolume, which the walk of that
 * one never enters) */
static void sources_tidy(BkjJob *j) {
    char gone[BKJ_SOURCES] = "";
    int n = 0;
    for (int i = 0; i < j->nsrc; i++)
        for (int k = 0; k < j->nsrc && !gone[i]; k++)
            gone[i] = k != i && !gone[k] && j->src[i].rel && j->src[k].rel && within(j->src[i].rel, j->src[k].rel);
    for (int i = 0; i < j->nsrc; i++) {
        if (gone[i]) free(j->src[i].rel);
        else j->src[n++] = j->src[i];
    }
    memset(j->src + n, 0, (size_t)(j->nsrc - n) * sizeof *j->src);
    j->nsrc = n;
}
static int bool_read(const JVal *o, const char *key, int *out) {
    const JVal *v = json_get(o, key);
    if (!v || v->type != J_BOOL) return -1;
    *out = v->num != 0;
    return 0;
}
/* 0 and the id, "" when it may be missing and it is */
static int id_read(const JVal *o, int wire, char id[BKJ_ID]) {
    if (wire && !json_get(o, "id")) return 0;
    const char *s = json_str(o, "id");
    if (!id_ok(s)) return -1;
    memcpy(id, s, BKJ_ID);
    return 0;
}

static int dest_read(const JVal *o, int wire, const BkjJob *j, BkjDest *d, char *err, size_t en) {
    if (o->type != J_OBJ || id_read(o, wire, d->id) || bool_read(o, "encrypt", &d->encrypt)) return refuse(err, en, "backup.badConfig");
    if (!wire && (d->sealed = json_bool(o, "sealed", 0))) d->encrypt = 1;           /* (not the window's to say) */
    const char *p = json_str(o, "path");
    if (!p || !path_ok(p)) return refuse(err, en, "backup.badDest");
    memcpy(d->path, p, strlen(p) + 1);
    const char *id = wire ? NULL : json_str(o, "uuid"), *sub = wire ? NULL : json_str(o, "sub");
    if (!wire && (json_get(o, "uuid") || json_get(o, "sub"))) {         /* both, or none: without one of them the disk can't be told from the folder it leaves */
        if (!id || !uuid_ok(id) || !sub || !bk_rel_valid(sub)) return refuse(err, en, "backup.badConfig");
        memcpy(d->uuid, id, strlen(id) + 1);
        memcpy(d->sub, sub, strlen(sub) + 1);
    }
    const JVal *f = json_get(o, "folder");
    if (f && (f->type != J_STR || (f->str[0] && !bkj_folder_ok(f->str)))) return refuse(err, en, "backup.badConfig");
    if (f) memcpy(d->folder, f->str, strlen(f->str) + 1);
    const JVal *k = json_get(o, "keys");                    /* only encrypted ones have it, and a folder is of one kind */
    if (k && (k->type != J_STR || !keys_ok(k->str) || !d->encrypt)) return refuse(err, en, "backup.badConfig");
    if (k) memcpy(d->keys, k->str, sizeof d->keys);
    if (d->folder[0] && bkj_is_v2(d->folder) != !!k) return refuse(err, en, "backup.badConfig");
    if (json_get(o, "restoreOnly") && bool_read(o, "restoreOnly", &d->only)) return refuse(err, en, "backup.badConfig");     /* never taken for one that can be written in */
    if (d->only && !d->folder[0]) return refuse(err, en, "backup.badConfig");
    const char *from = wire || !f || !f->str[0] ? NULL : json_str(o, "from");
    if (from && bk_id_valid(from)) memcpy(d->from, from, strlen(from) + 1);

    const JVal *at = json_get(o, "at");
    d->interval = interval_of(json_str(o, "interval"));
    d->at = -1;
    if (d->interval < 0 || !at || (at->type != J_NULL && at->type != J_STR)) return refuse(err, en, "backup.badSchedule");
    if (at->type == J_STR) {
        const char *t = at->str;
        if (d->interval < DAY || strlen(t) != 5 || strspn(t, "0123456789") != 2 || t[2] != ':' || strspn(t + 3, "0123456789") != 2) return refuse(err, en, "backup.badSchedule");
        int h = (t[0] - '0') * 10 + t[1] - '0', m = (t[3] - '0') * 10 + t[4] - '0';
        if (h > 23 || m > 59) return refuse(err, en, "backup.badSchedule");
        d->at = h * 60 + m;
    }

    if (d->only && d->interval) { if (wire) return refuse(err, en, "backup.restoreOnly"); d->interval = 0; d->at = -1; }
    const JVal *in = json_get(o, "include");
    if (!in) return refuse(err, en, "backup.badConfig");
    if (in->type == J_NULL) return 0;
    if (list_read(in, BKJ_MARKS, bk_rel_valid, &d->incl, &d->nincl, "backup.badPath", "backup.tooManyJobs", err, en)) return -1;
    if (wire && !d->nincl && !d->id[0]) return refuse(err, en, "backup.badConfig");
    int all = 0, outside = 0;
    for (int k = 0; k < j->nsrc; k++) outside |= !j->src[k].rel;
    for (int i = 0; i < d->nincl; i++) {
        int under = 0;
        for (int k = 0; k < j->nsrc && !under; k++) under = bkj_covers(&j->src[k], d->incl[i]);
        /* in the file it only does nothing: the source it was under may be one that is still being checked */
        if (wire && !under) return refuse(err, en, "backup.badPath");
        all |= under && !d->incl[i][0];
    }
    if (all && !outside) { list_free(d->incl, d->nincl); d->incl = NULL; d->nincl = 0; }          /* the whole home, of the whole home (and of nothing else: "everything" is also each place) */
    return 0;
}

static int job_read(const JVal *o, int wire, BkjJob *j, char *err, size_t en) {
    static const char *const icons[] = { "home", "code", "pictures" };
    if (o->type != J_OBJ || id_read(o, wire, j->id)) return refuse(err, en, "backup.badConfig");
    const char *name = json_str(o, "name"), *icon = json_str(o, "icon");
    int n = name ? name_len(name) : -1;
    if (n < 0 || n > BKJ_NAME) return refuse(err, en, "backup.badName");
    memcpy(j->name, name, strlen(name) + 1);
    snprintf(j->icon, sizeof j->icon, "folder");
    for (size_t i = 0; icon && i < sizeof icons / sizeof *icons; i++) if (!strcmp(icon, icons[i])) snprintf(j->icon, sizeof j->icon, "%s", icon);

    const JVal *more = wire ? json_get(o, "pending") : NULL;
    if (sources_read(json_get(o, "sources"), wire, j, err, en) || (more && sources_read(more, wire, j, err, en))) return -1;
    /* one without any copies nothing (bkj_effective). It isn't saved like that, and if it is there, it isn't the others' end */
    if (wire && !j->nsrc) return refuse(err, en, "backup.badConfig");
    sources_tidy(j);
    if (list_read(json_get(o, "exclude"), BKJ_EXCLUDES, excl_ok, &j->excl, &j->nexcl, "backup.badExclusion", "backup.tooManyExclusions", err, en)) return -1;

    const JVal *ds = json_get(o, "dests");
    if (!ds || ds->type != J_ARR) return refuse(err, en, "backup.badConfig");
    if (ds->len > BKJ_DESTS) return refuse(err, en, "backup.tooManyJobs");
    for (const JVal *e = ds->kid; e; e = e->next) {
        BkjDest *d = &j->d[j->ndests++];
        if (dest_read(e, wire, j, d, err, en)) return -1;
        /* only for who chooses it: two names of one folder can't be told from here, so in the file it isn't damage */
        for (int i = 0; wire && i < j->ndests - 1; i++) if (bkj_same(&j->d[i], d)) return refuse(err, en, "backup.destTwice");
    }
    return 0;
}

/* the new job that is the first one (16.1): the first that covers the home, when no job has its id. Or -1 */
static int first_new(const BkjSet *s) {
    int k = -1;
    for (int i = 0; i < s->njobs; i++) {
        if (!strcmp(s->j[i].id, BKJ_FIRST)) return -1;
        if (k < 0 && !s->j[i].id[0] && whole_home(&s->j[i])) k = i;
    }
    return k;
}
static int ids_once(const BkjSet *s) {
    const char *seen[BKJ_JOBS * BKJ_DESTS];
    int n = 0;
    for (int i = 0; i < s->njobs; i++) {
        for (int k = 0; k < i; k++) if (s->j[i].id[0] && !strcmp(s->j[i].id, s->j[k].id)) return 0;
        for (int q = 0; q < s->j[i].ndests; q++) {
            const char *id = s->j[i].d[q].id;
            for (int k = 0; k < n; k++) if (id[0] && !strcmp(id, seen[k])) return 0;
            seen[n++] = id;
        }
    }
    return 1;
}

static char *text_of(const BkjSet *s, size_t *len);

static int set_read(const JVal *o, int wire, BkjSet *s, char *err, size_t en) {
    if (!o || o->type != J_OBJ) return refuse(err, en, "backup.badConfig");
    const JVal *v = json_get(o, "version"), *r = json_get(o, "rev"), *jobs = json_get(o, "jobs");
    if (v || !wire) {                   /* before anything else: what a newer version has may not be as it is here */
        if (!v || v->type != J_NUM || v->num < 1) return refuse(err, en, "backup.badConfig");
        if (v->num >= BKJ_VERSION + 1) { refuse(err, en, "backup.badConfig"); return -2; }
        if (v->num != BKJ_VERSION) return refuse(err, en, "backup.badConfig");
    }
    s->version = BKJ_VERSION;
    if (!r || r->type != J_NUM || r->num < 0 || (wire && r->num > INT_MAX)) return refuse(err, en, "backup.badConfig");
    s->rev = !wire && r->num > REV_MAX ? 1 : (int)r->num;
    if ((wire || r->num <= REV_MAX) && s->rev != r->num) return refuse(err, en, "backup.badConfig");
    if (bool_read(o, "pauseOnBattery", &s->battery) || bool_read(o, "off", &s->off) || !jobs || jobs->type != J_ARR) return refuse(err, en, "backup.badConfig");
    if (jobs->len > BKJ_JOBS) return refuse(err, en, "backup.tooManyJobs");
    if (!(s->j = calloc(jobs->len ? jobs->len : 1, sizeof *s->j))) return refuse(err, en, "backup.badConfig");
    for (const JVal *e = jobs->kid; e; e = e->next) if (job_read(e, wire, &s->j[s->njobs++], err, en)) return -1;
    if (!ids_once(s)) return refuse(err, en, "backup.badConfig");
    int first = first_new(s);
    for (int i = 0; i < s->njobs; i++)  /* only the first job may be without a name: the window has its own word for it */
        if (!s->j[i].name[0] && i != first && strcmp(s->j[i].id, BKJ_FIRST)) return refuse(err, en, "backup.badName");
    if (wire) {
        size_t len = 0;
        char *t = text_of(s, &len);
        free(t);
        if (!t || len > BKJ_TEXT - WIRE_ROOM) return refuse(err, en, "backup.configTooLarge");
    }
    return 0;
}

int bkj_parse(const char *text, size_t n, int wire, BkjSet *out, char *err, size_t en) {
    JDoc d;
    memset(out, 0, sizeof *out);
    if (n > BKJ_TEXT) return refuse(err, en, "backup.configTooLarge");
    if (!text || json_parse(text, n, &d, NULL, 0)) return refuse(err, en, "backup.badConfig");
    int r = set_read(d.root, wire, out, err, en);
    json_free(&d);
    if (r) bkj_free(out);
    return r;
}

/* ---- writing ---- */

typedef struct { char *s; size_t n, cap; int bad; } Out;
static char *room(Out *o, size_t more) {
    if (!o->bad && o->n + more + 1 > o->cap) {
        size_t cap = (o->n + more + 1) * 2;
        char *s = realloc(o->s, cap);
        if (s) { o->s = s; o->cap = cap; } else o->bad = 1;
    }
    return o->bad ? NULL : o->s + o->n;
}
static void put(Out *o, const char *t) {
    size_t n = strlen(t);
    char *p = room(o, n);
    if (p) { memcpy(p, t, n + 1); o->n += n; }
}
static void quoted(Out *o, const char *t) {
    size_t most = strlen(t) * 6 + 3;    /* json_quote leaves out what doesn't fit, and says nothing */
    char *p = room(o, most);
    if (p) o->n += json_quote(p, most, t);
}
static void number(Out *o, int v) { char b[16]; snprintf(b, sizeof b, "%d", v); put(o, b); }
static void quoted_list(Out *o, char *const *v, int n) {
    put(o, "[");
    for (int i = 0; i < n; i++) { if (i) put(o, ", "); quoted(o, v[i]); }
    put(o, "]");
}
static char *out_end(Out *o, size_t *len) {
    if (o->bad) { free(o->s); return NULL; }
    if (len) *len = o->n;
    return o->s;
}
static const char *yes(int v) { return v ? "true" : "false"; }

static char *text_of(const BkjSet *s, size_t *len) {
    Out o = { 0 };
    put(&o, "{\n  \"version\": 1,\n  \"rev\": "); number(&o, s->rev);
    put(&o, ",\n  \"pauseOnBattery\": "); put(&o, yes(s->battery));
    put(&o, ",\n  \"off\": "); put(&o, yes(s->off));
    put(&o, ",\n  \"jobs\": [");
    for (int i = 0; i < s->njobs; i++) {
        const BkjJob *j = &s->j[i];
        put(&o, i ? ",\n    { \"id\": " : "\n    { \"id\": "); quoted(&o, j->id);
        put(&o, ", \"name\": "); quoted(&o, j->name);
        put(&o, ", \"icon\": "); quoted(&o, j->icon);
        put(&o, ",\n      \"sources\": [");
        for (int k = 0; k < j->nsrc; k++) {
            const BkjSource *q = &j->src[k];
            if (k) put(&o, ", ");
            if (q->rel) { quoted(&o, q->rel); continue; }
            /* (one that nobody looked at yet isn't taken for a good file: bkj_text reads it back) */
            put(&o, "\n        { \"n\": "); number(&o, q->n);
            put(&o, ", \"path\": "); quoted(&o, q->path ? q->path : "");
            put(&o, ", \"uuid\": "); quoted(&o, q->uuid ? q->uuid : "");
            put(&o, ", \"sub\": "); quoted(&o, q->sub ? q->sub : "");
            if (q->file) put(&o, ", \"file\": true");
            put(&o, q->empty ? ", \"empty\": true }" : " }");
        }
        put(&o, "],\n      \"exclude\": "); quoted_list(&o, j->excl, j->nexcl);
        put(&o, ",\n      \"dests\": [");
        for (int k = 0; k < j->ndests; k++) {
            const BkjDest *d = &j->d[k];
            char at[16];
            put(&o, k ? ",\n        { \"id\": " : "\n        { \"id\": "); quoted(&o, d->id);
            put(&o, ", \"path\": "); quoted(&o, d->path);
            if (d->uuid[0]) { put(&o, ", \"uuid\": "); quoted(&o, d->uuid); put(&o, ", \"sub\": "); quoted(&o, d->sub); }
            if (d->folder[0]) { put(&o, ", \"folder\": "); quoted(&o, d->folder); }
            if (d->folder[0] && d->from[0]) { put(&o, ", \"from\": "); quoted(&o, d->from); }
            if (d->keys[0]) { put(&o, ", \"keys\": "); quoted(&o, d->keys); }
            if (d->only) put(&o, ", \"restoreOnly\": true");
            put(&o, ", \"include\": ");
            if (d->incl) quoted_list(&o, d->incl, d->nincl); else put(&o, "null");
            put(&o, ", \"interval\": "); quoted(&o, interval_word(d->interval));
            snprintf(at, sizeof at, d->at < 0 ? "null" : "\"%02d:%02d\"", d->at / 60, d->at % 60);
            put(&o, ", \"at\": "); put(&o, at);
            put(&o, ", \"encrypt\": "); put(&o, yes(d->encrypt)); put(&o, d->sealed ? ", \"sealed\": true }" : " }");
        }
        put(&o, "] }");
    }
    put(&o, "]\n}\n");
    return out_end(&o, len);
}

char *bkj_text(const BkjSet *s) {
    size_t n = 0;
    char *t = text_of(s, &n);
    BkjSet again;
    if (t && bkj_parse(t, n, 0, &again, NULL, 0)) { free(t); return NULL; }
    if (t) bkj_free(&again);
    return t;
}

/* ---- ids ---- */

static BkjJob *job_by(const BkjSet *s, const char *id) {
    for (int i = 0; s && i < s->njobs; i++) if (!strcmp(s->j[i].id, id)) return &s->j[i];
    return NULL;
}
static int id_used(const BkjSet *s, const char *id) {
    if (job_by(s, id)) return 1;
    for (int i = 0; s && i < s->njobs; i++) for (int k = 0; k < s->j[i].ndests; k++) if (!strcmp(s->j[i].d[k].id, id)) return 1;
    return 0;
}
static int id_new(const BkjSet *s, const BkjSet *old, char id[BKJ_ID]) {
    for (int i = 0; i < 100; i++) {
        uint32_t r;
        char t[BKJ_ID];
        if (getrandom(&r, sizeof r, 0) != (ssize_t)sizeof r) continue;
        snprintf(t, sizeof t, "%08x", r);
        if (!strcmp(t, BKJ_FIRST) || id_used(s, t) || id_used(old, t)) continue;
        memcpy(id, t, BKJ_ID);
        return 0;
    }
    return -1;
}

int bkj_ids(BkjSet *s, const BkjSet *old) {
    for (int i = 0; i < s->njobs; i++) {
        const BkjJob *j = &s->j[i], *was = j->id[0] ? job_by(old, j->id) : NULL;
        if (j->id[0] && !was) return -1;
        for (int k = 0; k < j->ndests; k++) {       /* a destination is of its job: its backups are in that job's folder */
            int there = !j->d[k].id[0];
            for (int q = 0; was && q < was->ndests && !there; q++) there = !strcmp(was->d[q].id, j->d[k].id);
            if (!there) return -1;
        }
    }
    int first = first_new(s);
    if (first >= 0) memcpy(s->j[first].id, BKJ_FIRST, BKJ_ID);
    for (int i = 0; i < s->njobs; i++) {
        if (!s->j[i].id[0] && id_new(s, old, s->j[i].id)) return -1;
        for (int k = 0; k < s->j[i].ndests; k++) if (!s->j[i].d[k].id[0] && id_new(s, old, s->j[i].d[k].id)) return -1;
    }
    return 0;
}

/* ---- what isn't in the home ---- */

int bkj_place_set(BkjSource *s, const char *path, const char *uuid, const char *sub, int file) {
    char *p = strdup(path), *u = strdup(uuid), *b = strdup(sub);
    if (!p || !u || !b || !path_ok(p) || !uuid_ok(u) || !bk_rel_valid(b)) { free(p); free(u); free(b); return -1; }
    free(s->path); free(s->uuid); free(s->sub);
    s->path = p; s->uuid = u; s->sub = b;
    s->file = file != 0;
    return 0;
}
int bkj_place_find(const BkjJob *j, const char *uuid, const char *sub) {
    for (int i = 0; i < j->nsrc; i++) if (j->src[i].uuid && j->src[i].sub && !strcmp(j->src[i].uuid, uuid) && !strcmp(j->src[i].sub, sub)) return i;
    return -1;
}
/* a number that neither has: s's new ones too, whose own are under BKJ_PLACE until then. 0: there is no randomness */
static int place_new(const BkjSet *s, const BkjSet *old) {
    for (int t = 0; t < 100; t++) {
        uint32_t r;
        int n, used = 0;
        if (getrandom(&r, sizeof r, 0) != (ssize_t)sizeof r) continue;
        n = BKJ_PLACE + (int)(r % (BKJ_PLACE_MAX - BKJ_PLACE + 1));
        for (int q = 0; q < 2; q++) { const BkjSet *v = q ? old : s; for (int i = 0; v && i < v->njobs; i++) for (int k = 0; k < v->j[i].nsrc; k++) used |= v->j[i].src[k].n == n; }
        if (!used) return n;
    }
    return 0;
}
/* the paths of v that are in the place `from` are in `to`. -1: no memory */
static int renumber(char **v, int n, int from, int to) {
    char a[32], b[32];
    bk_place_rel(from, a);
    bk_place_rel(to, b);
    for (int i = 0; i < n; i++) {
        if (!within(v[i], a)) continue;
        size_t was = strlen(a), len = strlen(v[i]) - was + strlen(b) + 1;
        char *t = malloc(len);
        if (!t) return -1;
        snprintf(t, len, "%s%s", b, v[i] + was);
        free(v[i]);
        v[i] = t;
    }
    return 0;
}
int bkj_fill(BkjSet *s, const BkjSet *old, char *err, size_t en) {
    for (int i = 0; i < s->njobs; i++) {
        BkjJob *j = &s->j[i];
        const BkjJob *was = j->id[0] ? job_by(old, j->id) : NULL;
        for (int k = 0; k < j->nsrc; k++) {
            BkjSource *q = &j->src[k];
            const BkjSource *o = NULL;
            if (q->rel) continue;
            if (q->n < BKJ_PLACE) {
                int n = q->path ? place_new(s, old) : 0, bad = !n || renumber(j->excl, j->nexcl, q->n, n);
                for (int d = 0; d < j->ndests && !bad; d++) bad = renumber(j->d[d].incl, j->d[d].nincl, q->n, n);
                if (bad) return refuse(err, en, "backup.badConfig");
                q->n = n;
                continue;
            }
            for (int m = 0; was && m < was->nsrc && !o; m++) if (!was->src[m].rel && was->src[m].n == q->n) o = &was->src[m];
            if (!o || (o->uuid ? bkj_place_set(q, o->path, o->uuid, o->sub, o->file) : !q->path)) return refuse(err, en, "backup.badConfig");
        }
        for (int k = 0; k < j->ndests; k++) {
            BkjDest *d = &j->d[k];
            d->uuid[0] = d->sub[0] = 0;
            for (int m = 0; was && d->id[0] && m < was->ndests; m++) if (!strcmp(was->d[m].id, d->id) && !strcmp(was->d[m].path, d->path)) {
                memcpy(d->uuid, was->d[m].uuid, sizeof d->uuid);
                memcpy(d->sub, was->d[m].sub, sizeof d->sub);
            }
        }
        /* (the numbers are longer than the window's) */
        for (int k = 0; k < j->nexcl; k++) if (!excl_ok(j->excl[k])) return refuse(err, en, "backup.badExclusion");
        for (int k = 0; k < j->ndests; k++) for (int m = 0; m < j->d[k].nincl; m++) if (!bk_rel_valid(j->d[k].incl[m])) return refuse(err, en, "backup.badPath");
    }
    return 0;
}

/* ---- backup.json, an older LordOS's ---- */

typedef struct { char dest[PATH_MAX]; int interval, battery, encrypt, nexcl, ours, off; char **excl; } Old;

/* As those versions read it (backup.c parse_config), but for "dest": "", which they write and then refuse, and with it all the
 * rest: they start again without schedule and exclusions, and those are in the file */
static int old_read(const char *text, size_t n, Old *o) {
    JDoc d;
    memset(o, 0, sizeof *o);
    o->interval = 3600;
    if (!text || json_parse(text, n, &d, NULL, 0)) return -1;
    const char *dest = json_str(d.root, "dest"), *iv = json_str(d.root, "interval");
    const JVal *ex = json_get(d.root, "exclude");
    int r = d.root->type == J_OBJ && (!dest || !dest[0] || path_ok(dest)) && (!iv || interval_of(iv) >= 0) ? 0 : -1;
    if (!r && dest) memcpy(o->dest, dest, strlen(dest) + 1);
    if (!r && iv) o->interval = interval_of(iv);
    o->battery = json_bool(d.root, "pauseOnBattery", 1);
    o->encrypt = json_bool(d.root, "encrypt", 0);
    o->ours = json_get(d.root, "jobs") != NULL;
    /* "manual" because Backups is off: what it is when it isn't, in words those versions don't know, and drop when they write */
    if (!r && o->ours && json_bool(d.root, "off", 0)) {
        const char *ev = json_str(d.root, "every");
        o->off = 1;
        if (ev && interval_of(ev) >= 0) o->interval = interval_of(ev);
    }
    if (!r && ex && ex->type == J_ARR) r = list_read(ex, BKJ_EXCLUDES, excl_ok, &o->excl, &o->nexcl, "", "", NULL, 0);
    json_free(&d);
    if (r) { list_free(o->excl, o->nexcl); memset(o, 0, sizeof *o); }
    return r;
}

/* what an older LordOS is told; excl is s's own */
static void old_of(const BkjSet *s, Old *o) {
    const BkjJob *j = job_by(s, BKJ_FIRST);
    const BkjDest *d = j && j->ndests ? &j->d[0] : NULL;
    memset(o, 0, sizeof *o);
    o->battery = s->battery;
    o->interval = s->off ? 0 : d ? d->interval : 3600;          /* off: nothing starts by itself there either */
    if (j) { o->excl = j->excl; o->nexcl = j->nexcl; }
    if (!d) return;
    o->encrypt = d->encrypt;
    if (whole_home(j) && !d->incl && !d->uuid[0] && !d->folder[0] && !d->keys[0] && !d->only) memcpy(o->dest, d->path, strlen(d->path) + 1);
}

char *bkj_old_text(const BkjSet *s) {
    Old w;
    Out o = { 0 };
    old_of(s, &w);
    put(&o, "{\n");
    /* none: it isn't written. With "" those versions refuse the whole file, and save it again without the exclusions */
    if (w.dest[0]) { put(&o, "  \"dest\": "); quoted(&o, w.dest); put(&o, ",\n"); }
    put(&o, "  \"interval\": "); quoted(&o, interval_word(w.interval));
    put(&o, ",\n  \"pauseOnBattery\": "); put(&o, yes(w.battery));
    put(&o, ",\n  \"encrypt\": "); put(&o, yes(w.encrypt));
    put(&o, ",\n  \"exclude\": "); quoted_list(&o, w.excl, w.nexcl);
    put(&o, ",\n  \"jobs\": "); number(&o, s->rev);
    if (s->off) {
        const BkjJob *j = job_by(s, BKJ_FIRST);
        put(&o, ",\n  \"off\": true");
        if (j && j->ndests) { put(&o, ",\n  \"every\": "); quoted(&o, interval_word(j->d[0].interval)); }
    }
    put(&o, "\n}\n");
    return out_end(&o, NULL);
}

/* the first job, made at the start of the list: all of the home, without a destination. NULL: no memory */
static BkjJob *first_make(BkjSet *s) {
    BkjJob *v = realloc(s->j, (size_t)(s->njobs + 1) * sizeof *v);
    if (!v) return NULL;
    s->j = v;
    BkjSource *src = calloc(BKJ_SOURCES, sizeof *src);
    if (!src || !(src[0].rel = strdup(""))) { free(src); return NULL; }
    memmove(v + 1, v, (size_t)s->njobs * sizeof *v);
    memset(v, 0, sizeof *v);
    memcpy(v->id, BKJ_FIRST, BKJ_ID);
    snprintf(v->icon, sizeof v->icon, "home");
    v->src = src;
    v->nsrc = 1;
    s->njobs++;
    return v;
}

int bkj_from_old(const char *backup_json, size_t n, BkjSet *out) {
    Old o;
    memset(out, 0, sizeof *out);
    if (old_read(backup_json, n, &o)) return -1;
    out->version = BKJ_VERSION;
    out->battery = o.battery;
    out->off = o.off;
    BkjJob *j = first_make(out);
    if (!j) { list_free(o.excl, o.nexcl); return -1; }
    j->excl = o.excl;
    j->nexcl = o.nexcl;
    if (o.dest[0]) {
        BkjDest *d = &j->d[0];
        memcpy(d->path, o.dest, sizeof d->path);
        d->interval = o.interval;
        d->at = -1;
        d->encrypt = o.encrypt;
        if (id_new(out, NULL, d->id)) { bkj_free(out); return -1; }
        j->ndests = 1;
    }
    return 0;
}

static int set_int(int *v, int to) { int was = *v; *v = to; return was != to; }
static int set_interval(BkjDest *d, int s) {
    if (s < DAY) d->at = -1;
    return set_int(&d->interval, s);
}
static void dest_to_front(BkjJob *j, int k) {
    BkjDest d = j->d[k];
    memmove(&j->d[1], &j->d[0], (size_t)k * sizeof d);
    j->d[0] = d;
}

/* Another destination was chosen there. It is done so that doing it again changes nothing: between the two files' writes the
 * power may go, and then it is done again. had: the one that was changed for it, which that LordOS knew */
static int adopt_dest(BkjSet *s, BkjJob *j, const Old *o, int had) {
    int k = 0, changed = 0, keep = s->off && !o->interval;      /* by hand only because Backups was off */
    while (k < j->ndests && (strcmp(j->d[k].path, o->dest) || j->d[k].folder[0] || j->d[k].keys[0])) k++;       /* (that LordOS writes in its own folder) */
    if (k < j->ndests) {                /* one that the job has already: with its marks and its id */
        if (had && k) {
            list_free(j->d[0].incl, j->d[0].nincl);
            memmove(&j->d[0], &j->d[1], (size_t)--j->ndests * sizeof j->d[0]);
            k--;
            changed = 1;
        }
        if (k) { dest_to_front(j, k); changed = 1; }
        if (o->encrypt) changed |= set_int(&j->d[0].encrypt, 1);
        if (!keep) changed |= set_interval(&j->d[0], o->interval);
    } else {
        BkjDest d = { .at = -1, .interval = 3600, .encrypt = o->encrypt };
        if (!had && j->ndests == BKJ_DESTS) return 0;           /* no room: never instead of one that LordOS didn't know */
        if (had) { d.interval = j->d[0].interval; d.at = j->d[0].at; }
        if (!keep) set_interval(&d, o->interval);
        memcpy(d.path, o->dest, sizeof d.path);
        if (id_new(s, NULL, d.id)) return 0;
        if (!had) { memmove(&j->d[1], &j->d[0], (size_t)j->ndests * sizeof d); j->ndests++; }
        j->d[0] = d;                    /* (had: its incl is NULL, or that LordOS wouldn't have known it) */
        changed = 1;
    }
    if (o->interval) changed |= set_int(&s->off, 0);
    return changed;
}

int bkj_adopt(BkjSet *s, const char *backup_json, size_t n) {
    Old o, w;
    if (old_read(backup_json, n, &o)) return -1;
    if (o.ours) { list_free(o.excl, o.nexcl); return 0; }
    old_of(s, &w);
    int none = !o.dest[0], changed = 0;
    int excl = o.nexcl != w.nexcl;
    for (int i = 0; i < o.nexcl && !excl; i++) excl = strcmp(o.excl[i], w.excl[i]) != 0;
    /* Without a destination those versions forget all the rest at each start (old_read): what is as in a new LordOS says nothing
     * then, and nobody's exclusions go for it */
    if (none && !o.nexcl) excl = 0;

    BkjJob *j = job_by(s, BKJ_FIRST);
    if (!j && (!none || excl) && s->njobs < BKJ_JOBS) {
        if (!(j = first_make(s))) { list_free(o.excl, o.nexcl); return -1; }
        changed = 1;
    }
    if (o.battery != w.battery && !(none && o.battery)) { s->battery = o.battery; changed = 1; }
    BkjDest *d = j && j->ndests ? &j->d[0] : NULL;
    if (j && !none && strcmp(o.dest, w.dest)) changed |= adopt_dest(s, j, &o, w.dest[0] != 0);
    else if (d && !none) {
        if (o.interval != w.interval) { changed |= set_interval(d, o.interval); if (o.interval) changed |= set_int(&s->off, 0); }
        if (o.encrypt) changed |= set_int(&d->encrypt, 1);      /* never the other way: what was to be encrypted stays so */
    } else if (d && w.dest[0]) changed |= set_interval(d, 0);   /* "Stop using": it stays, by hand. Taken out, a second time would take the next one */
    else if (d && o.interval != w.interval && o.interval != 3600) changed |= set_interval(d, o.interval);
    if (j && excl) {
        list_free(j->excl, j->nexcl);
        j->excl = o.excl;
        j->nexcl = o.nexcl;
        return 1;
    }
    list_free(o.excl, o.nexcl);
    return changed;
}

/* ---- the start ---- */

int bkj_start(const char *jobs, size_t jn, const char *old, size_t on, BkjSet *out, int *settings) {
    int r = jobs ? bkj_parse(jobs, jn, 0, out, NULL, 0) : -1, todo = 0;
    *settings = BKJ_OK;
    if (!r) {
        if (old && bkj_adopt(out, old, on) > 0) { out->rev++; todo = BKJ_WRITE_JOBS; }
    } else {
        *settings = r == -2 ? BKJ_NEWER : jobs ? BKJ_DAMAGED : BKJ_OK;
        if (jobs) todo |= BKJ_KEEP_JOBS;
        if (!old || bkj_from_old(old, on, out)) {
            if (old) { todo |= BKJ_KEEP_OLD; if (*settings == BKJ_OK) *settings = BKJ_DAMAGED; }
            if (bkj_from_old("{}", 2, out)) return -1;
        }
        if (*settings == BKJ_NEWER) return 0;                   /* neither file is ours to write */
        out->rev = 1;
        todo |= BKJ_WRITE_JOBS;
    }
    char *t = bkj_old_text(out);
    if (!t) { bkj_free(out); return -1; }
    if (!old || strlen(t) != on || memcmp(t, old, on)) todo |= BKJ_WRITE_OLD;
    free(t);
    return todo;
}

/* ---- for whoever runs them ---- */

int bkj_folder(const BkjJob *j, const char *host, const char *user, char *out, size_t n) {
    int first = !strcmp(j->id, BKJ_FIRST), r = -1;
    if (n) out[0] = 0;
    /* a job without an id has no folder: never the first one's instead */
    if (id_ok(j->id) && !strpbrk(host, "/~") && !strpbrk(user, "/~")) r = snprintf(out, n, "%s-%s%s%s", host, user, first ? "" : "~", first ? "" : j->id);
    if (r >= 0 && (size_t)r < n) return 0;
    if (n) out[0] = 0;
    return -1;
}

/* one more, but for what is excluded, and never one inside another */
static void add(const char **v, int *n, const BkjJob *j, const char *rel) {
    int k = 0;
    for (int i = 0; i < j->nexcl; i++) if (within(rel, j->excl[i])) return;
    for (int i = 0; i < *n; i++) if (covers(v[i], rel)) return;
    for (int i = 0; i < *n; i++) if (!covers(rel, v[i])) v[k++] = v[i];
    v[k++] = rel;
    *n = k;
}
int bkj_effective(const BkjJob *j, const BkjDest *d, const char ***incl, int *n) {
    size_t most = (size_t)(j->nsrc + d->nincl + 1);
    const char **v = calloc(1, most * sizeof *v + (size_t)j->nsrc * 32);     /* the paths of the places are after the list */
    char (*at)[32] = v ? (char (*)[32])(v + most) : NULL;
    int k = 0, out = 0;
    *incl = NULL;
    *n = 0;
    if (!v) return -1;
    for (int i = 0; i < j->nsrc; i++) {
        const char *s = bkj_at(&j->src[i], at[i]);
        out |= !j->src[i].rel;
        if (!d->incl) add(v, &k, j, s);
        for (int m = 0; m < d->nincl; m++) {
            if (covers(s, d->incl[m])) add(v, &k, j, d->incl[m]);
            else if (covers(d->incl[m], s)) add(v, &k, j, s);
        }
    }
    if (!k) { free(v); return -1; }
    int home = 0;
    for (int i = 0; i < k; i++) home |= !v[i][0];
    if (home && (!out || !d->incl)) { free(v); return 0; }      /* all of it, and every place that there is */
    *incl = v;
    *n = k;
    return 0;
}

/* the first time after t when the local clock says at (minutes). A day whose clock jumps over it: when it jumps */
static time_t at_after(time_t t, int at) {
    struct tm a, b;
    t += 60 - t % 60;
    if (!localtime_r(&t, &a)) return t + DAY;
    time_t u = t + (at - (a.tm_hour * 60 + a.tm_min) + 1440) % 1440 * 60;
    if (!localtime_r(&u, &b) || a.tm_gmtoff == b.tm_gmtoff) return u;
    time_t lo = t, hi = u, v = u + a.tm_gmtoff - b.tm_gmtoff;   /* the clock changes between them, at hi */
    while (hi - lo > 1) {
        time_t mid = lo + (hi - lo) / 2;
        struct tm c;
        if (localtime_r(&mid, &c) && c.tm_gmtoff == a.tm_gmtoff) lo = mid; else hi = mid;
    }
    return v < hi ? hi : v;
}
/* the same, but in a day that has that time twice only the first one counts: a backup that began then and ended after the clock
 * went back isn't made again an hour later */
static time_t next_at(time_t t, int at) {
    time_t u = at_after(t, at), before = u - 3 * 3600;
    struct tm a, b;
    if (localtime_r(&before, &a) && localtime_r(&u, &b) && a.tm_gmtoff > b.tm_gmtoff) {
        time_t once = u - (a.tm_gmtoff - b.tm_gmtoff);
        if (localtime_r(&once, &b) && b.tm_gmtoff == a.tm_gmtoff) return at_after(u, at);
    }
    return u;
}

time_t bkj_due(int interval, int at, time_t last_ok, time_t last_try, int failed, int nodest, time_t started, time_t now) {
    if (interval <= 0) return 0;
    /* a time that hasn't come yet is of a clock that was wrong: waiting for it could be years */
    if (last_try < 0 || last_try > now) last_try = 0;
    if (last_ok > now) last_ok = last_try;
    if (started > now) started = 0;
    time_t due = now;
    if (last_ok > 0 && interval >= DAY && at >= 0 && at < 1440) due = next_at(interval == DAY ? last_ok : last_ok + interval - DAY / 2, at);
    else if (last_ok > 0) due = last_ok + interval;
    if (failed && last_try && due < last_try + 900) due = last_try + 900;
    if (nodest && last_try && due < last_try + 300) due = last_try + 300;
    if (started > 0 && due < started + 300) due = started + 300;
    return due > 0 ? due : 1;
}
