/* shnet.h — which networks is this computer on, and does folder sharing know them? (docs/FOLDER-SHARING.md section 11.2)
 * Used by lord-sharenet, which has no privilege, and by root when sharing is turned on (fileshare_admin.c), so both
 * recognise a network in the same way. libc only.
 *
 * A Wi-Fi's name is anybody's to copy. What is compared is: that it has a personal password (WPA2 or WPA3: both ends proved
 * they know it, or there would be no connection), its exact name, and the router's hardware address and address. */
#ifndef LORD_SHARE_SHNET_H
#define LORD_SHARE_SHNET_H

#include <stddef.h>
#include <stdint.h>

#define SHN_KNOWN 16                    /* networks remembered */
#define SHN_SEEN  16                    /* networks looked at once */
#define SHN_LINKS 256
#define SHN_FILE_MAX 8192

typedef struct {
    int wifi;
    uint8_t ssid[32];
    int ssid_len;
    uint8_t mac[6];                     /* the router's */
    int family;                         /* AF_INET or AF_INET6: its address's */
    uint8_t gw[16];
} ShNet;

typedef enum {
    SHN_FULL,                           /* all of it is known: it can be compared and remembered */
    SHN_ROUTER,                         /* no default router, or it hasn't been heard from yet */
    SHN_OPEN                            /* a Wi-Fi without a personal password (open, OWE, WEP, WPA 1, 802.1X), or one that can't be read */
} ShWhy;
typedef struct { ShNet net; ShWhy why; int ifindex; char ifname[16]; } ShSeen;

/* ---- pure ---- */
int    shn_same(const ShNet *a, const ShNet *b);
/* "lordos-fileshare-networks 1", then "wifi <name in hexadecimal> <mac> <address>" or "wired - <mac> <address>" lines */
int    shn_parse(const char *text, size_t len, ShNet *v, int max);      /* how many, or -1: not exactly this */
/* what tells a network from another, for the page and the notice: SHA-256 of its line, cut to 32 hexadecimal digits. It says
 * nothing of its addresses. It isn't a proof: root compares it with the networks it finds by itself */
#define SHN_ID 33
void   shn_id(const ShNet *n, char out[SHN_ID]);
int    shn_id_ok(const char *s);        /* exactly that form */
size_t shn_format(const ShNet *v, int n, char *out, size_t cap);
/* the access point's RSN element (802.11 "information elements"): every way in must be a personal password */
int    shn_personal(const uint8_t *ies, size_t len);

/* ---- what the kernel says ---- */
typedef struct {
    int index, up, addr, wifi_dir;      /* wifi_dir: /sys says it is a Wi-Fi, whatever nl80211 says */
    int kind;                           /* 0 a card (or something unknown: counted), 1 on top of others (bridge, bond, VLAN), 2 a tunnel or a virtual one */
    int master, lower;                  /* the bridge or bond it is in; what a VLAN is over */
    int gw_family; uint8_t gw[16]; uint32_t metric;
    int has_mac; uint8_t mac[6];
    int is_wifi, station, personal, scanned;
    uint8_t ssid[32]; int ssid_len;
    char name[16];
} ShLink;
typedef struct { ShLink v[SHN_LINKS]; int n, bad; } ShLinks;
struct nlmsghdr;
/* one message of the kernel's (rtnetlink, or nl80211 with that family id and, for a scan, the interface asked about):
 * anything else, cut or out of shape is left out. bad is set when something that matters didn't fit: nothing is known then */
void shn_feed(ShLinks *l, const struct nlmsghdr *h, int nl80211, int scan_of);
/* the networks in it: every card (or bridge, bond or VLAN over one) that is connected and has an address. How many; -1 bad */
int  shn_networks(const ShLinks *l, ShSeen *v, int max);

/* ---- asking ---- */
typedef struct { int rt, ge, nl80211; ShLinks links; } ShLook;
int  shn_open(ShLook *k);               /* 0, or -1 */
int  shn_look(ShLook *k, ShSeen *v, int max);   /* how many, or -1: it couldn't be asked */
void shn_close(ShLook *k);

#endif
