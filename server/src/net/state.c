/* state.c — network state without root, for lord-server: interfaces, addresses, routes,
 * counters (rtnetlink dumps), DNS, who manages each interface, and change notifications. */
#include "net.h"
#include "netpriv.h"
#include "ifdtake.h"
#include "../errcode.h"

#include <limits.h>
#include <net/if.h>                 /* before the linux/ ones */

#include <arpa/inet.h>
#include <dirent.h>
#include <pthread.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/if_arp.h>
#include <linux/genetlink.h>
#include <linux/if_link.h>
#include <linux/netlink.h>
#include <linux/nl80211.h>
#include <linux/rtnetlink.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* ---- who manages an interface ---- */

/* systemd-networkd configures it (its state file says something other than "unmanaged"), or
 * it appears in /etc/network/interfaces (ifupdown). networkd's state format isn't
 * public, but it has been stable for years; if it changes, the interface shows as free and
 * nothing bad happens (LordOS only touches it if the user configures it). */
/* The three readers take a root to look under ("" on the real system): tests/net_test.c "managers" gives them a folder
 * of fixture files (issue #325: which manager holds an interface must be told, not guessed). */
static int networkd_manages(const char *root, int ifindex) {
    char path[PATH_MAX], line[128];
    snprintf(path, sizeof path, "%s/run/systemd/netif/links/%d", root, ifindex);
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    int managed = 0;
    while (fgets(line, sizeof line, f))
        if (!strncmp(line, "ADMIN_STATE=", 12)) {
            line[strcspn(line, "\n")] = 0;
            managed = strcmp(line + 12, "unmanaged") && strcmp(line + 12, "pending") && strcmp(line + 12, "initialized");
        }
    fclose(f);
    return managed;
}

/* NetworkManager (Raspberry Pi OS, most desktop distributions, netplan with renderer NetworkManager)
 * writes one keyfile per device under /run/NetworkManager/devices/<ifindex> with "managed=true" while it
 * drives it. Read without D-Bus; if NetworkManager isn't running the folder is gone (it lives in /run). */
static int networkmanager_manages(const char *root, int ifindex) {
    char path[PATH_MAX], line[128];
    snprintf(path, sizeof path, "%s/run/NetworkManager/devices/%d", root, ifindex);
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    int managed = 0;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\n")] = 0;
        if (!strcmp(line, "managed=true")) managed = 1;
    }
    fclose(f);
    return managed;
}

/* ---- a wpa_supplicant or DHCP client the system runs for it (issue #350) ---- */

int net_proc_holds(const char *comm, const char *cmdline, size_t len, long uid, const char *ifname) {
    if (uid != 0 || !comm || !cmdline || !ifname || !*ifname) return NET_MGR_NONE;
    size_t cl = strcspn(comm, "\n");
    int kind = cl == 14 && !strncmp(comm, "wpa_supplicant", 14) ? NET_MGR_WPA : cl == 8 && !strncmp(comm, "dhclient", 8) ? NET_MGR_DHCLIENT
             : cl == 6 && !strncmp(comm, "dhcpcd", 6) ? NET_MGR_DHCPCD : NET_MGR_NONE;
    if (kind == NET_MGR_NONE) return NET_MGR_NONE;
    char want[24];
    snprintf(want, sizeof want, "-i%s", ifname);
    int named = 0;
    size_t i = 0;
    /* argv[0] is the program, except for dhcpcd, whose title replaces it */
    if (kind != NET_MGR_DHCPCD) { while (i < len && cmdline[i]) i++; i++; }
    for (; i < len;) {
        const char *a = cmdline + i;
        size_t n = strnlen(a, len - i);
        /* LordOS's own wpa_supplicant: its configuration and pid file are under NET_RUN_DIR */
        if (kind == NET_MGR_WPA && n > strlen(NET_RUN_DIR) && !strncmp(a, NET_RUN_DIR "/", strlen(NET_RUN_DIR) + 1)) return NET_MGR_NONE;
        /* dhcpcd writes its state into its title ("dhcpcd: wlan0 [ip4]"): the words count one by one */
        for (size_t j = 0; j < n;) {
            size_t k = kind == NET_MGR_DHCPCD ? strcspn(a + j, " []") : n - j;
            if (k > n - j) k = n - j;
            if ((k == strlen(ifname) && !strncmp(a + j, ifname, k)) || (k == strlen(want) && !strncmp(a + j, want, k))) named = 1;
            j += k + 1;
        }
        i += n + 1;
    }
    return named ? kind : NET_MGR_NONE;
}

/* The candidates in /proc, read once for every interface asked about within a quarter of a second (the shell asks
 * for all of them on every refresh). */
#define PROC_TTL_MS 250
/* Only root's processes take a place in the table (any account can name a process wpa_supplicant and start many); if
 * root's own still don't fit, every interface is taken as held (overflow): failing closed, never starting a second
 * supplicant beside one that wasn't recorded. */
