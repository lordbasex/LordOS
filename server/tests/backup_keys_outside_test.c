/* backup_keys_outside_test.c — two computers that share a key set, and only one of them has a folder of another disk in its job (docs/BACKUP-JOBS.md 17.10). The real
 * backup.c, runsrc.c, bkopen.c and store.c with the real lord-vault, as tests/backup_keys_test.c, whose harness this is. place.c's functions are made up: the other
 * disk is a folder of the test, which is there or isn't. Each computer is a process with a home of its own.
 *
 * What it looks for: that the folder of one is sealed and listed like the rest, and says when it isn't of today; that the other computer sees it, never as its own, and
 * writes nothing of it unless the person says where, though it has a folder at the same path; and that neither changes the other's backups. */
#define main keys_main
#include "backup_keys_test.c"
#undef main
#include "../src/backup/place.h"

static char O[320];                         /* the other disk */
int bkp_person(const char *h, const char *u) { return strcmp(h, H) || strcmp(u, user_); }
int bkp_choose(const char *path, int dest, BkpPlace *out, char *e, size_t n) {
    size_t l = strlen(O);
    if (dest || strncmp(path, O, l) || path[l] != '/' || access(path, F_OK)) { lerr_set(e, n, "backup.sourceSystem", NULL); return BKP_REFUSED; }
    snprintf(out->path, sizeof out->path, "%s", path);
    snprintf(out->uuid, sizeof out->uuid, "the-other-disk");
    snprintf(out->sub, sizeof out->sub, "%s", path + l + 1);
    return BKP_OK;
}
int bkp_open(const BkpPlace *p, int dest, BkpOpen *out, char *e, size_t n) {
    char at[PATH_MAX];
    struct stat st;
    (void)dest;
    *out = (BkpOpen){ .fd = -1 };
    snprintf(at, sizeof at, "%s/%s", O, p->sub);
    if (strcmp(p->uuid, "the-other-disk") || (out->fd = open(at, O_PATH | O_NOFOLLOW | O_CLOEXEC)) < 0 || fstat(out->fd, &st)) { lerr_set(e, n, "backup.placeAway", NULL); return BKP_AWAY; }
    out->dev = st.st_dev;
    snprintf(out->real, sizeof out->real, "%s", at);
    return BKP_OK;
}
int bkp_dest_folder(const BkpOpen *d, const char *name, int make, char *e, size_t n) { (void)d; (void)name; (void)make; lerr_set(e, n, "backup.destMissing", NULL); return -1; }

static void unplug(int out) { char w[400]; snprintf(w, sizeof w, "%s-away", O); if (out ? rename(O, w) : rename(w, O)) { perror("the other disk"); exit(2); } }
/* the folder on the disk of a destination, whole */
static char *folder_at(const char *id) { static char f[700]; pthread_mutex_lock(&mu); Dest *d = dest_of(NULL, id); snprintf(f, sizeof f, "%s", d ? d->machine : ""); pthread_mutex_unlock(&mu); return f; }
/* what the status says of its folders of other disks: "copied", "kept"… of the only one; "none at all" */
static const char *place_st(const char *id, long long *copied) {
    static char s[40];
    const JVal *d = dest_st(id), *p = d ? json_get(d, "places") : NULL;
    p = p ? p->kid : NULL;
    snprintf(s, sizeof s, "%s", p ? json_str(p, "state") : "none at all");
    if (copied) *copied = p ? (long long)json_num(p, "copied", 0) : 0;
    return s;
}
/* a restore of one thing or of all: its text in the status */
static char *restored(const char *job, const char *dest, const char *rel, const char *into) {
    char e[256] = "", id[BK_ID_LEN];
    static char *t;
    const char *rels[] = { rel };
    last_id_of(job, dest, id);
    BkAt at = at_of(job, dest);
    if (backup_restore_places_at(&at, id, rels, 1, 0, " (r)", NULL, into, e, sizeof e)) { free(t); return t = strdup(e); }
    quiet_(60);
    free(t);
    char *s = backup_status_json(), *a = strstr(s, "\"restore\":{"), *z = a ? strstr(a, "\"unlock\"") : NULL;
    t = strndup(a ? a : "", a ? z ? (size_t)(z - a) : strlen(a) : 0);
    free(s);
    return t;
}
static char *text_at(const char *fmt, ...) {
    char p[700], *t;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(p, sizeof p, fmt, ap);
    va_end(ap);
    t = sh("cat '%s' 2>&1", p);
    return t;
}

