/* shnet.c — recognising a network (see shnet.h). */
#include "shnet.h"
#include "../net/netpriv.h"
#include "../pkg/crypto.h"

#include <net/if.h>                 /* before the linux/ ones */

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
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

/* ---- pure ---- */

int shn_same(const ShNet *a, const ShNet *b) {
    size_t n = a->family == AF_INET ? 4 : 16;
    return a->wifi == b->wifi && a->ssid_len == b->ssid_len && !memcmp(a->ssid, b->ssid, sizeof a->ssid) && !memcmp(a->mac, b->mac, 6) &&
           a->family == b->family && !memcmp(a->gw, b->gw, n);
}

#define SHN_HEAD "lordos-fileshare-networks 1\n"

static int hex(const char *s, size_t n, uint8_t *out) {
    for (size_t i = 0; i < n; i++) {
        int v = 0;
        for (int k = 0; k < 2; k++) {
            char c = s[i * 2 + (size_t)k];
            int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
            if (d < 0) return -1;
            v = v * 16 + d;
        }
        out[i] = (uint8_t)v;
    }
    return 0;
}

static int parse_net(char *line, ShNet *n) {
    char *f[4], *p = line;
    memset(n, 0, sizeof *n);
    for (int i = 0; i < 4; i++) {
        f[i] = p;
        char *s = p ? strchr(p, ' ') : NULL;
        if (i == 3) { if (s) return -1; break; }
        if (!s) return -1;
        *s = 0;
        p = s + 1;
    }
    size_t l = strlen(f[1]);
    if (!strcmp(f[0], "wifi")) {
        if (!l || l > 64 || l % 2 || hex(f[1], l / 2, n->ssid)) return -1;
        n->wifi = 1;
        n->ssid_len = (int)(l / 2);
    } else if (strcmp(f[0], "wired") || strcmp(f[1], "-")) return -1;
    if (strlen(f[2]) != 12 || hex(f[2], 6, n->mac)) return -1;
    char back[INET6_ADDRSTRLEN];
    n->family = strchr(f[3], ':') ? AF_INET6 : AF_INET;
    if (inet_pton(n->family, f[3], n->gw) != 1 || !inet_ntop(n->family, n->gw, back, sizeof back) || strcmp(back, f[3])) return -1;
    return 0;
}

int shn_parse(const char *text, size_t len, ShNet *v, int max) {
    size_t h = strlen(SHN_HEAD);
    if (len < h || len > SHN_FILE_MAX || memcmp(text, SHN_HEAD, h) || text[len - 1] != '\n' || memchr(text, 0, len)) return -1;
    char *b = malloc(len + 1);
    if (!b) return -1;
    memcpy(b, text, len);
    b[len] = 0;
    int n = 0;
    for (char *p = b + h, *nl; *p; p = nl + 1) {
        nl = strchr(p, '\n');
        *nl = 0;
        if (n == max || parse_net(p, &v[n])) { n = -1; break; }
        n++;
    }
    free(b);
    return n;
}

size_t shn_format(const ShNet *v, int n, char *out, size_t cap) {
    size_t o = (size_t)snprintf(out, cap, "%s", SHN_HEAD);
    for (int i = 0; i < n && o < cap; i++) {
        char name[65] = "-", ip[INET6_ADDRSTRLEN];
        const uint8_t *m = v[i].mac;
        for (int k = 0; v[i].wifi && k < v[i].ssid_len && k < 32; k++) snprintf(name + k * 2, 3, "%02x", v[i].ssid[k]);
        if (!inet_ntop(v[i].family, v[i].gw, ip, sizeof ip)) return 0;
        o += (size_t)snprintf(out + o, cap - o, "%s %s %02x%02x%02x%02x%02x%02x %s\n", v[i].wifi ? "wifi" : "wired", name, m[0], m[1], m[2], m[3], m[4], m[5], ip);
    }
    return o < cap ? o : 0;
}

void shn_id(const ShNet *n, char out[SHN_ID]) {
    char line[256];
    uint8_t h[32];
    size_t l = shn_format(n, 1, line, sizeof line);
    sha256(line, l, h);
    for (int i = 0; i < 16; i++) snprintf(out + i * 2, 3, "%02x", h[i]);
}
int shn_id_ok(const char *s) { return strlen(s) == SHN_ID - 1 && strspn(s, "0123456789abcdef") == SHN_ID - 1; }

