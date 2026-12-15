/* droidshare_test.c — files from LordOS to Android apps (src/droid/droidshare.c): the drop gate, the package, drop-id
 * and MIME checks, the name cleaner (fuzzed), the limits, the S6 answer's parser, the copy into a scratch home (links,
 * folders, protected places, outside the home, a file that changes), the manifest, the clean-up (links never followed,
 * read drops, all), and the verb run as a fixed argv with its exit codes. Built with -DDROIDSHARE_TEST. */
#include "droid/droidshare.h"
#include "fsops.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static char H[256], OUT[256], DROPS[512];

static void put(const char *path, const char *text) {
    FILE *f = fopen(path, "w");
    if (f) { fputs(text, f); fclose(f); }
}
static int exists(const char *p) { struct stat st; return lstat(p, &st) == 0; }
/* the whole file is exactly want */
static int file_has(const char *p, const char *want) {
    char b[256];
    int fd = open(p, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    ssize_t n = read(fd, b, sizeof b - 1);
    close(fd);
    return n >= 0 && (size_t)n == strlen(want) && !memcmp(b, want, (size_t)n);
}
static char *slurp(const char *p) {
    static char buf[8192];
    FILE *f = fopen(p, "r");
    if (!f) return NULL;
    size_t n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = 0;
    return buf;
}
static int count_dir(const char *p) {
    DIR *d = opendir(p);
    if (!d) return -1;
    int n = 0;
    struct dirent *e;
    while ((e = readdir(d))) if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) n++;
    closedir(d);
    return n;
}
/* the only drop folder there is, its id in id */
static int only_drop(char *id) {
    DIR *d = opendir(DROPS);
    if (!d) return 0;
    int n = 0;
    struct dirent *e;
    while ((e = readdir(d))) if (dsh_id_ok(e->d_name)) { n++; memcpy(id, e->d_name, DSH_ID_LEN); id[DSH_ID_LEN] = 0; }
    closedir(d);
    return n == 1;
}
static void rm_rf(const char *p) {
    char cmd[600];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", p);
    if (system(cmd)) {}
}
/* paths as droidshare wants them: NUL-separated */
static size_t join(char *out, const char *const *p, int n) {
    size_t o = 0;
    for (int i = 0; i < n; i++) { size_t l = strlen(p[i]) + 1; memcpy(out + o, p[i], l); o += l; }
    return o;
}

static int utf8_valid(const char *s) {
    const unsigned char *u = (const unsigned char *)s;
    while (*u) {
        int l = *u < 0x80 ? 1 : (*u >> 5) == 6 ? 2 : (*u >> 4) == 14 ? 3 : (*u >> 3) == 30 ? 4 : 0;
        if (!l) return 0;
        for (int k = 1; k < l; k++) if ((u[k] >> 6) != 2) return 0;
        u += l;
    }
    return 1;
}

static void test_checks(void) {
    CHECK(dsh_pkg_ok("org.fdroid.fdroid"));
    CHECK(dsh_pkg_ok("com.whatsapp"));
    CHECK(dsh_pkg_ok("a.b_c.D9"));
    CHECK(!dsh_pkg_ok("whatsapp"));
    CHECK(!dsh_pkg_ok("com..x"));
    CHECK(!dsh_pkg_ok(".com.x"));
    CHECK(!dsh_pkg_ok("com.x."));
    CHECK(!dsh_pkg_ok("com.9x"));
    CHECK(!dsh_pkg_ok("com.x;rm"));
    CHECK(!dsh_pkg_ok("com.x y"));
    CHECK(!dsh_pkg_ok("com/x.y"));
    CHECK(!dsh_pkg_ok("../../x.y"));
    CHECK(!dsh_pkg_ok(""));
    CHECK(!dsh_pkg_ok(NULL));
    char longp[300];
    memset(longp, 'a', sizeof longp);
    longp[1] = '.';
    longp[201] = 0;
    CHECK(!dsh_pkg_ok(longp));
    longp[200] = 0;
    CHECK(dsh_pkg_ok(longp));

    char id[DSH_ID_LEN + 1], id2[DSH_ID_LEN + 1];
    CHECK(!dsh_id_new(id) && dsh_id_ok(id));
    CHECK(!dsh_id_new(id2) && strcmp(id, id2));
    CHECK(!dsh_id_ok("0123456789abcdef0123456789ABCDEF"));
    CHECK(!dsh_id_ok("0123456789abcdef0123456789abcde"));
    CHECK(!dsh_id_ok("0123456789abcdef0123456789abcdef0"));
    CHECK(!dsh_id_ok("../3456789abcdef0123456789abcdef"));
    CHECK(dsh_id_ok("0123456789abcdef0123456789abcdef"));
    CHECK(!dsh_id_ok(NULL));

    CHECK(dsh_mime_ok("image/png"));
    CHECK(dsh_mime_ok("application/vnd.openxmlformats-officedocument.wordprocessingml.document"));
    CHECK(dsh_mime_ok("image/svg+xml"));
    CHECK(!dsh_mime_ok("image/*"));
    CHECK(!dsh_mime_ok("image"));
    CHECK(!dsh_mime_ok("/png"));
    CHECK(!dsh_mime_ok("image/"));
    CHECK(!dsh_mime_ok("Image/png"));
    CHECK(!dsh_mime_ok("image/png\nx"));
    CHECK(!dsh_mime_ok("image/png;x=1"));
    CHECK(!dsh_mime_ok("a/b/c"));

    CHECK(dsh_engine_android("lordos.android"));
    CHECK(!dsh_engine_android("org.flatpak"));
    CHECK(!dsh_engine_android("lordos.android "));
    CHECK(!dsh_engine_android(NULL));

    char pkg[DSH_PKG_MAX + 1];
    CHECK(!dsh_app_pkg("waydroid.org.fdroid.fdroid", pkg, sizeof pkg) && !strcmp(pkg, "org.fdroid.fdroid"));
    CHECK(dsh_app_pkg("Waydroid", pkg, sizeof pkg));          /* the whole Android UI: no app to share with */
    CHECK(dsh_app_pkg("waydroid.", pkg, sizeof pkg));
    CHECK(dsh_app_pkg("waydroid.x", pkg, sizeof pkg));
    CHECK(dsh_app_pkg("org.fdroid.fdroid", pkg, sizeof pkg));
    CHECK(dsh_app_pkg("waydroid.com.x;y", pkg, sizeof pkg));
    CHECK(dsh_app_pkg(NULL, pkg, sizeof pkg));

    CHECK(!strcmp(dsh_why_word(DSH_E_OFF), "off"));
    CHECK(!strcmp(dsh_why_word(DSH_E_CANT), "cant"));
    CHECK(!strcmp(dsh_why_word(99), "failed"));
    CHECK(!strcmp(dsh_why_word(-1), "failed"));
}

