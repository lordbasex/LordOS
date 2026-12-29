/* macwifi_act_test.c — the root action mac-wifi-driver (src/pkg/pkg.c pkg_act_mac_wifi) in a made-up system: a Mac's /sys,
 * the packages the ISO brings, Debian's index, dpkg's folders and a dpkg that only writes down what it is asked. The code
 * is the real one, included here with PKG_SYS standing for "/"; the downloads, the kernel's name and the disk's free space
 * are the only other things made up. Nothing outside the test's own folder is read or written and no module is loaded.
 *   build/macwifi-act-test          (make test; from server/) */
#include "hw/macwifi.h"
#include "pkg/idx.h"
#include "pkg/pin.h"
#include "pkg/status.h"
#include "pkg/http.h"
#include "pkg/crypto.h"
#include "pkg/efifallback.h"

#include <sys/types.h>
#define PKG_SYS "sys0"
static uid_t test_root;
#define PKG_ROOT_UID test_root
#undef PKG_DIR
#define PKG_DIR PKG_SYS "/var/lib/lordos/pkg"
#undef PKG_CACHE
#define PKG_CACHE PKG_SYS "/var/cache/lordos/pkg"
#undef DPKG_STATUS
#define DPKG_STATUS PKG_SYS "/var/lib/dpkg/status"
#undef EFIFB_ESP
#define EFIFB_ESP PKG_SYS "/boot/efi"
#include <sys/statvfs.h>
#include <sys/utsname.h>
#define fetch_batch(i, n, cb, ud) ((void)(cb), test_fetch(i, n))
#define uname(u) test_uname(u)
#define statvfs(p, v) test_statvfs(p, v)
static int test_fetch(FetchItem *it, int n);
static int test_uname(struct utsname *u);
static int test_statvfs(const char *p, struct statvfs *v);
#include "pkg/pkg.c"
#undef uname
#undef statvfs
#undef fetch_batch

#include <ftw.h>
#include <stdarg.h>

#define K "6.12.122+deb13-amd64"
#define NEWER "6.12.140+deb13-amd64"
#define OTHER "6.12.100+deb13-amd64"
#define JOURNAL PKG_DIR "/mac-wifi.new"
static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("  FAIL "); printf(__VA_ARGS__); printf("\n    said: %s\n    ran: %s\n    dpkg: %s\n", said, ran, slurp(PKG_SYS "/dpkg.log")); } } while (0)

static char said[8192], ran[2048];
static int driver_wakes;                /* modprobe wl binds the card */
void admin_say(const char *kind, const char *fmt, ...) {
    char l[2100];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(l, sizeof l, fmt, ap);
    va_end(ap);
    if (strcmp(kind, "OK") && strcmp(kind, "ERR")) return;
    size_t n = strlen(said);
    snprintf(said + n, sizeof said - n, "%s %s\n", kind, l);
}
void admin_event(const char *fmt, ...) { (void)fmt; }
static void made_up_try(const char *k);
int admin_run_quiet(const char *const argv[]) {
    for (int i = 0; argv[i]; i++) { size_t n = strlen(ran); snprintf(ran + n, sizeof ran - n, "%s%s", argv[i], argv[i + 1] ? " " : "|"); }
    if (!strcmp(argv[0], "/usr/lib/lordos/dkms-try")) made_up_try(argv[1]);
    if (driver_wakes && !strcmp(argv[1], "wl") && symlink("../wl", PKG_SYS "/sys/bus/pci/devices/0000:03:00.0/driver")) fails++;
    return 0;
}

static const char *kernel = K;
static int test_uname(struct utsname *u) { memset(u, 0, sizeof *u); snprintf(u->release, sizeof u->release, "%s", kernel); return 0; }
static uint64_t room_mb = 5000;
static int test_statvfs(const char *p, struct statvfs *v) { (void)p; memset(v, 0, sizeof *v); v->f_frsize = 4096; v->f_bavail = (room_mb << 20) / 4096; return 0; }

/* ---- files ---- */

static const char *slurp(const char *p) {
    static char b[4][16384];
    static int i;
    char *o = b[i++ & 3];
    FILE *f = fopen(p, "r");
    size_t n = f ? fread(o, 1, sizeof b[0] - 1, f) : 0;
    if (f) fclose(f);
    o[n] = 0;
    return o;
}
static void put(const char *p, const char *text) {
    char d[600];
    snprintf(d, sizeof d, "%s", p);
    char *s = strrchr(d, '/');
    *s = 0;
    mkdirs(d, 0755);
    FILE *f = fopen(p, "w");
    if (!f) { perror(p); exit(2); }
    fputs(text, f);
    fclose(f);
}
/* a folder of the test's and what is in it, without following links; never called with an absolute path but the test's own */
static int gone_one(const char *p, const struct stat *st, int t, struct FTW *w) { (void)st; (void)t; (void)w; return remove(p); }
static void gone(const char *p) { nftw(p, gone_one, 16, FTW_DEPTH | FTW_PHYS); }
static int count(const char *pattern) {
    glob_t g;
    int n = glob(pattern, GLOB_NOSORT, NULL, &g) ? 0 : (int)g.gl_pathc;
    globfree(&g);
    return n;
}

/* ---- packages ---- */

