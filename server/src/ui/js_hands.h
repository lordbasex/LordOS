/* js_hands.h — lord.hands: the shell's side of Hands (see js_hands.c, docs/HANDS.md). */
#ifndef LORD_JS_HANDS_H
#define LORD_JS_HANDS_H

#include "quickjs.h"

void js_hands_register(JSContext *c, JSValue lord);
/* the shell's answer to an agent's call (sdk/hands.jsx __lordHands(op, json)): malloc'd JSON, NULL none */
char *js_hands_call(const char *op, const char *json);
/* an isolated system app's own answer to Hands' question (__lordHandsApp, runtime/app-host.js); malloc'd, or NULL */
char *js_hands_app_call(const char *json);
/* a change for the shell: the clients, a prompt, Stop, a log line (__lordHandsEvent(json)) */
void js_hands_event(const char *json);
/* the root helper's answer to the user-verify lord.hands.confirmPassword sent: 1 when id was that request (the grant's
 * change is applied on a yes; the shell is told only the result's word), 0 not ours */
int  js_hands_admin_reply(int id, const char *kind, const char *text);
/* the account was found to have no password (user-verify said so): nothing can be confirmed in this session */
int  js_hands_no_password(void);
/* asks the root helper, once, whether the account has a password at all (no attempt is counted); main.c at the grant's
 * first load */
void js_hands_probe_password(void);

/* the audit trail's store is open (hands/handsaudit.h) once the session's home is known, its folder closed to lord.fs
 * and the person's "Record what agents type" told to hands.c: main.c before a record, the natives before a read */
void js_hands_audit_ready(void);

/* where a security-state action runs: refused while an AI agent's input set it off (hands.h hands_agent_owns_input) */
#include "../hands/hands.h"
#include "js_err.h"
#define HANDS_GUARD(c) do { if (hands_agent_owns_input()) return js_throw_code((c), "hands.refused", NULL); } while (0)

/* Alma as a Hands client: the model job of the order being served is queued or running (HandsHost.alma_busy) */
int  js_hands_alma_busy(void);
/* (2026-12-04) the result of a model job as lord.sentinela.take hands it on (json: {"ok":true,…,"content":"…"}, not
 * consumed here). When it is the job of Alma's order and its answer is exactly `done` with a question (llm_agent_asks),
 * the order's end is recorded in the audit trail (hands_alma_asked). Nothing of the answer is kept or executed. */
void js_hands_alma_took(int id, const char *json);

#endif
