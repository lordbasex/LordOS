/* backup_apart_test.c — computers that share a key set and change it each by its side, in every order (docs/BACKUP-KEYS.md 5). The real C calls of the window, with
 * the real lord-vault, over one made-up disk where each has its folder.
 *
 *   build/backup-apart-test                 the orders that matter most, several at a time
 *   build/backup-apart-test all [N]         every order of up to N changes (3), by two computers, with the disk in or away; and by three
 *   build/backup-apart-test one "A b B"     one: a letter for each change of the password, by that computer (A made the set, B and C joined). A capital: with the
 *                                           disk in; a small one: with it away. "Aj" and the like: C joins from A's folder then, not at the beginning.
 *                                           With a "=" before: all of them make their backups in one folder, A's
 *
 * After each change that computer makes a backup. At the end each one opens what the window tells it to open, as the person would, and then: every backup that it
 * ever made is in its list, the last one is restored whole, and one more is made and is in the list too. And a new computer, with the recovery key alone, opens every
 * folder, lists all of them and restores the last one. In one folder, before anybody opens what the others changed, the end of somebody else's last backup is cut: it is never
 * told as lost, nor deleted, by a computer that doesn't know who made it. Every computer is a process of its own. */
#define main keys_main
#include "backup_keys_test.c"
#undef main

#define POOL 16                             /* (nearly all of its time goes in waiting) */
static char me;                             /* 'A', 'B', 'C', or 'Z': the new one */
static char *keep(const char *k) { char f[40]; snprintf(f, sizeof f, "%c-%s", me, k); char *v = load(f); return v ? v : strdup(""); }
static void keep_(const char *k, const char *v) { char f[40]; snprintf(f, sizeof f, "%c-%s", me, k); save(f, v); }
static int keep_n(const char *k, int more) { char *v = keep(k), t[20]; int n = atoi(v) + more; free(v); if (more) { snprintf(t, sizeof t, "%d", n); keep_(k, t); } return n; }
static char disk[320];
static int one_folder(void) { char *v = load("one-folder"); int r = v && *v; free(v); return r; }
/* how many backups there are where x makes its own, and what the last one has */
static int made_by(char x) { int n = 0; for (const char *c = "ABC"; *c; c++) if (*c == x || one_folder()) { char f[20]; snprintf(f, sizeof f, "%c-made", *c); char *v = load(f); n += v ? atoi(v) : 0; free(v); } return n; }
static void disk_in(int in) {
    char w[340];
    snprintf(w, sizeof w, "%s-away", disk);
    if (in ? !access(w, F_OK) && rename(w, disk) : rename(disk, w)) perror("the disk");
}
/* the disk is looked at again, as when the window is open */
static void looked(void) { pthread_mutex_lock(&mu); for (int i = 0; i < ndests; i++) look(dests[i]); pthread_mutex_unlock(&mu); for (int i = 0; i < 6; i++) turn(50); quiet_(20); }
static void on(void) {
    char h[8] = { 'h', me, 0 };
    snprintf(disk, sizeof disk, "%s/a", D);
    mkdir(disk, 0700);
    computer(h, access((snprintf(why_not, sizeof why_not, "%.70s", ""), T), F_OK) ? 0 : keep_n("been", 0) == 0);
    keep_n("been", 1);
    looked();
}

