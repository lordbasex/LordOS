/* backup_jobs_test.c — the settings of Backups' jobs (src/backup/jobs.c, samedisk.c; docs/BACKUP-JOBS.md 16.2, 16.6 row B).
 *
 * Losing these settings is losing backups, so: every text that is refused and with which code, each limit and one more, the two files
 * cut between their writes, an older LordOS in between (its own reader and writer, copied here from v0.8.10.4), when each one is due
 * over two years of clock changes, and texts made and broken at random.   ./build/backup-jobs-test [rounds]
 *
 * Its folders are in a new one under /tmp, which it removes. Nothing of the person's is read. */
#include "../src/backup/engine.h"
#include "../src/backup/jobs.h"
#include "../src/errcode.h"
#include "../src/sec/json.h"

#include <fcntl.h>
#include <sched.h>
#include <stdint.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/wait.h>
#include <unistd.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { if (++fails < 60) { fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } } while (0)

/* the job's exclusions and LordOS's own (backup.c default_excl) fit in a run */
_Static_assert(BKJ_EXCLUDES == 56 && BKJ_EXCLUDES < BK_MAX_EXCL, "a job's exclusions fit in the engine");
_Static_assert(sizeof BKJ_FIRST == BKJ_ID, "the first job's id is one");

static uint64_t seed = 0x316;
static unsigned rnd(unsigned n) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return (unsigned)((seed >> 11) % n); }

__attribute__((format(printf, 1, 2)))
static char *fmt(const char *f, ...) {
    char *s = NULL;
    va_list ap;
    va_start(ap, f);
    if (vasprintf(&s, f, ap) < 0) abort();
    va_end(ap);
    return s;
}

/* ================= an older LordOS: v0.8.10.4-beta's server/src/backup/backup.c, as it is ================= */

typedef struct { char dest[PATH_MAX]; int interval, battery_pause, encrypt, nexcl; char excl[64][256]; } Config;     /* (BK_MAX_EXCL was 64 there) */

static int parse_config(const char *text, size_t len, Config *c, char *err, size_t en) {       /* its strict == 0: the file */
    JDoc d;
    char jerr[96];
    memset(c, 0, sizeof *c);
    c->interval = 3600;
    c->battery_pause = 1;
    if (json_parse(text, len, &d, jerr, sizeof jerr)) { lerr_set(err, en, "backup.badConfig", NULL); return -1; }
    const JVal *o = d.root;
    int r = 0;
    if (!o || o->type != J_OBJ) { lerr_set(err, en, "backup.badConfig", NULL); r = -1; goto out; }
    const char *dest = json_str(o, "dest");
    if (dest) {
        if (dest[0] != '/' || strlen(dest) >= sizeof c->dest || !bk_rel_valid(dest + 1)) { lerr_set(err, en, "backup.badDest", NULL); r = -1; goto out; }
        snprintf(c->dest, sizeof c->dest, "%s", dest);
    }
    const char *iv = json_str(o, "interval");
    if (iv) {
        if (!strcmp(iv, "hourly")) c->interval = 3600;
        else if (!strcmp(iv, "daily")) c->interval = 86400;
        else if (!strcmp(iv, "weekly")) c->interval = 7 * 86400;
        else if (!strcmp(iv, "manual")) c->interval = 0;
        else { lerr_set(err, en, "backup.badSchedule", NULL); r = -1; goto out; }
    }
    c->battery_pause = json_bool(o, "pauseOnBattery", 1);
    const JVal *ex = json_get(o, "exclude");
    if (ex && ex->type == J_ARR) {
        for (const JVal *e = ex->kid; e; e = e->next) {
            if (e->type != J_STR || !e->len || e->len > 255 || !bk_rel_valid(e->str)) { lerr_set(err, en, "backup.badExclusion", NULL); r = -1; goto out; }
            if (c->nexcl >= 64 - 8) { lerr_set(err, en, "backup.tooManyExclusions", NULL); r = -1; goto out; }
            snprintf(c->excl[c->nexcl++], sizeof c->excl[0], "%s", e->str);
        }
    }
    c->encrypt = json_bool(o, "encrypt", 0);
out:
    json_free(&d);
    return r;
}
static char *config_text(const Config *c) {
    size_t cap = 4096 + (size_t)c->nexcl * 600;
    char *s = malloc(cap), q[PATH_MAX * 2];
    if (!s) return NULL;
    json_quote(q, sizeof q, c->dest);
    const char *iv = c->interval == 0 ? "manual" : c->interval == 86400 ? "daily" : c->interval == 7 * 86400 ? "weekly" : "hourly";
    size_t o = (size_t)snprintf(s, cap, "{\n  \"dest\": %s,\n  \"interval\": \"%s\",\n  \"pauseOnBattery\": %s,\n  \"encrypt\": %s,\n  \"exclude\": [",
                                q, iv, c->battery_pause ? "true" : "false", c->encrypt ? "true" : "false");
    for (int i = 0; i < c->nexcl && o < cap; i++) {
        json_quote(q, sizeof q, c->excl[i]);
        o += (size_t)snprintf(s + o, cap - o, "%s%s", i ? ", " : "", q);
    }
    if (o < cap) snprintf(s + o, cap - o, "]\n}\n");
    return s;
}
static void load_config(const char *text, Config *cfg) {
    static Config c;
    memset(cfg, 0, sizeof *cfg);
    cfg->interval = 3600;
    cfg->battery_pause = 1;
    if (text && text[0] && !parse_config(text, strnlen(text, 65535), &c, NULL, 0)) *cfg = c;
}

/* ================= texts ================= */

#define TOP    "{\"version\":1,\"rev\":12,\"pauseOnBattery\":true,\"off\":false,\"jobs\":["
#define D(id, path, rest) "{\"id\":\"" id "\",\"path\":\"" path "\"," rest "}"
#define HOURLY "\"include\":null,\"interval\":\"hourly\",\"at\":null,\"encrypt\":false"
#define MARKS  "\"include\":[\"Documents\",\"Pictures\"],\"interval\":\"daily\",\"at\":\"03:00\",\"encrypt\":true"
#define J1(excl, dests) "{\"id\":\"00000000\",\"name\":\"\",\"icon\":\"home\",\"sources\":[\"\"],\"exclude\":[" excl "],\"dests\":[" dests "]}"
#define J2 "{\"id\":\"9b1d22f7\",\"name\":\"Work\",\"icon\":\"code\",\"sources\":[\"Projects\",\"Documents/Clients\"],\"exclude\":[],\"dests\":[" D("a40b7711", "/media/ana/Backup", HOURLY) "]}"
#define A D("3f0a91c2", "/media/ana/Backup", HOURLY)
#define B D("77c1b0e4", "/media/ana/Travel", MARKS)
#define C D("5e8f0c41", "/media/ana/Third", HOURLY)
#define SET(jobs) TOP jobs "]}"
#define FULL SET(J1("\"Videos/Large\"", A "," B) "," J2)

static char err[256];
static int rd(const char *t, int wire, BkjSet *s) { err[0] = 0; return bkj_parse(t, strlen(t), wire, s, err, sizeof err); }
static BkjSet get(const char *t) { BkjSet s; int r = rd(t, 0, &s); CHECK(!r, "a good text is refused: %s\n%s", err, t); return s; }
static int same(const BkjSet *a, const BkjSet *b) {
    char *x = bkj_text(a), *y = bkj_text(b);
    int r = x && y && !strcmp(x, y);
    free(x); free(y);
    return r;
}
/* t with its first `was` changed */
static char *with(const char *t, const char *was, const char *to) {
    const char *p = strstr(t, was);
    CHECK(p != NULL, "the test's own text has no %s", was);
    return p ? fmt("%.*s%s%s", (int)(p - t), t, to, p + strlen(was)) : strdup(t);
}
static void no(int line, const char *t, int wire, int want, const char *code) {
    BkjSet s;
    memset(&s, 0x55, sizeof s);
    int r = rd(t, wire, &s);
    CHECK(r == want && lerr_has(err, code) && !s.j && !s.njobs, "line %d (wire %d): %d %s, not %d %s: %.300s", line, wire, r, err, want, code, t);
    if (!r) bkj_free(&s);
}
#define NO(t, code) do { no(__LINE__, t, 0, -1, code); no(__LINE__, t, 1, -1, code); } while (0)
#define CHANGED(was, to, code) do { char *t_ = with(FULL, was, to); NO(t_, code); free(t_); } while (0)

static void reading(void) {
    BkjSet s = get(FULL);
    CHECK(s.version == 1 && s.rev == 12 && s.battery == 1 && !s.off && s.njobs == 2, "top");
    BkjJob *j = &s.j[0];
    CHECK(!strcmp(j->id, BKJ_FIRST) && !j->name[0] && !strcmp(j->icon, "home") && j->nsrc == 1 && !j->src[0].rel[0] && !j->src[0].n && !j->src[0].path && j->nexcl == 1 &&
          !strcmp(j->excl[0], "Videos/Large") && j->ndests == 2, "the first job");
    CHECK(!strcmp(j->d[0].id, "3f0a91c2") && !strcmp(j->d[0].path, "/media/ana/Backup") && !j->d[0].incl && j->d[0].interval == 3600 && j->d[0].at == -1 && !j->d[0].encrypt && !j->d[0].uuid[0], "A");
    CHECK(j->d[1].incl && j->d[1].nincl == 2 && !strcmp(j->d[1].incl[1], "Pictures") && j->d[1].interval == 86400 && j->d[1].at == 180 && j->d[1].encrypt == 1, "B");
    CHECK(s.j[1].nsrc == 2 && !strcmp(s.j[1].src[1].rel, "Documents/Clients") && !strcmp(s.j[1].name, "Work"), "work");
    char *t = bkj_text(&s);
    BkjSet again;
    CHECK(t && !bkj_parse(t, strlen(t), 0, &again, err, sizeof err) && same(&s, &again), "round trip: %s", err);
    CHECK(strstr(t, "\"include\": null") && strstr(t, "\"at\": \"03:00\"") && strstr(t, "\"rev\": 12"), "%s", t);
    free(t);
    bkj_free(&again);
    bkj_free(&s);
    bkj_free(&s);
    CHECK(!s.j && !s.njobs, "freed twice");

    /* what isn't a set of jobs is never an empty one */
    static const char *const junk[] = { "", " ", "{", "{}", "[]", "null", "0", "\"\"", "{\"jobs\":[]}", "\xff\xfe", "{\"version\":1}", TOP "]", TOP "]} x", TOP "]}{}" };
    for (size_t i = 0; i < sizeof junk / sizeof *junk; i++) no(__LINE__, junk[i], 0, -1, "backup.badConfig");
    CHECK(bkj_parse(NULL, 0, 0, &s, err, sizeof err) == -1 && bkj_parse("x", 1, 0, &s, NULL, 0) == -1, "nothing at all");
    /* and one cut anywhere is refused, and with a zero in it, or ending in zeros (a disk without power) */
    char *cut = strdup(FULL);
    size_t n = strlen(cut);
    for (size_t i = 0; i < n; i++) { char *x = malloc(i + 1); memcpy(x, cut, i); CHECK(bkj_parse(x, i, 0, &s, NULL, 0) == -1 && !s.j, "cut at %zu", i); free(x); }
    for (size_t i = 0; i < n; i += 7) { char c = cut[i]; cut[i] = 0; CHECK(bkj_parse(cut, n, 0, &s, NULL, 0) == -1 && !s.j, "a zero at %zu", i); cut[i] = c; }
    CHECK(bkj_parse(FULL "\0\0\0", n + 3, 0, &s, NULL, 0) == -1, "zeros after it");
    free(cut);
    /* no jobs, on purpose, is good */
    s = get(SET(""));
    CHECK(!s.njobs, "none");
    t = bkj_text(&s);
    CHECK(t && !bkj_parse(t, strlen(t), 0, &again, NULL, 0) && !again.njobs, "none, again");
    free(t); bkj_free(&again); bkj_free(&s);

    /* a version from the future, whatever else is in it: -2 */
    static const char *const newer[] = { "{\"version\":2}", "{\"version\":2,\"jobs\":7}", "{\"version\":99,\"rev\":-1,\"jobs\":[{\"id\":1}]}", "{\"version\":1e300}" };
    for (size_t i = 0; i < sizeof newer / sizeof *newer; i++) no(__LINE__, newer[i], 0, -2, "backup.badConfig");
    CHANGED("\"version\":1", "\"version\":0", "backup.badConfig");
    CHANGED("\"version\":1", "\"version\":-3", "backup.badConfig");
    CHANGED("\"version\":1", "\"version\":1.5", "backup.badConfig");
    CHANGED("\"version\":1", "\"version\":\"1\"", "backup.badConfig");
    CHANGED("\"version\":1", "\"version\":true", "backup.badConfig");
    CHANGED("\"version\":1", "\"version\":null", "backup.badConfig");
}