typedef struct { int pid; long uid; char comm[20]; char args[1024]; size_t len; } ProcSeen;
#define PROC_SEEN_MAX 64
static struct { char root[PATH_MAX]; long ms; int n, valid, overflow; ProcSeen v[PROC_SEEN_MAX]; } proc_cache;
/* lord-server reads interfaces on a worker (netcache.c, issue #369): the table is shared, so it is used under a lock */
static pthread_mutex_t proc_mu = PTHREAD_MUTEX_INITIALIZER;

static long now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

void net_proc_forget(void) { pthread_mutex_lock(&proc_mu); proc_cache.valid = 0; pthread_mutex_unlock(&proc_mu); }

static size_t read_small(const char *path, char *buf, size_t n) {
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return 0;
    ssize_t r = read(fd, buf, n - 1);
    close(fd);
    if (r <= 0) return 0;
    buf[r] = 0;
    return (size_t)r;
}

static void proc_scan(const char *root) {
    long t = now_ms();
    if (proc_cache.valid && !strcmp(proc_cache.root, root) && t - proc_cache.ms < PROC_TTL_MS) return;
    proc_cache.n = 0;
    proc_cache.overflow = 0;
    proc_cache.valid = 1;
    proc_cache.ms = t;
    snprintf(proc_cache.root, sizeof proc_cache.root, "%s", root);
    char dir[PATH_MAX];
    snprintf(dir, sizeof dir, "%s/proc", root);
    DIR *d = opendir(dir);
    struct dirent *e;
    while (d && (e = readdir(d))) {
        char *end;
        long pid = strtol(e->d_name, &end, 10);
        if (*end || pid <= 0) continue;
        char p[PATH_MAX + 64], comm[20];
        snprintf(p, sizeof p, "%s/%ld/comm", dir, pid);
        if (!read_small(p, comm, sizeof comm)) continue;
        comm[strcspn(comm, "\n")] = 0;
        if (strcmp(comm, "wpa_supplicant") && strcmp(comm, "dhclient") && strcmp(comm, "dhcpcd")) continue;
        /* root's only: real and effective uid 0 ("Uid:\t<real>\t<effective>\t…") */
        char st[2048];
        snprintf(p, sizeof p, "%s/%ld/status", dir, pid);
        const char *u = read_small(p, st, sizeof st) ? strstr(st, "\nUid:") : NULL;
        if (!u) continue;
        char *q;
        long ruid = strtol(u + 5, &q, 10), euid = strtol(q, NULL, 10);
        if (ruid != 0 || euid != 0) continue;
        if (proc_cache.n == PROC_SEEN_MAX) { proc_cache.overflow = 1; break; }
        ProcSeen *s = &proc_cache.v[proc_cache.n];
        snprintf(p, sizeof p, "%s/%ld/cmdline", dir, pid);
        s->len = read_small(p, s->args, sizeof s->args);
        if (!s->len) continue;
        s->uid = 0;
        s->pid = (int)pid;
        snprintf(s->comm, sizeof s->comm, "%s", comm);
        proc_cache.n++;
    }
    if (d) closedir(d);
}

int net_foreign_pids(const char *root, const char *ifname, int kind, int *pids, int max) {
    if (!root || !ifname || strlen(root) > PATH_MAX - 128) return 0;
    pthread_mutex_lock(&proc_mu);
    proc_scan(root);
    int n = 0;
    for (int i = 0; i < proc_cache.n && n < max; i++) {
        ProcSeen *s = &proc_cache.v[i];
        int k = net_proc_holds(s->comm, s->args, s->len, s->uid, ifname);
        if (k != NET_MGR_NONE && (!kind || k == kind)) pids[n++] = s->pid;
    }
    pthread_mutex_unlock(&proc_mu);
    return n;
}

static int foreign_kind_locked(const char *root, const char *ifname) {
    proc_scan(root);
    if (proc_cache.overflow) return NET_MGR_WPA;           /* more of root's than the table holds: held (fail closed) */
    int best = NET_MGR_NONE;
    for (int i = 0; i < proc_cache.n; i++) {
        ProcSeen *s = &proc_cache.v[i];
        int k = net_proc_holds(s->comm, s->args, s->len, s->uid, ifname);
        if (k == NET_MGR_WPA) return k;                    /* the radio's owner says more than its DHCP client */
        if (k != NET_MGR_NONE && best == NET_MGR_NONE) best = k;
    }
    return best;
}

static int foreign_kind(const char *root, const char *ifname) {
    pthread_mutex_lock(&proc_mu);
    int k = foreign_kind_locked(root, ifname);
    pthread_mutex_unlock(&proc_mu);
    return k;
}

/* Who configures the interface, looking under root: NET_MGR_*. An interface is LordOS's to configure only at
 * NET_MGR_NONE. */
