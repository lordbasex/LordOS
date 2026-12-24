/* sharenet_test.c — which network is this, and is it a known one? (src/share/shnet.c; docs/FOLDER-SHARING.md section 11.2)
 * over made-up answers of the kernel's: a copied Wi-Fi name, another router, several networks at once, bridges and tunnels,
 * the list's text, and a fuzzer over every message and over an access point's data.   ./build/sharenet-test [rounds] */
#include "../src/share/shnet.h"
#include "../src/net/netpriv.h"

#include <net/if.h>

#include <arpa/inet.h>
#include <linux/genetlink.h>
#include <linux/if_link.h>
#include <linux/neighbour.h>
#include <linux/netlink.h>
#include <linux/nl80211.h>
#include <linux/rtnetlink.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks, bad;
#define CHECK(c) do { checks++; if (!(c)) { bad++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
#define FAM 30                          /* nl80211's number in these answers */

static ShLinks L;
static ShSeen V[SHN_SEEN];
static int N;

/* every message goes through memory of its exact size, so a sanitizer sees a read past it; the fuzzer changes it first */
static void (*mangle)(char *p, size_t n);
static void give(NlMsg *m, int fam, int scan) {
    struct nlmsghdr *h = (struct nlmsghdr *)m->p;
    h->nlmsg_len = (uint32_t)m->len;
    char *p = malloc(m->len);
    memcpy(p, m->p, m->len);
    if (mangle) mangle(p, m->len);
    if (((struct nlmsghdr *)p)->nlmsg_len >= NLMSG_HDRLEN && ((struct nlmsghdr *)p)->nlmsg_len <= m->len) shn_feed(&L, (struct nlmsghdr *)p, fam, scan);
    free(p);
    nlm_free(m);
}