static void fields(void) {
    /* unknown ones are ignored, at each level */
    char *t = with(FULL, "\"off\":false", "\"off\":false,\"new\":{\"a\":[1,2]}"), *u = with(t, "\"icon\":\"home\"", "\"icon\":\"home\",\"pendin\":3,\"places\":0"), *v = with(u, "\"at\":null", "\"at\":null,\"pending\":true,\"uuidx\":7");
    BkjSet s = get(v), w = get(FULL);
    CHECK(same(&s, &w), "unknown fields");
    bkj_free(&s); bkj_free(&w); free(t); free(u); free(v);

    static const struct { const char *was, *to, *code; } bad[] = {
        /* each one must be there, and be of its kind */
        { "\"rev\":12,", "", "backup.badConfig" }, { "\"rev\":12", "\"rev\":-1", "backup.badConfig" }, { "\"rev\":12", "\"rev\":1.5", "backup.badConfig" }, { "\"rev\":12", "\"rev\":\"12\"", "backup.badConfig" },
        { "\"pauseOnBattery\":true,", "", "backup.badConfig" }, { "\"pauseOnBattery\":true", "\"pauseOnBattery\":1", "backup.badConfig" },
        { "\"off\":false,", "", "backup.badConfig" }, { "\"off\":false", "\"off\":null", "backup.badConfig" }, { "\"off\":false", "\"off\":false,\"off\":true", "backup.badConfig" },
        { "\"jobs\":[", "\"jobs\":[1,", "backup.badConfig" }, { "\"jobs\":[", "\"job\":[", "backup.badConfig" },
        /* ids */
        { "00000000", "0000000", "backup.badConfig" }, { "00000000", "000000000", "backup.badConfig" }, { "9b1d22f7", "9B1D22F7", "backup.badConfig" }, { "9b1d22f7", "9b1d22g7", "backup.badConfig" },
        { "9b1d22f7", "00000000", "backup.badConfig" }, { "a40b7711", "3f0a91c2", "backup.badConfig" }, { "77c1b0e4", "3f0a91c2", "backup.badConfig" }, { "\"9b1d22f7\"", "\"\"", "backup.badConfig" },
        { "\"9b1d22f7\"", "null", "backup.badConfig" }, { "\"3f0a91c2\"", "\"\"", "backup.badConfig" }, { "\"3f0a91c2\"", "7", "backup.badConfig" }, { "3f0a91c2", "../../ab", "backup.badConfig" },
        /* names */
        { "\"name\":\"Work\"", "\"name\":\"\"", "backup.badName" }, { "\"name\":\"Work\"", "\"name\":7", "backup.badName" }, { "\"name\":\"Work\",", "", "backup.badName" },
        { "Work", "a\\nb", "backup.badName" }, { "Work", "a\\u007f", "backup.badName" }, { "Work", "\\u0085", "backup.badName" }, { "Work", "\xff", "backup.badName" }, { "Work", "\xc0\xaf", "backup.badName" },
        { "Work", "\xed\xa0\x80", "backup.badName" }, { "Work", "\xf4\x90\x80\x80", "backup.badName" }, { "Work", "\xe0\x80\xaf", "backup.badName" }, { "Work", "\xf0\x80\x80\xaf", "backup.badName" }, { "Work", "\xc3", "backup.badName" },
        /* sources */
        { "[\"Projects\"", "[7", "backup.badConfig" }, { "[\"Projects\"", "[null", "backup.badConfig" }, { "[\"Projects\"", "[[]", "backup.badConfig" },
        { "\"Projects\"", "\".lordos-places\"", "backup.badPath" }, { "\"Projects\"", "\".lordos-places/1\"", "backup.badPath" },
        { "\"Projects\"", "\"/etc\"", "backup.badPath" }, { "\"Projects\"", "\"../bob\"", "backup.badPath" }, { "\"Projects\"", "\"a//b\"", "backup.badPath" }, { "\"Projects\"", "\"a/\"", "backup.badPath" },
        { "\"Projects\"", "\"a/./b\"", "backup.badPath" }, { "\"Projects\"", "\"a\\tb\"", "backup.badPath" }, { "\"sources\":[\"\"],", "", "backup.badConfig" }, { "\"sources\":[\"\"]", "\"sources\":\"\"", "backup.badConfig" },
        /* exclusions */
        { "\"Videos/Large\"", "\"\"", "backup.badExclusion" }, { "\"Videos/Large\"", "\"../x\"", "backup.badExclusion" }, { "\"Videos/Large\"", "7", "backup.badExclusion" }, { "\"exclude\":[\"Videos/Large\"]", "\"exclude\":null", "backup.badConfig" },
        { "\"exclude\":[\"Videos/Large\"],", "", "backup.badConfig" },
        /* destinations */
        { "/media/ana/Backup", "media/ana", "backup.badDest" }, { "/media/ana/Backup", "", "backup.badDest" }, { "/media/ana/Backup", "/media/../etc", "backup.badDest" }, { "/media/ana/Backup", "/media/ana/", "backup.badDest" },
        { "/media/ana/Backup", "/media/a\\nb", "backup.badDest" }, { "\"path\":\"/media/ana/Backup\",", "", "backup.badDest" }, { "\"path\":\"/media/ana/Backup\"", "\"path\":[]", "backup.badDest" },
        { "\"encrypt\":true", "\"encrypt\":\"true\"", "backup.badConfig" }, { ",\"encrypt\":true", "", "backup.badConfig" }, { "\"encrypt\":true", "\"encrypt\":0", "backup.badConfig" },
        { "\"dests\":[", "\"dests\":[7,", "backup.badConfig" }, { "\"dests\":[", "\"destz\":[", "backup.badConfig" },
        /* marks: a missing list isn't "everything" */
        { "\"include\":null,", "", "backup.badConfig" }, { "\"include\":null", "\"include\":\"\"", "backup.badConfig" }, { "\"include\":null", "\"include\":false", "backup.badConfig" }, { "\"Pictures\"]", "\"/Pictures\"]", "backup.badPath" },
        { "\"Pictures\"]", "7]", "backup.badPath" }, { "\"Pictures\"]", "null]", "backup.badPath" },
        /* the schedule */
        { "\"interval\":\"hourly\"", "\"interval\":\"Hourly\"", "backup.badSchedule" }, { "\"interval\":\"hourly\"", "\"interval\":3600", "backup.badSchedule" }, { "\"interval\":\"hourly\",", "", "backup.badSchedule" },
        { "\"at\":null", "\"at\":\"03:00\"", "backup.badSchedule" }, { "\"at\":null,", "", "backup.badSchedule" }, { "03:00", "3:00", "backup.badSchedule" }, { "03:00", "24:00", "backup.badSchedule" }, { "03:00", "03:60", "backup.badSchedule" },
        { "03:00", "03-00", "backup.badSchedule" }, { "03:00", "03:0", "backup.badSchedule" }, { "03:00", "03:000", "backup.badSchedule" }, { "03:00", "-3:00", "backup.badSchedule" }, { "03:00", "", "backup.badSchedule" }, { "\"03:00\"", "180", "backup.badSchedule" },
    };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) CHANGED(bad[i].was, bad[i].to, bad[i].code);

    /* good ones at the edge of those */
    static const char *const good[][2] = { { "03:00", "00:00" }, { "03:00", "23:59" }, { "\"interval\":\"hourly\"", "\"interval\":\"manual\"" }, { "\"daily\"", "\"weekly\"" }, { "\"03:00\"", "null" }, { "Work", "\xf0\x9f\xa6\x8a \xc3\xb1 \xe5\x86\x99" }, { "Work", " " },
        { "\"rev\":12", "\"rev\":0" }, { "\"rev\":12", "\"rev\":999999999" }, { "\"rev\":12", "\"rev\":1.2e1" }, { "/media/ana/Backup", "/media/ana/a \\\"b\\\\ \xff" }, { "Videos/Large", "a \\\"b\\\\" } };
    for (size_t i = 0; i < sizeof good / sizeof *good; i++) {
        char *x = with(FULL, good[i][0], good[i][1]);
        s = get(x);
        char *y = bkj_text(&s);
        CHECK(y && !rd(y, 0, &w) && same(&s, &w), "written and read again: %s", x);
        if (y) bkj_free(&w);
        free(x); free(y); bkj_free(&s);
    }
    /* icons */
    static const char *const icons[][2] = { { "\"pictures\"", "pictures" }, { "\"folder\"", "folder" }, { "\"skull\"", "folder" }, { "7", "folder" }, { "null", "folder" }, { "\"code\"", "code" } };
    for (size_t i = 0; i < 6; i++) { char *x = with(FULL, "\"home\"", icons[i][0]); s = get(x); CHECK(!strcmp(s.j[0].icon, icons[i][1]), "icon %s", icons[i][0]); bkj_free(&s); free(x); }
    /* a file's rev that would overflow begins again */
    t = with(FULL, "\"rev\":12", "\"rev\":1e15"); s = get(t); CHECK(s.rev == 1, "rev %d", s.rev); bkj_free(&s); no(__LINE__, t, 1, -1, "backup.badConfig"); free(t);

    /* one source in another is dropped, the same twice too, and all of the home takes them all */
    t = with(FULL, "[\"Projects\",\"Documents/Clients\"]", "[\"a/b\",\"a\",\"c\",\"a/b/c\",\"c\",\"ab\",\"c d\"]"); s = get(t);
    CHECK(s.j[1].nsrc == 4 && !strcmp(s.j[1].src[0].rel, "a") && !strcmp(s.j[1].src[1].rel, "c") && !strcmp(s.j[1].src[2].rel, "ab") && !strcmp(s.j[1].src[3].rel, "c d"), "%d sources", s.j[1].nsrc);
    bkj_free(&s); free(t);
    t = with(FULL, "[\"Projects\",\"Documents/Clients\"]", "[\"a\",\"\",\"b\",\"\"]"); s = get(t); CHECK(s.j[1].nsrc == 1 && !s.j[1].src[0].rel[0], "all of them"); bkj_free(&s); free(t);
    /* a mark of all the home, in a job of all the home, is no mark */
    t = with(FULL, "[\"Documents\",\"Pictures\"]", "[\"Documents\",\"\"]"); s = get(t); CHECK(!s.j[0].d[1].incl && !s.j[0].d[1].nincl, "all of it"); bkj_free(&s); free(t);
}

/* n times one, by commas */
static char *many(int n, const char *f) {
    char *s = calloc(1, (size_t)n * (strlen(f) + 24) + 1), *p = s;
    for (int i = 0; i < n; i++) {
        if (i) *p++ = ',';
        for (const char *c = f; *c; c++) if (*c == '#') p += sprintf(p, "%08x", i + 1); else *p++ = *c;
    }
    return s;
}
static void limit(const char *before, const char *each, const char *after, int max, const char *code) {
    for (int wire = 0; wire < 2; wire++) {
        char *l = many(max, each), *t = fmt("%s%s%s", before, l, after);
        BkjSet s;
        CHECK(!rd(t, wire, &s), "%d of %s: %s", max, each, err);
        bkj_free(&s);
        free(l); free(t);
        l = many(max + 1, each); t = fmt("%s%s%s", before, l, after);
        no(__LINE__, t, wire, -1, code);
        free(l); free(t);
    }
}
static void limits(void) {
    limit(TOP, "{\"id\":\"#\",\"name\":\"n\",\"icon\":\"\",\"sources\":[\"a\"],\"exclude\":[],\"dests\":[]}", "]}", BKJ_JOBS, "backup.tooManyJobs");
    limit(TOP "{\"id\":\"00000000\",\"name\":\"\",\"icon\":\"\",\"sources\":[\"\"],\"exclude\":[],\"dests\":[", "{\"id\":\"#\",\"path\":\"/media/#\"," HOURLY "}", "]}]}", BKJ_DESTS, "backup.tooManyJobs");
    limit(TOP "{\"id\":\"00000000\",\"name\":\"\",\"icon\":\"\",\"sources\":[", "\"s#\"", "],\"exclude\":[],\"dests\":[]}]}", BKJ_SOURCES, "backup.tooManyJobs");
    limit(TOP "{\"id\":\"00000000\",\"name\":\"\",\"icon\":\"\",\"sources\":[\"\"],\"exclude\":[", "\"s#\"", "],\"dests\":[]}]}", BKJ_EXCLUDES, "backup.tooManyExclusions");
    limit(TOP "{\"id\":\"00000000\",\"name\":\"\",\"icon\":\"\",\"sources\":[\"\"],\"exclude\":[],\"dests\":[{\"id\":\"00000001\",\"path\":\"/m\",\"include\":[", "\"s#\"",
          "],\"interval\":\"daily\",\"at\":null,\"encrypt\":false}]}]}", BKJ_MARKS, "backup.tooManyJobs");
    /* a name: 64 characters, of 4 bytes each */
    for (int n = BKJ_NAME; n < BKJ_NAME + 2; n++) {
        char name[BKJ_NAME * 4 + 8] = "";
        for (int i = 0; i < n; i++) strcat(name, "\xf0\x9f\xa6\x8a");
        char *t = with(FULL, "Work", name);
        BkjSet s;
        if (n > BKJ_NAME) { NO(t, "backup.badName"); } else { CHECK(!rd(t, 0, &s) && strlen(s.j[1].name) == BKJ_NAME * 4, "a long name: %s", err); bkj_free(&s); }
        free(t);
    }
    /* an exclusion as long as an older LordOS takes; a rel as bk_rel_valid */
    char l[PATH_MAX];
    BkjSet s;
    memset(l, 'x', sizeof l);
    l[255] = 0; char *t = with(FULL, "Videos/Large", l); CHECK(!rd(t, 1, &s), "255: %s", err); bkj_free(&s); free(t);
    l[255] = 'x'; l[256] = 0; t = with(FULL, "Videos/Large", l); NO(t, "backup.badExclusion"); free(t);
    l[256] = 'x'; l[PATH_MAX / 2 - 1] = 0; t = with(FULL, "Projects", l); CHECK(!rd(t, 0, &s), "a long rel: %s", err); bkj_free(&s); free(t);
    l[PATH_MAX / 2 - 1] = 'x'; l[PATH_MAX / 2] = 0; t = with(FULL, "Projects", l); NO(t, "backup.badPath"); free(t);
    char *z = with(FULL, "ana/Backup", l); NO(z, "backup.badDest"); free(z);
    /* the text */
    char *big = malloc(BKJ_TEXT + 2);
    memset(big, ' ', BKJ_TEXT + 1);
    big[BKJ_TEXT + 1] = 0;
    memcpy(big, FULL, strlen(FULL));
    CHECK(bkj_parse(big, BKJ_TEXT + 1, 0, &s, err, sizeof err) == -1 && lerr_has(err, "backup.configTooLarge") && !s.j, "%s", err);
    CHECK(bkj_parse(big, BKJ_TEXT + 1, 1, &s, err, sizeof err) == -1 && lerr_has(err, "backup.configTooLarge") && !s.j, "%s", err);
    CHECK(!bkj_parse(big, BKJ_TEXT, 1, &s, err, sizeof err), "%s", err);
    bkj_free(&s);
    free(big);
    /* what is taken from the window always fits in the file, and what an older LordOS adds after it too */
    char *marks = many(BKJ_MARKS, "\"\\\"\\\"\\\"\\\"\\\"\\\"\\\"\\\"\\\"\\\"\\\"\\\"\\\"\\\"\\\"\\\"\\\"\\\"\\\"\\\"\\\"\\\"\\\"\\\"#\"");
    for (int per = 4; per < 60; per++) {
        char *ds = many(per % 8 + 1, "{\"path\":\"/media/#\",\"include\":[@],\"interval\":\"daily\",\"at\":null,\"encrypt\":false}"), *all = calloc(1, 4u << 20), *p = all;
        p += sprintf(p, TOP);
        for (int i = 0; i < per / 8 + 1; i++) {
            p += sprintf(p, "%s{\"name\":\"n\",\"icon\":\"\",\"sources\":[\"\"],\"exclude\":[],\"dests\":[", i ? "," : "");
            for (const char *c = ds; *c; c++) if (*c == '@') p = stpcpy(p, marks); else *p++ = *c;
            p = stpcpy(p, "]}");
        }
        strcpy(p, "]}");
        int r = rd(all, 1, &s);
        CHECK(!r || lerr_has(err, "backup.configTooLarge"), "%s", err);
        if (!r) {
            char *x;
            CHECK(!bkj_ids(&s, NULL) && (x = bkj_text(&s)) && strlen(x) <= BKJ_TEXT && (free(x), 1), "taken, and it doesn't fit: %zu", strlen(all));
            static Config c;
            c = (Config){ .interval = 86400, .nexcl = 56 };
            memset(c.dest, '"', 2040); c.dest[0] = '/';
            for (int i = 0; i < 56; i++) memset(c.excl[i], '"', 255);
            char *o = config_text(&c);
            if (c.nexcl) CHECK(bkj_adopt(&s, o, strlen(o)) == 1 && (x = bkj_text(&s)) && (free(x), 1), "adopted, and it doesn't fit");
            free(o);
            bkj_free(&s);
        }
        free(ds); free(all);
    }
    free(marks);
}

/* ================= from the window ================= */

/* backups that open with a key set, and the ones that are only restored from (docs/BACKUP-KEYS.md) */
#define ID32 "0123456789abcdef0123456789abcdef"
#define KD(path, rest) D("3f0a91c2", path, "\"include\":null,\"at\":null," rest)
#define KEYS "\"interval\":\"hourly\",\"encrypt\":true,\"keys\":\"" ID32 "\""
#define HAND "\"interval\":\"manual\",\"encrypt\":false"
static void keyed_ones(void) {
    static const char *const yes[] = {
        KD("/m/a", KEYS), KD("/m/a", KEYS ",\"folder\":\"pc-ana.v2\""), KD("/m/a", KEYS ",\"folder\":\"pc-ana~9b1d22f7.v2\""),
        KD("/m/a", HAND ",\"folder\":\"pc-ana\",\"restoreOnly\":true"), KD("/m/a", "\"interval\":\"manual\",\"encrypt\":true,\"keys\":\"" ID32 "\",\"folder\":\"pc-ana.v2\",\"restoreOnly\":true"),
        KD("/m/a", HAND ",\"restoreOnly\":false"),
    };
    for (size_t i = 0; i < sizeof yes / sizeof *yes; i++) {
        char *t = fmt(TOP J1("", "%s") "]}", yes[i]);
        BkjSet s = get(t), w;
        char *u = bkj_text(&s);
        CHECK(u && !rd(u, 0, &w) && same(&s, &w) && w.j[0].d[0].only == (i == 3 || i == 4) && !w.j[0].d[0].keys[0] == (i == 3 || i == 5), "%zu comes back as it was: %s", i, u ? u : err);
        if (u) bkj_free(&w);
        free(u); free(t);
        bkj_free(&s);
    }
    static const char *const bad[] = {
        KD("/m/a", "\"interval\":\"hourly\",\"encrypt\":false,\"keys\":\"" ID32 "\""), KD("/m/a", "\"interval\":\"hourly\",\"encrypt\":true,\"keys\":\"\""),
        KD("/m/a", "\"interval\":\"hourly\",\"encrypt\":true,\"keys\":\"0123456789ABCDEF0123456789abcdef\""), KD("/m/a", "\"interval\":\"hourly\",\"encrypt\":true,\"keys\":7"),
        KD("/m/a", KEYS ",\"folder\":\"pc-ana\""), KD("/m/a", HAND ",\"folder\":\"pc-ana.v2\""), KD("/m/a", KEYS ",\"folder\":\"pc-ana.v2.v2\""), KD("/m/a", KEYS ",\"folder\":\".v2\""),
        KD("/m/a", HAND ",\"restoreOnly\":true"), KD("/m/a", HAND ",\"folder\":\"pc-ana\",\"restoreOnly\":1"), KD("/m/a", HAND ",\"folder\":\"pc-ana\",\"restoreOnly\":\"true\""), KD("/m/a", HAND ",\"folder\":\"pc-ana\",\"restoreOnly\":null"),
    };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) { char *t = fmt(TOP J1("", "%s") "]}", bad[i]); NO(t, "backup.badConfig"); free(t); }
    /* with a schedule: the window can't ask for it, and in the file it is by hand whatever it says */
    char *t = fmt("%s", SET(J1("", KD("/m/a", "\"interval\":\"hourly\",\"encrypt\":false,\"folder\":\"pc-ana\",\"restoreOnly\":true"))));
    no(__LINE__, t, 1, -1, "backup.restoreOnly");
    BkjSet s = get(t);
    CHECK(s.j[0].d[0].only && !s.j[0].d[0].interval, "by hand");
    free(t);
    /* LordOS of before never takes one of these for its own destination (backup.json) */
    t = bkj_old_text(&s);
    CHECK(t && !strstr(t, "/m/a"), "backup.json doesn't name it: %s", t);
    free(t);
    bkj_free(&s);
    s = get(SET(J1("", KD("/m/a", KEYS))));
    t = bkj_old_text(&s);
    CHECK(t && !strstr(t, "/m/a"), "nor one with keys, which it would write in the clear: %s", t);
    free(t);
    bkj_free(&s);
    /* the same disk twice in a job: one of each kind, and never two of one */
    s = get(SET(J1("", KD("/m/a", KEYS) "," D("77c1b0e4", "/m/a", HOURLY))));
    bkj_free(&s);
    no(__LINE__, SET(J1("", KD("/m/a", KEYS) "," D("77c1b0e4", "/m/a", "\"include\":null,\"at\":null," KEYS))), 1, -1, "backup.destTwice");
}

