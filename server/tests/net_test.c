/* net_test.c — tests of the network module without lord-server (see docs/NETWORK.md).
 *
 *   net-test crypto                  X25519 (RFC 7748), WPA PBKDF2 (IEEE 802.11i), base64
 *   net-test state                   what lord.net sees without root (interfaces, routes, DNS, VPN)
 *   net-test monitor <seconds>       rtnetlink notifications
 *   net-test ovpn-inline <path>      the .ovpn with its files embedded (lord.net.prepareOvpn)
 *   net-test errors                  config errors are code lines (errcode.h), never prose
 *   net-test ifwatch                 an interface gets its saved state once, whenever it appears
 *   net-test wake                    Wi-Fi after waking from sleep: checked, re-associated, turned off and on
 *   net-test wifi-saved              a saved network's key file: what a join without a password keeps
 *   net-test wireless                the Wi-Fi level in /proc/net/wireless (the Control Center's bars, #114)
 *   net-test wifi-status             the network an interface is joined to, from wpa_supplicant's STATUS (#167)
 *   net-test wifi-hidden             net-wifi-connect's options line (hidden, security=…) and the key each security allows
 *   sudo net-test health <if>        the after-sleep check of one Wi-Fi interface (needs its wpa_supplicant)
 *   sudo net-test arp <if> <src> <ip> does ip answer an ARP request from src (the after-sleep gateway check)
 *   sudo net-test dhcp <if>          the DHCP client in the foreground (SIGUSR2: confirm the lease, as after sleep)
 *   sudo net-test act <action> <arg> runs a "net-*" action the way the helper would;
 *                                    "\n" in arg is a newline, "@file" reads it
 *   sudo net-test daemons            the tests' resident processes
 *
 * Replaces the helper's functions (admin_say, admin_daemon_*...) with its own: the
 * resident processes stay in the background, with their output in /run/lordos/test/<name>.log,
 * so one action after another can be run from the command line. */
#define LORD_NET_ACTIONS
#include "../src/net/nmtake.h"
#include "../src/net/ifdtake.h"
#include "net/net.h"
#include "net/netpriv.h"
#include "net/vpn.h"
#include "net/ifwatch.h"
#include "net/wake.h"
#include "errcode.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define TEST_DIR "/run/lordos/test"

/* ---- helper replacement ---- */

void admin_say(const char *kind, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    printf("%s ", kind);
    vprintf(fmt, ap);
    printf("\n");
    fflush(stdout);
    va_end(ap);
}

void admin_event(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    printf("[%ld] EVENT ", (long)t.tv_sec);
    vprintf(fmt, ap);
    printf("\n");
    fflush(stdout);
    va_end(ap);
}

