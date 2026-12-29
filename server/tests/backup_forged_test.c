/* backup_forged_test.c — somebody who can write on the backup disk, and doesn't have the passphrase, puts files in an
 * encrypted backup (docs/SYSTEM.md, "Encryption"): a .bashrc, an autostart entry, a program, a launcher, links and paths with
 * "..", encrypted with the empty key, which everybody has. A restore, of everything and with Replace, puts none of it in the
 * home. With the person's yes (BACKUP_RECOVER) they are in a folder of their own and nowhere else, and nothing there is of a kind
 * that the shell or LordOS opens by itself. The real backup.c, engine.c and crypt.c. */
#include <pthread.h>
#include "../src/backup/backup.c"
#pragma GCC diagnostic ignored "-Wformat-truncation"
#include <ftw.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)

static char T[600], H[700], D[700], M[1500], SNAP[1600], BOX[1800];
#define E10 "\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9"
#define LONG E10 E10 E10 E10 E10 E10 E10     /* 140 bytes: two of them don't fit in a name of the answer */
static const char EVIL[] = "echo SOMEBODY-ELSE-WROTE-THIS";
int __real_fsops_allowed(const char *p);
int __wrap_fsops_allowed(const char *p);
int __wrap_fsops_allowed(const char *p) { return !strncmp(p, D, strlen(D)) || __real_fsops_allowed(p); }
size_t vm_backup_hold(const char *rel) { (void)rel; return 0; }
int vm_dir_active(const char *dir, int (*alive)(long pid)) { (void)dir; (void)alive; return 0; }

static void sh(const char *fmt, ...) {
    char c[8000];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(c, sizeof c, fmt, ap);
    va_end(ap);
    if (system(c)) { fprintf(stderr, "sh: %s\n", c); exit(2); }
}
static void forge(const char *rel, mode_t mode) {
    static const uint8_t everybodys[BKC_KEY];
    char p[2400], plain[700];
    snprintf(p, sizeof p, "%s/%s", SNAP, rel);
    snprintf(plain, sizeof plain, "%s/evil", T);
    int in = open(plain, O_RDONLY), out = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (in < 0 || out < 0 || bkc_encrypt_fd(in, out, everybodys, NULL, NULL)) { perror(p); exit(2); }
    fchmod(out, mode);
    close(in); close(out);
}

/* the home: where their words are, and what kind of things there are in the box */
static int in_home, in_box, links_out, bad_box;
static char where[PATH_MAX], bad[PATH_MAX];
static int look_cb(const char *p, const struct stat *st, int flag, struct FTW *f) {
    int boxed = BOX[0] && !strncmp(p, BOX, strlen(BOX));
    const char *base = p + f->base;
    if (flag == FTW_SL || flag == FTW_SLN) {
        char l[PATH_MAX];
        ssize_t k = readlink(p, l, sizeof l - 1);
        l[k > 0 ? k : 0] = 0;
        if (strstr(l, "disk") || strstr(l, "..") || strstr(l, "Recovered") || strstr(l, "/etc") || strstr(l, "/usr") || !strcmp(l, "/tmp/x")) { links_out++; snprintf(where, sizeof where, "%s", p); }
        if (boxed) { bad_box++; snprintf(bad, sizeof bad, "a link: %s", p); }
        return 0;
    }
    if (boxed && strcmp(p, BOX)) {
        size_t n = strlen(base);
        if (base[0] == '.' || strstr(base, "\xe2\x80\xae") || (n > 8 && !strcmp(base + n - 8, ".desktop")) || (n > 7 && !strcmp(base + n - 7, ".lordvm")) ||
            (flag == FTW_F && (st->st_mode & 07777) != 0600) || (flag == FTW_D && (st->st_mode & 07777) != 0700)) { bad_box++; snprintf(bad, sizeof bad, "%s %o", p, st->st_mode & 07777); }
    }
    if (flag != FTW_F) return 0;
    char b[4096] = "";
    int fd = open(p, O_RDONLY);
    ssize_t n = read(fd, b, sizeof b - 1);
    close(fd);
    if (n > 0 && memmem(b, (size_t)n, EVIL, sizeof EVIL - 1)) { if (boxed) in_box++; else { in_home++; snprintf(where, sizeof where, "%s", p); } }
    return 0;
}
static void look_home(void) { in_home = in_box = links_out = bad_box = 0; where[0] = bad[0] = 0; nftw(H, look_cb, 32, FTW_PHYS); }