static void test_gate(void) {
    CHECK(dsh_drop_gate(1, 0, 0, 1) == DSH_OK);
    CHECK(dsh_drop_gate(0, 0, 0, 1) == DSH_E_AGENT);            /* the remote desktop, Hands, a test hook */
    CHECK(dsh_drop_gate(1, 1, 0, 1) == DSH_E_AGENT);            /* an agent's input set it off */
    CHECK(dsh_drop_gate(0, 1, 1, 0) == DSH_E_AGENT);
    CHECK(dsh_drop_gate(1, 0, 1, 1) == DSH_E_SOURCE);           /* an isolated or Flatpak app's drag */
    CHECK(dsh_drop_gate(1, 0, 0, 0) == DSH_E_NONE);
    CHECK(dsh_drop_gate(1, 0, 0, DSH_MAX_FILES) == DSH_OK);
    CHECK(dsh_drop_gate(1, 0, 0, DSH_MAX_FILES + 1) == DSH_E_COUNT);
}

static void test_limits(void) {
    uint64_t s[DSH_MAX_FILES + 1];
    for (int i = 0; i <= DSH_MAX_FILES; i++) s[i] = 1;
    CHECK(dsh_limits(s, 1, 100) == DSH_OK);
    CHECK(dsh_limits(s, 0, 100) == DSH_E_NONE);
    CHECK(dsh_limits(s, DSH_MAX_FILES + 1, 1000) == DSH_E_COUNT);
    s[0] = DSH_MAX_FILE;
    CHECK(dsh_limits(s, 1, UINT64_MAX) == DSH_OK);
    s[0] = DSH_MAX_FILE + 1;
    CHECK(dsh_limits(s, 1, UINT64_MAX) == DSH_E_SIZE);
    s[0] = DSH_MAX_FILE; s[1] = DSH_MAX_FILE; s[2] = 1;
    CHECK(dsh_limits(s, 2, UINT64_MAX) == DSH_OK);
    CHECK(dsh_limits(s, 3, UINT64_MAX) == DSH_E_SIZE);           /* over 4 GB a drop */
    s[0] = 1000;
    CHECK(dsh_limits(s, 1, 1999) == DSH_E_SPACE);                /* twice the drop must be free */
    CHECK(dsh_limits(s, 1, 2000) == DSH_OK);
}

static void test_names(void) {
    char o[DSH_NAME_MAX + 1];
    dsh_clean_name("photo.jpg", o, sizeof o);
    CHECK(!strcmp(o, "photo.jpg"));
    dsh_clean_name("Año nuevo 日本 😀.png", o, sizeof o);
    CHECK(!strcmp(o, "Año nuevo 日本 😀.png"));                 /* Unicode kept */
    dsh_clean_name("../../etc/passwd", o, sizeof o);
    CHECK(!strchr(o, '/') && o[0] != '.');
    dsh_clean_name(".hidden", o, sizeof o);
    CHECK(!strcmp(o, "hidden"));
    dsh_clean_name("...", o, sizeof o);
    CHECK(!strcmp(o, "file"));
    dsh_clean_name("", o, sizeof o);
    CHECK(!strcmp(o, "file"));
    dsh_clean_name("a\nb\tc\x7f" "d", o, sizeof o);
    CHECK(!strcmp(o, "abcd"));
    dsh_clean_name("x\xc2\x85y", o, sizeof o);                   /* C1 NEL */
    CHECK(!strcmp(o, "xy"));
    dsh_clean_name("evil\xe2\x80\xaegpj.exe", o, sizeof o);      /* right-to-left override */
    CHECK(!strcmp(o, "evilgpj.exe"));
    dsh_clean_name("bad\xff\xfe.txt", o, sizeof o);
    CHECK(!strcmp(o, "bad.txt"));
    dsh_clean_name("\xc0\xaf.txt", o, sizeof o);                 /* overlong '/' */
    CHECK(!strcmp(o, "txt"));
    dsh_clean_name("a\\b", o, sizeof o);
    CHECK(!strcmp(o, "ab"));
    char big[1000];
    memset(big, 'x', 600);
    memcpy(big + 600, ".jpeg", 6);
    size_t l = dsh_clean_name(big, o, sizeof o);
    CHECK(l <= DSH_NAME_MAX && l == strlen(o) && !strcmp(o + l - 5, ".jpeg"));
    /* a long name of 3-byte characters: cut on a character boundary */
    big[0] = 0;
    for (int i = 0; i < 100; i++) strcat(big, "日");
    l = dsh_clean_name(big, o, sizeof o);
    CHECK(l <= DSH_NAME_MAX && l % 3 == 0 && utf8_valid(o));

    char nb[DSH_NAME_MAX + 1];
    dsh_numbered("photo.jpg", 2, nb, sizeof nb);
    CHECK(!strcmp(nb, "photo (2).jpg"));
    dsh_numbered("README", 3, nb, sizeof nb);
    CHECK(!strcmp(nb, "README (3)"));
    memset(big, 'y', 200);
    memcpy(big + 196, ".png", 5);
    l = dsh_numbered(big, 12, nb, sizeof nb);
    CHECK(l <= DSH_NAME_MAX && strstr(nb, " (12).png"));

    /* fuzz: whatever comes in, what comes out is a valid, short, visible, single name */
    srand(7);
    for (int it = 0; it < 200000; it++) {
        unsigned char in[700];
        int n = rand() % 699;
        for (int i = 0; i < n; i++) {
            int r = rand() % 10;
            in[i] = r < 3 ? (unsigned char)(rand() % 0x20) : r < 5 ? (unsigned char)(0x80 + rand() % 0x80) : r == 5 ? '/' : r == 6 ? '.' : (unsigned char)(0x20 + rand() % 0x60);
        }
        in[n] = 0;
        char out[DSH_NAME_MAX + 1];
        size_t ol = dsh_clean_name((const char *)in, out, sizeof out);
        int ok = ol >= 1 && ol <= DSH_NAME_MAX && ol == strlen(out) && utf8_valid(out) && !strchr(out, '/') && !strchr(out, '\\') &&
                 out[0] != '.' && out[0] != ' ' && strcmp(out, ".") && strcmp(out, "..");
        for (size_t i = 0; ok && i < ol; i++) if ((unsigned char)out[i] < 0x20 || out[i] == 0x7f) ok = 0;
        if (!ok) { fails++; fprintf(stderr, "FAIL fuzz %d: %s\n", it, out); break; }
        char nb2[DSH_NAME_MAX + 1];
        size_t nl = dsh_numbered(out, 2 + rand() % 998, nb2, sizeof nb2);
        if (!(nl >= 1 && nl <= DSH_NAME_MAX && utf8_valid(nb2) && !strchr(nb2, '/'))) { fails++; fprintf(stderr, "FAIL fuzz numbered %d\n", it); break; }
    }
    checks++;
}