int net_system_manager_at(const char *root, int ifindex, const char *ifname) {
    if (!root || strlen(root) > PATH_MAX - 128) return NET_MGR_NONE;
    if (!strcmp(ifname, "lo")) return NET_MGR_LOOPBACK;
    if (ifindex && networkd_manages(root, ifindex)) return NET_MGR_NETWORKD;
    if (ifindex && networkmanager_manages(root, ifindex)) return NET_MGR_NETWORKMANAGER;
    /* /etc/network/interfaces only counts if ifupdown is installed (live-boot writes that
     * file even without ifupdown: the interface would be left with nobody configuring it). Its lines, or its own
     * record of having brought the interface up (issue #350: the Debian installer's file holds the Wi-Fi password, is
     * 0600 and the shell can't read it; and lines edited away by hand leave ifup's processes running) */
    char a[PATH_MAX], b[PATH_MAX];
    snprintf(a, sizeof a, "%s/sbin/ifup", root);
    snprintf(b, sizeof b, "%s/usr/sbin/ifup", root);
    if ((!access(a, X_OK) || !access(b, X_OK)) && (ifd_names(root, ifname) || ifd_state_up(root, ifname))) return NET_MGR_IFUPDOWN;
    return foreign_kind(root, ifname);
}

int net_system_manager(const char *ifname) { return net_system_manager_at("", (int)if_nametoindex(ifname), ifname); }

/* The manager's own name, as its documentation writes it (a proper noun, shown as it is in every language), and a
 * closed word for the state the shell reads. */
const char *net_manager_name(int m) {
    return m == NET_MGR_NETWORKD ? "systemd-networkd" : m == NET_MGR_NETWORKMANAGER ? "NetworkManager" : m == NET_MGR_IFUPDOWN ? "ifupdown" :
           m == NET_MGR_WPA ? "wpa_supplicant" : m == NET_MGR_DHCLIENT ? "dhclient" : m == NET_MGR_DHCPCD ? "dhcpcd" : "";
}
const char *net_manager_word(int m) {
    return m == NET_MGR_NETWORKD ? "networkd" : m == NET_MGR_NETWORKMANAGER ? "networkmanager" : m == NET_MGR_IFUPDOWN ? "ifupdown" :
           m == NET_MGR_WPA ? "wpa_supplicant" : m == NET_MGR_DHCLIENT ? "dhclient" : m == NET_MGR_DHCPCD ? "dhcpcd" :
           m == NET_MGR_LOOPBACK ? "loopback" : "";
}

int managed_by_system(const char *ifname) { return net_system_manager(ifname) != NET_MGR_NONE; }

int resolved_active(void) {
    char buf[64];
    ssize_t n = readlink("/etc/resolv.conf", buf, sizeof buf - 1);
    if (n <= 0) return 0;
    buf[n] = 0;
    return strstr(buf, "systemd/resolve") != NULL && access("/run/systemd/resolve/resolv.conf", R_OK) == 0;
}

/* ---- dumps ---- */

typedef struct {
    int index, flags, arphrd, mtu, master;
    char name[IFNAMSIZ], kind[24], mac[24], oper[12];
    struct rtnl_link_stats64 st;
    int has_st;
} Link;

typedef struct { Link *v; int n, cap; } Links;

static const char *oper_name(int o) {
    static const char *const n[] = { "unknown", "notpresent", "down", "lowerlayerdown", "testing", "dormant", "up" };
    return o >= 0 && o <= 6 ? n[o] : "unknown";
}

static void link_cb(const struct nlmsghdr *h, void *ud) {
    Links *l = ud;
    if (h->nlmsg_type != RTM_NEWLINK) return;
    if (l->n == l->cap) {
        int cap = l->cap ? l->cap * 2 : 16;
        Link *v = realloc(l->v, sizeof *v * (size_t)cap);
        if (!v) return;
        l->v = v; l->cap = cap;
    }
    struct ifinfomsg *ifi = NLMSG_DATA(h);
    struct rtattr *tb[IFLA_MAX + 1];
    nl_parse(tb, IFLA_MAX, IFLA_RTA(ifi), IFLA_PAYLOAD(h));
    Link *k = &l->v[l->n];
    memset(k, 0, sizeof *k);
    k->index = ifi->ifi_index;
    k->flags = (int)ifi->ifi_flags;
    k->arphrd = ifi->ifi_type;
    if (!tb[IFLA_IFNAME]) return;
    snprintf(k->name, sizeof k->name, "%s", (char *)RTA_DATA(tb[IFLA_IFNAME]));
    if (tb[IFLA_MTU]) k->mtu = (int)*(uint32_t *)RTA_DATA(tb[IFLA_MTU]);
    if (tb[IFLA_MASTER]) k->master = (int)*(uint32_t *)RTA_DATA(tb[IFLA_MASTER]);
    snprintf(k->oper, sizeof k->oper, "%s", tb[IFLA_OPERSTATE] ? oper_name(*(uint8_t *)RTA_DATA(tb[IFLA_OPERSTATE])) : "unknown");
    if (tb[IFLA_ADDRESS] && RTA_PAYLOAD(tb[IFLA_ADDRESS]) == 6) {
        const uint8_t *m = RTA_DATA(tb[IFLA_ADDRESS]);
        snprintf(k->mac, sizeof k->mac, "%02x:%02x:%02x:%02x:%02x:%02x", m[0], m[1], m[2], m[3], m[4], m[5]);
    }
    if (tb[IFLA_STATS64] && RTA_PAYLOAD(tb[IFLA_STATS64]) >= sizeof k->st) { memcpy(&k->st, RTA_DATA(tb[IFLA_STATS64]), sizeof k->st); k->has_st = 1; }
    if (tb[IFLA_LINKINFO]) {
        struct rtattr *li[IFLA_INFO_MAX + 1];
        nl_parse(li, IFLA_INFO_MAX, RTA_DATA(tb[IFLA_LINKINFO]), RTA_PAYLOAD(tb[IFLA_LINKINFO]));
        if (li[IFLA_INFO_KIND]) {
            size_t n = RTA_PAYLOAD(li[IFLA_INFO_KIND]);
            if (n >= sizeof k->kind) n = sizeof k->kind - 1;
            memcpy(k->kind, RTA_DATA(li[IFLA_INFO_KIND]), n);
            k->kind[n] = 0;
        }
    }
    l->n++;
}