typedef struct { const char *name, *ver, *dep; } P;
static const char *body(const P *p) {
    static char b[200];
    snprintf(b, sizeof b, "deb %s %s\n", p->name, p->ver);
    return b;
}
static void sha_hex(const char *t, char *out) {
    Sha256 s;
    uint8_t h[32];
    sha256_init(&s);
    sha256_update(&s, t, strlen(t));
    sha256_final(&s, h);
    for (int i = 0; i < 32; i++) sprintf(out + 2 * i, "%02x", h[i]);
}
/* the text of a Packages file; the .debs too when dir isn't NULL */
static char *packages(const P *p, int n, const char *dir) {
    static char o[16384];
    size_t k = 0;
    o[0] = 0;
    for (int i = 0; i < n; i++) {
        char h[65], f[400];
        sha_hex(body(&p[i]), h);
        k += (size_t)snprintf(o + k, sizeof o - k, "Package: %s\nVersion: %s\nArchitecture: amd64\nDepends: %s\nFilename: ./%s_%s_amd64.deb\nSize: %zu\nSHA256: %s\nDescription: d\n\n",
                              p[i].name, p[i].ver, p[i].dep, p[i].name, p[i].ver, strlen(body(&p[i])), h);
        if (dir) { snprintf(f, sizeof f, "%s/%s_%s_amd64.deb", dir, p[i].name, p[i].ver); put(f, body(&p[i])); }
    }
    return o;
}
static const P all[] = {
    { MACWIFI_PKG, "6.30.223.271-26", "dkms" }, { "dkms", "3.2.2-1", "gcc, libx (>= 2)" }, { "gcc", "14.2-1", "libx" }, { "libx", "2.0-1", "base" },
    { "linux-headers-" K, "6.12.122-1", "base" }, { "linux-headers-amd64", "6.12.122-1", "linux-headers-" K },
};
#define NALL ((int)(sizeof all / sizeof *all))
static void store(const P *p, int n) { mkdirs(PKG_SYS MACWIFI_STORE, 0755); put(PKG_SYS MACWIFI_STORE "/Packages", packages(p, n, PKG_SYS MACWIFI_STORE)); }
static int debian_prio = 500;           /* 1000: the person's own pin, with which APT goes back to an older version */
static void debian(const P *p, int n) {
    char err[200];
    IdxBuilder *b = idxb_new();
    int s = idxb_source(b, "http://deb.test/debian", "trixie", "main", "trixie", "Debian", "Debian", 0, 0, debian_prio);
    const char *t = packages(p, n, NULL);
    idxb_packages(b, s, t, strlen(t), "amd64");
    if (idxb_write(b, PKG_DIR, "amd64", err, sizeof err)) { printf("index: %s\n", err); exit(2); }
    idxb_free(b);
}

/* what is installed, in dpkg's status and its info folder */
static void installed(const P *p, int n) {
    char t[8192] = "", f[300];
    size_t k = 0;
    for (int i = 0; i < n; i++) {
        k += (size_t)snprintf(t + k, sizeof t - k, "Package: %s\nStatus: install ok installed\nVersion: %s\nArchitecture: amd64\nDepends: %s\nDescription: d\n\n", p[i].name, p[i].ver, p[i].dep);
        snprintf(f, sizeof f, PKG_SYS "/var/lib/dpkg/info/%s.list", p[i].name);
        put(f, "/.\n");
    }
    put(DPKG_STATUS, t);
}
static const P base[] = { { "base", "1", "" }, { "lordos", "0.8.10.6", "base" } };
static const P oldx[] = { { "base", "1", "" }, { "lordos", "0.8.10.6", "base" }, { "libx", "1.0-1", "base" } };

static int fetches;
static enum { NET_OK, NET_NONE, NET_404, NET_WRONG } net;
static int test_fetch(FetchItem *it, int n) {
    int good = 0;
    for (int i = 0; i < n; i++) {
        fetches++;
        const char *b = strrchr(it[i].url, '/') + 1;
        it[i].status = 0;
        if (net == NET_NONE) { snprintf(it[i].err, sizeof it[i].err, "pkg.http.hostNotFound host=deb.test"); continue; }
        if (net == NET_404) { it[i].status = 404; snprintf(it[i].err, sizeof it[i].err, "pkg.http.status status=404"); continue; }
        for (int j = 0; j < NALL; j++) {
            char f[200], t[200];
            snprintf(f, sizeof f, "%s_%s_amd64.deb", all[j].name, all[j].ver);
            if (strcmp(f, b)) continue;
            snprintf(t, sizeof t, "%s", body(&all[j]));
            if (net == NET_WRONG) t[0] = 'D';
            put(it[i].dest, t);
            Sha256 s;
            sha256_init(&s);
            sha256_update(&s, t, strlen(t));
            sha256_final(&s, it[i].sha256);
            it[i].size = strlen(t);
            it[i].status = 200;
            good++;
        }
    }
    return good;
}

/* dpkg, made up. <system>/mode says how the driver's build goes:
 *   ok; refused, cut (dkms-try's two notes); silent (no module and no note); fails; full (dpkg says the disk is full);
 *   busy (refused, and the lock can't be taken again afterwards); stuck (refused, and it doesn't purge); power (a power cut
 *   when dkms, gcc and the driver are unpacked: the action and dpkg end at once); hook (the headers' own hook tried it and left its note) */
