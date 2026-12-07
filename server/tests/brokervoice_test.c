/* brokervoice_test.c — reading aloud and dictation for the isolated system apps (sec/brokervoice.c): who is served,
 * the closed verbs, strict payloads, a connection controls only its own reading and dictation, the microphone
 * permission, restrictions and Hands, and everything dropped when a connection closes. The services are fakes here. */
#include "../src/sec/broker_int.h"
#include "../src/sec/perms.h"
#include "../src/sec/restrict.h"
#include "../src/tts/speak.h"
#include "../src/stt/dictate.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ---- fakes ---- */
static int sys_conn[32], agent, mic_perm[32], restricted;
static int last_st, devices_on;
static char last[4096];
int brokersrv_conn_system(int conn) { return conn >= 0 && conn < 32 && sys_conn[conn]; }
const char *brokersrv_conn_app(int conn) { static char b[16]; if (conn < 0 || conn >= 32) return NULL; snprintf(b, sizeof b, "app%d", conn); return b; }
int brokersrv_hands_owns(void) { return agent; }
void brokersrv_device(const char *app, const char *kind, int on) { (void)app; if (!strcmp(kind, "microphone")) devices_on += on ? 1 : -1; }
int brokersrv_reply(int fd, uint32_t reqid, int status, const void *data, uint32_t len, int passfd) {
    (void)fd; (void)reqid; (void)passfd;
    last_st = status;
    snprintf(last, sizeof last, "%.*s", (int)len, data ? (const char *)data : "");
    return 0;
}
PermState restrict_perm_pkg(const char *id, Perm p) {
    int conn = atoi(id + 3);
    if (p != PERM_MICROPHONE || restricted) return PERM_DENY;
    return mic_perm[conn] ? PERM_ALLOW : PERM_ASK;
}

static int reading, paused, stops, spoken_len;
static char spoken_lang[8];
int speak_available(void) { return 1; }
int speak_lang_ok(const char *l) { return l && (!strcmp(l, "es") || !strcmp(l, "en")); }
int speak_start(const char *t, size_t n, const char *lang, const char *voice) { (void)t; CHECK(!voice, "an app never picks a voice"); reading = 1; spoken_len = (int)n; snprintf(spoken_lang, sizeof spoken_lang, "%s", lang ? lang : ""); return 0; }
void speak_stop(void) { reading = 0; stops++; }
int speak_state(int *code) { *code = reading ? -1 : 0; return reading; }
int speak_pause(int on) { if (!reading) return -1; paused = on; return 0; }
int speak_paused(void) { return paused; }
int speak_replay(void) { reading = 1; return 0; }
int speak_levels(uint8_t out[SAY_BANDS]) { if (!reading) return 0; memset(out, 7, SAY_BANDS); return 1; }

static int dict_owner = -1, dict_state, dict_avail = 1;
static char dict_lang[8];
int dictate_available(void) { return dict_avail; }
int dictate_start(int owner, const char *app, int pkg, const char *lang, void (*on_mic)(const char *, int), const char **code) {
    CHECK(pkg == 1, "an isolated app's dictation counts its own restrictions");
    if (dict_state == 1 || (dict_owner >= 0 && dict_owner != owner)) { *code = "voice.dictateBusy"; return -1; }
    dict_owner = owner;
    dict_state = 1;
    snprintf(dict_lang, sizeof dict_lang, "%s", lang);
    if (on_mic) on_mic(app, 1);
    return 0;
}
int dictate_stop(int owner) { if (owner != dict_owner || dict_state != 1) return -1; dict_state = 3; devices_on--; return 0; }
void dictate_cancel(int owner) { if (owner != dict_owner) return; if (dict_state == 1) devices_on--; dict_state = 0; dict_owner = -1; }
char *dictate_state_json(int owner) {
    char *o = malloc(64);
    snprintf(o, 64, "{\"state\":\"%s\"}", owner != dict_owner && dict_owner >= 0 ? "busy" : dict_state == 1 ? "listening" : dict_state == 3 ? "done" : "idle");
    return o;
}
char *dictate_take(int owner) { if (owner != dict_owner || dict_state != 3) return NULL; dict_state = 0; dict_owner = -1; return strdup("{\"text\":\"hola\",\"lang\":\"es\"}"); }
void dictate_owner_gone(int owner) { dictate_cancel(owner); }

/* ---- helpers ---- */
static void req(int conn, const char *p, size_t n) {
    char *b = malloc(n + 1);
    memcpy(b, p, n);
    b[n] = 0;
    last_st = -1;
    last[0] = 0;
    brokervoice_handle(conn, 3, 1, b, (uint32_t)n);
    free(b);
}
#define REQ(conn, lit) req(conn, lit, sizeof lit - 1)

