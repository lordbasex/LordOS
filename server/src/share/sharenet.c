/* sharenet.c — lord-sharenet: is this computer only on networks where folder sharing was turned on? (GitHub #528;
 * docs/FOLDER-SHARING.md section 11.2; approved in AGENTS.md, "Folder sharing")
 *
 * It has no privilege: lordos-fileshare-net.service runs it as a throw-away user, with no capability, no address it may
 * talk to and netlink as its only socket. systemd hands it the list of networks (LoadCredential). It asks the kernel what
 * is connected, writes what it sees to /run/lordos-fileshare-net/state (for Settings and the notice), and while every
 * network is one of the list there is a file "here" beside it. When that stops being true it exits, and systemd then stops
 * smbd, whose unit is bound to this one, and starts this again to wait. It starts and stops nothing itself.
 *
 * In doubt it isn't "here": a list that can't be read, a kernel that doesn't answer, a router that hasn't been heard from.
 * With one exception: a router that was heard from and is quiet now, on a connection that hasn't gone down since, is still
 * the same router (the kernel forgets the hardware address of one nobody talks to). */
#include "shnet.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/if.h>
#include <linux/netlink.h>
#include <linux/rtnetlink.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define GONE_GRACE_MS 5000              /* no network at all for this long is "not here": a lease renewed isn't */
#define SAY(...) fprintf(stderr, "lord-sharenet: " __VA_ARGS__)

static long long now_ms(void) { struct timespec t; clock_gettime(CLOCK_BOOTTIME, &t); return t.tv_sec * 1000LL + t.tv_nsec / 1000000; }

static ShNet known[SHN_KNOWN];
static int nknown;
static struct { int ifindex; ShNet net; } heard[SHN_SEEN];      /* the routers heard from on connections that are still up */

static int read_list(void) {
    char p[4096], b[SHN_FILE_MAX + 1];
    const char *d = getenv("CREDENTIALS_DIRECTORY");
    if (!d || snprintf(p, sizeof p, "%s/networks", d) >= (int)sizeof p) return -1;
    int fd = open(p, O_RDONLY | O_CLOEXEC);
    size_t n = 0;
    for (ssize_t r; fd >= 0 && n < sizeof b && (r = read(fd, b + n, sizeof b - n)) != 0;) { if (r < 0) { if (errno == EINTR) continue; close(fd); return -1; } n += (size_t)r; }
    if (fd < 0) return -1;
    close(fd);
    return nknown = n < sizeof b ? shn_parse(b, n, known, SHN_KNOWN) : -1;
}

/* a connection that went down: whatever comes up next on it may be another network */
static void link_event(const struct nlmsghdr *h) {
    if ((h->nlmsg_type != RTM_NEWLINK && h->nlmsg_type != RTM_DELLINK) || h->nlmsg_len < NLMSG_LENGTH(sizeof(struct ifinfomsg))) return;
    const struct ifinfomsg *i = NLMSG_DATA(h);
    if (h->nlmsg_type == RTM_NEWLINK && (i->ifi_flags & IFF_UP) && (i->ifi_flags & IFF_RUNNING)) return;
    for (int k = 0; k < SHN_SEEN; k++) if (heard[k].ifindex == i->ifi_index) heard[k].ifindex = 0;
}

static void remember(const ShSeen *s) {
    int at = -1;
    for (int k = 0; k < SHN_SEEN; k++) if (heard[k].ifindex == s->ifindex) at = k; else if (at < 0 && !heard[k].ifindex) at = k;
    if (at >= 0) { heard[at].ifindex = s->ifindex; heard[at].net = s->net; }
}
/* the same connection, the same network and router address, and only its hardware address isn't known right now */
static void fill_in(ShSeen *s) {
    if (s->why != SHN_ROUTER) return;
    for (int k = 0; k < SHN_SEEN; k++) if (heard[k].ifindex == s->ifindex) {
        ShNet n = s->net;
        memcpy(n.mac, heard[k].net.mac, 6);
        if (shn_same(&n, &heard[k].net)) { s->net = n; s->why = SHN_FULL; }
    }
}

static int put(const char *name, const char *text) {
    char p[4096], t[4096];
    const char *d = getenv("RUNTIME_DIRECTORY");
    if (!d || snprintf(p, sizeof p, "%s/%s", d, name) >= (int)sizeof p || snprintf(t, sizeof t, "%s/.%s", d, name) >= (int)sizeof t) return -1;
    int fd = open(t, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0644);
    if (fd < 0) return -1;
    size_t n = strlen(text);
    int bad = write(fd, text, n) != (ssize_t)n;
    if (close(fd)) bad = 1;
    return bad || rename(t, p) ? -1 : 0;
}