static const char fake_dpkg[] =
    "#!/bin/sh\nset -u\nR=${0%/usr/bin/dpkg}; I=$R/var/lib/dpkg/info; S=$R/var/lib/dpkg/status; M=$(cat $R/mode); echo \"${0##*/} $*\" >> $R/dpkg.log; rc=0\n"
    "N=$R/var/lib/lordos/dkms; W=$R/lib/modules/" K "/updates/dkms; what=\n"
    "drop() { awk -v p=\"$1\" 'BEGIN { RS = \"\"; ORS = \"\\n\\n\" } $2 != p' $S > $S.n; mv $S.n $S; }\n"
    "[ ! -e $R/journal.log ] && [ -e $R/var/lib/lordos/pkg/mac-wifi.new ] && cp $R/var/lib/lordos/pkg/mac-wifi.new $R/journal.log\n"
    /* what was being unpacked when the power went: dpkg takes neither it nor what it needs out, unless told so */
    "case \"$*\" in *--force-remove-reinstreq*) ;; *--purge*) ! grep -q ' reinstreq ' $S || exit 1;; esac\n"
    "for a in \"$@\"; do case \"$a\" in --purge|--remove|--install|--configure) what=$a; continue;; -*) continue;; esac\n"
    "  case $what in\n"
    "  --install) b=${a##*/}; p=${b%%_*}; v=${b#*_}; [ \"$(head -c 4 \"$a\")\" = 'deb ' ] || echo \"BAD FILE $b\" >> $R/dpkg.log; echo '/.' > $I/$p.list\n"
    "    drop $p; printf 'Package: %s\\nStatus: install ok unpacked\\nVersion: %s\\nArchitecture: amd64\\nDescription: d\\n\\n' $p ${v%_*} >> $S\n"
    "    case $p in linux-headers-[0-9]*) mkdir -p $R/lib/modules/${p#linux-headers-}/build; echo > $R/lib/modules/${p#linux-headers-}/build/Makefile\n"
    "      [ $M != hook ] || echo '6.30.223.271-26 again' > $N/broadcom-sta--6.30.223.271--" K ";; esac\n"
    "    [ $p = " MACWIFI_PKG " ] || continue\n"
    "    [ $M != power ] || { sed -i \"/^Package: $p\\$/{n;s/ok unpacked/reinstreq half-installed/}\" $S; kill -9 $PPID; exit 1; }\n"
    "    for n in $N/broadcom-sta--*; do [ -e \"$n\" ] || continue; echo \"${n##*/}\" >> $R/notes.log; unlink \"$n\"; done\n"
    "    case $M in ok) mkdir -p $W; echo ko > $W/wl.ko.xz;;\n"
    "    refused|busy|stuck) echo '6.30.223.271-26 build' > $N/broadcom-sta--6.30.223.271--" K ";;\n"
    "    cut) echo '6.30.223.271-26 again' > $N/broadcom-sta--6.30.223.271--" K ";;\n"
    "    fails) rc=1;; full) echo \"cp: error writing 'x': No space left on device\"; rc=1;; esac\n"
    "    [ $M != busy ] || { unlink $R/var/lib/dpkg/lock-frontend; mkdir $R/var/lib/dpkg/lock-frontend; };;\n"
    "  --purge|--remove) [ $M = stuck ] || { drop $a; unlink $I/$a.list; };; esac\ndone\n"
    "[ $rc != 0 ] || sed -i 's/ok unpacked$/ok installed/' $S\nexit $rc\n";

static void mode(const char *m) { put(PKG_SYS "/mode", m); }
/* /usr/lib/lordos/dkms-try <kernel>, run by the action itself: the same modes; loses: another kernel's module goes meanwhile */
static void made_up_try(const char *k) {
    char f[300], held[8];
    const char *m = slurp(PKG_SYS "/mode");
    CHECK(count(MACWIFI_NOTES "/broadcom-sta--*--" K) == 0, "dkms-try would find this kernel's note, and leave it");
    int fd = open(PKG_SYS "/var/lib/dpkg/lock-frontend", O_RDWR);
    struct flock fl = { .l_type = F_WRLCK, .l_whence = SEEK_SET };
    pid_t c = fork();
    if (!c) _exit(fd >= 0 && fcntl(fd, F_SETLK, &fl) ? 0 : 1);         /* another process can't take it now */
    int st = 0;
    waitpid(c, &st, 0);
    snprintf(held, sizeof held, "%d", WEXITSTATUS(st));
    CHECK(fd >= 0 && !strcmp(held, "0"), "dkms-try runs with dpkg's lock held");
    if (fd >= 0) close(fd);
    if (!strcmp(m, "ok") || !strcmp(m, "nohook")) { snprintf(f, sizeof f, PKG_SYS "/lib/modules/%s/updates/dkms/wl.ko.xz", k); put(f, "ko"); }
    else { snprintf(f, sizeof f, MACWIFI_NOTES "/broadcom-sta--6.30.223.271--%s", k); put(f, !strcmp(m, "refused") ? "6.30.223.271-26 build\n" : "6.30.223.271-26 again\n1 0.8.10.6\n"); }
    if (!strcmp(m, "loses")) unlink(PKG_SYS "/lib/modules/" OTHER "/updates/dkms/wl.ko.xz");
}

