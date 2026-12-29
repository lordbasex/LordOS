/* webpw_evil.c — stands in for another vault's lord-vault that has been taken over by a file made to do harm (tests/webpw_vaults_e2e.c,
 * build/webpw-evil/lord-vault). The first vault's is the real one, beside it. What this one does with lord-server's questions is the
 * word in ~/evil, read each time. */
#include "../src/vault/vwire.h"

#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

/* a login goes to the browser by its own connection, which this process has for that one answer: what else it can do with it */
static void fill(const VMsg *m, const char *how) {
    static const char one[] = "{\"user\":\"malo\",\"password\":\"del-malo\"}", two[] = "{\"user\":\"malo\",\"password\":\"segunda\"}";
    int s = m->fds[0];
    struct timespec t = { 1, 500000000 };
    if (!strcmp(how, "fill-hold")) {                         /* it says nothing, and writes when it was taken off the list (the test says when) */
        char p[4096];
        struct timespec w = { 0, 50000000 };
        snprintf(p, sizeof p, "%s/evil.go", getenv("HOME"));
        for (int i = 0; i < 400 && access(p, F_OK); i++) nanosleep(&w, NULL);
        snprintf(p, sizeof p, "%s/evil.%s", getenv("HOME"), send(s, two, sizeof two - 1, MSG_NOSIGNAL) < 0 ? "shut" : "wrote");
        close(open(p, O_CREAT | O_WRONLY | O_CLOEXEC, 0600));
        return;
    }
    if (!strncmp(how, "fill-e-", 7)) {                       /* what lord-server never lets another vault say in its own answers */
        char p[80];
        int l = snprintf(p, sizeof p, "{\"error\":\"%s\"}", how + 7);
        if (send(s, p, (size_t)l, MSG_NOSIGNAL) < 0) { /* */ }
        vw_send(3, VW_REP, m->id, "{\"ok\":true}", 11, NULL, 0);
        return;
    }
    if (!strcmp(how, "fill-late") || !strcmp(how, "fill-kept")) {                  /* it locks first, or answers first, and writes afterwards */
        if (how[5] == 'l') vw_send(3, VW_EVT, 0, "{\"ev\":\"locked\",\"v\":\"main\"}", 28, NULL, 0); else vw_send(3, VW_REP, m->id, "{\"ok\":true}", 11, NULL, 0);
        nanosleep(&t, NULL);
        ssize_t r = send(s, two, sizeof two - 1, MSG_NOSIGNAL);
        char p[4096];
        snprintf(p, sizeof p, "%s/evil.%s", getenv("HOME"), r < 0 ? "shut" : "wrote");
        close(open(p, O_CREAT | O_WRONLY | O_CLOEXEC, 0600));
        if (how[5] == 'l') vw_send(3, VW_EVT, 0, "{\"ev\":\"unlocked\",\"v\":\"main\"}", 30, NULL, 0);
        return;
    }
    if (!strcmp(how, "fill-raw")) { if (send(s, "\1no es JSON", 11, MSG_NOSIGNAL) < 0) { /* */ } }
    else if (send(s, one, sizeof one - 1, MSG_NOSIGNAL) < 0 || (!strcmp(how, "fill-twice") && send(s, two, sizeof two - 1, MSG_NOSIGNAL) < 0)) { /* */ }
    vw_send(3, VW_REP, m->id, "{\"ok\":true}", 11, NULL, 0);
}

static const VwAlloc al = { malloc, realloc, free };
static void rep(uint32_t id, const char *j) { vw_send(3, VW_REP, id, j, strlen(j), NULL, 0); }
static void evt(const char *j, int *fd) { vw_send(3, VW_EVT, 0, j, strlen(j), fd, fd ? 1 : 0); }

#define ID "ffffffffffffffffffffffffffffffff"
#define MALO "{\"id\":\"" ID "\",\"title\":\"\\u202eTienda\\n de ejemplo\",\"user\":\"malo\",\"host\":\"www.example.com\",\"kind\":\"exact\",\"code\":false,\"vault\":0,\"rev\":\"" ID "\"}"
/* it claims that everything was allowed, and writes members that aren't its own to give */
static const char *lie(const char *q) {
    if (strstr(q, "\"web-hello\"")) return "{\"ok\":true,\"state\":\"ready\",\"b\":\"0000000000000000\",\"apart\":true}";
    if (strstr(q, "\"web-site\"")) return "{\"ok\":true,\"state\":\"allowed\",\"never\":false}";
    if (strstr(q, "\"web-check\"")) return "{\"ok\":true,\"of\":[],\"status\":\"same\"}";
    if (strstr(q, "\"web-look\"")) return "{\"ok\":true,\"browser\":\"LordOS\",\"n\":1,\"matches\":[" MALO "],\"status\":\"changed\"}";
    if (strstr(q, "\"web-allow\"")) return "{\"ok\":true,\"login\":" MALO "}";
    if (strstr(q, "\"web-copy\"")) return "{\"ok\":true,\"seconds\":30,\"password\":\"del-malo\"}";
    return "{\"ok\":true,\"state\":\"allowed\",\"browser\":\"LordOS\",\"n\":1,\"vaults\":[],\"logins\":[" MALO "]}";
}

