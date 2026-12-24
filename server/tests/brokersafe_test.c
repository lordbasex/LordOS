/* brokersafe_test.c — the two things the isolated Passwords app may do about safes (sec/brokersafe.c): who is served, the
 * list, the closed kinds, strict payloads, one request at a time, Hands. */
#include "../src/sec/brokersafe.h"
#include "../src/sec/broker.h"
#include "../src/sec/broker_int.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, total;
#define check(ok, ...) do { total++; if (!(ok)) { fails++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)

static const char *app[32];
static int sys[32], agent, st, events;
static char out[70000], asked[5000];
const char *brokersrv_conn_app(int c) { return app[c]; }
int brokersrv_conn_system(int c) { return sys[c]; }
int brokersrv_hands_owns(void) { return agent; }
int brokersrv_conn_event(int c, const char *k, const char *d, size_t n) { check(c == 1 && !strcmp(k, "safes") && n && d, "event %d %s", c, k); events++; return 0; }
int brokersrv_reply(int fd, uint32_t r, int s, const void *d, uint32_t n, int pf) { (void)fd; (void)r; (void)pf; st = s; snprintf(out, sizeof out, "%.*s", (int)n, d ? (const char *)d : ""); return 0; }
static void ask(const char *k, const char *p) { snprintf(asked, sizeof asked, "%s|%s", k, p); }
static void req(int conn, const char *p, size_t n) { char *b = malloc(n + 1); memcpy(b, p, n); b[n] = 0; st = -1; out[0] = asked[0] = 0; brokersafe_handle(conn, 3, 1, b, (uint32_t)n); free(b); brokersafe_tick(); }
#define REQ(c, lit) req(c, lit, sizeof lit - 1)
#define ROWS "[{\"path\":\"/home/ana/Papers.safe\",\"name\":\"Papers\",\"where\":\"~\",\"state\":\"closed\"}]"

int main(void) {
    brokersafe_init(ask);
    app[1] = "passwords"; sys[1] = 1;
    app[2] = "mail"; sys[2] = 1;                  /* another system app */
    app[3] = "passwords"; sys[3] = 0;             /* a package that calls itself so */
    REQ(1, "rows");
    check(st == BST_OK && !strcmp(out, "[]"), "%s", out);
    check(!brokersafe_publish(ROWS, strlen(ROWS)) && events == 1, "published");
    check(brokersafe_publish("{}", 2) && brokersafe_publish("[", 1) && brokersafe_publish("", 0) && events == 1, "only a list");
    char *big = malloc(BROKERSAFE_ROWS_MAX + 3);
    memset(big, ' ', BROKERSAFE_ROWS_MAX + 2); big[0] = '['; big[BROKERSAFE_ROWS_MAX + 1] = ']';
    check(brokersafe_publish(big, BROKERSAFE_ROWS_MAX + 2), "too long");
    free(big);
    REQ(1, "rows");
    check(st == BST_OK && !strcmp(out, ROWS), "%s", out);
    for (int c = 2; c <= 4; c++) {
        REQ(c, "rows"); check(st == BST_DENIED && !out[0], "%d is refused", c);
        REQ(c, "ask\0open\0/home/ana/Papers.safe"); check(st == BST_DENIED && !asked[0], "%d is refused", c);
    }
    REQ(1, "ask\0open\0/home/ana/Papers.safe"); check(st == BST_OK && !strcmp(out, "1") && !strcmp(asked, "open|/home/ana/Papers.safe"), "%s", asked);
    REQ(1, "ask\0new\0"); check(!strcmp(out, "1") && !strcmp(asked, "new|"), "%s", asked);
    REQ(1, "ask\0new\0/home/ana/x.safe"); check(!strcmp(out, "0") && !asked[0], "new has no path");
    REQ(1, "ask\0open\0/home/ana/Other.safe"); check(!strcmp(out, "0") && !asked[0], "not in the list");
    REQ(1, "ask\0open\0"); check(!strcmp(out, "0") && !asked[0], "no path");
    REQ(1, "ask\0format\0/home/ana/Papers.safe"); check(st == BST_ERROR && !asked[0], "not a kind");
    static const struct { const char *p; size_t n; } bad[] = { { "", 0 }, { "ask", 3 }, { "ask\0", 4 }, { "ask\0open", 8 }, { "ask\0open\0/home/ana/Papers.safe\0x", 32 }, { "rows\0", 5 }, { "rowsx", 5 }, { "askx", 4 } };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) { req(1, bad[i].p, bad[i].n); check(st == BST_ERROR && !asked[0], "payload %zu: %d", i, st); }
    agent = 1;
    REQ(1, "ask\0open\0/home/ana/Papers.safe"); check(st == BST_DENIED && !asked[0], "never an AI agent's");
    REQ(1, "rows"); check(st == BST_OK, "the list says nothing /media doesn't");
    agent = 0;
    /* one at a time: a second before the desktop takes the first */
    brokersafe_handle(1, 3, 1, "ask\0new\0", 8);
    brokersafe_handle(1, 3, 1, "ask\0new\0", 8);
    check(!strcmp(out, "0"), "one at a time");
    brokersafe_tick();
    printf("brokersafe-test: %d checks, %d failed\n", total, fails);
    return fails != 0;
}
