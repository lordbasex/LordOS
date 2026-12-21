/* js_net.c — lord.net: network state for the Network and VPN app (see docs/NETWORK.md).
 *
 * Everything is read-only and without root (rtnetlink and public files in /etc/lordos/net). Anything
 * that changes something goes through the privileged helper: the SDK's admin.run('net-…'). Kernel
 * changes (links, addresses, routes) arrive at __lordNet(what), with what = link | addr | route. */
#include "js_net.h"
#include "../net/net.h"
#include "../net/netcache.h"
#include "js_err.h"
#include "js_secsrc.h"
#include "../admin.h"
#include "../hands/hands.h"
#include "../secret/secuse.h"
#include "../secret/secvault.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static JSValue json_or_null(JSContext *c, char *j, const char *what) {
    if (!j) return JS_NULL;
    JSValue v = JS_ParseJSON(c, j, strlen(j), what);
    free(j);
    return v;
}

/* Interfaces and routes come from rtnetlink, nl80211 and /proc/net/wireless, which a hung Wi-Fi driver can block for
 * good (issue #369): they are read on a worker and the interface's thread waits for them at most NETCACHE_WAIT_MS,
 * then answers with the last list it has. */
static NetCache ifs_cache = NETCACHE_INIT(net_interfaces_json, "[]");
static NetCache routes_cache = NETCACHE_INIT(net_routes_json, "[]");

static JSValue f_interfaces(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    return json_or_null(c, netcache_get(&ifs_cache, NETCACHE_WAIT_MS), "<net.interfaces>");
}

static JSValue f_routes(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    return json_or_null(c, netcache_get(&routes_cache, NETCACHE_WAIT_MS), "<net.routes>");
}

static JSValue f_dns(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    return json_or_null(c, net_dns_json(), "<net.dns>");
}

static JSValue f_vpn_list(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    return json_or_null(c, net_vpn_list_json(), "<net.vpnList>");
}

static JSValue f_wifi_known(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    return json_or_null(c, net_wifi_known_json(), "<net.wifiKnown>");
}

/* lord.net.config(interface): the configuration saved by LordOS, or null. */
static JSValue f_config(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (argc < 1) return JS_NULL;
    const char *n = JS_ToCString(c, argv[0]);
    if (!n) return JS_EXCEPTION;
    char *j = net_if_config_json(n);
    JS_FreeCString(c, n);
    return json_or_null(c, j, "<net.config>");
}

/* lord.net.prepareOvpn(path): the .ovpn (inside $HOME) with its files embedded, ready
 * for admin.run('net-vpn-import', 'openvpn\n<name>\n' + text). Throws an error if something is missing. */
static JSValue f_prepare_ovpn(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    if (argc < 1) return js_throw_code(c, "admin.invalidArgument", NULL);
    const char *p = JS_ToCString(c, argv[0]);
    if (!p) return JS_EXCEPTION;
    char real[PATH_MAX], home[PATH_MAX];
    const char *h = getenv("HOME");
    int ok = h && realpath(h, home) && realpath(p, real);
    size_t hl = ok ? strlen(home) : 0;
    ok = ok && !strncmp(real, home, hl) && real[hl] == '/';
    JS_FreeCString(c, p);
    if (!ok) return js_throw_code(c, "fs.outsideHome", NULL);
    char err[256] = "";
    char *txt = net_ovpn_inline(real, err, sizeof err);
    if (!txt) return js_throw_line(c, err);
    JSValue v = JS_NewString(c, txt);
    free(txt);
    return v;
}

/* lord.net.vpnTypes(): [{type, available, optional, package, insecure}] — the optional ones are
 * enabled with admin.run('net-vpn-enable', 'openconnect'|'fortinet'). */
static JSValue f_vpn_types(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    return json_or_null(c, net_vpn_types_json(), "<net.vpnTypes>");
}