static void makes(void) {
    computer("one", 1);
    put("carta.txt", SECRET, 0);
    free(sh("mkdir -p '%s/Code' && echo the-code-of-one > '%s/Code/x.c'", O, O));
    ASK("recovery", .what = "make", .mode = "password", .password = PW);
    CHECK(!backup_keys_noted(op_no) && !strcmp(wait_op(), "done"), "the set is made");
    save("rec", rec);
    save("set", setid);
    char *jobs;
    if (asprintf(&jobs, "[{\"name\":\"Personal\",\"icon\":\"home\",\"sources\":[\"\",{\"n\":1,\"path\":\"%s/Code\"}],\"exclude\":[],\"dests\":[{\"path\":\"%s\",\"include\":null,\"interval\":\"manual\",\"at\":null,\"encrypt\":true,\"keys\":\"%s\"}]}]", O, D, setid) < 0) exit(2);
    const char *no = set_jobs(jobs);
    free(jobs);
    CHECK(!*no, "the job: %s", no);
    char id[40];
    snprintf(id, sizeof id, "%s", taken("Personal", 0));
    for (int i = 0; i < 500 && !strstr(conf(), "/Code\"}"); i++) turn(10);
    CHECK(id[0] && strstr(conf(), "/Code\"}"), "with its folder of another disk: %s %s", why_not, conf());
    CHECK(!*(no = run_at("Personal", id)), "a backup: %s", no);
    CHECK(!strcmp(place_st(id, NULL), "copied"), "it has it: %s", place_st(id, NULL));
    char *in = sh("cd '%s' && { grep -rlaF -e the-code-of-one -e x.c -e '%s/Code' . ; find . -name '*Code*' -o -name '*lordos-places*'; } | wc -l", folder_at(id), O);
    CHECK(!strcmp(in, "0"), "neither a text, a name nor a path of it is on the disk: %s", in);
    save("one", folder_at(id));
    save("one-id", id);
}
static char *one_was, *one_at;
/* the second one, that has only its home */
static void joins(void) {
    char e[256] = "", v[8000], *r = load("rec"), *sid = load("set"), lost[40], mine_[40];
    const char *paths[] = { D };
    snprintf(rec, sizeof rec, "%s", r);
    one_at = load("one");
    one_was = print_of(one_at);
    computer("two", 1);
    put("suyo.txt", "of the second one", 0);
    CHECK(!backup_keys_look(paths, 1, e, sizeof e), "a look: %s", e);
    quiet_(20);
    char f[200];
    snprintf(f, sizeof f, "%s", found_folder(D, 1, 1));
    ASK("done", .what = "open", .path = D, .folder = f, .proof = "recovery", .proof_recovery = rec);
    const char *no = rescue_job("Lost", D, f, 1, sid, ",\"restoreOnly\":true", "manual");
    CHECK(!*no, "the backups of the first one: %s", no);
    snprintf(lost, sizeof lost, "%s", taken("Lost", 0));
    ASK("done", .what = "join", .job = job_id("Lost"), .dest = lost, .proof = "password", .proof_password = PW);
    quiet_(20);
    /* what is listed, and what it can do with it */
    char *l = strdup(names_of("Lost", lost)), *p = strstr(l, "\"place\":{"), want[500], *others = print_of(O);
    snprintf(want, sizeof want, "\"name\":\"Code\",\"path\":\"%s/Code\",\"state\":\"copied\"", O);
    CHECK(p && strstr(p, want) && strstr(p, "\"away\":true"), "it is listed with its path there, and as one that this computer can't tell where it goes: %s", l);
    char rel[60] = "", *q = strstr(l, ".lordos-places/");
    if (q) snprintf(rel, sizeof rel, "%.*s", (int)strcspn(q, "\""), q);
    save("rel", rel);
    char *t = restored("Lost", lost, "", NULL);
    CHECK(strstr(t, "\"ok\":false") && strstr(t, rel) && strstr(t, "backup.placeAway"), "everything, and it says that this one had nowhere to go: %s", t);
    char *c = text_at("%s/carta.txt", H);
    CHECK(!strcmp(c, SECRET), "the home came back: %s", c);
    t = restored("Lost", lost, rel, NULL);
    CHECK(strstr(t, "backup.placeAway"), "nor alone: %s", t);
    SAME(others, O, "the folder that this computer has at the same path isn't written");
    snprintf(v, sizeof v, "%s/Back", H);
    mkdir(v, 0700);
    t = restored("Lost", lost, "", v);
    c = text_at("%s/Back/Code/x.c", H);
    CHECK(strstr(t, "\"ok\":true") && !strcmp(c, "the-code-of-one"), "where the person says: %s %s", c, t);
    SAME(others, O, "and only there");
    SAME(one_was, one_at, "and nothing of it changed the backups of the first one");
    /* its own */
    char *cf = conf(), *a = strstr(cf, "\"jobs\":["), *z = strrchr(cf, ']');
    snprintf(v, sizeof v, "[%.*s,{\"name\":\"New\",\"icon\":\"code\",\"sources\":[\"\"],\"exclude\":[],\"dests\":[{\"path\":\"%s\",\"include\":null,\"interval\":\"manual\",\"at\":null,\"encrypt\":true,\"keys\":\"%s\"}]}]", (int)(z - a - 8), a + 8, D, sid);
    CHECK(!*(no = set_jobs(v)), "its own job: %s", no);
    snprintf(mine_, sizeof mine_, "%s", taken("New", 0));
    CHECK(mine_[0] && !*(no = run_at("New", mine_)), "a backup of the second one: %s %s", why_not, no);
    CHECK(!strcmp(place_st(mine_, NULL), "none at all") && !strstr(names_of("New", mine_), "lordos-places") && strstr(names_of("New", mine_), "suyo.txt"), "it has none: %s", names_of("New", mine_));
    CHECK(strcmp(folder_at(mine_), one_at), "in a folder of its own");
    SAME(one_was, one_at, "and it isn't in the first one's");
    save("lost", lost);
    save("mine", mine_);
    save("two", folder_at(mine_));
}
/* the first one, whose other disk is away */
static void goes_away(void) {
    long long when, first;
    char id[40], *two = load("two"), *was = print_of(two), *i = load("one-id"), *rel = load("rel");
    snprintf(id, sizeof id, "%s", i);
    unplug(1);
    computer("one", 0);
    CHECK(!strcmp(place_st(id, &first), "copied"), "it is remembered: %s", place_st(id, NULL));
    put("nuevo.txt", "one more", 0);
    const char *no = run_at("Personal", id);
    CHECK(!*no, "a backup without it: %s", no);
    CHECK(!strcmp(place_st(id, &when), "kept") && when && when <= first, "the last copy goes on, with its date: %s, %lld and %lld", place_st(id, NULL), when, first);
    SAME(was, two, "the second one's aren't touched");
    ASK("done", .what = "open", .set = load("set"), .job = job_id("Personal"), .dest = id, .proof = "password", .proof_password = PW);
    CHECK(strstr(names_of("Personal", id), rel) && strstr(names_of("Personal", id), "\"state\":\"kept\"") && strstr(names_of("Personal", id), "nuevo.txt"), "and it is in the new one: %s", names_of("Personal", id));
    char back[400];
    snprintf(back, sizeof back, "%s/Back", H);
    mkdir(back, 0700);
    char *t = restored("Personal", id, rel, back), *c = text_at("%s/Back/Code/x.c", H);
    CHECK(strstr(t, "\"ok\":true") && !strcmp(c, "the-code-of-one"), "whole: %s %s", c, t);
    unplug(0);
}
/* the second one sees that it isn't of that day; and it has the disk now, in a job of its own */
static void has_it_too(void) {
    char v[8000], lost[40], mine_[40], *sid = load("set"), *rel = load("rel");
    const char *no;
    one_at = load("one");
    one_was = print_of(one_at);
    computer("two", 0);
    snprintf(lost, sizeof lost, "%s", load("lost"));
    snprintf(mine_, sizeof mine_, "%s", load("mine"));
    ASK("done", .what = "open", .set = sid, .job = job_id("Lost"), .dest = lost, .proof = "password", .proof_password = PW);
    CHECK(strstr(names_of("Lost", lost), "\"state\":\"kept\"") && strstr(names_of("Lost", lost), "\"copied\":1"), "what the first one says of it is read here: %s", names_of("Lost", lost));
    free(sh("echo the-code-of-two > '%s/Code/x.c'", O));
    char *cf = strdup(conf()), *a = strstr(cf, "\"jobs\":["), *z = strrchr(cf, ']'), *n = strstr(a, "\"New\""), *s = n ? strstr(n, "\"sources\":[\"\"") : NULL;
    CHECK(s != NULL, "its job: %s", cf);
    if (!s) return;
    s += strlen("\"sources\":[\"\"");
    snprintf(v, sizeof v, "%.*s,{\"n\":1,\"path\":\"%s/Code\"}%.*s", (int)(s - a - 7), a + 7, O, (int)(z + 1 - s), s);
    CHECK(!*(no = set_jobs(v)), "the same folder, in its own job: %s", no);
    for (int i = 0; i < 500 && !strstr(conf(), "/Code\"}"); i++) turn(10);
    quiet_(10);
    CHECK(!*(no = run_at("New", mine_)) && !strcmp(place_st(mine_, NULL), "copied"), "a backup: %s %s", no, place_st(mine_, NULL));
    CHECK(strstr(names_of("New", mine_), "lordos-places") && !strstr(names_of("New", mine_), rel), "with a number that isn't the first one's: %s", names_of("New", mine_));
    /* and what the first one had still doesn't go to where the second one has its own */
    char *t = restored("Lost", lost, rel, NULL), *c = text_at("%s/Code/x.c", O);
    CHECK(strstr(t, "backup.placeAway") && !strcmp(c, "the-code-of-two"), "one's isn't the other's: %s %s", c, t);
    SAME(one_was, one_at, "and the first one's backups are what they were");
}
static void comes_back(void) {
    char id[40], *i = load("one-id"), *c;
    snprintf(id, sizeof id, "%s", i);
    computer("one", 0);
    const char *no = run_at("Personal", id);
    CHECK(!*no && !strcmp(place_st(id, NULL), "copied"), "the disk is back: %s %s", no, place_st(id, NULL));
    ASK("done", .what = "open", .set = load("set"), .job = job_id("Personal"), .dest = id, .proof = "recovery", .proof_recovery = load("rec"));
    free(sh("rm '%s/Code/x.c'", O));
    char *t = restored("Personal", id, load("rel"), NULL);
    c = text_at("%s/Code/x.c", O);
    CHECK(strstr(t, "\"ok\":true") && !strcmp(c, "the-code-of-two"), "and it goes back to its place: %s %s", c, t);
}