static char *want;
static int until(const char *part, int ms) {
    for (int i = 0; i < ms / 5; i++) { free(want); want = backup_status_json(); if (want && strstr(want, part)) return 1; usleep(5000); }
    return 0;
}
static const char *rest(void) { const char *r = want ? strstr(want, "\"restore\":") : NULL; return r ? r : "-"; }
static long num(const char *k) { char q[40]; snprintf(q, sizeof q, "\"%s\":", k); const char *p = strstr(rest(), q); return p ? atol(p + strlen(q)) : -1; }
static int restore(const char *rel, int how, const char *to) {
    char err[256] = "";
    if (backup_restore(SNAP + strlen(M) + 1, rel, how, " (r)", to, err, sizeof err)) return -1;
    return until("\"restore\":{\"done\":true", 10000) ? 0 : -2;
}

static void write_back(const char *info) {
    char p[1700];
    snprintf(p, sizeof p, "%s/" BKC_FILE, M);
    FILE *f = fopen(p, "w");
    if (!f) exit(2);
    fputs(info, f);
    fclose(f);
}

int main(void) {
    alarm(120);
    const char *b = getenv("TMPDIR");
    char tt[500], err[256], hn[64] = "", hp[64];
    uint8_t key0[BKC_KEY];
    snprintf(tt, sizeof tt, "%s/bkforge.XXXXXX", b ? b : "/tmp");
    if (!mkdtemp(tt) || !realpath(tt, T)) return 2;
    snprintf(H, sizeof H, "%s/home", T);
    snprintf(D, sizeof D, "%s/disk", T);
    gethostname(hn, sizeof hn - 1);
    bkcli_host_part(hn, hp, sizeof hp);
    snprintf(M, sizeof M, "%s/" BK_DIRNAME "/%s-tester", D, hp);
    sh("mkdir -p '%s/.config/lordos' '%s/Docs' '%s' && cd '%s' && echo mine > Docs/right.txt && echo '# mine' > .vimrc && ln -s right.txt Docs/near && ln -s '%s/Docs/right.txt' Docs/abs && ln -s Docs/right.txt kept && mkdir .ssh bin && echo k > .ssh/id && echo t > bin/mine && echo t > Docs/own.sh && chmod 755 Docs/own.sh && echo '%s' > '%s/evil'",
       H, H, M, H, H, EVIL, T);
    fsops_init(H, "nobody");
    if (bkc_setup(M, "correct horse", key0)) return 2;
    BkRun r = { .home = H, .machine = M, .key = key0, .min_free = 1 };
    r.excl[r.nexcl++] = ".config";
    CHECK(!bk_snapshot(&r, time(NULL) - 3600), "a backup: %s", r.error);
    snprintf(SNAP, sizeof SNAP, "%s/%s", M, r.id);
    /* what they leave in it */
    sh("mkdir -p '%s/Docs/" LONG "' '%s/Docs/sub' '%s/Work'", SNAP, SNAP, SNAP);
    sh("mkdir -p '%s/.config/autostart' '%s/.config/app' '%s/VM.lordvm' '%s/.local/share/applications'", SNAP, SNAP, SNAP, SNAP);
    static const char *const files[] = { ".bashrc", ".config/autostart/evil.desktop", ".config/app/config", "VM.lordvm/machine.json",
                                         "Docs/launcher.desktop", "Docs/run.sh", ".local/share/applications/x.desktop",
                                         "Docs/pic\xe2\x80\xaegpj.desktop" /* it reads "pic" + "potksed.jpg" */, "Docs/" LONG "/" LONG };
    const int nf = sizeof files / sizeof *files;
    for (int i = 0; i < nf; i++) forge(files[i], 0755);
    char pl[800], l1[2000];
    snprintf(l1, sizeof l1, "%s/Docs/a\nb\xe2\x80\xae" "c", SNAP);
    if (symlink("x\ny", l1)) return 2;
    snprintf(pl, sizeof pl, "%s/evil", D);
    sh("cp '%s/evil' '%s'", T, pl);
    snprintf(l1, sizeof l1, "%s/.profile", SNAP);
    if (symlink(pl, l1)) return 2;
    snprintf(l1, sizeof l1, "%s/Docs/up", SNAP);
    if (symlink("../../disk/evil", l1)) return 2;
    snprintf(l1, sizeof l1, "%s/Docs/tmp", SNAP);
    if (symlink("/tmp/x", l1)) return 2;
    snprintf(l1, sizeof l1, "%s/through", SNAP);
    if (symlink(".config", l1)) return 2;
    /* the review's first attack: ".." after another link leaves from where that one leads, and its words look harmless */
    static char esc[900], guess[1700], key[] = "../.ssh/id";
    snprintf(esc, sizeof esc, "d/../%s/evil", strrchr(D, '/') + 1);
    /* the second: at the recovery folder, before there is one */
    snprintf(guess, sizeof guess, "../LordOS-Recovered-%s/_.bashrc", r.id);
    const char *const links[][2] = { { "d", "/etc" }, { "Docs/d", "/etc" }, { ".bash_login", esc }, { "Docs/esc", esc }, { "Docs/box", guess }, { ".zshrc", guess + 3 },
        /* a chain of three */
        { "Docs/c1", "right.txt" }, { "Docs/c2", "c1" }, { "Docs/c3", "c2" }, { "way", "Docs" }, { "Docs/turn", "../way/right.txt" }, { "way2", "way/sub/../right.txt" },
        { "Docs/key", key }, { ".config/systemd", "Docs" }, { "Docs/none", "not-there" }, { "Docs/whole", "/usr/bin/env" },
        /* a ".." after a name, though it stays; a path of the whole disk whose words are in the home too */
        { "Docs/dn", "sub/../right.txt" }, { "Docs/ab", "/Docs/right.txt" },
        /* what runs by its name: ~/bin is in PATH, and a link to a program is one more name for it */
        { "bin/ls", "../Docs/right.txt" }, { "Work/bin", "../Docs" }, { "Docs/tool", "own.sh" }, { "Docs/inbin", "../bin/mine" }, { "cabin", "Docs" } };
    for (size_t i = 0; i < sizeof links / sizeof *links; i++) {
        snprintf(l1, sizeof l1, "%s/%s", SNAP, links[i][0]);
        if (symlink(links[i][1], l1)) { perror(l1); return 2; }
    }
    sh("cp '%s/evil' '%s/clear.txt'", T, SNAP);                 /* and one in the clear */

    char conf[900];
    snprintf(conf, sizeof conf, "%s/.config/lordos/backup.json", H);
    FILE *f = fopen(conf, "w");
    if (!f) return 2;
    fprintf(f, "{\"dest\":\"%s\",\"interval\":\"manual\",\"pauseOnBattery\":false,\"encrypt\":true,\"exclude\":[\".config\"]}", D);
    fclose(f);
    CHECK(!backup_start(H, "tester") && until("\"checking\":false", 5000), "start");
    CHECK(!backup_unlock("correct horse", 0, err, sizeof err) && until("\"unlock\":{\"done\":true,\"ok\":true", 20000), "unlock");

    /* everything, replacing: the person's own comes back, theirs doesn't */
    sh("cd '%s' && rm -rf Docs .vimrc && echo mine > .bashrc", H);
    CHECK(!restore("", 1, NULL), "restore everything");
    look_home();
    CHECK(!in_home, "something of theirs is in the home: %s", where);
    CHECK(!links_out, "a link of theirs is in the home: %s", where);
    sh("cd '%s' && grep -qx mine .bashrc && grep -qx mine Docs/right.txt && test -f .vimrc && test -x Docs/own.sh && test \"$(readlink kept)\" = Docs/right.txt", H);
    /* no link is made, whatever it says: theirs nor the person's */
    static const char *const out_[] = { "d", "Docs/d", ".bash_login", "Docs/esc", "Docs/box", ".zshrc", "Docs/c2", "Docs/c3", "Docs/turn", "way2", "Docs/key",
                                        ".config/systemd", "Docs/none", "Docs/whole", "Docs/dn", "Docs/ab", "bin/ls", "Work/bin", "Docs/tool", "Docs/inbin", ".profile", "Docs/up", "Docs/tmp", "through",
                                        "Docs/near", "Docs/abs", "Docs/c1", "way", "cabin", "Docs/a\nb\xe2\x80\xae" "c" };
    for (size_t i = 0; i < sizeof out_ / sizeof *out_; i++) {
        char at[900];
        struct stat ls;
        snprintf(at, sizeof at, "%s/%s", H, out_[i]);
        CHECK(lstat(at, &ls), "%s was made", out_[i]);
    }
    CHECK(num("emptyKey") == 7 && num("links") == (long)(sizeof out_ / sizeof *out_) && strstr(rest(), "\"ok\":false"), "told how many (the other two are at places no restore writes): %.700s", rest());
    /* and the whole list is in a file of the home */
    char list[1500] = "";
    const char *lf = strstr(rest(), "\"linksFile\":\"");
    if (lf) snprintf(list, sizeof list, "%.*s", (int)strcspn(lf + 13, "\""), lf + 13);
    struct stat ls;
    snprintf(l1, sizeof l1, "%s/LordOS-Links-%s-", H, SNAP + strlen(M) + 1);
    CHECK(!strncmp(list, l1, strlen(l1)) && strlen(list) == strlen(l1) + 20 && !lstat(list, &ls) && S_ISREG(ls.st_mode) && (ls.st_mode & 07777) == 0600, "the list: %s", list);
    static char text[16384];
    FILE *lt = fopen(list, "r");
    size_t tn = lt ? fread(text, 1, sizeof text - 1, lt) : 0;
    if (lt) fclose(lt);
    text[tn] = 0;
    size_t lines = 0;
    for (size_t i = 0; i < tn; i++) lines += text[i] == '\n';
    CHECK(lines == sizeof out_ / sizeof *out_, "one line each (%zu): %s", lines, text);
    CHECK(strstr(text, "Docs/up -> ../../disk/evil\n") && strstr(text, "Docs/near -> right.txt\n") && strstr(text, ".bash_login -> d/../disk/evil\n") && strstr(text, "Docs/abc -> xy\n"), "with where they led, and clean: %s", text);
    CHECK(!strstr(text, "kept"), "one that the person still has isn't news");
    snprintf(l1, sizeof l1, "%s", list);
    unlink(l1);
    CHECK(strstr(rest(), "\"unprotected\":[") && strstr(rest(), "\".bashrc\"") && strstr(rest(), "Docs/run.sh"), "and which: %.700s", rest());
    CHECK(!strstr(rest(), "\xe2\x80\xae") && strstr(rest(), "picgpj.desktop"), "no direction marks in the answer");
    const char *cutat = strstr(rest(), "Docs/" E10);
    CHECK(cutat && strcspn(cutat, "\"") >= 250 && !memcmp(cutat + strcspn(cutat, "\"") - 2, "\xc3\xa9", 2), "a long one is cut between two characters");
    /* one by one, and to another folder */
    for (int i = 0; i < nf; i++) {
        int rr = restore(files[i], i % 2, NULL);
        look_home();
        CHECK(!rr && !in_home && strstr(rest(), "\"ok\":false"), "%s by itself: %s %.300s", files[i], where, rest());
    }
    sh("mkdir -p '%s/Out'", H);
    char out[800];
    snprintf(out, sizeof out, "%s/Out", H);
    restore("", 0, out);
    look_home();
    CHECK(!in_home && !links_out, "to another folder: %s", where);
    sh("test -f '%s/Docs/right.txt' && ! find '%s' -type l | grep -q .", out, out);
    CHECK(restore("../.bashrc", 1, NULL) == -1 && restore("Docs/../../evil", 0, NULL) == -1, "a path with .. is refused");

    /* with the person's yes */
    CHECK(restore("", BACKUP_RECOVER, out) == -1, "a recovery has its own folder and no other");
    CHECK(restore("../.bashrc", BACKUP_RECOVER, NULL) == -1, "nor a path with ..");
    restore("through/app/config", BACKUP_RECOVER, NULL);
    look_home();
    CHECK(!in_home && !in_box && num("files") == 0 && num("errors") == 1, "nor through a link: %.300s", rest());
    CHECK(!restore("", BACKUP_RECOVER, NULL) && num("files") == nf && !num("errors") && strstr(rest(), "\"ok\":true"), "recovered: %.600s", rest());
    snprintf(BOX, sizeof BOX, "%s/LordOS-Recovered-%s-", H, SNAP + strlen(M) + 1);
    const char *at = strstr(rest(), BOX);
    CHECK(at && strcspn(at, "\"") == strlen(BOX) + 16, "and where, by a name that nobody could know: %.500s", rest());
    if (!at) return 1;
    snprintf(BOX, sizeof BOX, "%.*s", (int)strcspn(at, "\""), at);
    look_home();
    CHECK(in_box == nf && !in_home, "all in their folder (%d) and nowhere else: %s", in_box, where);
    CHECK(!bad_box, "nothing there opens by itself: %s", bad);
    CHECK(!links_out, "no link: %s", where);
    struct stat st;
    CHECK(!stat(BOX, &st) && (st.st_mode & 07777) == 0700, "a folder of the person's alone");
    sh("cd '%s' && test -f _.bashrc && test -f Docs/run.sh && test -f _.config/autostart/evil.desktop.recovered && ! test -e Docs/right.txt && ! test -e clear.txt", BOX);
    char late[1900];
    snprintf(l1, sizeof l1, "%s/Docs/late", SNAP);
    snprintf(late, sizeof late, "../%s/Docs/run.sh", strrchr(BOX, '/') + 1);
    if (symlink(late, l1)) return 2;
    restore("Docs/late", 0, NULL);
    snprintf(l1, sizeof l1, "%s/Docs/late", H);
    CHECK(lstat(l1, &st) && num("links") == 1, "no link to a recovery folder, once there is one");
    CHECK(!restore(".bashrc", BACKUP_RECOVER, NULL) && !strstr(rest(), BOX) && strstr(rest(), "/LordOS-Recovered-"), "again: another folder, never the same: %.500s", rest());
    sh("cd '%s' && grep -qx mine .bashrc", H);

    /* encryption.json taken away, so that the backup passes for one that isn't encrypted, in a session that never saw it */
    char info[600] = "";
    snprintf(l1, sizeof l1, "%s/" BKC_FILE, M);
    int ifd = open(l1, O_RDONLY);
    if (ifd < 0 || read(ifd, info, sizeof info - 1) < 1) return 2;
    close(ifd);
    sh("cd '%s' && rm -rf LordOS-Recovered-* Out && rm '%s/" BKC_FILE "'", H, M);
    BOX[0] = 0;
    backup_lock();
    pthread_mutex_lock(&mu); first()->enc = 0; pthread_mutex_unlock(&mu);
    CHECK(restore("clear.txt", 1, NULL) == 0 && strstr(rest(), "backup.encUnreadable"), "refused: %.300s", rest());
    look_home();
    CHECK(!in_home, "without encryption.json: %s", where);
    /* a link that is `bin` itself, where the home has none */
    write_back(info);
    sh("rm -rf '%s/bin' '%s/bin'", H, SNAP);
    snprintf(l1, sizeof l1, "%s/bin", SNAP);
    if (symlink("Docs", l1)) return 2;
    BkRestore o = { .key = key0 };
    CHECK(!bk_restore(M, SNAP + strlen(M) + 1, "", H, 0, " (r)", &o) && o.links > 0, "restored: %s", o.error);
    snprintf(l1, sizeof l1, "%s/bin", H);
    CHECK(lstat(l1, &st), "bin -> a folder was made");

    /* a backup that was never encrypted: every link as it was, as always, and nothing said about them */
    char H2[700], M2[1700], id2[BK_ID_LEN];
    snprintf(H2, sizeof H2, "%s/home/plain", T);
    snprintf(M2, sizeof M2, "%s/" BK_DIRNAME "/plain", D);
    sh("mkdir -p '%s/Docs' '%s' && cd '%s' && echo one > Docs/right.txt && ln -s right.txt Docs/near && ln -s /etc d && ln -s d/../tmp/x .bash_login && ln -s /usr/bin/env Docs/env && "
       "ln -s not-there Docs/none && ln -s Docs bin && ln -s near Docs/c2 && ln -s ../../up Docs/up && find . -type l -printf '%%p %%l\\n' | sort > ../before", H2, M2, H2);
    BkRun pr = { .home = H2, .machine = M2, .min_free = 1 };
    CHECK(!bk_snapshot(&pr, time(NULL) - 60), "a plain backup: %s", pr.error);
    memcpy(id2, pr.id, sizeof id2);
    sh("cd '%s' && rm -rf Docs d .bash_login bin && echo mine > d", H2);
    BkRestore po = { 0 };
    CHECK(!bk_restore(M2, id2, "", H2, 1, " (r)", &po) && !po.errors && !po.links && !po.links_file[0], "restored: %s", po.error);
    sh("cd '%s' && find . -type l -printf '%%p %%l\\n' | sort | cmp - ../before", H2);
    BkItem it[1];
    const char *one2[1] = { "Docs" };
    sh("rm -rf '%s/Docs'", H2);
    CHECK(!bk_restore_list(M2, id2, one2, 1, H2, 0, " (r)", &po, it, NULL, NULL) && !po.links, "a folder of it");
    sh("cd '%s' && find . -type l -printf '%%p %%l\\n' | sort | cmp - ../before", H2);

    bgsave_flush(NULL);
    sh("rm -rf '%s'", T);
    printf("backup-forged: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
