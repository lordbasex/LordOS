/* unsubgate.c — one connection for a one-click unsubscribe the person asked for (unsubgate.h). */
#include "unsubgate.h"
#include "unsub.h"
#include "../sec/json.h"

#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#define GRANT_S 60
#define GRANTS 8

typedef struct { char host[UNSUB_HOST_MAX + 2]; time_t until; } Grant;
static Grant grants[GRANTS];
static pthread_mutex_t gmu = PTHREAD_MUTEX_INITIALIZER;

int unsub_gate(const char *json, size_t len, int agent_input, const char **code) {
    *code = NULL;
    JDoc d;
    if (!json || json_parse(json, len, &d, NULL, 0)) return 0;          /* lord-maild refuses it */
    const char *op = json_str(d.root, "op"), *mode = json_str(d.root, "mode"), *host = json_str(d.root, "host");
    int r = 0;
    if (op && !strcmp(op, "unsubscribe") && mode && !strcmp(mode, "post")) {
        if (agent_input) { *code = "hands"; r = 1; }
        else if (!host || !unsub_host_ok(host)) { *code = "bad"; r = 1; }
        else {
            time_t now = time(NULL);
            pthread_mutex_lock(&gmu);
            int slot = 0;
            for (int i = 0; i < GRANTS; i++) if (!grants[i].host[0] || grants[i].until < now) { slot = i; break; }
            snprintf(grants[slot].host, sizeof grants[slot].host, "%s", host);
            grants[slot].until = now + GRANT_S;
            pthread_mutex_unlock(&gmu);
        }
    }
    json_free(&d);
    return r;
}

int unsub_take_grant(const char *host, int port) {
    if (port != 443 || !host) return 0;
    time_t now = time(NULL);
    int ok = 0;
    pthread_mutex_lock(&gmu);
    for (int i = 0; i < GRANTS && !ok; i++)
        if (grants[i].host[0] && grants[i].until >= now && !strcasecmp(grants[i].host, host)) { grants[i].host[0] = 0; ok = 1; }
    pthread_mutex_unlock(&gmu);
    return ok;
}
