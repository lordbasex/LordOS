/* pkexecargs.c — see pkexecargs.h. */
#include "pkexecargs.h"

#include <string.h>

int pkx_internal_disabled(int argc, char *const argv[]) {
    if (!argv || argc < 2) return 0;            /* argc 0 too: pkexec refuses to run then (CVE-2021-4034) */
    for (int i = 1; i < argc && argv[i]; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "--disable-internal-agent")) return 1;
        if (!strcmp(a, "--user") || !strcmp(a, "-u")) { i++; continue; }   /* its value is never an option */
        if (!strcmp(a, "--help") || !strcmp(a, "--version") || !strcmp(a, "--keep-cwd")) continue;
        return 0;                               /* the program: what follows is its own */
    }
    return 0;
}

int pkx_use_agent(int has_tty, int internal_disabled) { return !has_tty || internal_disabled; }