static void wire(void) {
    BkjSet s, old = get(FULL), w;
    /* new ones have no id, and version may be left out */
    char *t = with(FULL, "\"id\":\"77c1b0e4\",", ""), *u = with(t, "\"id\":\"9b1d22f7\",", ""), *v = with(u, "\"id\":\"a40b7711\",", ""), *x = with(v, "\"version\":1,", "");
    no(__LINE__, t, 0, -1, "backup.badConfig");
    no(__LINE__, u, 0, -1, "backup.badConfig");
    CHECK(!rd(x, 1, &s) && !s.j[0].d[1].id[0] && !s.j[1].id[0] && s.version == 1, "%s", err);
    CHECK(!bkj_text(&s), "without ids there is no file");
    CHECK(!bkj_ids(&s, &old) && strlen(s.j[1].id) == 8 && strcmp(s.j[1].id, BKJ_FIRST) && strcmp(s.j[1].id, "9b1d22f7") && strlen(s.j[0].d[1].id) == 8 && strlen(s.j[1].d[0].id) == 8 && !strcmp(s.j[0].d[0].id, "3f0a91c2"), "ids");
    char *y = bkj_text(&s);
    CHECK(y && !rd(y, 0, &w), "with ids there is: %s", err);
    if (y) bkj_free(&w);
    free(y); free(t); free(u); free(v); free(x);
    bkj_free(&s);
    /* an id that isn't in what there was, or is of another job; nothing is changed then */
    static const struct { const char *was, *to; } bad[] = { { "9b1d22f7", "9b1d22f8" }, { "77c1b0e4", "77c1b0e5" }, { "a40b7711", "77c1b0e4" }, { "\"id\":\"9b1d22f7\",", "" } };
    for (size_t i = 0; i < 4; i++) {
        t = with(FULL, bad[i].was, bad[i].to);
        if (i == 2) { u = with(t, B, B); free(t); t = with(u, "," B, ""); free(u); }    /* moved to another job */
        CHECK(!rd(t, 1, &s), "%s", err);
        CHECK(bkj_ids(&s, &old) == -1 && (i != 3 || !s.j[1].id[0]), "case %zu: an id that isn't there", i);
        bkj_free(&s); free(t);
    }
    s = get(FULL);
    CHECK(bkj_ids(&s, NULL) == -1 && !bkj_ids(&s, &old), "nothing there");
    bkj_free(&s);
    /* the first job's id: for a new one with all of the home, when no job has it, and then it may have no name */
#define NEW(name, src) "{\"name\":\"" name "\",\"icon\":\"\",\"sources\":[\"" src "\"],\"exclude\":[],\"dests\":[]}"
    CHECK(!rd(SET(NEW("a", "Docs") "," NEW("", "") "," NEW("b", "")), 1, &s) && !bkj_ids(&s, &old) && strcmp(s.j[0].id, BKJ_FIRST) && !strcmp(s.j[1].id, BKJ_FIRST) && strcmp(s.j[2].id, BKJ_FIRST), "the first: %s", err);
    bkj_free(&s);
    CHECK(!rd(SET(J1("", "") "," NEW("b", "")), 1, &s) && !bkj_ids(&s, &old) && strcmp(s.j[1].id, BKJ_FIRST), "there is one: %s", err);
    bkj_free(&s);
    no(__LINE__, SET(J1("", "") "," NEW("", "")), 1, -1, "backup.badName");
    no(__LINE__, SET(NEW("", "Docs")), 1, -1, "backup.badName");
    /* never two the same, and never one of before */
    char *l = many(16, "{\"name\":\"n\",\"icon\":\"\",\"sources\":[\"a\"],\"exclude\":[],\"dests\":[{\"path\":\"/m/1\"," HOURLY "},{\"path\":\"/m/2\"," HOURLY "}]}");
    t = fmt(TOP "%s]}", l);
    for (int i = 0; i < 50; i++) { CHECK(!rd(t, 1, &s) && !bkj_ids(&s, &old) && (y = bkj_text(&s)) != NULL, "ids once: %s", err); free(y); bkj_free(&s); }
    free(t); free(l);

    /* what is being checked goes back as it came: more sources, and pending in a destination means nothing */
    t = with(FULL, "\"icon\":\"code\"", "\"icon\":\"code\",\"pending\":[\"Research\",\"Projects/x\"]"); u = with(t, "\"at\":null", "\"at\":null,\"pending\":true");
    CHECK(!rd(u, 1, &s) && s.j[1].nsrc == 3 && !strcmp(s.j[1].src[2].rel, "Research"), "pending: %s", err); bkj_free(&s);
    CHECK(!rd(u, 0, &s) && s.j[1].nsrc == 2, "in the file it is nothing: %s", err); bkj_free(&s);
    free(t); free(u);
    t = with(FULL, "\"icon\":\"code\"", "\"icon\":\"code\",\"pending\":true"); no(__LINE__, t, 1, -1, "backup.badConfig"); free(t);
    t = with(FULL, "\"icon\":\"code\"", "\"icon\":\"code\",\"pending\":[{\"n\":0}]"); no(__LINE__, t, 1, -1, "backup.sourceOutside"); bkj_outside = 1; no(__LINE__, t, 1, -1, "backup.badConfig"); bkj_outside = 0; free(t);
    CHECK(!rd(SET("{\"name\":\"n\",\"icon\":\"\",\"sources\":[],\"pending\":[\"a\"],\"exclude\":[],\"dests\":[]}"), 1, &s) && s.j[0].nsrc == 1, "only pending: %s", err); bkj_free(&s);
    l = many(BKJ_SOURCES, "\"s#\"");
    t = fmt(SET("{\"name\":\"n\",\"icon\":\"\",\"sources\":[%s],\"pending\":[\"a\"],\"exclude\":[],\"dests\":[]}"), l); no(__LINE__, t, 1, -1, "backup.tooManyJobs"); free(t); free(l);

    /* refused from the window; in the file they only do nothing, and never take the others with them */
    static const struct { const char *was, *to, *code; } soft[] = { { "[\"Projects\",\"Documents/Clients\"]", "[]", "backup.badConfig" }, { "[\"Documents\",\"Pictures\"]", "[]", "backup.badConfig" }, { "/media/ana/Travel", "/media/ana/Backup", "backup.destTwice" } };
    for (size_t i = 0; i < 3; i++) {
        t = with(FULL, soft[i].was, soft[i].to);
        if (i != 1) no(__LINE__, t, 1, -1, soft[i].code);
        else {                      /* a refused source leaves one so (backup.c marks_left): whose id says it was there may go back, a new one not */
            CHECK(!rd(t, 1, &s) && s.j[0].d[1].incl && !s.j[0].d[1].nincl, "%s", err);
            bkj_free(&s);
            char *u = with(t, "\"id\":\"77c1b0e4\",", "");
            no(__LINE__, u, 1, -1, soft[i].code);
            free(u);
        }
        CHECK(!rd(t, 0, &s) && s.njobs == 2 && (y = bkj_text(&s)) != NULL, "soft %zu: %s", i, err);
        const char **in; int n;
        if (i == 0) CHECK(bkj_effective(&s.j[1], &s.j[1].d[0], &in, &n) == -1 && !in, "no source: nothing, and not everything");
        if (i == 1) CHECK(s.j[0].d[1].incl && bkj_effective(&s.j[0], &s.j[0].d[1], &in, &n) == -1 && !in && strstr(y, "\"include\": []"), "no mark: nothing, and not everything");
        free(y); free(t); bkj_free(&s);
    }
    t = with(FULL, "\"include\":null", "\"include\":[\"Music\"]"); u = with(t, "[\"\"]", "[\"Documents\"]");
    no(__LINE__, u, 1, -1, "backup.badPath");       /* and Pictures, too, is under no source */
    CHECK(!rd(u, 0, &s) && s.j[0].d[0].nincl == 1, "%s", err); bkj_free(&s); free(t); free(u);
    t = with(FULL, "[\"Documents\",\"Pictures\"]", "[\"Doc\"]"); u = with(t, "[\"\"]", "[\"Documents\"]"); no(__LINE__, u, 1, -1, "backup.badPath"); free(t); free(u);
    bkj_free(&old);
}

/* every settings of the fixture that the window and the menu bar are built from */
static void fixture(void) {
    static char f[1 << 20];
    int fd = open("tests/fixtures/backup-status-jobs.json", O_RDONLY | O_CLOEXEC), n = 0;
    ssize_t k = fd >= 0 ? read(fd, f, sizeof f - 1) : -1;
    if (fd >= 0) close(fd);
    CHECK(k > 0, "the fixture isn't there: run it from server/");
    for (char *p = f; k > 0 && (p = strstr(p, "\"config\":")); n++) {
        char *a = strchr(p, '{'), *e = a;
        int deep = 0;
        do { deep += *e == '{' ? 1 : *e == '}' ? -1 : 0; e++; } while (deep && *e);
        BkjSet s, w;
        for (int wire = 0; wire < 2; wire++) {
            CHECK(!bkj_parse(a, (size_t)(e - a), wire, &s, err, sizeof err), "fixture %d: %s", n, err);
            char *t = bkj_text(&s);
            CHECK(t && !rd(t, wire, &w) && same(&s, &w), "fixture %d, again: %s", n, err);
            if (t) bkj_free(&w);
            free(t); bkj_free(&s);
        }
        p = e;
    }
    CHECK(n >= 13, "%d settings in the fixture", n);
}

/* ================= an older LordOS in between ================= */

/* a set without what is made at random or counts: what the person has */
static char *plain(const BkjSet *s) {
    char *t = fmt("battery %d off %d", s->battery, s->off), *u;
#define MORE(...) do { char *m_ = fmt(__VA_ARGS__); u = fmt("%s%s", t, m_); free(m_); free(t); t = u; } while (0)
    for (int i = 0; i < s->njobs; i++) {
        const BkjJob *j = &s->j[i];
        MORE("\n%s '%s' %s src", j->id, j->name, j->icon);
        for (int k = 0; k < j->nsrc; k++) MORE(" '%s'", j->src[k].rel);
        MORE(" excl");
        for (int k = 0; k < j->nexcl; k++) MORE(" '%s'", j->excl[k]);
        for (int k = 0; k < j->ndests; k++) {
            MORE("\n  %s %d %d %d", j->d[k].path, j->d[k].interval, j->d[k].at, j->d[k].encrypt);
            for (int m = 0; j->d[k].incl && m < j->d[k].nincl; m++) MORE(" '%s'", j->d[k].incl[m]);
        }
    }
    return t;
}
static int alike(const BkjSet *a, const BkjSet *b) { char *x = plain(a), *y = plain(b); int r = !strcmp(x, y); free(x); free(y); return r; }

static Config told(const BkjSet *s) {          /* what an older LordOS has after it reads what we write */
    static Config c;
    char *t = bkj_old_text(s);
    CHECK(t && !parse_config(t, strlen(t), &c, err, sizeof err), "an older LordOS refuses our backup.json (%s): %s", err, t);
    free(t);
    return c;
}

static void older(void) {
    BkjSet s = get(FULL), w, z_;
    Config c = told(&s);
    CHECK(!strcmp(c.dest, "/media/ana/Backup") && c.interval == 3600 && c.battery_pause && !c.encrypt && c.nexcl == 1 && !strcmp(c.excl[0], "Videos/Large"), "the first one");
    char *t = bkj_old_text(&s);
    CHECK(strstr(t, "\"jobs\": 12"), "%s", t);
    CHECK(bkj_adopt(&s, t, strlen(t)) == 0, "ours is nobody's change");
    free(t); bkj_free(&s);
    /* when it can't go on with it, it has no destination, and still all the rest */
    static const char *const none[] = { SET(J1("\"Videos/Large\"", B "," A)), SET(J1("\"Videos/Large\"", "")), SET("{\"id\":\"00000000\",\"name\":\"\",\"icon\":\"home\",\"sources\":[\"Documents\"],\"exclude\":[\"Videos/Large\"],\"dests\":[" A "]}") };
    for (int i = 0; i < 3; i++) {
        s = get(none[i]);
        c = told(&s);
        CHECK(!c.dest[0] && c.nexcl == 1 && c.interval == (i ? 3600 : 86400) && c.encrypt == !i, "case %d: %s %d %d", i, c.dest, c.nexcl, c.interval);
        bkj_free(&s);
    }
    s = get(SET(J2)); c = told(&s); CHECK(!c.dest[0] && !c.nexcl, "no first job: another one's disk is never told"); bkj_free(&s);
    s = get(SET(J1("", A))); snprintf(s.j[0].d[0].uuid, 64, "77AC-21F0"); c = told(&s); CHECK(!c.dest[0], "a disk it doesn't take (17.1)"); bkj_free(&s);
    t = with(FULL, "\"off\":false", "\"off\":true"); s = get(t); c = told(&s); CHECK(c.dest[0] && !c.interval, "off there too"); free(t);
    /* …and from that file alone (the other one damaged) it is still off, and what it had for when it isn't is there */
    t = bkj_old_text(&s);
    CHECK(!bkj_from_old(t, strlen(t), &w) && w.off && w.j[0].ndests == 1 && w.j[0].d[0].interval == s.j[0].d[0].interval && s.j[0].d[0].interval == 3600, "recovered: off %d, every %d: %s", w.off, w.j ? w.j[0].d[0].interval : -1, t);
    char *t2 = bkj_old_text(&w);
    CHECK(!bkj_from_old(t2, strlen(t2), &z_) && z_.off && z_.j[0].d[0].interval == 3600, "and once more: %s", t2);
    bkj_free(&w); bkj_free(&z_); free(t2);
    /* those words are only ours: in a file that an older LordOS wrote again they aren't there, and a strange one is nothing */
    free(t); t = strdup("{\"dest\":\"/media/a/b\",\"interval\":\"manual\",\"off\":true,\"every\":\"daily\"}");
    CHECK(!bkj_from_old(t, strlen(t), &w) && !w.off && !w.j[0].d[0].interval, "by hand there: %s", t); bkj_free(&w); free(t);
    t = strdup("{\"dest\":\"/media/a/b\",\"interval\":\"manual\",\"off\":true,\"every\":\"never\",\"jobs\":3}");
    CHECK(!bkj_from_old(t, strlen(t), &w) && w.off && !w.j[0].d[0].interval, "%s", t); bkj_free(&w);
    bkj_free(&s); free(t);

    /* backup.json as the first job */
    static const struct { const char *t; int dests, interval, battery, encrypt, excl; } good[] = {
        { "{}", 0, 0, 1, 0, 0 }, { "{\"dest\":\"\",\"interval\":\"weekly\",\"exclude\":[\"a\",\"b\"]}", 0, 0, 1, 0, 2 }, { "{\"dest\":\"/m\"}", 1, 3600, 1, 0, 0 },
        { "{\"dest\":\"/m\",\"interval\":\"weekly\",\"pauseOnBattery\":false,\"encrypt\":true,\"exclude\":[\"a\"],\"x\":1}", 1, 604800, 0, 1, 1 }, { "{\"dest\":\"/m\",\"interval\":7,\"encrypt\":\"yes\",\"exclude\":7}", 1, 3600, 1, 0, 0 },
        { "{\"dest\":\"/m\",\"interval\":\"manual\"}", 1, 0, 1, 0, 0 },
    };
    for (size_t i = 0; i < sizeof good / sizeof *good; i++) {
        CHECK(!bkj_from_old(good[i].t, strlen(good[i].t), &s), "from %s", good[i].t);
        const BkjJob *j = s.j;
        CHECK(s.njobs == 1 && s.rev == 0 && !s.off && s.battery == good[i].battery && !strcmp(j->id, BKJ_FIRST) && !j->name[0] && !strcmp(j->icon, "home") && j->nsrc == 1 && !j->src[0].rel[0] && j->nexcl == good[i].excl &&
              j->ndests == good[i].dests, "from %s", good[i].t);
        if (j->ndests) CHECK(!strcmp(j->d[0].path, "/m") && strlen(j->d[0].id) == 8 && !j->d[0].incl && j->d[0].interval == good[i].interval && j->d[0].at == -1 && j->d[0].encrypt == good[i].encrypt, "from %s", good[i].t);
        t = bkj_text(&s);
        CHECK(t && !rd(t, 0, &w) && same(&s, &w), "from %s: %s", good[i].t, err);
        if (t) bkj_free(&w);
        free(t); bkj_free(&s);
    }
    static const char *const bad[] = { "", "[]", "7", "{", "{\"dest\":\"m\"}", "{\"dest\":\"/a/../b\"}", "{\"interval\":\"never\"}", "{\"exclude\":[\"\"]}", "{\"exclude\":[7]}", "{\"exclude\":[\"/a\"]}", "{\"dest\":\"/m\"" };
    s = get(FULL); w = get(FULL);
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        BkjSet z;
        CHECK(bkj_from_old(bad[i], strlen(bad[i]), &z) == -1 && !z.j && !z.njobs, "from %s", bad[i]);
        CHECK(bkj_adopt(&s, bad[i], strlen(bad[i])) == -1 && same(&s, &w), "adopt %s", bad[i]);
    }
    char *l = many(57, "\"x#\""); t = fmt("{\"exclude\":[%s]}", l); CHECK(bkj_adopt(&s, t, strlen(t)) == -1 && same(&s, &w), "57 exclusions"); free(t); free(l);
    bkj_free(&s); bkj_free(&w);
}

