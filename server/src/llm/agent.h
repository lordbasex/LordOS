/* agent.h — the model job behind Alma as a Hands client (approved by the maintainer on 2026-12-03; docs/HANDS.md "Alma
 * as a client", AGENTS.md "Alma as a Hands client").
 *
 * The only job in which the model reads a free order of the person's. Everything else of the request is fixed here:
 * the system text, the answer's JSON schema (one object: a tool of the closed set with its arguments, or `done`), the
 * parameters. Of the conversation only the last LLM_AGENT_TURNS exchanges are sent again; what a tool returned is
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

/* one earlier exchange: what the model answered (said), and what came of it: a tool's result (data, fenced here) or one
 * closed line (got: "refused: <word>", "invalid: <word>", "refused: the person said no"). Exactly one of data and got. */
typedef struct { const char *said, *got, *data; } LlmTurn;

/* 1 for a line `got` may be */
int llm_agent_got_ok(const char *got);
/* the fixed system text and the answer's schema: with the acting tools (acts 1) or only the looking ones (Alma at
 * `readonly`) */
const char *llm_agent_system(int acts);
const char *llm_agent_schema(int acts);
/* the whole request for the engine (malloc'd), or NULL when the order or a turn is not what it must be. nonce: 8 to 32
 * characters of [0-9a-f] */
char *llm_agent_body(const char *order, const LlmTurn *turns, int nturns, int acts, const char *nonce);

#endif