static void fresh(void) { memset(&L, 0, sizeof L); }
static void link_(int i, const char *name, const char *kind, int up, int master, int lower) {
    NlMsg m;
    struct ifinfomsg b = { .ifi_index = i, .ifi_flags = (up ? IFF_UP | IFF_RUNNING : IFF_UP) | (strcmp(name, "lo") ? 0 : IFF_LOOPBACK) };
    nlm_init(&m, RTM_NEWLINK, 0);
    nlm_put(&m, &b, sizeof b);
    nlm_attr_str(&m, IFLA_IFNAME, name);
    if (master) nlm_attr_u32(&m, IFLA_MASTER, (uint32_t)master);
    if (lower) nlm_attr_u32(&m, IFLA_LINK, (uint32_t)lower);
    if (kind) { size_t a = nlm_nest_begin(&m, IFLA_LINKINFO); nlm_attr_str(&m, IFLA_INFO_KIND, kind); nlm_nest_end(&m, a); }
    give(&m, 0, 0);
}
static void addr(int i, int fam) {
    NlMsg m;
    struct ifaddrmsg b = { .ifa_family = (uint8_t)fam, .ifa_index = (uint32_t)i };
    nlm_init(&m, RTM_NEWADDR, 0);
    nlm_put(&m, &b, sizeof b);
    give(&m, 0, 0);
}
static void route(int i, const char *gw, unsigned metric, unsigned table, int dst_len) {
    NlMsg m;
    uint8_t a[16];
    int f = strchr(gw, ':') ? AF_INET6 : AF_INET;
    struct rtmsg b = { .rtm_family = (uint8_t)f, .rtm_dst_len = (uint8_t)dst_len, .rtm_table = (uint8_t)table, .rtm_type = RTN_UNICAST };
    inet_pton(f, gw, a);
    nlm_init(&m, RTM_NEWROUTE, 0);
    nlm_put(&m, &b, sizeof b);
    nlm_attr_u32(&m, RTA_TABLE, table);
    nlm_attr_u32(&m, RTA_OIF, (uint32_t)i);
    nlm_attr_u32(&m, RTA_PRIORITY, metric);
    nlm_attr(&m, RTA_GATEWAY, a, f == AF_INET ? 4 : 16);
    give(&m, 0, 0);
}
static void neigh(int i, const char *ip, unsigned state, uint8_t last) {
    NlMsg m;
    uint8_t a[16], mac[6] = { 2, 0, 0, 0, 0, last };
    int f = strchr(ip, ':') ? AF_INET6 : AF_INET;
    struct ndmsg b = { .ndm_family = (uint8_t)f, .ndm_ifindex = i, .ndm_state = (uint16_t)state };
    inet_pton(f, ip, a);
    nlm_init(&m, RTM_NEWNEIGH, 0);
    nlm_put(&m, &b, sizeof b);
    nlm_attr(&m, NDA_DST, a, f == AF_INET ? 4 : 16);
    if (state != NUD_FAILED && state != NUD_INCOMPLETE) nlm_attr(&m, NDA_LLADDR, mac, 6);
    give(&m, 0, 0);
}
static void wifi(int i, const char *ssid, int type) {
    NlMsg m;
    struct genlmsghdr g = { .cmd = NL80211_CMD_NEW_INTERFACE };
    nlm_init(&m, FAM, 0);
    nlm_put(&m, &g, sizeof g);
    nlm_attr_u32(&m, NL80211_ATTR_IFINDEX, (uint32_t)i);
    nlm_attr_u32(&m, NL80211_ATTR_IFTYPE, (uint32_t)type);
    if (ssid) nlm_attr(&m, NL80211_ATTR_SSID, ssid, strlen(ssid));
    give(&m, FAM, i);
}
/* an access point: akms, e.g. "\2\10" for WPA2 and WPA3 personal; NULL: no RSN element at all */
static size_t ies(uint8_t *o, const char *ssid, const char *akms) {
    size_t n = 0, k = akms ? strlen(akms) : 0;
    o[n++] = 0; o[n++] = (uint8_t)strlen(ssid); memcpy(o + n, ssid, strlen(ssid)); n += strlen(ssid);
    o[n++] = 1; o[n++] = 2; o[n++] = 0x82; o[n++] = 0x84;
    if (!akms) return n;
    static const uint8_t head[] = { 1, 0, 0, 0x0f, 0xac, 4, 1, 0, 0, 0x0f, 0xac, 4 };
    o[n++] = 48; o[n++] = (uint8_t)(sizeof head + 2 + k * 4 + 2);
    memcpy(o + n, head, sizeof head); n += sizeof head;
    o[n++] = (uint8_t)k; o[n++] = 0;
    for (size_t i = 0; i < k; i++) { o[n++] = 0; o[n++] = 0x0f; o[n++] = 0xac; o[n++] = (uint8_t)akms[i]; }
    o[n++] = 0; o[n++] = 0;
    return n;
}
static void bss(int i, const char *ssid, const char *akms, int in_use) {
    NlMsg m;
    uint8_t e[256];
    struct genlmsghdr g = { .cmd = NL80211_CMD_NEW_SCAN_RESULTS };
    size_t n = ies(e, ssid, akms);
    nlm_init(&m, FAM, 0);
    nlm_put(&m, &g, sizeof g);
    nlm_attr_u32(&m, NL80211_ATTR_IFINDEX, (uint32_t)i);
    size_t a = nlm_nest_begin(&m, NL80211_ATTR_BSS);
    nlm_attr(&m, NL80211_BSS_INFORMATION_ELEMENTS, e, n);
    if (in_use) nlm_attr_u32(&m, NL80211_BSS_STATUS, NL80211_BSS_STATUS_ASSOCIATED);
    nlm_nest_end(&m, a);
    give(&m, FAM, i);
}
static int look(void) { return N = shn_networks(&L, V, SHN_SEEN); }