/* the set of `from`, taken to an older LordOS that changes it by `how`, and back. `want`: what there is then, or NULL for nothing new */
static void there_and_back(int line, const char *from, void (*how)(Config *), const char *want) {
    BkjSet s = get(from), w = get(want ? want : from);
    static Config c;
    char *ours = bkj_old_text(&s);
    load_config(ours, &c);
    how(&c);
    char *t = config_text(&c);
    int r = bkj_adopt(&s, t, strlen(t));
    char *x = plain(&s), *y = plain(&w);
    CHECK(r == (want != NULL) && !strcmp(x, y), "line %d: %d\n--- has\n%s\n--- wants\n%s\n--- from %s", line, r, x, y, t);
    char *z = bkj_text(&s);
    CHECK(z != NULL && s.rev == 12, "line %d: it can be written", line);
    CHECK(bkj_adopt(&s, t, strlen(t)) == 0 && alike(&s, &w), "line %d: a second time changes something", line);
    free(x); free(y); free(z); free(t); free(ours);
    bkj_free(&s); bkj_free(&w);
}
#define BACK(from, how, want) there_and_back(__LINE__, from, how, want)
static void h_none(Config *c) { (void)c; }
static void h_daily(Config *c) { c->interval = 86400; }
static void h_weekly(Config *c) { c->interval = 7 * 86400; }
static void h_hand(Config *c) { c->interval = 0; }
static void h_battery(Config *c) { c->battery_pause = !c->battery_pause; }
static void h_enc(Config *c) { c->encrypt = 1; }
static void h_clear(Config *c) { c->encrypt = 0; }
static void h_excl(Config *c) { c->nexcl = 2; strcpy(c->excl[0], "new"); strcpy(c->excl[1], "Videos/Large"); }
static void h_noexcl(Config *c) { c->nexcl = 0; }
static void h_dest(Config *c) { strcpy(c->dest, "/media/ana/New"); }
static void h_dest_enc(Config *c) { h_dest(c); c->encrypt = 1; h_daily(c); }
static void h_travel(Config *c) { strcpy(c->dest, "/media/ana/Travel"); }
static void h_third(Config *c) { strcpy(c->dest, "/media/ana/Third"); }
static void h_stop(Config *c) { c->dest[0] = 0; }
static void h_forgot(Config *c) { char *t; c->dest[0] = 0; t = config_text(c); load_config(t, c); free(t); }      /* Stop using, and the computer turned off and on */
static void h_forgot_excl(Config *c) { h_forgot(c); h_excl(c); }
#define A_(rest) D("3f0a91c2", "/media/ana/Backup", rest)
#define N_(rest) D("11111111", "/media/ana/New", rest)
#define EV(iv, at, enc) "\"include\":null,\"interval\":\"" iv "\",\"at\":" at ",\"encrypt\":" enc
#define EX "\"Videos/Large\""

static void adopting(void) {
    BACK(FULL, h_none, NULL);
    /* only what it changed, and only of the first destination */
    BACK(FULL, h_daily, SET(J1(EX, A_(EV("daily", "null", "false")) "," B) "," J2));
    BACK(FULL, h_hand, SET(J1(EX, A_(EV("manual", "null", "false")) "," B) "," J2));
    BACK(FULL, h_enc, SET(J1(EX, A_(EV("hourly", "null", "true")) "," B) "," J2));
    BACK(FULL, h_excl, SET(J1("\"new\"," EX, A "," B) "," J2));
    BACK(FULL, h_noexcl, SET(J1("", A "," B) "," J2));
    char *t = with(FULL, "\"pauseOnBattery\":true", "\"pauseOnBattery\":false"); BACK(FULL, h_battery, t); BACK(t, h_battery, FULL); free(t);
    /* a time it doesn't know stays, unless the new schedule has none */
#define TIMED(iv) SET(J1(EX, A_(EV(iv, "\"03:00\"", "false"))))
    BACK(TIMED("daily"), h_none, NULL);
    BACK(TIMED("daily"), h_battery, "{\"version\":1,\"rev\":12,\"pauseOnBattery\":false,\"off\":false,\"jobs\":[" J1(EX, A_(EV("daily", "\"03:00\"", "false"))) "]}");
    BACK(TIMED("daily"), h_weekly, TIMED("weekly"));
    BACK(TIMED("daily"), h_hand, SET(J1(EX, A_(EV("manual", "null", "false")))));
    /* what was to be encrypted is never in the clear by a file */
    BACK(SET(J1(EX, A_(EV("hourly", "null", "true")))), h_clear, NULL);
    /* another destination: in the place of the one it knew, with its own id */
    BACK(FULL, h_dest, SET(J1(EX, N_(EV("hourly", "null", "false")) "," B) "," J2));
    BACK(FULL, h_dest_enc, SET(J1(EX, N_(EV("daily", "null", "true")) "," B) "," J2));
    BACK(TIMED("daily"), h_dest, SET(J1(EX, N_(EV("daily", "\"03:00\"", "false")))));
    /* one that the job had already: it comes first, with its marks, and what was to be encrypted stays so */
    BACK(FULL, h_travel, SET(J1(EX, D("77c1b0e4", "/media/ana/Travel", "\"include\":[\"Documents\",\"Pictures\"],\"interval\":\"hourly\",\"at\":null,\"encrypt\":true")) "," J2));
    BACK(SET(J1(EX, A "," B "," C)), h_third, SET(J1(EX, C "," B)));
    /* Stop using: it stays, by hand, and the others aren't touched; done twice it doesn't take the next one */
#define STOPPED SET(J1(EX, A_(EV("manual", "null", "false")) "," C) "," J2)
    BACK(SET(J1(EX, A "," C) "," J2), h_stop, STOPPED);
    BACK(SET(J1(EX, A "," C) "," J2), h_forgot, STOPPED);

    /* a first job it was given no destination of */
#define MARKED(iv, at, excl, more) SET(J1(excl, D("77c1b0e4", "/media/ana/Travel", "\"include\":[\"Documents\",\"Pictures\"],\"interval\":\"" iv "\",\"at\":" at ",\"encrypt\":true") more) "," J2)
#define M0 MARKED("daily", "\"03:00\"", EX, "")
    BACK(M0, h_none, NULL);
    BACK(M0, h_stop, NULL);
    BACK(M0, h_forgot, NULL);                                   /* it forgot them all: nobody's change */
    BACK(M0, h_clear, NULL);
    BACK(M0, h_weekly, MARKED("weekly", "\"03:00\"", EX, ""));
    BACK(M0, h_excl, MARKED("daily", "\"03:00\"", "\"new\"," EX, ""));
    BACK(M0, h_forgot_excl, MARKED("daily", "\"03:00\"", "\"new\"," EX, ""));
    t = with(M0, "\"pauseOnBattery\":true", "\"pauseOnBattery\":false"); BACK(M0, h_battery, t); BACK(t, h_forgot, NULL); free(t);
    /* one chosen there goes beside the ones it didn't know, never instead */
    BACK(M0, h_dest, SET(J1(EX, N_(EV("daily", "null", "true")) "," B) "," J2));
    BACK(M0, h_travel, NULL);                                   /* the same disk: its marks are ours */
    BACK(SET(J1(EX, B "," C)), h_third, SET(J1(EX, D("5e8f0c41", "/media/ana/Third", EV("daily", "null", "true")) "," B)));
#define PART(dests) "{\"id\":\"00000000\",\"name\":\"\",\"icon\":\"home\",\"sources\":[\"Documents\"],\"exclude\":[],\"dests\":[" dests "]}"
    BACK(SET(PART(A)), h_none, NULL);
    BACK(SET(PART(A)), h_dest, SET(PART(N_(EV("hourly", "null", "false")) "," A)));
    BACK(SET(PART(A)), h_daily, SET(PART(A_(EV("daily", "null", "false")))));
    char *d8 = many(8, "{\"id\":\"#\",\"path\":\"/media/#\",\"include\":[\"a\"],\"interval\":\"hourly\",\"at\":null,\"encrypt\":false}");
    t = fmt("%s%s%s", TOP "{\"id\":\"00000000\",\"name\":\"\",\"icon\":\"home\",\"sources\":[\"\"],\"exclude\":[],\"dests\":[", d8, "]}]}"); BACK(t, h_dest, NULL); free(t); free(d8);     /* no room */
    /* the first job, or its destination, had been removed */
    BACK(SET(J1("", "")), h_dest, SET(J1("", N_(EV("hourly", "null", "false")))));
    BACK(SET(J2), h_none, NULL);
    BACK(SET(J2), h_forgot, NULL);
    BACK(SET(J2), h_dest, SET(J1("", N_(EV("hourly", "null", "false"))) "," J2));
    BACK(SET(J2), h_excl, SET(J1("\"new\"," EX, "") "," J2));
    char *j15 = many(16, "{\"id\":\"#\",\"name\":\"n\",\"icon\":\"code\",\"sources\":[\"a\"],\"exclude\":[],\"dests\":[]}");
    t = fmt("%s%s]}", TOP, j15); BACK(t, h_dest, NULL); free(t); free(j15);

    /* Backups was off: only turning it on there turns it on here, and every schedule is as it was */
#define OFF(jobs) "{\"version\":1,\"rev\":12,\"pauseOnBattery\":true,\"off\":true,\"jobs\":[" jobs "]}"
    BACK(OFF(J1(EX, A "," B) "," J2), h_none, NULL);
    BACK(OFF(J1(EX, A "," B) "," J2), h_hand, NULL);
    BACK(OFF(J1(EX, A "," B) "," J2), h_forgot, OFF(J1(EX, A_(EV("manual", "null", "false")) "," B) "," J2));
    BACK(OFF(J1(EX, B)), h_forgot, NULL);
    BACK(OFF(J1(EX, A "," B) "," J2), h_daily, SET(J1(EX, A_(EV("daily", "null", "false")) "," B) "," J2));
    BACK(OFF(J1(EX, A_(EV("daily", "\"03:00\"", "false")))), h_dest, OFF(J1(EX, N_(EV("daily", "\"03:00\"", "false")))));
    BACK(OFF(J1(EX, B)), h_dest, OFF(J1(EX, N_(EV("hourly", "null", "true")) "," B)));
    BACK(OFF(J1(EX, A)), h_dest_enc, SET(J1(EX, N_(EV("daily", "null", "true")))));
    /* another disk isn't the one of before with another path: a new id */
    BkjSet s = get(FULL);
    const char *n = "{\"dest\":\"/media/ana/New\",\"exclude\":[\"Videos/Large\"]}";
    CHECK(bkj_adopt(&s, n, strlen(n)) == 1 && strlen(s.j[0].d[0].id) == 8 && strcmp(s.j[0].d[0].id, "3f0a91c2") && !strcmp(s.j[0].d[1].id, "77c1b0e4"), "ids");
    bkj_free(&s);
}

/* ================= the start, and the power going at each step ================= */

typedef struct { char *jobs, *old, *jobs_bad, *old_bad; } Disk;       /* each write is whole or isn't (bgsave.c) */
static void put(char **f, char *t) { free(*f); *f = t; }
static char *copy(const char *t) { return t ? strdup(t) : NULL; }
static void disk_free(Disk *d) { free(d->jobs); free(d->old); free(d->jobs_bad); free(d->old_bad); memset(d, 0, sizeof *d); }

/* LordOS starts. steps: how many of its writes are made before the power goes; -1 all. The answer: how many there were */
static int boot(Disk *d, int steps, BkjSet *s, int *settings) {
    int todo = bkj_start(d->jobs, d->jobs ? strlen(d->jobs) : 0, d->old, d->old ? strlen(d->old) : 0, s, settings), n = 0;
    CHECK(todo >= 0, "start");
#define STEP (n++ < steps || steps < 0)
    if (todo & BKJ_KEEP_JOBS && STEP) { put(&d->jobs_bad, d->jobs); d->jobs = NULL; }
    if (todo & BKJ_KEEP_OLD && STEP) { put(&d->old_bad, d->old); d->old = NULL; }
    if (todo & BKJ_WRITE_JOBS && STEP) { char *t = bkj_text(s); CHECK(t != NULL, "text"); put(&d->jobs, t); }
    if (todo & BKJ_WRITE_OLD && STEP) put(&d->old, bkj_old_text(s));
    return n;
}

/* from this disk, a start; and the same with the power gone after each step, once or twice, and then a whole one */
static void boots(int line, const char *jobs, const char *old, const char *want, int wset, int wkept) {
    BkjSet w = get(want), s;
    Disk d = { copy(jobs), copy(old), NULL, NULL };
    int set, steps = boot(&d, -1, &s, &set);
    char *x = plain(&s), *y = plain(&w);
    CHECK(!strcmp(x, y) && set == wset, "line %d: settings %d\n--- has\n%s\n--- wants\n%s", line, set, x, y);
    CHECK((d.jobs_bad ? 1 : 0) + (d.old_bad ? 2 : 0) == wkept, "line %d: kept", line);
    if (d.jobs_bad) CHECK(!strcmp(d.jobs_bad, jobs), "line %d: the damaged one is as it was", line);
    if (set == BKJ_NEWER) CHECK(!steps && !strcmp(d.jobs, jobs) && s.rev == 0 && (!old ? !d.old : !strcmp(d.old, old)), "line %d: a newer one isn't touched", line);
    bkj_free(&s);
    if (set != BKJ_NEWER) {
        CHECK(!boot(&d, -1, &s, &set) && set == BKJ_OK && alike(&s, &w), "line %d: the next start has nothing to do", line);
        bkj_free(&s);
    }
    disk_free(&d);
    for (int a = 0; a <= steps; a++) for (int b = 0; b <= steps; b++) {
        d = (Disk){ copy(jobs), copy(old), NULL, NULL };
        boot(&d, a, &s, &set); bkj_free(&s);
        boot(&d, b, &s, &set); bkj_free(&s);
        boot(&d, -1, &s, &set);
        char *z = plain(&s);
        CHECK(!strcmp(z, y), "line %d: cut after %d and %d\n--- has\n%s\n--- wants\n%s", line, a, b, z, y);
        CHECK((d.jobs_bad ? 1 : 0) + (d.old_bad ? 2 : 0) == wkept, "line %d: cut after %d and %d: kept", line, a, b);
        free(z);
        bkj_free(&s); disk_free(&d);
    }
    free(x); free(y); bkj_free(&w);
}
#define BOOTS(jobs, old, want, set, kept) boots(__LINE__, jobs, old, want, set, kept)