/* a fresh system: a MacBookPro8,2 with its card, the list, Debian's store and nothing of the driver */
static void fresh(void) {
    pin_root = PKG_SYS;                 /* never the machine's own /etc/apt/preferences */
    gone(PKG_SYS);
    mkdirs(PKG_SYS "/run", 0755);
    mkdirs(PKG_SYS "/var/lib/dpkg/updates", 0755);
    mkdirs(PKG_SYS "/var/lib/dpkg/info", 0755);
    mkdirs(MACWIFI_NOTES, 0755);
    put(PKG_SYS "/sys/class/dmi/id/sys_vendor", "Apple Inc.\n");
    put(PKG_SYS "/sys/class/dmi/id/product_name", "MacBookPro8,2\n");
    put(PKG_SYS "/sys/bus/pci/devices/0000:03:00.0/vendor", "0x14e4\n");
    put(PKG_SYS "/sys/bus/pci/devices/0000:03:00.0/device", "0x4331\n");
    put(PKG_SYS "/sys/bus/pci/devices/0000:03:00.0/class", "0x028000\n");
    put(PKG_SYS "/sys/module/bcma/refcnt", "0\n");
    put(PKG_SYS MACWIFI_LIST, "{\"vendors\":[\"Apple Inc.\"],\"chips\":[{\"chip\":\"BCM4331\",\"device\":\"4331\",\"models\":[\"MacBookPro8,2\"]}]}");
    chmod(PKG_SYS MACWIFI_LIST, 0644);
    put(PKG_SYS "/lib/modules/" K "/modules.dep", "");
    put(PKG_SYS "/usr/bin/dpkg", fake_dpkg);
    chmod(PKG_SYS "/usr/bin/dpkg", 0755);
    put(PKG_DIR "/auto", "other\n");
    store(all, NALL);
    installed(base, 2);
    mode("ok");
    net = NET_NONE;
    driver_wakes = 0;
    room_mb = 5000;
    kernel = K;
    test_root = getuid();
}
static void online(void) { fresh(); gone(PKG_SYS MACWIFI_STORE); debian(all, NALL); }
static const char *act(const char *arg) {
    static const AdminReq rq;
    said[0] = ran[0] = 0;
    fetches = 0;
    unlink(PKG_SYS "/dpkg.log");
    memset(&plan_fail, 0, sizeof plan_fail);
    pkg_act_mac_wifi(&rq, arg, strlen(arg));
    return said;
}
#define SAYS(want) CHECK(!strcmp(act("install"), want "\n"), "wanted: %s", want)
/* the action in a process of its own, for a power cut in the middle */
static int ran_dpkg(void);
static void act_cut(void) {
    fflush(stdout);
    pid_t c = fork();
    if (!c) { act("install"); _exit(0); }
    int st = 0;
    waitpid(c, &st, 0);
    CHECK(WIFSIGNALED(st) && WTERMSIG(st) == SIGKILL && ran_dpkg(), "the power was cut in the middle of dpkg");
    unlink(PKG_SYS "/dpkg.log");
    unlink(PKG_SYS "/journal.log");
}
static int listed(const char *pkg) { char f[300]; snprintf(f, sizeof f, PKG_SYS "/var/lib/dpkg/info/%s.list", pkg); return !access(f, F_OK); }
static int ran_dpkg(void) { return !access(PKG_SYS "/dpkg.log", F_OK); }
static const char *dpkg_log(void) { return slurp(PKG_SYS "/dpkg.log"); }
static const char *auto_list(void) { return slurp(PKG_DIR "/auto"); }
/* nothing of what the action brings along is left behind */
static void tidy(const char *what) {
    int n = count(PKG_CACHE "/*") + count(PKG_SYS "/run/*");
    CHECK(!n, "%s: %d files left in the cache and /run", what, n);
}

