/* brokerspell.c — the spell checker and ✨ AI Writing for the isolated system apps (BOP_SPELL, BOP_WRITING; broker.h,
 * docs/SPELLING.md, docs/AI.md "Writing"). Approved by the maintainer on 2026-11-30 for every system app (Mail first: its
 * compose window's wavy lines and suggestions, its personal dictionary, "Create with Lumo" for a signature).
 *
 * The same services the desktop's own fields use (lord.spell, js_spell.c; lord.writing, js_sentinela.c), reached through
 * a closed list of verbs, each checked here:
 *   BOP_SPELL   "state" | "installed" | "defaults\0locale" | "words" | "check\0[JSON array of words]" → job id |
 *               "suggest\0word" → job id | "take\0id" → the result once (empty while it runs) | "add\0word" |
 *               "remove\0word"
 *   BOP_WRITING "status" → {"state","model"} | "start\0action\0target\0text" → job id | "peek\0id" | "take\0id" |
 *               "cancel\0id"
 * Never: the languages (spell_set_langs is the shell's, from Settings), the model (the shell's choice, writebus_model_now),
 * a prompt (writing.c's fixed actions only), or another app's jobs (each connection takes, peeks and cancels only the ids
 * it was given; they are dropped when it closes). A third-party app (.lpk) is refused. Adding to or removing from the
 * person's dictionary is a lasting change: refused while an AI agent's input owns the input (Hands). */
#include "broker_int.h"
#include "json.h"
#include "../spell/spellsvc.h"
#include "../llm/engine.h"
#include "../llm/lumo.h"
#include "../llm/writing.h"
#include "../ui/writebus.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BS_CONNS 32                 /* brokersrv.c MAX_APPS */

static struct { int spell[BS_SPELL_JOBS]; int write[BS_WRITE_JOBS]; } own[BS_CONNS];

/* "verb\0a\0b\0c": up to n parts after the verb, each NUL-terminated inside payload[0..len) (the last may run to len,
 * where brokersrv put a NUL); the count found, -1 malformed */
static int split(const char *p, uint32_t len, const char **part, int n) {
    if (!p || !len) return -1;
    const char *end = p + len, *s = p + strnlen(p, len);
    int k = 0;
    while (s < end && k < n) {
        s++;                                     /* the NUL */
        part[k++] = s;
        s += strnlen(s, (size_t)(end - s));
    }
    return s < end ? -1 : k;                     /* more parts than the verb takes */
}

static int id_arg(const char *s, int *out) {
    if (!s || !*s || strlen(s) > 9) return -1;
    long v = 0;
    for (const char *c = s; *c; c++) { if (*c < '0' || *c > '9') return -1; v = v * 10 + (*c - '0'); }
    if (v <= 0) return -1;
    *out = (int)v;
    return 0;
}

static int *find(int *list, int n, int id) { for (int i = 0; i < n; i++) if (id > 0 && list[i] == id) return &list[i]; return NULL; }
static int *free_slot(int *list, int n) { for (int i = 0; i < n; i++) if (!list[i]) return &list[i]; return NULL; }

static void reply(int fd, uint32_t reqid, int st, const char *s) { brokersrv_reply(fd, reqid, st, s, s ? (uint32_t)strlen(s) : 0, -1); }
static void reply_take(int fd, uint32_t reqid, char *json) { reply(fd, reqid, BST_OK, json); free(json); }
static void reply_id(int fd, uint32_t reqid, int id) { char b[16]; snprintf(b, sizeof b, "%d", id); reply(fd, reqid, BST_OK, b); }

/* a word for suggest/add/remove: 1..max bytes, no NUL (spellsvc checks the rest) */
static int word_ok(const char *w, size_t max) { size_t n = w ? strlen(w) : 0; return n > 0 && n <= max; }

