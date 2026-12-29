/* fileshare_test.c — folder sharing's root side without root (src/share, docs/FOLDER-SHARING.md section 17): names, paths,
 * people and arguments, the shares file, smb.conf against fixed texts, which folders may be shared, and a fuzzer over every
 * parser that runs as root.   ./build/fileshare-test [rounds]
 *
 * Its made-up homes are in /tmp/lord-fileshare-test-<uid>, the same at every run: nothing is removed. */
#include "../src/share/shconf.h"
#include "../src/share/shfile.h"
#include "../src/share/shfolder.h"
#include "../src/share/shserved.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

static int checks, bad;
#define CHECK(c) do { checks++; if (!(c)) { bad++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static ShList a, b;
static char buf[SH_FILE_MAX], buf2[SH_FILE_MAX];

static void names(void) {
    static const char *const good[] = { "Photos", "My Photos", "a", "Fotos de España", "2026", "x.y", "a_b-c", "写真", "Фото", "صور", "तस्वीरें", "Ünïcode", "12345678901234567890123456789012", NULL };
    static const char *const no[] = { "", " a", "a ", ".a", "a.", "-a", "a/b", "a\\b", "a[b", "a]b", "[global]", "a=b", "a;b", "a#b", "a%u", "a\"b", "a'b", "a\nb", "a\tb", "a\rb",
        "global", "GLOBAL", "Homes", "printers", "print$", "IPC$", "admin$", "a$", "a,b", "a:b", "a|b", "a*", "a?", "a<b", "a&b", "@a", "+a", "a\x01", "a\x7f", "\xff", "a\xc3", "\xc0\xaf", "\xed\xa0\x80",
        "a\xe2\x80\xae" "b" /* RLO */, "a\xe2\x80\x8b" /* zero width */, "a\xc2\xa0" "b" /* no-break space */, "a\xe2\x80\xa8" "b" /* line separator */, "\xef\xbb\xbf" "a" /* BOM */, "a\xc2\x85",
        "123456789012345678901234567890123", NULL };
    for (int i = 0; good[i]; i++) if (!sh_name_ok(good[i])) { bad++; printf("FAIL name refused: %s\n", good[i]); } else checks++;
    for (int i = 0; no[i]; i++) if (sh_name_ok(no[i])) { bad++; printf("FAIL name accepted: %d %s\n", i, no[i]); } else checks++;
    CHECK(sh_name_same("Photos", "pHOTOS") && sh_name_same("ESPAÑA", "españa") && !sh_name_same("a", "ab") && !sh_name_same("a", "b") && !sh_name_same("ab", "a"));
    CHECK(sh_user_ok("ana") && sh_user_ok("_x-1") && !sh_user_ok("Ana") && !sh_user_ok("-a") && !sh_user_ok("1a") && !sh_user_ok("a b") && !sh_user_ok("") && !sh_user_ok("a%u") && !sh_user_ok("@g") &&
          sh_user_ok("abcdefghijklmnopqrstuvwxyzabcdef") && !sh_user_ok("abcdefghijklmnopqrstuvwxyzabcdefg"));
    CHECK(sh_path_ok("/home/ana/Photos") && sh_path_ok("/home/ana/a b/ñ") && !sh_path_ok("") && !sh_path_ok("/") && !sh_path_ok("home") && !sh_path_ok("/home/ana/") && !sh_path_ok("/home//ana"));
    CHECK(!sh_path_ok("/home/ana/.ssh") && !sh_path_ok("/home/ana/../bob") && !sh_path_ok("/home/./ana") && !sh_path_ok("/home/ana/x\n[x]") && !sh_path_ok("/home/a\tb") && !sh_path_ok("/home/\xff"));
    CHECK(sh_path_in_home("/home/ana/x", "/home/ana") && !sh_path_in_home("/home/ana", "/home/ana") && !sh_path_in_home("/home/anabel/x", "/home/ana") && !sh_path_in_home("/x", "/") && !sh_path_in_home("/x/y", ""));
    CHECK(!sh_path_in_home("/x/y", NULL));
}

static ShShare one;
static int people(const char *s) { return sh_people_parse(s, "ana", &one); }
static int folder(const char *n, const char *p, const char *rw, const char *w, const char *g) {
    char *f[5] = { (char *)n, (char *)p, (char *)rw, (char *)w, (char *)g };
    return sh_folder_args(f, "ana", &one);
}

static void args(void) {
    CHECK(!people("") && !one.npeople);
    CHECK(!people("bob:ro") && one.npeople == 1 && !one.people[0].rw && !strcmp(one.people[0].name, "bob"));
    CHECK(!people("bob:rw,carla:ro") && one.npeople == 2 && one.people[0].rw && !one.people[1].rw);
    CHECK(people("bob") && people("bob:") && people("bob:rx") && people(":ro") && people("bob:ro,") && people(",bob:ro") && people("bob:ro,,x:ro") && people("bob:ro,bob:rw") && people("ana:ro"));
    CHECK(people("bob:ro carla:ro") && people("@staff:ro") && people("bob%u:ro"));
    char many[1024] = "";
    for (int i = 0; i < 17; i++) { char w[32]; snprintf(w, sizeof w, "%su%d:ro", i ? "," : "", i); strcat(many, w); }
    CHECK(people(many));
    *strrchr(many, ',') = 0;
    CHECK(!people(many) && one.npeople == 16);

    char t[64], *f[6];
#define LINES(s, n) (memcpy(t, s, sizeof s), sh_lines(t, sizeof s - 1, f, n))
    CHECK(!LINES("a\nb\nc", 3) && !strcmp(f[0], "a") && !strcmp(f[2], "c"));
    CHECK(!LINES("a\nb\nc\n", 3) && !strcmp(f[2], "c") && !LINES("a\n\nc", 3) && !*f[1]);
    CHECK(LINES("a\nb", 3) && LINES("a\nb\nc\nd", 3) && LINES("a\nb\nc\n\n", 3) && LINES("a\0b\nc", 2) && LINES("a\rb\nc", 2) && LINES("", 2));
    CHECK(!LINES("", 1) && !*f[0]);

    CHECK(!folder("Photos", "/home/ana/Photos", "rw", "bob:ro", "0") && one.rw && !one.guests && one.npeople == 1 && !strcmp(one.user, "ana"));
    CHECK(!folder("Photos", "/home/ana/Photos", "ro", "bob:ro", "1") && one.guests);
    CHECK(folder("Photos", "/home/ana/Photos", "rw", "", "1") && folder("Photos", "/home/ana/Photos", "ro", "bob:rw", "1"));     /* guests: nobody writes */
    CHECK(folder("Photos", "/home/ana/Photos", "RW", "", "0") && folder("Photos", "/home/ana/Photos", "", "", "0") && folder("Photos", "/home/ana/Photos", "rw", "", "2") && folder("Photos", "/home/ana/Photos", "rw", "", ""));
    CHECK(folder("a]\npath=/", "/home/ana/Photos", "rw", "", "0") && folder("Photos", "Photos", "rw", "", "0"));
}

static void add(ShList *l, int n, uid_t uid, const char *user, const char *name, const char *path, int rw, int guests, const char *who) {
    ShShare *s = &l->s[l->count++];
    memset(s, 0, sizeof *s);
    s->n = n; s->uid = uid; s->ino = 77 + (uint64_t)n; s->rw = rw; s->guests = guests;
    snprintf(s->user, sizeof s->user, "%s", user);
    snprintf(s->name, sizeof s->name, "%s", name);
    snprintf(s->path, sizeof s->path, "%s", path);
    CHECK(!sh_people_parse(who, user, s));
}

