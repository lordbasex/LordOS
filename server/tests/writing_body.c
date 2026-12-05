/* writing_body.c — the request lord-server makes for one writing action (llm/writing.c wr_request), printed, for
 * tests/mail_label_eval.mjs: the evaluation with a real model asks the engine exactly what the product asks.
 *   build/writing-body ACTION [TARGET] < text   → the request's body; exit 1 when the request is refused. A test tool. */
#include "../src/llm/writing.h"

#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv) {
    if (argc < 2) return 2;
    static char in[LLM_WRITE_MAX + 2];
    size_t n = fread(in, 1, sizeof in - 1, stdin);
    in[n] = 0;
    char *b = wr_request(wr_action(argv[1]), argc > 2 ? argv[2] : "", in, "0123456789abcdef");
    if (!b) return 1;
    fputs(b, stdout);
    free(b);
    return 0;
}