static int dump_links(Links *l) {
    int fd = nl_open(NETLINK_ROUTE, 0);
    if (fd < 0) return -1;
    NlMsg m;
    nlm_init(&m, RTM_GETLINK, NLM_F_DUMP);
    struct ifinfomsg ifi = { .ifi_family = AF_UNSPEC };
    nlm_put(&m, &ifi, sizeof ifi);
    int r = nl_dump(fd, &m, link_cb, l);
    close(fd);
    return r;
}

typedef struct { Buf *b; int ifindex; int first; } AddrCtx;

static void addr_cb(const struct nlmsghdr *h, void *ud) {
    AddrCtx *c = ud;
    if (h->nlmsg_type != RTM_NEWADDR) return;
    struct ifaddrmsg *ifa = NLMSG_DATA(h);
    if ((int)ifa->ifa_index != c->ifindex) return;
    struct rtattr *tb[IFA_MAX + 1];
    nl_parse(tb, IFA_MAX, IFA_RTA(ifa), IFA_PAYLOAD(h));
    struct rtattr *a = tb[IFA_LOCAL] ? tb[IFA_LOCAL] : tb[IFA_ADDRESS];
    if (!a) return;
    char ip[64];
    fmt_ip(ifa->ifa_family, RTA_DATA(a), ip, sizeof ip);
    uint32_t flags = tb[IFA_FLAGS] ? *(uint32_t *)RTA_DATA(tb[IFA_FLAGS]) : ifa->ifa_flags;
    const char *scope = ifa->ifa_scope == RT_SCOPE_UNIVERSE ? "global" : ifa->ifa_scope == RT_SCOPE_LINK ? "link" : ifa->ifa_scope == RT_SCOPE_HOST ? "host" : "site";
    long valid = -1;
    if (tb[IFA_CACHEINFO]) {
        struct ifa_cacheinfo *ci = RTA_DATA(tb[IFA_CACHEINFO]);
        if (ci->ifa_valid != 0xFFFFFFFFu) valid = ci->ifa_valid;
    }
    buf_printf(c->b, "%s{\"family\":%d,\"address\":\"%s\",\"prefix\":%d,\"scope\":\"%s\",\"dynamic\":%s,\"validLifetime\":%ld}",
               c->first ? "" : ",", ifa->ifa_family == AF_INET ? 4 : 6, ip, ifa->ifa_prefixlen, scope,
               (flags & IFA_F_PERMANENT) ? "false" : "true", valid);
    c->first = 0;
}

static void dump_addrs(int fd, Buf *b, int ifindex) {
    AddrCtx c = { b, ifindex, 1 };
    NlMsg m;
    nlm_init(&m, RTM_GETADDR, NLM_F_DUMP);
    struct ifaddrmsg ifa = { .ifa_family = AF_UNSPEC };
    nlm_put(&m, &ifa, sizeof ifa);
    nl_dump(fd, &m, addr_cb, &c);
}

static const char *link_type(const Link *k) {
    char p[96];
    if (k->arphrd == ARPHRD_LOOPBACK) return "loopback";
    if (!strcmp(k->kind, "wireguard")) return "wireguard";
    if (!strcmp(k->kind, "tun")) return "tun";
    if (!strcmp(k->kind, "bridge")) return "bridge";
    if (k->kind[0]) return k->kind;                     /* veth, vlan, bond, dummy... */
    snprintf(p, sizeof p, "/sys/class/net/%s/wireless", k->name);
    if (access(p, F_OK) == 0) return "wifi";
    snprintf(p, sizeof p, "/sys/class/net/%s/phy80211", k->name);
    if (access(p, F_OK) == 0) return "wifi";
    if (k->arphrd == ARPHRD_ETHER) return "ethernet";
    if (k->arphrd == ARPHRD_NONE) return "tun";
    return "other";
}