int main(void) {
    sys_conn[0] = sys_conn[1] = 1;               /* 0 and 1: system apps; 2: a third-party .lpk */

    /* who is served */
    REQ(2, "available");
    CHECK(last_st == BST_DENIED, "a third-party app is refused");
    REQ(40, "available");
    CHECK(last_st == BST_DENIED, "a connection out of range is refused");
    REQ(-1, "available");
    CHECK(last_st == BST_DENIED, "a negative connection is refused");
    REQ(0, "available");
    CHECK(last_st == BST_OK && strstr(last, "\"speak\":true") && strstr(last, "\"dictate\":true"), "available: %s", last);

    /* reading aloud: strict payloads */
    REQ(0, "speak\0es\0Hola mundo");
    CHECK(last_st == BST_OK && reading && spoken_len == 10 && !strcmp(spoken_lang, "es"), "a reading starts");
    REQ(0, "speak\0\0Hello");
    CHECK(last_st == BST_OK && spoken_lang[0] == 0, "no language: lord-say tells it");
    REQ(0, "speak\0xx\0Hello");
    CHECK(last_st == BST_ERROR, "an unknown language is refused");
    REQ(0, "speak\0es\0");
    CHECK(last_st == BST_ERROR, "an empty text is refused");
    REQ(0, "speak\0es\0Hola\0más");
    CHECK(last_st == BST_ERROR, "a NUL in the text (an extra part) is refused");
    REQ(0, "speak\0es");
    CHECK(last_st == BST_ERROR, "speak without a text is refused");
    REQ(0, "speak");
    CHECK(last_st == BST_ERROR, "speak with nothing is refused");
    {
        size_t big = (256u << 10) + 1;
        char *p = malloc(9 + big);
        memcpy(p, "speak\0es\0", 9);
        memset(p + 9, 'a', big);
        req(0, p, 9 + big);
        free(p);
        CHECK(last_st == BST_ERROR, "a text over the limit is refused");
    }
    REQ(0, "voices");
    CHECK(last_st == BST_ERROR, "an unknown verb is refused");
    REQ(0, "save\0/home/x.wav\0text");
    CHECK(last_st == BST_ERROR, "saving speech to a file is not offered");
    REQ(0, "preview\0es\0lola");
    CHECK(last_st == BST_ERROR, "a voice's preview is not offered");
    REQ(0, "speakSelection");
    CHECK(last_st == BST_ERROR, "another app's selection is not offered");

    /* a connection controls only its own reading */
    REQ(0, "speak\0es\0Hola");
    REQ(1, "state");
    CHECK(last_st == BST_OK && strstr(last, "\"speaking\":false"), "another app sees no reading: %s", last);
    REQ(1, "levels");
    CHECK(!strcmp(last, "null"), "another app gets no levels");
    stops = 0;
    REQ(1, "stop");
    CHECK(reading && !stops, "another app can't stop it");
    REQ(1, "pause\0" "1");
    CHECK(last_st == BST_DENIED && !paused, "another app can't pause it");
    REQ(1, "replay");
    CHECK(last_st == BST_DENIED, "another app can't replay it");
    REQ(0, "state");
    CHECK(strstr(last, "\"speaking\":true"), "its own app sees it: %s", last);
    REQ(0, "levels");
    CHECK(last[0] == '[' && strstr(last, "7,7"), "its own app gets the levels: %s", last);
    REQ(0, "pause\0" "1");
    CHECK(last_st == BST_OK && paused, "its own app pauses it");
    REQ(0, "pause\0" "2");
    CHECK(last_st == BST_ERROR, "pause takes 0 or 1 only");
    REQ(0, "stop");
    CHECK(!reading && stops == 1, "its own app stops it");

    /* dictation: the permission, restrictions, Hands */
    REQ(0, "dictate-start\0es");
    CHECK(last_st == BST_DENIED && !strcmp(last, "media.denied.microphone"), "no microphone permission: refused (%s)", last);
    mic_perm[0] = 1;
    agent = 1;
    REQ(0, "dictate-start\0es");
    CHECK(last_st == BST_DENIED && !strcmp(last, "hands.refused"), "an AI agent on the input never turns on a microphone");
    agent = 0;
    restricted = 1;
    REQ(0, "dictate-start\0es");
    CHECK(last_st == BST_DENIED, "a restriction refuses it");
    restricted = 0;
    REQ(0, "dictate-start\0ES");
    CHECK(last_st == BST_ERROR, "a language in capitals is refused");
    REQ(0, "dictate-start\0e");
    CHECK(last_st == BST_ERROR, "a one-letter language is refused");
    REQ(0, "dictate-start\0english");
    CHECK(last_st == BST_ERROR, "a long language is refused");
    REQ(0, "dictate-start");
    CHECK(last_st == BST_ERROR, "no language is refused");
    REQ(0, "dictate-start\0es");
    CHECK(last_st == BST_OK && dict_owner == 0 && devices_on == 1, "the microphone opens with the indicator");
    REQ(0, "dictate-start\0auto");
    CHECK(last_st == BST_ERROR && devices_on == 1, "a second start while listening is refused");
    mic_perm[1] = 1;
    REQ(1, "dictate-start\0es");
    CHECK(last_st == BST_ERROR && !strcmp(last, "voice.dictateBusy"), "one dictation at a time");
    REQ(1, "dictate-state");
    CHECK(strstr(last, "busy"), "another app sees only busy: %s", last);
    REQ(1, "dictate-stop");
    CHECK(last_st == BST_DENIED && dict_state == 1, "another app can't stop it");
    REQ(1, "dictate-take");
    CHECK(last_st == BST_OK && !last[0], "another app takes nothing");
    REQ(1, "dictate-cancel");
    CHECK(dict_state == 1, "another app can't cancel it");
    REQ(0, "dictate-stop");
    CHECK(last_st == BST_OK && devices_on == 0, "stopping closes the microphone");
    REQ(0, "dictate-take");
    CHECK(last_st == BST_OK && strstr(last, "hola"), "its own app takes the text: %s", last);
    REQ(0, "dictate-take");
    CHECK(last_st == BST_OK && !last[0], "taken once");
    REQ(0, "dictate-stop\0x");
    CHECK(last_st == BST_ERROR, "extra parts are refused");

    /* closing drops the reading and the dictation */
    REQ(0, "speak\0es\0Hola");
    REQ(0, "dictate-start\0es");
    stops = 0;
    brokervoice_conn_closed(0);
    CHECK(!reading && stops == 1 && dict_owner < 0 && devices_on == 0, "a closed connection's reading and dictation end");
    REQ(1, "speak\0es\0Hola");
    brokervoice_conn_closed(0);
    CHECK(reading, "closing another connection leaves this reading");
    brokervoice_conn_closed(99);

    printf("brokervoice-test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
