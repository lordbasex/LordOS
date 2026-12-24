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
        if (strstr(l, "disk") || strstr(l, "..") || !strcmp(l, "/tmp/x")) { links_out++; snprintf(where, sizeof where, "%s", p); }
        if (boxed) { bad_box++; snprintf(bad, sizeof bad, "a link: %s", p); }
        return 0;
    }
    if (boxed && strcmp(p, BOX)) {
        size_t n = strlen(base);
        if (base[0] == '.' || (n > 8 && !strcmp(base + n - 8, ".desktop")) || (n > 7 && !strcmp(base + n - 7, ".lordvm")) ||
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
    sh("mkdir -p '%s/.config/lordos' '%s/Docs' '%s' && cd '%s' && echo mine > Docs/right.txt && echo '# mine' > .vimrc && ln -s right.txt Docs/near && ln -s /usr/bin/env Docs/env && echo '%s' > '%s/evil'",
       H, H, M, H, EVIL, T);
    fsops_init(H, "nobody");
    if (bkc_setup(M, "correct horse", key0)) return 2;
    BkRun r = { .home = H, .machine = M, .key = key0, .min_free = 1 };
    r.excl[r.nexcl++] = ".config";
    CHECK(!bk_snapshot(&r, time(NULL) - 3600), "a backup: %s", r.error);
    snprintf(SNAP, sizeof SNAP, "%s/%s", M, r.id);
    /* what they leave in it */
    sh("mkdir -p '%s/.config/autostart' '%s/.config/app' '%s/VM.lordvm' '%s/.local/share/applications'", SNAP, SNAP, SNAP, SNAP);
    static const char *const files[] = { ".bashrc", ".config/autostart/evil.desktop", ".config/app/config", "VM.lordvm/machine.json",
                                         "Docs/launcher.desktop", "Docs/run.sh", ".local/share/applications/x.desktop" };
    const int nf = sizeof files / sizeof *files;
    for (int i = 0; i < nf; i++) forge(files[i], 0755);
    char pl[800], l1[2000];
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
    sh("cd '%s' && grep -qx mine .bashrc && grep -qx mine Docs/right.txt && test -f .vimrc && test \"$(readlink Docs/near)\" = right.txt && test \"$(readlink Docs/env)\" = /usr/bin/env", H);
    CHECK(num("emptyKey") == 5 && num("links") == 3 && strstr(rest(), "\"ok\":false"), "told how many (the other two are at places no restore writes): %.700s", rest());
    CHECK(strstr(rest(), "\"unprotected\":[") && strstr(rest(), "\".bashrc\"") && strstr(rest(), "Docs/run.sh"), "and which: %.700s", rest());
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
    CHECK(restore("../.bashrc", 1, NULL) == -1 && restore("Docs/../../evil", 0, NULL) == -1, "a path with .. is refused");

    /* with the person's yes */
    CHECK(restore("", BACKUP_RECOVER, out) == -1, "a recovery has its own folder and no other");
    CHECK(restore("../.bashrc", BACKUP_RECOVER, NULL) == -1, "nor a path with ..");
    restore("through/app/config", BACKUP_RECOVER, NULL);
    look_home();
    CHECK(!in_home && !in_box && num("files") == 0 && num("errors") == 1, "nor through a link: %.300s", rest());
    CHECK(!restore("", BACKUP_RECOVER, NULL) && num("files") == nf && !num("errors") && strstr(rest(), "\"ok\":true"), "recovered: %.600s", rest());
    snprintf(BOX, sizeof BOX, "%s/LordOS-Recovered-%s", H, SNAP + strlen(M) + 1);
    CHECK(strstr(rest(), BOX), "and where: %.500s", rest());
    look_home();
    CHECK(in_box == nf && !in_home, "all in their folder (%d) and nowhere else: %s", in_box, where);
    CHECK(!bad_box, "nothing there opens by itself: %s", bad);
    CHECK(!links_out, "no link: %s", where);
    struct stat st;
    CHECK(!stat(BOX, &st) && (st.st_mode & 07777) == 0700, "a folder of the person's alone");
    sh("cd '%s' && test -f _.bashrc && test -f Docs/run.sh && test -f _.config/autostart/evil.desktop.recovered && ! test -e Docs/right.txt && ! test -e clear.txt", BOX);
    CHECK(!restore(".bashrc", BACKUP_RECOVER, NULL) && strstr(rest(), "-2\""), "again: another folder, never the same: %.500s", rest());
    sh("cd '%s' && grep -qx mine .bashrc", H);

    /* encryption.json taken away, so that the backup passes for one that isn't encrypted, in a session that never saw it */
    sh("cd '%s' && rm -rf LordOS-Recovered-* Out && rm '%s/" BKC_FILE "'", H, M);
    BOX[0] = 0;
    backup_lock();
    pthread_mutex_lock(&mu); dest_enc = 0; pthread_mutex_unlock(&mu);
    CHECK(restore("clear.txt", 1, NULL) == 0 && strstr(rest(), "backup.encUnreadable"), "refused: %.300s", rest());
    look_home();
    CHECK(!in_home, "without encryption.json: %s", where);

    bgsave_flush(NULL);
    sh("rm -rf '%s'", T);
    printf("backup-forged: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
