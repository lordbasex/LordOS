/* macwifi_test.c — which computers are offered Broadcom's own Wi-Fi driver (src/hw/macwifi.c), over fake DMI and PCI trees
 * and the real list (assets/store/mac-wifi.json): every Mac in it, every Mac that must not get it, and other computers.
 *   build/macwifi-test                          the tests (make test; from server/)
 *   build/macwifi-test fixture <dir> <model>    a fake tree of that Mac for LORD_HWSCAN_ROOT (screenshots) */
#include "hw/macwifi.h"
#include "sec/json.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define LIST "../assets/store/mac-wifi.json"
static int ok, bad;
#define CHECK(c, ...) do { if (c) ok++; else { bad++; printf("FAIL "); printf(__VA_ARGS__); printf("\n"); } } while (0)
static char root[256];

static void put(const char *rel, const char *text) {
    char p[600];
    snprintf(p, sizeof p, "%s/%s", root, rel);
    for (char *s = p + 1; *s; s++) if (*s == '/') { *s = 0; mkdir(p, 0755); *s = '/'; }
    FILE *f = fopen(p, "w");
    if (!f) { perror(p); exit(2); }
    fputs(text, f);
    fclose(f);
}
static void clear(void) {
    char c[300];
    snprintf(c, sizeof c, "rm -rf '%s'/*", root);
    if (system(c)) exit(2);
}
static void dmi(const char *maker, const char *model) {
    char b[128];
    snprintf(b, sizeof b, "%s\n", maker); put("sys/class/dmi/id/sys_vendor", b);
    snprintf(b, sizeof b, "%s\n", model); put("sys/class/dmi/id/product_name", b);
}
static void pci(const char *slot, const char *vendor, const char *dev, const char *cls) {
    char p[128], b[32];
    snprintf(p, sizeof p, "sys/bus/pci/devices/%s/vendor", slot); snprintf(b, sizeof b, "0x%s\n", vendor); put(p, b);
    snprintf(p, sizeof p, "sys/bus/pci/devices/%s/device", slot); snprintf(b, sizeof b, "0x%s\n", dev); put(p, b);
    snprintf(p, sizeof p, "sys/bus/pci/devices/%s/class", slot); snprintf(b, sizeof b, "0x%s\n", cls); put(p, b);
}
static void bind(const char *slot, const char *drv) {
    char p[600], t[128];
    snprintf(p, sizeof p, "%s/sys/bus/pci/devices/%s/driver", root, slot);
    snprintf(t, sizeof t, "../../../bus/pci/drivers/%s", drv);
    unlink(p);
    if (symlink(t, p)) exit(2);
}
/* a Mac as it is: its graphics, its camera (Broadcom too, another class) and its Wi-Fi card (dev, "" for none) */
static int mac(const char *maker, const char *model, const char *dev) {
    clear();
    dmi(maker, model);
    pci("0000:00:02.0", "8086", "0a26", "030000");
    pci("0000:02:00.0", "14e4", "1570", "048000");
    pci("0000:01:00.0", "14e4", "16b4", "020000");
    if (dev[0]) pci("0000:03:00.0", "14e4", dev, "028000");
    MacWifi m;
    int r = macwifi_match(root, LIST, &m);
    if (r) CHECK(!strcmp(m.model, model) && m.chip[0] && !strcmp(m.slot, "0000:03:00.0"), "%s: the answer's own fields", model);
    else CHECK(!m.model[0] && !m.chip[0], "%s: nothing filled on a no", model);
    return r;
}