/* the job of its own: the home's folder, on the disk, with that set */
static void own_job(const char *sid) {
    char v[8000], *c = conf(), *q = strstr(c, "\"jobs\":["), *z = strrchr(c, ']');
    int none = z - q <= 8 || one_folder();      /* (there, what it was looked at with goes: it is the same folder) */
    char in[300] = "", *a = one_folder() && me != 'A' ? load("A-folder") : NULL;
    if (a) snprintf(in, sizeof in, "\"folder\":\"%s\",", a);
    free(a);
    if (none && z - q > 8) { const char *no = set_jobs("[]"); CHECK(!no[0], "%c: what was only to restore is taken out: %s", me, no); }
    snprintf(v, sizeof v, "[%.*s%s{\"name\":\"Own\",\"icon\":\"home\",\"sources\":[\"\"],\"exclude\":[],\"dests\":[{\"path\":\"%s\",%s\"include\":null,\"interval\":\"manual\",\"at\":null,\"encrypt\":true,\"keys\":\"%s\"}]}]",
             none ? 0 : (int)(z - q - 8), q + 8, none ? "" : ",", disk, in, sid);
    const char *no = set_jobs(v);
    CHECK(!no[0], "%c: its job: %s, %.300s", me, no, v);
    keep_("own", taken("Own", 0));
    CHECK(dest_id[0], "%c: taken: %s", me, why_not);
}
static void backs_up(void) {
    char t[80], *own = keep("own");
    snprintf(t, sizeof t, "what %c wrote before backup %d", me, keep_n("made", 0) + 1);
    put("letter.txt", t, 3000);
    const char *no = run_at("Own", own);
    if (!no[0]) { keep_n("made", 1); snprintf(t, sizeof t, "what %c wrote before backup %d", me, keep_n("made", 0)); keep_("last", t); char id[BK_ID_LEN]; taken("Own", 0); looked(); last_id_of("Own", own, id); keep_("id", id); }
    CHECK(!no[0], "%c: a backup: %s", me, no);
    free(own);
}
/* what opens the sets that anybody made: the person knows them all */
static int npw(void) { char *v = load("npw"); int n = v ? atoi(v) : 0; free(v); return n; }
static const char *pw(int i) { static char t[2][40]; static int k; k ^= 1; snprintf(t[k], 40, "the password number %d", i); return t[k]; }
static const char *asks(BackupKeysAsk q) {
    static char e[256];
    e[0] = 0;
    int n = backup_keys_ask(&q, e, sizeof e);
    if (n > 0) { const char *s = wait_op(); if (s != e) snprintf(e, sizeof e, "%s", s); }
    return e;
}
static char said_where[PATH_MAX];
static void where_of(void) {
    char *j = backup_keys_op();
    JDoc d;
    said_where[0] = 0;
    if (j && !json_parse(j, strlen(j), &d, NULL, 0)) { if (json_str(d.root, "where")) snprintf(said_where, sizeof said_where, "%s", json_str(d.root, "where")); json_free(&d); }
    free(j);
}
/* with every password there has been, the newest first. "done", or the last answer that isn't "wrong" */
static const char *opens_with_any(BackupKeysAsk q) {
    static char r[64];
    snprintf(r, sizeof r, "wrong");
    for (int i = npw(); i >= 1; i--) {
        q.proof = "password";
        q.proof_password = pw(i);
        const char *a = asks(q);
        if (!strcmp(a, "done")) return "done";
        if (strcmp(a, "wrong")) snprintf(r, sizeof r, "%.60s", a);
        if (!strcmp(a, "not-ours")) save("went-apart", "1");
    }
    return r;
}

