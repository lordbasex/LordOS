/* secstrength.c — see secstrength.h. */
#include "secstrength.h"
#include "secfield.h"
#include "secuse.h"
#include "../sec/json.h"
#include "../vault/vclient.h"

#include <stdlib.h>
#include <string.h>

#define STRENGTH_MS 800         /* lord-vault answers in a moment; never the main loop's for longer */

static struct { int ok, score, bits, common; } got;

static int ask(const char *text, size_t bytes) {
    char j[SECUSE_MAX];
    got.ok = 0;
    if (!bytes) return 0;
    int n = secuse_strength(j, sizeof j, text, bytes);
    char *rep = NULL;
    size_t rl = 0;
    if (n > 0 && !vc_request_wait(j, (size_t)n, &rep, &rl, STRENGTH_MS) && rep) {
        JDoc d;
        if (!json_parse(rep, rl, &d, NULL, 0)) {                 /* numbers only: nothing of the text is in the answer */
            if (json_bool(d.root, "ok", 0)) {
                got.ok = 1;
                got.score = (int)json_num(d.root, "score", 0);
                got.bits = (int)json_num(d.root, "bits", 0);
                got.common = json_bool(d.root, "common", 0);
            }
            json_free(&d);
        }
    }
    explicit_bzero(j, sizeof j);
    free(rep);
    return got.ok;
}

static int out(int r, int *score, int *bits, int *common) {
    if (r != 1 || !got.ok) return -1;
    if (score) *score = got.score < 0 ? 0 : got.score > 4 ? 4 : got.score;
    if (bits) *bits = got.bits < 0 ? 0 : got.bits > 100000 ? 100000 : got.bits;
    if (common) *common = !!got.common;
    return 0;
}
int secstrength(int handle, int *score, int *bits, int *common) { return out(secfield_check(handle, ask), score, bits, common); }
int secstrength_as(int owner, int handle, int *score, int *bits, int *common) { return out(secfield_check_as(owner, handle, ask), score, bits, common); }