char *net_if_config_json(const char *ifname) {
    if (!valid_ifname(ifname)) return NULL;
    char path[128];
    snprintf(path, sizeof path, NET_IF_DIR "/%s.conf", ifname);
    char *t = read_file(path, 8192, NULL);
    Buf b = {0};
    if (!t) { buf_printf(&b, "null"); return b.p; }
    char v[256];
    kv_get(t, "method", 0, v, sizeof v);
    buf_printf(&b, "{\"method\":");
    buf_json_str(&b, v);
    buf_printf(&b, ",\"addresses\":[");
    for (int i = 0; kv_get(t, "address", i, v, sizeof v); i++) { if (i) buf_printf(&b, ","); buf_json_str(&b, v); }
    kv_get(t, "gateway", 0, v, sizeof v);
    buf_printf(&b, "],\"gateway\":");
    buf_json_str(&b, v);
    buf_printf(&b, ",\"dns\":[");
    for (int i = 0; kv_get(t, "dns", i, v, sizeof v); i++) { if (i) buf_printf(&b, ","); buf_json_str(&b, v); }
    buf_printf(&b, "]}");
    free(t);
    if (b.oom) { buf_free(&b); return NULL; }
    return b.p;
}

/* The signal level (dBm) of a Wi-Fi interface in /proc/net/wireless (issue #114: the bars on the Control Center's Wi-Fi
 * icon). A line is "  wlan0: 0000   54.  -56.  -256 ..." (status, link quality, level, noise); the kernel prints the level
 * in dBm, a '.' after it when it was updated. Returns 1 and *dbm when the line is there and the level is a real reading
 * (-110..-1 dBm: an interface that is not associated says 0 or -256); 0 otherwise. Never reads past the line. */
int net_wireless_level(const char *text, const char *ifname, int *dbm) {
    size_t nl = ifname ? strlen(ifname) : 0;
    if (!text || !nl || nl >= IFNAMSIZ) return 0;
    for (const char *l = text; *l;) {
        const char *e = strchr(l, '\n');
        const char *end_line = e ? e : l + strlen(l);
        const char *p = l;
        while (p < end_line && *p == ' ') p++;
        if ((size_t)(end_line - p) > nl && !strncmp(p, ifname, nl) && p[nl] == ':') {
            p += nl + 1;
            long v[3];
            for (int i = 0; i < 3; i++) {            /* status (hex), link quality, level */
                while (p < end_line && *p == ' ') p++;
                if (p >= end_line) return 0;
                char *end;
                v[i] = strtol(p, &end, i == 0 ? 16 : 10);
                if (end == p || end > end_line) return 0;
                p = end;
                if (p < end_line && (*p == '.' || *p == '*')) p++;     /* updated / invalid marks */
            }
            if (v[2] < -110 || v[2] > -1) return 0;
            *dbm = (int)v[2];
            return 1;
        }
        if (!e) break;
        l = e + 1;
    }
    return 0;
}

int net_ssid_text(const unsigned char *raw, size_t len, char *out, size_t n) {
    if (n) out[0] = 0;
    if (!raw || !len || len > 32 || len >= n) return 0;
    for (size_t i = 0; i < len;) {
        unsigned char c = raw[i];
        size_t k = c < 0x80 ? 1 : (c & 0xe0) == 0xc0 ? 2 : (c & 0xf0) == 0xe0 ? 3 : (c & 0xf8) == 0xf0 ? 4 : 0;
        if (!k || i + k > len) return 0;
        if (k == 1 && (c < 0x20 || c == 0x7f)) return 0;
        uint32_t cp = k == 1 ? c : k == 2 ? (c & 0x1fu) : k == 3 ? (c & 0x0fu) : (c & 0x07u);
        for (size_t j = 1; j < k; j++) {
            if ((raw[i + j] & 0xc0) != 0x80) return 0;
            cp = (cp << 6) | (raw[i + j] & 0x3fu);
        }
        /* overlong forms, surrogates, past U+10FFFF and the C1 controls */
        if ((k == 2 && cp < 0x80) || (k == 3 && cp < 0x800) || (k == 4 && cp < 0x10000) ||
            (cp >= 0xd800 && cp <= 0xdfff) || cp > 0x10ffff || (cp >= 0x80 && cp < 0xa0)) return 0;
        i += k;
    }
    memcpy(out, raw, len);
    out[len] = 0;
    return 1;
}

/* The network a Wi-Fi interface is joined to (issue #192: its name under the Control Center's Wi-Fi tile), from
 * nl80211's GET_INTERFACE, which needs no privilege (like `iw dev`): the kernel adds NL80211_ATTR_SSID while a
 * station is associated. Read only; one request per Wi-Fi interface on a socket opened once per call. */
typedef struct { char ssid[33]; } SsidReply;

static void ssid_cb(const struct nlmsghdr *h, void *ud) {
    if (h->nlmsg_len < NLMSG_HDRLEN + GENL_HDRLEN) return;
    struct rtattr *tb[NL80211_ATTR_SSID + 1];
    nl_parse(tb, NL80211_ATTR_SSID, (char *)NLMSG_DATA(h) + GENL_HDRLEN, h->nlmsg_len - NLMSG_HDRLEN - GENL_HDRLEN);
    struct rtattr *a = tb[NL80211_ATTR_SSID];
    SsidReply *r = ud;
    if (a && RTA_PAYLOAD(a) <= 32) net_ssid_text(RTA_DATA(a), RTA_PAYLOAD(a), r->ssid, sizeof r->ssid);
}

