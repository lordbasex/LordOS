/* brokervaults.c — the person's vaults, for the isolated Passwords app and nobody else (brokervaults.h).
 *
 *   BOP_VAULTS "list"                              → {"max","save","vaults":[{"no","title","color","icon","state","open",…}]}: names of
 *                                                    folders and files as they are shown, never a path; nothing of what is inside
 *              "open\0no"                          → a descriptor: Passwords' channel to that vault's own lord-vault (vclient.c). An error:
 *                                                    "vaults.many" (eight are open), "vaults.missing", "vaults.failed"
 *              "new\0name\0color\0icon"           → the number of a vault that has no file yet, which is in no list until it has one;
 *                                                    "full" (sixteen)
 *              "set\0no\0name\0color\0icon\0typed" → how one looks in the list; its file isn't written
 *              "remove\0no\0versions"             → out of the list, its file as it is ("main", "waiting", "io", "not-found"). versions "1":
 *                                                    the earlier ones LordOS kept, too
 *              "left\0no"                          that channel is closed
 *              "pipe\0from\0to"                    a pipe between two open vaults, for an item the person moves or copies (vault/vmove.h) → its
 *                                                    number; lord-server keeps neither end. "locked": one of them isn't open
 *              "lock"                              all of them are locked
 *              "same\0to"                          a place the person chose (vault/vplace.h): the number of the listed vault whose file it is, or -1
 *              "copy-of\0no"                       the listed vault the one being added turned out to be a copy of, or -1
 *              "bring\0folder"                     the file they chose just now, refused for being loose in the home, moved as it is to that
 *                                                    folder of it → a place, as BOP_VAULT_PLACE's
 *              "links"                             the browsers that are linked, each with the vault it uses (webpw/webpw.h webpw_links); an
 *                                                    error when they can't be read
 *              "unlink\0id"                        that one gets nothing from now on, with its vault locked too. OK once it is written
 *              "rename\0id\0name"                 what it is called
 *   event "links"                                  they changed
 *   event "vaults"                                 the list changed; it carries it
 *
 * The first vault (0) keeps the channel Passwords is started with. Only the system app `passwords`, and never on an AI agent's input
 * ("left" is no request for anything). What a vault holds doesn't go through here. */
#include "brokervaults.h"
#include "broker.h"
#include "broker_int.h"
#include "../vault/vclient.h"
#include "../vault/vplace.h"
#include "../webpw/webpw.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define APP "passwords"
#define JSON_MAX 8192

static struct { unsigned no, tag; } held[BROKERSRV_CONNS][VC_OPEN_MAX];
static atomic_int changed;
static int links_new;

static int served(int conn) { const char *a = brokersrv_conn_app(conn); return conn >= 0 && conn < BROKERSRV_CONNS && a && !strcmp(a, APP) && brokersrv_conn_system(conn); }
static void hook(void) { changed = 1; }                      /* from any thread */
void brokervaults_links(void) { links_new = 1; }

static int place_of(int conn, unsigned no) { for (int i = 0; no && i < VC_OPEN_MAX; i++) if (held[conn][i].no == no) return i; return -1; }
static void left(int conn, unsigned no) {
    int i = place_of(conn, no);
    if (i < 0) return;
    unsigned tag = held[conn][i].tag;
    held[conn][i].no = held[conn][i].tag = 0;
    vc_app_left(no, tag);
}

int brokervaults_has(int conn, unsigned no, unsigned *tag) {
    int i = conn >= 0 && conn < BROKERSRV_CONNS ? place_of(conn, no) : -1;
    if (i >= 0 && tag) *tag = held[conn][i].tag;
    return i >= 0;
}
void brokervaults_conn_closed(int conn) { for (int i = 0; conn >= 0 && conn < BROKERSRV_CONNS && i < VC_OPEN_MAX; i++) if (held[conn][i].no) left(conn, held[conn][i].no); }

void brokervaults_tick(void) {
    static int hooked;
    if (!hooked) { hooked = 1; vc_set_vaults_hook(hook); }
    if (links_new) { links_new = 0; for (int i = 0; i < BROKERSRV_CONNS; i++) if (served(i) && brokersrv_conn_event(i, "links", "{}", 2)) links_new = 1; }
    if (!changed) return;
    int any = 0;
    for (int i = 0; i < BROKERSRV_CONNS; i++) any |= served(i);
    changed = 0;
    char *j = any ? vc_vaults_json() : NULL;
    for (int i = 0; j && i < BROKERSRV_CONNS; i++) if (served(i) && brokersrv_conn_event(i, "vaults", j, strlen(j))) changed = 1;      /* its queue is full: later */
    free(j);
}

static unsigned number(const char *s) {
    unsigned v = 0;
    if (!s || !*s || (*s == '0' && s[1])) return ~0u;
    for (; *s; s++) { if (*s < '0' || *s > '9' || v > 99999999) return ~0u; v = v * 10 + (unsigned)(*s - '0'); }
    return v;
}
static void say(int fd, uint32_t reqid, int st, const char *s) { brokersrv_reply(fd, reqid, st, s, (uint32_t)strlen(s), -1); }