/* a computer on a Wi-Fi: its name, how one gets in, its router */
static ShNet on_wifi(const char *ssid, const char *akms, const char *gw, uint8_t mac, ShWhy want) {
    fresh();
    link_(1, "lo", NULL, 1, 0, 0); addr(1, AF_INET);
    link_(3, "wlan0", NULL, 1, 0, 0); addr(3, AF_INET); addr(3, AF_INET6);
    route(3, gw, 600, RT_TABLE_MAIN, 0);
    neigh(3, gw, NUD_REACHABLE, mac);
    wifi(3, ssid, NL80211_IFTYPE_STATION);
    bss(3, "Somebody else's", NULL, 0);
    bss(3, ssid, akms, 1);
    CHECK(look() == 1 && V[0].why == want && V[0].net.wifi && !strcmp(V[0].ifname, "wlan0"));
    return V[0].net;
}
static ShNet on_cable(const char *gw, uint8_t mac) {
    fresh();
    link_(2, "enp3s0", NULL, 1, 0, 0); addr(2, AF_INET);
    route(2, gw, 100, RT_TABLE_MAIN, 0);
    neigh(2, gw, NUD_STALE, mac);
    CHECK(look() == 1 && V[0].why == SHN_FULL && !V[0].net.wifi);
    return V[0].net;
}