static void makes(void) {
    on();
    ASK("recovery", .what = "make", .mode = "password", .password = pw(1));
    CHECK(!backup_keys_noted(op_no) && !strcmp(wait_op(), "done"), "noted");
    save("set", setid);
    save("rec", rec);
    save("npw", "1");
    own_job(setid);
    backs_up();
}
/* the other one's folder, only to restore: the window's Restore from a disk…, and then Join */
static void looks_at(const char *folder, const char *job) {
    char e[256] = "", *sid = load("set");
    const char *paths[] = { disk };
    CHECK(!backup_keys_look(paths, 1, e, sizeof e), "a look: %s", e);
    quiet_(20);
    const char *no = rescue_job(job, disk, folder, 1, sid, ",\"restoreOnly\":true", "manual");
    if (!strcmp(no, "backup.openFirst")) {              /* it knows nothing of the set: opened where it is, first */
        char *r = load("rec");
        const char *a = me == 'Z' ? asks((BackupKeysAsk){ .what = "open", .path = disk, .folder = folder, .proof = "recovery", .proof_recovery = r })
                                  : opens_with_any((BackupKeysAsk){ .what = "open", .path = disk, .folder = folder });
        CHECK(!strcmp(a, "done"), "%c opens %s's folder: %s", me, job, a);
        no = rescue_job(job, disk, folder, 1, sid, ",\"restoreOnly\":true", "manual");
        free(r);
    }
    CHECK(!no[0] && taken(job, 0)[0], "%c: %s's folder: %s %s", me, job, no, why_not);
    free(sid);
}
static void joins(const char *whose) {
    char f[40], job[20], *sid = load("set");
    on();
    snprintf(f, sizeof f, "%c-folder", whose[0]);
    snprintf(job, sizeof job, "Of%c", whose[0]);
    char *folder = load(f);
    looks_at(folder, job);
    char d[40];
    snprintf(d, sizeof d, "%s", dest_id);
    const char *a = "wrong";
    for (int i = npw(); i >= 1 && strcmp(a, "done"); i--) a = asks((BackupKeysAsk){ .what = "join", .job = job_id(job), .dest = d, .proof = "password", .proof_password = pw(i) });
    CHECK(!strcmp(a, "done"), "%c joins from %s: %s, dest %s, %.400s", me, whose, a, d, conf());
    own_job(sid);
    backs_up();
    free(folder); free(sid);
}
/* the folder of its own job, for the others */
static void says_folder(void) {
    char *own = keep("own");
    pthread_mutex_lock(&mu);
    const Dest *d = dest_of(NULL, own);
    if (d) keep_("folder", strrchr(d->machine, '/') + 1);
    /* (whoever signs there and isn't known to be another one) */
    char *s = d ? sh("for f in '%s'/say-*-signs /dev/null; do cat \"$f\" 2>/dev/null; echo; done > '%s/known'; grep -ah '^signer ' '%s'/backups/*.use | cut -c8- | sort -u | grep -vxFf '%s/known' | head -1 | tr -d '\n'", T, T, d->machine, T) : NULL;
    if (s) keep_("signs", s);
    free(s);
    pthread_mutex_unlock(&mu);
    CHECK(d != NULL, "%c: its folder", me);
    free(own);
}
static void changes(int in) {
    on();
    char *sid = load("set"), t[20];
    if (!in) { disk_in(0); looked(); }
    const char *a = "";
    int n = npw() + 1;
    for (int turns = 0; turns < 4; turns++) {
        a = "wrong";
        for (int i = n - 1; i >= 1 && !strcmp(a, "wrong"); i--) a = asks((BackupKeysAsk){ .what = "change", .change = "password", .set = sid, .proof = "password", .proof_password = pw(i), .password = pw(n) });
        if (strcmp(a, "changed")) break;
        /* what the window says then: open that one first. When nothing of it can be taken, it isn't in the way any more */
        where_of();
        char *cut = strstr(said_where, "/" BK_DIRNAME "/");
        CHECK(in && cut, "%c: where it was changed is told: %s", me, said_where);
        if (!cut) break;
        *cut = 0;
        const char *o = opens_with_any((BackupKeysAsk){ .what = "open", .path = said_where, .folder = cut + strlen("/" BK_DIRNAME "/") });
        CHECK(!strcmp(o, "done") || !strcmp(o, "not-ours"), "%c opens what was changed: %s", me, o);
    }
    CHECK(!strcmp(a, "done"), "%c changes the password with the disk %s: %s", me, in ? "in" : "away", a);
    snprintf(t, sizeof t, "%d", n);
    save("npw", t);
    if (!in) { disk_in(1); looked(); }
    backs_up();
    free(sid);
}
/* job: of's folder. The last backup that `of` made is restored whole. And the others' of that folder, when it is everybody's: they are in the list and are restored, or it is
 * told that they are there. seen: each has opened by now what the rest changed, so nothing is left to be told, but when two took something off without seeing the other's
 * (docs/BACKUP-KEYS.md 5): then what the other one made may open only there, and it says that. One's own are always in the list, and open */
