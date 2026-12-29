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
 *              "told"                              the person has seen "gone" of the list: the name of the one that left it at the start
 *              "same\0to"                          a place the person chose (vault/vplace.h): the number of the listed vault whose file it is, or -1
 *              "copy-of\0no"                       the listed vault the one being added turned out to be a copy of, or -1
 *              "bring\0folder"                     the file they chose just now, refused for being loose in the home, moved as it is to that
 *                                                    folder of it → a place, as BOP_VAULT_PLACE's
 *              "cloud-accounts"                   the accounts of Settings > Cloud: their name, address and state (vault/vcloud.h)
 *              "cloud-on\0no\0account\0object"   that vault, in step with that file of that account
 *              "cloud-off\0no"                    not any more; the file there stays
 *              "cloud-do\0no\0what\0which"       "now", "again", "send", "use", "join"
 *              "cloud-fetch\0account\0object\0folder" a vault another computer sends, brought to that folder of the home. It takes a while: event "vault-came"
 *                                                 For all of these the person has to be the one at this computer
 *   event "vaults"                                 the list changed; it carries it
 *
 * The first vault (0) keeps the channel Passwords is started with. Only the system app `passwords`, and never on an AI agent's input
 * ("left" is no request for anything). What a vault holds doesn't go through here. */
#include "brokervaults.h"
#include "broker.h"
#include "broker_int.h"
#include "../vault/vclient.h"
#include "../vault/vcloud.h"
#include "../vault/vplace.h"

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
static pthread_mutex_t came_mu = PTHREAD_MUTEX_INITIALIZER;
static struct { int conn; char *json; } came = { .conn = -1 };      /* the vault being brought from an account: one at a time, and its answer for who asked */

static int served(int conn) { const char *a = brokersrv_conn_app(conn); return conn >= 0 && conn < BROKERSRV_CONNS && a && !strcmp(a, APP) && brokersrv_conn_system(conn); }
static void hook(void) { changed = 1; }                      /* from any thread */

static int place_of(int conn, unsigned no) { for (int i = 0; no && i < VC_OPEN_MAX; i++) if (held[conn][i].no == no) return i; return -1; }
static void left(int conn, unsigned no) {
    int i = place_of(conn, no);
    if (i < 0) return;
    unsigned tag = held[conn][i].tag;
    held[conn][i].no = held[conn][i].tag = 0;
    vc_app_left(no, tag);
}

/* from vcloud.c's thread */
static void fetched(void *u, const char *json) {
    (void)u;
    pthread_mutex_lock(&came_mu);
    free(came.json);
    came.json = strdup(json);
    if (!came.json) came.conn = -1;
    pthread_mutex_unlock(&came_mu);
}
static void came_tick(void) {
    pthread_mutex_lock(&came_mu);
    if (came.json && (!served(came.conn) || !brokersrv_conn_event(came.conn, "vault-came", came.json, strlen(came.json)))) { free(came.json); came.json = NULL; came.conn = -1; }
    pthread_mutex_unlock(&came_mu);
}
static const char *cloud(int conn, const char *const *a, int n, unsigned no) {
    if (n == 4 && !strcmp(a[0], "cloud-on") && no != ~0u) return vcloud_on(no, a[2], a[3]);
    if (n == 2 && !strcmp(a[0], "cloud-off") && no != ~0u) return vcloud_off(no);
    if (n == 4 && !strcmp(a[0], "cloud-do") && no != ~0u) return vcloud_do(no, a[2], a[3]);
    if (n == 4 && !strcmp(a[0], "cloud-fetch")) {
        pthread_mutex_lock(&came_mu);
        int busy = came.conn >= 0;
        if (!busy) came.conn = conn;
        pthread_mutex_unlock(&came_mu);
        if (busy) return "busy";
        vcloud_fetch(a[1], a[2], a[3], fetched, NULL);
        return NULL;
    }
    return "bad-request";
}

int brokervaults_has(int conn, unsigned no, unsigned *tag) {
    int i = conn >= 0 && conn < BROKERSRV_CONNS ? place_of(conn, no) : -1;
    if (i >= 0 && tag) *tag = held[conn][i].tag;
    return i >= 0;
}
void brokervaults_conn_closed(int conn) {
    pthread_mutex_lock(&came_mu);
    if (came.conn == conn && conn >= 0) came.conn = BROKERSRV_CONNS;      /* still being brought, and nobody to tell */
    pthread_mutex_unlock(&came_mu);
    for (int i = 0; conn >= 0 && conn < BROKERSRV_CONNS && i < VC_OPEN_MAX; i++) if (held[conn][i].no) left(conn, held[conn][i].no); }

void brokervaults_tick(void) {
    static int hooked;
    if (!hooked) { hooked = 1; vc_set_vaults_hook(hook); }
    came_tick();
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
        char id[33] = "";
        vplace_identity(no, id);
        const char *w = vc_vault_remove(no, a[2][0] == '1');
        if (!w && id[0]) vcloud_off_id(id);
        if (w) say(fd, reqid, BST_ERROR, w); else { left(conn, no); say(fd, reqid, BST_OK, ""); }
    } else if (n == 3 && !strcmp(a[0], "pipe") && no != ~0u && number(a[2]) != ~0u) {
        unsigned to = number(a[2]);
        int r = (no && place_of(conn, no) < 0) || (to && place_of(conn, to) < 0) ? -1 : vc_move_pipe(no, to);
        char s[16];
        snprintf(s, sizeof s, "%d", r);
        if (r < 0) say(fd, reqid, BST_ERROR, "locked"); else say(fd, reqid, BST_OK, s);
    } else if (!strncmp(a[0], "cloud-", 6)) {
        if (!vplace_here()) { say(fd, reqid, BST_DENIED, ""); return; }
        if (n == 1 && !strcmp(a[0], "cloud-accounts")) {
            char *j = vcloud_accounts();
            if (j) say(fd, reqid, BST_OK, j); else say(fd, reqid, BST_ERROR, "failed");
            free(j);
            return;
        }
        const char *w = cloud(conn, a, n, no);
        if (w) say(fd, reqid, BST_ERROR, w); else say(fd, reqid, BST_OK, "");
    } else if (n == 1 && !strcmp(a[0], "told")) {
        vplace_told();
        say(fd, reqid, BST_OK, "");
    } else if (n == 1 && !strcmp(a[0], "lock")) {
        vc_lock_vaults("screen");
        say(fd, reqid, BST_OK, "");
    } else if (n == 2 && (!strcmp(a[0], "same") || !strcmp(a[0], "copy-of")) && no != ~0u) {
        char s[16];
        snprintf(s, sizeof s, "%d", a[0][0] == 's' ? vplace_same(no) : vplace_copy_of(no));
        say(fd, reqid, BST_OK, s);
    } else if (n == 2 && !strcmp(a[0], "bring")) {
        char *j = malloc(JSON_MAX);
        const char *why = "io";
        if (j && vplace_bring(a[1], &why, j, JSON_MAX)) say(fd, reqid, BST_OK, j); else say(fd, reqid, BST_ERROR, why ? why : "io");
        free(j);
    } else say(fd, reqid, BST_ERROR, "bad-request");
}