static int wifi_ssid(int gfd, int fam, int ifindex, char *out, size_t n) {
    if (gfd < 0 || fam < 0) return 0;
    NlMsg m;
    nlm_init(&m, (uint16_t)fam, 0);
    struct genlmsghdr g = { .cmd = NL80211_CMD_GET_INTERFACE, .version = 0 };
    nlm_put(&m, &g, sizeof g);
    nlm_attr_u32(&m, NL80211_ATTR_IFINDEX, (uint32_t)ifindex);
    SsidReply r = { "" };
    if (nl_dump(gfd, &m, ssid_cb, &r) < 0 || !r.ssid[0]) return 0;
    snprintf(out, n, "%s", r.ssid);
    return 1;
}

char *net_interfaces_json(void) {
    Links l = {0};
    if (dump_links(&l) < 0) { free(l.v); return NULL; }
    int fd = nl_open(NETLINK_ROUTE, 0);
    Buf b = {0};
    char *wireless = NULL;                  /* /proc/net/wireless, read once when there is a Wi-Fi interface */
    int wireless_read = 0;
    int gfd = -1, nl80211 = -1;             /* nl80211, opened once when there is a Wi-Fi interface (-2: not there) */
    buf_printf(&b, "[");
    for (int i = 0; i < l.n; i++) {
        Link *k = &l.v[i];
        const char *type = link_type(k);
        char conf[128];
        snprintf(conf, sizeof conf, NET_IF_DIR "/%s.conf", k->name);
        int mgr = net_system_manager(k->name);
        const char *managed = mgr != NET_MGR_NONE ? "system" : access(conf, F_OK) == 0 ? "lordos" : "none";
        if (!strcmp(type, "wireguard") || !strcmp(type, "tun")) {
            /* those of LordOS's VPNs */
            char meta[128];
            snprintf(meta, sizeof meta, NET_RUN_DIR "/vpn/%s", k->name);
            if (access(meta, F_OK) == 0) managed = "lordos";
        }
        char master[IFNAMSIZ] = "";
        if (k->master) if_indextoname((unsigned)k->master, master);
        buf_printf(&b, "%s{\"name\":", i ? "," : "");
        buf_json_str(&b, k->name);
        buf_printf(&b, ",\"index\":%d,\"type\":\"%s\",\"kind\":", k->index, type);
        buf_json_str(&b, k->kind);
        buf_printf(&b, ",\"up\":%s,\"carrier\":%s,\"operstate\":\"%s\",\"mac\":\"%s\",\"mtu\":%d,\"master\":",
                   (k->flags & IFF_UP) ? "true" : "false", (k->flags & IFF_LOWER_UP) ? "true" : "false", k->oper, k->mac, k->mtu);
        buf_json_str(&b, master);
        buf_printf(&b, ",\"manager\":\"%s\"", net_manager_word(mgr));        /* who holds a "system" one (#325) */
        buf_printf(&b, ",\"managed\":\"%s\",\"rxBytes\":%llu,\"txBytes\":%llu,\"rxPackets\":%llu,\"txPackets\":%llu,\"rxErrors\":%llu,\"txErrors\":%llu,\"addresses\":[",
                   managed, (unsigned long long)k->st.rx_bytes, (unsigned long long)k->st.tx_bytes,
                   (unsigned long long)k->st.rx_packets, (unsigned long long)k->st.tx_packets,
                   (unsigned long long)k->st.rx_errors, (unsigned long long)k->st.tx_errors);
        if (fd >= 0) dump_addrs(fd, &b, k->index);
        char *cfg = net_if_config_json(k->name);
        buf_printf(&b, "],\"config\":%s", cfg ? cfg : "null");
        free(cfg);
        int dbm;
        if (!strcmp(type, "wifi")) {
            if (!wireless_read) { wireless = read_file("/proc/net/wireless", 16384, NULL); wireless_read = 1; }
            if (net_wireless_level(wireless, k->name, &dbm)) buf_printf(&b, ",\"signal\":%d", dbm);
            if (nl80211 == -1) {
                gfd = nl_open(NETLINK_GENERIC, 0);
                nl80211 = gfd >= 0 ? genl_family(gfd, NL80211_GENL_NAME) : -2;
                if (nl80211 < 0) nl80211 = -2;
            }
            char ssid[33];
            if (nl80211 >= 0 && wifi_ssid(gfd, nl80211, k->index, ssid, sizeof ssid)) {
                buf_printf(&b, ",\"ssid\":");
                buf_json_str(&b, ssid);
            }
        }
        buf_printf(&b, "}");
    }
    buf_printf(&b, "]");
    free(wireless);
    if (gfd >= 0) close(gfd);
    if (fd >= 0) close(fd);
    free(l.v);
    if (b.oom) { buf_free(&b); return NULL; }
    return b.p;
}

