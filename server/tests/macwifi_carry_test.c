/* macwifi_carry_test.c — Broadcom's Wi-Fi driver when LordOS is installed (src/install/install.c mac_wifi_carry), over a
 * made-up live system and disk: the packages go from every computer that doesn't need them, stay on a Mac that does, and are
 * installed in the new system only when the person said yes in the live session. "Not Now" goes to the new settings. The
 * code is the real one, included here; the programs it would run are only written down.
 *   build/macwifi-carry-test        (make test; from server/) */
#define MACWIFI_CARRY_TEST
#define TARGET  "target"
#define MW_LIVE "live"
#include <sys/utsname.h>
static int test_uname(struct utsname *u);
#define uname(u) test_uname(u)
#include "install/install.c"
#undef uname

#include <ftw.h>
#include <stdarg.h>

#define K "6.12.122+deb13-amd64"
static int fails, checks;
static char ran[4096], said[1024];
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("  FAIL "); printf(__VA_ARGS__); printf("\n    ran: %s\n    said: %s\n", ran, said); } } while (0)
static int test_uname(struct utsname *u) { memset(u, 0, sizeof *u); snprintf(u->release, sizeof u->release, "%s", K); return 0; }

void admin_say(const char *kind, const char *fmt, ...) {
    size_t l = strlen(said);
    va_list ap;
    va_start(ap, fmt);
    l += (size_t)snprintf(said + l, sizeof said - l, "%s ", kind);
    vsnprintf(said + l, sizeof said - l, fmt, ap);
    va_end(ap);
}
int admin_run_capture(const char *const argv[], char *out, size_t cap) { (void)argv; (void)cap; out[0] = 0; return 1; }

static void put(const char *p, const char *text) {
    char d[600];
    snprintf(d, sizeof d, "%s", p);
    for (char *s = strchr(d, '/'); s; s = strchr(s + 1, '/')) { *s = 0; mkdir(d, 0755); *s = '/'; }
    FILE *f = fopen(p, "w");
    if (!f) { perror(p); exit(2); }
    fputs(text, f);
    fclose(f);
}
static const char *slurp(const char *p) {
    static char o[4096];
    FILE *f = fopen(p, "r");
    size_t n = f ? fread(o, 1, sizeof o - 1, f) : 0;
    if (f) fclose(f);
    o[n] = 0;
    return o;
}
static int gone_one(const char *p, const struct stat *st, int t, struct FTW *w) { (void)st; (void)t; (void)w; return remove(p); }
static void gone(const char *p) { nftw(p, gone_one, 16, FTW_DEPTH | FTW_PHYS); }

/* the programs: written down; dpkg --install leaves what the test says */
static enum { BUILDS, DOESNT_BUILD, FAILS } dpkg;
int admin_run(const char *const argv[]) {
    int install = 0;
    for (int i = 0; argv[i]; i++) { size_t l = strlen(ran); snprintf(ran + l, sizeof ran - l, "%s%s", argv[i], argv[i + 1] ? " " : "|"); install |= !strcmp(argv[i], "--install"); }
    if (!install) return 0;
    put(TARGET "/var/lib/dpkg/info/broadcom-sta-dkms.list", "");
    put(TARGET "/var/lib/dpkg/info/dkms.list", "");
    put(TARGET "/var/lib/dpkg/info/linux-headers-" K ":amd64.list", "");
    put(TARGET "/var/lib/dpkg/info/linux-headers-amd64:amd64.list", "");
    if (dpkg == BUILDS) put(TARGET "/lib/modules/" K "/updates/dkms/wl.ko.xz", "");
    return dpkg == FAILS;
}

#define STORE TARGET MACWIFI_STORE
#define LIC   TARGET MACWIFI_DIR "/LICENSE.broadcom-sta"
static void fresh(const char *model, int yes) {
    gone(TARGET);
    gone(MW_LIVE);
    put(MW_LIVE "/sys/class/dmi/id/sys_vendor", "Apple Inc.\n");
    put(MW_LIVE "/sys/class/dmi/id/product_name", model);
    put(MW_LIVE "/sys/bus/pci/devices/0000:03:00.0/vendor", "0x14e4\n");
    put(MW_LIVE "/sys/bus/pci/devices/0000:03:00.0/device", "0x4331\n");
    put(MW_LIVE "/sys/bus/pci/devices/0000:03:00.0/class", "0x028000\n");
    put(MW_LIVE MACWIFI_LIST, "{\"vendors\":[\"Apple Inc.\"],\"chips\":[{\"chip\":\"BCM4331\",\"device\":\"4331\",\"models\":[\"MacBookPro8,2\"]}]}");
    if (yes) put(MW_LIVE "/var/lib/dkms/broadcom-sta/6.30.223.271/source", "");
    put(STORE "/Packages", "Package: broadcom-sta-dkms\nVersion: 1\n\nPackage: dkms\nVersion: 3\n\nPackage: gcc\nVersion: 14\n\nPackage: linux-headers-" K "\nVersion: 1\n\nPackage: linux-headers-amd64\nVersion: 1\n\nPackage: ../../x\nVersion: 1\n\n");
    put(STORE "/dkms_3_all.deb", "deb");
    put(LIC, "licence");
    put(TARGET "/var/lib/dpkg/info/gcc.list", "");            /* the image already has this one */
    ran[0] = said[0] = 0;
    dpkg = BUILDS;
}