static void starts(void) {
#define OLDER "{\n  \"dest\": \"/media/ana/Backup\",\n  \"interval\": \"hourly\",\n  \"pauseOnBattery\": true,\n  \"encrypt\": false,\n  \"exclude\": [\"Videos/Large\"]\n}\n"
#define OLDER2 "{\"dest\":\"/media/ana/New\",\"interval\":\"daily\",\"pauseOnBattery\":false,\"encrypt\":false,\"exclude\":[]}"
#define OURS "{\"dest\":\"/media/ana/Backup\",\"interval\":\"daily\",\"exclude\":[],\"jobs\":11}"
    BOOTS(NULL, NULL, SET(J1("", "")), BKJ_OK, 0);
    BOOTS(NULL, OLDER, SET(J1(EX, A)), BKJ_OK, 0);
    BOOTS(NULL, "{\"dest\":\"\",\"interval\":\"hourly\",\"pauseOnBattery\":true,\"encrypt\":false,\"exclude\":[\"Videos/Large\"]}", SET(J1(EX, "")), BKJ_OK, 0);
    BOOTS(FULL, NULL, FULL, BKJ_OK, 0);
    BOOTS(FULL, OLDER, FULL, BKJ_OK, 0);
    BOOTS(FULL, OURS, FULL, BKJ_OK, 0);                         /* ours, of before: cut between the two */
    BOOTS(FULL, OLDER2, "{\"version\":1,\"rev\":12,\"pauseOnBattery\":false,\"off\":false,\"jobs\":[" J1("", N_(EV("daily", "null", "false")) "," B) "," J2 "]}", BKJ_OK, 0);
    BOOTS(FULL, "", FULL, BKJ_OK, 0);
    BOOTS(FULL, "{\"dest\":", FULL, BKJ_OK, 0);
    BOOTS(SET(J1(EX, A "," C)), "{\"dest\":\"\",\"interval\":\"hourly\",\"pauseOnBattery\":true,\"encrypt\":false,\"exclude\":[]}", SET(J1(EX, A_(EV("manual", "null", "false")) "," C)), BKJ_OK, 0);
    /* a damaged one is never "no jobs", and it is kept */
    BOOTS("", OLDER, SET(J1(EX, A)), BKJ_DAMAGED, 1);
    BOOTS("{\"version\":1,\"jobs\":[", OURS, SET(J1("", A_(EV("daily", "null", "false")))), BKJ_DAMAGED, 1);
    BOOTS("{}", NULL, SET(J1("", "")), BKJ_DAMAGED, 1);
    BOOTS("[]", "x", SET(J1("", "")), BKJ_DAMAGED, 3);
    BOOTS(NULL, "", SET(J1("", "")), BKJ_DAMAGED, 2);
    BOOTS(NULL, "{\"dest\":\"/media/ana/Bac", SET(J1("", "")), BKJ_DAMAGED, 2);
    /* a newer one: only the first job, from backup.json, and nothing is written */
    BOOTS("{\"version\":2,\"jobs\":{\"x\":1}}", OURS, SET(J1("", A_(EV("daily", "null", "false")))), BKJ_NEWER, 0);
    BOOTS("{\"version\":2}", NULL, SET(J1("", "")), BKJ_NEWER, 0);
    BOOTS("{\"version\":2}", "", SET(J1("", "")), BKJ_NEWER, 0);

    /* rev: one more when it is written, and the first one is 1 */
    BkjSet s;
    int set;
    Disk d = { copy(FULL), copy(OLDER2), NULL, NULL };
    boot(&d, -1, &s, &set); CHECK(s.rev == 13 && strstr(d.jobs, "\"rev\": 13") && strstr(d.old, "\"jobs\": 13"), "rev %d", s.rev); bkj_free(&s); disk_free(&d);
    boot(&d, -1, &s, &set); CHECK(s.rev == 1 && strstr(d.jobs, "\"rev\": 1,"), "rev %d", s.rev); bkj_free(&s); disk_free(&d);
}

/* a set at random, as the file */
static char *any_text(int first) {
    static const char *const rels[] = { "Documents", "Documents/Clients", "Pictures", "Projects", "a", "a/b", "a \\\"q\\\\", "\xc3\xb1" }, *const iv[] = { "hourly", "daily", "weekly", "manual" };
    char *t = fmt("{\"version\":1,\"rev\":%u,\"pauseOnBattery\":%s,\"off\":%s,\"jobs\":[", rnd(999), rnd(2) ? "true" : "false", rnd(4) ? "false" : "true"), *u;
    int n = (int)rnd(4), did = 0;
#define ADD(...) do { char *m_ = fmt(__VA_ARGS__); u = fmt("%s%s", t, m_); free(m_); free(t); t = u; } while (0)
    for (int i = 0; i < n; i++) {
        int one = first && !did && rnd(2);
        did |= one;
        int whole = one ? rnd(3) != 0 : rnd(3) == 0;
        ADD("%s{\"id\":\"%08x\",\"name\":\"%s\",\"icon\":\"code\",\"sources\":[", i ? "," : "", one ? 0u : (unsigned)i + 1, one ? "" : "Job");
        if (whole) ADD("\"\""); else for (unsigned k = 0, m = 1 + rnd(3); k < m; k++) ADD("%s\"%s\"", k ? "," : "", rels[rnd(8)]);
        ADD("],\"exclude\":[");
        for (unsigned k = 0, m = rnd(3); k < m; k++) ADD("%s\"%s\"", k ? "," : "", rels[rnd(8)]);
        ADD("],\"dests\":[");
        for (unsigned k = 0, m = rnd(5); k < m; k++) {
            unsigned v = rnd(4);
            ADD("%s{\"id\":\"%08x\",\"path\":\"/media/%c\",\"include\":", k ? "," : "", 0x1000 * ((unsigned)i + 1) + k, 'A' + (int)k);
            if (rnd(2)) ADD("null"); else { ADD("["); for (unsigned q = 0, w = rnd(4); q < w; q++) ADD("%s\"%s\"", q ? "," : "", rels[rnd(8)]); ADD("]"); }
            if (v == 1 || v == 2) { if (rnd(2)) ADD(",\"interval\":\"%s\",\"at\":\"%02u:%02u\"", iv[v], rnd(24), rnd(60)); else ADD(",\"interval\":\"%s\",\"at\":null", iv[v]); } else ADD(",\"interval\":\"%s\",\"at\":null", iv[v]);
            ADD(",\"encrypt\":%s}", rnd(3) ? "false" : "true");
        }
        ADD("]}");
    }
    ADD("]}");
    return t;
}
static const BkjJob *first_of(const BkjSet *s) { for (int i = 0; i < s->njobs; i++) if (!strcmp(s->j[i].id, BKJ_FIRST)) return &s->j[i]; return NULL; }
static const BkjDest *dest_of(const BkjSet *s, const char *path) {
    const BkjJob *j = first_of(s);
    for (int k = 0; j && k < j->ndests; k++) if (!strcmp(j->d[k].path, path)) return &j->d[k];
    return NULL;
}

/* there and back at random, with the power going too: nothing the older LordOS wasn't told of is ever lost */
static void journeys(int rounds) {
    static Config c, was;
    int took = 0, restarts = 0;
    for (int r = 0; r < rounds; r++) {
        char *t = any_text(1);
        BkjSet s = get(t), b, a;
        free(t);
        Disk d = { bkj_text(&s), bkj_old_text(&s), NULL, NULL };
        CHECK(d.jobs && d.old, "a random set can be written");
        load_config(d.old, &c);
        was = c;
        for (unsigned k = 1 + rnd(3); k; k--) {                 /* what the person does there */
            switch (rnd(9)) {
            case 0: c.interval = (int[]){ 0, 3600, 86400, 604800 }[rnd(4)]; break;
            case 1: c.battery_pause = !c.battery_pause; break;
            case 2: c.encrypt = !c.encrypt; break;
            case 3: snprintf(c.dest, sizeof c.dest, "/media/%c", 'A' + (int)rnd(8)); break;
            case 4: c.dest[0] = 0; break;
            case 5: if (c.nexcl) c.nexcl--; break;
            case 6: snprintf(c.excl[c.nexcl++], 256, "x%u", rnd(9)); break;
            case 7: t = config_text(&c); load_config(t, &c); free(t); restarts++; break;
            default: break;
            }
        }
        put(&d.old, config_text(&c));
        int set;
        for (unsigned k = rnd(3); k; k--) { boot(&d, (int)rnd(2), &b, &set); bkj_free(&b); }
        boot(&d, -1, &a, &set);
        CHECK(set == BKJ_OK && !d.jobs_bad && !d.old_bad, "journey %d", r);
        took += !alike(&s, &a);
        /* the other jobs are as they were */
        for (int i = 0; i < s.njobs; i++) {
            const BkjJob *j = &s.j[i], *q = NULL;
            for (int k = 0; k < a.njobs; k++) if (!strcmp(a.j[k].id, j->id)) q = &a.j[k];
            CHECK(q != NULL, "journey %d: a job is gone", r);
            if (!q || !strcmp(j->id, BKJ_FIRST)) continue;
            BkjSet x = { .njobs = 1, .j = (BkjJob *)j }, y = { .njobs = 1, .j = (BkjJob *)q };
            CHECK(alike(&x, &y), "journey %d: another job changed", r);
        }
        CHECK(a.njobs == s.njobs || (a.njobs == s.njobs + 1 && !first_of(&s)), "journey %d: jobs", r);
        /* and so are the first one's destinations, but for the one that LordOS had and changed for another */
        const BkjJob *j = first_of(&s);
        for (int k = 0; j && k < j->ndests; k++) {
            const BkjDest *o = &j->d[k], *n = dest_of(&a, o->path);
            if (!n) { CHECK(!strcmp(o->path, was.dest) && c.dest[0] && strcmp(c.dest, was.dest), "journey %d: %s is gone\n%s", r, o->path, d.old); continue; }
            CHECK(!strcmp(n->id, o->id) && (!o->encrypt || n->encrypt) && !!n->incl == !!o->incl && n->nincl == o->nincl, "journey %d: %s isn't the same", r, o->path);
            if (k) CHECK(!strcmp(o->path, c.dest) || (n->interval == o->interval && n->at == o->at && n->encrypt == o->encrypt), "journey %d: %s changed", r, o->path);
        }
        if (c.dest[0]) CHECK(dest_of(&a, c.dest) != NULL, "journey %d: what was chosen there isn't here", r);
        if (j && j->nexcl && !first_of(&a)->nexcl) CHECK(c.dest[0] && !c.nexcl, "journey %d: exclusions lost", r);
        if (s.off != a.off) CHECK(s.off && c.interval && c.dest[0], "journey %d: off", r);
        /* and the older one, with what is written now, has what it had: another journey changes nothing */
        load_config(d.old, &c);
        t = config_text(&c);
        put(&d.old, t);
        boot(&d, -1, &b, &set);
        CHECK(alike(&a, &b), "journey %d: only going there changes something", r);
        bkj_free(&a); bkj_free(&b); bkj_free(&s); disk_free(&d);
    }
    CHECK(rounds < 100 || (took > rounds / 4 && restarts > rounds / 20), "the journeys do something: %d %d", took, restarts);
}

/* ================= what isn't in the home (17.1) ================= */

#define PL(n, path, uuid, sub, more) "{\"n\":" #n ",\"path\":\"" path "\",\"uuid\":\"" uuid "\",\"sub\":\"" sub "\"" more "}"
#define P1 PL(10000001, "/media/ana/Data/Code", "0f3c2a1e-5b77", "Code", "")
#define P2 PL(20000002, "/srv/projects/plan.ods", "77AC-21F0", "projects/plan.ods", ",\"file\":true")
#define FAR "{\"id\":\"4b11d0aa\",\"path\":\"/srv/copies\",\"uuid\":\"77AC-21F0\",\"sub\":\"copies\"," HOURLY "}"
#define OUTSIDE SET("{\"id\":\"9b1d22f7\",\"name\":\"Work\",\"icon\":\"code\",\"sources\":[\"Projects\"," P1 "," P2 "],\"exclude\":[\".lordos-places/10000001/node_modules\"],\"dests\":[" \
    FAR ",{\"id\":\"77c1b0e4\",\"path\":\"/media/ana/Travel\",\"include\":[\".lordos-places/10000001/website\"],\"interval\":\"daily\",\"at\":null,\"encrypt\":true}]}")

/* what the window sends, as lord-server takes it. code: it is refused */
static BkjSet sent(const char *t, const BkjSet *old, const char *code) {
    BkjSet s;
    int r = rd(t, 1, &s);
    CHECK(!r, "the window's: %s\n%s", err, t);
    if (r) return s;
    err[0] = 0;
    r = bkj_fill(&s, old, err, sizeof err);
    CHECK(code ? r == -1 && lerr_has(err, code) : !r, "%d %s, not %s: %s", r, err, code ? code : "good", t);
    if (r) bkj_free(&s);
    return s;
}
static void outside(void) {
    /* until backup.c knows of them they are refused, in the file too: a backup without one would be told as whole */
    bkj_outside = 0;
    NO(OUTSIDE, "backup.sourceOutside");
    bkj_outside = 1;

    BkjSet s = get(OUTSIDE), a;
    BkjJob *j = &s.j[0];
    char *t = bkj_text(&s), b[32];
    const BkjSource *p = &j->src[1], *q = &j->src[2];
    CHECK(j->nsrc == 3 && !p->rel && p->n == 10000001 && !strcmp(p->path, "/media/ana/Data/Code") && !strcmp(p->uuid, "0f3c2a1e-5b77") && !strcmp(p->sub, "Code") && !p->empty && !p->file, "the first");
    CHECK(!q->rel && q->n == 20000002 && q->file && !strcmp(q->uuid, "77AC-21F0") && !strcmp(j->d[0].uuid, "77AC-21F0") && !strcmp(j->d[0].sub, "copies") && !j->d[1].uuid[0], "the second, and a destination");
    CHECK(!strcmp(bkj_at(p, b), ".lordos-places/10000001") && !strcmp(bkj_at(&j->src[0], b), "Projects") && bkj_covers(p, ".lordos-places/10000001/a") && !bkj_covers(p, ".lordos-places/100000011"), "where they are");
    CHECK(bkj_place_find(j, "77AC-21F0", "projects/plan.ods") == 2 && bkj_place_find(j, "77AC-21F0", "projects") == -1, "found again");
    CHECK(t && !bkj_parse(t, strlen(t), 0, &a, err, sizeof err) && same(&s, &a), "round trip: %s\n%s", err, t ? t : "none");
    bkj_free(&a);
    free(t);
    /* an older LordOS doesn't write there */
    char *o = bkj_old_text(&s);
    CHECK(o && !strstr(o, "/srv/"), "%s", o);
    free(o);

    /* the file's */
    static const struct { const char *was, *to, *code; } bad[] = {
        { "\"n\":20000002", "\"n\":10000001", "backup.badConfig" }, { "\"n\":20000002", "\"n\":2", "backup.badConfig" }, { "\"n\":20000002", "\"n\":999999", "backup.badConfig" }, { "\"n\":20000002", "\"n\":100000000", "backup.badConfig" },
        { "\"n\":20000002", "\"n\":20000002.5", "backup.badConfig" }, { "\"n\":20000002", "\"n\":1e300", "backup.badConfig" }, { "\"n\":20000002", "\"n\":\"20000002\"", "backup.badConfig" }, { "\"n\":20000002,", "", "backup.badConfig" },
        { "/media/ana/Data/Code", "media", "backup.badPath" }, { "/media/ana/Data/Code", "/a/../b", "backup.badPath" }, { "\"path\":\"/media/ana/Data/Code\",", "", "backup.badPath" },
        { "\"uuid\":\"0f3c2a1e-5b77\",", "", "backup.badConfig" }, { "0f3c2a1e-5b77", "", "backup.badConfig" }, { "0f3c2a1e-5b77", "../x", "backup.badConfig" }, { "0f3c2a1e-5b77", "a b", "backup.badConfig" },
        { "\"sub\":\"Code\"", "\"sub\":\"../Code\"", "backup.badConfig" }, { ",\"sub\":\"Code\"", "", "backup.badConfig" }, { "\"file\":true", "\"file\":1", "backup.badConfig" }, { "\"file\":true", "\"empty\":\"yes\"", "backup.badConfig" },
        { ",\"sub\":\"copies\"", "", "backup.badConfig" }, { "\"uuid\":\"77AC-21F0\",\"sub\":\"copies\"", "\"sub\":\"copies\"", "backup.badConfig" },
    };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) { t = with(OUTSIDE, bad[i].was, bad[i].to); no(__LINE__, t, 0, -1, bad[i].code); free(t); }
    t = with(OUTSIDE, "\"sub\":\"Code\"", "\"sub\":\"\",\"empty\":true"); a = get(t); free(t);
    CHECK(!a.j[0].src[1].sub[0] && a.j[0].src[1].empty == 1, "all of a disk; and right to be empty");
    bkj_free(&a);

    /* the window's: what lord-server knows isn't the window's to say */
    char *u = with(OUTSIDE, "0f3c2a1e-5b77", "another"), *v = with(u, "\"sub\":\"Code\"", "\"sub\":\"Other\",\"empty\":true"), *w = with(v, "/media/ana/Data/Code", "/media/ana/Else"),
         *x = with(w, ",\"file\":true", ""), *y = with(x, "\"uuid\":\"77AC-21F0\",\"sub\":\"copies\"", "\"uuid\":\"x\",\"sub\":\"y\"");
    a = sent(y, &s, NULL);
    CHECK(a.j[0].src[1].empty == 1, "empty is the person's word");
    if (a.j) a.j[0].src[1].empty = 0;
    CHECK(same(&a, &s), "all the rest is as it was");
    bkj_free(&a);
    free(u); free(v); free(w); free(x); free(y);
    /* a destination given another path is one that nobody looked at */
    t = with(OUTSIDE, "/srv/copies", "/srv/more");
    a = sent(t, &s, NULL);
    CHECK(!a.j[0].d[0].uuid[0] && !a.j[0].d[0].sub[0], "another disk");
    bkj_free(&a); free(t);

    /* A new one: the window's number is only for its message, and its marks and exclusions come with it */