void brokervaults_handle(int conn, int fd, uint32_t reqid, const char *payload, uint32_t len) {
    const char *a[6] = { 0 };
    char b[1024];
    int n = 0;
    if (!served(conn)) { say(fd, reqid, BST_DENIED, ""); return; }
    if (len >= sizeof b) { say(fd, reqid, BST_ERROR, "bad-request"); return; }
    memcpy(b, payload, len);
    b[len] = 0;
    for (uint32_t at = 0; at <= len; at += (uint32_t)strlen(b + at) + 1) { if (n == 6) { n = 7; break; } a[n++] = b + at; }
    unsigned no = n > 1 ? number(a[1]) : ~0u;
    if (n == 2 && !strcmp(a[0], "left")) { left(conn, no); say(fd, reqid, BST_OK, ""); return; }
    if (brokersrv_hands_owns()) { say(fd, reqid, BST_DENIED, ""); return; }
    if (n == 1 && !strcmp(a[0], "list")) {
        char *j = vc_vaults_json();
        if (j) say(fd, reqid, BST_OK, j); else say(fd, reqid, BST_ERROR, "failed");
        free(j);
    } else if (n == 2 && !strcmp(a[0], "open") && no && no != ~0u) {
        int i = 0;
        unsigned tag = 0;
        left(conn, no);                                      /* the one it had, if any, is no use to it any more */
        while (i < VC_OPEN_MAX && held[conn][i].no) i++;
        int f = i < VC_OPEN_MAX ? vc_attach_app_of(no, &tag) : VC_MANY;
        if (f < 0) { say(fd, reqid, BST_ERROR, f == VC_MANY ? "vaults.many" : !vplace_known(no) ? "vaults.missing" : "vaults.failed"); return; }
        held[conn][i].no = no;
        held[conn][i].tag = tag;
        if (brokersrv_reply(fd, reqid, BST_OK, "", 0, f) < 0) left(conn, no);
        close(f);
    } else if (n == 4 && !strcmp(a[0], "new")) {
        int r = vplace_new(a[1], a[2], a[3]);
        char s[16];
        snprintf(s, sizeof s, "%d", r);
        if (r < 0) say(fd, reqid, BST_ERROR, r == VPLACE_FULL ? "full" : "bad-request"); else say(fd, reqid, BST_OK, s);
    } else if (n == 6 && !strcmp(a[0], "set") && no != ~0u && (!strcmp(a[5], "0") || !strcmp(a[5], "1"))) {
        if (vplace_set(no, a[2], a[3], a[4], a[5][0] == '1')) say(fd, reqid, BST_ERROR, "bad-request"); else say(fd, reqid, BST_OK, "");
    } else if (n == 3 && !strcmp(a[0], "remove") && no != ~0u && (!strcmp(a[2], "0") || !strcmp(a[2], "1"))) {
        const char *w = vc_vault_remove(no, a[2][0] == '1');
        if (w) say(fd, reqid, BST_ERROR, w); else { left(conn, no); say(fd, reqid, BST_OK, ""); }
    } else if (n == 3 && !strcmp(a[0], "pipe") && no != ~0u && number(a[2]) != ~0u) {
        unsigned to = number(a[2]);
        int r = (no && place_of(conn, no) < 0) || (to && place_of(conn, to) < 0) ? -1 : vc_move_pipe(no, to);
        char s[16];
        snprintf(s, sizeof s, "%d", r);
        if (r < 0) say(fd, reqid, BST_ERROR, "locked"); else say(fd, reqid, BST_OK, s);
    } else if (n == 1 && !strcmp(a[0], "lock")) {
        vc_lock_vaults("screen");
        say(fd, reqid, BST_OK, "");
    } else if (n == 2 && (!strcmp(a[0], "same") || !strcmp(a[0], "copy-of")) && no != ~0u) {
        char s[16];
        snprintf(s, sizeof s, "%d", a[0][0] == 's' ? vplace_same(no) : vplace_copy_of(no));
        say(fd, reqid, BST_OK, s);
    } else if (n == 1 && !strcmp(a[0], "links")) {
        char *j = webpw_links();
        if (j) say(fd, reqid, BST_OK, j); else say(fd, reqid, BST_ERROR, "io");
        free(j);
    } else if ((n == 2 && !strcmp(a[0], "unlink")) || (n == 3 && !strcmp(a[0], "rename"))) {
        if (n == 2 ? webpw_unlink(a[1]) : webpw_rename(a[1], a[2])) say(fd, reqid, BST_ERROR, "io"); else say(fd, reqid, BST_OK, "");
    } else if (n == 2 && !strcmp(a[0], "bring")) {
        char *j = malloc(JSON_MAX);
        const char *why = "io";
        if (j && vplace_bring(a[1], &why, j, JSON_MAX)) say(fd, reqid, BST_OK, j); else say(fd, reqid, BST_ERROR, why ? why : "io");
        free(j);
    } else say(fd, reqid, BST_ERROR, "bad-request");
}