/* ---- the scratch folder: /tmp/lord-fileshare-test-<uid>, made once and kept ---- */
static char root[PATH_MAX];
static int scratch(void) {
    char t[64];
    struct stat st;
    snprintf(t, sizeof t, "/tmp/lord-fileshare-test-%u", (unsigned)getuid());
    if (mkdir(t, 0700) && errno != EEXIST) return -1;
    return lstat(t, &st) || !S_ISDIR(st.st_mode) || st.st_uid != getuid() || (st.st_mode & 022) || !realpath(t, root) ? -1 : 0;
}
static const char *at(const char *rel) { static char p[8][PATH_MAX + 256]; static int k; k = (k + 1) & 7; snprintf(p[k], sizeof p[k], "%s%s", root, rel); return p[k]; }
static void dir(const char *rel) { CHECK(!mkdir(at(rel), 0700) || errno == EEXIST); }
static void sym(const char *to, const char *rel) { CHECK(!symlink(to, at(rel)) || errno == EEXIST); }
static void put(const char *rel, const char *text) {
    char was[1024];
    int fd = open(at(rel), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    ssize_t n = fd >= 0 ? read(fd, was, sizeof was) : -1, want = (ssize_t)strlen(text);
    /* only when it differs: another copy of this test may be reading it */
    if (n != want || memcmp(was, text, (size_t)want)) CHECK(fd >= 0 && !ftruncate(fd, 0) && pwrite(fd, text, (size_t)want, 0) == want);
    if (fd >= 0) close(fd);
}

static const char head[] = "lordos-fileshare 1 recent\n";
static int parse(const char *s) { return sh_parse(s, strlen(s), &b); }
#define L1 "1\t1000\tana\t78\trw\t0\tbob:ro\tPhotos\t/home/ana/Photos\n"

static void file(void) {
    memset(&a, 0, sizeof a);
    add(&a, 1, 1000, "ana", "Photos", "/home/ana/Photos", 1, 0, "bob:ro");
    add(&a, 3, 1001, "bob", "Fotos de Bob", "/home/bob/f x", 0, 1, "");
    size_t n = sh_format(&a, buf, sizeof buf);
    CHECK(n && !strncmp(buf, "lordos-fileshare 1 recent\n" L1, strlen(head) + strlen(L1)));
    CHECK(!sh_parse(buf, n, &b) && b.count == 2 && !memcmp(&a, &b, sizeof a));
    a.older = 1;
    n = sh_format(&a, buf, sizeof buf);
    CHECK(!sh_parse(buf, n, &b) && b.older);
    CHECK(!sh_format(&a, buf, 20) && !sh_format(&a, buf, n) && sh_format(&a, buf, n + 1) == n);
    CHECK(sh_free_number(&a) == 2 && sh_find(&a, "PHOTOS") == &a.s[0] && !sh_find(&a, "x"));

    CHECK(!parse(head) && b.count == 0);
    CHECK(parse("") && parse("x\n") && parse("lordos-fileshare 2 recent\n") && parse("lordos-fileshare 1 any\n") && parse("lordos-fileshare 1 recent"));
    static const char *const no[] = {
        "0\t1000\tana\t78\trw\t0\t-\tPhotos\t/home/ana/Photos\n", "33\t1000\tana\t78\trw\t0\t-\tPhotos\t/home/ana/Photos\n", "01\t1000\tana\t78\trw\t0\t-\tPhotos\t/home/ana/Photos\n",
        "1\t0\tana\t78\trw\t0\t-\tPhotos\t/home/ana/Photos\n", "1\t999\tana\t78\trw\t0\t-\tPhotos\t/home/ana/Photos\n", "1\t60000\tana\t78\trw\t0\t-\tPhotos\t/home/ana/Photos\n",
        "1\t-1\tana\t78\trw\t0\t-\tPhotos\t/home/ana/Photos\n", "1\t1000\troot x\t78\trw\t0\t-\tPhotos\t/home/ana/Photos\n", "1\t1000\tana\t99999999999999999999\trw\t0\t-\tPhotos\t/home/ana/Photos\n",
        "1\t1000\tana\t78\tr\t0\t-\tPhotos\t/home/ana/Photos\n", "1\t1000\tana\t78\trw\t1\t-\tPhotos\t/home/ana/Photos\n", "1\t1000\tana\t78\trw\t0\t\tPhotos\t/home/ana/Photos\n",
        "1\t1000\tana\t78\trw\t0\t-\tPh[o]tos\t/home/ana/Photos\n", "1\t1000\tana\t78\trw\t0\t-\tPhotos\t/home/ana/.ssh\n", "1\t1000\tana\t78\trw\t0\t-\tPhotos\t/home/ana/x\ty\n",
        "1\t1000\tana\t78\trw\t0\t-\tPhotos\n", "\n", L1 L1, L1 "1\t1000\tana\t78\trw\t0\t-\tOther\t/home/ana/o\n", L1 "2\t1000\tana\t78\trw\t0\t-\tphotos\t/home/ana/o\n", NULL };
    for (int i = 0; no[i]; i++) {
        snprintf(buf, sizeof buf, "%s%s", head, no[i]);
        checks++;
        if (!parse(buf) || b.count) { bad++; printf("FAIL shares line %d accepted\n", i); }
    }

    /* an account that is gone */
    memset(&a, 0, sizeof a);
    add(&a, 1, 1000, "ana", "A", "/home/ana/a", 1, 0, "bob:ro,carla:rw");
    add(&a, 2, 1001, "bob", "B", "/home/bob/b", 1, 0, "ana:ro");
    add(&a, 3, 1000, "ana", "C", "/home/ana/c", 1, 0, "bob:rw");
    CHECK(sh_drop_user(&a, 1001, "bob") == 3 && a.count == 2 && a.s[0].npeople == 1 && !strcmp(a.s[0].people[0].name, "carla") && a.s[0].people[0].rw && a.s[1].n == 3 && !a.s[1].npeople);
    CHECK(!sh_drop_user(&a, 1001, "bob"));
    CHECK(sh_drop_user(&a, 1000, NULL) == 2 && !a.count);       /* a uid used again under another name */

    /* the file itself: a link, somebody's write permission, a folder, a pipe and a size are refused */
    struct stat st;
    size_t len;
    dir("/files");
    CHECK(!shfile_load(at("/files/none"), &b) && !b.count);     /* not there: nothing shared */
    CHECK(!shfile_write(at("/files/shares"), head, strlen(head), 0600, (gid_t)-1) && !shfile_load(at("/files/shares"), &b));
    CHECK(!stat(at("/files/shares"), &st) && (st.st_mode & 0777) == 0600);
    sym("shares", "/files/link");
    CHECK(shfile_load(at("/files/link"), &b) < 0);
    CHECK(!shfile_write(at("/files/open"), head, strlen(head), 0620, (gid_t)-1) && shfile_load(at("/files/open"), &b) < 0);
    CHECK(!shfile_write(at("/files/open"), head, strlen(head), 0602, (gid_t)-1) && shfile_load(at("/files/open"), &b) < 0);
    dir("/files/folder");
    CHECK(shfile_load(at("/files/folder"), &b) < 0);
    CHECK((!mkfifo(at("/files/pipe"), 0600) || errno == EEXIST) && shfile_load(at("/files/pipe"), &b) < 0);     /* and never waits on one */
    CHECK(!shfile_read(at("/files/shares"), 4, &len) && errno == EPERM);
    /* writing over a link replaces the link and leaves what it named alone */
    CHECK((!symlink("shares", at("/files/swap")) || errno == EEXIST) && !shfile_write(at("/files/swap"), "x\n", 2, 0600, (gid_t)-1) && !lstat(at("/files/swap"), &st) && S_ISREG(st.st_mode));
    CHECK(!shfile_load(at("/files/shares"), &b));
}

static const char conf_head[] =
    "# Written by LordOS (Settings > Sharing) and replaced at every change: docs/FOLDER-SHARING.md\n[global]\n   server role = standalone server\n   server string = LordOS\n   netbios name = LORDOS\n"
    "   disable netbios = yes\n   smb ports = 445\n   server min protocol = %s\n   server signing = mandatory\n   ntlm auth = ntlmv2-only\n   map to guest = %s\n   guest account = nobody\n"
    "   passdb backend = tdbsam:/var/lib/lordos-fileshare/passdb.tdb\n   private dir = /var/lib/lordos-fileshare\n   state directory = /var/lib/lordos-fileshare\n"
    "   lock directory = /run/lordos-fileshare/lock\n   cache directory = /run/lordos-fileshare/lock\n   pid directory = /run/lordos-fileshare/lock\n   ncalrpc dir = /run/lordos-fileshare/lock/ncalrpc\n"
    "   log file = /run/lordos-fileshare/lock/log\n   max log size = 256\n   log level = 1\n   enable core files = no\n   usershare max shares = 0\n   load printers = no\n   printing = bsd\n"
    "   printcap name = /dev/null\n   disable spoolss = yes\n   multicast dns register = no\n   smb3 unix extensions = no\n   veto files = /*.safe/\n   wide links = no\n   follow symlinks = no\n";
#define SHARE(name, n, enc, rest) "\n[" name "]\n   path = /run/lordos-fileshare/s/" n "\n   read only = yes\n   force user = lordos-share\n   create mask = 0644\n   directory mask = 0755\n   smb encrypt = " enc "\n" rest

static void conf_is(const char *proto, const char *guest, const char *rest) {
    size_t n = (size_t)snprintf(buf2, sizeof buf2, conf_head, proto, guest);
    snprintf(buf2 + n, sizeof buf2 - n, "%s", rest);
    size_t w = sh_smbconf(&a, buf, sizeof buf);
    checks++;
    if (!w || strlen(buf) != w || strcmp(buf, buf2)) { bad++; printf("FAIL smb.conf:\n--- wanted\n%s\n--- got\n%s\n", buf2, buf); }
}

static void conf(void) {
    memset(&a, 0, sizeof a);
    conf_is("SMB3_00", "Never", "");
    add(&a, 1, 1000, "ana", "My Photos", "/home/ana/Secret Place", 1, 0, "bob:ro");
    conf_is("SMB3_00", "Never", SHARE("My Photos", "1", "required", "   valid users = ana bob\n   write list = ana\n"));
    CHECK(!strstr(buf, "Secret Place"));                        /* the folder's path is never in it */
    add(&a, 5, 1000, "ana", "B", "/home/ana/b", 0, 0, "bob:rw,carla:rw,dan:ro");
    conf_is("SMB3_00", "Never", SHARE("My Photos", "1", "required", "   valid users = ana bob\n   write list = ana\n")
            SHARE("B", "5", "required", "   valid users = ana bob carla dan\n   write list = bob carla\n"));
    a.count = 0;
    a.older = 1;
    add(&a, 2, 1000, "ana", "R", "/home/ana/r", 0, 0, "");
    conf_is("SMB2_10", "Never", SHARE("R", "2", "desired", "   valid users = ana\n"));
    a.older = 0;
    add(&a, 3, 1000, "ana", "G", "/home/ana/g", 0, 1, "bob:ro");
    conf_is("SMB3_00", "Bad User", SHARE("R", "2", "required", "   valid users = ana\n") SHARE("G", "3", "desired", "   guest ok = yes\n"));
    CHECK(!sh_smbconf(&a, buf, 100));
}

/* ---- which folders: made-up homes, one per case, that no run changes ---- */
static ShFolder ask(const char *h, const char *rel) {
    char p[256];
    int fd;
    snprintf(p, sizeof p, "%s%s", h, rel);
    ShFolder r = shf_check(at(p), at(h), getuid(), &fd);
    CHECK((fd >= 0) == (r == SHF_OK));
    if (fd >= 0) close(fd);
    return r;
}
static void home_at(const char *h) {
    static const char *const d[] = { "", "/Photos", "/Photos/in", "/Docs", "/Docs/term", "/.ssh", NULL };
    char p[256];
    for (int i = 0; d[i]; i++) { snprintf(p, sizeof p, "%s%s", h, d[i]); dir(p); }
}

/* the vault as a .kdbx in a folder of the person's: vault/vplace.c's record says where */
static void record(const char *h, const char *text) {
    char p[256];
    static const char *const d[] = { "/.local", "/.local/share", "/.local/share/lordos", "/.local/share/lordos/vault", NULL };
    home_at(h);
    for (int i = 0; d[i]; i++) { snprintf(p, sizeof p, "%s%s", h, d[i]); dir(p); }
    snprintf(p, sizeof p, "%s/.local/share/lordos/vault/place", h);
    put(p, text);
}
static void vaults(void) {
    char s[3 * PATH_MAX];
    snprintf(s, sizeof s, "lordos-vault-place 1\nkind kdbx\npath %s\nold-kind kdbx\nold-path %s\nold-date 1\n", at("/v1/Docs/term/my keys.kdbx"), at("/v1/Photos/in/o.kdbx"));
    record("/v1", s);
    dir("/v1/Docs/term/deep"); dir("/v1/Docs/other"); dir("/v1/Free");
    CHECK(ask("/v1", "/Docs/term") == SHF_VAULT && ask("/v1", "/Docs") == SHF_VAULT);           /* it is there, or further in */
    CHECK(ask("/v1", "/Photos/in") == SHF_VAULT && ask("/v1", "/Photos") == SHF_VAULT);         /* the one before a conversion */
    CHECK(ask("/v1", "/Docs/term/deep") == SHF_OK && ask("/v1", "/Docs/other") == SHF_OK && ask("/v1", "/Free") == SHF_OK);    /* nothing of it is seen from there */
    /* its file isn't there (a disk that was taken out, a save halfway): the folder is refused all the same */
    snprintf(s, sizeof s, "lordos-vault-place 1\nkind kdbx\npath %s\n", at("/v2/Docs/gone/v.kdbx"));
    record("/v2", s);
    CHECK(ask("/v2", "/Docs") == SHF_VAULT && ask("/v2", "/Photos") == SHF_OK);
    /* a path through a link: the real folder */
    snprintf(s, sizeof s, "lordos-vault-place 1\nkind kdbx\npath %s\n", at("/v3/link/v.kdbx"));
    record("/v3", s);
    sym("Docs/term", "/v3/link");
    CHECK(ask("/v3", "/Docs/term") == SHF_VAULT && ask("/v3", "/Docs") == SHF_VAULT && ask("/v3", "/Photos") == SHF_OK);
    /* a record that isn't one: nobody knows where the vault is, so nothing is shared */
    record("/v4", "something else\n");
    CHECK(ask("/v4", "/Photos") == SHF_VAULT);
    record("/v5", "");
    CHECK(ask("/v5", "/Photos") == SHF_VAULT);
    record("/v6", "lordos-vault-place 1\n");
    CHECK(ask("/v6", "/Photos") == SHF_OK);
    CHECK(!strcmp(shf_word(SHF_VAULT), "vault"));
}

/* an open safe: known by its disk's name in the kernel, whatever path leads to it */
static void safes(void) {
    struct stat st;
    char p[256], real[PATH_MAX];
    home_at("/s1");
    dir("/sys"); dir("/sys/dev"); dir("/sys/dev/block");
    CHECK(!stat(at("/s1/Photos"), &st));
    snprintf(real, sizeof real, "%s", at("/sys"));
    shf_sys = real;
    snprintf(p, sizeof p, "/sys/dev/block/%u:%u", major(st.st_dev), minor(st.st_dev)); dir(p);
    strcat(p, "/dm"); dir(p);
    strcat(p, "/uuid");
    put(p, "LORDSAFE-1000-8.1.77\n");
    CHECK(ask("/s1", "/Photos") == SHF_FS);
    put(p, "LORDSAFE-1000-8.1.77+2\n");
    CHECK(ask("/s1", "/Photos") == SHF_FS);
    put(p, "CRYPT-LUKS2-0123-home\n");                         /* a computer whose own disk is encrypted: like any other */
    CHECK(ask("/s1", "/Photos") == SHF_OK);
    shf_sys = "/sys";
}

/* which folder each mount of sharing's is, in the kernel's own words */
static void served(void) {
#define ROOTS "22 1 8:2 / / rw,relatime shared:1 - ext4 /dev/sda2 rw\n25 22 0:23 / /run rw shared:5 - tmpfs tmpfs rw\n"
#define SHARED "90 25 8:2 /home/ana/My\\040Photos /run/lordos-fileshare/s/1 rw,nosuid,nodev,noexec,idmapped - ext4 /dev/sda2 rw\n"
    CHECK(!sh_served_in(ROOTS, "/home/ana/My Photos"));
    CHECK(sh_served_in(ROOTS SHARED, "/home/ana/My Photos") && sh_served_in(ROOTS SHARED, "/home/ana/My Photos/in/x"));
    CHECK(!sh_served_in(ROOTS SHARED, "/home/ana") && !sh_served_in(ROOTS SHARED, "/home/ana/My Photos2") && !sh_served_in(ROOTS SHARED, "/home/ana/My"));
    /* the home on a disk of its own, a btrfs subvolume, and bound somewhere else */
#define HOME "30 22 0:40 /@home /home rw shared:9 - btrfs /dev/sdb1 rw\n"
#define SUB "91 25 0:40 /@home/ana/Docs /run/lordos-fileshare/s/2 ro - btrfs /dev/sdb1 rw\n"
    CHECK(sh_served_in(ROOTS HOME SUB, "/home/ana/Docs/v") && !sh_served_in(ROOTS HOME SUB, "/home/ana/Other"));
    CHECK(sh_served_in(ROOTS HOME SUB "31 22 0:40 /@home/ana /srv/ana rw - btrfs /dev/sdb1 rw\n", "/srv/ana/Docs"));
    CHECK(!sh_served_in(ROOTS HOME SHARED, "/home/ana/My Photos"));     /* the same path in another file system */
    /* a whole file system shared (a disk's own top folder), and one mounted over a folder of a share: that one isn't in it */
    CHECK(sh_served_in(ROOTS "40 22 8:17 / /home/ana/Disk rw - ext4 /dev/sdc1 rw\n92 25 8:17 / /run/lordos-fileshare/s/3 rw - ext4 /dev/sdc1 rw\n", "/home/ana/Disk/x"));
    CHECK(!sh_served_in(ROOTS SHARED "41 22 8:17 / /home/ana/My\\040Photos/usb rw - ext4 /dev/sdc1 rw\n", "/home/ana/My Photos/usb/v"));
    CHECK(!sh_served_in("", "/x") && !sh_served_in("nonsense\n", "/x") && sh_served_in("nonsense\n" SHARED, "/x"));
    CHECK(!sh_dir_served("/usr"));
    /* what a folder holds: a share further in, also on a disk mounted there */
    CHECK(sh_served_below(ROOTS SHARED, "/home/ana") && sh_served_below(ROOTS SHARED, "/home/ana/My Photos") && sh_served_below(ROOTS SHARED, "/home/ana/My Photos/in") && !sh_served_below(ROOTS SHARED, "/home/ana/Other"));
#define USB "40 22 8:17 / /home/ana/Disk rw - ext4 /dev/sdc1 rw\n93 25 8:17 /Pub /run/lordos-fileshare/s/4 rw - ext4 /dev/sdc1 rw\n"
    CHECK(sh_served_below(ROOTS USB, "/home/ana") && !sh_served_in(ROOTS USB, "/home/ana") && sh_served_below(ROOTS USB, "/home/ana/Disk") && !sh_served_below(ROOTS USB, "/home/ana/Disk/Beside") && !sh_served_below(ROOTS USB, "/home/bob"));
    /* a path, link by link: a visitor who may write in a folder may make a link in it lead elsewhere */
    home_at("/w1");
    dir("/w1/Open"); dir("/w1/Mine");
    sym("../Mine", "/w1/Open/out"); sym("Open/out", "/w1/twice"); sym("Mine", "/w1/fine"); sym("loop", "/w1/loop");
    char m[2 * PATH_MAX], mi[PATH_MAX];
    snprintf(m, sizeof m, "1 0 9:9 / / rw - ext4 x rw\n2 1 9:9 %s /run/lordos-fileshare/s/1 rw - ext4 x rw\n", at("/w1/Open"));
    put("/w1/mountinfo", m);
    snprintf(mi, sizeof mi, "%s", at("/w1/mountinfo"));
    sh_mountinfo = mi;
    CHECK(sh_file_served(at("/w1/Open/x")) && sh_file_served(at("/w1/Open/none/x")) && sh_file_served(at("/w1/Open/out/x")) && sh_file_served(at("/w1/twice/x")));
    CHECK(!sh_file_served(at("/w1/Mine/x")) && !sh_file_served(at("/w1/fine/x")) && sh_file_served(at("/w1/loop/x")) && sh_file_served("relative") && !sh_file_served(at("/w1/Mine/../Mine/x")) && sh_file_served(at("/w1/Mine/../Open")));
    CHECK(sh_tree_served(at("/w1"), 0) && sh_tree_served(at("/w1/Open"), 0) && !sh_tree_served(at("/w1/Mine"), 0) && !sh_tree_served(at("/w1/fine"), 0));
    int fd = open(at("/w1/Open"), O_RDONLY | O_DIRECTORY | O_CLOEXEC), fd2 = open(at("/w1/Mine"), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    CHECK(fd >= 0 && fd2 >= 0 && sh_fd_served(fd) && !sh_fd_served(fd2) && sh_fd_served(-1));
    close(fd); close(fd2);
    sh_mountinfo = "/there/is/none";
    CHECK(sh_dir_served("/usr") && sh_file_served("/usr/x") && sh_tree_served("/usr", 0));      /* it can't be told */
    sh_mountinfo = "/proc/self/mountinfo";
}

#define FAV(ca) "{\"id\":\"f\",\"tls\":{\"ca\":\"" ca "\"}}"
/* one folder with two names: a bind mount (or a disk mounted twice). What counts is where it is on its disk */
static void bound(void) {
    char m[4 * PATH_MAX], mi[PATH_MAX], s[PATH_MAX + 64], real[PATH_MAX];
    home_at("/b1");
    dir("/b1/.config"); dir("/b1/.config/lordos"); dir("/b1/.config/lordos/databases"); dir("/b1/My Disk"); dir("/b1/My Disk/sub"); dir("/b1/My Disk/sub/in"); dir("/b1/My Disk/other"); dir("/b1/Bound"); dir("/b1/Bound/in");
    dir("/b1/.local"); dir("/b1/.local/share"); dir("/b1/.local/share/lordos"); dir("/b1/.local/share/lordos/vault");
    snprintf(real, sizeof real, "%s", at("/b1/My Disk/sub"));
    size_t k = (size_t)snprintf(m, sizeof m, "1 0 9:9 / / rw - ext4 x rw\n2 1 9:9 ");
    for (const char *c = real; *c; c++) k += (size_t)snprintf(m + k, sizeof m - k, *c == ' ' ? "\\040" : "%c", *c);
    snprintf(m + k, sizeof m - k, " %s rw - ext4 x rw\n", at("/b1/Bound"));                  /* Bound is "My Disk/sub" */
    put("/b1/mountinfo", m);
    snprintf(mi, sizeof mi, "%s", at("/b1/mountinfo"));
    sh_mountinfo = mi;
    CHECK(ask("/b1", "/Bound") == SHF_OK && ask("/b1", "/My Disk") == SHF_OK && ask("/b1", "/My Disk/sub/in") == SHF_OK);
    /* kept by one name, shared by the other */
    put("/b1/.config/lordos/databases/favorites.json", "{\"version\":1,\"favorites\":[" FAV("~/Bound/ca.pem") "]}");
    CHECK(ask("/b1", "/My Disk") == SHF_PROTECTED && ask("/b1", "/My Disk/sub") == SHF_PROTECTED && ask("/b1", "/Bound") == SHF_PROTECTED);
    CHECK(ask("/b1", "/My Disk/other") == SHF_OK && ask("/b1", "/My Disk/sub/in") == SHF_OK && ask("/b1", "/Bound/in") == SHF_OK);
    put("/b1/.config/lordos/databases/favorites.json", "{\"version\":1,\"favorites\":[" FAV("~/My Disk/sub/in/ca.pem") "]}");
    CHECK(ask("/b1", "/Bound") == SHF_PROTECTED && ask("/b1", "/Bound/in") == SHF_PROTECTED && ask("/b1", "/Photos") == SHF_OK);
    put("/b1/.config/lordos/databases/favorites.json", "{}");
    /* a folder, the other way too: the backups hold what is shared by its other name */
    snprintf(s, sizeof s, "{\"dest\":\"%s\"}", at("/b1/My Disk"));
    put("/b1/.config/lordos/backup.json", s);
    dir("/b1/My Disk/LordOS-Backups");
    CHECK(ask("/b1", "/Bound") == SHF_OK && ask("/b1", "/My Disk") == SHF_PROTECTED);
    snprintf(s, sizeof s, "{\"dest\":\"%s\"}", at("/b1/My Disk/links"));
    put("/b1/.config/lordos/backup.json", s);
    dir("/b1/My Disk/links"); sym("..", "/b1/My Disk/links/LordOS-Backups");
    CHECK(ask("/b1", "/Bound") == SHF_PROTECTED && ask("/b1", "/Bound/in") == SHF_PROTECTED && ask("/b1", "/Photos") == SHF_OK);
    put("/b1/.config/lordos/backup.json", "{}");
    /* and the vault */
    snprintf(s, sizeof s, "lordos-vault-place 1\nkind kdbx\npath %s\n", at("/b1/Bound/v.kdbx"));
    put("/b1/.local/share/lordos/vault/place", s);
    CHECK(ask("/b1", "/My Disk") == SHF_VAULT && ask("/b1", "/My Disk/sub") == SHF_VAULT && ask("/b1", "/My Disk/other") == SHF_OK);
    put("/b1/.local/share/lordos/vault/place", "lordos-vault-place 1\n");
    sh_mountinfo = "/there/is/none";
    CHECK(ask("/b1", "/Photos") == SHF_FAILED);                 /* it can't be told */
    sh_mountinfo = "/proc/self/mountinfo";
}

/* The folder a disk of the backups leaves behind, root's and closed. These tests aren't root: the kernel's answers for the
 * folders of /l1/media, and for the ones above, are changed to what they would be. fileshare_vm.sh has the real ones */
static int forge, forge_uid, forge_mount, forge_nomask;
static mode_t forge_mode;
int __real_statx(int fd, const char *restrict p, int flags, unsigned mask, struct statx *restrict st);
int __wrap_statx(int fd, const char *restrict p, int flags, unsigned mask, struct statx *restrict st);
int __wrap_statx(int fd, const char *restrict p, int flags, unsigned mask, struct statx *restrict st) {
    char l[64], now[PATH_MAX];
    int r = __real_statx(fd, p, flags, mask, st);
    snprintf(l, sizeof l, "/proc/self/fd/%d", fd);
    ssize_t n = readlink(l, now, sizeof now - 1);
    if (r || !forge || n < 0) return r;
    now[n] = 0;
    st->stx_uid = 0;
    st->stx_mode &= (uint16_t)~01022;
    if (strcmp(now, at("/l1/media/BK"))) return 0;
    st->stx_uid = (uint32_t)forge_uid;
    st->stx_mode = (uint16_t)(S_IFDIR | forge_mode);
    if (forge_mount) st->stx_attributes |= STATX_ATTR_MOUNT_ROOT;
    if (forge_nomask) st->stx_attributes_mask &= ~(uint64_t)STATX_ATTR_MOUNT_ROOT;
    return 0;
}
static void dest_is(const char *to) {
    char s[PATH_MAX + 64];
    snprintf(s, sizeof s, "{\"dest\":\"%s\"}", to);
    put("/l1/.config/lordos/backup.json", s);
}
static void leftovers(void) {
    char m[3 * PATH_MAX], mi[PATH_MAX];
    if (!getuid()) { printf("fileshare: the leftover folder of a disk: skipped: needs a user that isn't root\n"); return; }
    home_at("/l1");
    dir("/l1/.config"); dir("/l1/.config/lordos"); dir("/l1/media"); dir("/l1/media/BK"); dir("/l1/Bound");
    sym("media/BK", "/l1/way"); sym("media", "/l1/way2");
    CHECK(!chmod(at("/l1/media/BK"), 0));
    dest_is(at("/l1/media/BK"));
    put("/l1/.config/lordos/backup-jobs.json", "{\"version\":1,\"jobs\":[]}");
    forge_mode = 0700;
    CHECK(ask("/l1", "/Photos") == SHF_PROTECTED);              /* somebody's folder that can't be read: it can't be told */
    forge = 1;
    CHECK(ask("/l1", "/Photos") == SHF_OK && ask("/l1", "/Photos/in") == SHF_OK && ask("/l1", "/Docs") == SHF_OK);
    CHECK(ask("/l1", "/media") == SHF_PROTECTED);               /* the leftover folder is in it */
    /* the same for a job's disk, and two of them: each one by itself */
    dest_is("");
    snprintf(m, sizeof m, "{\"version\":1,\"jobs\":[{\"dests\":[{\"path\":\"%s\"},{\"path\":\"~/Docs\"}]}]}", at("/l1/media/BK"));
    put("/l1/.config/lordos/backup-jobs.json", m);
    CHECK(ask("/l1", "/Photos") == SHF_OK && ask("/l1", "/media") == SHF_PROTECTED && ask("/l1", "/Docs") == SHF_PROTECTED);
    forge = 0; CHECK(ask("/l1", "/Photos") == SHF_PROTECTED); forge = 1;
    put("/l1/.config/lordos/backup-jobs.json", "{\"version\":1,\"jobs\":[]}");
    dest_is(at("/l1/media/BK"));
    /* each thing that must be so, one at a time */
    forge_uid = (int)getuid(); CHECK(ask("/l1", "/Photos") == SHF_PROTECTED); forge_uid = 0;
    forge_mount = 1; CHECK(ask("/l1", "/Photos") == SHF_PROTECTED); forge_mount = 0;
    forge_nomask = 1; CHECK(ask("/l1", "/Photos") == SHF_PROTECTED); forge_nomask = 0;
    static const mode_t modes[] = { 0750, 0710, 0701, 0707, 0000, 01700, 02700 };
    for (size_t i = 0; i < sizeof modes / sizeof *modes; i++) { forge_mode = modes[i]; CHECK(ask("/l1", "/Photos") == SHF_PROTECTED); }
    forge_mode = 0700;
    /* by a link, or a path that isn't plain */
    dest_is(at("/l1/way")); CHECK(ask("/l1", "/Photos") == SHF_PROTECTED);
    dest_is(at("/l1/way2/BK")); CHECK(ask("/l1", "/Photos") == SHF_PROTECTED);
    dest_is(at("/l1/media/../media/BK")); CHECK(ask("/l1", "/Photos") == SHF_PROTECTED);
    dest_is("~/media/BK"); CHECK(ask("/l1", "/Photos") == SHF_PROTECTED);
    /* below it nothing can be told either */
    dest_is(at("/l1/media/BK/deep")); CHECK(ask("/l1", "/Photos") == SHF_PROTECTED);
    dest_is(at("/l1/media/BK"));
    /* it has a folder in it: it isn't empty */
    CHECK(!chmod(at("/l1/media/BK"), 0700));
    dir("/l1/media/BK/x");
    CHECK(!chmod(at("/l1/media/BK"), 0) && ask("/l1", "/Photos") == SHF_PROTECTED);
    CHECK(!chmod(at("/l1/media/BK"), 0700) && !rmdir(at("/l1/media/BK/x")) && !chmod(at("/l1/media/BK"), 0) && ask("/l1", "/Photos") == SHF_OK);
    /* the same folder by another name: Bound is a bind mount of what has it */
    snprintf(m, sizeof m, "1 0 9:9 / / rw - ext4 x rw\n2 1 9:9 %s ", at("/l1/media"));
    snprintf(m + strlen(m), sizeof m - strlen(m), "%s rw - ext4 x rw\n", at("/l1/Bound"));
    put("/l1/mountinfo", m);
    snprintf(mi, sizeof mi, "%s", at("/l1/mountinfo"));
    sh_mountinfo = mi;
    CHECK(ask("/l1", "/Bound") == SHF_PROTECTED && ask("/l1", "/Photos") == SHF_OK);
    sh_mountinfo = "/proc/self/mountinfo";
    /* the disk is opened: the folder can be read, and what is on it decides as always. Known limit (docs/SYSTEM.md): with a
     * link there to a folder already shared, that one is left out at the next start and not before */
    forge = 0;
    CHECK(!chmod(at("/l1/media/BK"), 0700));
    dir("/l1/media/BK/LordOS-Backups");
    CHECK(ask("/l1", "/Photos") == SHF_OK && ask("/l1", "/media") == SHF_PROTECTED && ask("/l1", "/media/BK") == SHF_PROTECTED);
    sym("../../../Photos/in", "/l1/media/BK/LordOS-Backups/pc-ana");
    CHECK(ask("/l1", "/Photos") == SHF_PROTECTED && ask("/l1", "/Photos/in") == SHF_PROTECTED && ask("/l1", "/Docs") == SHF_OK);
    CHECK(!unlink(at("/l1/media/BK/LordOS-Backups/pc-ana")) && !rmdir(at("/l1/media/BK/LordOS-Backups")));
}

static void folders(void) {
    int fd;
    /* an ordinary home */
    home_at("/h1");
    dir("/h1/.config"); dir("/h1/Machines"); dir("/h1/Machines/x"); dir("/h1/Android"); dir("/h1/Android/From LordOS"); dir("/other");
    put("/h1/file", "x");
    sym("Photos", "/h1/link");
    sym("../other", "/h1/out");
    CHECK(ask("/h1", "/Photos") == SHF_OK && ask("/h1", "/Photos/in") == SHF_OK && ask("/h1", "/Docs") == SHF_OK);
    CHECK(ask("/h1", "") == SHF_HOME && ask("/h1", "/../other") == SHF_HOME && ask("/h1", "/.ssh") == SHF_HOME && ask("/h1", "/.config") == SHF_HOME);
    CHECK(shf_check(at("/other"), at("/h1"), getuid(), &fd) == SHF_HOME && fd < 0);
    CHECK(ask("/h1", "/gone") == SHF_GONE && ask("/h1", "/file") == SHF_GONE);
    CHECK(ask("/h1", "/Machines") == SHF_PROTECTED && ask("/h1", "/Machines/x") == SHF_PROTECTED);
    CHECK(ask("/h1", "/Android") == SHF_PROTECTED && ask("/h1", "/Android/From LordOS") == SHF_PROTECTED);    /* the first holds a protected one */
    CHECK(ask("/h1", "/link") == SHF_LINK && ask("/h1", "/link/in") == SHF_LINK && ask("/h1", "/out") == SHF_LINK);
    CHECK(shf_check(at("/h1/Photos"), at("/h1"), getuid() + 1, &fd) == SHF_OWNER && fd < 0);
    CHECK(shf_check("/proc/sys/kernel", "/proc/sys", 0, &fd) == SHF_FS && fd < 0);
    /* ~/Machines moved elsewhere with a link: the real place is refused too */
    home_at("/h2");
    sym("Docs", "/h2/Machines");
    CHECK(ask("/h2", "/Docs") == SHF_PROTECTED && ask("/h2", "/Docs/term") == SHF_PROTECTED && ask("/h2", "/Photos") == SHF_OK);
    /* ~/.config a link: the real folder is refused, and the one that holds it; the Terminal's configuration kept in a
     * folder the person chose (settings.json) refuses that folder */
    char s[PATH_MAX + 128];
    home_at("/h3");
    dir("/h3/far"); dir("/h3/far/lordos");
    sym("far", "/h3/.config");
    snprintf(s, sizeof s, "{\"terminalConfigPath\":\"%s\"}", at("/h3/Docs/term/t.json"));
    put("/h3/far/lordos/settings.json", s);
    CHECK(ask("/h3", "/far") == SHF_PROTECTED && ask("/h3", "/far/lordos") == SHF_PROTECTED);
    CHECK(ask("/h3", "/Docs") == SHF_PROTECTED && ask("/h3", "/Docs/term") == SHF_PROTECTED && ask("/h3", "/Photos") == SHF_OK);
    home_at("/h4");
    dir("/h4/.config"); dir("/h4/.config/lordos");
    put("/h4/.config/lordos/settings.json", "{\"terminalConfigPath\":\"~/Photos/t.json\"}");
    CHECK(ask("/h4", "/Photos") == SHF_PROTECTED && ask("/h4", "/Docs") == SHF_OK);
    /* the folder of the backups (backup.json): what isn't encrypted would be read from outside, and a restore believes it */
    home_at("/h6");
    dir("/h6/.config"); dir("/h6/.config/lordos"); dir("/h6/Docs/term/LordOS-Backups");
    snprintf(s, sizeof s, "{\"dest\":\"%s\",\"interval\":3600}", at("/h6/Docs/term"));
    put("/h6/.config/lordos/backup.json", s);
    CHECK(ask("/h6", "/Docs") == SHF_PROTECTED && ask("/h6", "/Docs/term") == SHF_PROTECTED && ask("/h6", "/Docs/term/LordOS-Backups") == SHF_PROTECTED);
    CHECK(ask("/h6", "/Photos") == SHF_OK);
    dir("/h6/Docs/term/Beside");
    CHECK(ask("/h6", "/Docs/term/Beside") == SHF_OK);           /* the backups aren't seen from it */
    put("/h6/.config/lordos/backup.json", "{\"dest\":\"\"}");
    CHECK(ask("/h6", "/Docs") == SHF_OK);
    /* a link in the folder of the backups, this computer's folder say: where it leads has backups too */
    home_at("/h8");
    dir("/h8/.config"); dir("/h8/.config/lordos"); dir("/h8/Docs/LordOS-Backups"); dir("/h8/Photos/bk"); dir("/h8/Photos/bk/deep");
    sym("../../Photos/bk", "/h8/Docs/LordOS-Backups/pc-ana");
    put("/h8/.config/lordos/backup.json", "{\"dest\":\"~/Docs\"}");
    CHECK(ask("/h8", "/Photos") == SHF_PROTECTED && ask("/h8", "/Photos/bk") == SHF_PROTECTED && ask("/h8", "/Photos/bk/deep") == SHF_PROTECTED && ask("/h8", "/Photos/in") == SHF_OK);
    /* every job's (backup-jobs.json), also with a backup.json that names none, and whatever the job's folder in it is called */
    home_at("/h9");
    dir("/h9/.config"); dir("/h9/.config/lordos"); dir("/h9/One"); dir("/h9/Two"); dir("/h9/Two/deep"); dir("/h9/Two/deep/LordOS-Backups"); dir("/h9/Two/deep/LordOS-Backups/pc-ana~9b1d22f7"); dir("/h9/Two/Beside"); dir("/h9/Three"); dir("/h9/Three/LordOS-Backups");
    dir("/h9/Far"); dir("/h9/Far/x");
    sym("../../Far", "/h9/Three/LordOS-Backups/pc-ana~9b1d22f7");
    chmod(at("/h9/.config/lordos/backup-jobs.json"), 0600);     /* a run that was killed */
    put("/h9/.config/lordos/backup.json", "{\"interval\":\"hourly\",\"jobs\":3}");
#define JOBS(v, jobs) put("/h9/.config/lordos/backup-jobs.json", "{\"version\":" v ",\"rev\":3,\"jobs\":" jobs "}")
#define TO(p) "{\"id\":\"3f0a91c2\",\"path\":\"" p "\",\"include\":[]}"
    JOBS("1", "[]");
    CHECK(ask("/h9", "/One") == SHF_OK && ask("/h9", "/Two") == SHF_OK && ask("/h9", "/Three") == SHF_OK && ask("/h9", "/Far") == SHF_OK);
    JOBS("1", "[{\"dests\":[" TO("~/One") "]},{\"dests\":[]},{\"dests\":[" TO("/media/none") "," TO("~/Two/deep") "]}]");
    dir("/h9/One/LordOS-Backups");
    CHECK(ask("/h9", "/One") == SHF_PROTECTED && ask("/h9", "/Two") == SHF_PROTECTED && ask("/h9", "/Two/deep") == SHF_PROTECTED && ask("/h9", "/Two/deep/LordOS-Backups/pc-ana~9b1d22f7") == SHF_PROTECTED);
    CHECK(ask("/h9", "/Two/Beside") == SHF_OK && ask("/h9", "/Three") == SHF_OK && ask("/h9", "/Far") == SHF_OK && ask("/h9", "/Photos") == SHF_OK);
    JOBS("1", "[{\"dests\":[" TO("~/Three") "]}]");
    CHECK(ask("/h9", "/Far") == SHF_PROTECTED && ask("/h9", "/Far/x") == SHF_PROTECTED && ask("/h9", "/Three") == SHF_PROTECTED && ask("/h9", "/Two") == SHF_OK);      /* where a link in it leads */
    /* a newer LordOS's: the ones that are as here; its others have no path */
    JOBS("2", "[{\"dests\":[{\"account\":\"x\"}," TO("~/Two/deep") "]}]");
    CHECK(ask("/h9", "/Two") == SHF_PROTECTED && ask("/h9", "/Three") == SHF_OK);
    /* one that can't be understood isn't "no jobs" */
    static const char *const odd[] = { "", "{", "[]", "{}", "{\"version\":1,\"jobs\":7}", "{\"version\":1,\"jobs\":[7]}", "{\"version\":1,\"jobs\":[{}]}", "{\"version\":1,\"jobs\":[{\"dests\":[{}]}]}", "{\"version\":1,\"jobs\":[{\"dests\":[{\"path\":7}]}]}",
                                       "{\"version\":2,\"jobs\":{}}", NULL };
    for (int i = 0; odd[i]; i++) { put("/h9/.config/lordos/backup-jobs.json", odd[i]); CHECK(ask("/h9", "/Photos") == SHF_PROTECTED); }
    CHECK(!chmod(at("/h9/.config/lordos/backup-jobs.json"), 0));
    CHECK(!getuid() || ask("/h9", "/Photos") == SHF_PROTECTED);
    CHECK(!chmod(at("/h9/.config/lordos/backup-jobs.json"), 0600));
    JOBS("1", "[]");
    CHECK(ask("/h9", "/Photos") == SHF_OK && ask("/h9", "/Two") == SHF_OK);
    /* a certificate authority of a favorite of Databases: absolute, from the home, and behind a link that is in the folder */
    home_at("/h7");
    dir("/h7/.config"); dir("/h7/.config/lordos"); dir("/h7/.config/lordos/databases"); dir("/h7/Docs/links"); dir("/h7/Certs"); dir("/h7/Certs2");
    sym("../../Certs", "/h7/Docs/links/way");
    put("/h7/.config/lordos/databases/favorites.json", "{\"version\":1,\"favorites\":[{\"id\":\"a\"}," FAV("Docs/term/ca.pem") "," FAV("~/Certs2/ca.pem") "]}");
    CHECK(ask("/h7", "/Docs/term") == SHF_PROTECTED && ask("/h7", "/Docs") == SHF_PROTECTED && ask("/h7", "/Certs2") == SHF_PROTECTED);
    CHECK(ask("/h7", "/Docs/links") == SHF_OK && ask("/h7", "/Certs") == SHF_OK);
    put("/h7/.config/lordos/databases/favorites.json", "{\"version\":1,\"favorites\":[" FAV("~/Docs/links/way/ca.pem") "]}");
    CHECK(ask("/h7", "/Certs") == SHF_PROTECTED && ask("/h7", "/Docs/links") == SHF_PROTECTED && ask("/h7", "/Docs/term") == SHF_OK);
    put("/h7/.config/lordos/databases/favorites.json", "{\"version\":1,\"favorites\":[]}");
    CHECK(ask("/h7", "/Certs") == SHF_OK);
    home_at("/h5");
    dir("/h5/.config"); dir("/h5/.config/lordos");
    put("/h5/.config/lordos/settings.json", "{not json");
    CHECK(ask("/h5", "/Docs") == SHF_OK);                       /* nothing else reads a place from it either */

    CHECK(shf_open("/home/x", "/home", "x", 0, 0, &fd, NULL) == SHF_FAILED && fd < 0);      /* root's own folders: never */
    for (int i = 0; i < SHF_COUNT; i++) CHECK(*shf_word((ShFolder)i));
}

/* ---- the fuzzer: whatever a parser accepts must be something it writes back the same, and a configuration whose every
 * line is one of the known ones ---- */
static unsigned long long seed = 0x528;
static unsigned rnd(unsigned n) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return (unsigned)(seed % n); }

static int conf_lines_ok(const char *t) {
    static const char *const keys[] = { "server role", "server string", "netbios name", "disable netbios", "smb ports", "server min protocol", "server signing", "ntlm auth", "map to guest", "guest account",
        "passdb backend", "private dir", "state directory", "lock directory", "cache directory", "pid directory", "ncalrpc dir", "log file", "max log size", "log level", "enable core files", "usershare max shares",
        "load printers", "printing", "printcap name", "disable spoolss", "multicast dns register", "smb3 unix extensions", "veto files", "wide links", "follow symlinks",
        "path", "read only", "force user", "create mask", "directory mask", "smb encrypt", "guest ok", "valid users", "write list", NULL };
    for (const char *p = t; *p;) {
        const char *nl = strchr(p, '\n');
        if (!nl) return 0;
        if (nl != p && *p != '#' && *p != '[') {
            int k = 0;
            for (; keys[k]; k++) { size_t n = strlen(keys[k]); if (!strncmp(p, "   ", 3) && !strncmp(p + 3, keys[k], n) && !strncmp(p + 3 + n, " =", 2)) break; }
            if (!keys[k]) return 0;
            if (!strncmp(p + 3, "path", 4)) { int n, end = 0; if (sscanf(p, "   path = /run/lordos-fileshare/s/%d%n", &n, &end) != 1 || p + end != nl || n < 1 || n > SH_MAX) return 0; }
        } else if (*p == '[' && nl[-1] != ']') return 0;
        p = nl + 1;
    }
    return 1;
}

static void fuzz(long rounds) {
    static const char *const bits[] = { "\t", "\n", "\0", "-", ":ro", ":rw", ",", "/", "/.", "..", "[", "]", "=", "\r", "\xff", "\xe2\x80\xae", "1", "0", "1000", "ana", "bob", "recent", "older", "Photos", "/home/ana/x", "%u", "\\" };
    enum { NBITS = sizeof bits / sizeof bits[0] };
    long lists = 0, asked = 0;
    for (long r = 0; r < rounds; r++) {
        a.count = 0;
        a.older = (int)rnd(2);
        for (int i = 0, n = (int)rnd(4); i < n; i++) {
            int g = rnd(4) == 0;
            ShShare *s = &a.s[a.count++];
            memset(s, 0, sizeof *s);
            s->n = 1 + (int)rnd(33); s->uid = rnd(20) ? 1000 + rnd(3) : 999; s->ino = rnd(1000); s->rw = !g; s->guests = g;
            strcpy(s->user, "ana");
            snprintf(s->name, sizeof s->name, "S%u", rnd(20));
            snprintf(s->path, sizeof s->path, "/home/ana/%u", rnd(99));
            if (rnd(2)) { s->npeople = 1; strcpy(s->people[0].name, "bob"); s->people[0].rw = !g && rnd(2); }
        }
        size_t n = sh_format(&a, buf, sizeof buf - 64);
        for (unsigned k = rnd(5); k; k--) {
            unsigned w = rnd(3), pos = rnd((unsigned)n);
            if (w == 0) buf[pos] = (char)rnd(256);
            else if (w == 1) { unsigned i = rnd(NBITS); size_t l = strlen(bits[i]); if (!l) l = 1; memmove(buf + pos + l, buf + pos, n - pos); memcpy(buf + pos, bits[i], l); n += l; }
            else if (n > 1) { memmove(buf + pos, buf + pos + 1, n - pos - 1); n--; }
        }
        /* in memory of its exact size, so a sanitizer sees a read past it */
        char *m = malloc(n);
        memcpy(m, buf, n);
        if (!sh_parse(m, n, &b)) {
            lists++;
            size_t w = sh_format(&b, buf2, sizeof buf2);
            if (w != n || memcmp(buf2, m, n)) { bad++; printf("FAIL fuzz %ld: read and written back differently\n", r); free(m); return; }
            if (!sh_smbconf(&b, buf2, sizeof buf2) || !conf_lines_ok(buf2)) { bad++; printf("FAIL fuzz %ld: a strange smb.conf\n%s", r, buf2); free(m); return; }
        } else if (b.count) { bad++; printf("FAIL fuzz %ld: refused, but the list isn't empty\n", r); free(m); return; }
        free(m);
        /* an action's argument */
        char arg[256], *f[6];
        size_t al = 0;
        for (unsigned k = 1 + rnd(12); k; k--) { unsigned i = rnd(NBITS); size_t l = strlen(bits[i]); if (!l) l = 1; if (al + l < sizeof arg - 1) { memcpy(arg + al, bits[i], l); al += l; } }
        if (rnd(3) == 0) al = (size_t)snprintf(arg, sizeof arg, "set\nP%c\n/home/ana/P\nr%c\nbob:r%c\n%c", (int)('a' + rnd(30)), rnd(9) ? 'o' : 'x', rnd(2) ? 'o' : 'w', (int)('0' + rnd(3)));
        char *am = malloc(al + 1);
        memcpy(am, arg, al);
        if (!sh_lines(am, al, f, 6) && !sh_folder_args(f + 1, "ana", &one)) {
            asked++;
            if (!sh_name_ok(one.name) || !sh_path_ok(one.path) || (one.guests && one.rw)) { bad++; printf("FAIL fuzz %ld: argument\n", r); free(am); return; }
        }
        free(am);
    }
    checks++;
    if (rounds > 1000 && (lists < rounds / 20 || asked < rounds / 50)) { bad++; printf("FAIL the fuzzer hardly reaches the accepted side (%ld and %ld of %ld)\n", lists, asked, rounds); }
}

int main(int argc, char **argv) {
    names();
    args();
    conf();
    if (scratch()) { bad++; printf("FAIL no scratch folder of this user's in /tmp\n"); }
    else { file(); folders(); vaults(); safes(); served(); bound(); leftovers(); }
    fuzz(argc > 1 ? atol(argv[1]) : 40000);
    printf("fileshare: %d checks passed, %d failed\n", checks - bad, bad);
    return bad != 0;
}