/* ---- the network's passwords from secret fields (stage 3, docs/TEXT-INPUT-SECRET.md "Who uses one") ----
 * Each is the request Settings → Network sent with lord.admin.request, built here: the same closed action of lord-netd,
 * the same argument, validated as root as ever. The password comes from a source (js_secsrc.h: a secret field's
 * handle, or its text as before). The person's doing only. → the request's id (its answer arrives at __lordAdmin), 0 not sent.
 *
 *   lord.net.wifiConnect(dev, ssid, source, words)   net-wifi-connect: "dev \n ssid \n password [\n words]"; words: the
 *                        fourth line as wifimodel.js connectArg builds it ("hidden security=wpa2"), or "". A password
 *                        typed into a field is kept in the keyring first (owner settings, service wifi:<ssid>), as
 *                        Settings did. No source: a saved network joins with the key lord-netd keeps
 *   lord.net.vpnSave(action, type, name, lines, { password, psk, 'key-password' })   net-vpn-import | net-vpn-edit:
 *                        "type \n name \n lines", where a secret's line in `lines` is exactly "<key>=" and gets its
 *                        field's text (secuse_vpn_config). action: 'import' | 'edit'
 *   lord.net.vpnCredentials(name, user, source)   net-vpn-credentials: "name \n user \n password"; a field's password
 *                        is kept in the keyring first (service vpn:<name>, account user) */
static int net_refused(void) { return hands_delivering() || hands_agent_owns_input(); }
static const char *str_arg(JSContext *c, int argc, JSValueConst *argv, int i) { return argc > i && JS_IsString(argv[i]) ? JS_ToCString(c, argv[i]) : NULL; }
static int one_line(const char *s) { return s && !strchr(s, '\n') && !strchr(s, '\r'); }

static JSValue f_wifi_connect(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    char pw[SECSRC_MAX];
    int from_field = argc > 2 && js_secsrc_is(c, argv[2]);
    int n = argc > 2 ? js_secsrc(c, argv[2], NULL, NULL, NULL, pw, sizeof pw) : 0;       /* (a field named is spent whatever follows) */
    if (net_refused()) { explicit_bzero(pw, sizeof pw); return js_throw_code(c, "hands.refused", NULL); }
    if (n < 0) return js_secsrc_throw(c, n);
    const char *dev = str_arg(c, argc, argv, 0), *ssid = str_arg(c, argc, argv, 1), *words = str_arg(c, argc, argv, 3);
    int id = 0;
    if (dev && ssid && one_line(dev) && one_line(ssid) && ssid[0] && strlen(ssid) < 200 && (!words || one_line(words)) && admin_fd() >= 0) {
        if (from_field && n > 0) {                       /* kept in the keyring, as keyring.set('settings', { service: 'wifi:<ssid>' }) did */
            char service[256], label[256];
            snprintf(service, sizeof service, "wifi:%s", ssid);
            snprintf(label, sizeof label, "Wi-Fi %s", ssid);
            secvault_keyring_set("settings", service, "", label, pw, (size_t)n);
        }
        const char *part[4] = { dev, ssid, pw, words };
        size_t len[4] = { strlen(dev), strlen(ssid), (size_t)n, words ? strlen(words) : 0 };
        char arg[SECUSE_MAX * 2];
        int an = secuse_lines(arg, sizeof arg, part, len, words && words[0] ? 4 : 3);
        id = an > 0 ? admin_send("net-wifi-connect", arg, (size_t)an) : 0;
        explicit_bzero(arg, sizeof arg);
    }
    explicit_bzero(pw, sizeof pw);
    if (dev) JS_FreeCString(c, dev);
    if (ssid) JS_FreeCString(c, ssid);
    if (words) JS_FreeCString(c, words);
    return JS_NewInt32(c, id > 0 ? id : 0);
}

