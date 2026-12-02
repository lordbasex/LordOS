/* handsapp.h — what an app may tell Hands' events bus (docs/HANDS.md "App events"; step 5 of the Hands plan, approved by
 * the maintainer on 2026-12-01).
 *
 * An app says what happened in it ("a sync finished", "3 messages moved") so an agent reads that instead of guessing it
 * from a screenshot. What it may say is closed, per app, in this file's table (handsapp.c APPS):
 *
 *   - the source is never the app's to choose: an isolated system app's is its connection's verified id (the broker verb
 *     BOP_HANDS_EVENT, sec/broker.h), the shell's own apps name theirs through lord.hands.appEvent (the desktop's own signed
 *     code; a community theme's restricted lord has no lord.hands);
 *   - the kind must be one of that app's kinds;
 *   - a detail is "key=value,key=value": each key one of that kind's, each value a number within the key's bound or one
 *     of the key's closed words. Nothing else fits: no sender, subject, address, text, file or folder name can be said.
 *     handsev_emit's alphabet stays the last check, not the only one;
 *   - who caused it: a kind that reports a change has the key `by`. The app may say `person`, `rule` or `lumo` (from its
 *     real code path; nothing when it can't tell). `hands` is lord-server's own: when an AI agent's input is the last
 *     input (`agent`, the caller's hands_agent_owns_input) "by=person" is recorded as "by=hands" and a missing one is
 *     added; an app that says `hands` itself is refused. It is told at the moment the event is, so a change the person
 *     began and that ends after the agent's next input is stamped `hands`;
 *   - at most HANDSAPP_RATE events a second per app (HANDSAPP_BURST at once); more are dropped;
 *   - while Hands isn't recording (handsev_enabled) an event is dropped before anything else is looked at.
 *
 * Adding an app or a kind is a change to this table, reviewed like any security rule (AGENTS.md): only what the app
 * already shows an agent in its tree, never anything of a person-only surface. */
#pragma once
#include <stddef.h>

#define HANDSAPP_RATE   20.0
#define HANDSAPP_BURST  40.0
#define HANDSAPP_MSG    160     /* a request's bytes at most: "kind" or "kind detail" */
#define HANDSAPP_PAIRS  4       /* keys in one detail at most */

enum { HANDSAPP_BROKER = 1,     /* an isolated system app, through the broker */
       HANDSAPP_SHELL = 2 };    /* an app in the desktop's own process, through lord.hands.appEvent */

enum { HANDSAPP_OK = 0, HANDSAPP_OFF = 1, HANDSAPP_REFUSED = -1, HANDSAPP_LIMITED = -2 };

/* the table only: 0 when `app` (reached through `where`) may say `kind` with `detail` (NULL or "": none), -1 otherwise */
int handsapp_check(int where, const char *app, const char *kind, const char *detail);
/* one event of `app`: HANDSAPP_OK recorded, HANDSAPP_OFF Hands isn't recording, HANDSAPP_REFUSED not in the table,
 * HANDSAPP_LIMITED too many. agent: an AI agent's input is the last input (the `by` stamp). now_ms: a monotonic clock */
int handsapp_emit(int where, const char *app, const char *kind, const char *detail, int agent, double now_ms);
/* the broker's message: "kind" or "kind detail", len bytes (no NUL needed). The same results */
int handsapp_message(int where, const char *app, const char *msg, size_t len, int agent, double now_ms);
/* docs and tests: the table as text, one line per kind: "<app> <kind> <key>:<n max|a|b|c> …" (malloc'd, the caller frees) */
char *handsapp_table(void);
/* tests: every bucket full again */
void handsapp_reset(void);
