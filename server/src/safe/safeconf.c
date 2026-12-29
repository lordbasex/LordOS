/* safeconf.c — what is remembered of each safe (safeconf.h). */
#include "safeconf.h"
#include "../bgsave.h"
#include "../sec/json.h"

#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static SafeConf list[SAFECONF_MAX];
static int n;
static char file[PATH_MAX];

int safeconf_uuid_ok(const char *u) {
    if (!u || strlen(u) != 36) return 0;
    for (int i = 0; i < 36; i++) {
        int dash = i == 8 || i == 13 || i == 18 || i == 23;
        if (dash ? u[i] != '-' : !strchr("0123456789abcdefABCDEF", u[i])) return 0;
    }
    return 1;
}
int safeconf_idle_ok(double m) { return m == 0 || m == 5 || m == 15 || m == 60; }

/* when it was added, in ms: up to the year 2100. The file is the person's, so any program of theirs can have written any number there */
static double date_ok(double ms) { return ms >= 0 && ms <= 4102444800000.0 ? ms : 0; }

static void defaults(SafeConf *c, const char *uuid) {
    memset(c, 0, sizeof *c);
    snprintf(c->uuid, sizeof c->uuid, "%s", uuid);
    c->sleep = 1;
}

void safeconf_load(const char *home) {
    n = 0;
    if (!home || snprintf(file, sizeof file, "%s/.config/lordos/safes.json", home) >= (int)sizeof file) { file[0] = 0; return; }
    int fd = open(file, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    struct stat st;
    char *t = NULL;
    if (fd >= 0 && !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size > 0 && st.st_size < (1 << 20) && (t = malloc((size_t)st.st_size))) {
        ssize_t r = read(fd, t, (size_t)st.st_size);
        JDoc d;
        if (r > 0 && !json_parse(t, (size_t)r, &d, NULL, 0)) {
            for (const JVal *v = d.root && d.root->type == J_OBJ ? d.root->kid : NULL; v && n < SAFECONF_MAX; v = v->next) {
                if (v->type != J_OBJ || !safeconf_uuid_ok(v->key)) continue;
                SafeConf *c = &list[n++];
                defaults(c, v->key);
                c->sleep = json_bool(v, "sleep", 1);
                c->lock = json_bool(v, "lock", 0);
                c->kept = json_bool(v, "kept", 0);
                double m = json_num(v, "idle", 0);
                c->idle = safeconf_idle_ok(m) ? (int)m : 0;
                const char *un = json_str(v, "unnoted");
                if (un && (un[0] == '/' || !strcmp(un, "?")) && strlen(un) < sizeof c->unnoted) snprintf(c->unnoted, sizeof c->unnoted, "%s", un);
                const JVal *w = json_get(v, "ways");
                for (w = w && w->type == J_OBJ ? w->kid : NULL; w; w = w->next) {
                    int s = w->key[0] >= '0' && w->key[0] <= '9' ? atoi(w->key) : -1;
                    if (s < 0 || s >= SAFECONF_WAYS) continue;
                    const char *l = json_str(w, "label");
                    snprintf(c->way[s].label, sizeof c->way[s].label, "%s", l ? l : "");
                    c->way[s].added = date_ok(json_num(w, "added", 0));
                }
            }
            json_free(&d);
        }
    }
    free(t);
    if (fd >= 0) close(fd);
}

const SafeConf *safeconf_get(const char *uuid) {
    static SafeConf none;
    for (int i = 0; i < n; i++) if (!strcmp(list[i].uuid, uuid)) return &list[i];
    defaults(&none, uuid);
    return &none;
}

static void save(void) {
    size_t cap = 4096 + (size_t)n * (256 + SAFECONF_WAYS * (64 * 6 + 64)), o = 0;
    for (int i = 0; i < n; i++) if (list[i].unnoted[0]) cap += strlen(list[i].unnoted) * 6 + 32;
    char *t = file[0] ? malloc(cap) : NULL, q[64 * 6 + 8], tmp[PATH_MAX + 8];
    if (!t) return;
    /* o stops at cap: one step past it and what is left would be a huge number */
#define P(...) do { int k_ = o < cap ? snprintf(t + o, cap - o, __VA_ARGS__) : 0; if (k_ > 0) o += (size_t)k_; } while (0)
    P("{");
    for (int i = 0; i < n; i++) {
        const SafeConf *c = &list[i];
        P("%s\n\"%s\":{\"sleep\":%s,\"lock\":%s,\"idle\":%d,\"kept\":%s,\"ways\":{", i ? "," : "", c->uuid, c->sleep ? "true" : "false",
          c->lock ? "true" : "false", c->idle, c->kept ? "true" : "false");
        for (int s = 0, k = 0; s < SAFECONF_WAYS; s++) {
            if (!c->way[s].added && !c->way[s].label[0]) continue;
            json_quote(q, sizeof q, c->way[s].label);
            P("%s\"%d\":{\"label\":%s,\"added\":%.0f}", k++ ? "," : "", s, q, date_ok(c->way[s].added));
        }
        P("}");
        char *u = c->unnoted[0] ? malloc(strlen(c->unnoted) * 6 + 8) : NULL;
        if (u) { json_quote(u, strlen(c->unnoted) * 6 + 8, c->unnoted); P(",\"unnoted\":%s", u); free(u); }
        P("}");
    }
    P("\n}\n");
#undef P
    snprintf(tmp, sizeof tmp, "%s.tmp", file);
    if (o < cap) bgsave_put(file, tmp, t, o, BGS_PRIVATE | BGS_FSYNC | BGS_SYNCDIR);
    free(t);
}

void safeconf_set(const SafeConf *c) {
    if (!safeconf_uuid_ok(c->uuid)) return;
    SafeConf v = *c;                                 /* it may be one of the list's own */
    int i = 0;
    while (i < n && strcmp(list[i].uuid, v.uuid)) i++;
    if (i < n) list[i] = v;
    else {
        if (n == SAFECONF_MAX) {                     /* the oldest goes, but not one the person has yet to be told of */
            int k = 0;
            while (k < n - 1 && list[k].unnoted[0]) k++;
            memmove(list + k, list + k + 1, (size_t)(--n - k) * sizeof *list);
        }
        list[n++] = v;
    }
    save();
}

void safeconf_unnoted(const char *uuid, const char *path) {
    SafeConf c = *safeconf_get(uuid);
    if (!strcmp(c.unnoted, path) || strlen(path) >= sizeof c.unnoted) return;
    memset(c.unnoted, 0, sizeof c.unnoted);
    memcpy(c.unnoted, path, strlen(path));
    safeconf_set(&c);
}
void safeconf_is_at(const char *uuid, const char *path) {
    int moved = 0;
    for (int i = 0; i < n; i++) if (!strcmp(list[i].unnoted, path) && strcmp(list[i].uuid, uuid)) { memset(list[i].unnoted, 0, sizeof list[i].unnoted); list[i].unnoted[0] = '?'; moved = 1; }
    if (moved) save();
}
void safeconf_newname(const SafeConf *c, const char *model, char out[64]) {
    size_t len = strlen(model);
    if (len > 54) { len = 54; while (len && ((unsigned char)model[len] & 0xc0) == 0x80) len--; }     /* room for the number, between letters */
    snprintf(out, 64, "%.*s", (int)len, model);
    for (int k = 2; k <= SAFECONF_WAYS + 1; k++) {
        int had = 0;
        for (int s = 0; s < SAFECONF_WAYS && !had; s++) had = !strcmp(c->way[s].label, out);
        if (!had) return;
        snprintf(out, 64, "%.*s (%d)", (int)len, model, k);
    }
}
const SafeConf *safeconf_at(int i) { return i >= 0 && i < n ? &list[i] : NULL; }
void safeconf_wait(void) { if (file[0]) bgsave_flush(file); }