static void networks(void) {
    ShNet home = on_wifi("Home", "\2", "192.168.1.1", 7, SHN_FULL), n;
    n = on_wifi("Home", "\2", "192.168.1.1", 7, SHN_FULL); CHECK(shn_same(&home, &n));
    n = on_wifi("Home", "\10", "192.168.1.1", 7, SHN_FULL); CHECK(shn_same(&home, &n));     /* the router was set to WPA3: the same network */
    n = on_wifi("Home", "\2\6\10", "192.168.1.1", 7, SHN_FULL); CHECK(shn_same(&home, &n));
    /* the name copied: without a password, with a company's, open with encryption (OWE), or the old kinds */
    on_wifi("Home", NULL, "192.168.1.1", 7, SHN_OPEN);
    on_wifi("Home", "\1", "192.168.1.1", 7, SHN_OPEN);
    on_wifi("Home", "\22", "192.168.1.1", 7, SHN_OPEN);
    on_wifi("Home", "\2\1", "192.168.1.1", 7, SHN_OPEN);       /* a way in without the password beside the one with it */
    on_wifi("Home", "\2\22", "192.168.1.1", 7, SHN_OPEN);
    on_wifi("Home", "", "192.168.1.1", 7, SHN_OPEN);
    on_wifi("Home", "\77", "192.168.1.1", 7, SHN_OPEN);        /* one nobody knows yet */
    /* the same name and a password, but another router, or another address of it; other names */
    n = on_wifi("Home", "\2", "192.168.1.1", 8, SHN_FULL); CHECK(!shn_same(&home, &n));
    n = on_wifi("Home", "\2", "192.168.1.254", 7, SHN_FULL); CHECK(!shn_same(&home, &n));
    n = on_wifi("home", "\2", "192.168.1.1", 7, SHN_FULL); CHECK(!shn_same(&home, &n));
    n = on_wifi("Home ", "\2", "192.168.1.1", 7, SHN_FULL); CHECK(!shn_same(&home, &n));
    n = on_wifi("Home", "\2", "fe80::1", 7, SHN_FULL); CHECK(!shn_same(&home, &n));
    /* a cable is never a Wi-Fi, whatever its router says */
    n = on_cable("192.168.1.1", 7); CHECK(!shn_same(&home, &n));
    ShNet office = n;
    n = on_cable("192.168.1.1", 7); CHECK(shn_same(&office, &n));
    n = on_cable("192.168.1.1", 9); CHECK(!shn_same(&office, &n));

    /* no router; one that hasn't been heard from; a Wi-Fi nl80211 doesn't know, or that this computer makes itself */
    on_cable("10.0.0.1", 1); L.v[0].gw_family = 0; CHECK(look() == 1 && V[0].why == SHN_ROUTER);
    fresh(); link_(2, "eth0", NULL, 1, 0, 0); addr(2, AF_INET); route(2, "10.0.0.1", 1, RT_TABLE_MAIN, 0); CHECK(look() == 1 && V[0].why == SHN_ROUTER);
    neigh(2, "10.0.0.1", NUD_FAILED, 1); CHECK(look() == 1 && V[0].why == SHN_ROUTER);
    neigh(2, "10.0.0.2", NUD_REACHABLE, 1); neigh(5, "10.0.0.1", NUD_REACHABLE, 1); CHECK(look() == 1 && V[0].why == SHN_ROUTER);
    neigh(2, "10.0.0.1", NUD_DELAY, 1); CHECK(look() == 1 && V[0].why == SHN_FULL);
    L.v[0].wifi_dir = 1; CHECK(look() == 1 && V[0].why == SHN_OPEN);
    on_wifi("Home", "\2", "192.168.1.1", 7, SHN_FULL); wifi(3, "Home", NL80211_IFTYPE_AP); CHECK(look() == 1 && V[0].why == SHN_OPEN);
    wifi(3, NULL, NL80211_IFTYPE_STATION); CHECK(look() == 1 && V[0].why == SHN_OPEN);
    /* an address of only its own link is a network too: smbd listens there */
    fresh(); link_(2, "eth0", NULL, 1, 0, 0); addr(2, AF_INET6); CHECK(look() == 1 && V[0].why == SHN_ROUTER);
    /* not connected, or without an address: not a network */
    fresh(); link_(2, "eth0", NULL, 0, 0, 0); addr(2, AF_INET); link_(3, "eth1", NULL, 1, 0, 0); CHECK(look() == 0);

    /* the router of the main table, the lowest metric, IPv4 before IPv6 in any order; not a route to somewhere */
    fresh(); link_(2, "eth0", NULL, 1, 0, 0); addr(2, AF_INET);
    route(2, "fe80::9", 1, RT_TABLE_MAIN, 0); route(2, "10.0.0.9", 500, RT_TABLE_MAIN, 0); route(2, "10.0.0.1", 100, RT_TABLE_MAIN, 0);
    route(2, "10.0.0.7", 5, 51820, 0); route(2, "10.0.0.8", 5, RT_TABLE_MAIN, 8); route(2, "fe80::1", 1, RT_TABLE_MAIN, 0);
    neigh(2, "10.0.0.1", NUD_REACHABLE, 3); neigh(2, "fe80::1", NUD_REACHABLE, 4);
    CHECK(look() == 1 && V[0].why == SHN_FULL && V[0].net.family == AF_INET && V[0].net.gw[3] == 1 && V[0].net.mac[5] == 3);

    /* several at once: every one is told, so an unknown one pauses it */
    fresh();
    link_(2, "eth0", NULL, 1, 0, 0); addr(2, AF_INET); route(2, "192.168.1.1", 100, RT_TABLE_MAIN, 0); neigh(2, "192.168.1.1", NUD_REACHABLE, 7);
    link_(3, "wlan0", NULL, 1, 0, 0); addr(3, AF_INET); route(3, "10.1.0.1", 600, RT_TABLE_MAIN, 0); neigh(3, "10.1.0.1", NUD_REACHABLE, 9);
    wifi(3, "Cafe", NL80211_IFTYPE_STATION); bss(3, "Cafe", NULL, 1);
    CHECK(look() == 2 && V[0].why == SHN_FULL && V[1].why == SHN_OPEN);
    /* tunnels, containers and machines don't count; a bridge or a VLAN over a card does, once */
    static const char *const virt[] = { "wireguard", "tun", "veth", "ppp", "dummy", "vxlan", "bridge", "bond", "macvtap", NULL };
    for (int i = 0; virt[i]; i++) { link_(20 + i, "v", virt[i], 1, 0, 0); addr(20 + i, AF_INET); }
    CHECK(look() == 2);
    fresh();
    link_(2, "eth0", NULL, 1, 5, 0); link_(9, "tap0", "tun", 1, 5, 0); link_(5, "br0", "bridge", 1, 0, 0); addr(5, AF_INET);
    link_(6, "virbr0", "bridge", 1, 0, 0); addr(6, AF_INET); link_(7, "vnet0", "tun", 1, 6, 0);
    link_(8, "br0.10", "vlan", 1, 0, 5); addr(8, AF_INET);
    CHECK(look() == 2 && V[0].ifindex == 5 && V[1].ifindex == 8);
    /* a kind this doesn't know counts, and so do more networks than fit: rather paused */
    fresh(); link_(2, "wwan0", "wwan", 1, 0, 0); addr(2, AF_INET); CHECK(look() == 1 && V[0].why == SHN_ROUTER);
    fresh(); for (int i = 1; i <= SHN_SEEN + 1; i++) { link_(i, "e", NULL, 1, 0, 0); addr(i, AF_INET); } CHECK(look() == -1);
    fresh(); for (int i = 1; i <= SHN_LINKS + 1; i++) link_(i, "e", NULL, 0, 0, 0); CHECK(look() == -1);
    /* a bridge in itself doesn't loop */
    fresh(); link_(2, "a", "bridge", 1, 3, 0); link_(3, "b", "bridge", 1, 2, 0); addr(2, AF_INET); look(); checks++;
}