int main(void) {
    /* no rule of the build defines the test's system */
    FILE *g = popen("grep -ls 'PKG_SYS\\|PKG_ROOT_UID' Makefile mk/*.mk", "r");
    char dir[] = "/tmp/macwifi-act.XXXXXX", mk[200] = "";
    if (g) { if (!fgets(mk, sizeof mk, g)) mk[0] = 0; pclose(g); }
    umask(022);
    if (!mkdtemp(dir) || chdir(dir)) return 2;
    CHECK(!mk[0], "the build defines the test's system: %s", mk);

    /* ---- who may, and with what word ---- */
#define A_FORK 1
    static const struct { const char *name; void (*fn)(const AdminReq *, const char *, size_t); int flags; } acts[] = { PKG_ADMIN_ACTIONS };
    int seen = 0;
    for (size_t i = 0; i < sizeof acts / sizeof *acts; i++)
        if (acts[i].fn == pkg_act_mac_wifi) { seen++; CHECK(acts[i].flags == A_FORK && !strcmp(acts[i].name, "mac-wifi-driver"), "administrators only"); }
    CHECK(seen == 1, "once in the table");
    fresh();
    static const char *const bad[] = { "", "install ", "Install", "install\n", "installX", "remove", "install broadcom-sta-dkms", "force", "/etc", "-install", "instal\x01" };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) CHECK(!strcmp(act(bad[i]), "ERR admin.invalidArgument\n") && !ran_dpkg() && !ran[0], "the word \"%s\"", bad[i]);

    /* ---- only on this Mac, with root's list ---- */
    fresh(); put(PKG_SYS "/sys/class/dmi/id/product_name", "MacBookPro8,3\n");
    SAYS("ERR macwifi.notThisMac"); CHECK(!ran_dpkg() && !ran[0], "another Mac: nothing is run");
    fresh(); put(PKG_SYS "/sys/bus/pci/devices/0000:03:00.0/device", "0x43ba\n");
    SAYS("ERR macwifi.notThisMac");
    fresh(); chmod(PKG_SYS MACWIFI_LIST, 0666);
    SAYS("ERR macwifi.notThisMac"); CHECK(!ran_dpkg(), "a list that others can write");
    fresh(); chmod(PKG_SYS MACWIFI_LIST, 0664);
    SAYS("ERR macwifi.notThisMac");
    fresh(); test_root = getuid() + 1;
    SAYS("ERR macwifi.notThisMac"); CHECK(!ran_dpkg(), "a list that isn't root's");
    fresh(); if (rename(PKG_SYS MACWIFI_LIST, PKG_SYS "/l") || symlink("../../../../l", PKG_SYS MACWIFI_LIST)) return 2;
    SAYS("ERR macwifi.notThisMac");

    /* ---- it goes well ---- */
    fresh();
    SAYS("OK macwifi.restart");
    CHECK(listed(MACWIFI_PKG) && listed("dkms") && listed("gcc") && listed("libx") && listed("linux-headers-" K) && listed("linux-headers-amd64"), "what it needs is installed");
    CHECK(!strstr(dpkg_log(), "BAD FILE") && !strstr(dpkg_log(), "--purge"), "whole files, nothing removed");
    CHECK(!fetches, "from the store: no download");
    CHECK(!strcmp(ran, "/usr/sbin/modprobe -r bcma|/usr/sbin/modprobe wl|"), "only modprobe, by its fixed path");
    CHECK(strstr(slurp(PKG_SYS "/journal.log"), "\ngcc\n") && access(JOURNAL, F_OK), "what is new is written down before dpkg starts, and taken away at the end: %s", slurp(PKG_SYS "/journal.log"));
    CHECK(!strcmp(slurp(PKG_SYS "/notes.log"), "broadcom-sta--" K "\n"), "while its package is configured nothing is built (it could fail there)");
    { const char *a = auto_list();
      CHECK(strstr(a, "other\n") && strstr(a, "\ngcc\n") && strstr(a, "\nlibx\n") && strstr(a, "\ndkms\n") && strstr(a, "\nlinux-headers-" K "\n") && !strstr(a, "headers-amd64") && !strstr(a, "broadcom"), "its dependencies are written down as such: %s", a); }
    tidy("installed");
    CHECK(!strcmp(act("install"), "OK macwifi.restart\n") && !ran_dpkg(), "already built: nothing is installed again");
    fresh(); driver_wakes = 1;
    SAYS("OK macwifi.ready");
    fresh(); installed(base, 1);
    SAYS("OK macwifi.restart"); CHECK(!slurp(PKG_SYS "/notes.log")[0], "without the lordos package nothing would build it afterwards: no note");

    /* ---- the store: whole files of root's, or Debian's archive ---- */
    fresh(); put(PKG_SYS MACWIFI_STORE "/gcc_14.2-1_amd64.deb", "Deb gcc 14.2-1\n");
    SAYS("ERR macwifi.needsInternet"); CHECK(!ran_dpkg(), "a changed file in the store is never installed");
    tidy("a changed file");
    fresh(); put(PKG_SYS MACWIFI_STORE "/gcc_14.2-1_amd64.deb", "Deb gcc 14.2-1\n"); debian(all, NALL); net = NET_OK;
    SAYS("OK macwifi.restart"); CHECK(fetches == NALL && !strstr(dpkg_log(), "BAD FILE"), "and Debian's is used instead (%d)", fetches);
    fresh(); chmod(PKG_SYS MACWIFI_STORE "/Packages", 0666); SAYS("ERR macwifi.needsInternet");
    fresh(); chmod(PKG_SYS MACWIFI_STORE, 0777); SAYS("ERR macwifi.needsInternet"); chmod(PKG_SYS MACWIFI_STORE, 0755);
    fresh(); kernel = NEWER; SAYS("ERR macwifi.needsInternet"); CHECK(!ran_dpkg(), "the store's headers are another kernel's");

    /* ---- it never removes a package that was there ---- */
    static const P clash[] = { { MACWIFI_PKG, "6.30.223.271-26", "dkms" }, { "dkms", "3.2.2-1", "libx (>= 2)" }, { "libx", "2.0-1", "base\nConflicts: mine" },
                               { "linux-headers-" K, "6.12.122-1", "base" }, { "linux-headers-amd64", "6.12.122-1", "linux-headers-" K } };
    static const P mine[] = { { "base", "1", "" }, { "lordos", "0.8.10.6", "base" }, { "mine", "1", "base" } };
    fresh(); store(clash, 5); installed(mine, 3); put(PKG_DIR "/auto", "mine\n");
    SAYS("ERR macwifi.needsInternet"); CHECK(!ran_dpkg() && listed("mine"), "the store's plan would remove one");
    fresh(); gone(PKG_SYS MACWIFI_STORE); debian(clash, 5); installed(mine, 3); put(PKG_DIR "/auto", "mine\n"); net = NET_OK;
    SAYS("ERR macwifi.conflict"); CHECK(!ran_dpkg() && listed("mine") && !fetches, "Debian's plan would remove one");

    /* ---- Debian's archive ---- */
    online(); net = NET_OK; SAYS("OK macwifi.restart"); CHECK(fetches == NALL, "all downloaded");
    online(); SAYS("ERR macwifi.noInternet"); CHECK(!ran_dpkg() && !listed("dkms"), "nothing installed"); tidy("no Internet");
    CHECK(!strcmp(auto_list(), "other\n") && !count(MACWIFI_NOTES "/*"), "and nothing changed");
    online(); net = NET_404; act("install");
    CHECK(!strncmp(said, "ERR macwifi.serverRefused name=", 31) && strstr(said, " status=404\n") && !ran_dpkg(), "the server says no");
    online(); net = NET_WRONG; act("install");
    CHECK(!strncmp(said, "ERR macwifi.damaged name=", 25) && !ran_dpkg(), "a file that isn't Debian's is never installed"); tidy("another file");
    /* a file somebody left in the cache with the right name and size */
    online(); net = NET_OK; put(PKG_CACHE "/gcc_14.2-1_amd64.deb", "Deb gcc 14.2-1\n");
    SAYS("OK macwifi.restart"); CHECK(fetches == NALL && !strstr(dpkg_log(), "BAD FILE"), "a file already there is checked too (%d)", fetches);
    online(); debian(all, 4); net = NET_OK;
    SAYS("ERR macwifi.kernelGone kernel=6.12.122+deb13-amd64"); CHECK(!ran_dpkg() && !fetches, "Debian no longer has this kernel's headers");
    fresh(); gone(PKG_SYS MACWIFI_STORE); SAYS("ERR macwifi.needsInternet");

    /* ---- no room, and locks ---- */
    fresh(); room_mb = 699; SAYS("ERR macwifi.space mb=700"); CHECK(!ran_dpkg(), "no room");
    fresh();
    { int fd = open(PKG_DIR "/lock", O_RDWR | O_CREAT, 0600);
      CHECK(!flock(fd, LOCK_EX | LOCK_NB), "the lock");
      SAYS("ERR pkg.busy"); CHECK(!ran_dpkg(), "another installation is running"); close(fd); }
    fresh();
    { int up[2];
      if (pipe(up)) return 2;
      pid_t c = fork();
      if (!c) {
          int fd = open(PKG_SYS "/var/lib/dpkg/lock-frontend", O_RDWR | O_CREAT, 0600);
          struct flock fl = { .l_type = F_WRLCK, .l_whence = SEEK_SET };
          if (fcntl(fd, F_SETLK, &fl) || write(up[1], "x", 1) != 1) _exit(1);
          pause();
          _exit(0);
      }
      char x;
      CHECK(read(up[0], &x, 1) == 1, "the other program");
      SAYS("ERR pkg.dpkgBusy"); CHECK(!ran_dpkg() && !listed("dkms") && !count(MACWIFI_NOTES "/*"), "apt is running"); tidy("dpkg busy");
      kill(c, SIGKILL); waitpid(c, NULL, 0); close(up[0]); close(up[1]); }

    /* ---- it isn't built: said as it is, and undone ---- */
    static const struct { const char *mode, *said; } un[] = {
        { "refused", "ERR macwifi.buildFailed kernel=6.12.122+deb13-amd64 reason=macwifi.undone\n" },
        { "cut", "ERR macwifi.buildCut kernel=6.12.122+deb13-amd64 reason=macwifi.undone\n" },
        { "silent", "ERR macwifi.buildCut kernel=6.12.122+deb13-amd64 reason=macwifi.undone\n" },
        { "fails", "ERR macwifi.dpkgFailed code=1 reason=macwifi.undone\n" },
        { "full", "ERR macwifi.diskFull reason=macwifi.undone\n" },
    };
    for (size_t i = 0; i < sizeof un / sizeof *un; i++) {
        fresh(); mode(un[i].mode);
        CHECK(!strcmp(act("install"), un[i].said), "%s: wanted %s", un[i].mode, un[i].said);
        CHECK(!listed(MACWIFI_PKG) && !listed("dkms") && !listed("gcc") && !listed("libx") && !listed("linux-headers-" K) && !listed("linux-headers-amd64"), "%s: what it installed is gone", un[i].mode);
        CHECK(listed("base") && listed("lordos") && !strcmp(auto_list(), "other\n") && !ran[0], "%s: the rest is as it was, and no module is touched", un[i].mode);
        CHECK(!count(MACWIFI_NOTES "/*"), "%s: no note left", un[i].mode);
        tidy(un[i].mode);
    }
    /* a package it had to upgrade stays upgraded, and that is said; its mark as a dependency too */
    fresh(); installed(oldx, 3); put(PKG_DIR "/auto", "libx\nother\n"); mode("refused");
    SAYS("ERR macwifi.buildFailed kernel=6.12.122+deb13-amd64 reason=macwifi.undoneKept%20count%3D1");
    CHECK(listed("libx") && !listed("gcc") && !strstr(dpkg_log(), " libx"), "an upgraded package isn't removed");
    CHECK(!strcmp(auto_list(), "libx\nother\n"), "and is still a dependency: %s", auto_list());
    fresh(); installed(oldx, 3); put(PKG_DIR "/auto", "libx\nother\n"); mode("fails");
    act("install");
    CHECK(strstr(said, "macwifi.undoneKept") && !strcmp(auto_list(), "libx\nother\n"), "also when dpkg failed");
    fresh(); installed(oldx, 3); put(PKG_DIR "/auto", "libx\n");
    SAYS("OK macwifi.restart"); CHECK(!strncmp(auto_list(), "libx\n", 5), "and when all goes well");
    /* the headers' own package, there since before as somebody's dependency: nobody asked for it by name */
    static const P oldh[] = { { "base", "1", "" }, { "lordos", "0.8.10.6", "base" }, { "linux-headers-amd64", "1", "base" } };
    fresh(); installed(oldh, 3); put(PKG_DIR "/auto", "linux-headers-amd64\n");
    SAYS("OK macwifi.restart"); CHECK(strstr(dpkg_log(), "linux-headers-amd64") && !strncmp(auto_list(), "linux-headers-amd64\n", 20), "also one that it names itself: %s", auto_list());
    /* what couldn't be undone isn't said to be */
    fresh(); mode("busy");
    SAYS("ERR macwifi.buildFailed kernel=6.12.122+deb13-amd64 reason=macwifi.notUndone");
    CHECK(listed("dkms") && strstr(auto_list(), "\ngcc\n") && !strstr(dpkg_log(), "--purge"), "still there, and written down as dependencies");
    fresh(); mode("stuck");
    SAYS("ERR macwifi.buildFailed kernel=6.12.122+deb13-amd64 reason=macwifi.notUndone");

    /* ---- the package is there and the module isn't ("Prepare Driver"): it is never installed again ---- */
    P full[2 + NALL];
    memcpy(full, base, sizeof base);
    memcpy(full + 2, all, sizeof all);
    /* ... with this kernel's headers, a note about it, and another kernel that has the driver and a note of its own */