static void all_there(const char *job, const char *dest, char of, int seen) {
    int made = made_by(of), n = count_of(dest), others = (int)json_num(dest_st(dest), "others", -1);
    char *apart = load("went-apart");
    int all = !one_folder() || (seen && !*apart);
    CHECK(n + others == made && n >= keep_n("made", 0) && (!all || !others), "%c: every backup of %c is in the list: %d of %d (%d that nobody known signed), %s", me, of, n, made, others, json_str(dest_st(dest), "why"));
    for (const char *x = one_folder() ? "ABC" : (char[]){ of, 0 }; *x; x++) {
        char f[40], p[700];
        snprintf(f, sizeof f, "%c-id", *x);
        char *id = load(f), *listed;
        snprintf(f, sizeof f, "%c-last", *x);
        char *want = load(f);
        put("letter.txt", "something else now", 0);
        const char *no = *id ? restore_one(job, dest, id) : "";
        listed = sh("cat '%s/letter.txt' '%s/letter (r).txt' 2>/dev/null | tr -d '\\0' | head -c 120", H, H);
        int whole = !no[0] && memmem(listed, strlen(listed), want, strlen(want)), told = strstr(no, "keysOther") || strstr(no, "noSuchBackup");
        CHECK(!*id || whole || (told && *x != me && !all), "%c: the last one of %c is restored: '%s' (%.60s)", me, *x, no, listed);
        if (*id && !whole) printf("    %c, the last one of %c: %s\n", me, *x, no);
        free(id); free(want); free(listed);
        snprintf(p, sizeof p, "%s/letter (r).txt", H);
        unlink(p);
    }
    free(apart);
}
/* the window is opened: whatever it says that another computer changed is opened, and then this one's backups are all there and go on */
static void at_the_end(int seen) {
    on();
    char *own = keep("own"), *sid = load("set");
    for (const char *x = "ABC"; *x; x++) {
        char f[20], job[20];
        snprintf(f, sizeof f, "%c-folder", *x);
        char *folder = load(f);
        if (*x == me || !folder || !folder[0] || (one_folder() && *x == (me == 'A' ? 'C' : 'B'))) { free(folder); continue; }
        /* (in one folder there is one to look at, its own, and once) */
        snprintf(job, sizeof job, one_folder() ? "Own" : "Of%c", *x);
        if (!job_id(job)[0]) looks_at(folder, job); else taken(job, 0);
        looked();
        char d[40];
        snprintf(d, sizeof d, "%s", dest_id);
        const JVal *l = json_get(dest_st(d), "later");
        if (l && l->type == J_OBJ) {
            /* the newest password may open only its own, and then the window asks still: the person goes on with the ones of before */
            char a[64] = "wrong";
            int still = 1;
            for (int i = npw(); i >= 1 && still; i--) {
                const char *r = asks((BackupKeysAsk){ .what = "open", .set = sid, .job = job_id(job), .dest = d, .proof = "password", .proof_password = pw(i) });
                if (strcmp(r, "wrong")) snprintf(a, sizeof a, "%s", r);
                int out = !strcmp(r, "done") && bko_outside(sid);
                CHECK(!out, "%c took up %c's, and is out of it", me, *x);
                looked();
                still = (l = json_get(dest_st(d), "later")) && l->type == J_OBJ;
            }
            CHECK(!strcmp(a, "done") || !strcmp(a, "not-ours"), "%c opens %c's, which was changed: %s", me, *x, a);
            if (!strcmp(a, "not-ours")) save("went-apart", "1");
            printf("    %c takes up %c's: %s\n", me, *x, a);
            CHECK(!still, "%c: with every password there has been, it is still told to open %c's: %s", me, *x, a);
        }
        free(folder);
    }
    backup_away();
    looked();
    const char *a = opens_with_any((BackupKeysAsk){ .what = "open", .set = sid, .job = job_id("Own"), .dest = own });
    CHECK(!strcmp(a, "done"), "%c opens its own: %s", me, a);
    looked();
    all_there("Own", own, me, seen);
    backs_up();
    all_there("Own", own, me, seen);
    free(own); free(sid);
}
/* in one folder: the end of the last backup of another computer is cut, and this one frees room. (dest_st: what the window is told) */
static void somebodys_cut(void) {
    on();
    char *own = keep("own"), *all = sh("ls '%s/" BK_DIRNAME "'/*/backups/*.use | tr '\n' ' '", disk);
    taken("Own", 0);
    /* whose each one is: by whom it was signed, as anybody can read */
    const char *names = "ABC";
    char pub[3][70] = { "", "", "" };
    for (int i = 0; i < 3; i++) { char f[20]; snprintf(f, sizeof f, "%c-signs", names[i]); char *v = load(f); if (v) snprintf(pub[i], 70, "%s", v); free(v); }
    for (int i = 0; i < 3; i++) {
        if (names[i] == me || !pub[i][0]) continue;
        char *f = sh("grep -la '^signer %s$' %s | tail -1 | tr -d '\n'", pub[i], all), id[BK_ID_LEN];
        CHECK(f[0], "one of %c's", names[i]);
        const char *b = strrchr(f, '/');
        snprintf(id, sizeof id, "%s", b ? b + 1 : "");
        free(sh("cp -p '%s' '%s/kept.use'; chmod u+w '%s'; truncate -s -40 '%s'", f, T, f, f));
        pthread_mutex_lock(&mu);
        const Dest *d = dest_of(NULL, own);
        char note[PATH_MAX + 8];
        snprintf(note, sizeof note, "%s/sweep", d->kstate);
        pthread_mutex_unlock(&mu);
        fclose(fopen(note, "w"));
        backs_up();
        looked();
        /* shut, and then open: only one that opens here is said to be restored here, and can be deleted */
        for (int open = 0; open < 2; open++) {
            if (open) {
                char *sid = load("set");
                const char *a = opens_with_any((BackupKeysAsk){ .what = "open", .set = sid, .job = job_id("Own"), .dest = own });
                CHECK(!strcmp(a, "done"), "%c opens its own: %s", me, a);
                free(sid);
                looked();
            }
            const JVal *l = json_get(dest_st(own), "damaged");
            char left[20], who[BK_ID_LEN];
            snprintf(left, sizeof left, "%s", l && l->kid ? json_str(l->kid, "left") : "");
            snprintf(who, sizeof who, "%s", l && l->kid ? json_str(l->kid, "id") : "");
            const char *no = restore_one("Own", own, id);
            int whole = !no[0];
            CHECK(!strcmp(who, id) && (!strcmp(left, "elsewhere") || !strcmp(left, open ? "some" : "unknown")), "%c, open %d, of %c's with its end cut: '%s' '%s'", me, open, names[i], who, left);
            CHECK(whole == !strcmp(left, "some"), "%c, open %d: what is said of %c's is what happens: '%s', '%s'", me, open, names[i], left, no);
            printf("    %c, open %d, of %c's with its end cut: %s\n", me, open, names[i], left);
            if (whole) continue;
            char e[256] = "";
            BkAt at = at_of("Own", own);
            CHECK(backup_delete_at(&at, id, e, sizeof e) && strstr(e, !strcmp(left, "unknown") ? "openFirst" : "deleteNotKnown"), "%c doesn't delete it: %s", me, e);
            pthread_mutex_lock(&mu);            /* nor when it is asked of the disk */
            snprintf(((Dest *)dest_of(NULL, own))->del, BK_ID_LEN, "%s", id);
            wake();
            pthread_mutex_unlock(&mu);
            quiet_(20);
            CHECK(!access(f, F_OK), "it is there");
        }
        free(sh("find '%s' -name '* (r)*' -delete", H));
        backup_away();
        free(sh("cp -p '%s/kept.use' '%s'", T, f));
        looked();
        CHECK(!json_get(dest_st(own), "damaged")->kid, "%c: whole again, it isn't told", me);
        free(f);
    }
    free(own); free(all);
}
/* nothing but the disk and the recovery key */
static void a_new_one(void) {
    on();
    char *r = load("rec");
    for (const char *x = "ABC"; *x; x++) {
        char f[20], job[20], d[40];
        snprintf(f, sizeof f, "%c-folder", *x);
        char *folder = load(f);
        if (!folder || !folder[0] || (one_folder() && *x != 'A')) { free(folder); continue; }
        snprintf(job, sizeof job, "Of%c", *x);
        looks_at(folder, job);
        snprintf(d, sizeof d, "%s", dest_id);
        ASK("done", .what = "open", .job = job_id(job), .dest = d, .proof = "recovery", .proof_recovery = r);
        looked();
        all_there(job, d, *x, 0);
        free(folder);
        backup_away();
        looked();
    }
    free(r);
}