static void test_sniff(void) {
    CHECK(!strcmp(dsh_sniff((const unsigned char *)"\x89PNG\r\n\x1a\nxxxx", 12, "a.jpg"), "image/png"));   /* content first */
    CHECK(!strcmp(dsh_sniff((const unsigned char *)"\xff\xd8\xff\xe0", 4, "x"), "image/jpeg"));
    CHECK(!strcmp(dsh_sniff((const unsigned char *)"%PDF-1.7", 8, "doc.bin"), "application/pdf"));
    CHECK(!strcmp(dsh_sniff((const unsigned char *)"PK\x03\x04", 4, "a.docx"), "application/vnd.openxmlformats-officedocument.wordprocessingml.document"));
    CHECK(!strcmp(dsh_sniff((const unsigned char *)"PK\x03\x04", 4, "a.png"), "application/zip"));
    CHECK(!strcmp(dsh_sniff((const unsigned char *)"\0\0\0\x18" "ftypmp42", 12, "v"), "video/mp4"));
    CHECK(!strcmp(dsh_sniff((const unsigned char *)"\0\0\0\x18" "ftypheic", 12, "v"), "image/heic"));
    CHECK(!strcmp(dsh_sniff((const unsigned char *)"hello\n", 6, "notes.txt"), "text/plain"));
    CHECK(!strcmp(dsh_sniff((const unsigned char *)"a,b\n1,2\n", 8, "t.csv"), "text/csv"));
    CHECK(!strcmp(dsh_sniff((const unsigned char *)"hello", 5, "x.png"), "text/plain"));          /* text never named image */
    CHECK(!strcmp(dsh_sniff((const unsigned char *)"\x01\x02\x03", 3, "x"), "application/octet-stream"));
    CHECK(!strcmp(dsh_sniff((const unsigned char *)"", 0, "x"), "application/octet-stream"));
    CHECK(!strcmp(dsh_sniff((const unsigned char *)"ID3\x04", 4, "s"), "audio/mpeg"));
    CHECK(!strcmp(dsh_sniff((const unsigned char *)"OggS", 4, "s.ogg"), "audio/ogg"));
    /* every answer passes the manifest's grammar */
    const char *names[] = { "a.png", "a.docx", "a.apk", "a.vcf", "a.svg", "x", "a.heic", "a.mkv", "a.webm" };
    const char *heads[] = { "PK\x03\x04", "hello", "\x1a\x45\xdf\xa3", "\x01\x02" };
    for (size_t i = 0; i < sizeof names / sizeof *names; i++)
        for (size_t k = 0; k < sizeof heads / sizeof *heads; k++) CHECK(dsh_mime_ok(dsh_sniff((const unsigned char *)heads[k], strlen(heads[k]), names[i])));
}

static int inst_all(const char *p, void *ud) { (void)ud; return strcmp(p, "com.not.installed") != 0; }
static void test_targets(void) {
    char out[4096];
    const char *t = "lordos-share-targets 1\norg.telegram.messenger\ncom.whatsapp\ncom.whatsapp\nbad pkg\n../x\ncom.not.installed\norg.k9mail";
    int n = dsh_parse_targets(t, strlen(t), inst_all, NULL, out, sizeof out);
    CHECK(n == 3);
    CHECK(!strcmp(out, "org.telegram.messenger"));
    CHECK(!strcmp(out + strlen(out) + 1, "com.whatsapp"));
    CHECK(dsh_parse_targets("nope\n", 5, inst_all, NULL, out, sizeof out) == -1);
    CHECK(dsh_parse_targets("lordos-share-targets 1\n", 23, inst_all, NULL, out, sizeof out) == 0);
    CHECK(dsh_parse_targets(NULL, 0, inst_all, NULL, out, sizeof out) == -1);
    /* at most DSH_TARGETS_MAX */
    static char big[DSH_TARGETS_MAX * 2 * 16 + 64];
    size_t o = (size_t)sprintf(big, "lordos-share-targets 1\n");
    for (int i = 0; i < DSH_TARGETS_MAX * 2; i++) o += (size_t)sprintf(big + o, "a.b%d\n", i);
    static char list[DSH_TARGETS_MAX * 2 * 16];
    CHECK(dsh_parse_targets(big, o, NULL, NULL, list, sizeof list) == DSH_TARGETS_MAX);
}