int main(int argc, char **argv) {
    FILE *f = fopen(LIST, "r");
    static char text[65536];
    size_t n = f ? fread(text, 1, sizeof text - 1, f) : 0;
    if (f) fclose(f);
    JDoc d;
    char err[128];
    if (!n || json_parse(text, n, &d, err, sizeof err)) { printf("no list: %s\n", LIST); return 2; }
    const JVal *chips = json_get(d.root, "chips"), *never = json_get(d.root, "never");
    if (argc == 4 && !strcmp(argv[1], "fixture")) {
        snprintf(root, sizeof root, "%s", argv[2]);
        mkdir(root, 0755);
        for (const JVal *c = chips->kid; c; c = c->next)
            for (const JVal *v = json_get(c, "models")->kid; v; v = v->next)
                if (!strcmp(v->str, argv[3])) { mac("Apple Inc.", v->str, json_str(c, "device")); bind("0000:03:00.0", "bcma-pci-bridge"); printf("%s %s\n", v->str, json_str(c, "chip")); return 0; }
        printf("%s isn't in the list\n", argv[3]);
        return 1;
    }
    strcpy(root, "/tmp/macwifi.XXXXXX");
    if (!mkdtemp(root)) return 2;

    const char *ids[8];
    int nid = 0, macs = 0, nots = 0;
    for (const JVal *c = chips->kid; c; c = c->next) ids[nid++] = json_str(c, "device");
    for (const JVal *c = chips->kid; c; c = c->next)
        for (const JVal *v = json_get(c, "models")->kid; v; v = v->next) {
            macs++;
            const char *dev = json_str(c, "device");
            CHECK(mac("Apple Inc.", v->str, dev), "%s with %s is offered it", v->str, dev);
            for (int i = 0; i < nid; i++) if (strcmp(ids[i], dev)) CHECK(!mac("Apple Inc.", v->str, ids[i]), "%s with another Mac's card %s isn't", v->str, ids[i]);
            CHECK(!mac("Apple Inc.", v->str, ""), "%s with no card isn't", v->str);
            CHECK(!mac("Apple Inc.", v->str, "43ba") && !mac("Apple Inc.", v->str, "4353"), "%s with a card of brcmfmac or brcmsmac isn't", v->str);
            CHECK(!mac("Dell Inc.", v->str, dev), "%s of another maker isn't", v->str);
        }
    for (const JVal *c = never->kid; c; c = c->next)
        for (const JVal *v = json_get(c, "models")->kid; v; v = v->next) {
            nots++;
            const char *dev = json_str(c, "device");
            if (dev) CHECK(!mac("Apple Inc.", v->str, dev), "%s (%s) must not get it", v->str, dev);
            for (int i = 0; i < nid; i++) CHECK(!mac("Apple Inc.", v->str, ids[i]), "%s must not get it with %s either", v->str, ids[i]);
        }
    CHECK(macs == 47, "47 Macs in the list (%d)", macs);
    CHECK(nots == 65, "65 Macs that must not get it (%d)", nots);
    json_free(&d);

    /* other computers, with the same cards */
    for (int i = 0; i < nid; i++) {
        CHECK(!mac("Dell Inc.", "XPS 13 9343", ids[i]), "a Dell with %s", ids[i]);
        CHECK(!mac("QEMU", "Standard PC (Q35 + ICH9, 2009)", ids[i]), "QEMU with %s", ids[i]);
        CHECK(!mac("", "", ids[i]), "no DMI with %s", ids[i]);
        CHECK(!mac("Apple Inc.", "MacBookPro99,9", ids[i]), "a Mac that isn't in the list with %s", ids[i]);
        CHECK(!mac("Apple Inc.", "MacBookPro9,", ids[i]) && !mac("Apple Inc.", "MacBookPro9,22", ids[i]), "part of a name with %s", ids[i]);
    }
    CHECK(mac("Apple Computer, Inc.", "MacBook3,1", "4328"), "Apple's older name");
    MacWifi m;
    /* a second card */
    mac("Apple Inc.", "MacPro5,1", "432b");
    pci("0000:05:00.0", "14e4", "43ba", "028000");
    CHECK(!macwifi_match(root, LIST, &m), "a second Broadcom card of another id (a Mac Pro with a new card): not offered");
    mac("Apple Inc.", "MacPro5,1", "432b");
    pci("0000:05:00.0", "168c", "0030", "028000");
    CHECK(macwifi_match(root, LIST, &m), "a second card of another maker doesn't matter");
    /* a card that another driver already makes work */
    mac("Apple Inc.", "MacBookPro9,2", "4331");
    bind("0000:03:00.0", "bcma-pci-bridge");
    put("sys/bus/pci/devices/0000:03:00.0/bcma0:0/uevent", "");
    CHECK(macwifi_match(root, LIST, &m), "b43 without its firmware (bound, no network interface): offered");
    put("sys/bus/pci/devices/0000:03:00.0/bcma0:1/net/wlan0/uevent", "");
    CHECK(!macwifi_match(root, LIST, &m) && !m.model[0], "b43 working over bcma: not offered");
    bind("0000:03:00.0", "wl");
    CHECK(macwifi_match(root, LIST, &m), "Broadcom's own driver in use: still this Mac");
    mac("Apple Inc.", "MacBookPro5,5", "432b");
    bind("0000:03:00.0", "b43-pci-bridge");
    put("sys/bus/pci/devices/0000:03:00.0/ssb0:0/net/wlan0/uevent", "");
    CHECK(!macwifi_match(root, LIST, &m), "b43 working over ssb: not offered");
    mac("Apple Inc.", "MacBookAir7,2", "43a0");
    put("sys/bus/pci/devices/0000:03:00.0/net/wlan0/uevent", "");
    CHECK(!macwifi_match(root, LIST, &m), "a driver of the card itself working: not offered");
    /* the list */
    char p[300], l2[300];
    snprintf(p, sizeof p, "%s/list.json", root);
    mac("Apple Inc.", "MacPro5,1", "432b");              /* the Mac that list names, with its card and no other driver */
    put("list.json", "{\"vendors\":[\"Apple Inc.\"],\"chips\":[{\"chip\":\"BCM4322\",\"device\":\"432b\",\"models\":[\"MacPro5,1\"]}]}");
    CHECK(macwifi_match(root, p, &m) && macwifi_match(root, LIST, &m), "this Mac is offered it: what follows says no for its own reason");
    CHECK(!macwifi_match(root, "/nonexistent", &m), "no list, no offer");
    put("list.json", "{\"vendors\":[\"Apple Inc.\"],\"chips\":[{\"chip\":\"BCM4322\",\"device\":\"432b\",\"models\":[\"MacPro5,1\"]}");
    CHECK(!macwifi_match(root, p, &m), "a list cut short, no offer");
    snprintf(l2, sizeof l2, "%s/link.json", root);
    char real[1000];
    CHECK(realpath(LIST, real) && !symlink(real, l2) && !macwifi_match(root, l2, &m), "a link as the list isn't followed");
    /* what the desktop reads */
    mac("Apple Inc.", "MacBookPro9,2", "4331");
    char *j = macwifi_json(root, LIST);
    CHECK(j && !strcmp(j, "{\"match\":true,\"model\":\"MacBookPro9,2\",\"chip\":\"BCM4331\",\"headers\":false,\"installed\":false,\"unfinished\":false,\"built\":false,\"active\":false,\"store\":false}"), "json: %s", j ? j : "");
    free(j);
    bind("0000:03:00.0", "wl");
    put("var/lib/dpkg/info/" MACWIFI_PKG ".postinst", "");
#define DPKG(state) "Package: broadcom-sta\nStatus: install ok half-installed\nVersion: 1\n\nPackage: " MACWIFI_PKG "\nStatus: " state "\nPriority: optional\nVersion: 6\n\nPackage: dkms\nStatus: install ok unpacked\n\n"
    put("var/lib/dpkg/status", DPKG("install ok installed"));
#define STORE "usr/lib/lordos/mac-wifi/store/Packages"
    put("proc/sys/kernel/osrelease", "6.12.122+deb13-amd64\n");
    put(STORE, "Package: dkms\nVersion: 3\n\nPackage: linux-headers-6.12.122+deb13-amd64\nVersion: 1\n\n");
    j = macwifi_json(root, LIST);
    CHECK(j && strstr(j, "\"installed\":true,\"unfinished\":false,\"built\":false,\"active\":true,\"store\":true}"), "json, installed: %s", j ? j : "");
    free(j);
    put("lib/modules/6.12.99+deb13-amd64/updates/dkms/wl.ko.xz", "");
    put("lib/modules/6.12.122+deb13-amd64/updates/dkms/v4l2loopback.ko.xz", "");
    j = macwifi_json(root, LIST);
    CHECK(j && strstr(j, "\"built\":false"), "built for another kernel: %s", j ? j : "");
    free(j);
    put("lib/modules/6.12.122+deb13-amd64/updates/dkms/wl.ko.xz", "");
    j = macwifi_json(root, LIST);
    CHECK(j && strstr(j, "\"built\":true"), "built for this one: %s", j ? j : "");
    free(j);
    /* "Prepare Driver" may install packages when dpkg doesn't have the driver whole, or an installation of it was cut */
    static const struct { const char *status; int yes; } half[] = {
        { DPKG("install ok installed"), 0 }, { DPKG("hold ok installed"), 0 }, { DPKG("deinstall ok installed"), 0 }, { DPKG("install ok triggers-awaited"), 0 }, { DPKG("install ok triggers-pending"), 0 },
        { DPKG("install ok unpacked"), 1 }, { DPKG("install ok half-configured"), 1 }, { DPKG("install reinstreq half-installed"), 1 }, { DPKG("install reinstreq installed"), 1 },
        { DPKG("deinstall ok config-files"), 1 }, { "Package: " MACWIFI_PKG "\nVersion: 6\n\nPackage: dkms\nStatus: install ok installed\n\n", 1 },
        { "Package: x\nStatus: install ok installed\nDescription: d\n Package: " MACWIFI_PKG "\n\n", 1 }, { "Package: " MACWIFI_PKG "\nStatus: install ok installed", 0 }, { "", 1 } };
    for (size_t i = 0; i <= sizeof half / sizeof *half; i++) {
        int cut = i == sizeof half / sizeof *half;
        put("var/lib/dpkg/status", half[cut ? 0 : i].status);
        if (cut) put(MACWIFI_NEW + 1, "n dkms\n");
        j = macwifi_json(root, LIST);
        CHECK(j && strstr(j, (cut || half[i].yes) ? "\"unfinished\":true" : "\"unfinished\":false"), "%zu, %s: %s", i, cut ? "cut short" : half[i].status, j ? j : "");
        free(j);
    }
    /* "you don't need the Internet" only when that is so for the kernel in use */
    static const struct { const char *kernel; int headers, yes; } net[] = {
        { "6.12.140+deb13-amd64", 0, 0 }, { "6.12.140+deb13-amd64", 1, 1 }, { "6.12.122+deb13", 0, 0 }, { "6.12.122+deb13-rt-amd64", 0, 0 }, { "6.12.122+deb13-amd64", 0, 1 }, { "", 0, 0 } };
    for (size_t i = 0; i < sizeof net / sizeof *net; i++) {
        mac("Apple Inc.", "MacBookPro9,2", "4331");
        put(STORE, "Package: dkms\nVersion: 3\n\nPackage: linux-headers-6.12.122+deb13-amd64\nVersion: 1\n\n");
        put("proc/sys/kernel/osrelease", net[i].kernel);
        if (net[i].headers) put("lib/modules/6.12.140+deb13-amd64/build/Makefile", "");
        j = macwifi_json(root, LIST);
        CHECK(j && strstr(j, net[i].yes ? "\"store\":true}" : "\"store\":false}"), "the packages here serve for %s, headers %d: %d (%s)", net[i].kernel, net[i].headers, net[i].yes, j ? j : "");
        free(j);
    }
    mac("Apple Inc.", "MacBookPro9,2", "4331");
    put("proc/sys/kernel/osrelease", "6.12.122+deb13-amd64\n");
    put("lib/modules/6.12.122+deb13-amd64/build/Makefile", "");
    j = macwifi_json(root, LIST);
    CHECK(j && strstr(j, "\"store\":false}") && strstr(j, "\"headers\":true"), "no packages on this disk; this kernel's headers are: %s", j ? j : "");
    free(j);
    snprintf(p, sizeof p, "rm -rf '%s'", root);
    if (system(p)) bad++;
    printf("macwifi-test: %d ok, %d failed (%d Macs offered, %d never)\n", ok, bad, macs, nots);
    return bad != 0;
}