/* ---- the orders ---- */
static const char *self;
static int step(const char *what, char who, const char *arg, const char *dir) {
    char c[900];
    snprintf(c, sizeof c, "'%s' step %s %c '%s' '%s' 2>>'%s/log'", self, what, who, arg, dir, dir);
    return system(c);
}
static int order(const char *all) {
    const char *o = all + (*all == '=');
    const char *b = getenv("TMPDIR");
    char t[180], c[400];
    snprintf(t, sizeof t, "%s/lordos-bkapart-XXXXXX", b ? b : "/tmp");
    if (!mkdtemp(t)) return 2;
    snprintf(c, sizeof c, "%s/disk", t);
    mkdir(c, 0700);
    if (*all == '=') { snprintf(c, sizeof c, "%s/say-one-folder", t); FILE *f = fopen(c, "w"); if (f) { fputs("1", f); fclose(f); } }
    int three = strchr(o, 'C') || strchr(o, 'c'), late = strchr(o, 'j') != NULL;
    int bad = step("make", 'A', "", t) | step("join", 'B', "A", t);
    if (three && !late) bad |= step("join", 'C', "B", t);
    for (const char *p = o; *p; p++) {
        if (*p == ' ' || *p == 'j') continue;
        if (p[1] == 'j') { char w[2] = { (char)(*p & ~32), 0 }; bad |= step("join", 'C', w, t); continue; }
        bad |= step("change", (char)(*p & ~32), *p & 32 ? "away" : "in", t);
    }
    if (*all == '=') for (const char *p = three ? "ABC" : "AB"; *p; p++) bad |= step("cut", *p, "", t);
    /* who looks first is another order: both are tried by the letter that began */
    const char *w = (*o & ~32) == 'B' ? "BAC" : "ABC";
    for (; *w; w++) if (*w != 'C' || three) bad |= step("end", *w, "", t);
    bad |= step("new", 'Z', "", t);
    /* and once more, now that each has seen what the others did */
    for (w = "AB"; *w; w++) bad |= step("end", *w, "seen", t);
    printf("  %-14s %s\n", all, bad ? "FAILED" : "right");
    fflush(stdout);
    if (!bad || !getenv("KEEP")) { snprintf(c, sizeof c, "chmod -R u+w '%s'; find '%s' -delete", t, t); if (system(c)) { } } else printf("  kept: %s\n", t);
    return bad != 0;
}
static char orders_[4096][16];
static int norders;
static void every(const char *abc, int len, char *at, int n) {
    if (n) { at[n] = 0; if (norders < 4096) memcpy(orders_[norders++], at, 16); }
    if (n < len) for (const char *p = abc; *p; p++) { char k[16] = { 0 }; memcpy(k, at, (size_t)n); k[n] = *p; every(abc, len, k, n + 1); }
}
int main(int argc, char **argv) {
    self = argv[0];
    if (argc == 6 && !strcmp(argv[1], "step")) {
        snprintf(T, sizeof T, "%s", argv[5]);
        snprintf(D, sizeof D, "%s/disk", T);
        me = argv[3][0];
        signal(SIGPIPE, SIG_IGN);
        alarm(400);
        const char *w = argv[2];
        if (!strcmp(w, "make")) { makes(); says_folder(); }
        else if (!strcmp(w, "join")) { joins(argv[4]); says_folder(); }
        else if (!strcmp(w, "change")) changes(!strcmp(argv[4], "in"));
        else if (!strcmp(w, "cut")) somebodys_cut();
        else if (!strcmp(w, "end")) at_the_end(!strcmp(argv[4], "seen"));
        else if (!strcmp(w, "new")) a_new_one();
        else return 2;
        fflush(stdout);
        _exit(fails != 0);
    }
    if (argc == 3 && !strcmp(argv[1], "one")) return order(argv[2]);
    if (argc >= 2 && !strcmp(argv[1], "all")) {
        char k[16] = { 0 };
        int n = argc > 2 ? atoi(argv[2]) : 3;
        every("ABab", n, k, 0);
        for (int i = 0; i < 64; i++) { const char s[] = "AaBbCc"; if (i < 36) snprintf(orders_[norders++], 16, "%c%c", s[i / 6], s[i % 6]); }
        static const char *const more[] = { "Ajb", "aAjB", "aajbb", "abAjc", "aaBjcc", "abcabc", "aabbcc", "CcBbAa", "aBcAbC", "=", "=a", "=A", "=b", "=B", "=ab", "=ba", "=aa", "=bb", "=AB", "=aB", "=Ab", "=aab", "=bba", "=aac", "=abc", "=ABC", "=cba" };
        for (size_t i = 0; i < sizeof more / sizeof *more; i++) snprintf(orders_[norders++], 16, "%s", more[i]);
    } else {
        /* the two of the review (one change, and two, that the other didn't see), each one's own, both at once, and three computers */
        static const char *const few[] = { "a", "aa", "ab", "aAb", "bBa", "AB", "aajb", "aac", "=", "=a", "=b", "=ab", "=AB", "=aac" };
        for (size_t i = 0; i < sizeof few / sizeof *few; i++) snprintf(orders_[norders++], 16, "%s", few[i]);
    }
    int going = 0, bad = 0, st;
    for (int i = 0; i < norders; i++) {
        if (going == POOL) { if (wait(&st) > 0) { going--; bad += st != 0; } }
        fflush(stdout);
        pid_t p = fork();
        if (!p) { fflush(stdout); _exit(order(orders_[i])); }
        going += p > 0;
    }
    while (going && wait(&st) > 0) { going--; bad += st != 0; }
    printf("backup-apart-test: %d orders, %d failed\n", norders, bad);
    return bad != 0;
}
