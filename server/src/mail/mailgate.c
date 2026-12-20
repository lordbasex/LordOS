/* mailgate.c — the grants of Mail's key jobs (mailkeys.h): the pure part, linked into lord-server and the broker's tests.
 * Mail's own request for Send (signed or encrypted), Decrypt or Create Key gives its account one grant per job, for two
 * minutes, used once; an AI agent's input (Hands) gives none and the request is refused. */
#include "mailkeys.h"
#include "../sec/json.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define GRANT_S 120

enum { G_SIGN = MAILKEYS_G_SIGN, G_ENCRYPT = MAILKEYS_G_ENCRYPT, G_DECRYPT = MAILKEYS_G_DECRYPT, G_CREATE = MAILKEYS_G_CREATE };
typedef struct { char acct[40]; int what; time_t until; } Grant;
static Grant grants[16];
static pthread_mutex_t gmu = PTHREAD_MUTEX_INITIALIZER;

static void grant(const char *acct, int what) {
    time_t now = time(NULL);
    pthread_mutex_lock(&gmu);
    for (int bit = 1; bit <= G_CREATE; bit <<= 1) {
        if (!(what & bit)) continue;
        int slot = -1;
        for (int i = 0; i < 16 && slot < 0; i++) if (!grants[i].what || grants[i].until < now) slot = i;
        if (slot < 0) slot = 0;
        snprintf(grants[slot].acct, sizeof grants[slot].acct, "%s", acct);
        grants[slot].what = bit;
        grants[slot].until = now + GRANT_S;
    }
    pthread_mutex_unlock(&gmu);
}

int mailkeys_take_grant(const char *acct, int what) {
    time_t now = time(NULL);
    int ok = 0;
    pthread_mutex_lock(&gmu);
    for (int i = 0; i < 16 && !ok; i++)
        if (grants[i].what == what && grants[i].until >= now && !strcmp(grants[i].acct, acct)) { grants[i].what = 0; ok = 1; }
    pthread_mutex_unlock(&gmu);
    return ok;
}

int mailkeys_acct_ok(const char *a) {
    if (!a || !*a || strlen(a) >= 40) return 0;
    for (const char *p = a; *p; p++) if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == '-' || *p == '_')) return 0;
    return 1;
}

int mail_op_sends(const char *op) {
    return op && (!strcmp(op, "send") || !strcmp(op, "outbox-send-now") || !strcmp(op, "outbox-reschedule") || !strcmp(op, "invite-respond"));
}
int mail_send_gate(const char *json, size_t len, int agent_input) {
    if (!agent_input) return 0;
    JDoc d;
    if (!json || json_parse(json, len, &d, NULL, 0)) return 0;          /* not ours to judge: lord-maild refuses it */
    int r = mail_op_sends(json_str(d.root, "op")) ? -1 : 0;
    json_free(&d);
    return r;
}

/* every request lord-maild's calendar and contacts code (pim.c) takes, by its prefix: all of them carry the mark, so a
 * request added there later is marked without a list here to forget it in */
static int op_notifies(const char *op) {
    static const char *const pre[] = { "ev-", "todo-", "cal-", "book-", "contact-" };
    for (size_t i = 0; op && i < sizeof pre / sizeof pre[0]; i++) if (!strncmp(op, pre[i], strlen(pre[i]))) return 1;
    return 0;
}
/* the requests lord-server marks while an AI agent owns the input: the calendar and contacts ones, and a mail "delete"
 * (lord-maild refuses one that would remove for good: maild.c) */
static int op_marked(const char *op) { return op_notifies(op) || (op && !strcmp(op, "delete")); }
static int has_guests(const JVal *o) {
    const JVal *att = o && o->type == J_OBJ ? json_get(o, "att") : NULL;
    return att && att->type == J_ARR && att->kid;
}
int mail_notify_gate(const char *json, size_t len, int agent_input) {
    JDoc d;
    if (!json || json_parse(json, len, &d, NULL, 0)) return 0;          /* not ours to judge: lord-maild refuses it */
    int r = 0;
    const char *op = json_str(d.root, "op");
    /* "hands" is lord-server's own word on these requests: never the app's, whoever has the input */
    if (op_marked(op) && json_get(d.root, "hands")) r = -1;
    if (op_notifies(op)) {
        if (agent_input && (has_guests(json_get(d.root, "event")) || has_guests(json_get(d.root, "todo")))) r = -1;
    }
    json_free(&d);
    return r;
}
char *mail_agent_mark(const char *json, size_t len, size_t *out_len) {
    static const char mark[] = "{\"hands\":true,";
    JDoc d;
    if (!json || json_parse(json, len, &d, NULL, 0)) return NULL;
    int ours = d.root && d.root->type == J_OBJ && op_marked(json_str(d.root, "op"));
    json_free(&d);
    size_t at = 0;
    while (at < len && (json[at] == ' ' || json[at] == '\t' || json[at] == '\n' || json[at] == '\r')) at++;
    if (!ours || at >= len || json[at] != '{') return NULL;
    size_t ml = sizeof mark - 1, n = ml + (len - at - 1);
    char *out = malloc(n + 1);
    if (!out) return NULL;
    memcpy(out, mark, ml);
    memcpy(out + ml, json + at + 1, len - at - 1);
    out[n] = 0;
    *out_len = n;
    return out;
}

int mailkeys_gate(const char *json, size_t len, int agent_input, const char **code) {
    *code = NULL;
    JDoc d;
    if (!json || json_parse(json, len, &d, NULL, 0)) return 0;          /* not ours to judge: lord-maild refuses it */
    const char *op = json_str(d.root, "op"), *acct = json_str(d.root, "acct");
    int what = 0;
    if (op && !strcmp(op, "send")) {
        const JVal *c = json_get(d.root, "crypto");
        if (c && c->type == J_OBJ) {
            const char *sg = json_str(c, "sign");
            if (sg && (!strcmp(sg, "pgp") || !strcmp(sg, "smime"))) what |= G_SIGN;
            if (json_bool(c, "encrypt", 0)) what |= G_ENCRYPT;
        }
    } else if (op && !strcmp(op, "decrypt")) what = G_DECRYPT;
    else if (op && !strcmp(op, "crypto-create")) what = G_CREATE;
    int r = 0;
    if (what) {
        if (agent_input) { *code = "hands"; r = -1; }
        else if (!mailkeys_acct_ok(acct)) { *code = "sys.badArgument"; r = -1; }
        else grant(acct, what);
    }
    json_free(&d);
    return r;
}