/* element 48 (RSN), version 1: group cipher (4), pairwise ciphers (count, 4 each), then the ways in (count, 4 each). All of
 * them must be a personal password's: an access point that also lets people in without one is not told apart from one
 * anybody can set up */
static int rsn_personal(const uint8_t *p, size_t n) {
    if (n < 8 || p[0] != 1 || p[1] != 0) return 0;
    size_t at = 6, k = (size_t)p[at] | (size_t)p[at + 1] << 8;
    at += 2;
    if (k > 32 || at + k * 4 + 2 > n) return 0;
    at += k * 4;
    k = (size_t)p[at] | (size_t)p[at + 1] << 8;
    at += 2;
    if (!k || k > 32 || at + k * 4 > n) return 0;
    for (size_t i = 0; i < k; i++) {
        const uint8_t *a = p + at + i * 4;
        if (a[0] != 0x00 || a[1] != 0x0f || a[2] != 0xac) return 0;
        switch (a[3]) {
        case 2: case 4: case 6: case 19: case 20:       /* PSK, FT-PSK, PSK-SHA256, FT-PSK-SHA384, PSK-SHA384 */
        case 8: case 9: case 24: case 25: break;        /* SAE, FT-SAE, and both with the group-dependent hash */
        default: return 0;
        }
    }
    return 1;
}
int shn_personal(const uint8_t *ies, size_t len) {
    int found = 0;
    for (size_t at = 0; at + 2 <= len;) {
        size_t n = ies[at + 1];
        if (at + 2 + n > len) return 0;
        if (ies[at] == 48) { if (found || !rsn_personal(ies + at + 2, n)) return 0; found = 1; }
        at += 2 + n;
    }
    return found;
}

/* ---- the kernel's messages ---- */

static ShLink *link_at(ShLinks *l, int index, int make) {
    for (int i = 0; i < l->n; i++) if (l->v[i].index == index) return &l->v[i];
    if (!make || index <= 0) return NULL;
    if (l->n == SHN_LINKS) { l->bad = 1; return NULL; }
    ShLink *k = &l->v[l->n++];
    memset(k, 0, sizeof *k);
    k->index = index;
    return k;
}

/* attributes start at `off` in the message; 0 when it is too short for its own body */
static int attrs(struct rtattr **tb, int max, const struct nlmsghdr *h, size_t body) {
    size_t off = NLMSG_LENGTH(NLMSG_ALIGN(body));
    if (h->nlmsg_len < NLMSG_LENGTH(body)) return 0;
    memset(tb, 0, sizeof *tb * (size_t)(max + 1));
    if (h->nlmsg_len > off) nl_parse(tb, max, (const char *)h + off, h->nlmsg_len - off);
    return 1;
}
static uint32_t u32(const struct rtattr *a) { uint32_t v = 0; if (a && RTA_PAYLOAD(a) >= 4) memcpy(&v, RTA_DATA(a), 4); return v; }

static int kind_of(const struct rtattr *info) {
    if (!info) return 0;
    struct rtattr *tb[IFLA_INFO_KIND + 1];
    nl_parse(tb, IFLA_INFO_KIND, RTA_DATA(info), RTA_PAYLOAD(info));
    const struct rtattr *k = tb[IFLA_INFO_KIND];
    char w[24] = "";
    if (!k) return 0;
    size_t n = RTA_PAYLOAD(k) < sizeof w - 1 ? RTA_PAYLOAD(k) : sizeof w - 1;
    memcpy(w, RTA_DATA(k), n);
    w[n] = 0;
    static const char *const over[] = { "bridge", "bond", "team", "vlan", "macvlan", NULL };
    /* tunnels and what machines, containers and tests use. An unknown kind counts as a card: rather paused than wrong */
    static const char *const virt[] = { "veth", "tun", "wireguard", "dummy", "ifb", "xfrm", "vti", "vti6", "sit", "ipip", "ip6tnl", "gre", "gretap", "ip6gre", "ip6gretap",
        "erspan", "ip6erspan", "vxlan", "geneve", "ipvlan", "macvtap", "ipvtap", "nlmon", "vcan", "vxcan", "ppp", "netkit", "ovpn", NULL };
    for (int i = 0; over[i]; i++) if (!strcmp(w, over[i])) return 1;
    for (int i = 0; virt[i]; i++) if (!strcmp(w, virt[i])) return 2;
    return 0;
}

