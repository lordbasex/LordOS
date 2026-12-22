/* progline.h — which progress lines of a package job are worth sending (pkg.c progress). Each one crosses to
 * lord-server and wakes its main loop; until 0.8.10.3 every step of the index (hundreds) and of dpkg sent its own, and
 * the Store drew itself again for each (#498). A new phase, its first line and its end always go. */
#ifndef LORD_PROGLINE_H
#define LORD_PROGLINE_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define PROGRESS_MS 200

typedef struct { char phase[24]; long long at; int any; } ProgLine;

static inline int progline_due(ProgLine *p, const char *phase, uint64_t done, uint64_t total, long long now_ms) {
    if (p->any && !strcmp(p->phase, phase) && done < total && now_ms >= p->at && now_ms - p->at < PROGRESS_MS) return 0;
    p->any = 1;
    p->at = now_ms;
    snprintf(p->phase, sizeof p->phase, "%s", phase);
    return 1;
}

#endif