typedef struct { Buf *b; int first; } RouteCtx;

static void route_cb(const struct nlmsghdr *h, void *ud) {
    RouteCtx *c = ud;
    if (h->nlmsg_type != RTM_NEWROUTE) return;
    struct rtmsg *rt = NLMSG_DATA(h);
    struct rtattr *tb[RTA_MAX + 1];
    nl_parse(tb, RTA_MAX, RTM_RTA(rt), RTM_PAYLOAD(h));
    uint32_t table = tb[RTA_TABLE] ? *(uint32_t *)RTA_DATA(tb[RTA_TABLE]) : rt->rtm_table;
    if (rt->rtm_type != RTN_UNICAST || table == RT_TABLE_LOCAL) return;
    if (rt->rtm_family == AF_INET6 && rt->rtm_dst_len == 64 && tb[RTA_DST] && ((uint8_t *)RTA_DATA(tb[RTA_DST]))[0] == 0xfe) return;
    char dst[80] = "default", gw[64] = "", dev[IFNAMSIZ] = "";
    if (rt->rtm_dst_len && tb[RTA_DST]) {
        char ip[64];
        fmt_ip(rt->rtm_family, RTA_DATA(tb[RTA_DST]), ip, sizeof ip);
        snprintf(dst, sizeof dst, "%s/%d", ip, rt->rtm_dst_len);
    }
    if (tb[RTA_GATEWAY]) fmt_ip(rt->rtm_family, RTA_DATA(tb[RTA_GATEWAY]), gw, sizeof gw);
    if (tb[RTA_OIF]) if_indextoname(*(uint32_t *)RTA_DATA(tb[RTA_OIF]), dev);
    uint32_t metric = tb[RTA_PRIORITY] ? *(uint32_t *)RTA_DATA(tb[RTA_PRIORITY]) : 0;
    const char *proto;
    char pbuf[12];
    switch (rt->rtm_protocol) {
    case RTPROT_KERNEL: proto = "kernel"; break;
    case RTPROT_BOOT: proto = "boot"; break;
    case RTPROT_STATIC: proto = "static"; break;
    case RTPROT_DHCP: proto = "dhcp"; break;
    case RTPROT_RA: proto = "ra"; break;
    default: snprintf(pbuf, sizeof pbuf, "%d", rt->rtm_protocol); proto = pbuf;
    }
    buf_printf(c->b, "%s{\"family\":%d,\"dst\":\"%s\",\"gateway\":\"%s\",\"dev\":\"%s\",\"metric\":%u,\"table\":%u,\"protocol\":\"%s\"}",
               c->first ? "" : ",", rt->rtm_family == AF_INET ? 4 : 6, dst, gw, dev, metric, table, proto);
    c->first = 0;
}

char *net_routes_json(void) {
    int fd = nl_open(NETLINK_ROUTE, 0);
    if (fd < 0) return NULL;
    Buf b = {0};
    buf_printf(&b, "[");
    RouteCtx c = { &b, 1 };
    int fams[2] = { AF_INET, AF_INET6 };
    for (int i = 0; i < 2; i++) {
        NlMsg m;
        nlm_init(&m, RTM_GETROUTE, NLM_F_DUMP);
        struct rtmsg rt = { .rtm_family = (uint8_t)fams[i] };
        nlm_put(&m, &rt, sizeof rt);
        nl_dump(fd, &m, route_cb, &c);
    }
    buf_printf(&b, "]");
    close(fd);
    if (b.oom) { buf_free(&b); return NULL; }
    return b.p;
}

char *net_dns_json(void) {
    int resolved = resolved_active();
    const char *path = resolved ? "/run/systemd/resolve/resolv.conf" : "/etc/resolv.conf";
    FILE *f = fopen(path, "r");
    Buf b = {0};
    buf_printf(&b, "{\"source\":\"%s\",\"servers\":[", resolved ? "systemd-resolved" : "resolv.conf");
    char line[512], search[512] = "";
    int n = 0;
    while (f && fgets(line, sizeof line, f)) {
        char w[16], v[256];
        if (sscanf(line, "%15s %255s", w, v) != 2) continue;
        if (!strcmp(w, "nameserver")) { if (n++) buf_printf(&b, ","); buf_json_str(&b, v); }
        if (!strcmp(w, "search") || !strcmp(w, "domain")) {
            char *rest = line + strlen(w);
            rest[strcspn(rest, "\n")] = 0;
            snprintf(search, sizeof search, "%s", rest);
        }
    }
    if (f) fclose(f);
    buf_printf(&b, "],\"search\":[");
    n = 0;
    for (char *tok = strtok(search, " \t"); tok; tok = strtok(NULL, " \t")) { if (n++) buf_printf(&b, ","); buf_json_str(&b, tok); }
    buf_printf(&b, "]}");
    if (b.oom) { buf_free(&b); return NULL; }
    return b.p;
}