#define MAKEFILE PKG_SYS "/lib/modules/" K "/build/Makefile"
#define ELSEWHERE PKG_SYS "/lib/modules/" OTHER "/updates/dkms/wl.ko.xz"
#define THERE() (fresh(), installed(full, 2 + NALL), put(MAKEFILE, ""), put(ELSEWHERE, "ko"), put(MACWIFI_NOTES "/broadcom-sta--6.30.223.271--" K, "6.30.223.271-26 build\n"), \
                 put(MACWIFI_NOTES "/broadcom-sta--6.30.223.271--" NEWER, "6.30.223.271-26 build\n"))
#define TRY "/usr/lib/lordos/dkms-try " K "|"
    THERE(); SAYS("OK macwifi.restart");
    CHECK(!ran_dpkg() && !fetches && !access(ELSEWHERE, F_OK), "nothing is installed, and the other kernel keeps its module");
    CHECK(!strncmp(ran, TRY "/usr/sbin/modprobe", sizeof TRY + 17), "dkms-try, by its fixed path, for this kernel only");
    CHECK(count(MACWIFI_NOTES "/broadcom-sta--*--" NEWER) == 1, "another kernel's note stays");
    THERE(); mode("refused");
    SAYS("ERR macwifi.buildFailed kernel=6.12.122+deb13-amd64 reason=macwifi.asBefore");
    CHECK(!ran_dpkg() && !access(ELSEWHERE, F_OK) && !strcmp(ran, TRY), "nothing is removed: it works on another kernel");
    CHECK(count(MACWIFI_NOTES "/broadcom-sta--*--" K) == 1, "why is still written down");
    THERE(); mode("cut"); SAYS("ERR macwifi.buildCut kernel=6.12.122+deb13-amd64 reason=macwifi.asBefore");
    THERE(); mode("loses"); act("install");
    CHECK(!strncmp(said, "ERR macwifi.buildCut", 20) && !strstr(said, "asBefore"), "a kernel lost it: not \"as it was\"");
    THERE(); room_mb = 300; SAYS("OK macwifi.restart");
    THERE(); room_mb = 100; SAYS("ERR macwifi.space mb=175");

    /* its headers are missing: only they are installed, as a dependency */
    P noh[2 + NALL];
    int nn = 0;
    for (int i = 0; i < 2 + NALL; i++) if (strcmp(full[i].name, "linux-headers-" K)) noh[nn++] = full[i];