static void feed_link(ShLinks *l, const struct nlmsghdr *h) {
    struct rtattr *tb[IFLA_LINKINFO + 1];
    if (!attrs(tb, IFLA_LINKINFO, h, sizeof(struct ifinfomsg))) return;
    const struct ifinfomsg *i = NLMSG_DATA(h);
    ShLink *k = link_at(l, i->ifi_index, 1);
    if (!k) return;
    k->up = (i->ifi_flags & IFF_UP) && (i->ifi_flags & IFF_RUNNING);
    k->kind = i->ifi_flags & IFF_LOOPBACK ? 2 : kind_of(tb[IFLA_LINKINFO]);
    k->master = (int)u32(tb[IFLA_MASTER]);
    k->lower = (int)u32(tb[IFLA_LINK]);
    if (tb[IFLA_IFNAME]) snprintf(k->name, sizeof k->name, "%.*s", (int)RTA_PAYLOAD(tb[IFLA_IFNAME]), (const char *)RTA_DATA(tb[IFLA_IFNAME]));
}

static void feed_addr(ShLinks *l, const struct nlmsghdr *h) {
    if (h->nlmsg_len < NLMSG_LENGTH(sizeof(struct ifaddrmsg))) return;
    const struct ifaddrmsg *a = NLMSG_DATA(h);
    ShLink *k = link_at(l, (int)a->ifa_index, 1);
    if (k && (a->ifa_family == AF_INET || a->ifa_family == AF_INET6)) k->addr = 1;
}

static void feed_route(ShLinks *l, const struct nlmsghdr *h) {
    struct rtattr *tb[RTA_TABLE + 1];
    if (!attrs(tb, RTA_TABLE, h, sizeof(struct rtmsg))) return;
    const struct rtmsg *r = NLMSG_DATA(h);
    uint32_t table = tb[RTA_TABLE] ? u32(tb[RTA_TABLE]) : r->rtm_table, metric = u32(tb[RTA_PRIORITY]);
    size_t n = r->rtm_family == AF_INET ? 4 : 16;
    if ((r->rtm_family != AF_INET && r->rtm_family != AF_INET6) || r->rtm_dst_len || r->rtm_type != RTN_UNICAST || table != RT_TABLE_MAIN) return;
    const struct rtattr *g = tb[RTA_GATEWAY];
    if (!g || RTA_PAYLOAD(g) != n || !tb[RTA_OIF]) return;
    ShLink *k = link_at(l, (int)u32(tb[RTA_OIF]), 1);
    if (!k) return;
    /* the IPv4 one when there is one: a network with both must read the same every time */
    int better = !k->gw_family || (k->gw_family == AF_INET6 && r->rtm_family == AF_INET) || (k->gw_family == r->rtm_family && metric < k->metric);
    if (!better) return;
    k->gw_family = r->rtm_family;
    k->metric = metric;
    memset(k->gw, 0, sizeof k->gw);
    memcpy(k->gw, RTA_DATA(g), n);
    k->has_mac = 0;
}

static void feed_neigh(ShLinks *l, const struct nlmsghdr *h) {      /* after the routes */
    struct rtattr *tb[NDA_LLADDR + 1];
    if (!attrs(tb, NDA_LLADDR, h, sizeof(struct ndmsg))) return;
    const struct ndmsg *d = NLMSG_DATA(h);
    ShLink *k = link_at(l, d->ndm_ifindex, 0);
    size_t n = d->ndm_family == AF_INET ? 4 : 16;
    if (!k || k->gw_family != d->ndm_family || !tb[NDA_DST] || RTA_PAYLOAD(tb[NDA_DST]) != n || memcmp(RTA_DATA(tb[NDA_DST]), k->gw, n)) return;
    if (!tb[NDA_LLADDR] || RTA_PAYLOAD(tb[NDA_LLADDR]) != 6 || !(d->ndm_state & (NUD_REACHABLE | NUD_STALE | NUD_DELAY | NUD_PROBE | NUD_PERMANENT))) return;
    memcpy(k->mac, RTA_DATA(tb[NDA_LLADDR]), 6);
    k->has_mac = 1;
}

