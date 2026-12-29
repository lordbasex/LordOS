/* macwifi.h — is this a Mac whose Wi-Fi needs Broadcom's own driver (Debian's broadcom-sta-dkms)? docs/PACKAGES.md,
 * "Broadcom Wi-Fi on Macs".
 *
 * The answer is yes only when all of it agrees: a 64-bit PC processor; the maker in DMI (sys_vendor) and the exact model
 * (product_name) in the list; a Wi-Fi card of Broadcom (PCI 14e4, class 0280) with the id the list has for that very model;
 * no other Broadcom Wi-Fi card of another id beside it; and the card has no network interface from another driver (someone
 * who put b43's firmware in keeps their Wi-Fi as it is). The driver turns off b43, bcma, brcmsmac and ssb, so on a Mac
 * one of those drives it would take the Wi-Fi away.
 *
 * The list is data, assets/store/mac-wifi.json, installed root-owned as MACWIFI_LIST. lord-server uses this to offer the
 * driver, and the root action mac-wifi-driver (pkg/pkg.c) and the installer run it again on the real /sys: neither takes
 * the answer from the caller, nor a folder from the environment. */
#ifndef LORD_HW_MACWIFI_H
#define LORD_HW_MACWIFI_H

#define MACWIFI_DIR   "/usr/lib/lordos/mac-wifi"
#define MACWIFI_LIST  MACWIFI_DIR "/macs.json"
#define MACWIFI_STORE MACWIFI_DIR "/store"      /* Debian's packages, kept only on a Mac of the list (tools/iso/mac-wifi-store.sh) */
#define MACWIFI_PKG   "broadcom-sta-dkms"
#define MACWIFI_NEW   "/var/lib/lordos/pkg/mac-wifi.new"        /* there while an installation of it isn't finished (pkg/pkg.c); only root reads what it says */

typedef struct {
    char model[48];                     /* "MacBookPro9,2" */
    char chip[16];                      /* "BCM4331" */
    char slot[32];                      /* the card's name in /sys/bus/pci/devices */
} MacWifi;

/* 1 and m filled when this computer is one of them; 0 otherwise (also with a list that can't be read). root prefixes
 * /sys ("" for the real one); list is the file with the Macs. */
int macwifi_match(const char *root, const char *list, MacWifi *m);

/* The driver bound to the card ("wl", "bcma-pci-bridge"…), "" for none. */
void macwifi_bound(const char *root, const MacWifi *m, char *out, int n);

/* What the desktop needs, as JSON (malloc'd): { match, model, chip, headers, installed, unfinished, built, active, store }.
 * headers: this kernel's are there; installed: Debian's package is in dpkg's database; unfinished: dpkg doesn't have it whole, or its
 * installation was cut short, so finishing it may install packages; built: its module is there for the kernel in use; active: the card works with it now; store: its packages are on this disk and serve for
 * the kernel in use, whose headers are among them or installed (no Internet needed). */
char *macwifi_json(const char *root, const char *list);

#endif