static void list(void) {
    ShNet v[SHN_KNOWN + 1], w[SHN_KNOWN];
    char t[SHN_FILE_MAX];
    v[0] = on_wifi("Caf\xc3\xa9 1", "\2", "192.168.1.1", 7, SHN_FULL);
    v[1] = on_cable("10.0.0.1", 9);
    v[2] = on_wifi("x", "\10", "fe80::1", 1, SHN_FULL);
    size_t n = shn_format(v, 3, t, sizeof t);
    CHECK(n && !strcmp(t, "lordos-fileshare-networks 1\nwifi 436166c3a92031 020000000007 192.168.1.1\nwired - 020000000009 10.0.0.1\nwifi 78 020000000001 fe80::1\n"));
    CHECK(shn_parse(t, n, w, SHN_KNOWN) == 3 && shn_same(&v[0], &w[0]) && shn_same(&v[1], &w[1]) && shn_same(&v[2], &w[2]));
    CHECK(shn_parse(t, n, w, 2) == -1 && !shn_format(v, 3, t, 60) && shn_format(v, 0, t, sizeof t) == 28 && shn_parse(t, 28, w, 1) == 0);
    static const char *const no[] = { "", "x\n", "lordos-fileshare-networks 2\n", "lordos-fileshare-networks 1\nwired - 02000000000 10.0.0.1\n", "lordos-fileshare-networks 1\nwired - 0200000000zz 10.0.0.1\n",
        "lordos-fileshare-networks 1\nwired 41 020000000009 10.0.0.1\n", "lordos-fileshare-networks 1\nwifi - 020000000009 10.0.0.1\n", "lordos-fileshare-networks 1\nwifi  020000000009 10.0.0.1\n",
        "lordos-fileshare-networks 1\nwifi 4 020000000009 10.0.0.1\n", "lordos-fileshare-networks 1\nwifi 4a 020000000009 10.0.0.1 x\n", "lordos-fileshare-networks 1\nwifi 4a 020000000009 10.0.0.01\n",
        "lordos-fileshare-networks 1\nwifi 4a 020000000009 any\n", "lordos-fileshare-networks 1\nwifi 4a 020000000009 10.0.0.1", "lordos-fileshare-networks 1\n\n", "lordos-fileshare-networks 1\nwifi 4a 020000000009\n",
        "lordos-fileshare-networks 1\nwifi 000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f20 020000000009 10.0.0.1\n", NULL };
    for (int i = 0; no[i]; i++) { checks++; if (shn_parse(no[i], strlen(no[i]), w, SHN_KNOWN) != -1) { bad++; printf("FAIL list %d accepted\n", i); } }
}