static void test_copy(void) {
    char a[512], b[512], c[512], dir[512], lnk[512], prot[512], outside[512], id[DSH_ID_LEN + 1], p[1024];
    char paths[4096];
    snprintf(a, sizeof a, "%s/Pictures/photo.jpg", H);
    snprintf(b, sizeof b, "%s/Pictures/.secret notes.txt", H);
    snprintf(c, sizeof c, "%s/Documents/photo.jpg", H);
    snprintf(dir, sizeof dir, "%s/Documents", H);
    snprintf(lnk, sizeof lnk, "%s/Pictures/link.jpg", H);
    snprintf(prot, sizeof prot, "%s/.config/lordos/settings.json", H);
    snprintf(outside, sizeof outside, "%s/outside.txt", OUT);
    put(a, "\xff\xd8\xff\xe0 a jpeg");
    put(b, "secret text\n");
    put(c, "\xff\xd8\xff\xe0 another jpeg");
    put(prot, "{}");
    put(outside, "outside the home");
    if (symlink(a, lnk)) {}

    /* three files, two with the same name: numbered, and the manifest last */
    const char *three[] = { a, b, c };
    char mimes[512];
    char nid[DSH_ID_LEN + 1];
    dsh_id_new(nid);
    join(paths, three, 3);
    CHECK(dsh_copy_drop(nid, paths, 3, mimes, sizeof mimes) == DSH_OK);
    CHECK(only_drop(id) && !strcmp(id, nid));
    snprintf(p, sizeof p, "%s/%s/photo.jpg", DROPS, id);
    CHECK(exists(p));
    snprintf(p, sizeof p, "%s/%s/photo (2).jpg", DROPS, id);
    CHECK(exists(p));
    snprintf(p, sizeof p, "%s/%s/secret notes.txt", DROPS, id);       /* no hidden copy */
    CHECK(exists(p) && !strcmp(slurp(p), "secret text\n"));
    snprintf(p, sizeof p, "%s/%s/" DSH_MANIFEST, DROPS, id);
    char *m = slurp(p);
    CHECK(m && !strcmp(m, "lordos-share 1\nimage/jpeg\tphoto.jpg\ntext/plain\tsecret notes.txt\nimage/jpeg\tphoto (2).jpg\n"));
    snprintf(p, sizeof p, "%s/%s", DROPS, id);
    CHECK(count_dir(p) == 4);
    CHECK(!strcmp(mimes, "image/jpeg"));
    struct stat st;
    CHECK(!stat(p, &st) && (st.st_mode & 0777) == 0700);
    rm_rf(p);

    /* refused, and nothing left behind */
    const char *one[1];
    int why;
    dsh_id_new(nid);
    one[0] = dir; join(paths, one, 1);
    CHECK(dsh_copy_drop(nid, paths, 1, NULL, 0) == DSH_E_FOLDER);       /* drop files, not folders */
    one[0] = prot; join(paths, one, 1);
    CHECK(dsh_copy_drop(nid, paths, 1, NULL, 0) == DSH_E_PLACE);        /* fsops_protected */
    one[0] = outside; join(paths, one, 1);
    CHECK(dsh_copy_drop(nid, paths, 1, NULL, 0) == DSH_E_PLACE);        /* outside the home and mounts */
    one[0] = "relative.txt"; join(paths, one, 1);
    CHECK(dsh_copy_drop(nid, paths, 1, NULL, 0) == DSH_E_PLACE);
    one[0] = "/etc/passwd"; join(paths, one, 1);
    CHECK(dsh_copy_drop(nid, paths, 1, NULL, 0) == DSH_E_PLACE);
    snprintf(p, sizeof p, "%s/missing.jpg", H);
    one[0] = p; join(paths, one, 1);
    CHECK(dsh_copy_drop(nid, paths, 1, NULL, 0) == DSH_E_PLACE);
    /* a link is followed to its target (canonical), which must itself be in the home */
    one[0] = lnk; join(paths, one, 1);
    CHECK(dsh_copy_drop(nid, paths, 1, NULL, 0) == DSH_OK);
    char lout[512];
    snprintf(lout, sizeof lout, "%s/Pictures/out.txt", H);
    if (symlink(outside, lout)) {}
    one[0] = lout; join(paths, one, 1);
    char nid2[DSH_ID_LEN + 1];
    dsh_id_new(nid2);
    CHECK(dsh_copy_drop(nid2, paths, 1, NULL, 0) == DSH_E_PLACE);       /* a link out of the home */
    /* a drop already in ~/Android/From LordOS is never a source (protected) */
    snprintf(p, sizeof p, "%s/%s/link.jpg", DROPS, nid);
    one[0] = p; join(paths, one, 1);
    CHECK(dsh_copy_drop(nid2, paths, 1, NULL, 0) == DSH_E_PLACE);
    snprintf(p, sizeof p, "%s/%s", DROPS, nid);
    rm_rf(p);
    /* one bad file refuses the whole drop: no folder stays */
    const char *mixed[] = { a, dir };
    join(paths, mixed, 2);
    CHECK(dsh_copy_drop(nid, paths, 2, NULL, 0) == DSH_E_FOLDER);
    CHECK(count_dir(DROPS) == 0);
    /* too many */
    const char *many[DSH_MAX_FILES + 1];
    for (int i = 0; i <= DSH_MAX_FILES; i++) many[i] = a;
    join(paths, many, DSH_MAX_FILES + 1);
    CHECK(dsh_copy_drop(nid, paths, DSH_MAX_FILES + 1, NULL, 0) == DSH_E_COUNT);
    CHECK(dsh_copy_drop("../../etc", paths, 1, NULL, 0) == DSH_E_FAILED);   /* never a path for an id */

    /* "From LordOS" planted as a link (an Android app can write ~/Android): never followed */
    rm_rf(DROPS);
    char elsewhere[512];
    snprintf(elsewhere, sizeof elsewhere, "%s/elsewhere", OUT);
    mkdir(elsewhere, 0700);
    if (symlink(elsewhere, DROPS)) {}
    one[0] = a; join(paths, one, 1);
    CHECK(dsh_copy_drop(nid, paths, 1, NULL, 0) == DSH_E_FAILED);
    CHECK(count_dir(elsewhere) == 0);
    unlink(DROPS);

    /* the requests: an app that isn't installed, a bad package */
    one[0] = a; join(paths, one, 1);
    CHECK(droidshare_start("com.example.notthere", paths, 1, &why) < 0 && why == DSH_E_APP);
    CHECK(droidshare_start("bad", paths, 1, &why) < 0 && why == DSH_E_APP);
    CHECK(droidshare_start(NULL, paths, 1, &why) < 0 && why == DSH_E_APP);
}