/* Concatenates the (public) .json files of a folder into an array. */
static char *dir_json_array(const char *dir) {
    Buf b = {0};
    buf_printf(&b, "[");
    DIR *d = opendir(dir);
    struct dirent *e;
    int n = 0;
    while (d && (e = readdir(d))) {
        size_t l = strlen(e->d_name);
        if (e->d_name[0] == '.' || l < 6 || strcmp(e->d_name + l - 5, ".json")) continue;
        char p[512];
        snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
        char *t = read_file(p, 8192, NULL);
        if (!t || t[0] != '{') { free(t); continue; }
        t[strcspn(t, "\n")] = 0;
        buf_printf(&b, "%s%s", n++ ? "," : "", t);
        free(t);
    }
    if (d) closedir(d);
    buf_printf(&b, "]");
    if (b.oom) { buf_free(&b); return NULL; }
    return b.p;
}

char *net_vpn_list_json(void) { return dir_json_array(NET_VPN_DIR); }
char *net_wifi_known_json(void) { return dir_json_array(NET_WIFI_DIR); }

/* ---- .ovpn with files next to it ---- */

static const char *const inline_dirs[] = { "ca", "cert", "key", "tls-auth", "tls-crypt", "tls-crypt-v2", "extra-certs", "crl-verify", NULL };

char *net_ovpn_inline(const char *path, char *err, size_t errn) {
    size_t len;
    char *t = read_file(path, 256 * 1024, &len);
    if (!t) { lerr_set(err, errn, "sys.readFailed", "path", path, NULL); return NULL; }
    char dir[512];
    snprintf(dir, sizeof dir, "%s", path);
    char *slash = strrchr(dir, '/');
    if (slash) *slash = 0; else snprintf(dir, sizeof dir, ".");
    Buf b = {0};
    for (char *l = t; l && *l;) {
        char *e = strchr(l, '\n');
        if (e) *e = 0;
        char w[32] = "", a1[400] = "", a2[16] = "";
        int k = sscanf(l, "%31s %399s %15s", w, a1, a2);
        int done = 0;
        for (int i = 0; k >= 2 && inline_dirs[i] && !done; i++) {
            if (strcmp(w, inline_dirs[i]) || !strcmp(a1, "[inline]")) continue;
            char p[1024];
            if (a1[0] == '/') snprintf(p, sizeof p, "%s", a1); else snprintf(p, sizeof p, "%s/%s", dir, a1);
            char *f = read_file(p, 64 * 1024, NULL);
            if (!f) { lerr_set(err, errn, "ovpn.missingFile", "file", a1, NULL); free(t); buf_free(&b); return NULL; }
            buf_printf(&b, "<%s>\n%s%s</%s>\n", w, f, f[0] && f[strlen(f) - 1] == '\n' ? "" : "\n", w);
            if (!strcmp(w, "tls-auth") && k == 3) buf_printf(&b, "key-direction %s\n", a2);
            free(f);
            done = 1;
        }
        if (!done && k >= 2 && !strcmp(w, "auth-user-pass")) { buf_printf(&b, "auth-user-pass\n"); done = 1; }
        if (!done) buf_printf(&b, "%s\n", l);
        l = e ? e + 1 : NULL;
    }
    free(t);
    if (b.oom || !b.p) { buf_free(&b); lerr_set(err, errn, "sys.outOfMemory", NULL); return NULL; }
    return b.p;
}

/* ---- notifications ---- */

static int mon_fd = -1;

int net_open(void) {
    mon_fd = nl_open(NETLINK_ROUTE, RTMGRP_LINK | RTMGRP_IPV4_IFADDR | RTMGRP_IPV6_IFADDR | RTMGRP_IPV4_ROUTE | RTMGRP_IPV6_ROUTE);
    if (mon_fd < 0) return -1;
    fcntl(mon_fd, F_SETFL, fcntl(mon_fd, F_GETFL) | O_NONBLOCK);
    return 0;
}

int net_fd(void) { return mon_fd; }

void net_dispatch(void (*fn)(const char *what)) {
    char buf[16384];
    int link = 0, addr = 0, route = 0;
    for (;;) {
        ssize_t r = recv(mon_fd, buf, sizeof buf, 0);
        if (r < 0 && errno == EINTR) continue;
        if (r < 0 && errno == ENOBUFS) { link = addr = route = 1; continue; }   /* notifications were lost */
        if (r <= 0) break;
        for (struct nlmsghdr *h = (struct nlmsghdr *)buf; NLMSG_OK(h, (unsigned)r); h = NLMSG_NEXT(h, r)) {
            if (h->nlmsg_type == RTM_NEWLINK || h->nlmsg_type == RTM_DELLINK) link = 1;
            else if (h->nlmsg_type == RTM_NEWADDR || h->nlmsg_type == RTM_DELADDR) addr = 1;
            else if (h->nlmsg_type == RTM_NEWROUTE || h->nlmsg_type == RTM_DELROUTE) route = 1;
        }
    }
    if (link) fn("link");
    if (addr) fn("addr");
    if (route) fn("route");
}
