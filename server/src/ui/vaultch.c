/* vaultch.c — see vaultch.h. */
#include "vaultch.h"
#include "../vault/vwire.h"

#include <string.h>
#include <unistd.h>

typedef struct { unsigned no; int fd; VwRx rx; } Ch;
static Ch ch[VC_OPEN_MAX] = { [0 ... VC_OPEN_MAX - 1] = { .fd = -1 } };      /* [0]: the first vault's, which the process is started with */

static Ch *of(unsigned no) { for (int i = 0; i < VC_OPEN_MAX; i++) if (ch[i].fd >= 0 && ch[i].no == no) return &ch[i]; return NULL; }
static void end(Ch *k) { close(k->fd); vw_rx_free(&k->rx, &vw_malloc); memset(k, 0, sizeof *k); k->fd = -1; }
int vaultch_free(void) { for (int i = 1; i < VC_OPEN_MAX; i++) if (ch[i].fd < 0) return 1; return 0; }
int vaultch_add(unsigned no, int fd) {
    if (fd < 0 || of(no)) return -1;
    for (int i = no ? 1 : 0; i < (no ? VC_OPEN_MAX : 1); i++) if (ch[i].fd < 0) { ch[i].no = no; ch[i].fd = fd; return 0; }
    return -1;
}
int vaultch_fd(unsigned no) { Ch *k = of(no); return k ? k->fd : -1; }
void vaultch_close(unsigned no) { Ch *k = of(no); if (k) end(k); }
void vaultch_each(void (*fn)(int fd)) { for (int i = 0; i < VC_OPEN_MAX; i++) if (ch[i].fd >= 0) fn(ch[i].fd); }

void vaultch_msg(JSContext *c, JSValueConst list, uint32_t id, const char *kind, unsigned no, const char *json, size_t n) {
    JSValue d = json && n && !json[n] ? JS_ParseJSON(c, json, n, "<vault>") : JS_NewObject(c), o = JS_NewObject(c), l;
    if (!JS_IsObject(d) || JS_IsArray(c, d)) {
        if (JS_IsException(d)) JS_FreeValue(c, JS_GetException(c));
        JS_FreeValue(c, d);
        d = JS_NewObject(c);
        JS_SetPropertyStr(c, d, "error", JS_NewString(c, "bad-reply"));
    }
    JS_SetPropertyStr(c, o, "id", JS_NewUint32(c, id));
    JS_SetPropertyStr(c, o, "kind", JS_NewString(c, kind));
    JS_SetPropertyStr(c, o, "vault", JS_NewUint32(c, no));
    JS_SetPropertyStr(c, o, "data", d);
    uint32_t at = 0;
    l = JS_GetPropertyStr(c, list, "length");
    JS_ToUint32(c, &at, l);
    JS_FreeValue(c, l);
    JS_SetPropertyUint32(c, list, at, o);
}

JSValue vaultch_poll(JSContext *c, int *replies) {
    static const char crash[] = "{\"ev\":\"crash\"}";
    JSValue list = JS_NewArray(c);
    int any = 0;
    for (int i = 0; i < VC_OPEN_MAX; i++) while (ch[i].fd >= 0) {
        VMsg m;
        int r = vw_feed(ch[i].fd, &ch[i].rx, &m, &vw_malloc);
        if (r == 0) break;
        any = 1;
        if (r < 0) {                                         /* its lord-vault went away */
            vaultch_msg(c, list, 0, "evt", ch[i].no, crash, sizeof crash - 1);
            end(&ch[i]);
            break;
        }
        for (int f = 0; f < m.nfds; f++) close(m.fds[f]);
        if (m.kind == VW_REP) ++*replies;
        if (m.kind == VW_REP || m.kind == VW_EVT) vaultch_msg(c, list, m.id, m.kind == VW_EVT ? "evt" : "rep", ch[i].no, m.json, m.len);
        vw_msg_free(&m, &vw_malloc);                         /* wipes the text */
    }
    if (any) return list;
    JS_FreeValue(c, list);
    return JS_NULL;
}
