/* js_fileshare.c — lord.fileshare: folder sharing's page (docs/FOLDER-SHARING.md). The desktop's own context only: no
 * broker verb gives it to an isolated app, and every function is the person's only (hands_native_guard, "fileshare.").
 *
 *   status()  { installed, on, listening, clients: ['192.168.1.34', …], net }   read without root, cheap enough to ask
 *             every 2 s. The shares and the passwords' owners are root's: the fileshare-status action. net, while it is on
 *             and lord-sharenet has looked: { here, networks: [{ wifi, name, id,
 *             state: 'known'|'new'|'open'|'router' }] }; id: '', or what tells it from another (for fileshare-set)
 *   setPassword(user, handle, repeatHandle)   the request's id (0: not sent, the two differ or a field is empty): the
 *             closed fileshare-password action, put together here from two secret fields (docs/TEXT-INPUT-SECRET.md);
 *             both are wiped and closed whatever happens */
#include "js_fileshare.h"
#include "js_err.h"
#include "../admin.h"
#include "../hands/hands.h"
#include "../net/net.h"
#include "../secret/secfield.h"
#include "../secret/secuse.h"
#include "../share/shnet.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define SMB_PORT    445
#define MAX_CLIENTS 32

typedef struct { int listening, n; char ip[MAX_CLIENTS][INET6_ADDRSTRLEN]; } Conns;

/* the kernel's hexadecimal address, 4 bytes at a time in this machine's order; an IPv4 one inside IPv6 as IPv4 */
static int address(const char *hex, char *out, size_t cap) {
    size_t n = strlen(hex);
    unsigned w[4] = { 0 };
    if (n != 8 && n != 32) return -1;
    for (size_t i = 0; i < n / 8; i++) if (sscanf(hex + i * 8, "%8x", &w[i]) != 1) return -1;
    if (n == 32 && !w[0] && !w[1] && w[2] == htonl(0xffff)) return inet_ntop(AF_INET, &w[3], out, (socklen_t)cap) ? 0 : -1;
    return inet_ntop(n == 8 ? AF_INET : AF_INET6, w, out, (socklen_t)cap) ? 0 : -1;
}

static void connections(Conns *c) {
    static const char *const files[] = { "/proc/net/tcp", "/proc/net/tcp6", NULL };
    memset(c, 0, sizeof *c);
    for (int i = 0; files[i]; i++) {
        FILE *f = fopen(files[i], "re");
        char line[512], from[40], ip[INET6_ADDRSTRLEN];
        while (f && fgets(line, sizeof line, f)) {
            unsigned port = 0, state = 0;
            if (sscanf(line, " %*d: %*[0-9A-Fa-f]:%x %39[0-9A-Fa-f]:%*x %x", &port, from, &state) != 3 || port != SMB_PORT) continue;
            if (state == 0x0a) { c->listening = 1; continue; }
            if (state != 0x01 || address(from, ip, sizeof ip)) continue;
            int seen = 0;
            for (int k = 0; k < c->n; k++) if (!strcmp(c->ip[k], ip)) seen = 1;
            if (!seen && c->n < MAX_CLIENTS) memcpy(c->ip[c->n++], ip, sizeof ip);
        }
        if (f) fclose(f);
    }
}

/* what lord-sharenet wrote (share/sharenet.c write_state): "here 0|1", then "wifi|wired <state> <name in hexadecimal or -> <id or ->".
 * It runs as an account of its own with no privilege, so its text is taken as any stranger's: exactly this, or nothing */
