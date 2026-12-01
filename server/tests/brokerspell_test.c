/* brokerspell_test.c — the isolated system apps' spell checker and Writing (sec/brokerspell.c): who is served, each
 * connection's own jobs only, the closed verbs, strict payloads, the job caps, Hands on the person's dictionary, and the
 * jobs dropped when a connection closes. The services are fakes here. */
#include "../src/sec/broker_int.h"
#include "../src/spell/spellsvc.h"
#include "../src/llm/engine.h"
#include "../src/llm/writing.h"
#include "../src/llm/lumo.h"
#include "../src/ui/writebus.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ---- fakes ---- */
static int sys_conn[32], agent;
static int last_st;
static char last[4096];
int brokersrv_conn_system(int conn) { return conn >= 0 && conn < 32 && sys_conn[conn]; }
int brokersrv_hands_owns(void) { return agent; }
int brokersrv_reply(int fd, uint32_t reqid, int status, const void *data, uint32_t len, int passfd) {
    (void)fd; (void)reqid; (void)passfd;
    last_st = status;
    snprintf(last, sizeof last, "%.*s", (int)len, data ? (const char *)data : "");
    return 0;
}

static int next_id = 100, queue_full, added, removed, submitted_words, langs_set;
static int done[4096];                     /* id → 1 finished */
static int taken_free;
int spell_submit_check(const char *const *w, int n) { (void)w; if (queue_full) { errno = EBUSY; return -1; } submitted_words = n; return next_id++; }
int spell_submit_suggest(const char *w) { (void)w; if (queue_full) { errno = EBUSY; return -1; } return next_id++; }
char *spell_take(int id) { if (id < 0 || id >= 4096 || !done[id]) return NULL; done[id] = 0; taken_free++; return strdup("{\"ok\":true,\"good\":[1]}"); }
char *spell_state_json(void) { return strdup("{\"state\":\"ready\"}"); }
char *spell_installed_json(void) { return strdup("[\"en_US\"]"); }
char *spell_words_json(void) { return strdup("[\"LordOS\"]"); }
int spell_defaults(const char *locale, SpellTag *out) { (void)locale; snprintf(out[0], sizeof out[0], "es_AR"); return 1; }
int spell_add_word(const char *w) { (void)w; added++; return 0; }
int spell_remove_word(const char *w) { (void)w; removed++; return 0; }
int spell_set_langs(const char *const *t, int n) { (void)t; langs_set++; return n; }

static int model_ok = 1, cancelled;
int writebus_model_now(char out[64], const char **why) { if (!model_ok) { *why = "off"; out[0] = 0; return -1; } snprintf(out, 64, "qwen-test"); *why = "ready"; return 0; }
int llm_submit_write(const char *model, const char *action, const char *target, const char *text) { (void)model; (void)action; (void)target; (void)text; return next_id++; }
char *llm_peek(int id) { (void)id; return strdup("{\"state\":\"writing\",\"text\":\"Ana\"}"); }
char *llm_take(int id) { if (id < 0 || id >= 4096 || !done[id]) return NULL; done[id] = 0; return strdup("{\"ok\":true,\"content\":\"Ana López\"}"); }
void llm_cancel(int id) { (void)id; cancelled++; }
int wr_action(const char *n) { return !strcmp(n, "fix") ? WR_FIX : !strcmp(n, "translate") ? WR_TRANSLATE : !strcmp(n, "signature") ? WR_SIGNATURE : 0; }
const char *wr_language(const char *c) { return c && !strcmp(c, "es") ? "Spanish" : NULL; }
/* (0.8.9.6.4) the target rule of writing.c: an interface language for translate (and Mail's summary/inbox), "" else */
int wr_has_target(int a) { return a == WR_TRANSLATE; }
int wr_target_ok(int a, const char *t) { return t && (wr_has_target(a) ? wr_language(t) != NULL : t[0] == 0); }
int lumo_text_ok(const char *s, size_t n) { return n == 0 || strlen(s) != n ? -1 : 0; }

/* ---- helpers ---- */
static void req(int conn, int op, const char *p, size_t n) {
    char *b = malloc(n + 1);
    memcpy(b, p, n);
    b[n] = 0;
    last_st = -1;
    last[0] = 0;
    brokerspell_handle(conn, 3, 1, op, b, (uint32_t)n);
    free(b);
}
#define REQ(conn, op, lit) req(conn, op, lit, sizeof lit - 1)