static void test_sweep(void) {
    char a[512], p[1024], outside[512], id[DSH_ID_LEN + 1];
    char paths[1024];
    snprintf(a, sizeof a, "%s/Pictures/photo.jpg", H);
    snprintf(outside, sizeof outside, "%s/keep.txt", OUT);
    put(outside, "keep me");
    const char *one[] = { a };
    join(paths, one, 1);
    CHECK(dsh_copy_drop("00000000000000000000000000000001", paths, 1, NULL, 0) == DSH_OK);
    CHECK(only_drop(id));
    /* an Android app plants a link to a file outside, and a folder, inside the drop */
    snprintf(p, sizeof p, "%s/%s/planted", DROPS, id);
    if (symlink(outside, p)) {}
    snprintf(p, sizeof p, "%s/%s/sub", DROPS, id);
    mkdir(p, 0700);
    snprintf(p, sizeof p, "%s/%s/sub/deeper", DROPS, id);
    if (symlink(OUT, p)) {}
    /* a drop this session didn't make: left until a full clean-up */
    CHECK(droidshare_sweep(0) == 0);
    CHECK(count_dir(DROPS) == 1);
    CHECK(droidshare_sweep(1) == 1);
    CHECK(count_dir(DROPS) == 0);
    CHECK(exists(outside) && !strcmp(slurp(outside), "keep me"));   /* the link went, never what it named */
    CHECK(count_dir(OUT) >= 1);
    /* something planted under a drop's name that isn't a folder */
    snprintf(p, sizeof p, "%s/0123456789abcdef0123456789abcdef", DROPS);
    if (symlink(OUT, p)) {}
    CHECK(droidshare_sweep(1) == 1);
    CHECK(!exists(p) && exists(OUT));
    /* not an id: gone at a full clean-up, never followed */
    snprintf(p, sizeof p, "%s/notadrop", DROPS);
    if (symlink(outside, p)) {}
    droidshare_sweep(1);
    CHECK(!exists(p) && exists(outside));
}

/* a stand-in for lord-droid-wm: answers by the package it is given */
/* (QA Round 9 SH-1) lord-droid's shared= word, as lord-server's reader gives it */
static const char *fake_shared = "";
static void fake_shared_reader(char *out, size_t n) { snprintf(out, n, "%s", fake_shared); }