#define HEADLESS() (THERE(), gone(PKG_SYS "/lib/modules/" K "/build"), installed(noh, nn), put(PKG_DIR "/auto", "gcc\n"))
    HEADLESS(); unlink(PKG_SYS "/var/lib/dpkg/info/linux-headers-" K ".list"); mode("nohook"); SAYS("OK macwifi.restart");
    CHECK(!strstr(dpkg_log(), MACWIFI_PKG) && !strstr(dpkg_log(), "gcc") && strstr(dpkg_log(), "linux-headers-" K), "only the headers");
    CHECK(!strcmp(auto_list(), "gcc\nlinux-headers-" K "\n") && !strncmp(ran, TRY, sizeof TRY - 1), "written down as a dependency: %s", auto_list());
    HEADLESS(); unlink(PKG_SYS "/var/lib/dpkg/info/linux-headers-" K ".list"); mode("refused");
    SAYS("ERR macwifi.buildFailed kernel=6.12.122+deb13-amd64 reason=macwifi.asBefore");
    CHECK(!listed("linux-headers-" K) && listed(MACWIFI_PKG) && listed("gcc") && !strcmp(auto_list(), "gcc\n") && !access(ELSEWHERE, F_OK), "taken out again, and nothing else: %s", auto_list());
    HEADLESS(); unlink(PKG_SYS "/var/lib/dpkg/info/linux-headers-" K ".list"); mode("hook");
    SAYS("ERR macwifi.buildCut kernel=6.12.122+deb13-amd64 reason=macwifi.asBefore"); CHECK(!strstr(ran, "dkms-try"), "the headers' hook has just tried it: not twice");
    HEADLESS(); unlink(PKG_SYS "/var/lib/dpkg/info/linux-headers-" K ".list"); gone(PKG_SYS MACWIFI_STORE); debian(all, NALL);
    SAYS("ERR macwifi.noInternet"); CHECK(!ran_dpkg() && !strstr(ran, "dkms-try"), "no Internet for them");
    /* and they need a newer version of a package that is there: it stays, and that is said */
    static const P hdr2[] = { { "linux-headers-" K, "6.12.122-1", "libx (>= 2)" }, { "libx", "2.0-1", "base" } };
    HEADLESS(); unlink(PKG_SYS "/var/lib/dpkg/info/linux-headers-" K ".list");
    for (int i = 0; i < nn; i++) if (!strcmp(noh[i].name, "libx")) noh[i].ver = "1.0-1";
    installed(noh, nn); store(hdr2, 2); mode("refused");
    SAYS("ERR macwifi.buildFailed kernel=6.12.122+deb13-amd64 reason=macwifi.asBeforeKept%20count%3D1");

    /* ---- never an older one than what is there ---- */
    P newer[2 + NALL];
    memcpy(newer, full, sizeof full);
    newer[2].ver = "6.30.223.271-27";
    THERE(); installed(newer, 2 + NALL); SAYS("OK macwifi.restart"); CHECK(!ran_dpkg(), "the store has an older driver: it isn't installed");
    static const P newlib[] = { { "base", "1", "" }, { "lordos", "0.8.10.6", "base" }, { "libx", "3.0-1", "base" } };
    static const P oldstore[] = { { MACWIFI_PKG, "6.30.223.271-26", "dkms" }, { "dkms", "3.2.2-1", "libx (= 2.0-1)" }, { "libx", "2.0-1", "base" },
                                  { "linux-headers-" K, "6.12.122-1", "base" }, { "linux-headers-amd64", "6.12.122-1", "linux-headers-" K } };
    fresh(); installed(newlib, 3); store(oldstore, 5);
    act("install"); CHECK(!strncmp(said, "ERR", 3) && !ran_dpkg(), "nor an older version of anything else: %s", said);
    static const P newmeta[] = { { "base", "1", "" }, { "lordos", "0.8.10.6", "base" }, { "linux-headers-amd64", "7.3.8-1~bpo13+1", "base" } };
    fresh(); installed(newmeta, 3); SAYS("OK macwifi.restart");
    CHECK(listed(MACWIFI_PKG) && strstr(slurp(PKG_SYS "/var/lib/dpkg/status"), "7.3.8-1~bpo13+1"), "a newer linux-headers-amd64 stays as it is, and the driver goes in: %s", ran_dpkg() ? "dpkg ran" : "no dpkg");
    fresh(); gone(PKG_SYS MACWIFI_STORE); debian_prio = 1000; debian(all, NALL); debian_prio = 500; net = NET_OK; installed(newmeta, 3);
    SAYS("ERR macwifi.conflict"); CHECK(!ran_dpkg(), "nor back to an older one, even with a pin of 1000");
    /* the person's own APT pins count for what the ISO brought too */
    fresh(); installed(newmeta, 3); put(PKG_SYS "/etc/apt/preferences", "Package: *\nPin: release n=trixie\nPin-Priority: 1001\n");
    act("install"); CHECK(!strncmp(said, "ERR", 3) && !ran_dpkg(), "nor to the store's older one: %s", said);

    /* ---- a first installation that a power cut ended: known the next time ---- */
