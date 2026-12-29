/* safe_list_test.c — what lord-server knows of open safes without root (src/safe/safelist.c), what it keeps of each one
 * (safeconf.c) and what the log hides (safehide.h), over folders made here in place of /sys and /proc. */
#include "bgsave.h"
#include "safe/safeconf.h"
#include "sec/json.h"
#include "safe/safehide.h"
#include "safe/safelist.h"

#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

static int fails, total;
#define check(ok, ...) do { total++; if (!(ok)) { fails++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)

static char saved[1 << 20], root[256];
void bgsave_flush(const char *dst) { (void)dst; }
int bgsave_put(const char *dst, const char *tmp, const char *data, size_t len, unsigned flags) {
    check(strstr(dst, "/.config/lordos/safes.json") && !strcmp(tmp + strlen(tmp) - 4, ".tmp") && (flags & BGS_PRIVATE), "%s", dst);
    snprintf(saved, sizeof saved, "%.*s", (int)len, data);
    int fd = open(dst, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0 || write(fd, data, len) != (ssize_t)len) abort();
    return close(fd);
}

static void put(const char *text, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void put(const char *text, const char *fmt, ...) {
    char p[1024];
    int n = snprintf(p, sizeof p, "%s", root);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(p + n, sizeof p - (size_t)n, fmt, ap);
    va_end(ap);
    for (char *s = p + n + 1; (s = strchr(s, '/')); s++) { *s = 0; mkdir(p, 0700); *s = '/'; }
    if (!text) { mkdir(p, 0700); return; }
    FILE *f = fopen(p, "w");
    if (!f) abort();
    fputs(text, f);
    fclose(f);
}

int fsops_drop(const char *p) { return rmdir(p); }      /* (fsops.c's own is tried in fsops_test.c) */
static int remote(const char *p) { return strstr(p, "/docs") != NULL; }

int main(void) {
    snprintf(root, sizeof root, "/var/tmp/lordos-safelist-XXXXXX");              /* a disk with a number of its own, which /tmp may not be */
    if (!mkdtemp(root)) return 1;
    char sys[300], proc[300], u[160], real[600];
    snprintf(sys, sizeof sys, "%s/sys", root);
    snprintf(proc, sizeof proc, "%s/proc", root);
    safelist_sys = sys; safelist_proc = proc;
    snprintf(real, sizeof real, "%s/run", root);
    setenv("XDG_RUNTIME_DIR", real, 1);
    put(NULL, "/run/lordos");
    put(NULL, "/sys/block");
    SafeOpen *o = calloc(16, sizeof *o);
    check(safelist(o, 16) == 0, "none");
    safelist_refresh();
    check(!safelist_was_open(), "none has been open");
    /* dm-0: mine and open. dm-1: another person's. dm-2: a disk of something else. dm-3: mine, unmounted and held */
    snprintf(u, sizeof u, "LORDSAFE-%u-8.1.4242\n", getuid());
    put(u, "/sys/block/dm-0/dm/uuid"); put("254:0\n", "/sys/block/dm-0/dev"); put(NULL, "/sys/block/dm-0/slaves/loop7");
    put("/home/ana/My papers.safe\n", "/sys/block/loop7/loop/backing_file");
    snprintf(u, sizeof u, "LORDSAFE-%u-8.1.4243\n", getuid() + 1);
    put(u, "/sys/block/dm-1/dm/uuid"); put("254:1\n", "/sys/block/dm-1/dev");
    put("CRYPT-LUKS2-0011\n", "/sys/block/dm-2/dm/uuid"); put("254:2\n", "/sys/block/dm-2/dev");
    snprintf(u, sizeof u, "LORDSAFE-%u-8.1.4244\n", getuid());
    put(u, "/sys/block/dm-3/dm/uuid"); put("254:3\n", "/sys/block/dm-3/dev"); put(NULL, "/sys/block/dm-3/slaves/loop8");
    /* dm-4: mine, closed for certain at a sign-out while a program had a file open: no disk below it, so no key. Not an open safe */
    snprintf(u, sizeof u, "LORDSAFE-%u-8.1.4245+1\n", getuid());
    put(u, "/sys/block/dm-4/dm/uuid"); put("254:4\n", "/sys/block/dm-4/dev"); put(NULL, "/sys/block/dm-4/slaves");
    snprintf(u, sizeof u, "LORDSAFE-%u-8.1.4244\n", getuid());
    put(u, "/sys/block/sda/dm/uuid");
    put("8:1\n", "/sys/block/sda/dev");
    char mi[2048];
    snprintf(mi, sizeof mi, "22 1 8:1 / / rw - ext4 /dev/sda1 rw\n50 22 254:0 / /media/ana/My\\040papers rw,nosuid,nodev - ext4 /dev/dm-0 rw\n"
             "51 22 8:17 / /media/ana/USB rw - vfat /dev/sdb1 rw\n52 22 254:2 / /media/ana/Other rw - ext4 /dev/dm-2 rw\n");
    put(mi, "/proc/self/mountinfo");
    put("254:0", "/sys/dev/block/254:0/dev");
    snprintf(u, sizeof u, "LORDSAFE-%u-8.1.4242\n", getuid());
    put(u, "/sys/dev/block/254:0/dm/uuid");
    put("CRYPT-LUKS2-0011\n", "/sys/dev/block/254:2/dm/uuid");
    int n = safelist(o, 16), a = -1, b = -1;
    for (int i = 0; i < n; i++) { if (o[i].id.ino == 4242) a = i; if (o[i].id.ino == 4244) b = i; }
    check(n == 2 && a >= 0 && b >= 0, "%d", n);
    if (a >= 0) check(!strcmp(o[a].file, "/home/ana/My papers.safe") && !strcmp(o[a].mount, "/media/ana/My papers") && o[a].maj == 254, "%s %s", o[a].file, o[a].mount);
    if (b >= 0) check(!o[b].mount[0], "held");
    SafeId id = { 8, 1, 4242 };
    check(safelist_find(&id, NULL) == 1, "found");
    id.ino = 4243;
    check(safelist_find(&id, NULL) == 0, "another person's isn't");
    {
        /* how much is free: asked only of a safe's own disk, and by the mount that was reached, not by its name */
        char l[200], fake[900];
        int fd = open(root, O_PATH | O_CLOEXEC), id = -1;
        snprintf(l, sizeof l, "/proc/self/fdinfo/%d", fd);
        FILE *f = fopen(l, "r");
        while (f && fgets(l, sizeof l, f) && sscanf(l, "mnt_id: %d", &id) != 1) {}
        if (f) fclose(f);
        close(fd);
        struct statvfs v = { 0 };
        snprintf(fake, sizeof fake, "%d 1 254:0 / %s rw - ext4 /dev/dm-0 rw\n%d 1 0:99 / %s rw - fuse x rw\n", id, root, id + 100000, root);
        put(fake, "/proc/self/mountinfo");
        check(id > 0 && !safelist_room(root, &v) && v.f_frsize && v.f_blocks, "a safe's folder: asked");
        memset(&v, 0, sizeof v);
        snprintf(fake, sizeof fake, "%d 1 254:0 / %s rw - ext4 /dev/dm-0 rw\n%d 1 0:99 / %s rw - fuse x rw\n", id + 100000, root, id, root);
        put(fake, "/proc/self/mountinfo");
        check(safelist_room(root, &v) == -1 && !v.f_frsize, "a program's over it: not asked");
        snprintf(fake, sizeof fake, "%d 1 254:2 / %s rw - ext4 /dev/dm-2 rw\n", id, root);
        put(fake, "/proc/self/mountinfo");
        check(safelist_room(root, &v) == -1 && !v.f_frsize, "another disk's: not asked");
        put("", "/proc/self/mountinfo");
        check(safelist_room(root, &v) == -1 && safelist_room("", &v) == -1 && safelist_room("/nowhere", &v) == -1, "not known, unmounted, or not there");
        put(mi, "/proc/self/mountinfo");
    }
    put("  10 0 800 5 20 0 1200 9 0 14 14\n", "/sys/dev/block/254:0/stat");
    uint64_t io = 0;
    check(a >= 0 && !safelist_io(&o[a], &io) && io == 2000, "%llu", (unsigned long long)io);

    /* its disk was pulled out: only what the kernel says, and what can't be known is no */
    {
        SafeId on = { 8, 17, 42 }, off = { 8, 33, 42 }, none = { 0, 40, 42 };
        const char *was = safelist_sys;
        put("8:17\n", "/sys/dev/block/8:17/dev");
        check(!safelist_gone(&on) && safelist_gone(&off) && !safelist_gone(&none), "there, gone, and without a number of its own");
        put("8:33\n", "/sys/dev/block/8:33/dev");               /* another disk that was given its number */
        check(!safelist_gone(&off), "another disk with the same number: it is there");
        safelist_sys = "/nowhere"; check(!safelist_gone(&off), "nothing is known of any disk"); safelist_sys = was;
    }
    check(!safelist_inside("/media/ana/My papers/x"), "before a refresh");
    /* a safe whose file grows: one more mapping between the cipher and the loop device. It is as open as the others, for everybody who asks */
    snprintf(u, sizeof u, "LORDSAFE-%u-8.1.4246\n", getuid());
    put(u, "/sys/block/dm-6/dm/uuid"); put("254:6\n", "/sys/block/dm-6/dev"); put(NULL, "/sys/block/dm-6/slaves/dm-5");
    snprintf(u, sizeof u, "LORDSAFEIN-%u-8.1.4246\n", getuid());
    put(u, "/sys/block/dm-5/dm/uuid"); put("254:5\n", "/sys/block/dm-5/dev"); put(NULL, "/sys/block/dm-5/slaves/loop9");
    put("/home/ana/more/Grows.safe\n", "/sys/block/loop9/loop/backing_file");
    id.ino = 4246;
    SafeOpen g;
    check(safelist(o, 16) == 3 && safelist_find(&id, &g) == 1 && !strcmp(g.file, "/home/ana/more/Grows.safe") && g.maj == 254 && g.min == 6 && g.grows, "%s %u", g.file, g.min);
    safelist_refresh();
    check(safelist_holds("/home/ana/more/Grows.safe") && safelist_holds("/home/ana/more"), "Files doesn't move or delete it, nor its folder");
    id.ino = 4242; check(safelist_find(&id, &g) == 1 && !g.grows, "the other kind");
    /* its file can't be told, or what is below isn't known: open all the same, by its number */
    snprintf(real, sizeof real, "%s/sys/block/loop9/loop/backing_file", root); unlink(real);
    id.ino = 4246; check(safelist_find(&id, &g) == 1 && !g.file[0] && g.grows, "without its file");
    put("something else\n", "/sys/block/dm-5/dm/uuid");
    check(safelist_find(&id, &g) == 1 && !g.file[0], "with something else below");
    /* the inner mapping alone is nobody's open safe; and one whose key is gone has nothing below */
    snprintf(real, sizeof real, "%s/sys/block/dm-6/slaves/dm-5", root); rmdir(real);
    snprintf(u, sizeof u, "LORDSAFEIN-%u-8.1.4246\n", getuid()); put(u, "/sys/block/dm-5/dm/uuid");
    check(safelist_find(&id, NULL) == 0 && safelist(o, 16) == 2, "not open");

    safelist_refresh();
    check(safelist_inside("/media/ana/My papers/x/y") && safelist_inside("/media/ana/My papers") && !safelist_inside("/media/ana/My papers 2/x") &&
          !safelist_inside("/media/ana/USB/x") && !safelist_inside(NULL), "inside");

    check(safelist_holds("/home/ana/My papers.safe") && safelist_holds("/home/ana") && safelist_holds("/home") && !safelist_holds("/home/an") &&
          !safelist_holds("/home/ana/My papers.safe2") && !safelist_holds("/home/ana/x") && !safelist_holds("") && !safelist_holds(NULL), "an open safe's file, and the folders over it");

    /* another program renamed it since: the kernel says its new path, and its number is the same by any name */
    put("/home/ana/new/Moved.safe\n", "/sys/block/loop7/loop/backing_file");
    check(safelist_holds("/home/ana/new/Moved.safe") && safelist_holds("/home/ana/new") && !safelist_holds("/home/ana/My papers.safe"), "where it is now");
    char hard[600];
    struct stat hs;
    put("x", "/hard.safe");
    snprintf(hard, sizeof hard, "%s/hard.safe", root);
    check(!stat(hard, &hs) && !safelist_holds(hard), "a file that isn't one");
    snprintf(u, sizeof u, "LORDSAFE-%u-%u.%u.%llu\n", getuid(), major(hs.st_dev), minor(hs.st_dev), (unsigned long long)hs.st_ino);
    put(u, "/sys/block/dm-3/dm/uuid");
    check(safelist_holds(hard), "by its number");
    snprintf(u, sizeof u, "LORDSAFE-%u-8.1.4244\n", getuid());
    put(u, "/sys/block/dm-3/dm/uuid");
    put("/home/ana/My papers.safe\n", "/sys/block/loop7/loop/backing_file");

    /* known to be outside, or not: by itself, by links of every kind, open, and after it closed, with the links deleted too */
    char lk[1024], tgt[700], sub[900], ho[400], f[1000];
    snprintf(ho, sizeof ho, "%s/home", root);
    setenv("HOME", ho, 1);
    snprintf(tgt, sizeof tgt, "%s/media/ana/Safe", root);
    put(NULL, "/media/ana/Safe/Taxes"); put(NULL, "/home/docs"); put("x", "/home/docs/plain.txt"); put("x", "/media/ana/Safe/Taxes/y");
#define LINK(to, name) do { snprintf(lk, sizeof lk, "%s/home/" name, root); unlink(lk); if (symlink(to, lk)) abort(); } while (0)
#define OUT(path) (snprintf(lk, sizeof lk, "%s/home/%s", root, path), safelist_outside(lk))
    snprintf(sub, sizeof sub, "%s/Taxes", tgt);
    LINK(tgt, "link"); LINK(sub, "docs/inner"); LINK("../media/ana/Safe", "relative"); LINK("link", "chain"); LINK("loop", "loop"); LINK("docs", "d2");
    /* what the kernel says of its device: here, of the one these files are on */
    struct stat st;
    stat(tgt, &st);
    check(OUT("docs/plain.txt") && OUT("d2/plain.txt") && OUT("docs") && safelist_outside("~/docs/plain.txt") && safelist_outside("/"), "outside");
    check(!OUT("docs/none.txt") && !OUT("loop/x") && !OUT("none/../docs") && !safelist_outside("") && !safelist_outside("docs") && !safelist_outside(NULL), "not there: not known");
    if (major(st.st_dev)) {
        snprintf(u, sizeof u, "LORDSAFE-%u-8.1.4242\n", getuid());
        put(u, "/sys/dev/block/%u:%u/dm/uuid", major(st.st_dev), minor(st.st_dev));
        check(safelist_dev(st.st_dev) && !OUT("link/Taxes/y") && !OUT("docs/inner/y") && !OUT("relative/Taxes/y") && !OUT("chain/Taxes") && !OUT("docs/plain.txt"), "on a safe's disk, by any way");
        /* which safe a path is in, by any link: here the open one has the device these files are on */
        char mo[1024], dv[32];
        snprintf(dv, sizeof dv, "%u:%u\n", major(st.st_dev), minor(st.st_dev));
        put(dv, "/sys/block/dm-0/dev");
        snprintf(mi, sizeof mi, "50 22 %u:%u / %s rw,nosuid,nodev - ext4 /dev/dm-0 rw\n", major(st.st_dev), minor(st.st_dev), tgt);
        put(mi, "/proc/self/mountinfo");
#define MOF(p_) (snprintf(lk, sizeof lk, "%s/home/%s", root, p_), safelist_mount_of(lk, mo, sizeof mo))
        check(MOF("link/Taxes/y") && !strcmp(mo, tgt) && MOF("docs/inner/y") && !strcmp(mo, tgt) && MOF("chain/Taxes") && !strcmp(mo, tgt), "the safe it is in: %s", mo);
        check(!MOF("link/none") && !mo[0] && !safelist_mount_of("relative", mo, sizeof mo) && !safelist_mount_of(NULL, mo, sizeof mo), "nothing there");
        /* the folder in it for what is looked at inside its archives: the one that was opened, never one that a link leads to */
        char ar[1100], seen[1200], evil[1100], p1[1200];
        snprintf(ar, sizeof ar, "%s/docs.zip", tgt); put("x", "/media/ana/Safe/docs.zip");
        snprintf(evil, sizeof evil, "%s/home/evil", root); put(NULL, "/home/evil");
        snprintf(p1, sizeof p1, "%s/.lordos-archives", tgt);
        int sfd = safelist_seen_dir(ar, "5c76582", seen, sizeof seen);
        struct stat a1, b1;
        check(sfd >= 0 && !strncmp(seen, p1, strlen(p1)) && !fstat(sfd, &a1) && !stat(seen, &b1) && a1.st_ino == b1.st_ino, "made in the safe: %d %s", sfd, seen);
        if (sfd >= 0) close(sfd);
        snprintf(lk, sizeof lk, "%s/home/link/docs.zip", root);
        check((sfd = safelist_seen_dir(lk, "5c76582", seen, sizeof seen)) >= 0 && !strncmp(seen, p1, strlen(p1)), "by a link to the archive: the same place"); if (sfd >= 0) close(sfd);
        char h1[1300]; snprintf(h1, sizeof h1, "%s/5c76582", p1);
        rmdir(h1); check(!symlink(evil, h1) && safelist_seen_dir(ar, "5c76582", seen, sizeof seen) < 0 && !seen[0], "its own folder is a link out");
        unlink(h1); rmdir(p1);
        check(!symlink(evil, p1) && safelist_seen_dir(ar, "5c76582", seen, sizeof seen) < 0, ".lordos-archives is a link out");
        snprintf(h1, sizeof h1, "%s/5c76582", evil); check(access(h1, F_OK), "and nothing was made there");
        check(!safelist_seen_clear(tgt) && lstat(p1, &a1) && !access(evil, F_OK), "at opening the link goes, and not what it leads to");
        put("x", "/media/ana/Safe/.lordos-archives"); check(safelist_seen_dir(ar, "5c76582", seen, sizeof seen) < 0 && !safelist_seen_clear(tgt) && lstat(p1, &a1), "a file with that name");
        check((sfd = safelist_seen_dir(ar, "5c76582", seen, sizeof seen)) >= 0, "and then it can be made"); if (sfd >= 0) close(sfd);
        unlink(ar); rmdir(h1); snprintf(h1, sizeof h1, "%s/5c76582", p1); rmdir(h1); rmdir(p1); rmdir(evil);
        put("x", "/media/ana/Safe/docs.zip");
        static const char *const badn[] = { "", ".", "..", "a/b", "../x", "ABC", "5c76582x", "123456789", NULL };
        for (int i = 0; badn[i]; i++) check(safelist_seen_dir(ar, badn[i], seen, sizeof seen) < 0, "a name: %s", badn[i]);
        put("254:0\n", "/sys/block/dm-0/dev");
        check(!MOF("link/Taxes/y") && !mo[0], "on another disk");
        check(safelist_seen_dir(ar, "5c76582", seen, sizeof seen) < 0, "an archive that isn't in a safe");
        unlink(ar);
        put("LVM-xyz\n", "/sys/dev/block/%u:%u/dm/uuid", major(st.st_dev), minor(st.st_dev));
        check(!safelist_dev(st.st_dev) && OUT("link/Taxes/y"), "another disk");
    }
    snprintf(f, sizeof f, "%s/y", sub); unlink(f); rmdir(sub); rmdir(tgt);
    check(!OUT("link/Taxes/y") && !OUT("docs/inner/y") && !OUT("relative") && !OUT("chain/Taxes"), "closed: the links lead nowhere");
    snprintf(f, sizeof f, "%s/home/link", root); unlink(f);
    check(!OUT("link/Taxes/y"), "and deleted");
    safelist_remote = remote;
    check(!OUT("docs/plain.txt"), "a network or cloud folder isn't touched: not known");
    safelist_remote = NULL;
    snprintf(f, sizeof f, "%s/run/lordos/" SAFEHIDE_FLAG, root);
    check(safelist_was_open() && !access(f, F_OK), "that one was open is for the whole session, and the log is told");

    /* the log, once a safe has been open */
    static const char *const lines[][2] = {
        { "js: can't open /media/ana/My papers/Divorce 2026.odt: No such file", "js: can't open /media/*" }, { "by a link: /home/ana/link/Divorce 2026.odt gone", "by a link: /home/ana/*" },
        { "theme /home/ana/.local/share/lordos/themes/x and /home/ana/.config/lordos/a", NULL }, { "theme /home/ana/.config/lordos/a and ~/Documents/x", "theme /home/ana/.config/lordos/a and ~/*" },
        { "/run/media/ana/x", "/run/media/*" }, { "x /mnt/y/z", "x /mnt/*" }, { "/home/bruno/x and /home/ana2/x", NULL }, { "in /home/ana and /media/ .", NULL }, { "nothing", NULL }, { "", NULL }, { "/home/ana/a", "/home/ana/*" },
        { "/home/ana/Documents/a /media/ana/b", "/home/ana/*" } };
    for (size_t i = 0; i < sizeof lines / sizeof *lines; i++) {
        char t[512];
        snprintf(t, sizeof t, "%s", lines[i][0]);
        size_t l = safehide(t, strlen(t), "/home/ana");
        check(!strcmp(t, lines[i][1] ? lines[i][1] : lines[i][0]) && l == strlen(t), "%s -> %s", lines[i][0], t);
    }

    /* what is kept of each one */
    put(NULL, "/home/.config/lordos");
    snprintf(real, sizeof real, "%s/home", root);
    safeconf_load(real);
    const char *id1 = "0123abcd-0000-4000-8000-0123456789ab";
    const SafeConf *c = safeconf_get(id1);
    check(c->sleep && !c->lock && !c->idle && !c->kept, "at first: closes when the computer sleeps");
    SafeConf v = *c;
    v.lock = 1; v.sleep = 0; v.idle = 15; v.kept = 1;
    snprintf(v.way[3].label, sizeof v.way[3].label, "Ana's \"key\"\n");
    v.way[3].added = 1790000000123.0;
    safeconf_set(&v);
    check(strstr(saved, "\\\"key\\\"\\u000a") && !strchr(strstr(saved, "Ana"), '\t'), "%s", saved);
    safeconf_load(real);
    c = safeconf_get(id1);
    check(!c->sleep && c->lock && c->idle == 15 && c->kept && !strcmp(c->way[3].label, v.way[3].label) && c->way[3].added == v.way[3].added, "read back: %s", saved);
    put("{\"x\":{},\"0123abcd-0000-4000-8000-0123456789ab\":{\"idle\":7,\"ways\":{\"99\":{\"label\":\"x\"},\"-1\":{}}},\"0123abcd-0000-4000-8000-0123456789a\":{\"lock\":true}}", "/home/.config/lordos/safes.json");
    safeconf_load(real);
    check(safeconf_get(id1)->idle == 0 && safeconf_get(id1)->sleep, "what isn't one of the choices is the usual one");
    {
        SafeConf x;
        char l[64], longest[80];
        memset(&x, 0, sizeof x);
        safeconf_newname(&x, "YubiKey 5C NFC", l);
        check(!strcmp(l, "YubiKey 5C NFC"), "the first of a model: %s", l);
        snprintf(x.way[0].label, sizeof x.way[0].label, "%s", l);
        safeconf_newname(&x, "YubiKey 5C NFC", l);
        check(!strcmp(l, "YubiKey 5C NFC (2)"), "the second: %s", l);
        snprintf(x.way[4].label, sizeof x.way[4].label, "%s", l);
        safeconf_newname(&x, "YubiKey 5C NFC", l);
        check(!strcmp(l, "YubiKey 5C NFC (3)"), "the third: %s", l);
        memset(&x.way[0], 0, sizeof x.way[0]);
        safeconf_newname(&x, "YubiKey 5C NFC", l);
        check(!strcmp(l, "YubiKey 5C NFC"), "a name that is free again: %s", l);
        memset(longest, 'a', 53);
        strcpy(longest + 53, "\xc3\xb1zzzzzz");
        safeconf_newname(&x, longest, l);
        check(strlen(l) == 53, "cut between letters: %s", l);
    }
    /* a file planted by a program of theirs: every way there can be, names that grow six times when they are written, and dates of 300 digits
     * (the scan's F4). It is written again without a byte past the end (build/safe-list-test has the address sanitizer) */
    for (int k = 0; k < 4; k++) {
        static const char *const num[] = { "1e308", "-1e308", "1e15", "12345" };
        char *big = malloc(1 << 20);
        size_t o_ = (size_t)sprintf(big, "{\"%s\":{\"sleep\":true,\"ways\":{", id1);
        for (int w = 0; w < SAFECONF_WAYS; w++) {
            o_ += (size_t)sprintf(big + o_, "%s\"%d\":{\"label\":\"", w ? "," : "", w);
            for (int c_ = 0; c_ < 63; c_++) o_ += (size_t)sprintf(big + o_, "\\u0001");
            o_ += (size_t)sprintf(big + o_, "\",\"added\":%s}", num[k]);
        }
        sprintf(big + o_, "}}}");
        put(big, "/home/.config/lordos/safes.json");
        free(big);
        safeconf_load(real);
        SafeConf x = *safeconf_get(id1);
        check(x.way[31].added == (k == 3 ? 12345 : 0), "a date that can't be is none: %g", x.way[31].added);
        for (int w = 0; w < SAFECONF_WAYS; w++) if (k < 3) x.way[w].added = k ? -1e308 : 1e308;      /* and from inside too */
        x.lock = 1;
        saved[0] = 0;
        safeconf_set(&x);
        JDoc d_;
        size_t l_ = strlen(saved);
        if (l_) { check(!json_parse(saved, l_, &d_, NULL, 0) && strstr(saved, "\"lock\":true") && saved[l_ - 2] == '}', "what is written is whole"); json_free(&d_); }
        else check(k != 3, "nothing was written");
    }
    put("not json", "/home/.config/lordos/safes.json");
    safeconf_load(real);
    check(safeconf_get(id1)->sleep, "a broken file");
    for (int i = 0; i < SAFECONF_MAX + 3; i++) { SafeConf x = *safeconf_get("0123abcd-0000-4000-8000-000000000000"); snprintf(x.uuid, sizeof x.uuid, "0123abcd-0000-4000-8000-%012d", i); x.idle = 5; safeconf_set(&x); }
    check(safeconf_get("0123abcd-0000-4000-8000-000000000002")->idle == 0 && safeconf_get("0123abcd-0000-4000-8000-000000000003")->idle == 5, "the oldest is forgotten");
    check(!safeconf_uuid_ok("../../../../../../../../etc/passwd----") && safeconf_uuid_ok(id1), "ids");

    free(o);
    char cmd[400];
    snprintf(cmd, sizeof cmd, "find '%s' -depth -delete", root);
    if (system(cmd)) { /* a leftover in /tmp */ }
    printf("safe-list-test: %d checks, %d failed\n", total, fails);
    return fails != 0;
}