static void test_verb(void) {
    char prog[512];
    snprintf(prog, sizeof prog, "%s/lord-droid-wm", OUT);
    put(prog, "#!/bin/sh\n"
              "[ -n \"$LORD_DROID_PROG\" ] && exit 9\n"           /* lord-server's environment never reaches it */
              "case \"$1\" in\n"
              "share) case \"$2\" in com.ok.app) exit 0;; com.off.app) exit 3;; com.cant.app) exit 4;; com.slow.app) sleep 60;; esac; exit 1;;\n"
              "share-targets) echo 'lordos-share-targets 1'; echo com.ok.app; echo \"$#\"; exit 0;;\n"
              "stop) echo \"$2 $#\" >> \"$HOME/stopped.log\"; exit 0;;\n"
              "esac\nexit 1\n");
    chmod(prog, 0755);
    setenv("LORD_DROID_PROG", "/bin/false", 1);
    const char *ok[] = { prog, "share", "com.ok.app", "0123456789abcdef0123456789abcdef", NULL };
    CHECK(dsh_run(ok, NULL, 0, NULL) == 0);
    const char *off[] = { prog, "share", "com.off.app", "x", NULL };
    CHECK(dsh_verb_why(dsh_run(off, NULL, 0, NULL)) == DSH_E_OFF);
    const char *cant[] = { prog, "share", "com.cant.app", "x", NULL };
    CHECK(dsh_verb_why(dsh_run(cant, NULL, 0, NULL)) == DSH_E_CANT);
    const char *odd[] = { prog, "share", "x; rm -rf ~", "x", NULL };   /* an argument, never a shell's */
    CHECK(dsh_verb_why(dsh_run(odd, NULL, 0, NULL)) == DSH_E_FAILED);
    char out[256];
    size_t ol = 0;
    const char *tg[] = { prog, "share-targets", "image/png", "text/plain", NULL };
    CHECK(dsh_run(tg, out, sizeof out, &ol) == 0);
    out[ol] = 0;
    CHECK(!strcmp(out, "lordos-share-targets 1\ncom.ok.app\n3\n"));
    /* a program others may change is never run */
    chmod(prog, 0777);
    CHECK(dsh_run(ok, NULL, 0, NULL) == -1);
    chmod(prog, 0755);
    const char *none[] = { "/nonexistent/lord-droid-wm", "share", NULL };
    CHECK(dsh_run(none, NULL, 0, NULL) == -1);
    unsetenv("LORD_DROID_PROG");
    CHECK(dsh_verb_why(0) == DSH_OK && dsh_verb_why(3) == DSH_E_OFF && dsh_verb_why(4) == DSH_E_CANT && dsh_verb_why(-2) == DSH_E_FAILED);

    /* the whole request, with an installed app: copied, the verb run, the drop kept for the clean-up */
    droidshare_init(H, prog);
    char desk[512], a[512], paths[1024], id[DSH_ID_LEN + 1];
    snprintf(desk, sizeof desk, "%s/.local/share/applications/waydroid.com.ok.app.desktop", H);
    put(desk, "[Desktop Entry]\n");
    snprintf(desk, sizeof desk, "%s/.local/share/applications/waydroid.com.off.app.desktop", H);
    put(desk, "[Desktop Entry]\n");
    snprintf(a, sizeof a, "%s/Pictures/photo.jpg", H);
    const char *one[] = { a };
    join(paths, one, 1);
    int why = -1;
    CHECK(droidshare_start("com.ok.app", paths, 1, &why) > 0 && why == DSH_OK);
    CHECK(only_drop(id));
    CHECK(droidshare_sweep(0) == 0);                 /* not read yet, not old: kept */
    char p[1024];
    snprintf(p, sizeof p, "%s/%s/photo.jpg", DROPS, id);
    unlink(p);                                       /* LordOSShare removed the copy once read */
    CHECK(droidshare_sweep(0) == 1);
    CHECK(count_dir(DROPS) == 0);
    /* the receiving app closed its last window: its handed drops go, another app's stay */
    CHECK(droidshare_start("com.ok.app", paths, 1, &why) > 0 && why == DSH_OK);
    CHECK(count_dir(DROPS) == 1);
    CHECK(droidshare_app_closed("com.other.app") == 0 && count_dir(DROPS) == 1);
    CHECK(droidshare_app_closed("bad") == 0 && droidshare_app_closed(NULL) == 0);
    CHECK(droidshare_app_closed("com.ok.app") == 1 && count_dir(DROPS) == 0);
    CHECK(DSH_TTL_S == 3600);                        /* handed drops go an hour later, read or not */
    /* Android off: the drop goes at once */
    CHECK(droidshare_start("com.off.app", paths, 1, &why) > 0);
    CHECK(count_dir(DROPS) == 0);
    CHECK(droidshare_targets(paths, 1, &why) > 0);
    /* (QA Round 9 SH-1) Android runs without ~/Android (its first start): refused before anything is copied or asked */
    CHECK(dsh_shared_why("") == DSH_OK && dsh_shared_why(NULL) == DSH_OK && dsh_shared_why("on") == DSH_OK && dsh_shared_why("on readonly") == DSH_OK);
    CHECK(dsh_shared_why("off firstboot") == DSH_E_FIRSTBOOT && dsh_shared_why("off lost") == DSH_E_UNSHARED &&
          dsh_shared_why("off mapfail") == DSH_E_UNSHARED && dsh_shared_why("off limit") == DSH_E_UNSHARED && dsh_shared_why("on lost") == DSH_E_UNSHARED);
    CHECK(!strcmp(dsh_why_word(DSH_E_FIRSTBOOT), "firstboot") && !strcmp(dsh_why_word(DSH_E_UNSHARED), "unshared") && !strcmp(dsh_why_word(DSH_E_COUNT_ALL), "failed"));
    fake_shared = "off firstboot";
    droidshare_set_shared_reader(fake_shared_reader);
    why = -1;
    CHECK(droidshare_start("com.ok.app", paths, 1, &why) < 0 && why == DSH_E_FIRSTBOOT && count_dir(DROPS) == 0);
    why = -1;
    CHECK(droidshare_targets(paths, 1, &why) < 0 && why == DSH_E_FIRSTBOOT);
    fake_shared = "off lost";
    CHECK(droidshare_start("com.ok.app", paths, 1, &why) < 0 && why == DSH_E_UNSHARED && count_dir(DROPS) == 0);
    CHECK(droidshare_start("com.notthere.app", paths, 1, &why) < 0 && why == DSH_E_APP);   /* the package is checked first */
    fake_shared = "on";
    CHECK(droidshare_start("com.ok.app", paths, 1, &why) > 0 && why == DSH_OK && count_dir(DROPS) == 1);
    CHECK(droidshare_app_closed("com.ok.app") == 1 && count_dir(DROPS) == 0);
    droidshare_set_shared_reader(NULL);

    /* decision B's other verbs (info, apply-settings, sync, resize): the grammar here, the same as the root side's */
    CHECK(dsh_locale_ok("es-AR") && dsh_locale_ok("zh-Hans-CN") && dsh_locale_ok("es-419") && dsh_locale_ok("fil") && dsh_locale_ok("pt"));
    CHECK(!dsh_locale_ok("es_AR") && !dsh_locale_ok("es-ar") && !dsh_locale_ok("english") && !dsh_locale_ok("") && !dsh_locale_ok("e"));
    CHECK(dsh_tz_ok("America/Argentina/Buenos_Aires") && dsh_tz_ok("UTC") && dsh_tz_ok("Etc/GMT+3"));
    CHECK(!dsh_tz_ok("../etc/passwd") && !dsh_tz_ok("America/../x") && !dsh_tz_ok("/UTC") && !dsh_tz_ok("a/b/c/d") && !dsh_tz_ok("A B"));
    CHECK(dsh_setting_ok("dark=1") && dsh_setting_ok("accent=0a84ff") && !dsh_setting_ok("accent=0A84FF") && !dsh_setting_ok("dark=yes"));
    CHECK(dsh_dim_ok("800") && dsh_dim_ok("64") && dsh_dim_ok("16384") && !dsh_dim_ok("63") && !dsh_dim_ok("0800") && !dsh_dim_ok("-1"));
    CHECK(dsh_verb_ok("sync") && !dsh_verb_ok("sync now") && !dsh_verb_ok("") && !dsh_verb_ok("launch com.ok.app"));
    CHECK(dsh_verb_ok("info com.ok.app") && !dsh_verb_ok("info com.not.there") && !dsh_verb_ok("info com.ok.app x"));
    CHECK(dsh_verb_ok("resize com.ok.app 800 600") && !dsh_verb_ok("resize com.ok.app 10 600") && !dsh_verb_ok("resize com.not.there 800 600"));
    CHECK(dsh_verb_ok("apply-settings locale=es-AR tz=America/Argentina/Buenos_Aires dark=1 accent=0a84ff"));
    CHECK(!dsh_verb_ok("apply-settings") && !dsh_verb_ok("apply-settings dark=1 dark=0") && !dsh_verb_ok("apply-settings  dark=1"));
    CHECK(!dsh_verb_ok("apply-settings dark=1 ") && !dsh_verb_ok("apply-settings locale=es-AR;reboot") && !dsh_verb_ok("info com.ok.app\n"));
    CHECK(droidshare_verb("info com.ok.app", &why) > 0 && why == DSH_OK);
    CHECK(droidshare_verb("info com.not.there", &why) == -1 && why == DSH_E_APP);

    /* ---- stop <pkg> when its last window is closed (approved 2026-12-14) ---- */
    CHECK(dsh_stop_pkg_ok("org.videolan.vlc") && dsh_stop_pkg_ok("com.android.settings") && dsh_stop_pkg_ok("org.lordosx.a"));
    CHECK(!dsh_stop_pkg_ok("android") && !dsh_stop_pkg_ok("org.lordos.share") && !dsh_stop_pkg_ok("com.android.systemui"));
    CHECK(!dsh_stop_pkg_ok("com.android.launcher3") && !dsh_stop_pkg_ok("com.android.phone") && !dsh_stop_pkg_ok("com.android.shell"));
    CHECK(!dsh_stop_pkg_ok("") && !dsh_stop_pkg_ok(NULL));
    snprintf(desk, sizeof desk, "%s/.local/share/applications/waydroid.org.lordos.share.desktop", H);
    put(desk, "[Desktop Entry]\n");
    CHECK(dsh_verb_ok("stop com.ok.app") && !dsh_verb_ok("stop com.not.there") && !dsh_verb_ok("stop org.lordos.share"));
    CHECK(!dsh_verb_ok("stop") && !dsh_verb_ok("stop com.ok.app x") && !dsh_verb_ok("stop com.ok;app") && !dsh_verb_ok("stop  com.ok.app"));
    CHECK(!dsh_verb_ok("stop com.ok.app ") && !dsh_verb_ok("stop ../x") && !dsh_verb_ok("stop com.ok.app\n") && !dsh_verb_ok("STOP com.ok.app"));
    {   /* fuzz: whatever dsh_verb_ok takes for stop is "stop" and one installed, allowed package */
        srand(11);
        static const char alpha[] = "abcdefghijklmnopqrstuvwxyzABC.0123456789_ ;/\t\n";
        char line[128];
        int took = 0;
        for (int it = 0; it < 200000; it++) {
            int n = snprintf(line, sizeof line, "stop ");
            int extra = rand() % 24;
            for (int i = 0; i < extra && n < (int)sizeof line - 1; i++) line[n++] = alpha[rand() % (int)(sizeof alpha - 1)];
            line[n] = 0;
            if (!dsh_verb_ok(line)) continue;
            took++;
            if (strcmp(line, "stop com.ok.app") && strcmp(line, "stop com.off.app")) { CHECK(!"stop fuzz took a line"); break; }
        }
        (void)took;
    }
    /* the person's choice (opt-in android.stopOnClose; android.background wins) */
    const char *js0 = "{\"android\":{\"stopOnClose\":[\"com.ok.app\"]}}";
    CHECK(dsh_stop_chosen(js0, strlen(js0), "com.ok.app") == 1 && dsh_stop_chosen(js0, strlen(js0), "com.ok") == 0);
    CHECK(dsh_stop_chosen(js0, strlen(js0), "com.ok.appx") == 0);
    const char *js1 = "{\"android\":{\"stopOnClose\":[\"com.a.b\",\"com.ok.app\"],\"background\":[\"com.a.b\"],\"idleMinutes\":5},\"x\":1}";
    CHECK(dsh_stop_chosen(js1, strlen(js1), "com.ok.app") == 1 && dsh_stop_chosen(js1, strlen(js1), "com.a.b") == 2);
    const char *jsb = "{\"android\":{\"background\":[\"com.ok.app\"]}}";            /* background only: never stopped */
    CHECK(dsh_stop_chosen(jsb, strlen(jsb), "com.ok.app") == 2 && dsh_stop_chosen(jsb, strlen(jsb), "com.c.d") == 0);
    const char *js2 = "{\"android\":{\"idleMinutes\":5}}", *js3 = "{\"theme\":\"default\"}", *js4 = "{\"android\":{\"stopOnClose\":null}}";
    CHECK(dsh_stop_chosen(js2, strlen(js2), "com.ok.app") == 0 && dsh_stop_chosen(js3, strlen(js3), "com.ok.app") == 0);
    CHECK(dsh_stop_chosen(js4, strlen(js4), "com.ok.app") == 0 && dsh_stop_chosen("", 0, "com.ok.app") == 0);
    const char *bad1 = "{\"android\":{\"stopOnClose\":\"com.ok.app\"}}", *bad2 = "{\"android\":[]}", *bad3 = "{\"android\":{\"stopOnClose\":[\"com.ok.app\"]";
    const char *bad4 = "{\"android\":{\"stopOnClose\":[\"com.ok.app\"],\"background\":{}}}";
    CHECK(dsh_stop_chosen(bad1, strlen(bad1), "com.ok.app") == -1 && dsh_stop_chosen(bad2, strlen(bad2), "com.ok.app") == -1);
    CHECK(dsh_stop_chosen(bad3, strlen(bad3), "com.ok.app") == -1 && dsh_stop_chosen("[]", 2, "com.ok.app") == -1);
    CHECK(dsh_stop_chosen(bad4, strlen(bad4), "com.ok.app") == -1);
    const char *js5 = "{\"android\":{\"stopOnClose\":[1,\"com.ok.app\"]}}";
    CHECK(dsh_stop_chosen(js5, strlen(js5), "com.ok.app") == 1);
    /* the whole stop: run only when chosen; no file, not chosen, background, unreadable, not JSON or a link → nothing */
    char sj[512], log[512], target[512];
    snprintf(sj, sizeof sj, "%s/.config/lordos/settings.json", H);
    snprintf(log, sizeof log, "%s/stopped.log", H);
    unlink(sj); unlink(log);
    CHECK(droidshare_app_stop("com.ok.app", &why) > 0 && why == DSH_OK && !exists(log));      /* the default: kept */
    CHECK(dsh_stop_chosen_home("com.ok.app") == 0);
    put(sj, "{\"android\":{\"stopOnClose\":[\"com.ok.app\"]}}");
    CHECK(droidshare_app_stop("com.ok.app", &why) > 0 && why == DSH_OK);
    CHECK(file_has(log, "com.ok.app 2\n"));                      /* one package, its own argument: `stop <pkg>` */
    unlink(log);
    {   /* every stop asked leaves its line in compositor.log (lord-server's stderr): package, reason, result */
        char cap[512];
        snprintf(cap, sizeof cap, "%s/stderr.txt", OUT);
        fflush(stderr);
        int keep = dup(2), fd = open(cap, O_WRONLY | O_CREAT | O_TRUNC, 0600);
        dup2(fd, 2); close(fd);
        droidshare_app_stop("com.ok.app", &why);
        put(sj, "{\"android\":{\"stopOnClose\":[\"com.ok.app\"],\"background\":[\"com.ok.app\"]}}");
        droidshare_app_stop("com.ok.app", &why);
        put(sj, "{\"android\":{\"stopOnClose\":[\"com.ok.app\"]}}");
        fflush(stderr); dup2(keep, 2); close(keep);
        const char *t = slurp(cap);
        CHECK(t && strstr(t, "lord-server: android: com.ok.app: its last window closed: stopped (lord-droid 0)\n"));
        CHECK(t && strstr(t, "lord-server: android: com.ok.app: its last window closed: not stopped (background)\n"));
        unlink(log);
    }
    CHECK(dsh_stop_chosen_home("com.ok.app") == 1 && dsh_stop_chosen_home("com.off.app") == 0);
    put(sj, "{\"android\":{\"stopOnClose\":[\"com.ok.app\"],\"background\":[\"com.ok.app\"]}}");
    CHECK(droidshare_app_stop("com.ok.app", &why) > 0 && !exists(log) && dsh_stop_chosen_home("com.ok.app") == 2);
    put(sj, "{\"android\":{\"stopOnClose\":[\"com.other.app\"]}}");
    CHECK(droidshare_app_stop("com.ok.app", &why) > 0 && !exists(log));
    put(sj, "{\"android\":{\"stopOnClose\":[\"com.ok.app\"");
    CHECK(droidshare_app_stop("com.ok.app", &why) > 0 && !exists(log) && dsh_stop_chosen_home("com.ok.app") == -1);
    unlink(sj);
    snprintf(target, sizeof target, "%s/elsewhere.json", OUT);
    put(target, "{\"android\":{\"stopOnClose\":[\"com.ok.app\"]}}");
    CHECK(symlink(target, sj) == 0);
    CHECK(dsh_stop_chosen_home("com.ok.app") == -1 && droidshare_app_stop("com.ok.app", &why) > 0 && !exists(log));
    unlink(sj);
    put(sj, "{\"android\":{\"stopOnClose\":[\"com.not.there\",\"org.lordos.share\"]}}");
    CHECK(droidshare_app_stop("com.not.there", &why) == -1 && why == DSH_E_APP && !exists(log));
    CHECK(droidshare_app_stop("org.lordos.share", &why) == -1 && why == DSH_E_APP && !exists(log));
    CHECK(droidshare_app_stop("x;y", &why) == -1 && !exists(log));
    unlink(sj); unlink(log);
    /* settings.json is the person's own: lord.fs can't write it (Settings → Android is person-only for agents) */
    CHECK(fsops_protected(sj));

    /* the bookkeeping: only the window LordOS was asked to close, the app's last, within DSH_CLOSE_ASK_MS; due later */
    CHECK(!dsh_stop_pkg_ok("com.google.android.gms") && !dsh_stop_pkg_ok("com.android.vending"));   /* microG: push */
    char pk[DSH_PKG_MAX + 1];
    double wait = 0;
    CHECK(dsh_stop_due(0, pk, sizeof pk, &wait) == 0 && wait == -1);
    CHECK(dsh_stop_last_gone("com.ok.app", 1000, 0) == 0);                    /* the app closed itself: no stop */
    CHECK(dsh_stop_last_gone("com.ok.app", 1500, 1000) == 1);
    CHECK(dsh_stop_due(1500 + DSH_STOP_DELAY_MS - 1, pk, sizeof pk, &wait) == 0 && wait == 1);
    CHECK(dsh_stop_due(1500 + DSH_STOP_DELAY_MS, pk, sizeof pk, &wait) == 1 && !strcmp(pk, "com.ok.app"));
    CHECK(dsh_stop_due(1500 + DSH_STOP_DELAY_MS, pk, sizeof pk, &wait) == 0 && wait == -1);   /* once */
    CHECK(dsh_stop_last_gone("com.ok.app", 1000 + DSH_CLOSE_ASK_MS + 1, 1000) == 0);  /* a close asked too long ago */
    CHECK(dsh_stop_last_gone("com.ok.app", 4000, 5000) == 0);                 /* a clock that went back */
    CHECK(dsh_stop_last_gone("com.ok.app", 1200, 1000) == 1);
    dsh_stop_cancel("com.ok.app");                                            /* a window mapped, or launched again */
    CHECK(dsh_stop_due(99999, pk, sizeof pk, &wait) == 0 && wait == -1);
    dsh_stop_cancel("com.never.pending");
    CHECK(dsh_stop_last_gone("org.lordos.share", 1100, 1000) == 0);           /* never the image's own */
    CHECK(dsh_stop_last_gone("com.google.android.gms", 1100, 1000) == 0);
    CHECK(dsh_stop_last_gone("bad", 1100, 1000) == 0 && dsh_stop_last_gone(NULL, 1100, 1000) == 0);
    CHECK(dsh_stop_last_gone("com.a.b", 1100, 1000) == 1 && dsh_stop_last_gone("com.a.b", 1300, 1250) == 1);
    CHECK(dsh_stop_due(1300 + DSH_STOP_DELAY_MS - 1, pk, sizeof pk, &wait) == 0);   /* the newer close moved it */
    CHECK(dsh_stop_due(1300 + DSH_STOP_DELAY_MS, pk, sizeof pk, &wait) == 1 && !strcmp(pk, "com.a.b"));
    for (int i = 0; i < DSH_STOP_SLOTS + 3; i++) {                            /* more apps than slots: the oldest replaced */
        char nm[32];
        snprintf(nm, sizeof nm, "com.app.n%d", i);
        CHECK(dsh_stop_last_gone(nm, 2100 + i, 2000 + i) == 1);
    }
    int due = 0;
    while (dsh_stop_due(1e9, pk, sizeof pk, &wait)) due++;
    CHECK(due == DSH_STOP_SLOTS);
    /* the session ending (lord.quit, wl_close_all): what was pending is dropped, nothing is scheduled again */
    CHECK(dsh_stop_last_gone("com.ok.app", 3100, 3000) == 1);
    dsh_stop_session_end();
    CHECK(dsh_stop_due(1e9, pk, sizeof pk, &wait) == 0 && wait == -1);
    CHECK(dsh_stop_last_gone("com.ok.app", 3200, 3100) == 0 && dsh_stop_last_gone("com.a.b", 3200, 3150) == 0);
    CHECK(dsh_stop_due(1e9, pk, sizeof pk, &wait) == 0 && wait == -1);
}

