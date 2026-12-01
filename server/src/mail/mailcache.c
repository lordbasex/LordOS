/* mailcache.c — Mail's cache key in the session keyring (mailcache.h). Asked with vc_request_wait (wire kind VW_SREQ,
 * which no request from JS can be); owner "mail-cache" is sealed in lord-vault (vmodel.c vm_owner_sealed) and refused to
 * every isolated app by the broker (sec/brokerkr.c). */
#include "mailcache.h"
#include "../vault/vclient.h"
#include "../doc/wire.h"
#include "../sec/json.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>

#define KR_WAIT_MS 4000

static int hexval(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }

/* 0 ok (secret into out when asked, 64 hex), 1 not found, -2 locked, -3 no keyring, -1 else */
static int kr(const char *op, const char *secret, char out[65]) {
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"op\":"); jb_str(&b, op);
    jb_raw(&b, ",\"owner\":\"mail-cache\",\"service\":\"mail-cache\",\"account\":\"k1\"");
    if (secret) { jb_raw(&b, ",\"label\":\"Mail cache key\",\"secret\":"); jb_str(&b, secret); }
    jb_raw(&b, "}");
    char *rep = NULL;
    size_t rl = 0;
    int r = !b.oom && b.p ? vc_request_wait(b.p, b.n, &rep, &rl, KR_WAIT_MS) : -1;
    if (b.p) explicit_bzero(b.p, b.n);
    jb_free(&b);
    if (r || !rep) return -1;
    JDoc d;
    r = -1;
    if (!json_parse(rep, rl, &d, NULL, 0)) {
        const char *e = json_str(d.root, "error");
        if (json_bool(d.root, "ok", 0)) {
            r = 0;
            if (out) {
                const char *s = json_str(json_get(d.root, "item"), "secret");
                if (s && strlen(s) == 64) memcpy(out, s, 65);
                else r = 1;
            }
        } else if (e) r = !strcmp(e, "locked") ? -2 : !strcmp(e, "no-keyring") ? -3 : !strcmp(e, "not-found") ? 1 : -1;
        json_free(&d);
    }
    explicit_bzero(rep, rl);
    free(rep);
    return r;
}

int mail_cache_key(uint8_t key[32]) {
    char hex[65] = "";
    int r = kr("kr-get", NULL, hex);
    if (r == 1) {
        uint8_t k[32];
        if (getrandom(k, sizeof k, 0) != (ssize_t)sizeof k) return MC_ERROR;
        static const char X[] = "0123456789abcdef";
        for (int i = 0; i < 32; i++) { hex[2 * i] = X[k[i] >> 4]; hex[2 * i + 1] = X[k[i] & 15]; }
        hex[64] = 0;
        explicit_bzero(k, sizeof k);
        r = kr("kr-set", hex, NULL);
        /* read it back: two starts at once keep the same key */
        if (!r) r = kr("kr-get", NULL, hex);
    }
    if (r) { explicit_bzero(hex, sizeof hex); return r == -2 ? MC_LOCKED : r == -3 ? MC_NOKEYRING : MC_ERROR; }
    for (int i = 0; i < 32; i++) {
        int a = hexval(hex[2 * i]), b = hexval(hex[2 * i + 1]);
        if (a < 0 || b < 0) { explicit_bzero(hex, sizeof hex); explicit_bzero(key, 32); return MC_ERROR; }
        key[i] = (uint8_t)(a * 16 + b);
    }
    explicit_bzero(hex, sizeof hex);
    return MC_KEY;
}