static void spell_req(int conn, int fd, uint32_t reqid, char *payload, uint32_t len) {
    const char *part[1] = { NULL };
    int k = split(payload, len, part, 1);
    if (k < 0) { reply(fd, reqid, BST_ERROR, NULL); return; }
    const char *verb = payload, *arg = k ? part[0] : NULL;
    int *mine = own[conn].spell;
    if (!strcmp(verb, "state") && !k) { reply_take(fd, reqid, spell_state_json()); return; }
    if (!strcmp(verb, "installed") && !k) { reply_take(fd, reqid, spell_installed_json()); return; }
    if (!strcmp(verb, "words") && !k) { reply_take(fd, reqid, spell_words_json()); return; }
    if (!strcmp(verb, "defaults") && k == 1) {
        if (strlen(arg) > 64) { reply(fd, reqid, BST_ERROR, NULL); return; }
        SpellTag t[2];
        int n = spell_defaults(arg, t);
        char out[64] = "[";
        for (int i = 0; i < n; i++) snprintf(out + strlen(out), sizeof out - strlen(out), "%s\"%s\"", i ? "," : "", t[i]);
        strcat(out, "]");
        reply(fd, reqid, BST_OK, out);
        return;
    }
    if (!strcmp(verb, "check") && k == 1) {
        int *slot = free_slot(mine, BS_SPELL_JOBS);
        if (!slot) { reply(fd, reqid, BST_ERROR, "busy"); return; }
        JDoc d;
        if (strlen(arg) > 32768 || json_parse_depth(arg, strlen(arg), &d, NULL, 0, 2)) { reply(fd, reqid, BST_ERROR, NULL); return; }
        const char *w[SPELL_BATCH_MAX];
        int n = 0, bad = !d.root || d.root->type != J_ARR || d.root->len < 1 || d.root->len > SPELL_BATCH_MAX;
        for (const JVal *v = bad ? NULL : d.root->kid; v; v = v->next)
            /* anything but a word of at most 4 × 64 bytes is not one: counted good, as lord.spell.check does */
            w[n++] = v->type == J_STR && v->len <= 4 * SPELL_WORD_MAX && strlen(v->str) == v->len ? v->str : NULL;
        int id = bad ? -1 : spell_submit_check(w, n);
        json_free(&d);
        if (bad) { reply(fd, reqid, BST_ERROR, NULL); return; }
        if (id <= 0) { reply_id(fd, reqid, 0); return; }     /* the queue is full: 0, as lord.spell.check */
        *slot = id;
        reply_id(fd, reqid, id);
        return;
    }
    if (!strcmp(verb, "suggest") && k == 1) {
        int *slot = free_slot(mine, BS_SPELL_JOBS);
        if (!slot) { reply(fd, reqid, BST_ERROR, "busy"); return; }
        if (!word_ok(arg, 4 * SPELL_WORD_MAX)) { reply(fd, reqid, BST_ERROR, NULL); return; }
        int id = spell_submit_suggest(arg);
        if (id <= 0) { reply_id(fd, reqid, 0); return; }
        *slot = id;
        reply_id(fd, reqid, id);
        return;
    }
    if (!strcmp(verb, "take") && k == 1) {
        int id, *slot;
        if (id_arg(arg, &id) || !(slot = find(mine, BS_SPELL_JOBS, id))) { reply(fd, reqid, BST_DENIED, NULL); return; }
        char *r = spell_take(id);
        if (r) *slot = 0;                           /* given once */
        reply_take(fd, reqid, r);                   /* empty: still running */
        return;
    }
    if ((!strcmp(verb, "add") || !strcmp(verb, "remove")) && k == 1) {
        /* the person's dictionary lasts (shared with lord-web): never on an AI agent's input */
        if (brokersrv_hands_owns()) { reply(fd, reqid, BST_DENIED, "hands.refused"); return; }
        if (!word_ok(arg, SPELL_WORD_MAX)) { reply(fd, reqid, BST_ERROR, "sys.badArgument"); return; }
        int r = verb[0] == 'a' ? spell_add_word(arg) : spell_remove_word(arg);
        reply(fd, reqid, r ? BST_ERROR : BST_OK, r ? (errno == EINVAL ? "sys.badArgument" : "sys.writeFailed") : NULL);
        return;
    }
    reply(fd, reqid, BST_ERROR, NULL);              /* setLanguages and anything else: not here */
}

