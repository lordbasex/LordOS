/* brokervoice.c — reading aloud and dictation for the isolated system apps (BOP_VOICE; broker.h, docs/VOICE.md).
 * Approved by the maintainer on 2026-11-30: lord.voice's reading aloud for every system app (Mail's Read Aloud), and
 * the microphone for dictation (Mail's Dictate) with lord-stt.
 *
 * A closed list of verbs, each checked here; only a system app's connection is served (a third-party app is refused):
 *   "available"                  → {"speak":bool,"dictate":bool}
 *   "speak\0lang\0text"          lang "" or one of speak_lang_ok's; text 1..VOICE_TEXT_MAX bytes, no NUL. Starts a reading
 *                                (it ends whatever was reading), the connection then owns it
 *   "stop" | "pause\01|0" | "replay"   only the reading this connection started
 *   "state" | "levels"           the reading's state ({speaking,paused,saving,exit}) and its 16 bands, for the
 *                                connection's own reading only (else idle)
 *   "dictate-start\0lang"        lang "auto" or Whisper's code. Needs the app's microphone permission (granted
 *                                with the system's prompt, BOP_PERM) and no restriction; refused while an AI agent owns
 *                                the input (Hands: an agent never turns on a microphone). Opens lord-server's own
 *                                microphone stream (stt/dictate.c); the app never gets audio, only text
 *   "dictate-stop" | "dictate-cancel" | "dictate-state" | "dictate-take"   the connection's own dictation only
 * Never: a voice, a file to save to, the selection of another app, a preview, or saving speech. */
#include "broker_int.h"
#include "../tts/speak.h"
#include "../stt/dictate.h"
#include "../stt/sttproto.h"
#include "perms.h"
#include "restrict.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BV_CONNS 32                     /* brokersrv.c MAX_APPS */
#define VOICE_TEXT_MAX (256u << 10)     /* a long mail; say reads it sentence by sentence */

static int reading_owner = -1;          /* the connection whose reading is the one going on */

static int split(const char *p, uint32_t len, const char **part, int n) {
    if (!p || !len) return -1;
    const char *end = p + len, *s = p + strnlen(p, len);
    int k = 0;
    while (s < end && k < n) {
        s++;
        part[k++] = s;
        s += strnlen(s, (size_t)(end - s));
    }
    return s < end ? -1 : k;
}

static void reply(int fd, uint32_t reqid, int st, const char *s) { brokersrv_reply(fd, reqid, st, s, s ? (uint32_t)strlen(s) : 0, -1); }
static void reply_take(int fd, uint32_t reqid, char *json) { reply(fd, reqid, json ? BST_OK : BST_ERROR, json); free(json); }

static void mic_indicator(const char *app, int on) { brokersrv_device(app, "microphone", on); }

static int mine(int conn) {
    if (reading_owner != conn) return 0;
    int code;
    if (!speak_state(&code)) { reading_owner = -1; return 0; }
    return 1;
}