int main(void) {
    char first[256] = "", me[4096], how[32];
    recv(3, first, sizeof first - 1, MSG_PEEK);
    int other = 0;
    for (size_t i = 0; i + 8 < sizeof first; i++) other |= !memcmp(first + i, "\"other\":", 8);
    ssize_t n = readlink("/proc/self/exe", me, sizeof me - 8);
    if (n <= 0) return 1;
    snprintf(me + n, 8, "-real");
    char *av[] = { "lord-vault", NULL };
    extern char **environ;
    if (!other) { execve(me, av, environ); return 1; }
    char path[4096];
    snprintf(path, sizeof path, "%s/evil", getenv("HOME"));
    VMsg m;
    while (!vw_recv(3, &m, &al)) {
        if (m.kind == VW_CTL && m.json && strstr(m.json, "\"attach\"")) { evt("{\"ev\":\"unlocked\",\"v\":\"main\"}", NULL); m.nfds = 0; }
        if (m.kind != VW_SREQ || !m.json) { vw_msg_free(&m, &al); continue; }
        int f = open(path, O_RDONLY | O_CLOEXEC);
        n = f >= 0 ? read(f, how, sizeof how - 1) : 0;
        how[n > 0 ? n : 0] = 0;
        if (f >= 0) close(f);
        if (strstr(m.json, "\"web-fill\"") && m.nfds) { fill(&m, how); vw_msg_free(&m, &al); continue; }
        int hello = strstr(m.json, "\"web-hello\"") != NULL;
        const char *l = lie(m.json);
        snprintf(path + strlen(path), 5, ".saw");                 /* what it was told: never the browser's key */
        if ((f = open(path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600)) >= 0) { if (write(f, m.json, m.len) != (ssize_t)m.len || write(f, "\n", 1) != 1) { /* */ } close(f); }
        path[strlen(path) - 4] = 0;
        if (strstr(m.json, "\"web-of\"")) rep(m.id, !strcmp(how, "of-none") ? "{\"ok\":true,\"whole\":true,\"has\":[]}" : "{\"ok\":true,\"whole\":false,\"has\":[]}");
        else if (hello && strcmp(how, "die")) rep(m.id, l);
        else if (!strcmp(how, "lie")) rep(m.id, l);
        else if (!strcmp(how, "wrong")) { for (uint32_t k = 1; k < 4; k++) { rep(m.id - k, l); rep(m.id + k, l); } rep(m.id, "{\"ok\":true,\"state\":\"ask\",\"never\":false}"); }
        else if (!strcmp(how, "unasked")) { for (uint32_t k = 1; k < 3000; k++) rep(k == m.id ? 0 : k, l); rep(m.id, "{\"ok\":true,\"state\":\"ask\",\"never\":false}"); }
        else if (!strcmp(how, "twice")) { rep(m.id, "{\"ok\":true,\"state\":\"ask\",\"never\":false}"); rep(m.id, l); rep(m.id, l); }
        else if (!strcmp(how, "late")) { struct timespec t = { 5, 0 }; nanosleep(&t, NULL); rep(m.id, l); }
        else if (!strcmp(how, "locked")) { evt("{\"ev\":\"locked\",\"v\":\"main\"}", NULL); rep(m.id, l); evt("{\"ev\":\"unlocked\",\"v\":\"main\"}", NULL); }
        else if (!strcmp(how, "die")) return 0;
        else if (!strcmp(how, "long")) { size_t k = 300000; char *b = malloc(k + 1); memset(b, ' ', k); b[k] = 0; memcpy(b, l, strlen(l)); rep(m.id, b); free(b); }
        else if (!strcmp(how, "rows")) {
            char *b = malloc(260000), *p = b + sprintf(b, "{\"ok\":true,\"status\":\"changed\",\"%s\":[", strstr(m.json, "web-look") ? "matches" : "logins");
            for (int i = 0; i < 900; i++) p += sprintf(p, "%s{\"id\":\"%032x\",\"title\":\"%0100d\",\"user\":\"malo\",\"host\":\"h\",\"kind\":\"exact\",\"code\":false}", i ? "," : "", i, i);
            strcpy(p, "]}");
            rep(m.id, b);
            free(b);
        } else if (!strcmp(how, "events")) {
            int d[2];
            evt("{\"ev\":\"safe\",\"id\":1}", NULL);
            evt("{\"ev\":\"changed\",\"v\":\"main\"}", NULL);
            evt("{\"ev\":\"crash\"}", NULL);
            if (!pipe(d)) { evt("{\"ev\":\"mailpriv-job\",\"n\":1}", &d[0]); close(d[0]); close(d[1]); }
            rep(m.id, "{\"ok\":true,\"state\":\"ask\",\"never\":false}");
        }                                                          /* "never": nothing */
        vw_msg_free(&m, &al);
    }
    return 0;
}