static JSValue f_vpn_save(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    static const char *const keys[3] = { "password", "psk", "key-password" };
    char pw[3][SECSRC_MAX];
    const char *key[3], *val[3];
    size_t vn[3];
    int n = 0, bad = 0;
    for (int i = 0; i < 3 && argc > 4 && JS_IsObject(argv[4]); i++) {
        JSValue v = JS_GetPropertyStr(c, argv[4], keys[i]);
        if (!JS_IsUndefined(v) && !JS_IsNull(v)) {
            /* a field's handle only: a secret that is text goes in the lines, as before, through lord.admin.request */
            int r = js_secsrc_is(c, v) && JS_IsNumber(v) ? js_secsrc(c, v, NULL, NULL, NULL, pw[n], sizeof pw[0]) : SECSRC_BAD;
            if (r < 0) bad = r; else { key[n] = keys[i]; val[n] = pw[n]; vn[n] = (size_t)r; n++; }
        }
        JS_FreeValue(c, v);
    }
    JSValue ret;
    const char *action = str_arg(c, argc, argv, 0), *type = str_arg(c, argc, argv, 1), *name = str_arg(c, argc, argv, 2), *lines = str_arg(c, argc, argv, 3);
    if (net_refused()) ret = js_throw_code(c, "hands.refused", NULL);
    else if (bad) ret = js_secsrc_throw(c, bad);
    else {
        int id = 0;
        const char *act = action && !strcmp(action, "import") ? "net-vpn-import" : action && !strcmp(action, "edit") ? "net-vpn-edit" : NULL;
        if (act && type && name && lines && one_line(type) && one_line(name) && type[0] && name[0] && admin_fd() >= 0) {
            size_t cap = strlen(type) + strlen(name) + strlen(lines) + 3 * SECSRC_MAX + 64;
            char head[512], *arg = cap <= ADMIN_ARG_MAX && strlen(type) + strlen(name) + 2 < sizeof head ? malloc(cap) : NULL;
            if (arg) {
                snprintf(head, sizeof head, "%s\n%s", type, name);
                int an = secuse_vpn_config(arg, cap, head, lines, key, val, vn, n);
                id = an > 0 ? admin_send(act, arg, (size_t)an) : 0;
                explicit_bzero(arg, cap);
                free(arg);
            }
        }
        ret = JS_NewInt32(c, id > 0 ? id : 0);
    }
    explicit_bzero(pw, sizeof pw);
    const char *fr[] = { action, type, name, lines };
    for (int i = 0; i < 4; i++) if (fr[i]) JS_FreeCString(c, fr[i]);
    return ret;
}

static JSValue f_vpn_credentials(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    char pw[SECSRC_MAX];
    int from_field = argc > 2 && js_secsrc_is(c, argv[2]);
    int n = argc > 2 ? js_secsrc(c, argv[2], NULL, NULL, NULL, pw, sizeof pw) : SECSRC_BAD;
    if (net_refused()) { explicit_bzero(pw, sizeof pw); return js_throw_code(c, "hands.refused", NULL); }
    if (n < 0) return js_secsrc_throw(c, n);
    const char *name = str_arg(c, argc, argv, 0), *user = str_arg(c, argc, argv, 1);
    int id = 0;
    if (name && user && one_line(name) && one_line(user) && name[0] && strlen(name) < 200 && strlen(user) < 256 && admin_fd() >= 0) {
        if (from_field && n > 0) {                       /* as keyring.set('settings', { service: 'vpn:<name>', account: user }) did */
            char service[256], label[256];
            snprintf(service, sizeof service, "vpn:%s", name);
            snprintf(label, sizeof label, "VPN %s", name);
            secvault_keyring_set("settings", service, user, label, pw, (size_t)n);
        }
        const char *part[3] = { name, user, pw };
        size_t len[3] = { strlen(name), strlen(user), (size_t)n };
        char arg[SECUSE_MAX * 2];
        int an = secuse_lines(arg, sizeof arg, part, len, 3);
        id = an > 0 ? admin_send("net-vpn-credentials", arg, (size_t)an) : 0;
        explicit_bzero(arg, sizeof arg);
    }
    explicit_bzero(pw, sizeof pw);
    if (name) JS_FreeCString(c, name);
    if (user) JS_FreeCString(c, user);
    return JS_NewInt32(c, id > 0 ? id : 0);
}

static const JSCFunctionListEntry net_funcs[] = {
    JS_CFUNC_DEF("vpnTypes", 0, f_vpn_types),
    JS_CFUNC_DEF("interfaces", 0, f_interfaces),
    JS_CFUNC_DEF("routes", 0, f_routes),
    JS_CFUNC_DEF("dns", 0, f_dns),
    JS_CFUNC_DEF("vpnList", 0, f_vpn_list),
    JS_CFUNC_DEF("wifiKnown", 0, f_wifi_known),
    JS_CFUNC_DEF("config", 1, f_config),
    JS_CFUNC_DEF("prepareOvpn", 1, f_prepare_ovpn),
    JS_CFUNC_DEF("wifiConnect", 4, f_wifi_connect),
    JS_CFUNC_DEF("vpnSave", 5, f_vpn_save),
    JS_CFUNC_DEF("vpnCredentials", 3, f_vpn_credentials),
};

void js_net_register(JSContext *c, JSValue lord) {
    JSValue o = JS_NewObject(c);
    JS_SetPropertyFunctionList(c, o, net_funcs, sizeof net_funcs / sizeof net_funcs[0]);
    JS_SetPropertyStr(c, lord, "net", o);
}