static void feed_wifi(ShLinks *l, const struct nlmsghdr *h, int scan_of) {
    struct rtattr *tb[NL80211_ATTR_SSID + 1];
    if (h->nlmsg_len < NLMSG_LENGTH(GENL_HDRLEN) || !attrs(tb, NL80211_ATTR_SSID, h, GENL_HDRLEN)) return;
    const struct genlmsghdr *g = NLMSG_DATA(h);
    ShLink *k = tb[NL80211_ATTR_IFINDEX] ? link_at(l, (int)u32(tb[NL80211_ATTR_IFINDEX]), 0) : NULL;
    if (!k) return;
    if (g->cmd == NL80211_CMD_NEW_INTERFACE) {
        k->is_wifi = 1;
        k->station = u32(tb[NL80211_ATTR_IFTYPE]) == NL80211_IFTYPE_STATION;
        const struct rtattr *s = tb[NL80211_ATTR_SSID];
        k->ssid_len = 0;
        if (s && RTA_PAYLOAD(s) >= 1 && RTA_PAYLOAD(s) <= 32) { memset(k->ssid, 0, 32); memcpy(k->ssid, RTA_DATA(s), RTA_PAYLOAD(s)); k->ssid_len = (int)RTA_PAYLOAD(s); }
    } else if (g->cmd == NL80211_CMD_NEW_SCAN_RESULTS && k->index == scan_of && tb[NL80211_ATTR_BSS]) {
        struct rtattr *b[NL80211_BSS_BEACON_IES + 1];
        nl_parse(b, NL80211_BSS_BEACON_IES, RTA_DATA(tb[NL80211_ATTR_BSS]), RTA_PAYLOAD(tb[NL80211_ATTR_BSS]));
        /* only the access point in use; with several at once (Wi-Fi 7), every one of them */
        if (!b[NL80211_BSS_STATUS] || u32(b[NL80211_BSS_STATUS]) != NL80211_BSS_STATUS_ASSOCIATED) return;
        const struct rtattr *e = b[NL80211_BSS_INFORMATION_ELEMENTS] ? b[NL80211_BSS_INFORMATION_ELEMENTS] : b[NL80211_BSS_BEACON_IES];
        int ok = e && shn_personal(RTA_DATA(e), RTA_PAYLOAD(e));
        k->personal = k->scanned ? k->personal && ok : ok;
        k->scanned = 1;
    }
}

void shn_feed(ShLinks *l, const struct nlmsghdr *h, int nl80211, int scan_of) {
    if (nl80211 > 0) { if (h->nlmsg_type == nl80211) feed_wifi(l, h, scan_of); return; }
    switch (h->nlmsg_type) {
    case RTM_NEWLINK: feed_link(l, h); break;
    case RTM_NEWADDR: feed_addr(l, h); break;
    case RTM_NEWROUTE: feed_route(l, h); break;
    case RTM_NEWNEIGH: feed_neigh(l, h); break;
    default: break;
    }
}

/* a card, or something on top of one (at most a few deep: a VLAN on a bond in a bridge) */
static int is_card(const ShLinks *l, const ShLink *k, int depth) {
    if (k->kind != 1) return k->kind == 0;
    if (depth > 6) return 1;
    for (int i = 0; i < l->n; i++) {
        const ShLink *o = &l->v[i];
        if (o != k && (o->master == k->index || (k->lower && o->index == k->lower)) && is_card(l, o, depth + 1)) return 1;
    }
    return 0;
}