static void write_req(int conn, int fd, uint32_t reqid, char *payload, uint32_t len) {
    const char *part[3] = { NULL, NULL, NULL };
    int k = split(payload, len, part, 3);
    if (k < 0) { reply(fd, reqid, BST_ERROR, NULL); return; }
    const char *verb = payload;
    int *mine = own[conn].write;
    if (!strcmp(verb, "status") && !k) {
        char model[64] = "", out[160];
        const char *why = "off";
        writebus_model_now(model, &why);
        snprintf(out, sizeof out, "{\"state\":\"%s\",\"model\":\"%s\"}", why, model);   /* both from fixed sets / llm_model_id_ok */
        reply(fd, reqid, BST_OK, out);
        return;
    }
    if (!strcmp(verb, "start") && k == 3) {
        const char *action = part[0], *target = part[1], *text = part[2];
        size_t tl = (size_t)(payload + len - text);
        int a = wr_action(action);
        if (!a || strlen(text) != tl || (a == WR_TRANSLATE ? !wr_language(target) : target[0] != 0) || lumo_text_ok(text, tl)) {
            reply(fd, reqid, BST_ERROR, "sys.badArgument");
            return;
        }
        int *slot = free_slot(mine, BS_WRITE_JOBS);
        if (!slot) { reply(fd, reqid, BST_ERROR, "llm.busy"); return; }
        char model[64];
        const char *why;
        /* error codes of errors.json: Writing turned off or no model → llm.noModel, no engine → llm.noEngine */
        if (writebus_model_now(model, &why)) { reply(fd, reqid, BST_ERROR, !strcmp(why, "no-engine") ? "llm.noEngine" : "llm.noModel"); return; }
        int id = llm_submit_write(model, action, a == WR_TRANSLATE ? target : "", text);
        if (id <= 0) { reply(fd, reqid, BST_ERROR, errno == EBUSY ? "llm.busy" : "llm.failed"); return; }
        *slot = id;
        reply_id(fd, reqid, id);
        return;
    }
    if ((!strcmp(verb, "peek") || !strcmp(verb, "take") || !strcmp(verb, "cancel")) && k == 1) {
        int id, *slot;
        if (id_arg(part[0], &id) || !(slot = find(mine, BS_WRITE_JOBS, id))) { reply(fd, reqid, BST_DENIED, NULL); return; }
        if (verb[0] == 'p') { reply_take(fd, reqid, llm_peek(id)); return; }
        if (verb[0] == 'c') { llm_cancel(id); free(llm_take(id)); *slot = 0; reply(fd, reqid, BST_OK, NULL); return; }
        char *r = llm_take(id);
        if (r) *slot = 0;
        if (r) { reply(fd, reqid, BST_OK, r); memset(r, 0, strlen(r)); free(r); }   /* the person's text: not left behind */
        else reply(fd, reqid, BST_OK, NULL);
        return;
    }
    reply(fd, reqid, BST_ERROR, NULL);
}

void brokerspell_handle(int conn, int fd, uint32_t reqid, int op, char *payload, uint32_t len) {
    if (conn < 0 || conn >= BS_CONNS || !brokersrv_conn_system(conn)) { reply(fd, reqid, BST_DENIED, NULL); return; }
    if (op == BOP_SPELL) spell_req(conn, fd, reqid, payload, len);
    else if (op == BOP_WRITING) write_req(conn, fd, reqid, payload, len);
    else reply(fd, reqid, BST_ERROR, NULL);
}

void brokerspell_conn_closed(int conn) {
    if (conn < 0 || conn >= BS_CONNS) return;
    for (int i = 0; i < BS_SPELL_JOBS; i++) if (own[conn].spell[i]) { free(spell_take(own[conn].spell[i])); own[conn].spell[i] = 0; }
    for (int i = 0; i < BS_WRITE_JOBS; i++) if (own[conn].write[i]) {
        llm_cancel(own[conn].write[i]);
        free(llm_take(own[conn].write[i]));
        own[conn].write[i] = 0;
    }
}