int main(int argc, char **argv) {
    static void (*const parts[])(void) = { makes, joins, goes_away, has_it_too, comes_back };
    enum { N = sizeof parts / sizeof *parts };
    if (argc == 3) {
        snprintf(T, sizeof T, "%s", argv[2]);
        snprintf(D, sizeof D, "%s/disk", T);
        snprintf(O, sizeof O, "%s/other", T);
        signal(SIGPIPE, SIG_IGN);
        alarm(300);
        parts[atoi(argv[1]) - 1]();
        printf("  part %s: %d checks, %d failed\n", argv[1], total, fails);
        fflush(stdout);
        _exit(fails != 0);
    }
    const char *b = getenv("TMPDIR");
    char t[180], real[PATH_MAX], c[600];
    snprintf(t, sizeof t, "%s/lordos-bkko-XXXXXX", b ? b : "/tmp");
    if (!mkdtemp(t) || !realpath(t, real)) return 2;
    snprintf(c, sizeof c, "%s/disk", real);
    mkdir(c, 0700);
    int bad = 0;
    for (int i = 1; i <= N && !bad; i++) { snprintf(c, sizeof c, "'%s' %d '%s'", argv[0], i, real); fflush(stdout); bad = system(c); }
    if (!getenv("KEEP")) { snprintf(c, sizeof c, "chmod -R u+w '%s'; find '%s' -delete", real, real); if (system(c)) { } }
    puts(bad ? "backup-keys-outside-test: failed" : "backup-keys-outside-test: right");
    return bad != 0;
}