#define NEWP(n) "{\"n\":" #n ",\"path\":\"/srv/new\",\"uuid\":\"mine\"}"
    t = with(OUTSIDE, P2, NEWP(1)); u = with(t, "[\".lordos-places/10000001/website\"]", "[\".lordos-places/1/a\",\".lordos-places/1\",\".lordos-places/10000001/b\"]"); w = with(u, "/node_modules\"", "/node_modules\",\".lordos-places/1/x\",\".lordos-places/11/x\"");
    a = sent(w, &s, NULL);
    int n = a.j[0].src[2].n;
    char *m1 = fmt(".lordos-places/%d/a", n), *m2 = fmt(".lordos-places/%d", n), *m3 = fmt(".lordos-places/%d/x", n);
    const BkjDest *d = &a.j[0].d[1];
    CHECK(n >= BKJ_PLACE && n <= BKJ_PLACE_MAX && !a.j[0].src[2].uuid && !strcmp(a.j[0].src[2].path, "/srv/new") && !bkj_text(&a), "a new one, that isn't written until it was looked at: %d", n);
    CHECK(!strcmp(d->incl[0], m1) && !strcmp(d->incl[1], m2) && !strcmp(d->incl[2], ".lordos-places/10000001/b") && !strcmp(a.j[0].excl[1], m3) && !strcmp(a.j[0].excl[2], ".lordos-places/11/x"), "%s %s %s", d->incl[0], d->incl[1], a.j[0].excl[1]);
    free(m1); free(m2); free(m3); free(t); free(u); free(w);
    CHECK(bkj_place_set(&a.j[0].src[2], "/srv/a\nb", "u", "s", 0) == -1 && bkj_place_set(&a.j[0].src[2], "/srv/new", "", "s", 0) == -1 && !a.j[0].src[2].uuid, "a name that the file can't have");
    /* one that is being looked at goes back with its number, though it has no uuid yet */
    t = with(OUTSIDE, P2, "{\"n\":%d,\"path\":\"/srv/new\"}"); u = fmt(t, n);
    BkjSet c = sent(u, &a, NULL);
    CHECK(c.j[0].src[2].n == n && !c.j[0].src[2].uuid, "%d", c.j[0].src[2].n);
    bkj_free(&c);
    CHECK(!bkj_place_set(&a.j[0].src[2], "/srv/new", "77AC-21F0", "new", 0) && (x = bkj_text(&a)) != NULL, "and now it is");
    c = get(x);
    CHECK(same(&a, &c), "and is read");
    free(x); bkj_free(&c); bkj_free(&a);
    /* one that isn't there, or that is another job's, isn't taken by its number */
    (void)sent(u, &s, "backup.badConfig");
    (void)sent(OUTSIDE, NULL, "backup.badConfig");
    free(t); free(u);
    t = with(OUTSIDE, P2, "{\"n\":5}"); (void)sent(t, &s, "backup.badConfig"); free(t);
    /* Never one that was given before, also when nobody remembers it: the settings are lost, and the backups aren't. (A file is linked with the one before by its path) */
    t = with(OUTSIDE, P2, NEWP(1) "," NEWP(2));
    static int seen[2000];
    int twice = 0;
    for (int i = 0; i < 1000; i++) { a = sent(t, &s, NULL); for (int k = 0; k < 2; k++) seen[2 * i + k] = a.j[0].src[2 + k].n; bkj_free(&a); }
    for (int i = 0; i < 2000; i++) for (int k = 0; k < i; k++) twice += seen[i] == seen[k];
    CHECK(twice < 3, "drawn, and not counted: %d of 2000 twice", twice);         /* 0.02 are to be expected */
    free(t);
    /* longer than what the file takes, with its own number */
    char longest[245]; memset(longest, 'e', 244); longest[244] = 0;
    t = with(OUTSIDE, P2, NEWP(1)); u = fmt("/node_modules\",\".lordos-places/1/%.*s\"", 238, longest); w = with(t, "/node_modules\"", u); (void)sent(w, &s, "backup.badExclusion"); free(t); free(u); free(w);
    /* a mark is under a source of its own kind */
    static const char *const marks[] = { ".lordos-places/20000002/x", ".lordos-places", ".lordos-places/1" };
    for (size_t i = 0; i < 3; i++) {
        char *m = fmt(SET("{\"id\":\"00000000\",\"name\":\"\",\"icon\":\"\",\"sources\":[\"\"," P1 "],\"exclude\":[],\"dests\":[{\"path\":\"/m\",\"include\":[\"%s\"],\"interval\":\"manual\",\"at\":null,\"encrypt\":false}]}"), marks[i]);
        no(__LINE__, m, 1, -1, "backup.badPath");
        free(m);
    }
    /* the home, chosen as itself beside a place, stays a choice: not "everything" */
    a = get(SET("{\"id\":\"00000000\",\"name\":\"\",\"icon\":\"\",\"sources\":[\"\"," P1 "],\"exclude\":[],\"dests\":[{\"id\":\"00000001\",\"path\":\"/m\",\"include\":[\"\"],\"interval\":\"manual\",\"at\":null,\"encrypt\":false}]}"));
    x = bkj_text(&a);
    o = bkj_old_text(&a);
    CHECK(a.j[0].d[0].incl && a.j[0].d[0].nincl == 1 && strstr(x, "\"include\": [\"\"]") && !strstr(o, "\"dest\""), "%s", x);
    free(x); free(o); bkj_free(&a);
    /* an older LordOS that changed what it knows leaves the places as they are */
    a = get(SET("{\"id\":\"00000000\",\"name\":\"\",\"icon\":\"\",\"sources\":[\"\"," P1 "],\"exclude\":[],\"dests\":[" A "]}"));
    o = bkj_old_text(&a);
    CHECK(strstr(o, "/media/ana/Backup") != NULL, "outside sources don't change what it is given: %s", o);
    static const char old[] = "{\"dest\":\"/media/ana/Backup\",\"interval\":\"daily\",\"pauseOnBattery\":true,\"encrypt\":false,\"exclude\":[\"x\"]}";
    CHECK(bkj_adopt(&a, old, strlen(old)) == 1 && a.j[0].nsrc == 2 && a.j[0].src[1].n == 10000001 && a.j[0].d[0].interval == 86400, "and what it changes is only its own");
    free(o); bkj_free(&a);

    /* the same folder of a disk by two paths is one */
    BkjDest e = { .path = "/srv/a", .uuid = "u", .sub = "x" }, f = { .path = "/mnt/b", .uuid = "u", .sub = "x" }, g = { .path = "/mnt/b", .uuid = "u", .sub = "y" }, h = { .path = "/m" }, i = { .path = "/n" };
    CHECK(bkj_same(&e, &f) && !bkj_same(&e, &g) && !bkj_same(&h, &i), "two paths");
    bkj_free(&s);
}

/* ================= what the engine gets, and where ================= */

static void effective_is(int line, const char *src, const char *excl, const char *incl, const char *want) {
    char *t = fmt(TOP "{\"id\":\"00000001\",\"name\":\"n\",\"icon\":\"\",\"sources\":[%s],\"exclude\":[%s],\"dests\":[{\"id\":\"00000002\",\"path\":\"/m\",\"include\":%s,\"interval\":\"manual\",\"at\":null,\"encrypt\":false}]}]}", src, excl, incl);
    BkjSet s = get(t);
    const char **v = (const char **)t;
    int n = 7, r = bkj_effective(&s.j[0], &s.j[0].d[0], &v, &n);
    char *has = strdup(r ? "nothing" : !v ? "all" : "");
    CHECK((r != 0 || !v) == !n, "line %d: %d of %p", line, n, (void *)v);
    for (int i = 0; !r && i < n; i++) { char *u = fmt("%s%s%s", has, i ? " " : "", v[i]); free(has); has = u; }
    CHECK(!strcmp(has, want), "line %d: %s, not %s", line, has, want);
    free(has); free(v); bkj_free(&s); free(t);
}
#define EFF(src, excl, incl, want) effective_is(__LINE__, src, excl, incl, want)
static void engine_gets(void) {
    EFF("\"\"", "", "null", "all");
    EFF("\"\"", "\"a\"", "null", "all");
    EFF("\"\"", "", "[\"\"]", "all");
    EFF("\"a\",\"b/c\"", "", "null", "a b/c");
    EFF("\"\"", "", "[\"a\",\"b\"]", "a b");
    EFF("\"\"", "", "[\"a/x\",\"a\",\"a/y\",\"ab\",\"a\"]", "a ab");
    EFF("\"\"", "", "[]", "nothing");
    EFF("", "", "null", "nothing");
    EFF("", "", "[\"a\"]", "nothing");
    EFF("\"a\",\"b\"", "", "[\"a/x\",\"c\",\"bb\"]", "a/x");          /* only what is under a source */
    EFF("\"a\"", "", "[\"c\"]", "nothing");
    EFF("\"a/b\",\"a/c\",\"d\"", "", "[\"a\"]", "a/b a/c");           /* a source taken in part: never more than the job */
    EFF("\"a\"", "", "[\"\"]", "a");
    EFF("\"a\",\"b\"", "\"a\"", "null", "b");
    EFF("\"a\"", "\"a\"", "null", "nothing");
    EFF("\"a\"", "\"a/b\"", "null", "a");
    EFF("\"\"", "\"a\"", "[\"a/b\"]", "nothing");
    EFF("\"\"", "\"a\"", "[\"ab\"]", "ab");
    /* what isn't in the home: a mark on the home isn't one on it, and the other way round */
#define P(n) "{\"n\":100000" #n ",\"path\":\"/srv/" #n "\",\"uuid\":\"u\",\"sub\":\"" #n "\"}"
    EFF("\"a\"," P(1), "", "null", "a .lordos-places/1000001");
    EFF(P(1), "", "null", ".lordos-places/1000001");
    EFF("\"\"," P(1), "", "null", "all");
    EFF("\"\"," P(1), "", "[\"\"]", "");
    EFF("\"\"," P(1) "," P(2), "", "[\"\",\"a\",\".lordos-places/1000002/x\"]", " .lordos-places/1000002/x");
    EFF("\"\"," P(1), "", "[\"\",\".lordos-places/1000001\"]", " .lordos-places/1000001");
    EFF("\"\"," P(1), "", "[\"a\"]", "a");
    EFF("\"\"," P(1), "", "[\".lordos-places/1000001/x\",\".lordos-places/1000001/y\"]", ".lordos-places/1000001/x .lordos-places/1000001/y");
    EFF("\"\"," P(1) "," P(11), "", "[\".lordos-places/10000011\"]", ".lordos-places/10000011");      /* one name that begins as another */
    EFF(P(1) "," P(11), "", "[\"\"]", "nothing");
    EFF("\"\"", "", "[\".lordos-places/1000001\"]", "nothing");                                   /* one that was taken out of the job */
    EFF(P(1) "," P(2), "\".lordos-places/1000001\"", "null", ".lordos-places/1000002");
    EFF(P(1), "\".lordos-places/1000001\"", "null", "nothing");
#undef P

    BkjJob j = { .id = BKJ_FIRST }, k = { .id = "9b1d22f7" }, z = { .id = "" };
    char out[32];
    CHECK(!bkj_folder(&j, "pc", "ana", out, sizeof out) && !strcmp(out, "pc-ana"), "%s", out);
    CHECK(!bkj_folder(&k, "pc", "ana", out, sizeof out) && !strcmp(out, "pc-ana~9b1d22f7"), "%s", out);
    CHECK(!bkj_folder(&k, "pc", "ana", out, 16) && bkj_folder(&k, "pc", "ana", out, 15) == -1 && !out[0] && bkj_folder(&k, "pc", "ana", out, 0) == -1, "room");
    CHECK(bkj_folder(&z, "pc", "ana", out, sizeof out) == -1 && !out[0], "without an id it isn't the first one's");
    static const char *const yes[] = { "pc-ana", "pc-ana~9b1d22f7", "my-old-pc-ana_1", "PC_1-a", "a-b" }, *const no[] = { "", "pc", "pc-", "-ana", "pc-ana~", "pc-ana~9b1d22f", "pc-ana~9b1d22f77", "pc-ana~9B1D22F7", "pc-ana~9b1d22f7~9b1d22f7",
        "~9b1d22f7", "../pc-ana", "pc-ana/..", ".pc-ana", "pc-ana ", "pc-\xc3\xb1", "." , "..", "2026-01-01-000000/x-y" };
    for (int i = 0; i < 5; i++) CHECK(bkj_folder_ok(yes[i]), "%s", yes[i]);
    for (size_t i = 0; i < sizeof no / sizeof *no; i++) CHECK(!bkj_folder_ok(no[i]), "%s", no[i]);
    char big[BKJ_FOLDER + 1];
    memset(big, 'a', sizeof big); big[1] = '-'; big[BKJ_FOLDER] = 0;
    CHECK(!bkj_folder_ok(big), "too long"); big[BKJ_FOLDER - 1] = 0; CHECK(bkj_folder_ok(big), "the longest");
    CHECK(bkj_folder(&k, "../x", "ana", out, sizeof out) == -1 && bkj_folder(&j, "pc", "ana~9b1d22f7", out, sizeof out) == -1 && !out[0], "parts");
}

/* ================= when ================= */

static void zone(const char *tz) { setenv("TZ", tz, 1); tzset(); }
static long day_of(time_t t) { struct tm m; localtime_r(&t, &m); m.tm_hour = m.tm_min = m.tm_sec = 0; m.tm_isdst = 0; return (long)(timegm(&m) / 86400); }
static int minute_of(time_t t) { struct tm m; localtime_r(&t, &m); return m.tm_hour * 60 + m.tm_min; }

