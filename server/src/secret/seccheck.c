/* seccheck.c — see seccheck.h. */
#include "seccheck.h"

#include <string.h>

int seccheck_hex64(const char *text, size_t bytes) {
    size_t n = 0;
    if (!text) return 0;
    for (size_t i = 0; i < bytes; i++) {
        char c = text[i];
        if (c == ' ' || c == '-') continue;
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) return 0;
        if (++n > 64) return 0;
    }
    return n == 64;
}

SecCheck seccheck_rule(const char *name) {
    static const struct { const char *name; SecCheck fn; } rules[] = {
        { "hex64", seccheck_hex64 },
    };
    if (!name) return NULL;
    for (size_t i = 0; i < sizeof rules / sizeof rules[0]; i++) if (!strcmp(name, rules[i].name)) return rules[i].fn;
    return NULL;
}