/* a network's id: the same for the same one, another for any difference, and nothing of its addresses in it */
static void ids(void) {
    ShNet a = { .family = AF_INET, .gw = { 10, 0, 0, 1 }, .mac = { 2, 0, 0, 0, 0, 9 } }, b = a;
    char x[SHN_ID], y[SHN_ID];
    shn_id(&a, x); shn_id(&b, y);
    CHECK(!strcmp(x, y) && shn_id_ok(x) && !strstr(x, "020000000009"));
#define OTHER(change) do { b = a; change; shn_id(&b, y); CHECK(strcmp(x, y)); } while (0)
    OTHER(b.mac[5]++); OTHER(b.gw[3]++); OTHER((b.wifi = 1, b.ssid_len = 1, b.ssid[0] = 'a'));
    CHECK(!shn_id_ok("") && !shn_id_ok("0123") && !shn_id_ok("0123456789ABCDEF0123456789abcdef") && !shn_id_ok("0123456789abcdef0123456789abcdef0") && !shn_id_ok("0123456789abcdef0123456789abcde\n") &&
          shn_id_ok("0123456789abcdef0123456789abcdef"));
}

/* ---- the fuzzer ---- */
static unsigned long long seed = 0x528112;
static unsigned rnd(unsigned n) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return (unsigned)(seed % n); }
static void spoil(char *p, size_t n) { if (!rnd(4)) for (unsigned k = rnd(4); k; k--) p[rnd((unsigned)n)] = (char)rnd(256); }

static void fuzz(long rounds) {
    /* messages of a network with a password, spoiled: whatever comes out, nothing is read past them, and what comes out
     * as known in full has what makes it so */
    mangle = spoil;
    long full = 0;
    for (long r = 0; r < rounds; r++) {
        fresh();
        link_(3, "wlan0", NULL, 1, 0, 0); link_(5, "br0", "bridge", 1, 0, 0); addr(3, AF_INET); route(3, "192.168.1.1", 600, RT_TABLE_MAIN, 0);
        neigh(3, "192.168.1.1", NUD_REACHABLE, 7); wifi(3, "Home", NL80211_IFTYPE_STATION); bss(3, "Home", "\2", 1);
        int n = look();
        for (int i = 0; i < n; i++) {
            if (V[i].why != SHN_FULL) continue;
            full++;
            if (V[i].net.ssid_len < 0 || V[i].net.ssid_len > 32 || (V[i].net.family != AF_INET && V[i].net.family != AF_INET6)) { bad++; printf("FAIL fuzz %ld\n", r); mangle = NULL; return; }
        }
        /* an access point's data on its own, in memory of its exact size */
        uint8_t e[256];
        size_t l = ies(e, "Home", rnd(2) ? "\2\10" : "\2");
        for (unsigned k = rnd(6); k; k--) e[rnd((unsigned)l)] = (uint8_t)rnd(256);
        if (rnd(3) == 0) l = rnd((unsigned)l + 1);
        uint8_t *m = malloc(l ? l : 1);
        memcpy(m, e, l);
        shn_personal(m, l);
        free(m);
        /* the list */
        char t[256];
        size_t tl = (size_t)snprintf(t, sizeof t, "lordos-fileshare-networks 1\nwifi 486f6d65 020000000007 192.168.1.1\nwired - 020000000009 fe80::1\n");
        for (unsigned k = rnd(3); k; k--) t[rnd((unsigned)tl)] = (char)rnd(128);
        ShNet v[SHN_KNOWN];
        char back[SHN_FILE_MAX], *x = malloc(tl);
        memcpy(x, t, tl);
        int c = shn_parse(x, tl, v, SHN_KNOWN);
        if (c >= 0 && (shn_format(v, c, back, sizeof back) != tl || memcmp(back, t, tl))) { bad++; printf("FAIL fuzz %ld: the list is read and written back differently\n", r); free(x); mangle = NULL; return; }
        free(x);
    }
    mangle = NULL;
    checks++;
    if (rounds > 1000 && full < rounds / 10) { bad++; printf("FAIL the fuzzer hardly reaches a whole network (%ld of %ld)\n", full, rounds); }
}

int main(int argc, char **argv) {
    networks();
    list();
    ids();
    fuzz(argc > 1 ? atol(argv[1]) : 60000);
    printf("sharenet: %d checks passed, %d failed\n", checks - bad, bad);
    return bad != 0;
}
