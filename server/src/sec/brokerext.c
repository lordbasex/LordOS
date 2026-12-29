/* brokerext.c — LordOS's extension in each browser, asked by the isolated Passwords app (docs/PASSWORDS-BROWSER.md "Installing from
 * Passwords"; approved by the maintainer 2026-12-29: A8, A9).
 *
 *   BOP_BROWSER_EXT  "rows"             → [{"id","name","state":"off"|"on"|"other","all","keeps","path"}…]: the browsers that are here.
 *                                         all: for every account; keeps: removed in the browser itself, it can't be put back
 *                    "on\0id" "off\0id" → "", or an error: "other", "denied" (not an administrator), "io"
 *
 * Only the system app `passwords`, and on or off only on the person's own input. Chromium's is a link in the person's own folder,
 * made here; the other two are the root helper's (browser-ext, webpw/wpext_admin.c). One at a time. */
#include "brokerext.h"
#include "broker.h"
#include "broker_int.h"
#include "json.h"
#include "../admin.h"
#include "../webpw/wpext.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define WAIT_S 20

static struct { int id, conn, fd; uint32_t reqid; time_t until; } W;        /* id 0: none */

static time_t now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec; }
static void say(int fd, uint32_t reqid, const char *err) { brokersrv_reply(fd, reqid, err ? BST_ERROR : BST_OK, err ? err : "", err ? (uint32_t)strlen(err) : 0, -1); }
static const char *home(void) { const char *h = getenv("HOME"); return h && h[0] == '/' ? h : "/nonexistent"; }

static void rows(int fd, uint32_t reqid) {
    static const char *const st[] = { [WPX_OFF] = "off", [WPX_ON] = "on", [WPX_OTHER] = "other" };
    char j[16384], p[2048], q[4200];
    size_t n = 1;
    j[0] = '[';
    for (int i = 0; i < WPX_N; i++) {
        const char *base = wpext_system(i) ? "/" : home();
        if (!wpext_offered(i) || wpext_path(i, base, p, sizeof p)) continue;
        json_quote(q, sizeof q, p);
        n += (size_t)snprintf(j + n, sizeof j - n, "%s{\"id\":\"%s\",\"name\":\"%s\",\"state\":\"%s\",\"all\":%s,\"keeps\":%s,\"path\":%s}", n > 1 ? "," : "", wpext_id(i), wpext_name(i),
                              st[wpext_state(i, base)], wpext_system(i) ? "true" : "false", i == WPX_FIREFOX ? "false" : "true", q);
    }
    j[n++] = ']';
    brokersrv_reply(fd, reqid, BST_OK, j, (uint32_t)n, -1);
}

void brokerext_handle(int conn, int fd, uint32_t reqid, const char *payload, uint32_t len) {
    const char *a = brokersrv_conn_app(conn), *z = memchr(payload, 0, len);
    if (!a || strcmp(a, "passwords") || !brokersrv_conn_system(conn)) { brokersrv_reply(fd, reqid, BST_DENIED, NULL, 0, -1); return; }
    if (len == 4 && !memcmp(payload, "rows", 4)) { rows(fd, reqid); return; }
    int on = z && !strcmp(payload, "on"), i = z ? wpext_find(z + 1, len - (size_t)(z + 1 - payload)) : -1;
    if (i < 0 || (!on && strcmp(payload, "off"))) { say(fd, reqid, "bad-request"); return; }
    if (brokersrv_hands_owns()) { brokersrv_reply(fd, reqid, BST_DENIED, NULL, 0, -1); return; }
    if (on && !wpext_offered(i)) { say(fd, reqid, "io"); return; }
    if (!wpext_system(i)) {
        int r = wpext_set(i, home(), on);
        say(fd, reqid, r == -2 ? "other" : r ? "io" : NULL);
        return;
    }
    char arg[64];
    int n = snprintf(arg, sizeof arg, "%s %s", wpext_id(i), on ? "on" : "off"), id = W.id ? -1 : admin_send("browser-ext", arg, (size_t)n);
    if (id <= 0) { say(fd, reqid, "io"); return; }
    W.id = id; W.conn = conn; W.fd = fd; W.reqid = reqid; W.until = now_s() + WAIT_S;
}

static void done(const char *err) {
    if (W.fd >= 0) say(W.fd, W.reqid, err);
    W.id = 0;
}

int brokerext_admin_reply(int id, const char *kind, const char *text) {
    if (!W.id || id != W.id) return 0;
    if (!strcmp(kind, "OK")) done(NULL);
    else if (!strcmp(kind, "ERR")) done(!strncmp(text, "admin.notAdmin", 14) ? "denied" : !strcmp(text, "other") ? "other" : "io");
    return 1;
}

void brokerext_conn_closed(int conn) { if (W.id && W.conn == conn) W.fd = -1; }     /* its answer is nobody's, and still ours */
void brokerext_tick(void) { if (W.id && now_s() > W.until) done("io"); }
