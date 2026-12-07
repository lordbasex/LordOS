/* agent.h — the model job behind Alma as a Hands client (approved by the maintainer on 2026-12-03; docs/HANDS.md "Alma
 * as a client", AGENTS.md "Alma as a Hands client").
 *
 * The only job in which the model reads a free order of the person's. Everything else of the request is fixed here:
 * the system text, the answer's JSON schema (one object: a tool of the closed set with its arguments, or `done`), the
 * parameters; what else the shell gives with a job is a closed context (LlmAgentCtx). Of the conversation only the last LLM_AGENT_TURNS exchanges are sent again; what a tool returned is
 * fenced as data between <<<DATA nonce and >>> nonce (a nonce made per job, the closing mark broken inside the text) and
 * cut; a refusal is one closed line. The model's answer is never executed here or anywhere: the shell's strict reader
 * (sdk/almahandsmodel.js parseStep) takes it or drops it, and a step it names goes through hands.c as any agent's. */
#ifndef LORD_LLM_AGENT_H
#define LORD_LLM_AGENT_H

#include <stddef.h>

#define LLM_AGENT_ORDER_CHARS 1000      /* characters of the person's order */
#define LLM_AGENT_ORDER_BYTES 4000
#define LLM_AGENT_TURNS       4         /* earlier exchanges sent again */
#define LLM_AGENT_SAID_MAX    800       /* bytes of a step the model wrote before, as one line of JSON */
#define LLM_AGENT_DATA_CHARS  2400      /* characters of the newest tool result the model reads */
#define LLM_AGENT_OLD_CHARS   900       /* and of each older one: the engine's context is 4096 tokens */
#define LLM_AGENT_DATA_BYTES  (LLM_AGENT_DATA_CHARS * 4)
#define LLM_AGENT_TOKENS      512       /* the answer's */
#define LLM_AGENT_APPS        64        /* apps the launcher lists, given with the job */
#define LLM_AGENT_APP_NAME    96        /* bytes of an app's name */
#define LLM_AGENT_GUIDE       12        /* lines of the apps' own notes given with the job */
#define LLM_AGENT_GUIDE_LINE  400       /* bytes of one (a line names controls in the desktop's language) */
#define LLM_AGENT_REFS        160       /* refs of the kept results the answer may name */
#define LLM_AGENT_EX          5         /* the examples' sentences, in the desktop's language */
#define LLM_AGENT_EX_LINE     200       /* bytes of one */
#define LLM_AGENT_ASK_CHARS   200       /* characters of a question the model ends an order with (the schema's maxLength) */
#define LLM_AGENT_ASK_BYTES   800

/* one earlier exchange: what the model answered (said), and what came of it: a tool's result (data, fenced here) or one
 * closed line (got: "refused: <word>", "invalid: <word>", "refused: the person said no"). Exactly one of data and got. */
typedef struct { const char *said, *got, *data; } LlmTurn;

/* (2026-12-04) What the shell gives with a job besides the order and the exchanges, each checked here: the desktop's
 * language (a locale code of assets/locales; any other, or none, reads as "the language of the order"), the apps the
 * launcher lists (id and name: the model is told them, and `open_app` is held to those ids by the schema) and at most
 * LLM_AGENT_GUIDE one-line notes from the apps' own declared skills (sdk/almaskills.js). NULL: none of it, and the
 * schema is the tools' own. With a context the schema also holds `click` and `set_value` to the refs found in the kept
 * results (none: those two tools are not offered), and the newest result is followed by the order again.
 * fresh: the newest result already shows the window in front as it is now (the shell read it itself after the step), so
 * `windows`, `read_window` and `events` are not offered for this answer: a small model asked again and again for the
 * list it had just been given.
 * look: the order is a question (the shell's reading of it): no acting tool is named or offered for this job, whatever
 * Alma's level. It can only lower what the level allows.
 * ex: the five sentences the fixed text's examples hold (the reason of an act, the answer when done, when no app has
 * that name, when it cannot be done, the question for a detail the order lacks) in the desktop's language, from LordOS's own translations; each one clean line
 * with no quote, backslash, brace or angle bracket; NULL: English. A small model writes its reasons in the language
 * its examples are in. */
typedef struct { const char *id, *name; } LlmAgentApp;
typedef struct { const char *lang; const LlmAgentApp *apps; int napps; const char *const *guide; int nguide; int fresh; const char *ex[LLM_AGENT_EX]; int look; } LlmAgentCtx;
int llm_agent_ctx_ok(const LlmAgentCtx *ctx);
const char *llm_agent_lang(const char *code);

/* 1 for a line `got` may be */
int llm_agent_got_ok(const char *got);
/* the fixed system text and the answer's schema: with the acting tools (acts 1) or only the looking ones (Alma at
 * `readonly`) */
const char *llm_agent_system(int acts);
const char *llm_agent_schema(int acts);
/* (2026-12-04) `done` has two shapes: {"tool":"done","answer":…} and, where the acting tools are offered and nothing was
 * pressed, typed or set in the exchanges kept, {"tool":"done","ask":"<a question>"}: the order lacks a detail only the
 * person can know and Alma asks for it instead of guessing. 1 when `answer` (the model's whole answer) is exactly that
 * second shape: an object of those two members, the question one clean line of 1 to LLM_AGENT_ASK_CHARS characters with no space at its ends and no control,
 * direction or format character (the shape sdk/almahandsmodel.js parseStep takes). */
int llm_agent_asks(const char *answer);
/* the whole request for the engine (malloc'd), or NULL when the order or a turn is not what it must be. nonce: 8 to 32
 * characters of [0-9a-f] */
char *llm_agent_body(const char *order, const LlmTurn *turns, int nturns, int acts, const char *nonce, const LlmAgentCtx *ctx);

#endif
