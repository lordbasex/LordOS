/* brokersafe.c — safes for the isolated Passwords app (brokersafe.h; AGENTS.md "2026-12-23, Safes": S5 and "Passwords").
 *
 *   BOP_SAFE   "rows"                 → the list the desktop last published (sdk/safe.js: path, name, where, state)
 *              "ask\0kind\0path"      → "1" the desktop was asked, "0" not. kind: new, open, close, show, ways, closing. path: one of
 *                                       the list's, "" for new
 *   event "safes"                     the list changed
 *
 * Only the system app `passwords`. The desktop draws the sheet and the person does the rest there (sdk/safesheets.jsx SafePrompt).
 * ask is the person's only: refused while an AI agent's input is delivered or owns the input. */
#include "brokersafe.h"
#include "broker.h"
#include "broker_int.h"
#include "json.h"
#include "../hands/hands.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define APP "passwords"

static char *rows;
static size_t rows_n;
static void (*asker)(const char *kind, const char *path);
static struct { char kind[12]; char *path; } want;

void brokersafe_init(void (*ask)(const char *, const char *)) { asker = ask; }

static int served(int conn) { const char *a = brokersrv_conn_app(conn); return a && !strcmp(a, APP) && brokersrv_conn_system(conn); }

static int listed(const char *path) {
    JDoc d;
    int hit = 0;
    if (!rows || json_parse(rows, rows_n, &d, NULL, 0)) return 0;
    for (const JVal *v = d.root->kid; v && !hit; v = v->next) { const char *p = json_str(v, "path"); hit = p && !strcmp(p, path); }
    json_free(&d);
    return hit;
}

int brokersafe_publish(const char *json, size_t n) {
    JDoc d;
    if (n > BROKERSAFE_ROWS_MAX || json_parse(json, n, &d, NULL, 0)) return -1;
    int list = d.root && d.root->type == J_ARR;
    json_free(&d);
    char *c = list ? malloc(n + 1) : NULL;
    if (!c) return -1;
    memcpy(c, json, n);
    c[n] = 0;
    free(rows);
    rows = c;
    rows_n = n;
    for (int i = 0; i < BROKERSRV_CONNS; i++) if (served(i)) brokersrv_conn_event(i, "safes", rows, rows_n);
    return 0;
}

void brokersafe_handle(int conn, int fd, uint32_t reqid, const char *payload, uint32_t len) {
    static const char *const kinds[] = { "new", "open", "close", "show", "ways", "closing", NULL };
    if (!served(conn)) { brokersrv_reply(fd, reqid, BST_DENIED, NULL, 0, -1); return; }
    if (len == 4 && !memcmp(payload, "rows", 4)) { brokersrv_reply(fd, reqid, BST_OK, rows ? rows : "[]", rows ? (uint32_t)rows_n : 2, -1); return; }
    /* "ask", the kind and the path: two NULs, and no more */
    const char *end = payload + len, *k = len > 4 && !memcmp(payload, "ask", 4) ? payload + 4 : NULL;
    const char *z = k ? memchr(k, 0, (size_t)(end - k)) : NULL, *p = z ? z + 1 : NULL;
    int ok = 0;
    if (!p || memchr(p, 0, (size_t)(end - p)) || end - p > 4095) { brokersrv_reply(fd, reqid, BST_ERROR, NULL, 0, -1); return; }
    for (int i = 0; kinds[i]; i++) ok |= !strcmp(k, kinds[i]);
    if (!ok) { brokersrv_reply(fd, reqid, BST_ERROR, NULL, 0, -1); return; }
    if (hands_delivering() || hands_agent_owns_input()) { brokersrv_reply(fd, reqid, BST_DENIED, NULL, 0, -1); return; }
    char *path = malloc((size_t)(end - p) + 1);
    if (path) { memcpy(path, p, (size_t)(end - p)); path[end - p] = 0; }
    int fits = path && !want.path && asker && (!strcmp(k, "new") ? !path[0] : listed(path));
    if (fits) { snprintf(want.kind, sizeof want.kind, "%s", k); want.path = path; } else free(path);
    brokersrv_reply(fd, reqid, BST_OK, fits ? "1" : "0", 1, -1);
}

void brokersafe_tick(void) {
    if (!want.path) return;
    char *p = want.path;
    want.path = NULL;
    asker(want.kind, p);
    free(p);
}