static void due(void) {
    enum { H = 3600, DD = 86400, W = 7 * DD };
    const time_t n = 1798500000, s0 = n - 10 * W;           /* the session began long ago */
    zone("UTC0");
    CHECK(bkj_due(0, -1, n - W, 0, 0, 0, s0, n) == 0 && bkj_due(0, 180, 0, n, 1, 1, s0, n) == 0, "by hand: never");
    CHECK(bkj_due(H, -1, n - 100, 0, 0, 0, s0, n) == n - 100 + H && bkj_due(DD, -1, n - 100, 0, 0, 0, s0, n) == n - 100 + DD && bkj_due(W, -1, n - 100, 0, 0, 0, s0, n) == n - 100 + W, "as today");
    CHECK(bkj_due(H, -1, n - W, 0, 0, 0, s0, n) == n - W + H, "late: it is due already");
    CHECK(bkj_due(H, -1, 0, 0, 0, 0, s0, n) == n && bkj_due(DD, 180, 0, 0, 0, 0, s0, n) == n, "none yet: now, also with a time");
    /* today's waits */
    CHECK(bkj_due(H, -1, n - W, 0, 0, 0, n - 10, n) == n + 290 && bkj_due(H, -1, 0, 0, 0, 0, n, n) == n + 300, "5 minutes after the session starts");
    CHECK(bkj_due(H, -1, n - W, n - 10, 1, 0, s0, n) == n + 890 && bkj_due(H, -1, n - W, n - 10, 0, 1, s0, n) == n + 290 && bkj_due(H, -1, n - W, n - 10, 1, 1, s0, n) == n + 890, "15 after a failure, 5 without the disk");
    CHECK(bkj_due(H, -1, n - W, n - 10, 0, 0, s0, n) == n - W + H, "one that was stopped to restore goes on at once");
    CHECK(bkj_due(H, -1, n - 10, n - 20, 1, 0, s0, n) == n - 10 + H, "and none is sooner for having failed");
    CHECK(bkj_due(H, -1, n - W, 0, 1, 1, s0, n) == n - W + H, "Copy now forgets the last try");
    /* at */
    time_t mid = n - n % DD;
    CHECK(bkj_due(DD, 180, mid + 3 * H, 0, 0, 0, s0 - W, n) == mid + DD + 3 * H, "exactly then: the next one is tomorrow");
    CHECK(bkj_due(DD, 180, mid + 3 * H - 1, 0, 0, 0, s0 - W, n) == mid + 3 * H && bkj_due(DD, 180, mid + 3 * H + 59, 0, 0, 0, s0, n) == mid + DD + 3 * H, "the first time after it");
    CHECK(bkj_due(DD, 0, mid + 5, 0, 0, 0, s0, n) == mid + DD && bkj_due(DD, 1439, mid + 5, 0, 0, 0, s0 - W, n) == mid + 1439 * 60, "midnight, and a minute before");
    CHECK(bkj_due(W, 180, mid + 3 * H + 600, 0, 0, 0, s0, n) == mid + W + 3 * H, "a week");
    CHECK(bkj_due(W, 180, mid - DD + 14 * H, 0, 0, 0, s0, n) == mid + 6 * DD + 3 * H, "the first one from 6 and a half days");
    CHECK(bkj_due(W, 180, mid - DD + 16 * H, 0, 0, 0, s0, n) == mid + 7 * DD + 3 * H, "and not a sooner one");
    CHECK(bkj_due(H, 180, n - 100, 0, 0, 0, s0, n) == n - 100 + H && bkj_due(DD, 1440, n - 100, 0, 0, 0, s0, n) == n - 100 + DD, "a time that isn't one");
    /* a clock that was wrong: never a wait of years, nor one backup after another */
    CHECK(bkj_due(H, -1, n + 9 * 365 * (time_t)DD, 0, 0, 0, s0, n) == n && bkj_due(DD, 180, n + 9 * 365 * (time_t)DD, 0, 0, 0, s0, n) == n, "the last one is in 2036: now");
    CHECK(bkj_due(H, -1, n + W, n - 60, 0, 0, s0, n) == n - 60 + H, "and once that is made, in an hour");
    CHECK(bkj_due(H, -1, n - W, n + W, 1, 1, s0, n) == n - W + H && bkj_due(H, -1, n - W, 0, 0, 0, n + W, n) == n - W + H, "a try or a start that haven't come");
    CHECK(bkj_due(H, -1, -5, -5, 1, 1, -5, n) == n && bkj_due(H, -1, 0, 0, 0, 0, 0, 0) > 0, "never \"by hand\" by mistake");
    for (int i = 0; i < 20000; i++) {
        int iv = (int[]){ H, DD, W }[rnd(3)], at = (int)rnd(1445) - 2;
        time_t v[3];
        for (int k = 0; k < 3; k++) v[k] = rnd(3) ? n - (time_t)rnd(3 * W) : rnd(2) ? 0 : n + (time_t)rnd(3 * W);
        time_t x = bkj_due(iv, at, v[0], v[1], (int)rnd(2), (int)rnd(2), v[2], n);
        CHECK(x > 0 && x <= n + W + DD + 900, "at most a week and a day away: %lld", (long long)(x - n));
    }

    /* two years, day by day, in places whose clock changes: once a day, at that time, and the day that hasn't it, when the clock jumps */
    static const char *const zones[] = { "UTC0", "EST5EDT,M3.2.0,M11.1.0", "CET-1CEST,M3.5.0,M10.5.0/3", "AEST-10AEDT,M10.1.0,M4.1.0/3", "<+1030>-10:30<+11>-11,M10.1.0,M4.1.0" /* half an hour */,
        "<-04>4<-03>,M9.1.6/24,M4.1.6/24" /* at midnight */, "IST-1GMT0,M10.5.0,M3.5.0/1" /* its winter is the exception */, "<+0545>-5:45" };
    static const int ats[] = { 0, 1, 30, 59, 60, 90, 119, 120, 150, 179, 180, 181, 810, 1380, 1410, 1439 };
    int jumped = 0, twice = 0;
    for (size_t z = 0; z < sizeof zones / sizeof *zones; z++) {
        zone(zones[z]);
        for (size_t q = 0; q < sizeof ats / sizeof *ats; q++) for (int wk = 0; wk < 2; wk++) {
            int at = ats[q], step = wk ? 7 : 1;
            time_t t = bkj_due(DD, at, n, 0, 0, 0, 0, n + 60);
            for (int i = 0; i < 740 / step; i++) {
                time_t ok = t + 1 + (time_t)rnd(3000), u = bkj_due(wk ? W : DD, at, ok, t, 0, 0, 0, ok);
                CHECK(day_of(u) == day_of(t) + step, "%s at %d: from day %ld to %ld (%lld)", zones[z], at, day_of(t), day_of(u), (long long)u);
                if (minute_of(u) != at || u % 60) {
                    /* the clock jumps at u, over it */
                    CHECK(!(u % 60) && ((minute_of(u - 1) < at && minute_of(u) > at) || (day_of(u - 1) < day_of(u) && minute_of(u) > at)), "%s: %d isn't %d", zones[z], minute_of(u), at);
                    jumped++;
                }
                time_t back = u - 3600;
                if (minute_of(back) == at && day_of(back) == day_of(u)) { CHECK(0, "%s: the second one of the day", zones[z]); }
                back = u + 3600;
                twice += minute_of(back) == at;
                t = u;
            }
        }
    }
    CHECK(jumped > 10 && twice > 10, "the changes were seen: %d %d", jumped, twice);
    /* off at that time: as soon as it is on */
    zone("CET-1CEST,M3.5.0,M10.5.0/3");
    CHECK(bkj_due(DD, 180, n - 3 * DD, 0, 0, 0, n - 1000, n) < n, "missed");
    zone("UTC0");
}

/* ================= the same disk, on a made-up /sys ================= */

static char base[PATH_MAX];
static char *at(const char *f, ...) {
    static char p[8][PATH_MAX];
    static int k;
    k = (k + 1) & 7;
    int n = snprintf(p[k], PATH_MAX, "%s/", base);
    va_list ap;
    va_start(ap, f);
    if (vsnprintf(p[k] + n, PATH_MAX - (size_t)n, f, ap) < 0) abort();
    va_end(ap);
    return p[k];
}
static void dirs(const char *p) {              /* and those above it */
    char t[PATH_MAX];
    snprintf(t, sizeof t, "%s", p);
    for (char *c = t + strlen(base) + 1; (c = strchr(c, '/')); *c++ = '/') { *c = 0; mkdir(t, 0700); }
    mkdir(t, 0700);
}
static void file(const char *p, const char *text) {
    int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    CHECK(fd >= 0 && write(fd, text, strlen(text)) == (ssize_t)strlen(text), "%s", p);
    if (fd >= 0) close(fd);
}
static void link_to(const char *to, const char *p) { CHECK(!symlink(to, p), "%s: %s", p, strerror(errno)); }

static struct { char path[PATH_MAX]; dev_t dev, rdev; } fake[64];
static int nfake;
int __real_stat(const char *restrict p, struct stat *restrict st);
int __wrap_stat(const char *restrict p, struct stat *restrict st);
int __wrap_stat(const char *restrict p, struct stat *restrict st) {
    int r = __real_stat(p, st);
    for (int i = 0; i < nfake; i++) if (!strcmp(fake[i].path, p)) {
        if (r) memset(st, 0, sizeof *st);
        if (!r) st->st_dev = fake[i].dev;
        if (fake[i].rdev) { st->st_mode = S_IFBLK | 0600; st->st_rdev = fake[i].rdev; r = 0; }
    }
    return r;
}
static void is_on(const char *p, unsigned ma, unsigned mi) { dirs(p); snprintf(fake[nfake].path, PATH_MAX, "%s", p); fake[nfake++].dev = makedev(ma, mi); }
static void is_dev(const char *p, unsigned ma, unsigned mi) { snprintf(fake[nfake].path, PATH_MAX, "%s", p); fake[nfake++].rdev = makedev(ma, mi); }
/* a block device: its folder below devices/, its number, what it is made of (names, NULL) */
static void block(const char *in, unsigned ma, unsigned mi, int part, const char *const *of) {
    char *d = at("sys/devices/%s", in), *name = strrchr(d, '/') + 1;
    dirs(at("sys/devices/%s/slaves", in));
    if (part) { rmdir(at("sys/devices/%s/slaves", in)); file(at("sys/devices/%s/partition", in), "1\n"); }
    link_to(d, at("sys/dev/block/%u:%u", ma, mi));
    link_to(d, at("sys/class/block/%s", name));
    for (; of && *of; of++) { char to[PATH_MAX]; CHECK(realpath(at("sys/class/block/%s", *of), to) != NULL, "%s", *of); link_to(to, at("sys/devices/%s/slaves/%s", in, *of)); }
}
#define OF(...) (const char *const[]){ __VA_ARGS__, NULL }
static int sd(const char *a, const char *b) {
    int x = bkj_same_disk(at("m/%s", a), at("m/%s", b)), y = bkj_same_disk(at("m/%s", b), at("m/%s", a));
    CHECK(x == y, "%s and %s: %d one way, %d the other", a, b, x, y);
    return x;
}
#define SD(a, b, want) do { int r_ = sd(a, b); CHECK(r_ == (want), "%s and %s: %d, not %d", a, b, r_, want); } while (0)

static void disks(void) {
#define PCI "pci0000:00/0000:00:17.0/"
#define USB(port, host, lun) "pci0000:00/0000:00:14.0/usb2/2-1/2-1." port "/2-1." port ":1.0/host" host "/target" host ":0:0/" host ":0:0:" lun "/block/"
    dirs(at("sys/dev/block")); dirs(at("sys/class/block"));
    block(PCI "ata1/host0/target0:0:0/0:0:0:0/block/sda", 8, 0, 0, NULL);
    block(PCI "ata1/host0/target0:0:0/0:0:0:0/block/sda/sda1", 8, 1, 1, NULL);
    block(PCI "ata1/host0/target0:0:0/0:0:0:0/block/sda/sda2", 8, 2, 1, NULL);
    block(PCI "ata2/host1/target1:0:0/1:0:0:0/block/sdb", 8, 16, 0, NULL);
    block(PCI "ata2/host1/target1:0:0/1:0:0:0/block/sdb/sdb1", 8, 17, 1, NULL);
    block(PCI "ata2/host1/target1:0:0/1:0:0:0/block/sdb/sdb2", 8, 18, 1, NULL);
    block("virtual/block/dm-0", 253, 0, 0, OF("sda2"));            /* LUKS */
    block("virtual/block/dm-1", 253, 1, 0, OF("dm-0"));            /* and LVM on it: two volumes */
    block("virtual/block/dm-2", 253, 2, 0, OF("dm-0"));
    block("virtual/block/dm-3", 253, 3, 0, OF("sda1", "sda2"));    /* a volume on two partitions of one disk */
    block("virtual/block/dm-4", 253, 4, 0, OF("sda2", "sdb2"));    /* and one on two disks */
    block("virtual/block/dm-5", 253, 5, 0, NULL);                  /* one that doesn't say of what */
    block("virtual/block/md0", 9, 0, 0, OF("sda1", "sdb1"));       /* RAID */
    block("virtual/block/md0/md0p1", 259, 9, 1, NULL);
    block("virtual/block/dm-6", 253, 6, 0, OF("md0"));
    block("pci0000:00/0000:04:00.0/nvme/nvme0/nvme0n1", 259, 0, 0, NULL);
    block("pci0000:00/0000:04:00.0/nvme/nvme0/nvme0n1/nvme0n1p1", 259, 1, 1, NULL);
    block("pci0000:00/0000:04:00.0/nvme/nvme0/nvme0n1/nvme0n1p2", 259, 2, 1, NULL);
    block("pci0000:00/0000:04:00.0/nvme/nvme0/nvme0n2", 259, 3, 0, NULL);
    block("pci0000:00/0000:05:00.0/nvme/nvme1/nvme1n1", 259, 4, 0, NULL);
    block("virtual/nvme-subsystem/nvme-subsys2/nvme2n1", 259, 5, 0, NULL);
    block("virtual/nvme-subsystem/nvme-subsys3/nvme3n1", 259, 6, 0, NULL);
    block("virtual/nvme-subsystem/nvme-subsys3/nvme3n2", 259, 7, 0, NULL);
    block(USB("1", "6", "0") "sdc", 8, 32, 0, NULL);
    block(USB("1", "6", "0") "sdc/sdc1", 8, 33, 1, NULL);
    block(USB("1", "6", "1") "sdd", 8, 48, 0, NULL);              /* the other disk of the same case */
    block(USB("2", "7", "0") "sde", 8, 64, 0, NULL);              /* another case on the same hub */
    block("platform/mmc0/mmc_host/mmc0/mmc0:0001/block/mmcblk0", 179, 0, 0, NULL);
    block("platform/mmc0/mmc_host/mmc0/mmc0:0001/block/mmcblk0/mmcblk0p2", 179, 2, 1, NULL);
    block("virtual/block/loop0", 7, 0, 0, NULL); block("virtual/block/loop1", 7, 1, 0, NULL); block("virtual/block/loop2", 7, 2, 0, NULL); block("virtual/block/loop3", 7, 3, 0, NULL);
    block("virtual/block/loop1/loop1p1", 259, 20, 1, NULL);
    block("virtual/block/dm-7", 253, 7, 0, OF("loop0"));           /* a safe: LUKS on a file */
    block("virtual/block/nbd0", 43, 0, 0, NULL);
    block("virtual/block/dm-8", 253, 8, 0, OF("dm-8"));            /* a circle */
    static const struct { const char *name; unsigned ma, mi; } where[] = { { "a1", 8, 1 }, { "a1b", 8, 1 }, { "a2", 8, 2 }, { "a", 8, 0 }, { "b1", 8, 17 }, { "luks", 253, 0 }, { "vol1", 253, 1 }, { "vol2", 253, 2 }, { "parts", 253, 3 }, { "span", 253, 4 }, { "odd", 253, 5 },
        { "raid", 9, 0 }, { "raidp1", 259, 9 }, { "raidvol", 253, 6 }, { "n1", 259, 1 }, { "n2", 259, 2 }, { "nn2", 259, 3 }, { "nvme1", 259, 4 }, { "sub2", 259, 5 }, { "sub3", 259, 6 }, { "sub3b", 259, 7 }, { "usb1", 8, 33 }, { "usb1b", 8, 48 }, { "usb2", 8, 64 },
        { "sd", 179, 2 }, { "loop0", 7, 0 }, { "loop1", 259, 20 }, { "loop2", 7, 2 }, { "loop3", 7, 3 }, { "safe", 253, 7 }, { "nbd", 43, 0 }, { "circle", 253, 8 }, { "gone", 8, 200 }, { "bt1", 0, 45 }, { "bt1/sub", 0, 46 }, { "bt2", 0, 47 }, { "bt3", 0, 48 }, { "bt4", 0, 49 }, { "tmp", 0, 50 } };
    for (size_t i = 0; i < sizeof where / sizeof *where; i++) is_on(at("m/%s", where[i].name), where[i].ma, where[i].mi);
    dirs(at("sys/devices/virtual/block/loop0/loop")); dirs(at("sys/devices/virtual/block/loop1/loop")); dirs(at("sys/devices/virtual/block/loop2/loop")); dirs(at("sys/devices/virtual/block/loop3/loop"));
    file(at("m/a1/safe.img"), "x"); file(at("m/b1/disk.img"), "x"); file(at("m/bt1/in.img"), "x");
    is_on(at("m/a1/safe.img"), 8, 1); is_on(at("m/b1/disk.img"), 8, 17); is_on(at("m/bt1/in.img"), 0, 45);
    file(at("sys/devices/virtual/block/loop0/loop/backing_file"), at("m/a1/safe.img\n"));
    file(at("sys/devices/virtual/block/loop1/loop/backing_file"), at("m/b1/disk.img\n"));
    file(at("sys/devices/virtual/block/loop2/loop/backing_file"), at("m/a1/old.img (deleted)\n"));
    file(at("sys/devices/virtual/block/loop3/loop/backing_file"), at("m/bt1/in.img\n"));
    /* Btrfs: the mount table says one device, /sys all of them */
    is_dev(at("dev/dm-2"), 253, 2); is_dev(at("dev/sdb1"), 8, 17); is_dev(at("dev/sde"), 8, 64); is_dev(at("dev/sda1"), 8, 1);
    dirs(at("sys/fs/btrfs/features")); dirs(at("sys/fs/btrfs/uuid-1/devices")); dirs(at("sys/fs/btrfs/uuid-2/devices"));
    link_to(at("sys/devices/virtual/block/dm-2"), at("sys/fs/btrfs/uuid-1/devices/dm-2"));
    link_to(at("sys/devices/" PCI "ata2/host1/target1:0:0/1:0:0:0/block/sdb/sdb1"), at("sys/fs/btrfs/uuid-2/devices/sdb1"));
    link_to(at("sys/devices/" USB("2", "7", "0") "sde"), at("sys/fs/btrfs/uuid-2/devices/sde"));
    char *t = fmt("1 0 8:1 / / rw - ext4 /dev/x rw\n2 1 0:45 /@ %s rw,noatime shared:1 master:2 - btrfs %s rw\n3 1 0:47 / %s rw - btrfs %s rw\n4 1 0:48 / %s rw - btrfs %s rw\n5 1 0:49 / %s rw - btrfs pool rw\n6 1 0:50 / %s rw - tmpfs %s rw\nbad line\n",
                  at("m/bt1"), at("dev/dm-2"), at("m/bt2"), at("dev/sdb1"), at("m/bt3"), at("dev/sda1"), at("m/bt4"), at("m/tmp"), at("dev/sda1"));
    file(at("mounts"), t); free(t);
    char *sys = strdup(at("sys")), *mounts = strdup(at("mounts"));
    bkj_sys = sys; bkj_mounts = mounts;

    SD("a1", "a1b", 1); SD("a1", "a1", 1); SD("a1", "a2", 1); SD("a", "a2", 1); SD("a1", "b1", 0);
    SD("luks", "a1", 1); SD("vol1", "a1", 1); SD("vol1", "vol2", 1); SD("vol1", "b1", 0); SD("parts", "a1", 1); SD("vol1", "usb1", 0);
    SD("span", "a1", -1); SD("span", "b1", -1); SD("span", "usb1", 0); SD("odd", "a1", -1); SD("odd", "odd", -1);
    SD("raid", "a1", -1); SD("raid", "raid", -1); SD("raid", "raidvol", -1); SD("raidp1", "b1", -1); SD("raid", "n1", 0);
    SD("n1", "n2", 1); SD("n1", "nn2", -1); SD("n1", "nvme1", 0); SD("n1", "a1", 0); SD("sub2", "sub3", 0); SD("sub3", "sub3b", -1); SD("sub2", "sub2", 1);
    SD("usb1", "usb1", 1); SD("usb1", "usb1b", -1); SD("usb1", "usb2", 0); SD("usb1", "a1", 0); SD("sd", "usb1", 0); SD("sd", "sd", 1);
    SD("loop0", "a2", 1); SD("loop0", "b1", 0); SD("safe", "a1", 1); SD("loop1", "b1", 1); SD("loop1", "loop0", 0); SD("loop2", "a1", -1); SD("loop3", "a1", 1);
    SD("nbd", "a1", -1); SD("nbd", "nbd", -1); SD("circle", "a1", -1); SD("gone", "a1", -1);
    SD("bt1", "a1", 1); SD("bt1/sub", "a1", 1); SD("bt1", "bt1/sub", 1); SD("bt1", "b1", 0); SD("bt2", "b1", -1); SD("bt2", "a1", 0); SD("bt3", "a1", -1); SD("bt4", "a1", -1); SD("tmp", "a1", -1);
    CHECK(bkj_same_disk(at("m/a1"), at("m/nowhere")) == -1 && bkj_same_disk("", at("m/a1")) == -1, "one that isn't there");
    bkj_mounts = "/there/is/none"; SD("bt1", "a1", -1);
    bkj_sys = "/there/is/none"; SD("a1", "a2", -1); SD("a1", "a1", -1);
    bkj_sys = "/sys"; bkj_mounts = "/proc/self/mountinfo";
    nfake = 0;
    free(sys); free(mounts);
}

