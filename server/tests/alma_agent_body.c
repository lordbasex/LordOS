/* alma_agent_body.c — the request lord-server makes for one question of Alma's Hands job (llm/agent.c llm_agent_body),
 * printed, for tests/alma_eval.mjs: the evaluation with a real model asks the engine exactly what the product asks.
 *
 * stdin: one JSON object {"order": text, "acts": true|false, "nonce": hex, "turns": [{"said", "got" | "data"}]} and,
 * for a job with a context (agent.h LlmAgentCtx), any of "lang": code, "apps": [{"id", "name"}], "guide": [line], "fresh": true, "look": true, "examples": [four lines]
 * stdout: the request's body. Exit 1 when the request is refused (a bad order, turn or nonce), 2 on bad input. */
#include "../src/llm/agent.h"
#include "../src/sec/json.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void) {
    size_t cap = 1 << 16, n = 0;
    char *in = malloc(cap);
    if (!in) return 2;
    for (;;) {
        size_t r = fread(in + n, 1, cap - n - 1, stdin);
        n += r;
        if (!r) break;
        if (n + 1 >= cap) {
            char *g = realloc(in, cap *= 2);
            if (!g) return 2;
            in = g;
        }
    }
    in[n] = 0;
    JDoc doc;
    char err[128];
    if (json_parse(in, n, &doc, err, sizeof err)) { fprintf(stderr, "alma-agent-body: %s\n", err); return 2; }
    const JVal *root = doc.root;
    const char *order = json_str(root, "order"), *nonce = json_str(root, "nonce");
    const JVal *ts = json_get(root, "turns");
    LlmTurn turns[LLM_AGENT_TURNS + 1];
    int nt = 0;
    memset(turns, 0, sizeof turns);
    if (ts && ts->type == J_ARR) {
        for (const JVal *t = ts->kid; t; t = t->next) {
            if (nt > LLM_AGENT_TURNS) break;
            turns[nt].said = json_str(t, "said");
            turns[nt].got = json_str(t, "got");
            turns[nt].data = json_str(t, "data");
            nt++;
        }
    }
    static LlmAgentApp apps[LLM_AGENT_APPS + 1];
    static const char *guide[LLM_AGENT_GUIDE + 1];
    LlmAgentCtx ctx = { .lang = json_str(root, "lang"), .apps = apps, .guide = guide, .fresh = json_bool(root, "fresh", 0), .look = json_bool(root, "look", 0) };
    const JVal *as = json_get(root, "apps"), *gs = json_get(root, "guide");
    for (const JVal *a = as && as->type == J_ARR ? as->kid : NULL; a && ctx.napps <= LLM_AGENT_APPS; a = a->next) {
        apps[ctx.napps].id = json_str(a, "id");
        apps[ctx.napps++].name = json_str(a, "name");
    }
    for (const JVal *g = gs && gs->type == J_ARR ? gs->kid : NULL; g && ctx.nguide <= LLM_AGENT_GUIDE; g = g->next)
        guide[ctx.nguide++] = g->type == J_STR ? g->str : NULL;
    const JVal *es = json_get(root, "examples");
    int ne = 0;
    for (const JVal *e = es && es->type == J_ARR ? es->kid : NULL; e && ne < LLM_AGENT_EX; e = e->next) ctx.ex[ne++] = e->type == J_STR ? e->str : NULL;
    int with = ctx.lang || as || gs || es;
    char *body = llm_agent_body(order, turns, nt, json_bool(root, "acts", 1), nonce, with ? &ctx : NULL);
    if (!body) return 1;
    fputs(body, stdout);
    free(body);
    json_free(&doc);
    return 0;
}