/* "here 0|1", then "wifi|wired known|new|open|router <name in hexadecimal or -> <its id (shn_id), or ->" for each. No address
 * of anything */
static int write_state(int here, const ShSeen *v, int n) {
    static char was[4096];
    char b[4096];
    size_t o = (size_t)snprintf(b, sizeof b, "here %d\n", here);
    for (int i = 0; i < n; i++) {
        char name[65] = "-", id[SHN_ID] = "-";
        int in = 0;
        if (v[i].why == SHN_FULL) shn_id(&v[i].net, id);
        for (int k = 0; k < nknown; k++) if (v[i].why == SHN_FULL && shn_same(&known[k], &v[i].net)) in = 1;
        for (int k = 0; v[i].net.wifi && k < v[i].net.ssid_len; k++) snprintf(name + k * 2, 3, "%02x", v[i].net.ssid[k]);
        o += (size_t)snprintf(b + o, sizeof b - o, "%s %s %s %s\n", v[i].net.wifi ? "wifi" : "wired", in ? "known" : v[i].why == SHN_OPEN ? "open" : v[i].why == SHN_ROUTER ? "router" : "new", name, id);
    }
    if (!strcmp(b, was)) return 0;
    snprintf(was, sizeof was, "%s", b);
    return put("state", b);
}

int main(int argc, char **argv) {
    (void)argv;
    if (argc != 1) { SAY("no arguments; started by lordos-fileshare-net.service\n"); return 2; }
    if (geteuid() == 0) { SAY("never as root\n"); return 1; }
    umask(022);
    static ShLook look;
    static ShSeen v[SHN_SEEN];
    if (read_list() < 0) { SAY("no list of networks to go by\n"); nknown = 0; }     /* and then none is known */
    struct sockaddr_nl sa = { .nl_family = AF_NETLINK, .nl_groups = RTMGRP_LINK | RTMGRP_NEIGH | RTMGRP_IPV4_IFADDR | RTMGRP_IPV6_IFADDR | RTMGRP_IPV4_ROUTE | RTMGRP_IPV6_ROUTE };
    int ev = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC | SOCK_NONBLOCK, NETLINK_ROUTE);
    if (ev < 0 || bind(ev, (struct sockaddr *)&sa, sizeof sa) || shn_open(&look)) { SAY("netlink: %s\n", strerror(errno)); return 1; }
    int here = 0;
    long long none_since = 0;
    for (;;) {
        /* what happened first, so a connection that went down and up again is noticed whatever it looks like now */
        _Alignas(struct nlmsghdr) char b[16384];
        for (;;) {
            struct sockaddr_nl from;
            socklen_t fl = sizeof from;
            ssize_t r = recvfrom(ev, b, sizeof b, 0, (struct sockaddr *)&from, &fl);
            if (r < 0 && errno == EINTR) continue;
            if (r < 0 && errno == ENOBUFS) { memset(heard, 0, sizeof heard); continue; }      /* some were lost */
            if (r <= 0) break;
            if (from.nl_pid) continue;          /* only the kernel */
            for (struct nlmsghdr *h = (struct nlmsghdr *)b; NLMSG_OK(h, (unsigned)r); h = NLMSG_NEXT(h, r)) link_event(h);
        }
        int n = shn_look(&look, v, SHN_SEEN), all = n > 0;
        for (int i = 0; i < n; i++) {
            fill_in(&v[i]);
            if (v[i].why == SHN_FULL) remember(&v[i]);
            int in = 0;
            for (int k = 0; k < nknown && v[i].why == SHN_FULL; k++) if (shn_same(&known[k], &v[i].net)) in = 1;
            all &= in;
        }
        if (n) none_since = 0; else if (!none_since) none_since = now_ms();
        /* nothing connected: nobody to share with, and nobody to share with by mistake, for a moment */
        int stay = here && !n && now_ms() - none_since < GONE_GRACE_MS;
        if (here && !all && !stay) { SAY("not on a known network any more\n"); return 0; }
        if (write_state(all || stay, v, n > 0 ? n : 0)) { SAY("the state: %s\n", strerror(errno)); return 1; }
        if (all && !here) {
            if (put("here", "")) { SAY("here: %s\n", strerror(errno)); return 1; }
            SAY("on a known network\n");
            here = 1;
        }
        struct pollfd p = { .fd = ev, .events = POLLIN };
        /* events tell almost everything; a Wi-Fi's own details come without one, so it looks again now and then */
        poll(&p, 1, stay ? 500 : n > 0 && !here ? 2000 : 10000);
        if (!here) usleep(100000);              /* several changes come together while it waits; none is waited for when it is on */
    }
}