/* ================= a source in the home ================= */

static int src(const char *rel) { err[0] = 0; return bkj_source_check(at("home"), rel, err, sizeof err); }
#define SRC(rel, code) CHECK(src(rel) == -1 && lerr_has(err, code), "%s: %s, not %s", rel, err, code)
static void sources(void) {
    static const char *const d[] = { "home", "home/Docs", "home/Docs/in", "home/Disk", "home/Disk/in", "home/Bound", "home/shut", "home/shut/in", "other", "other/in" };
    for (size_t i = 0; i < sizeof d / sizeof *d; i++) dirs(at("%s", d[i]));
    file(at("home/Docs/f"), "x"); file(at("home/top"), "x");
    link_to("Docs", at("home/link")); link_to("../other", at("home/out")); link_to("Docs/f", at("home/flink")); link_to("nowhere", at("home/dead"));
    CHECK(!mkfifo(at("home/pipe"), 0600), "pipe");
    CHECK(!src("") && !src("Docs") && !src("Docs/in") && !src("Docs/f") && !src("top"), "%s", err);
    SRC("gone", "backup.sourceMissing"); SRC("Docs/gone", "backup.sourceMissing"); SRC("Docs/f/x", "backup.sourceMissing"); SRC("top/x", "backup.sourceMissing"); SRC("pipe", "backup.sourceMissing");
    SRC("link", "backup.sourceOutside"); SRC("link/in", "backup.sourceOutside"); SRC("out", "backup.sourceOutside"); SRC("out/in", "backup.sourceOutside"); SRC("flink", "backup.sourceOutside"); SRC("dead", "backup.sourceOutside");
    SRC("../other", "backup.badPath"); SRC("/etc", "backup.badPath"); SRC("Docs/", "backup.badPath"); SRC("Docs/../Docs", "backup.badPath");
    CHECK(bkj_source_check(at("nohome"), "Docs", err, sizeof err) == -1 && lerr_has(err, "backup.sourceUnreadable"), "%s", err);
    CHECK(bkj_source_check(at("home/link"), "in", err, sizeof err) == 0, "the home itself may be by a link: %s", err);
    CHECK(!chmod(at("home/shut"), 0), "chmod");
    if (getuid()) SRC("shut/in", "backup.sourceUnreadable");
    CHECK(!chmod(at("home/shut"), 0700), "chmod");

    /* another file system mounted in the home, a Linux user namespace of our own: nobody else sees it */
    uid_t u = getuid();
    gid_t g = getgid();
    fflush(NULL);
    pid_t p = fork();
    if (!p) {
        char m[64];
        if (unshare(CLONE_NEWUSER | CLONE_NEWNS)) _exit(77);
        fails = 0;
        int fd = open("/proc/self/setgroups", O_WRONLY | O_CLOEXEC); if (fd >= 0) { if (write(fd, "deny", 4) < 0) _exit(77); close(fd); }
        snprintf(m, sizeof m, "0 %u 1", (unsigned)u); fd = open("/proc/self/uid_map", O_WRONLY | O_CLOEXEC); if (fd < 0 || write(fd, m, strlen(m)) < 0) _exit(77); close(fd);
        snprintf(m, sizeof m, "0 %u 1", (unsigned)g); fd = open("/proc/self/gid_map", O_WRONLY | O_CLOEXEC); if (fd < 0 || write(fd, m, strlen(m)) < 0) _exit(77); close(fd);
        if (mount(NULL, "/", NULL, MS_REC | MS_PRIVATE, NULL) || mount("none", at("home/Disk"), "tmpfs", 0, NULL)) _exit(77);
        CHECK(!mkdir(at("home/Disk/in"), 0700) && !mkdir(at("home/Disk/back"), 0700), "mkdir");
        CHECK(!mount(at("home/Docs"), at("home/Bound"), NULL, MS_BIND, NULL) && !mount(at("home/Docs"), at("home/Disk/back"), NULL, MS_BIND, NULL), "bind: %s", strerror(errno));
        SRC("Disk", "backup.sourceOutside"); SRC("Disk/in", "backup.sourceOutside");
        SRC("Disk/back", "backup.sourceOutside"); SRC("Disk/back/in", "backup.sourceOutside");      /* on the home's own, but the walk doesn't get to it */
        CHECK(!src("Bound") && !src("Bound/in"), "the same file system by another name is walked: %s", err);
        CHECK(!src("") && !src("Docs"), "%s", err);
        fflush(NULL);
        _exit(fails ? 1 : 0);
    }
    int st = 0;
    waitpid(p, &st, 0);
    if (WIFEXITED(st) && WEXITSTATUS(st) == 77) printf("backup-jobs: a disk mounted in the home: skipped: needs user namespaces\n");
    else CHECK(WIFEXITED(st) && !WEXITSTATUS(st), "a disk mounted in the home");
}

/* ================= texts broken at random ================= */

#define BROUGHT TOP "{\"name\":\"n\",\"icon\":\"\",\"sources\":[\"\",{\"n\":1,\"path\":\"/srv/a\"},{\"n\":2,\"path\":\"/srv/b\",\"empty\":true}],\"exclude\":[\".lordos-places/1/x\"],\"dests\":[{\"path\":\"/m\",\"include\":[\".lordos-places/2\"]," \
    "\"interval\":\"daily\",\"at\":null,\"encrypt\":true}]}]}"
static int has_home(const BkjJob *j) { for (int i = 0; i < j->nsrc; i++) if (j->src[i].rel && !j->src[i].rel[0]) return 1; return 0; }
static void fuzz(int rounds) {
    static const char *const bits[] = { "{", "}", "[", "]", ",", ":", "\"", "\\", "\\u0000", "\\ud800", "null", "true", "false", "-1", "1e999", "2", "\"id\"", "\"00000000\"", "\"include\"", "\"\"", "\"..\"", "\"/\"", "\"jobs\"", "\"dests\"", "\"path\"", "\xff", "\"version\":2,", "/", "\"at\"",
        "\"25:00\"", "\"exclude\"", "\"rev\"", "\n", "{\"n\":1}" };
    int taken = 0, damaged = 0, newer = 0, olds = 0, outsiders = 0;
    for (int r = 0; r < rounds; r++) {
        char *t = rnd(3) ? any_text((int)rnd(2)) : strdup(rnd(2) ? FULL : rnd(2) ? OUTSIDE : BROUGHT);
        if (!rnd(3)) { BkjSet s; if (!rd(t, 0, &s)) { char *o = bkj_old_text(&s); free(t); t = o; bkj_free(&s); } }
        size_t n = strlen(t);
        t = realloc(t, n + 256);
        for (unsigned k = rnd(4); k && n; k--) {
            size_t at = rnd((unsigned)n);
            unsigned how = rnd(5);
            if (how == 0) t[at] = (char)rnd(256);
            else if (how == 1) { const char *b = bits[rnd(sizeof bits / sizeof *bits)]; size_t l = strlen(b); memmove(t + at + l, t + at, n - at); memcpy(t + at, b, l); n += l; }
            else if (how == 2) { size_t l = 1 + rnd(12); if (l > n - at) l = n - at; memmove(t + at, t + at + l, n - at - l); n -= l; }
            else if (how == 3 && !rnd(4)) n = at;
            else if (how == 4) { const char *b = bits[rnd(sizeof bits / sizeof *bits)]; size_t l = strlen(b); if (l <= n - at) memcpy(t + at, b, l); }
        }
        char *x = malloc(n ? n : 1);            /* its exact size: a sanitizer sees a read past it */
        memcpy(x, t, n);
        free(t);
        BkjSet s, w;
        for (int wire = 0; wire < 2; wire++) {
            memset(&s, 0x55, sizeof s);
            err[0] = 0;
            int q = bkj_parse(x, n, wire, &s, err, sizeof err);
            if (q) { CHECK((q == -1 || q == -2) && !s.j && !s.njobs && lerr_is(err), "refused with nothing in it"); damaged += !wire; newer += q == -2; continue; }
            taken++;
            if (wire && bkj_fill(&s, NULL, err, sizeof err)) { bkj_free(&s); continue; }
            for (int i = 0; i < s.njobs; i++) for (int k = 0; k < s.j[i].nsrc; k++) {
                BkjSource *c = &s.j[i].src[k];
                CHECK(c->rel || (c->n >= BKJ_PLACE && c->path && (c->uuid == NULL) == wire), "an outside one without what it needs");
                if (wire && !c->rel) { CHECK(!bkj_place_set(c, c->path, "u", "s", 0), "looked at"); outsiders++; }
            }
            if (wire && bkj_ids(&s, NULL)) { bkj_free(&s); continue; }
            char *y = bkj_text(&s), *z = NULL;
            CHECK(y && !bkj_parse(y, strlen(y), 0, &w, err, sizeof err) && (z = bkj_text(&w)) && !strcmp(y, z), "taken, and not the same again: %.*s", (int)n, x);
            if (z) bkj_free(&w);
            told(&s);
            for (int i = 0; i < s.njobs; i++) for (int k = 0; k < s.j[i].ndests; k++) {
                const char **v; int m;
                int e = bkj_effective(&s.j[i], &s.j[i].d[k], &v, &m);
                CHECK(e ? !v && !m : !v == !m, "effective");
                CHECK(e || v || has_home(&s.j[i]), "all of the home only from a job that has it");
                free(v);
            }
            free(y); free(z); bkj_free(&s);
        }
        /* as backup.json, and as both files of a start */
        s = get(FULL);
        int q = bkj_adopt(&s, x, n);
        if (q == 1) { olds++; char *y = bkj_text(&s); CHECK(y && bkj_adopt(&s, x, n) == 0, "adopted twice"); free(y); }
        else if (q) { w = get(FULL); CHECK(same(&s, &w), "refused, and it changed something"); bkj_free(&w); }
        CHECK(s.njobs == 2 && s.j[0].ndests >= 1 && s.j[1].ndests == 1, "adopting took something away");
        bkj_free(&s);
        int set;
        q = bkj_start(x, n, FULL, strlen(FULL), &s, &set);
        CHECK(q >= 0 && (set == BKJ_DAMAGED ? (q & BKJ_KEEP_JOBS) && s.njobs == 1 : set == BKJ_OK || !q), "start"); bkj_free(&s);
        q = bkj_start(FULL, strlen(FULL), x, n, &s, &set); CHECK(q >= 0 && set == BKJ_OK && s.njobs == 2, "start"); bkj_free(&s);
        q = bkj_start(NULL, 0, x, n, &s, &set); CHECK(q > 0 && s.njobs == 1 && set != BKJ_NEWER, "start"); bkj_free(&s);
        free(x);
    }
    CHECK(rounds < 50000 || (taken > rounds / 10 && damaged > rounds / 10 && newer > rounds / 10000 && olds > rounds / 1000 && outsiders > rounds / 100), "the texts are of every kind: %d %d %d %d %d", taken, damaged, newer, olds, outsiders);
}

int main(int argc, char **argv) {
    int rounds = argc > 1 ? atoi(argv[1]) : 100000;
    char t[] = "/tmp/lord-backup-jobs-XXXXXX";
    if (!mkdtemp(t) || !realpath(t, base)) { perror("mkdtemp"); return 1; }
    reading(); fields(); limits(); keyed_ones(); wire(); fixture();
    older(); adopting(); starts(); journeys(rounds / 5);
    outside(); engine_gets(); due(); disks(); sources();
    fuzz(rounds);
    char *rm = fmt("rm -rf -- '%s'", base);
    if (strncmp(base, "/tmp/lord-backup-jobs-", 22) || system(rm)) printf("backup-jobs-test: %s is left\n", base);
    free(rm);
    printf("backup-jobs-test: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