int shn_networks(const ShLinks *l, ShSeen *v, int max) {
    int n = 0;
    if (l->bad) return -1;
    for (int i = 0; i < l->n; i++) {
        const ShLink *k = &l->v[i];
        if (!k->up || !k->addr || !is_card(l, k, 0)) continue;
        if (n == max) return -1;
        ShSeen *s = &v[n++];
        memset(s, 0, sizeof *s);
        s->ifindex = k->index;
        memcpy(s->ifname, k->name, sizeof s->ifname);
        s->net.wifi = k->is_wifi || k->wifi_dir;
        s->net.ssid_len = k->ssid_len;
        memcpy(s->net.ssid, k->ssid, 32);
        s->net.family = k->gw_family ? k->gw_family : AF_INET;
        memcpy(s->net.gw, k->gw, 16);
        memcpy(s->net.mac, k->mac, 6);
        s->why = s->net.wifi && (!k->station || !k->ssid_len || !k->scanned || !k->personal) ? SHN_OPEN : !k->gw_family || !k->has_mac ? SHN_ROUTER : SHN_FULL;
    }
    return n;
}

/* ---- asking ---- */

typedef struct { ShLinks *l; int fam, scan; } Feed;
static void feed_cb(const struct nlmsghdr *h, void *ud) { Feed *f = ud; shn_feed(f->l, h, f->fam, f->scan); }

int shn_open(ShLook *k) {
    struct timeval tv = { .tv_sec = 5 };        /* a driver that doesn't answer isn't a known network */
    k->rt = nl_open(NETLINK_ROUTE, 0);
    k->ge = nl_open(NETLINK_GENERIC, 0);
    k->nl80211 = -1;
    if (k->rt >= 0) setsockopt(k->rt, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    if (k->ge >= 0) setsockopt(k->ge, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    return k->rt < 0 || k->ge < 0 ? (shn_close(k), -1) : 0;
}
void shn_close(ShLook *k) {
    if (k->rt >= 0) close(k->rt);
    if (k->ge >= 0) close(k->ge);
    k->rt = k->ge = -1;
}

int shn_look(ShLook *k, ShSeen *v, int max) {
    static const uint16_t dumps[] = { RTM_GETLINK, RTM_GETADDR, RTM_GETROUTE, RTM_GETNEIGH };
    ShLinks *l = &k->links;
    memset(l, 0, sizeof *l);
    for (int i = 0; i < 4; i++) {
        NlMsg m;
        /* the body of every one of these requests starts with the family, all of them here */
        union { struct ifinfomsg link; struct ifaddrmsg addr; struct rtmsg route; struct ndmsg neigh; } b;
        static const size_t size[] = { sizeof b.link, sizeof b.addr, sizeof b.route, sizeof b.neigh };
        memset(&b, 0, sizeof b);
        Feed f = { l, 0, 0 };
        nlm_init(&m, dumps[i], NLM_F_DUMP);
        nlm_put(&m, &b, size[i]);
        if (nl_dump(k->rt, &m, feed_cb, &f) < 0) return -1;
    }
    /* the Wi-Fi modules may arrive after this started, so its family is asked for each time it isn't known */
    if (k->nl80211 <= 0) k->nl80211 = genl_family(k->ge, NL80211_GENL_NAME);
    for (int i = 0; i < l->n; i++) {
        ShLink *c = &l->v[i];
        char p[64];
        if (!c->up || !c->addr || c->kind) continue;
        snprintf(p, sizeof p, "/sys/class/net/%s/wireless", c->name);
        c->wifi_dir = !access(p, F_OK);
        if (k->nl80211 <= 0) continue;
        for (int pass = 0; pass < 2; pass++) {
            NlMsg m;
            struct genlmsghdr g = { .cmd = pass ? NL80211_CMD_GET_SCAN : NL80211_CMD_GET_INTERFACE };
            Feed f = { l, k->nl80211, c->index };
            if (pass && !c->is_wifi) break;
            nlm_init(&m, (uint16_t)k->nl80211, pass ? NLM_F_DUMP : 0);
            nlm_put(&m, &g, sizeof g);
            nlm_attr_u32(&m, NL80211_ATTR_IFINDEX, (uint32_t)c->index);
            int r = nl_dump(k->ge, &m, feed_cb, &f);
            /* a card that isn't a Wi-Fi answers with an error to the first; a Wi-Fi whose answer fails stays "not personal" */
            if (r < 0) { if (pass || c->wifi_dir) c->is_wifi = 1; break; }
        }
    }
    return shn_networks(l, v, max);
}