int main(void) {
    snprintf(H, sizeof H, "/tmp/droidshare-test-%d/home", (int)getpid());
    snprintf(OUT, sizeof OUT, "/tmp/droidshare-test-%d/out", (int)getpid());
    char root[300];
    snprintf(root, sizeof root, "/tmp/droidshare-test-%d", (int)getpid());
    mkdir(root, 0700);
    mkdir(H, 0700);
    mkdir(OUT, 0700);
    const char *dirs[] = { "Pictures", "Documents", ".config", ".config/lordos", ".local", ".local/share", ".local/share/applications", "Android" };
    for (size_t i = 0; i < sizeof dirs / sizeof *dirs; i++) { char p[512]; snprintf(p, sizeof p, "%s/%s", H, dirs[i]); mkdir(p, 0700); }
    snprintf(DROPS, sizeof DROPS, "%s/Android/From LordOS", H);
    fsops_init(H, "tester");
    droidshare_init(fsops_home(), "/nonexistent");
    char real[PATH_MAX];
    if (realpath(H, real) && strlen(real) < sizeof H) memcpy(H, real, strlen(real) + 1);
    snprintf(DROPS, sizeof DROPS, "%s/Android/From LordOS", H);

    test_checks();
    test_gate();
    test_limits();
    test_names();
    test_sniff();
    test_targets();
    test_copy();
    test_sweep();
    test_verb();
    /* S2: only lord-server writes the folder: lord.fs's deny list has it */
    char p[600];
    snprintf(p, sizeof p, "%s/Android/From LordOS/x", H);
    CHECK(fsops_protected(p));
    snprintf(p, sizeof p, "%s/Android/Received/x", H);
    CHECK(!fsops_protected(p));

    rm_rf(root);
    printf("droidshare-test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