static int run_child(const char *const argv[], int out) {
    pid_t pid = fork();
    if (pid == 0) {
        int null = open("/dev/null", O_RDWR);
        dup2(null, 0);
        dup2(out >= 0 ? out : null, 1);
        dup2(out >= 0 ? out : null, 2);
        char *const env[] = { "PATH=/usr/sbin:/usr/bin:/sbin:/bin", "LANG=C.UTF-8", NULL };
        execve(argv[0], (char *const *)argv, env);
        _exit(127);
    }
    int st = 0;
    waitpid(pid, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : 128;
}

int admin_run(const char *const argv[]) { return run_child(argv, 1); }
int admin_run_quiet(const char *const argv[]) { return run_child(argv, -1); }

int admin_run_capture(const char *const argv[], char *out, size_t cap) {
    int p[2];
    if (pipe(p)) return -1;
    pid_t pid = fork();
    if (pid == 0) {
        close(p[0]);
        int null = open("/dev/null", O_RDWR);
        dup2(null, 0); dup2(p[1], 1); dup2(null, 2);
        char *const env[] = { "PATH=/usr/sbin:/usr/bin:/sbin:/bin", "LANG=C.UTF-8", NULL };
        execve(argv[0], (char *const *)argv, env);
        _exit(127);
    }
    close(p[1]);
    size_t n = 0;
    ssize_t r;
    while (n + 1 < cap && (r = read(p[0], out + n, cap - 1 - n)) > 0) n += (size_t)r;
    out[n] = 0;
    close(p[0]);
    int st = 0;
    waitpid(pid, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : 128;
}

static void paths(const char *name, char *pid, char *log) {
    snprintf(pid, 128, TEST_DIR "/%s.pid", name);
    snprintf(log, 128, TEST_DIR "/%s.log", name);
}

int admin_daemon_running(const char *name) {
    char pp[128], lp[128];
    paths(name, pp, lp);
    FILE *f = fopen(pp, "r");
    int pid = 0;
    if (f) { if (fscanf(f, "%d", &pid) != 1) pid = 0; fclose(f); }
    return pid > 0 && kill(pid, 0) == 0;
}

static int daemonize(const char *name) {
    mkdir("/run/lordos", 0755);
    mkdir(TEST_DIR, 0755);
    char pp[128], lp[128];
    paths(name, pp, lp);
    pid_t pid = fork();
    if (pid != 0) {
        if (pid > 0) { FILE *f = fopen(pp, "w"); if (f) { fprintf(f, "%d\n", (int)pid); fclose(f); } usleep(100000); }
        return pid < 0 ? -1 : 1;
    }
    setsid();
    int fd = open(lp, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd >= 0) { dup2(fd, 1); dup2(fd, 2); }
    int null = open("/dev/null", O_RDONLY);
    dup2(null, 0);
    return 0;
}

int admin_daemon_fork(const char *name, void (*fn)(void *), void *arg) {
    if (admin_daemon_running(name)) return -1;
    int r = daemonize(name);
    if (r) return r < 0 ? -1 : 0;
    fn(arg);
    admin_event("daemon %s exit 0", name);
    _exit(0);
}

int admin_daemon_exec(const char *name, const char *const argv[], const char *const env[]) {
    if (admin_daemon_running(name)) return -1;
    int r = daemonize(name);
    if (r) return r < 0 ? -1 : 0;
    char *const def[] = { "PATH=/usr/sbin:/usr/bin:/sbin:/bin", "LANG=C.UTF-8", NULL };
    execve(argv[0], (char *const *)argv, env ? (char *const *)env : def);
    _exit(127);
}

int admin_daemon_stop(const char *name) {
    char pp[128], lp[128];
    paths(name, pp, lp);
    FILE *f = fopen(pp, "r");
    int pid = 0;
    if (f) { if (fscanf(f, "%d", &pid) != 1) pid = 0; fclose(f); }
    if (pid <= 0 || kill(pid, SIGTERM)) return -1;
    for (int i = 0; i < 60 && kill(pid, 0) == 0; i++) usleep(100000);
    unlink(pp);
    return 0;
}

int admin_daemon_signal(const char *name, int sig) {
    char pp[128], lp[128];
    paths(name, pp, lp);
    FILE *f = fopen(pp, "r");
    int pid = 0;
    if (f) { if (fscanf(f, "%d", &pid) != 1) pid = 0; fclose(f); }
    return pid > 0 && kill(pid, sig) == 0 ? 0 : -1;
}

/* ---- tabla ---- */

enum { A_FORK = 1, A_ANYONE = 2 };
typedef void (*ActionFn)(const AdminReq *r, const char *arg, size_t len);
static const struct { const char *name; ActionFn fn; int flags; } actions[] = { NET_ADMIN_ACTIONS };

/* ---- pruebas ---- */

static int hexeq(const uint8_t *b, size_t n, const char *hex) {
    char s[200];
    for (size_t i = 0; i < n; i++) sprintf(s + 2 * i, "%02x", b[i]);
    return !strcmp(s, hex);
}

static void unhex(const char *h, uint8_t *out) {
    for (size_t i = 0; h[2 * i]; i++) { unsigned v; sscanf(h + 2 * i, "%2x", &v); out[i] = (uint8_t)v; }
}

static int test_crypto(void) {
    int fails = 0;
    /* RFC 7748 5.2 */
    uint8_t k[32], u[32], out[32];
    unhex("a546e36bf0527c9d3b16154b82465edd62144c0ac1fc5a18506a2244ba449ac4", k);
    unhex("e6db6867583030db3594c1a424b15f7c726624ec26b3353b10a903a6d0ab1c4c", u);
    x25519(out, k, u);
    int ok = hexeq(out, 32, "c3da55379de9c6908e94ea4df28d084f32eccf03491c71f754b4075577a28552");
    printf("x25519 vector 1: %s\n", ok ? "ok" : "BAD"); fails += !ok;
    unhex("4b66e9d4d1b4673c5ad22691957d6af5c11b6421e0ea01d42ca4169e7918ba0d", k);
    unhex("e5210f12786811d3f4b7959d0538ae2c31dbe7106fc03c3efc4cd549c715a493", u);
    x25519(out, k, u);
    ok = hexeq(out, 32, "95cbde9476e8907d7aade45cb4b873f88b595a68799fa152e6f8f7647aac7957");
    printf("x25519 vector 2: %s\n", ok ? "ok" : "BAD"); fails += !ok;
    /* RFC 7748 6.1: Alice's and Bob's keys */
    uint8_t a[32], b[32], ap[32], bp[32], s1[32], s2[32];
    unhex("77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a", a);
    unhex("5dab087e624a8a4b79e17f8b83800ee66f3bb1292618b6fd1c2f8b27ff88e0eb", b);
    x25519_public(ap, a);
    x25519_public(bp, b);
    ok = hexeq(ap, 32, "8520f0098930a754748b7ddcb43ef75a0dbf3a0d26381af4eba4a98eaa9b4e6a") &&
         hexeq(bp, 32, "de9edb7d7b7dc1b4d35b61c2ece435373f8343c85b78674dadfc7e146f882b4f");
    x25519(s1, a, bp);
    x25519(s2, b, ap);
    ok = ok && !memcmp(s1, s2, 32) && hexeq(s1, 32, "4a5d9d5ba4ce2de1728e3bf480350f25e07e21c947d19e3376f09b3c1e161742");
    printf("x25519 Alice/Bob: %s\n", ok ? "ok" : "BAD"); fails += !ok;
    /* IEEE 802.11i H.4.1 */
    uint8_t psk[32];
    pbkdf2_sha1((const uint8_t *)"password", 8, (const uint8_t *)"IEEE", 4, 4096, psk, 32);
    ok = hexeq(psk, 32, "f42c6fc52df0ebef9ebb4b90b38a5f902e83fe1b135a70e23aed762e9710a12e");
    printf("pbkdf2 WPA: %s\n", ok ? "ok" : "BAD"); fails += !ok;
    pbkdf2_sha1((const uint8_t *)"ThisIsAPassword", 15, (const uint8_t *)"ThisIsASSID", 11, 4096, psk, 32);
    ok = hexeq(psk, 32, "0dc0d6eb90555ed6419756b9a15ec3e3209b63df707dd508d14581f8982721af");
    printf("pbkdf2 WPA 2: %s\n", ok ? "ok" : "BAD"); fails += !ok;
    char enc[64];
    uint8_t dec[40];
    b64_encode(ap, 32, enc, sizeof enc);
    ok = b64_decode(enc, dec, sizeof dec) == 32 && !memcmp(dec, ap, 32) && strlen(enc) == 44;
    printf("base64: %s (%s)\n", ok ? "ok" : "BAD", enc); fails += !ok;
    return fails;
}

/* The UI translates these with t('errors.<code>'): the test matches codes and params, not text. */
static int test_errors(void) {
    int fails = 0, ok;
    char err[256], v[64];
    static const char *const keys[] = { "server", "user", NULL }, *const pem[] = { "ca", NULL };
    VpnKv kv;
    ok = vpn_kv_parse("server=a.example\nnot a pair\n", keys, pem, &kv, err, sizeof err) && lerr_has(err, "vpn.expectedKeyValue")
         && lerr_param(err, "line", v, sizeof v) && !strcmp(v, "2");
    printf("kv without '=': %s (%s)\n", ok ? "ok" : "BAD", err); fails += !ok;
    ok = vpn_kv_parse("color=red\n", keys, pem, &kv, err, sizeof err) && lerr_has(err, "vpn.unknownKey")
         && lerr_param(err, "key", v, sizeof v) && !strcmp(v, "color");
    printf("unknown key: %s (%s)\n", ok ? "ok" : "BAD", err); fails += !ok;
    ok = vpn_kv_parse("ca=not pem\n", keys, pem, &kv, err, sizeof err) && lerr_has(err, "vpn.pemRequired");
    printf("PEM required: %s (%s)\n", ok ? "ok" : "BAD", err); fails += !ok;
    ok = !vpn_kv_parse("server=a.example\nuser=me\n", keys, pem, &kv, err, sizeof err) && !strcmp(vpn_kv(&kv, "user"), "me");
    if (ok) vpn_kv_free(&kv);
    printf("valid kv: %s\n", ok ? "ok" : "BAD"); fails += !ok;
    ok = !net_ovpn_inline("/nonexistent/x y.ovpn", err, sizeof err) && lerr_has(err, "sys.readFailed")
         && lerr_param(err, "path", v, sizeof v) && !strcmp(v, "/nonexistent/x y.ovpn") && strstr(err, "x%20y");
    printf("ovpn missing file: %s (%s)\n", ok ? "ok" : "BAD", err); fails += !ok;
    return fails;
}

/* Who holds an interface (issue #325), from fixture files under a folder of its own: what systemd-networkd,
 * NetworkManager and ifupdown leave on a real system. The reporter's Wi-Fi card was "managed by the system" on a
 * computer installed from the ISO, where none of the three is there until something installs one. */
#define MG(x) do { if (!(x)) { printf("FAIL managers:%d: %s\n", __LINE__, #x); bad++; } } while (0)
static int mg_write(const char *root, const char *rel, const char *text, int mode) {
    char p[512], d[512];
    snprintf(p, sizeof p, "%s%s", root, rel);
    snprintf(d, sizeof d, "%s", p);
    for (char *q = d + strlen(root) + 1; *q; q++)
        if (*q == '/') { *q = 0; mkdir(d, 0755); *q = '/'; }
    FILE *f = fopen(p, "w");
    if (!f) return -1;
    fputs(text, f);
    fclose(f);
    return chmod(p, (mode_t)mode);
}
static const char *pp_state(const char *root) {
    static char p[256];
    snprintf(p, sizeof p, "%s/run/network/ifstate.wlp0s20f3", root);
    return p;
}
static int test_managers(void) {
    int bad = 0;
    char root[] = "/tmp/lordos-net-managers-XXXXXX", cmd[128];
    if (!mkdtemp(root)) { printf("FAIL managers: no temp folder\n"); return 1; }
    const char *w = "wlp0s20f3";
    /* the ISO's system: nobody else manages anything; lo is never LordOS's */
    MG(net_system_manager_at(root, 3, w) == NET_MGR_NONE);
    MG(net_system_manager_at(root, 1, "lo") == NET_MGR_LOOPBACK);
    /* live-boot's /etc/network/interfaces without ifupdown installed: still nobody */
    MG(!mg_write(root, "/etc/network/interfaces", "auto lo\niface lo inet loopback\n\nallow-hotplug wlp0s20f3\niface wlp0s20f3 inet dhcp\n", 0644));
    MG(net_system_manager_at(root, 3, w) == NET_MGR_NONE);
    /* ...and the day a package brings ifupdown in, those lines make it ifupdown's */
    MG(!mg_write(root, "/usr/sbin/ifup", "", 0755));
    MG(net_system_manager_at(root, 3, w) == NET_MGR_IFUPDOWN);
    MG(net_system_manager_at(root, 2, "enp1s0") == NET_MGR_NONE);
    /* a stanza in interfaces.d counts only through source-directory */
    MG(!mg_write(root, "/etc/network/interfaces", "auto lo\niface lo inet loopback\n", 0644));
    MG(!mg_write(root, "/etc/network/interfaces.d/wifi", "iface wlp0s20f3 inet dhcp\n", 0644));
    MG(net_system_manager_at(root, 3, w) == NET_MGR_NONE);
    MG(!mg_write(root, "/etc/network/interfaces", "source-directory /etc/network/interfaces.d\n", 0644));
    MG(net_system_manager_at(root, 3, w) == NET_MGR_IFUPDOWN);
    /* NetworkManager installed later (a Recommends of another package) takes every device it sees */
    MG(!mg_write(root, "/run/NetworkManager/devices/3", "[device]\nmanaged=true\nnm-owned=false\n", 0644));
    MG(net_system_manager_at(root, 3, w) == NET_MGR_NETWORKMANAGER);
    MG(!mg_write(root, "/run/NetworkManager/devices/3", "[device]\nmanaged=false\n", 0644));
    MG(net_system_manager_at(root, 3, w) == NET_MGR_IFUPDOWN);
    /* systemd-networkd: configuring or configured is its own; unmanaged, pending and initialized are not */
    MG(!mg_write(root, "/run/systemd/netif/links/3", "# This is private data. Do not parse.\nADMIN_STATE=configured\nOPER_STATE=routable\n", 0644));
    MG(net_system_manager_at(root, 3, w) == NET_MGR_NETWORKD);
    MG(!mg_write(root, "/run/systemd/netif/links/3", "ADMIN_STATE=configuring\n", 0644));
    MG(net_system_manager_at(root, 3, w) == NET_MGR_NETWORKD);
    MG(!mg_write(root, "/run/systemd/netif/links/3", "ADMIN_STATE=unmanaged\n", 0644));
    MG(net_system_manager_at(root, 3, w) == NET_MGR_IFUPDOWN);      /* networkd let go: the next one behind it shows */
    MG(!mg_write(root, "/run/systemd/netif/links/3", "ADMIN_STATE=pending\n", 0644));
    MG(net_system_manager_at(root, 3, w) == NET_MGR_IFUPDOWN);
    /* the names the errors and the shell's state carry */
    MG(!strcmp(net_manager_name(NET_MGR_NETWORKD), "systemd-networkd") && !strcmp(net_manager_name(NET_MGR_NETWORKMANAGER), "NetworkManager") &&
       !strcmp(net_manager_name(NET_MGR_IFUPDOWN), "ifupdown") && !net_manager_name(NET_MGR_NONE)[0] && !net_manager_name(NET_MGR_LOOPBACK)[0]);
    MG(!strcmp(net_manager_word(NET_MGR_NETWORKD), "networkd") && !strcmp(net_manager_word(NET_MGR_NETWORKMANAGER), "networkmanager") &&
       !strcmp(net_manager_word(NET_MGR_IFUPDOWN), "ifupdown") && !strcmp(net_manager_word(NET_MGR_LOOPBACK), "loopback") && !net_manager_word(NET_MGR_NONE)[0]);
    /* issue #350: the Debian installer's file (source with a star, the Wi-Fi card in interfaces.d with its network) */
    MG(!mg_write(root, "/run/systemd/netif/links/3", "ADMIN_STATE=unmanaged\n", 0644));
    MG(!mg_write(root, "/etc/network/interfaces", "source /etc/network/interfaces.d/*\n\nauto lo\niface lo inet loopback\n", 0644));
    MG(!mg_write(root, "/etc/network/interfaces.d/wifi", "allow-hotplug wlp0s20f3\niface wlp0s20f3 inet dhcp\n\twpa-ssid Casa\n\twpa-psk  12345678\n", 0600));
    MG(net_system_manager_at(root, 3, w) == NET_MGR_IFUPDOWN);
    MG(!mg_write(root, "/etc/network/interfaces", "source interfaces.d/wifi\n", 0644));          /* relative, one file */
    MG(net_system_manager_at(root, 3, w) == NET_MGR_IFUPDOWN);
    MG(!mg_write(root, "/etc/network/interfaces", "source /etc/elsewhere/*\n", 0644));          /* not followed */
    MG(net_system_manager_at(root, 3, w) == NET_MGR_NONE);
    /* a dot name isn't read by source-directory (run-parts names), nor a backup of ours */
    MG(!mg_write(root, "/etc/network/interfaces", "source-directory interfaces.d\n", 0644));
    MG(net_system_manager_at(root, 3, w) == NET_MGR_IFUPDOWN);
    snprintf(cmd, sizeof cmd, "%s/etc/network/interfaces.d/wifi", root);
    char moved[160];
    snprintf(moved, sizeof moved, "%s/etc/network/interfaces.d/wifi.bak", root);
    MG(!rename(cmd, moved) && net_system_manager_at(root, 3, w) == NET_MGR_NONE && !rename(moved, cmd));
    /* the lines are in a file the shell can't read (0600, as the installer leaves one with a Wi-Fi password): ifupdown's
     * own record that it brought the interface up says it */
    MG(!mg_write(root, "/etc/network/interfaces", "allow-hotplug wlp0s20f3\niface wlp0s20f3 inet dhcp\n\twpa-ssid Casa\n", 0600));
    snprintf(cmd, sizeof cmd, "%s/etc/network/interfaces", root);
    if (geteuid() != 0) {
        MG(!chmod(cmd, 0000) && net_system_manager_at(root, 3, w) == NET_MGR_NONE);
        MG(!mg_write(root, "/run/network/ifstate.wlp0s20f3", "wlp0s20f3\n", 0644));      /* as ifupdown 0.8.44 writes it */
        MG(net_system_manager_at(root, 3, w) == NET_MGR_IFUPDOWN);
        MG(!mg_write(root, "/run/network/ifstate.wlp0s20f3", "", 0644));                   /* ifdown empties it */
        MG(net_system_manager_at(root, 3, w) == NET_MGR_NONE);
        MG(!unlink(pp_state(root)));
        MG(!chmod(cmd, 0600));
    }
    MG(!mg_write(root, "/etc/network/interfaces", "auto lo\niface lo inet loopback\n", 0644));
    MG(!mg_write(root, "/run/network/ifstate", "lo=lo\nwlp0s20f3=wlp0s20f3\n", 0644));        /* the summary alone (older ifupdown) */
    MG(net_system_manager_at(root, 3, w) == NET_MGR_IFUPDOWN);
    MG(!mg_write(root, "/run/network/ifstate", "lo=lo\n", 0644));
    MG(net_system_manager_at(root, 3, w) == NET_MGR_NONE);
    /* a wpa_supplicant of root's for the card (wpa_supplicant@wlp0s20f3.service, or one ifup left behind) */
    const char wpa_ifup[] = "/sbin/wpa_supplicant\0-s\0-B\0-P\0/run/wpa_supplicant.wlp0s20f3.pid\0-i\0wlp0s20f3\0-D\0nl80211,wext\0-C\0/run/wpa_supplicant";
    char pp[96];
    MG(!mg_write(root, "/proc/812/comm", "wpa_supplicant\n", 0644) && !mg_write(root, "/proc/812/status", "Name:\twpa_supplicant\nUmask:\t0022\nState:\tS\nUid:\t0\t0\t0\t0\n", 0644));
    snprintf(pp, sizeof pp, "%s/proc/812/cmdline", root);
    FILE *cf = fopen(pp, "w");
    if (cf) { fwrite(wpa_ifup, 1, sizeof wpa_ifup, cf); fclose(cf); }
    net_proc_forget();
    MG(net_system_manager_at(root, 3, w) == NET_MGR_WPA);
    MG(net_system_manager_at(root, 2, "enp1s0") == NET_MGR_NONE);
    int pids[4];
    MG(net_foreign_pids(root, w, 0, pids, 4) == 1 && pids[0] == 812 && net_foreign_pids(root, w, NET_MGR_DHCLIENT, pids, 4) == 0);
    /* the same process under a user's account is no one's word */
    MG(!mg_write(root, "/proc/812/status", "Name:\twpa_supplicant\nUid:\t1000\t1000\t1000\t1000\n", 0644));
    net_proc_forget();
    MG(net_system_manager_at(root, 3, w) == NET_MGR_NONE);
    MG(!mg_write(root, "/proc/812/status", "Name:\twpa_supplicant\nUid:\t0\t0\t0\t0\n", 0644));
    /* ...and a networkd that holds the interface still comes first */
    MG(!mg_write(root, "/run/systemd/netif/links/3", "ADMIN_STATE=configured\n", 0644));
    net_proc_forget();
    MG(net_system_manager_at(root, 3, w) == NET_MGR_NETWORKD);
    MG(!mg_write(root, "/run/systemd/netif/links/3", "ADMIN_STATE=unmanaged\n", 0644));
    MG(!strcmp(net_manager_name(NET_MGR_WPA), "wpa_supplicant") && !strcmp(net_manager_word(NET_MGR_WPA), "wpa_supplicant") &&
       !strcmp(net_manager_word(NET_MGR_DHCLIENT), "dhclient") && !strcmp(net_manager_word(NET_MGR_DHCPCD), "dhcpcd"));
    /* a user can't hide root's holder by starting many processes called wpa_supplicant naming the card (security
     * review): they take no place; with root's one among them the card is still held, without it it is free */
    for (int k = 2000; k < 2300; k++) {
        char rel[64];
        snprintf(rel, sizeof rel, "/proc/%d/comm", k);
        MG(!mg_write(root, rel, "wpa_supplicant\n", 0644));
        snprintf(rel, sizeof rel, "/proc/%d/status", k);
        MG(!mg_write(root, rel, "Name:\twpa_supplicant\nUid:\t1000\t1000\t1000\t1000\n", 0644));
        snprintf(pp, sizeof pp, "%s/proc/%d/cmdline", root, k);
        if ((cf = fopen(pp, "w"))) { fwrite(wpa_ifup, 1, sizeof wpa_ifup, cf); fclose(cf); }
    }
    net_proc_forget();
    MG(net_system_manager_at(root, 3, w) == NET_MGR_WPA);
    MG(net_foreign_pids(root, w, 0, pids, 4) == 1 && pids[0] == 812);       /* only root's is one to stop */
    /* a process whose effective uid is a user's isn't root's either */
    MG(!mg_write(root, "/proc/812/status", "Name:\twpa_supplicant\nUid:\t0\t1000\t0\t0\n", 0644));
    net_proc_forget();
    MG(net_system_manager_at(root, 3, w) == NET_MGR_NONE && net_foreign_pids(root, w, 0, pids, 4) == 0);
    /* more of root's than the table holds (each for another card): every interface counts as held, failing closed */
    for (int k = 3000; k < 3070; k++) {
        char rel[64];
        snprintf(rel, sizeof rel, "/proc/%d/comm", k);
        MG(!mg_write(root, rel, "dhclient\n", 0644));
        snprintf(rel, sizeof rel, "/proc/%d/status", k);
        MG(!mg_write(root, rel, "Name:\tdhclient\nUid:\t0\t0\t0\t0\n", 0644));
        snprintf(pp, sizeof pp, "%s/proc/%d/cmdline", root, k);
        static const char dh9[] = "/sbin/dhclient\0veth9";
        if ((cf = fopen(pp, "w"))) { fwrite(dh9, 1, sizeof dh9, cf); fclose(cf); }
    }
    net_proc_forget();
    MG(net_system_manager_at(root, 3, w) != NET_MGR_NONE && net_system_manager_at(root, 2, "enp1s0") != NET_MGR_NONE);
    snprintf(cmd, sizeof cmd, "rm -rf '%s/proc'", root);
    if (system(cmd)) bad++;
    net_proc_forget();
    /* a root too long for the paths, or none: nobody (never a crash) */
    MG(net_system_manager_at(NULL, 3, w) == NET_MGR_NONE);
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", root);
    if (system(cmd)) bad++;
    printf("managers: %s\n", bad ? "BAD" : "ok");
    return bad;
}

/* The one file net-manage writes for NetworkManager (nmtake.c; issue #325): its name and text, the folders it accepts,
 * and that nothing but our own file is ever replaced or removed. All under a folder of fixtures. */
#define NT(x) do { if (!(x)) { printf("FAIL nmtake:%d: %s\n", __LINE__, #x); bad++; } } while (0)
static int nt_same(const char *path, const char *want) {
    char buf[512] = "";
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    size_t n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = 0;
    return !strcmp(buf, want);
}
static int test_nmtake(void) {
    int bad = 0;
    char root[] = "/tmp/lordos-net-nmtake-XXXXXX", p[600], q[600], body[320], cmd[128];
    if (!mkdtemp(root)) { printf("FAIL nmtake: no temp folder\n"); return 1; }
    const char *w = "wlp0s20f3";
    /* the name: only what the kernel's interface names are; never a way out of the folder or a second line */
    static const char *const hostile[] = { "", ".", "..", "../x", "a/b", "a b", "a\nmanaged=1", "wlan0;rm", "[device]", "a=b", "a*", "abcdefghijklmnop", "wl\tx", "é0", NULL };
    for (int i = 0; hostile[i]; i++) {
        NT(nm_conf_path(root, hostile[i], p, sizeof p) == NM_E_NAME);
        NT(nm_conf_body(hostile[i], body, sizeof body) == NM_E_NAME);
        NT(nm_conf_write(root, hostile[i]) == NM_E_NAME && nm_conf_remove(root, hostile[i]) == NM_E_NAME && nm_conf_ours(root, hostile[i]) == NM_E_NAME);
    }
    NT(nm_conf_path(NULL, w, p, sizeof p) == NM_E_NAME && nm_conf_path(root, w, p, 8) == NM_E_NAME && nm_conf_body(w, body, 8) == NM_E_NAME);
    /* the path and the text, exactly */
    NT(nm_conf_path(root, w, p, sizeof p) == 0);
    snprintf(q, sizeof q, "%s/etc/NetworkManager/conf.d/00-lordos-wlp0s20f3.conf", root);
    NT(!strcmp(p, q));
    NT(nm_conf_path("", w, q, sizeof q) == 0 && !strcmp(q, "/etc/NetworkManager/conf.d/00-lordos-wlp0s20f3.conf"));
    int len = nm_conf_body(w, body, sizeof body);
    const char *want = "# LordOS manages this interface (net-manage). Remove this file to give it back to NetworkManager.\n"
                       "[device-lordos-wlp0s20f3]\nmatch-device=interface-name:wlp0s20f3\nmanaged=0\n";
    NT(len == (int)strlen(want) && !strcmp(body, want));
    /* NetworkManager isn't there: nothing is written, nothing is made */
    NT(!nm_installed(root) && nm_conf_write(root, w) == NM_E_DIR && nm_conf_ours(root, w) == NM_E_DIR && nm_conf_remove(root, w) == NM_E_DIR);
    snprintf(q, sizeof q, "%s/etc", root);
    NT(access(q, F_OK) != 0);
    /* its folder without conf.d and without its tool: not installed; with the tool: installed, and conf.d is made */
    NT(!mg_write(root, "/etc/NetworkManager/NetworkManager.conf", "[main]\n", 0644));
    NT(!nm_installed(root));
    NT(!mg_write(root, "/usr/bin/nmcli", "", 0755));
    NT(nm_installed(root) && nm_conf_ours(root, w) == NM_E_DIR);
    NT(nm_conf_write(root, w) == NM_OK && nt_same(p, want) && nm_conf_ours(root, w) == 1);
    struct stat st;
    NT(!stat(p, &st) && S_ISREG(st.st_mode) && (st.st_mode & 0777) == 0644);
    /* again: ours is already there, nothing to do; no leftover beside it */
    NT(nm_conf_write(root, w) == NM_OK && nt_same(p, want));
    snprintf(q, sizeof q, "%s/etc/NetworkManager/conf.d/.00-lordos-wlp0s20f3.conf.tmp", root);
    NT(access(q, F_OK) != 0);
    /* a leftover of a run that died doesn't stop the next one */
    NT(nm_conf_remove(root, w) == 1 && access(p, F_OK) != 0 && nm_conf_remove(root, w) == 0);
    NT(!mg_write(root, "/etc/NetworkManager/conf.d/.00-lordos-wlp0s20f3.conf.tmp", "half", 0600));
    NT(nm_conf_write(root, w) == NM_OK && nt_same(p, want) && access(q, F_OK) != 0);
    /* someone else's file of that name: never overwritten, never removed */
    NT(!mg_write(root, "/etc/NetworkManager/conf.d/00-lordos-wlp0s20f3.conf", "[keyfile]\nunmanaged-devices=none\n", 0644));
    NT(nm_conf_ours(root, w) == NM_E_FOREIGN && nm_conf_write(root, w) == NM_E_FOREIGN && nm_conf_remove(root, w) == NM_E_FOREIGN);
    NT(nt_same(p, "[keyfile]\nunmanaged-devices=none\n"));
    /* ours with one more line is not ours */
    snprintf(q, sizeof q, "%smanaged=1\n", want);
    NT(!mg_write(root, "/etc/NetworkManager/conf.d/00-lordos-wlp0s20f3.conf", q, 0644));
    NT(nm_conf_ours(root, w) == NM_E_FOREIGN && nm_conf_remove(root, w) == NM_E_FOREIGN);
    /* a link with that name (to a file that holds our very text): not followed, not replaced */
    NT(!unlink(p));
    NT(!mg_write(root, "/elsewhere/target", want, 0644));
    snprintf(q, sizeof q, "%s/elsewhere/target", root);
    NT(!symlink(q, p));
    NT(nm_conf_ours(root, w) == NM_E_FOREIGN && nm_conf_write(root, w) == NM_E_FOREIGN && nm_conf_remove(root, w) == NM_E_FOREIGN);
    NT(!lstat(p, &st) && S_ISLNK(st.st_mode) && nt_same(q, want));
    NT(!unlink(p));
    /* a folder with that name */
    NT(!mkdir(p, 0755) && nm_conf_write(root, w) == NM_E_FOREIGN && nm_conf_remove(root, w) == NM_E_FOREIGN && !rmdir(p));
    /* another interface's file is its own */
    NT(nm_conf_write(root, "enp1s0") == NM_OK && nm_conf_ours(root, "enp1s0") == 1 && nm_conf_ours(root, w) == 0);
    NT(nm_conf_remove(root, w) == 0 && nm_conf_ours(root, "enp1s0") == 1);
    /* conf.d writable by others: refused */
    snprintf(q, sizeof q, "%s/etc/NetworkManager/conf.d", root);
    NT(!chmod(q, 0777) && nm_conf_write(root, w) == NM_E_DIR && nm_conf_remove(root, "enp1s0") == NM_E_DIR);
    NT(!chmod(q, 0775) && nm_conf_write(root, w) == NM_E_DIR);
    NT(!chmod(q, 0755) && nm_conf_write(root, w) == NM_OK && nm_conf_remove(root, w) == 1);
    /* conf.d is a link to another folder: refused, and nothing appears there */
    snprintf(cmd, sizeof cmd, "%s/etc/NetworkManager/conf.d.real", root);
    NT(!rename(q, cmd) && !symlink(cmd, q));
    NT(nm_conf_write(root, w) == NM_E_DIR && nm_conf_ours(root, "enp1s0") == NM_E_DIR && nm_conf_remove(root, "enp1s0") == NM_E_DIR);
    snprintf(p, sizeof p, "%s/00-lordos-wlp0s20f3.conf", cmd);
    NT(access(p, F_OK) != 0);
    NT(!unlink(q) && !rename(cmd, q));
    /* NetworkManager's own folder is a link, or writable by others */
    snprintf(q, sizeof q, "%s/etc/NetworkManager", root);
    NT(!chmod(q, 0757) && nm_conf_write(root, w) == NM_E_DIR && !nm_installed(root) && !chmod(q, 0755));
    snprintf(cmd, sizeof cmd, "%s/etc/NM.real", root);
    NT(!rename(q, cmd) && !symlink(cmd, q) && nm_conf_write(root, w) == NM_E_DIR && !nm_installed(root));
    NT(!unlink(q) && !rename(cmd, q) && nm_conf_write(root, w) == NM_OK);
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", root);
    if (system(cmd)) bad++;
    printf("nmtake: %s\n", bad ? "BAD" : "ok");
    return bad;
}

static void print_json(const char *what, char *j) {
    printf("%s: %s\n", what, j ? j : "(error)");
    free(j);
}

static void on_change(const char *what) { printf("change: %s\n", what); fflush(stdout); }

/* ---- ifwatch: fakes for what actions.c supplies ---- */

static int fw_init = 1, fw_managed, fw_busy, fw_fail, fw_applied, fw_stopped;
static char fw_last[16];
static int fw_candidate(const char *n) { return n[0] != 'v'; }             /* v…: virtual, no config */
static int fw_initialized(int index) { (void)index; return fw_init; }
static int fw_is_managed(const char *n) { (void)n; return fw_managed; }
static int fw_is_busy(const char *n) { (void)n; return fw_busy; }
static int fw_apply(const char *n) { snprintf(fw_last, sizeof fw_last, "%s", n); fw_applied++; return fw_fail ? -1 : 0; }
static void fw_stop(const char *n) { (void)n; fw_stopped++; }

static int test_ifwatch(void) {
    static const IfOps o = { fw_candidate, fw_initialized, fw_is_managed, fw_is_busy, fw_apply, fw_stop };
    IfTable t = {0};
    int bad = 0, got = 0;
#define IW(x) do { if (!(x)) { printf("FAIL ifwatch:%d: %s\n", __LINE__, #x); bad++; } } while (0)
    /* boot: the wired NIC is there, the radio isn't yet */
    IfNow boot[] = { { 1, "eth0" }, { 2, "veth0" } };
    IW(ifwatch_step(&t, boot, 2, &o, 0, 1, &got) == 0 && got == 1 && fw_applied == 1);
    /* the same interfaces: a notification changes nothing, also after net-down */
    IW(ifwatch_step(&t, boot, 2, &o, 100, 0, &got) == 0 && fw_applied == 1);
    /* the radio appears 9 s later: never at boot, not forgotten either */
    IfNow late[] = { { 1, "eth0" }, { 2, "veth0" }, { 3, "wlan0" } };
    fw_init = 0;
    IW(ifwatch_step(&t, late, 3, &o, 9000, 0, &got) == 1 && fw_applied == 1);
    /* udev renames it: the config of the final name is the one applied */
    IfNow named[] = { { 1, "eth0" }, { 2, "veth0" }, { 3, "wlp3s0" } };
    fw_init = 1;
    IW(ifwatch_step(&t, named, 3, &o, 9500, 0, &got) == 1 && fw_applied == 1);     /* the grace second */
    IW(ifwatch_step(&t, named, 3, &o, 10100, 0, &got) == 0 && fw_applied == 2 && !strcmp(fw_last, "wlp3s0"));
    IW(ifwatch_step(&t, named, 3, &o, 10600, 0, &got) == 0 && fw_applied == 2);
    /* it leaves (a driver reload): its daemons stop, and the new device waits for them */
    IW(ifwatch_step(&t, boot, 2, &o, 11000, 0, &got) == 0 && fw_stopped == 1);
    IfNow back[] = { { 1, "eth0" }, { 2, "veth0" }, { 4, "wlp3s0" } };
    fw_busy = 1;
    IW(ifwatch_step(&t, back, 3, &o, 12100, 0, &got) == 1 && fw_applied == 2);
    fw_busy = 0;
    IW(ifwatch_step(&t, back, 3, &o, 13200, 0, &got) == 0 && fw_applied == 3);
    /* it belongs to the system's network manager: left alone */
    IfNow sys[] = { { 1, "eth0" }, { 2, "veth0" }, { 4, "wlp3s0" }, { 5, "enx1" } };
    fw_managed = 1;
    IW(ifwatch_step(&t, sys, 4, &o, 13300, 0, &got) == 1);
    IW(ifwatch_step(&t, sys, 4, &o, 14400, 0, &got) == 0 && fw_applied == 3);
    fw_managed = 0;
    /* a failure is retried a few times, then it stops trying */
    IfNow bad6[] = { { 1, "eth0" }, { 2, "veth0" }, { 4, "wlp3s0" }, { 5, "enx1" }, { 6, "wlan1" } };
    fw_fail = 1;
    IW(ifwatch_step(&t, bad6, 5, &o, 20000, 0, &got) == 1);
    IW(ifwatch_step(&t, bad6, 5, &o, 21100, 0, &got) == 1 && fw_applied == 4);
    IW(ifwatch_step(&t, bad6, 5, &o, 22000, 0, &got) == 1 && fw_applied == 4);     /* not before its time */
    IW(ifwatch_step(&t, bad6, 5, &o, 26200, 0, &got) == 1 && fw_applied == 5);
    IW(ifwatch_step(&t, bad6, 5, &o, 31300, 0, &got) == 0 && fw_applied == 6);
    IW(ifwatch_step(&t, bad6, 5, &o, 40000, 0, &got) == 0 && fw_applied == 6);
    fw_fail = 0;
    /* udev never finishes: not forever */
    IfNow slow[] = { { 1, "eth0" }, { 2, "veth0" }, { 7, "wlan2" } };
    fw_init = 0;
    IW(ifwatch_step(&t, slow, 3, &o, 50000, 0, &got) == 1);
    IW(ifwatch_step(&t, slow, 3, &o, 50000 + IFW_WAIT_MS, 0, &got) == 0 && !strcmp(fw_last, "wlan2"));
#undef IW
    printf("ifwatch: %s\n", bad ? "FAILED" : "ok");
    return bad;
}

/* ---- wake: fakes for what actions.c supplies ---- */

static int wk_on = 1, wk_state = WK_OK, wk_busy_n, wk_renews, wk_reassocs, wk_stops, wk_starts, wk_fix_on;
static char wk_last[32];
static int wkf_active(const char *n) { (void)n; return wk_on; }
static int wkf_health(const char *n) { (void)n; return wk_state; }
static void wkf_renew(const char *n) { (void)n; wk_renews++; }
static void wkf_reassoc(const char *n) { (void)n; wk_reassocs++; if (wk_fix_on == 1) wk_state = WK_OK; }
static void wkf_stop(const char *n) { (void)n; wk_stops++; wk_busy_n = 2; }
static int wkf_busy(const char *n) { (void)n; return wk_busy_n > 0 ? wk_busy_n-- : 0; }
static void wkf_start(const char *n) { (void)n; wk_starts++; if (wk_fix_on == 2) wk_state = WK_OK; }
static void wkf_log(const char *n, const char *what, int why) { (void)n; (void)why; snprintf(wk_last, sizeof wk_last, "%s", what); }

/* Runs the steps it asks for until it's done or ms reaches until; returns the ms it finished at (-1: not done). */
static long wk_run(WakeTable *t, const WakeOps *o, long from, long until) {
    long at = from + WAKE_SETTLE_MS;
    while (at >= 0 && at <= until) {
        long next = wake_step(t, o, at);
        if (next < 0) return at;
        at = next;
    }
    return -1;
}

static int test_wake(void) {
    static const WakeOps o = { wkf_active, wkf_health, wkf_renew, wkf_reassoc, wkf_stop, wkf_busy, wkf_start, wkf_log };
    const char *one[] = { "wlan0" };
    WakeTable t = {0};
    int bad = 0;
#define WK(x) do { if (!(x)) { printf("FAIL wake:%d: %s\n", __LINE__, #x); bad++; } } while (0)
    /* it works after waking: nothing touched but the lease, which gets confirmed */
    wake_begin(&t, one, 1, 0);
    WK(wake_step(&t, &o, 1000) == WAKE_SETTLE_MS);                 /* not before it settles */
    WK(wk_run(&t, &o, 0, 60000) == WAKE_SETTLE_MS && wk_renews == 1 && !wk_reassocs && !wk_stops && !strcmp(wk_last, "ok"));
    /* it associates late but on its own (within the first seconds): no re-association */
    wk_state = WK_NOT_ASSOCIATED;
    wake_begin(&t, one, 1, 100000);
    WK(wake_step(&t, &o, 100000 + WAKE_SETTLE_MS) == 100000 + WAKE_SETTLE_MS + WAKE_CHECK_MS);
    wk_state = WK_OK;
    WK(wake_step(&t, &o, 100000 + WAKE_SETTLE_MS + WAKE_CHECK_MS) == -1 && wk_renews == 2 && !wk_reassocs);
    /* the case of issue #14: associated, "up", but the gateway never answers; re-associating fixes it */
    wk_state = WK_NO_GATEWAY;
    wk_fix_on = 1;
    wake_begin(&t, one, 1, 200000);
    long done = wk_run(&t, &o, 200000, 300000);
    WK(done >= 200000 + WAKE_REASSOC_MS && done < 200000 + WAKE_REASSOC_MS + WAKE_SETTLE_MS + WAKE_CHECK_MS + 1);
    WK(wk_reassocs == 1 && !wk_stops && !strcmp(wk_last, "recovered-reassociate"));
    /* re-associating isn't enough: the card off and on, as by hand, once its daemons have exited */
    wk_state = WK_NO_GATEWAY;
    wk_fix_on = 2;
    wake_begin(&t, one, 1, 400000);
    done = wk_run(&t, &o, 400000, 500000);
    WK(done > 400000 + WAKE_REASSOC_MS + WAKE_RESET_MS && wk_reassocs == 2 && wk_stops == 1 && wk_starts == 1 && !wk_busy_n);
    WK(!strcmp(wk_last, "recovered-reset"));
    /* nothing helps: it gives up, says so, and doesn't loop */
    wk_state = WK_NO_CARRIER;
    wk_fix_on = 0;
    wake_begin(&t, one, 1, 600000);
    done = wk_run(&t, &o, 600000, 700000);
    WK(done >= 600000 + WAKE_REASSOC_MS + WAKE_RESET_MS + WAKE_GIVEUP_MS && wk_reassocs == 3 && wk_stops == 2 && wk_starts == 2);
    WK(!strcmp(wk_last, "failed") && t.n == 0);
    /* turned off (net-down) while being looked at: left alone */
    wake_begin(&t, one, 1, 800000);
    wk_on = 0;
    WK(wk_run(&t, &o, 800000, 900000) == 800000 + WAKE_SETTLE_MS && wk_reassocs == 3 && !strcmp(wk_last, "skipped"));
    wk_on = 1;
    /* a new wake replaces a round still going; no interfaces: nothing to do */
    wake_begin(&t, one, 1, 1000000);
    wake_begin(&t, one, 0, 1000500);
    WK(t.n == 0 && wake_step(&t, &o, 1010000) == -1);
#undef WK
    printf("wake: %s\n", bad ? "FAILED" : "ok");
    return bad;
}

/* GitHub #124: a click on a saved network joins it without a password, and that join must keep the
 * saved key (a password, or the derived key the first-run file leaves) instead of saving the network
 * again as an open one. wifi_act_connect keeps the saved file whenever this says it holds a key. */
static int test_wifi_saved(void) {
    int bad = 0;
#define WS(x) do { if (!(x)) { printf("FAIL wifi-saved:%d: %s\n", __LINE__, #x); bad++; } } while (0)
    WS(wifi_saved_kind(NULL) == WIFI_SAVED_OPEN);                           /* nothing saved */
    WS(wifi_saved_kind("pass=\n") == WIFI_SAVED_OPEN);                      /* a saved open network */
    WS(wifi_saved_kind("") == WIFI_SAVED_OPEN);
    WS(wifi_saved_kind("pass=hunter22\n") == WIFI_SAVED_PASS);
    WS(wifi_saved_kind("pass=a password with spaces\n") == WIFI_SAVED_PASS);
    WS(wifi_saved_kind("psk=0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\n") == WIFI_SAVED_PSK);
    /* a broken file isn't a key: joining it as before is all that can be done */
    WS(wifi_saved_kind("psk=0123\n") == WIFI_SAVED_OPEN);
    WS(wifi_saved_kind("psk=0123456789ABCDEF0123456789abcdef0123456789abcdef0123456789abcdef\n") == WIFI_SAVED_OPEN);
    WS(wifi_saved_kind("pass=bad\x01key\n") == WIFI_SAVED_OPEN);
#undef WS
    printf("wifi-saved: %s\n", bad ? "FAILED" : "ok");
    return bad;
}

/* GitHub #167: net-wifi-scan marks the network the interface is joined to, from wpa_supplicant's STATUS. Only a
 * finished association counts, and the SSID comes back unescaped and at most 32 bytes. */
static int test_wifi_status(void) {
    int bad = 0;
    char ss[40];
#define WT(x) do { if (!(x)) { printf("FAIL wifi-status:%d: %s\n", __LINE__, #x); bad++; } } while (0)
    const char *joined = "bssid=aa:bb:cc:dd:ee:ff\nfreq=5180\nssid=Casa 5G\nid=0\nmode=station\npairwise_cipher=CCMP\n"
                         "key_mgmt=WPA2-PSK\nwpa_state=COMPLETED\nip_address=192.168.1.20\naddress=11:22:33:44:55:66\n";
    WT(wifi_status_ssid(joined, ss, sizeof ss) == 1 && !strcmp(ss, "Casa 5G"));
    /* "bssid=" and "p2p_device_address=" lines aren't the ssid */
    WT(wifi_status_ssid("wpa_state=COMPLETED\nbssid=aa:bb:cc:dd:ee:ff\n", ss, sizeof ss) == 0 && !ss[0]);
    WT(wifi_status_ssid("ssid=Casa\nwpa_state=ASSOCIATING\n", ss, sizeof ss) == 0 && !ss[0]);
    WT(wifi_status_ssid("wpa_state=DISCONNECTED\naddress=11:22:33:44:55:66\n", ss, sizeof ss) == 0);
    WT(wifi_status_ssid("wpa_state=COMPLETED\nssid=caf\\xc3\\xa9 \\\"x\\\"\n", ss, sizeof ss) == 1 && !strcmp(ss, "caf\xc3\xa9 \"x\""));
    WT(wifi_status_ssid("wpa_state=COMPLETED\nssid=0123456789012345678901234567890123\n", ss, sizeof ss) == 0);  /* 34 bytes */
    WT(wifi_status_ssid("wpa_state=COMPLETED", ss, sizeof ss) == 0);
    WT(wifi_status_ssid(NULL, ss, sizeof ss) == 0);
    WT(wifi_status_ssid("ssid=Casa\nwpa_state=COMPLETED", ss, 4) == 0);   /* doesn't fit: nothing, never cut */
#undef WT
    printf("wifi-status: %s\n", bad ? "FAILED" : "ok");
    return bad;
}

/* Hidden networks (0.8.9.6.3): Settings → Network → Wi-Fi → "Join hidden network…" sends a fourth line to
 * net-wifi-connect. Only the closed words are accepted, each at most once; the password must fit the security chosen. */
static int test_wifi_hidden(void) {
    int bad = 0;
    WifiOpts o;
#define WH(x) do { if (!(x)) { printf("FAIL wifi-hidden:%d: %s\n", __LINE__, #x); bad++; } } while (0)
    WH(wifi_parse_opts(NULL, &o) == 0 && !o.hidden && o.sec == WIFI_SEC_AUTO);      /* the three-line form, as before */
    WH(wifi_parse_opts("", &o) == 0 && !o.hidden && o.sec == WIFI_SEC_AUTO);
    WH(wifi_parse_opts("hidden", &o) == 0 && o.hidden && o.sec == WIFI_SEC_AUTO);
    WH(wifi_parse_opts("hidden security=wpa2", &o) == 0 && o.hidden && o.sec == WIFI_SEC_WPA2);
    WH(wifi_parse_opts("security=wpa3 hidden", &o) == 0 && o.hidden && o.sec == WIFI_SEC_WPA3);
    WH(wifi_parse_opts("hidden security=wpa2-wpa3", &o) == 0 && o.sec == WIFI_SEC_MIXED);
    WH(wifi_parse_opts("hidden security=open", &o) == 0 && o.sec == WIFI_SEC_OPEN);
    /* anything else is refused: unknown words, repeats, odd spacing, other values, a line break, too long */
    WH(wifi_parse_opts("hidden hidden", &o) == -1);
    WH(wifi_parse_opts("security=wpa2 security=wpa3", &o) == -1);
    WH(wifi_parse_opts("Hidden", &o) == -1);
    WH(wifi_parse_opts("hidden ", &o) == -1);
    WH(wifi_parse_opts(" hidden", &o) == -1);
    WH(wifi_parse_opts("hidden  security=wpa2", &o) == -1);
    WH(wifi_parse_opts("security=", &o) == -1);
    WH(wifi_parse_opts("security=wep", &o) == -1);
    WH(wifi_parse_opts("security=wpa2/wpa3", &o) == -1);
    WH(wifi_parse_opts("security=wpa2x", &o) == -1);
    WH(wifi_parse_opts("security=enterprise", &o) == -1);
    WH(wifi_parse_opts("hidden\nsecurity=wpa2", &o) == -1);
    WH(wifi_parse_opts("hidden\tsecurity=wpa2", &o) == -1);
    WH(wifi_parse_opts("scan_ssid=1", &o) == -1);
    WH(wifi_parse_opts("hidden security=wpa2 hidden security=wpa2 hidden security=wpa2 hidden xx", &o) == -1);   /* > 63 */
    /* the key wpa_supplicant gets for each security */
    WH(!strcmp(wifi_key_mgmt(WIFI_SEC_OPEN, 0), "NONE") && !wifi_key_mgmt(WIFI_SEC_OPEN, 8));
    WH(!strcmp(wifi_key_mgmt(WIFI_SEC_WPA2, 8), "WPA-PSK WPA-PSK-SHA256") && !wifi_key_mgmt(WIFI_SEC_WPA2, 64) && !wifi_key_mgmt(WIFI_SEC_WPA2, 0));
    WH(!strcmp(wifi_key_mgmt(WIFI_SEC_WPA3, 8), "SAE") && !strcmp(wifi_key_mgmt(WIFI_SEC_WPA3, 100), "SAE") && !wifi_key_mgmt(WIFI_SEC_WPA3, 7));
    WH(!strcmp(wifi_key_mgmt(WIFI_SEC_MIXED, 63), "WPA-PSK WPA-PSK-SHA256 SAE") && !wifi_key_mgmt(WIFI_SEC_MIXED, 64));
    WH(!strcmp(wifi_key_mgmt(WIFI_SEC_AUTO, 0), "NONE") && !strcmp(wifi_key_mgmt(WIFI_SEC_AUTO, 20), "WPA-PSK WPA-PSK-SHA256 SAE"));
    WH(!strcmp(wifi_key_mgmt(WIFI_SEC_AUTO, 64), "SAE") && !wifi_key_mgmt(WIFI_SEC_AUTO, 5) && !wifi_key_mgmt(WIFI_SEC_AUTO, 129));
    WH(!wifi_key_mgmt(99, 10));
    WH(wifi_pass_ok(WIFI_SEC_WPA2, "hunter2222") && !wifi_pass_ok(WIFI_SEC_WPA2, "short") && !wifi_pass_ok(WIFI_SEC_WPA2, ""));
    WH(wifi_pass_ok(WIFI_SEC_OPEN, "") && !wifi_pass_ok(WIFI_SEC_OPEN, "hunter2222"));
    WH(!wifi_pass_ok(WIFI_SEC_WPA3, "bad\x01password") && !wifi_pass_ok(WIFI_SEC_WPA3, "bad\x7fpassword") && !wifi_pass_ok(WIFI_SEC_AUTO, NULL));
    WH(wifi_pass_ok(WIFI_SEC_AUTO, "") && wifi_pass_ok(WIFI_SEC_AUTO, "a password with spaces"));
#undef WH
    printf("wifi-hidden: %s\n", bad ? "FAILED" : "ok");
    return bad;
}

/* GitHub #114: the bars on the Control Center's Wi-Fi icon come from the level in /proc/net/wireless, which
 * lord.net.interfaces() passes on as "signal" (dBm). Only a real reading counts: a radio that is not associated
 * says 0 or -256, and a line that is cut short or names another interface gives nothing. */
static int test_wireless(void) {
    int bad = 0, d = 0;
#define WL(x) do { if (!(x)) { printf("FAIL wireless:%d: %s\n", __LINE__, #x); bad++; } } while (0)
    const char *proc =
        "Inter-| sta-|   Quality        |   Discarded packets               | Missed | WE\n"
        " face | tus | link level noise |  nwid  crypt   frag  retry   misc | beacon | 22\n"
        "wlp2s0: 0000   54.  -56.  -256        0      0      0      0     40        0\n"
        " wlan0: 0000   70   -40   -256        0      0      0      0      0        0\n"
        "wlan1: 0000    0.    0.  -256        0      0      0      0      0        0\n"
        "wlan2: 0000    0    -256.  -256       0      0      0      0      0        0\n"
        "wlan3: 0000   12.  -95*  -256        0      0      0      0      0        0\n"
        "wlan4: 0000   12.\n";
    WL(net_wireless_level(proc, "wlp2s0", &d) == 1 && d == -56);
    WL(net_wireless_level(proc, "wlan0", &d) == 1 && d == -40);      /* leading spaces, no '.' */
    WL(net_wireless_level(proc, "wlan1", &d) == 0);                  /* not associated: 0 */
    WL(net_wireless_level(proc, "wlan2", &d) == 0);                  /* -256: no reading */
    WL(net_wireless_level(proc, "wlan3", &d) == 1 && d == -95);      /* the invalid mark is skipped */
    WL(net_wireless_level(proc, "wlan4", &d) == 0);                  /* cut short: no level */
    WL(net_wireless_level(proc, "wlan", &d) == 0);                   /* a prefix of a name is not that name */
    WL(net_wireless_level(proc, "wlp2s", &d) == 0);
    WL(net_wireless_level(proc, "eth0", &d) == 0);
    WL(net_wireless_level(proc, "", &d) == 0);
    WL(net_wireless_level(NULL, "wlan0", &d) == 0);
    WL(net_wireless_level("", "wlan0", &d) == 0);
    WL(net_wireless_level("wlan0: 0000 54. -56.", "wlan0", &d) == 1 && d == -56);   /* no newline at the end */
    WL(net_wireless_level("wlan0: zz", "wlan0", &d) == 0);
    WL(net_wireless_level("wlan0:\nwlan5: 0000 1. -60.\n", "wlan0", &d) == 0);    /* never reads the next line */
    WL(net_wireless_level("wlan0: 0000 54. -500.\n", "wlan0", &d) == 0);           /* out of range */
    /* GitHub #192: the connected network's name ("ssid") from nl80211, raw bytes the access point chose: only
     * well-formed UTF-8 without control characters reaches the interfaces' JSON */
    char s[33];
#define SS(lit, ok) (net_ssid_text((const unsigned char *)(lit), sizeof(lit) - 1, s, sizeof s) == (ok))
    WL(SS("Casa", 1) && !strcmp(s, "Casa"));
    WL(SS("Caf\xc3\xa9 \xe2\x98\x95 \xf0\x9f\x93\xb6", 1) && !strcmp(s, "Caf\xc3\xa9 \xe2\x98\x95 \xf0\x9f\x93\xb6"));   /* 2, 3 and 4 bytes */
    WL(SS("12345678901234567890123456789012", 1) && strlen(s) == 32);   /* the longest an SSID can be */
    WL(SS("123456789012345678901234567890123", 0) && !s[0]);           /* 33 bytes: not an SSID */
    WL(SS("", 0));
    WL(SS("a\nb", 0) && !s[0]);                                      /* a control character */
    WL(SS("a\x7f", 0));                                               /* DEL */
    WL(SS("a\xc2\x85", 0));                                           /* a C1 control (NEL) */
    WL(SS("\xff\xfe", 0));                                            /* not UTF-8 */
    WL(SS("ab\xc3", 0));                                              /* cut in the middle of a character */
    WL(SS("\xc0\xaf", 0));                                            /* overlong */
    WL(SS("\xed\xa0\x80", 0));                                        /* a surrogate */
    WL(SS("\xf4\x90\x80\x80", 0));                                    /* past U+10FFFF */
    WL(SS("a\"b\\c", 1) && !strcmp(s, "a\"b\\c"));                    /* quotes are the JSON writer's to escape */
    WL(net_ssid_text((const unsigned char *)"Casa", 4, s, 4) == 0);  /* no room for the NUL */
    WL(net_ssid_text(NULL, 4, s, sizeof s) == 0);
#undef SS
#undef WL
    printf("wireless: %s\n", bad ? "FAILED" : "ok");
    return bad;
}

/* One process's word about an interface (issue #350; state.c net_proc_holds): what makes a wpa_supplicant or DHCP
 * client the system's, never LordOS's own, never a user's. */
#define PH(x) do { if (!(x)) { printf("FAIL prochold:%d: %s\n", __LINE__, #x); bad++; } } while (0)
static int test_prochold(void) {
    int bad = 0;
    const char *w = "wlp13s0";
#define HOLDS(comm, args, uid) net_proc_holds(comm, args, sizeof args, uid, w)
    static const char ifup[] = "/sbin/wpa_supplicant\0-s\0-B\0-P\0/run/wpa_supplicant.wlp13s0.pid\0-i\0wlp13s0\0-D\0nl80211,wext\0-C\0/run/wpa_supplicant";
    static const char unit[] = "/sbin/wpa_supplicant\0-c/etc/wpa_supplicant/wpa_supplicant-wlp13s0.conf\0-Dnl80211,wext\0-iwlp13s0";
    static const char ours[] = "/usr/sbin/wpa_supplicant\0-i\0wlp13s0\0-c\0/run/lordos/wpa/wlp13s0.conf\0-D\0nl80211\0-P\0/run/lordos/wpa/wlp13s0.pid";
    static const char dbus[] = "/usr/sbin/wpa_supplicant\0-u\0-s\0-O\0/run/wpa_supplicant";
    static const char other[] = "/sbin/wpa_supplicant\0-i\0wlan1\0-c\0/etc/wpa_supplicant/wlp13s0.conf";
    static const char dhcl[] = "/sbin/dhclient\0-4\0-v\0-i\0-pf\0/run/dhclient.wlp13s0.pid\0-lf\0/var/lib/dhcp/dhclient.wlp13s0.leases\0-I\0-df\0/var/lib/dhcp/dhclient6.wlp13s0.leases\0wlp13s0";
    static const char dhcpcd[] = "dhcpcd: wlp13s0 [ip4]";
    static const char dhcpcd_other[] = "dhcpcd: wlp13s01 [ip4]";
    static const char dhcpcd_args[] = "/usr/sbin/dhcpcd\0-4\0-w\0wlp13s0";
    PH(HOLDS("wpa_supplicant\n", ifup, 0) == NET_MGR_WPA);
    PH(HOLDS("wpa_supplicant", unit, 0) == NET_MGR_WPA);
    PH(HOLDS("wpa_supplicant", ours, 0) == NET_MGR_NONE);           /* LordOS's own */
    PH(HOLDS("wpa_supplicant", dbus, 0) == NET_MGR_NONE);           /* NetworkManager's, over D-Bus: NetworkManager's word */
    PH(HOLDS("wpa_supplicant", other, 0) == NET_MGR_NONE);          /* another card, whatever its file is called */
    PH(HOLDS("wpa_supplicant", ifup, 1000) == NET_MGR_NONE);        /* anyone can call a process that */
    PH(HOLDS("dhclient", dhcl, 0) == NET_MGR_DHCLIENT);
    PH(HOLDS("dhcpcd", dhcpcd, 0) == NET_MGR_DHCPCD);
    PH(HOLDS("dhcpcd", dhcpcd_args, 0) == NET_MGR_DHCPCD);
    PH(HOLDS("dhcpcd", dhcpcd_other, 0) == NET_MGR_NONE);           /* a longer name isn't this one */
    PH(HOLDS("bash", ifup, 0) == NET_MGR_NONE && HOLDS("wpa_supplicant_x", ifup, 0) == NET_MGR_NONE);
    PH(net_proc_holds("wpa_supplicant", ifup, sizeof ifup, 0, "wlp13") == NET_MGR_NONE);
    PH(net_proc_holds(NULL, ifup, sizeof ifup, 0, w) == NET_MGR_NONE && net_proc_holds("dhclient", NULL, 0, 0, w) == NET_MGR_NONE);
    PH(net_proc_holds("dhclient", "dhclient", 8, 0, w) == NET_MGR_NONE);       /* not NUL-terminated, no arguments */
#undef HOLDS
    printf("prochold: %s\n", bad ? "BAD" : "ok");
    return bad;
}

/* ifupdown's lines for one interface, commented out and back (issue #350; ifdtake.c). The Debian installer's file with a
 * Wi-Fi card is the case reported. */
#define IT(x) do { if (!(x)) { printf("FAIL ifdtake:%d: %s\n", __LINE__, #x); bad++; } } while (0)
static int it_same(const char *path, const char *want) {
    char *t = read_file(path, 65536, NULL);
    int ok = t && !strcmp(t, want);
    if (t && !ok) printf("--- %s\n%s---\n", path, t);
    free(t);
    return ok;
}
static int test_ifdtake(void) {
    int bad = 0;
    const char *w = "wlp13s0";
    char *out = NULL;
    int ch = -1;
    static const char debian[] =
        "# This file describes the network interfaces available on your system\n"
        "# and how to activate them. For more information, see interfaces(5).\n\n"
        "source /etc/network/interfaces.d/*\n\n"
        "# The loopback network interface\nauto lo\niface lo inet loopback\n\n"
        "# The primary network interface\nallow-hotplug wlp13s0\niface wlp13s0 inet dhcp\n"
        "\twpa-ssid Sameer\n\twpa-psk  not-a-real-password\n\n"
        "allow-hotplug enp7s0\niface enp7s0 inet dhcp\n";
    static const char debian_off[] =
        "# This file describes the network interfaces available on your system\n"
        "# and how to activate them. For more information, see interfaces(5).\n\n"
        "source /etc/network/interfaces.d/*\n\n"
        "# The loopback network interface\nauto lo\niface lo inet loopback\n\n"
        "# The primary network interface\n"
        "# LordOS (net-manage wlp13s0): allow-hotplug wlp13s0\n"
        "# LordOS (net-manage wlp13s0): iface wlp13s0 inet dhcp\n"
        "# LordOS (net-manage wlp13s0): \twpa-ssid Sameer\n"
        "# LordOS (net-manage wlp13s0): \twpa-psk  not-a-real-password\n\n"
        "allow-hotplug enp7s0\niface enp7s0 inet dhcp\n";
    IT(ifd_text_names(debian, w) && ifd_text_names(debian, "enp7s0") && !ifd_text_names(debian, "wlp13s") && !ifd_text_names(debian, "eth0"));
    IT(ifd_disable_text(debian, w, &out, &ch) == IFD_OK && ch == 4 && out && !strcmp(out, debian_off));
    if (out && strcmp(out, debian_off)) printf("--- got\n%s---\n", out);
    IT(!ifd_text_names(out, w) && ifd_text_names(out, "enp7s0"));
    /* again: nothing more to do */
    char *again = NULL;
    IT(ifd_disable_text(out, w, &again, &ch) == IFD_OK && ch == 0 && again && !strcmp(again, debian_off));
    free(again);
    /* and back, exactly */
    IT(ifd_restore_text(out, w, &again, &ch) == IFD_OK && ch == 4 && again && !strcmp(again, debian));
    free(again);
    /* another interface's marks are its own */
    IT(ifd_restore_text(out, "enp7s0", &again, &ch) == IFD_OK && ch == 0 && !strcmp(again, debian_off));
    free(again);
    free(out);
    /* a line that lists others too stays for them; aliases and inet6 go with the interface; the next stanza is untouched */
    static const char multi[] = "auto lo wlp13s0 enp7s0\nallow-hotplug wlp13s0\nno-auto-down wlp13s0\n"
        "iface wlp13s0 inet6 auto\n  privext 2\n# a note\niface wlp13s0:1 inet static\n  address 10.0.0.2/24\n"
        "mapping eth9\n  script /bin/true\niface enp7s0 inet dhcp\n";
    static const char multi_off[] =
        "# LordOS (net-manage wlp13s0): auto lo wlp13s0 enp7s0\n# LordOS (net-manage wlp13s0) wrote the next line\nauto lo enp7s0\n"
        "# LordOS (net-manage wlp13s0): allow-hotplug wlp13s0\n# LordOS (net-manage wlp13s0): no-auto-down wlp13s0\n"
        "# LordOS (net-manage wlp13s0): iface wlp13s0 inet6 auto\n# LordOS (net-manage wlp13s0):   privext 2\n# a note\n"
        "# LordOS (net-manage wlp13s0): iface wlp13s0:1 inet static\n# LordOS (net-manage wlp13s0):   address 10.0.0.2/24\n"
        "mapping eth9\n  script /bin/true\niface enp7s0 inet dhcp\n";
    IT(ifd_disable_text(multi, w, &out, &ch) == IFD_OK && ch == 7 && out && !strcmp(out, multi_off));
    if (out && strcmp(out, multi_off)) printf("--- got\n%s---\n", out);
    IT(ifd_restore_text(out, w, &again, &ch) == IFD_OK && !strcmp(again, multi));
    free(again);
    free(out);
    /* a last line without its newline */
    IT(ifd_disable_text("iface wlp13s0 inet dhcp", w, &out, &ch) == IFD_OK && ch == 1 && !strcmp(out, "# LordOS (net-manage wlp13s0): iface wlp13s0 inet dhcp\n"));
    free(out);
    /* what isn't edited: a continuation, a mapping or a rename that names it */
    IT(ifd_disable_text("iface wlp13s0 inet dhcp\n  wpa-ssid \\\n  Sameer\n", w, &out, &ch) == IFD_E_COMPLEX && !out);
    IT(ifd_disable_text("mapping wlp13s0\n  script /usr/local/bin/pick\n  map home wlp13s0-home\n", w, &out, &ch) == IFD_E_COMPLEX);
    IT(ifd_disable_text("rename wlan0=wlp13s0\niface wlp13s0 inet dhcp\n", w, &out, &ch) == IFD_E_COMPLEX);
    /* a continuation in a file that doesn't name it doesn't matter; one in a comment never does */
    IT(ifd_disable_text("iface eth0 inet dhcp \\\n  hwaddress 00:11:22:33:44:55\n", w, &out, &ch) == IFD_OK && ch == 0);
    free(out);
    IT(ifd_disable_text("# see \\\niface wlp13s0 inet dhcp\n", w, &out, &ch) == IFD_OK && ch == 1);
    free(out);
    /* names that aren't interface names */
    static const char *const hostile[] = { "", "..", "a/b", "a b", "wl\nauto", "abcdefghijklmnop", "a*", NULL };
    for (int i = 0; hostile[i]; i++) {
        IT(ifd_disable_text(debian, hostile[i], &out, &ch) == IFD_E_NAME && !out);
        IT(ifd_restore_text(debian, hostile[i], &out, &ch) == IFD_E_NAME && !out);
        IT(!ifd_text_names(debian, hostile[i]));
    }

    /* ---- on files, under a root of fixtures ---- */
    char root[] = "/tmp/lordos-net-ifdtake-XXXXXX", p[600], q[600], cmd[700];
    if (!mkdtemp(root)) { printf("FAIL ifdtake: no temp folder\n"); return 1; }
    static const char wifi_d[] = "allow-hotplug wlp13s0\niface wlp13s0 inet dhcp\n\twpa-ssid Sameer\n\twpa-psk  not-a-real-password\n";
    static const char wifi_d_off[] = "# LordOS (net-manage wlp13s0): allow-hotplug wlp13s0\n# LordOS (net-manage wlp13s0): iface wlp13s0 inet dhcp\n"
        "# LordOS (net-manage wlp13s0): \twpa-ssid Sameer\n# LordOS (net-manage wlp13s0): \twpa-psk  not-a-real-password\n";
    static const char main_txt[] = "source /etc/network/interfaces.d/*\nauto lo\niface lo inet loopback\nauto lo wlp13s0\n";
    static const char main_off[] = "source /etc/network/interfaces.d/*\nauto lo\niface lo inet loopback\n"
        "# LordOS (net-manage wlp13s0): auto lo wlp13s0\n# LordOS (net-manage wlp13s0) wrote the next line\nauto lo\n";
    IT(!mg_write(root, "/etc/network/interfaces", main_txt, 0644));
    IT(!mg_write(root, "/etc/network/interfaces.d/wifi", wifi_d, 0600));
    IT(!mg_write(root, "/etc/network/interfaces.d/eth", "iface enp7s0 inet dhcp\n", 0644));
    char files[IFD_MAX_FILES][IFD_PATH_MAX];
    int nf = ifd_files(root, files, IFD_MAX_FILES);
    IT(nf == 3 && !strcmp(files[0], "/etc/network/interfaces") && !strcmp(files[1], "/etc/network/interfaces.d/eth") && !strcmp(files[2], "/etc/network/interfaces.d/wifi"));
    IT(ifd_names(root, w) && ifd_names(root, "enp7s0") && !ifd_names(root, "eth0"));
    /* a dry run: two files would change, nothing is written, no backup */
    IT(ifd_disable(root, w, 0) == 2);
    snprintf(p, sizeof p, "%s/etc/network/interfaces", root);
    snprintf(q, sizeof q, "%s/etc/network/interfaces.d/wifi", root);
    IT(it_same(p, main_txt) && it_same(q, wifi_d));
    snprintf(cmd, sizeof cmd, "%s/etc/lordos", root);
    IT(access(cmd, F_OK) != 0);
    /* for real */
    IT(ifd_disable(root, w, 1) == 2);
    IT(it_same(p, main_off) && it_same(q, wifi_d_off) && !ifd_names(root, w) && ifd_names(root, "enp7s0"));
    struct stat st;
    IT(!stat(q, &st) && (st.st_mode & 0777) == 0600 && !stat(p, &st) && (st.st_mode & 0777) == 0644);    /* modes kept */
    /* the copies: 0600 in a 0700 folder, word for word */
    snprintf(cmd, sizeof cmd, "%s" IFD_BACKUP_DIR, root);
    IT(!stat(cmd, &st) && S_ISDIR(st.st_mode) && (st.st_mode & 0777) == 0700);
    DIR *bd = opendir(cmd);
    struct dirent *e;
    int nb = 0, okb = 0;
    while (bd && (e = readdir(bd))) {
        if (e->d_name[0] == '.') continue;
        nb++;
        char bp[1024];
        snprintf(bp, sizeof bp, "%s/%s", cmd, e->d_name);
        IT(!stat(bp, &st) && (st.st_mode & 0777) == 0600);
        if (!strncmp(e->d_name, "etc_network_interfaces.d_wifi.wlp13s0.", 38) && it_same(bp, wifi_d)) okb++;
        if (!strncmp(e->d_name, "etc_network_interfaces.wlp13s0.", 31) && it_same(bp, main_txt)) okb++;
    }
    if (bd) closedir(bd);
    IT(nb == 2 && okb == 2);
    /* no temporary file left beside them */
    snprintf(cmd, sizeof cmd, "%s/etc/network/interfaces.d/.wifi.lordos-tmp", root);
    IT(access(cmd, F_OK) != 0);
    /* again: nothing to change */
    IT(ifd_disable(root, w, 1) == 0);
    /* and back */
    IT(ifd_restore(root, w) == 2 && it_same(p, main_txt) && it_same(q, wifi_d) && ifd_restore(root, w) == 0);
    /* a file that must change but is a link: refused, nothing written anywhere */
    snprintf(cmd, sizeof cmd, "%s/elsewhere", root);
    mkdir(cmd, 0755);
    snprintf(cmd, sizeof cmd, "%s/elsewhere/wifi", root);
    IT(!rename(q, cmd) && !symlink(cmd, q));
    IT(ifd_disable(root, w, 1) == IFD_E_FILE && it_same(p, main_txt) && it_same(cmd, wifi_d));
    IT(!unlink(q) && !rename(cmd, q));
    /* writable by others, or in a folder writable by others: refused */
    IT(!chmod(q, 0666) && ifd_disable(root, w, 1) == IFD_E_FILE && it_same(p, main_txt));
    IT(!chmod(q, 0600));
    snprintf(cmd, sizeof cmd, "%s/etc/network/interfaces.d", root);
    IT(!chmod(cmd, 0777) && ifd_disable(root, w, 1) == IFD_E_FILE && it_same(p, main_txt) && it_same(q, wifi_d));
    IT(!chmod(cmd, 0755));
    /* one file can't be edited safely: neither is touched */
    IT(!mg_write(root, "/etc/network/interfaces.d/wifi", "iface wlp13s0 inet dhcp\n  wpa-ssid \\\n  Sameer\n", 0600));
    IT(ifd_disable(root, w, 1) == IFD_E_COMPLEX && it_same(p, main_txt));
    IT(!mg_write(root, "/etc/network/interfaces.d/wifi", wifi_d, 0600));
    /* ifupdown's record of having brought it up, emptied as ifdown leaves it */
    IT(!mg_write(root, "/run/network/ifstate.wlp13s0", "wlp13s0\n", 0644));
    IT(ifd_state_up(root, w) && !ifd_state_up(root, "enp7s0"));
    IT(ifd_state_clear(root, w) == IFD_OK && !ifd_state_up(root, w));
    snprintf(cmd, sizeof cmd, "%s/run/network/ifstate.wlp13s0", root);
    IT(!stat(cmd, &st) && st.st_size == 0);
    IT(ifd_state_clear(root, "eth0") == IFD_OK);                 /* none: nothing to do */
    IT(!unlink(cmd) && !symlink(p, cmd) && ifd_state_clear(root, w) == IFD_E_FILE && it_same(p, main_txt));   /* a link: never */
    IT(ifd_disable(root, "a/b", 1) == IFD_E_NAME && ifd_state_clear(root, "../x") == IFD_E_NAME && !ifd_state_up(root, "../x"));
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", root);
    if (system(cmd)) bad++;
    printf("ifdtake: %s\n", bad ? "BAD" : "ok");
    return bad;
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: net-test crypto | errors | state | monitor <s> | act <action> <arg> | daemons\n"); return 2; }
    if (!strcmp(argv[1], "crypto")) return test_crypto() ? 1 : 0;
    if (!strcmp(argv[1], "errors")) return test_errors() ? 1 : 0;
    if (!strcmp(argv[1], "managers")) return test_managers() ? 1 : 0;
    if (!strcmp(argv[1], "nmtake")) return test_nmtake() ? 1 : 0;
    if (!strcmp(argv[1], "ifdtake")) return test_ifdtake() ? 1 : 0;
    if (!strcmp(argv[1], "prochold")) return test_prochold() ? 1 : 0;
    if (!strcmp(argv[1], "ifwatch")) return test_ifwatch() ? 1 : 0;
    if (!strcmp(argv[1], "wake")) return test_wake() ? 1 : 0;
    if (!strcmp(argv[1], "wifi-saved")) return test_wifi_saved() ? 1 : 0;
    if (!strcmp(argv[1], "wireless")) return test_wireless() ? 1 : 0;
    if (!strcmp(argv[1], "wifi-status")) return test_wifi_status() ? 1 : 0;
    if (!strcmp(argv[1], "wifi-hidden")) return test_wifi_hidden() ? 1 : 0;
    if (!strcmp(argv[1], "dhcp") && argc > 2) { dhcp_run(argv[2], 0); return 0; }
    if (!strcmp(argv[1], "arp") && argc > 4) {
        int fam;
        uint8_t src[16], dst[16];
        if (parse_ip(argv[3], &fam, src) || fam != AF_INET || parse_ip(argv[4], &fam, dst) || fam != AF_INET) return 2;
        uint32_t s4, d4;
        memcpy(&s4, src, 4);
        memcpy(&d4, dst, 4);
        int r = arp_probe(argv[2], s4, d4, 3, 300);
        printf("%s %s\n", argv[4], r ? "no answer" : "answers");
        return r ? 1 : 0;
    }
    if (!strcmp(argv[1], "health") && argc > 2) {
        int h = net_wake_health(argv[2]);
        printf("%s: %s\n", argv[2], wake_why(h));
        return h ? 1 : 0;
    }
    if (!strcmp(argv[1], "state")) {
        print_json("interfaces", net_interfaces_json());
        print_json("routes", net_routes_json());
        print_json("dns", net_dns_json());
        print_json("vpn", net_vpn_list_json());
        print_json("wifi", net_wifi_known_json());
        print_json("vpnTypes", net_vpn_types_json());
        return 0;
    }
    if (!strcmp(argv[1], "ovpn-inline") && argc > 2) {
        char err[256];
        char *t = net_ovpn_inline(argv[2], err, sizeof err);
        if (!t) { fprintf(stderr, "%s\n", err); return 1; }
        fputs(t, stdout);
        free(t);
        return 0;
    }
    if (!strcmp(argv[1], "monitor")) {
        if (net_open()) { perror("net_open"); return 1; }
        int secs = argc > 2 ? atoi(argv[2]) : 10;
        time_t end = time(NULL) + secs;
        while (time(NULL) < end) {
            struct pollfd pf = { net_fd(), POLLIN, 0 };
            if (poll(&pf, 1, 500) > 0) net_dispatch(on_change);
        }
        return 0;
    }
    if (!strcmp(argv[1], "daemons")) {
        DIR *d = opendir(TEST_DIR);
        struct dirent *e;
        while (d && (e = readdir(d))) {
            size_t l = strlen(e->d_name);
            if (l > 4 && !strcmp(e->d_name + l - 4, ".pid")) {
                char n[128];
                snprintf(n, sizeof n, "%.*s", (int)(l - 4), e->d_name);
                printf("%s %s\n", n, admin_daemon_running(n) ? "corriendo" : "terminado");
            }
        }
        if (d) closedir(d);
        return 0;
    }
    if (!strcmp(argv[1], "act") && argc >= 3) {
        const char *src = argc > 3 ? argv[3] : "";
        char *arg;
        if (src[0] == '@') {
            /* "@file" or "prefix\n@file": the file is appended at the end */
            arg = read_file(src + 1, ADMIN_ARG_MAX, NULL);
        } else {
            arg = malloc(strlen(src) + 1);
            size_t o = 0;
            for (const char *p = src; *p; p++) {
                if (p[0] == '\\' && p[1] == 'n') { arg[o++] = '\n'; p++; }
                else arg[o++] = *p;
            }
            arg[o] = 0;
            char *at = strstr(arg, "\n@");
            if (at) {
                char *f = read_file(at + 2, ADMIN_ARG_MAX, NULL);
                if (!f) { fprintf(stderr, "could not read %s\n", at + 2); return 1; }
                *at = 0;
                char *joined = malloc(strlen(arg) + strlen(f) + 2);
                sprintf(joined, "%s\n%s", arg, f);
                free(arg); free(f);
                arg = joined;
            }
        }
        if (!arg) return 1;
        AdminReq req = { .id = 1, .user = "root", .home = "/root" };
        for (size_t i = 0; i < sizeof actions / sizeof actions[0]; i++)
            if (!strcmp(actions[i].name, argv[2])) { actions[i].fn(&req, arg, strlen(arg)); free(arg); return 0; }
        fprintf(stderr, "unknown action\n");
        return 2;
    }
    fprintf(stderr, "comando desconocido\n");
    return 2;
}