#define NET_STATE "/run/lordos-fileshare-net/state"
static JSValue net_state(JSContext *c) {
    char b[4097], ssid[33];
    int fd = open(NET_STATE, O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
    ssize_t n = fd >= 0 ? read(fd, b, sizeof b - 1) : -1;
    if (fd >= 0) close(fd);
    if (n < 7 || memchr(b, 0, (size_t)n)) return JS_NULL;
    b[n] = 0;
    if (strncmp(b, "here 0\n", 7) && strncmp(b, "here 1\n", 7)) return JS_NULL;
    JSValue o = JS_NewObject(c), a = JS_NewArray(c);
    JS_SetPropertyStr(c, o, "here", JS_NewBool(c, b[5] == '1'));
    uint32_t k = 0;
    char *save = NULL;
    for (char *l = strtok_r(b + 7, "\n", &save); l && k < 16; l = strtok_r(NULL, "\n", &save)) {
        static const char *const states[] = { "known", "new", "open", "router", NULL };
        char kind[8] = "", state[8] = "", name[66] = "", id[34] = "";
        int end = 0, known = -1;
        if (sscanf(l, "%7s %7s %65s %33s%n", kind, state, name, id, &end) != 4 || l[end] || (strcmp(kind, "wifi") && strcmp(kind, "wired"))) continue;
        for (int i = 0; states[i]; i++) if (!strcmp(states[i], state)) known = i;
        if (known < 0 || (strcmp(id, "-") && !shn_id_ok(id))) continue;
        unsigned char raw[32];
        size_t len = 0, hex = strlen(name);
        ssid[0] = 0;
        if (strcmp(name, "-") && hex <= 64 && hex % 2 == 0) {
            unsigned v;
            for (; len < hex / 2 && sscanf(name + len * 2, "%2x", &v) == 1; len++) raw[len] = (unsigned char)v;
            if (len == hex / 2) net_ssid_text(raw, len, ssid, sizeof ssid);
        }
        JSValue e = JS_NewObject(c);
        JS_SetPropertyStr(c, e, "wifi", JS_NewBool(c, kind[2] == 'f'));
        JS_SetPropertyStr(c, e, "name", JS_NewString(c, ssid));
        JS_SetPropertyStr(c, e, "state", JS_NewString(c, states[known]));
        JS_SetPropertyStr(c, e, "id", JS_NewString(c, id[0] == '-' ? "" : id));
        JS_SetPropertyUint32(c, a, k++, e);
    }
    JS_SetPropertyStr(c, o, "networks", a);
    return o;
}

static JSValue f_status(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t; (void)argc; (void)argv;
    struct stat st;
    static Conns k;
    int on = !lstat("/etc/systemd/system/multi-user.target.wants/lordos-fileshare-net.service", &st);
    if (on) connections(&k); else memset(&k, 0, sizeof k);
    JSValue o = JS_NewObject(c), a = JS_NewArray(c);
    for (int i = 0; i < k.n; i++) JS_SetPropertyUint32(c, a, (uint32_t)i, JS_NewString(c, k.ip[i]));
    JS_SetPropertyStr(c, o, "installed", JS_NewBool(c, !access("/usr/sbin/smbd", X_OK)));
    JS_SetPropertyStr(c, o, "on", JS_NewBool(c, on));
    JS_SetPropertyStr(c, o, "listening", JS_NewBool(c, k.listening));
    JS_SetPropertyStr(c, o, "clients", a);
    JS_SetPropertyStr(c, o, "net", on ? net_state(c) : JS_NULL);
    return o;
}

typedef struct { const char *user; int id; } Send;
static void send_it(const char *const *text, const size_t *bytes, void *ctx) {
    Send *u = ctx;
    if (!bytes[0]) return;
    const char *part[3] = { "set", u->user, text[0] };
    size_t len[3] = { 3, strlen(u->user), bytes[0] };
    char arg[SECUSE_MAX * 2];
    int n = secuse_lines(arg, sizeof arg, part, len, 3);
    u->id = n > 0 ? admin_send("fileshare-password", arg, (size_t)n) : 0;
    explicit_bzero(arg, sizeof arg);
}

static JSValue f_set_password(JSContext *c, JSValueConst t, int argc, JSValueConst *argv) {
    (void)t;
    int32_t h = 0, rep = 0;
    if (argc > 1) JS_ToInt32(c, &h, argv[1]);
    if (argc > 2) JS_ToInt32(c, &rep, argv[2]);
    int refused = hands_delivering() || hands_agent_owns_input();
    const char *user = !refused && argc > 0 && JS_IsString(argv[0]) ? JS_ToCString(c, argv[0]) : NULL;
    Send u = { user, 0 };
    if (user && admin_fd() >= 0 && h > 0 && rep > 0 && secfield_same(h, rep)) { int hs[1] = { h }; secfield_take_all(hs, 1, send_it, &u); }
    if (h > 0) secfield_close(h);
    if (rep > 0) secfield_close(rep);
    if (user) JS_FreeCString(c, user);
    if (refused) return js_throw_code(c, "hands.refused", NULL);
    return JS_NewInt32(c, u.id > 0 ? u.id : 0);
}

static const JSCFunctionListEntry funcs[] = {
    JS_CFUNC_DEF("status", 0, f_status),
    JS_CFUNC_DEF("setPassword", 3, f_set_password),
};

void js_fileshare_register(JSContext *c, JSValue lord) {
    JSValue o = JS_NewObject(c);
    JS_SetPropertyFunctionList(c, o, funcs, sizeof funcs / sizeof funcs[0]);
    JS_SetPropertyStr(c, lord, "fileshare", o);
}