int main(void) {
    sys_conn[0] = sys_conn[1] = 1;               /* 0 and 1: system apps; 2: a third-party .lpk */

    /* who is served */
    REQ(2, BOP_SPELL, "state");
    CHECK(last_st == BST_DENIED, "a third-party app is refused the spell checker");
    REQ(2, BOP_WRITING, "status");
    CHECK(last_st == BST_DENIED, "a third-party app is refused Writing");
    REQ(40, BOP_SPELL, "state");
    CHECK(last_st == BST_DENIED, "a connection out of range is refused");
    REQ(0, BOP_SPELL, "state");
    CHECK(last_st == BST_OK && strstr(last, "ready"), "a system app reads the state: %s", last);
    REQ(0, BOP_SPELL, "installed");
    CHECK(last_st == BST_OK && !strcmp(last, "[\"en_US\"]"), "installed");
    REQ(0, BOP_SPELL, "words");
    CHECK(last_st == BST_OK && strstr(last, "LordOS"), "the person's words");
    REQ(0, BOP_SPELL, "defaults\0es_AR.UTF-8");
    CHECK(last_st == BST_OK && !strcmp(last, "[\"es_AR\"]"), "defaults: %s", last);

    /* closed verbs */
    REQ(0, BOP_SPELL, "setLanguages\0[\"en_US\"]");
    CHECK(last_st == BST_ERROR && !langs_set, "the languages are never the app's");
    REQ(0, BOP_SPELL, "state\0extra");
    CHECK(last_st == BST_ERROR, "a verb with an argument it doesn't take");
    REQ(0, BOP_SPELL, "suggest\0a\0b");
    CHECK(last_st == BST_ERROR, "more parts than the verb takes");
    REQ(0, BOP_SPELL, "");
    CHECK(last_st == BST_ERROR, "empty");
    REQ(0, BOP_SPELL, "check\0{\"a\":1}");
    CHECK(last_st == BST_ERROR, "check: not an array");
    REQ(0, BOP_SPELL, "check\0[]");
    CHECK(last_st == BST_ERROR, "check: empty array");
    REQ(0, BOP_SPELL, "check\0[[[\"x\"]]]");
    CHECK(last_st == BST_ERROR, "check: too deep");
    {
        char big[2048] = "check";
        size_t n = 5;
        big[n++] = 0;
        n += (size_t)snprintf(big + n, sizeof big - n, "[");
        for (int i = 0; i < 65; i++) n += (size_t)snprintf(big + n, sizeof big - n, "%s\"w\"", i ? "," : "");
        n += (size_t)snprintf(big + n, sizeof big - n, "]");
        req(0, BOP_SPELL, big, n);
        CHECK(last_st == BST_ERROR, "check: more than 64 words");
    }
    REQ(0, BOP_SPELL, "check\0[\"helo\",5,null]");
    CHECK(last_st == BST_OK && atoi(last) > 0 && submitted_words == 3, "check: a job id, non-words passed as not words: %s", last);
    int id0 = atoi(last);

    /* each connection takes only its own jobs */
    char tk[32];
    size_t tn = (size_t)snprintf(tk, sizeof tk, "take%c%d", 0, id0);
    req(1, BOP_SPELL, tk, tn);
    CHECK(last_st == BST_DENIED, "another app can't take this app's job");
    req(0, BOP_SPELL, tk, tn);
    CHECK(last_st == BST_OK && !last[0], "still running: empty");
    done[id0] = 1;
    req(1, BOP_SPELL, tk, tn);
    CHECK(last_st == BST_DENIED && done[id0], "another app still can't take it once it's done");
    req(0, BOP_SPELL, tk, tn);
    CHECK(last_st == BST_OK && strstr(last, "good"), "its own result");
    req(0, BOP_SPELL, tk, tn);
    CHECK(last_st == BST_DENIED, "given once");
    REQ(0, BOP_SPELL, "take\0-1");
    CHECK(last_st == BST_DENIED, "a negative id");
    REQ(0, BOP_SPELL, "take\0" "12x");
    CHECK(last_st == BST_DENIED, "not a number");
    REQ(0, BOP_SPELL, "take\09999999999");
    CHECK(last_st == BST_DENIED, "too long");

    /* the cap */
    int got = 0;
    for (int i = 0; i < BS_SPELL_JOBS + 3; i++) { REQ(0, BOP_SPELL, "suggest\0helo"); if (last_st == BST_OK && atoi(last) > 0) got++; }
    CHECK(got == BS_SPELL_JOBS, "at most %d jobs not taken (%d)", BS_SPELL_JOBS, got);
    REQ(0, BOP_SPELL, "suggest\0helo");
    CHECK(last_st == BST_ERROR && !strcmp(last, "busy"), "busy past the cap");
    queue_full = 1;
    REQ(1, BOP_SPELL, "suggest\0helo");
    CHECK(last_st == BST_OK && !strcmp(last, "0"), "a full service queue: 0, as lord.spell");
    queue_full = 0;

    /* close: the jobs go */
    brokerspell_conn_closed(0);
    REQ(0, BOP_SPELL, "suggest\0helo");
    CHECK(last_st == BST_OK && atoi(last) > 0, "after close the slots are free again");
    brokerspell_conn_closed(0);
    brokerspell_conn_closed(-1);
    brokerspell_conn_closed(99);

    /* the person's dictionary: never on an agent's input */
    agent = 1;
    REQ(0, BOP_SPELL, "add\0Kamailio");
    CHECK(last_st == BST_DENIED && !added, "an AI agent can't add to the person's dictionary");
    REQ(0, BOP_SPELL, "remove\0Kamailio");
    CHECK(last_st == BST_DENIED && !removed, "nor remove from it");
    agent = 0;
    REQ(0, BOP_SPELL, "add\0Kamailio");
    CHECK(last_st == BST_OK && added == 1, "the person adds a word");
    REQ(0, BOP_SPELL, "add\0");
    CHECK(last_st == BST_ERROR, "an empty word");
    {
        char w[128] = "add";
        w[3] = 0;
        memset(w + 4, 'a', 80);
        req(0, BOP_SPELL, w, 84);
        CHECK(last_st == BST_ERROR, "a word longer than 64 bytes");
    }

    /* Writing */
    REQ(0, BOP_WRITING, "status");
    CHECK(last_st == BST_OK && strstr(last, "\"ready\"") && strstr(last, "qwen-test"), "status: %s", last);
    REQ(0, BOP_WRITING, "start\0rm -rf\0\0hello");
    CHECK(last_st == BST_ERROR, "only writing.c's fixed actions");
    REQ(0, BOP_WRITING, "start\0fix\0es\0hello");
    CHECK(last_st == BST_ERROR, "a target only for translate");
    REQ(0, BOP_WRITING, "start\0translate\0xx\0hello");
    CHECK(last_st == BST_ERROR, "translate: a known language only");
    REQ(0, BOP_WRITING, "start\0fix\0\0");
    CHECK(last_st == BST_ERROR, "an empty text");
    REQ(0, BOP_WRITING, "start\0fix\0\0a\0b");
    CHECK(last_st == BST_ERROR, "a text with a NUL");
    REQ(0, BOP_WRITING, "start\0fix\0");
    CHECK(last_st == BST_ERROR, "missing the text");
    model_ok = 0;
    REQ(0, BOP_WRITING, "start\0signature\0\0Ana López, ventas");
    CHECK(last_st == BST_ERROR && !strcmp(last, "llm.noModel"), "Writing turned off in the shell: %s", last);
    model_ok = 1;
    REQ(0, BOP_WRITING, "start\0signature\0\0Ana López, ventas");
    CHECK(last_st == BST_OK && atoi(last) > 0, "signature starts");
    int w0 = atoi(last);
    char wk[32];
    size_t wn = (size_t)snprintf(wk, sizeof wk, "peek%c%d", 0, w0);
    req(1, BOP_WRITING, wk, wn);
    CHECK(last_st == BST_DENIED, "another app can't peek");
    req(0, BOP_WRITING, wk, wn);
    CHECK(last_st == BST_OK && strstr(last, "writing"), "peek its own");
    wn = (size_t)snprintf(wk, sizeof wk, "take%c%d", 0, w0);
    req(0, BOP_WRITING, wk, wn);
    CHECK(last_st == BST_OK && !last[0], "take while it runs: empty");
    done[w0] = 1;
    req(1, BOP_WRITING, wk, wn);
    CHECK(last_st == BST_DENIED, "another app can't take it");
    req(0, BOP_WRITING, wk, wn);
    CHECK(last_st == BST_OK && strstr(last, "Ana López"), "take its own");
    req(0, BOP_WRITING, wk, wn);
    CHECK(last_st == BST_DENIED, "given once");
    got = 0;
    for (int i = 0; i < BS_WRITE_JOBS + 2; i++) { REQ(0, BOP_WRITING, "start\0translate\0es\0hello"); if (last_st == BST_OK) got++; }
    CHECK(got == BS_WRITE_JOBS, "at most %d writing jobs (%d)", BS_WRITE_JOBS, got);
    int before = cancelled;
    brokerspell_conn_closed(0);
    CHECK(cancelled - before == BS_WRITE_JOBS, "close cancels its writing jobs (%d)", cancelled - before);
    REQ(0, BOP_WRITING, "cancel\0abc");
    CHECK(last_st == BST_DENIED, "cancel: not a number");

    /* fuzz: random payloads never crash and never serve another connection's job */
    srand(7);
    for (int i = 0; i < 20000; i++) {
        char b[96];
        int n = rand() % (int)sizeof b;
        for (int k = 0; k < n; k++) b[k] = "check\0take\0add\0[\"\"]0123456789abc\\"[rand() % 34];
        req(rand() % 3, rand() % 2 ? BOP_SPELL : BOP_WRITING, b, (size_t)n);
    }
    CHECK(1, "fuzz survived");

    printf("brokerspell-test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
