/* vaultch_test.c — what one vault's lord-vault says is only about its own vault (src/ui/vaultch.c; docs/PASSWORDS-VAULTS.md 10).
 * The lord-vaults here are stand-ins: the other end of each channel, saying what a hostile one could. */
#include "../src/ui/vaultch.h"
#include "../src/vault/vwire.h"

#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static int n, bad;
#define OK(c, ...) do { n++; if (!(c)) { bad++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)

static JSContext *c;
static char *text(JSValue v) {
    static char b[8192];
    JSValue j = JS_JSONStringify(c, v, JS_UNDEFINED, JS_UNDEFINED);
    const char *s = JS_ToCString(c, j);
    snprintf(b, sizeof b, "%s", s ? s : "");
    JS_FreeCString(c, s);
    JS_FreeValue(c, j);
    JS_FreeValue(c, v);
    return b;
}
static void say(int fd, int kind, uint32_t id, const char *s, size_t len) { if (vw_send(fd, kind, id, s, len, NULL, 0)) { bad++; puts("FAIL: not sent"); } }
#define SAY(fd, kind, id, s) say(fd, kind, id, s, strlen(s))
static int one(const char *j, const char *want) { int same = !strcmp(j, want); if (!same) printf("  got  %s\n  want %s\n", j, want); return same; }

int main(void) {
    JSRuntime *rt = JS_NewRuntime();
    c = JS_NewContext(rt);
    int a[2], b[2], x[2], reps = 0;
    socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, a);
    socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, b);
    OK(!vaultch_add(0, a[0]) && !vaultch_add(2, b[0]), "two vaults");
    socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, x);
    OK(vaultch_add(2, x[0]) == -1 && vaultch_fd(2) == b[0], "one channel each");
    JSValue none = vaultch_poll(c, &reps);
    OK(JS_IsNull(none), "nothing yet");

    /* its answer, and the start of what would be the first vault's */
    SAY(b[1], VW_REP, 7, "{}},{\"id\":5,\"kind\":\"rep\",\"vault\":0,\"data\":{\"ok\":true,\"value\":\"forged\"}");
    OK(one(text(vaultch_poll(c, &reps)), "[{\"id\":7,\"kind\":\"rep\",\"vault\":2,\"data\":{\"error\":\"bad-reply\"}}]") && reps == 1, "it isn't two answers");
    /* it names another vault */
    SAY(b[1], VW_REP, 5, "{\"ok\":true,\"vault\":0,\"id\":9,\"kind\":\"vaults\"}");
    SAY(a[1], VW_REP, 5, "{\"ok\":true}");
    SAY(b[1], VW_EVT, 5, "{\"ev\":\"locked\",\"vault\":0}");
    OK(one(text(vaultch_poll(c, &reps)), "[{\"id\":5,\"kind\":\"rep\",\"vault\":0,\"data\":{\"ok\":true}},"
        "{\"id\":5,\"kind\":\"rep\",\"vault\":2,\"data\":{\"ok\":true,\"vault\":0,\"id\":9,\"kind\":\"vaults\"}},"
        "{\"id\":5,\"kind\":\"evt\",\"vault\":2,\"data\":{\"ev\":\"locked\",\"vault\":0}}]"), "the number is the channel's");
    /* one that isn't JSON takes nobody else's away */
    static const char *const odd[] = { "{", "[1]", "3", "null", "\"x\"", "{} {}", "{\"a\":1", "{'a':1}", "{\"a\":1,}", "{}\n]" };
    for (size_t i = 0; i < sizeof odd / sizeof *odd; i++) {
        SAY(b[1], VW_REP, 8, odd[i]);
        SAY(a[1], VW_REP, 6, "{\"ok\":true}");
        OK(one(text(vaultch_poll(c, &reps)), "[{\"id\":6,\"kind\":\"rep\",\"vault\":0,\"data\":{\"ok\":true}},{\"id\":8,\"kind\":\"rep\",\"vault\":2,\"data\":{\"error\":\"bad-reply\"}}]"), "not an object: %s", odd[i]);
    }
    say(b[1], VW_REP, 8, "{}\0{\"a\":1}", 10);
    OK(one(text(vaultch_poll(c, &reps)), "[{\"id\":8,\"kind\":\"rep\",\"vault\":2,\"data\":{\"error\":\"bad-reply\"}}]"), "nor with something behind a zero");
    SAY(b[1], VW_REP, 8, "");
    OK(one(text(vaultch_poll(c, &reps)), "[{\"id\":8,\"kind\":\"rep\",\"vault\":2,\"data\":{}}]"), "nothing to say is an empty object");
    SAY(b[1], VW_REQ, 5, "{\"ok\":true}");
    OK(one(text(vaultch_poll(c, &reps)), "[]"), "what isn't an answer nor an event isn't handed on");
    OK(!JS_HasException(c), "no exception is left");

    close(b[1]);
    OK(one(text(vaultch_poll(c, &reps)), "[{\"id\":0,\"kind\":\"evt\",\"vault\":2,\"data\":{\"ev\":\"crash\"}}]") && vaultch_fd(2) == -1 && vaultch_fd(0) == a[0], "one that ends is told, and only it");
    for (unsigned i = 1; i < VC_OPEN_MAX; i++) { int s[2]; socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, s); OK(vaultch_free() && !vaultch_add(10 + i, s[0]), "room for %u", i); }
    OK(!vaultch_free() && vaultch_add(99, x[0]) == -1, "and no more");
    JS_FreeContext(c);
    JS_FreeRuntime(rt);
    printf("vaultch-test: %d/%d\n", n - bad, n);
    return bad != 0;
}