static void voice_req(int conn, int fd, uint32_t reqid, char *payload, uint32_t len) {
    const char *part[2] = { NULL, NULL };
    int k = split(payload, len, part, 2);
    if (k < 0) { reply(fd, reqid, BST_ERROR, NULL); return; }
    const char *verb = payload;
    const char *app = brokersrv_conn_app(conn);
    if (!app) { reply(fd, reqid, BST_DENIED, NULL); return; }

    if (!strcmp(verb, "available") && !k) {
        char o[48];
        snprintf(o, sizeof o, "{\"speak\":%s,\"dictate\":%s}", speak_available() ? "true" : "false", dictate_available() ? "true" : "false");
        reply(fd, reqid, BST_OK, o);
        return;
    }
    if (!strcmp(verb, "speak") && k == 2) {
        const char *lang = part[0], *text = part[1];
        size_t tl = strlen(text);
        /* the text runs to the end of the payload: one NUL-free string */
        if (!tl || tl > VOICE_TEXT_MAX || text + tl != payload + len || (lang[0] && !speak_lang_ok(lang))) { reply(fd, reqid, BST_ERROR, "sys.badArgument"); return; }
        if (speak_start(text, tl, lang[0] ? lang : NULL, NULL)) { reply(fd, reqid, BST_ERROR, "voice.failed"); return; }
        reading_owner = conn;
        reply(fd, reqid, BST_OK, NULL);
        return;
    }
    if (!strcmp(verb, "stop") && !k) { if (mine(conn)) { speak_stop(); reading_owner = -1; } reply(fd, reqid, BST_OK, NULL); return; }
    if (!strcmp(verb, "replay") && !k) {
        if (reading_owner != conn || speak_replay()) { reply(fd, reqid, BST_DENIED, NULL); return; }
        reply(fd, reqid, BST_OK, NULL);
        return;
    }
    if (!strcmp(verb, "pause") && k == 1 && (!strcmp(part[0], "0") || !strcmp(part[0], "1"))) {
        if (!mine(conn) || speak_pause(part[0][0] == '1')) { reply(fd, reqid, BST_DENIED, NULL); return; }
        reply(fd, reqid, BST_OK, NULL);
        return;
    }
    if (!strcmp(verb, "state") && !k) {
        char o[96];
        int code = -1, on = mine(conn);
        if (on) speak_state(&code);
        snprintf(o, sizeof o, "{\"speaking\":%s,\"paused\":%s,\"saving\":false,\"exit\":%d}", on ? "true" : "false",
                 on && speak_paused() ? "true" : "false", reading_owner == conn || on ? code : -1);
        reply(fd, reqid, BST_OK, o);
        return;
    }
    if (!strcmp(verb, "levels") && !k) {
        uint8_t b[SAY_BANDS];
        if (!mine(conn) || !speak_levels(b)) { reply(fd, reqid, BST_OK, "null"); return; }
        char o[SAY_BANDS * 4 + 4];
        size_t n = 0;
        o[n++] = '[';
        for (int i = 0; i < SAY_BANDS; i++) n += (size_t)snprintf(o + n, sizeof o - n, "%s%u", i ? "," : "", b[i]);
        snprintf(o + n, sizeof o - n, "]");
        reply(fd, reqid, BST_OK, o);
        return;
    }

    /* ---- dictation ---- */
    if (!strcmp(verb, "dictate-start") && k == 1) {
        if (brokersrv_hands_owns()) { reply(fd, reqid, BST_DENIED, "hands.refused"); return; }
        if (!stt_lang_ok(part[0])) { reply(fd, reqid, BST_ERROR, "sys.badArgument"); return; }
        if (restrict_perm_pkg(app, PERM_MICROPHONE) != PERM_ALLOW) { reply(fd, reqid, BST_DENIED, "media.denied.microphone"); return; }
        const char *code = NULL;
        if (dictate_start(conn, app, 1, part[0], mic_indicator, &code)) { reply(fd, reqid, BST_ERROR, code ? code : "voice.dictateFailed"); return; }
        reply(fd, reqid, BST_OK, NULL);
        return;
    }
    if (!strcmp(verb, "dictate-stop") && !k) { reply(fd, reqid, dictate_stop(conn) ? BST_DENIED : BST_OK, NULL); return; }
    if (!strcmp(verb, "dictate-cancel") && !k) { dictate_cancel(conn); reply(fd, reqid, BST_OK, NULL); return; }
    if (!strcmp(verb, "dictate-state") && !k) { reply_take(fd, reqid, dictate_state_json(conn)); return; }
    if (!strcmp(verb, "dictate-take") && !k) {
        char *t = dictate_take(conn);
        if (!t) { reply(fd, reqid, BST_OK, NULL); return; }
        reply(fd, reqid, BST_OK, t);
        explicit_bzero(t, strlen(t));               /* the person's words: not left behind */
        free(t);
        return;
    }
    reply(fd, reqid, BST_ERROR, NULL);
}

void brokervoice_handle(int conn, int fd, uint32_t reqid, char *payload, uint32_t len) {
    if (conn < 0 || conn >= BV_CONNS || !brokersrv_conn_system(conn)) { reply(fd, reqid, BST_DENIED, NULL); return; }
    voice_req(conn, fd, reqid, payload, len);
}

void brokervoice_conn_closed(int conn) {
    if (conn < 0 || conn >= BV_CONNS) return;
    if (reading_owner == conn) { speak_stop(); reading_owner = -1; }
    dictate_owner_gone(conn);
}