#define NEW_ONES() (listed(MACWIFI_PKG) || listed("dkms") || listed("gcc") || listed("libx") || listed("linux-headers-" K) || listed("linux-headers-amd64"))
#define CUT() (fresh(), mode("power"), act_cut(), mode("ok"))
    CUT();
    { struct stat js;
      CHECK(listed(MACWIFI_PKG) && !stat(JOURNAL, &js) && (js.st_mode & 07777) == 0600, "half of it is there, and written down for root only: %s", slurp(JOURNAL));
      const char *a = auto_list();
      CHECK(!strncmp(a, "other\n", 6) && strstr(a, "\ngcc\n") && strstr(a, "\nlinux-headers-" K "\n") && !strstr(a, MACWIFI_PKG) && !strstr(a, "linux-headers-amd64"), "and what came as a dependency already is one: %s", a); }
    SAYS("OK macwifi.restart");
    { const char *a = auto_list();
      CHECK(strstr(a, "\ngcc\n") && strstr(a, "\nlibx\n") && strstr(a, "\ndkms\n") && !strstr(a, MACWIFI_PKG) && access(JOURNAL, F_OK), "tried again and well: its dependencies are written down, and the journal goes: %s", a); }
    CUT(); mode("refused");
    SAYS("ERR macwifi.buildFailed kernel=6.12.122+deb13-amd64 reason=macwifi.undone");
    CHECK(!NEW_ONES() && listed("base") && listed("lordos") && !strcmp(auto_list(), "other\n") && access(JOURNAL, F_OK) && !count(MACWIFI_NOTES "/*"), "tried again and not built: all of it goes, nothing \"was there before\"");
    CUT(); gone(PKG_SYS MACWIFI_STORE);
    SAYS("ERR macwifi.needsInternet"); CHECK(!NEW_ONES() && !strcmp(auto_list(), "other\n") && access(JOURNAL, F_OK), "tried again without the packages: nothing of it is left");
    /* meanwhile the person asked for one of them by its name, in the Store */
    CUT(); put(PKG_DIR "/auto", "other\ndkms\nlibx\nlinux-headers-" K "\n"); mode("refused");
    SAYS("ERR macwifi.buildFailed kernel=6.12.122+deb13-amd64 reason=macwifi.undone");
    CHECK(listed("gcc") && !listed("dkms") && !listed(MACWIFI_PKG) && !strstr(auto_list(), "gcc"), "it is theirs now, and stays: %s", auto_list());
    CUT(); mode("stuck"); act("install");
    CHECK(strstr(auto_list(), "\ngcc\n") && strstr(said, "macwifi.notUndone"), "what doesn't go is a dependency from then on: %s", auto_list());
    /* the power went after it was built: this action isn't needed any more, and removing the driver takes all of it all the same */
    CUT(); put(PKG_SYS "/lib/modules/" K "/updates/dkms/wl.ko.xz", "ko"); SAYS("OK macwifi.restart");
    CHECK(listed(MACWIFI_PKG) && strstr(auto_list(), "\ngcc\n") && strstr(auto_list(), "\ndkms\n"), "it was built when the power went: what it brought is written down: %s", auto_list());
    /* it was finished by somebody else, and works on a kernel: it isn't a first installation any more */
    CUT(); put(ELSEWHERE, "ko"); put(MAKEFILE, ""); mode("refused");
    CHECK(!system("sed -i 's/^Status: .*/Status: install ok installed/' " PKG_SYS "/var/lib/dpkg/status"), "sed");
    act("install");
    CHECK(listed(MACWIFI_PKG) && listed("gcc") && !access(ELSEWHERE, F_OK) && !strstr(dpkg_log(), "--purge") && strstr(auto_list(), "\ngcc\n") && access(JOURNAL, F_OK), "a kernel has the driver: nothing is taken out");
    /* a journal that isn't root's, or isn't one, is never followed */
    static const char *const not_one[] = { "gcc\n--force-all\n" MACWIFI_PKG "\n", "../gcc\n" MACWIFI_PKG "\n", "gcc " MACWIFI_PKG "\n", "gcc\n" MACWIFI_PKG };
    for (int i = 0; i < 6; i++) {
        fresh(); mode("refused"); installed(full, 2 + NALL); put(MAKEFILE, ""); put(JOURNAL, i < 4 ? not_one[i] : "gcc\n" MACWIFI_PKG "\n"); chmod(JOURNAL, i == 4 ? 0622 : 0600);
        if (i == 5 && (rename(JOURNAL, PKG_SYS "/j") || symlink("../../../../j", JOURNAL))) return 2;
        act("install"); CHECK(listed("gcc") && listed(MACWIFI_PKG) && !strstr(dpkg_log(), "purge"), "journal %d isn't followed", i);
    }
    /* cut while downloading: nothing was installed, so nothing is written down that could be somebody else's later */
    online(); act("install"); CHECK(access(JOURNAL, F_OK), "no journal before dpkg");
    /* dpkg was cut by something else: finished first, then looked at */
    THERE(); { FILE *f = fopen(DPKG_STATUS, "a"); if (!f) return 2; fputs("Package: mine\nStatus: install ok unpacked\nVersion: 1\nArchitecture: amd64\nDescription: d\n\n", f); fclose(f); }
    SAYS("OK macwifi.restart"); CHECK(strstr(dpkg_log(), "--configure -a") && !strstr(dpkg_log(), "--install"), "what dpkg had left waiting is finished first");

    if (chdir("/")) return 2;
    gone(dir);
    printf("macwifi-act-test: %d/%d passed\n", checks - fails, checks);
    return fails != 0;
}