int main(void) {
    char dir[] = "/tmp/macwifi-carry.XXXXXX", src[300], mk[200] = "";
    FILE *g = popen("grep -lsE -e 'MACWIFI_CARRY_TEST|-D *(TARGET|MW_LIVE)\\b' Makefile mk/*.mk", "r");
    if (g) { if (!fgets(mk, sizeof mk, g)) mk[0] = 0; pclose(g); }
    if (!getcwd(src, sizeof src - 30)) return 2;
    strcat(src, "/src/install/install.c");
    /* install-run does it, and before the new system's initramfs is made */
    FILE *f = fopen(src, "r");
    static char code[400000];
    size_t n = f ? fread(code, 1, sizeof code - 1, f) : 0;
    if (f) fclose(f);
    code[n] = 0;
    const char *act = strstr(code, "\nvoid install_act_run("), *call = act ? strstr(act, "\n    mac_wifi_carry();\n") : NULL;
    umask(022);
    if (!mkdtemp(dir) || chdir(dir)) return 2;
    CHECK(call && strstr(call, "/usr/sbin/update-initramfs"), "install-run carries it, before update-initramfs");
    CHECK(!mk[0], "the build defines the test's system: %s", mk);

    /* any other computer: nothing of the driver goes to its disk */
    fresh("MacBookPro8,3\n", 1);
    mac_wifi_carry();
    CHECK(access(STORE, F_OK) && access(LIC, F_OK) && !ran[0], "another computer: its packages and its licence go, nothing is run");
    CHECK(access(TARGET MACWIFI_DIR, F_OK) == 0, "and nothing else");

    /* the Mac that needs it, without a yes */
    fresh("MacBookPro8,2\n", 0);
    mac_wifi_carry();
    CHECK(!access(STORE "/Packages", F_OK) && !access(STORE "/dkms_3_all.deb", F_OK) && !access(LIC, F_OK), "the packages stay, for the Store");
    CHECK(!ran[0], "and nothing is installed without a yes");

    /* with it */
    fresh("MacBookPro8,2\n", 1);
    mac_wifi_carry();
    CHECK(!strcmp(ran, "/usr/sbin/chroot " TARGET " /usr/bin/env DEBIAN_FRONTEND=noninteractive /usr/bin/dpkg --force-confdef --force-confold --install --recursive " MACWIFI_STORE "|"), "installed in the new system from those files");
    CHECK(!strcmp(slurp(TARGET "/var/lib/lordos/pkg/auto"), "dkms\nlinux-headers-" K "\n") && !said[0], "its dependencies are written down: %s", slurp(TARGET "/var/lib/lordos/pkg/auto"));
    fresh("MacBookPro8,2\n", 1);
    unlink(STORE "/Packages");
    mac_wifi_carry();
    CHECK(!ran[0], "an image without the packages");

    /* it can't be: said, taken away again, and the installation goes on */
    for (int i = 0; i < 2; i++) {
        fresh("MacBookPro8,2\n", 1);
        dpkg = i ? FAILS : DOESNT_BUILD;
        mac_wifi_carry();
        CHECK(strstr(ran, "| /usr/sbin/chroot") == NULL && strstr(ran, "/usr/bin/dpkg --force-depends --purge broadcom-sta-dkms dkms linux-headers-" K " linux-headers-amd64|"), "what it brought is purged, and not what was there");
        CHECK(strstr(said, "LOG install.macWifiWarning") && access(TARGET "/var/lib/lordos/pkg/auto", F_OK), "and said");
    }

    /* "Not Now" in the live session isn't asked again in the new system */
    static Plan p;
    CHECK(!parse_plan("{\"disk\":\"sda\",\"lang\":\"es\",\"kblayout\":\"latam\",\"macWifiAsked\":true}", &p) && p.mac_wifi_asked, "the wizard says so");
    first_settings("settings.json", &p);
    CHECK(strstr(slurp("settings.json"), "\"language\": \"es\"") && strstr(slurp("settings.json"), "\"macWifi\": { \"asked\": true }"), "%s", slurp("settings.json"));
    CHECK(!parse_plan("{\"disk\":\"sda\",\"lang\":\"es\"}", &p) && !p.mac_wifi_asked, "and nothing otherwise");
    first_settings("settings.json", &p);
    CHECK(!strstr(slurp("settings.json"), "macWifi"), "%s", slurp("settings.json"));
    CHECK(strstr(code, "first_settings(p, pl);"), "setup_person writes them");

    if (chdir("/")) return 2;
    gone(dir);
    printf("macwifi-carry-test: %d/%d passed\n", checks - fails, checks);
    return fails != 0;
}
