/* hands_test.c — Hands (docs/HANDS.md): lord-server's policy (src/hands/hands.c), org.lordos.Hands1's arguments and its
 * callers (src/ui/handsbus.c), and the screenshot's fit (src/hands/handsimg.c). Built under ASan and UBSan by make test.
 *   - pure: client names, kinds, texts, refs, ids, paths, key chords (the physical keyboard's own refused), screenshot
 *     targets, rate buckets, the log's closed words, the screenshot's size;
 *   - the policy against a fake host: off, the prompt, a grant per connection (a second connection with the same name
 *     asks again; the verified program kept), Deny, Stop, the panic key, the person's input winning, the system layer,
 *     a covered ref, set-value's gate (a password field, a denied node, a covered ref), keys into a password field, an
 *     allowlisted screenshot (a region must lie inside an allowed window; other apps blacked out), rate limits;
 *   - a fuzz of every method's arguments (random signatures and bodies through dbus_msg_parse, handsbus_parse and the
 *     policy);
 *   - on a private dbus-daemon: a stand-in lord-server serving handsbus.c: the same uid served with the caller's real
 *     program, another uid refused with AccessDenied before anything runs.
 * Never touches the session's bus. */
#include "hands/hands.h"
#include "hands/handsmotion.h"
#include "hands/handsimg.h"
#include "hands/handsmark.h"
#include "hands/handslog.h"
#include "hands/handsgrant.h"
#include "hands/handsev.h"
#include "hands/mcp.h"
#include "ui/stoporigin.h"
#include "sec/broker.h"
#include "sec/json.h"
#include "ui/handsbus.h"
#include "vault/dbus.h"

#include <fcntl.h>
#include <linux/input-event-codes.h>
#include <math.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int fails, passes;
#define CHECK(c, ...) do { if (c) passes++; else { fails++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)

/* handsbus.c's getuid, so the bus part can play another user (-Dgetuid=hands_test_getuid) */
static int uid_delta;
uid_t hands_test_getuid(void);
uid_t hands_test_getuid(void) { return (uid_t)(syscall(SYS_getuid) + uid_delta); }

/* ---- a fake host ---- */

static double clock_ms = 100000;
static int dialog_open, dialog_node_why, focus_secure_after, focus_calls;
static int place_why, node_why, same, keys_why, focus_secure, region_inside, ref_secure, black_n;
/* the shell's `field` next to `secure`: 0 not sent (an older shell), 1 "field":true, 2 "field":false */
static int focus_field, ref_field;
static const char *field_json(int f) { return f == 1 ? ",\"field\":true" : f == 2 ? ",\"field\":false" : ""; }
static int moves, buttons, keys, typed, shots, setvalues, last_black;
static char last_event[512];
static int shell_delivering, move_delivering;
static int close_at_once, gone_after, gone_looks, gone_asking_after, ready_looks, ready_seq[8], open_launches, launch_after;   /* hands_delivering() seen inside a shell call and an agent move */
/* Handoff's look (the shell's "turn"): what the fake window is now */
static int turn_gone, turn_person_only, turn_dialog, turn_prompt, turn_err, turn_looks, turn_front_seen;
static char turn_title[64] = "pCloud - Sign in";
/* a lent window (the shell's "grant"): what the fake window is now, and what the last calls' args said */
static int grant_key_arg;                        /* the shell's args named the surfaces lent too (F4 of the 0.8.9.6.3 scan) */
static int grant_gone, grant_lendable = 1, grant_looks, grant_seen_arg, flags_of[1200], marks_n = -1, marks_first;
static char grant_key[64] = "settings:network";
static char owner_win[64] = "settings";          /* the shell's "owner": the window a node belongs to */
static int shell_click;                          /* a press "on the marker" from inside a shell call made for the agent */
/* an isolated system app's nodes (docs/HANDS.md "Isolated apps"): the shell names one as { app: { node, ref } } and the
 * host's app_ask answers for the app's own engine */
static int app_ref, shell_setvalue_app, app_asks;
static int win_settling;                         /* the shell lists the window but has no frame for it yet (ws216 QA, bug M) */
static int open_running;                         /* open_app on an isolated app that is already running: its own window */
static char apps_nodes[64] = "{\"nodes\":[]}", read_args[4096], app_last_ask[512];
static const char *app_answer, *app_tree;
static char *app_ask(int node, const char *ask, double *ox, double *oy) {
    app_asks++;
    snprintf(app_last_ask, sizeof app_last_ask, "%s", ask);
    if (ox) *ox = 300;
    if (oy) *oy = 200;
    const char *a = strstr(ask, "\"op\":\"tree\"") ? (node == 8 ? NULL : app_tree) : app_answer;
    return a ? strdup(a) : NULL;
}
/* levels: what a click or the keys land on, as the shell says it, and the action log's lines */
static int tgt_terminal, tgt_termact, tgt_code, focus_terminal, open_seen, open_args;
static char tgt_app[32] = "", tgt_role[24] = "", tgt_name[96] = "";
static char audit_all[16384], audit_last[600];
static int audit_n;
static char focus_win[40] = "";
static int focus_shell;            /* the keys are in a shell surface (Search): the answer says wkind "shell" */        /* the window with the keys, as the shell's focus answer says */
static void audit_cb(const char *line) {
    audit_n++;
    snprintf(audit_last, sizeof audit_last, "%s", line);
    size_t k = strlen(audit_all);
    if (k + strlen(line) + 2 < sizeof audit_all) snprintf(audit_all + k, sizeof audit_all - k, "%s\n", line);
}
/* the audit trail's records (HandsHost.record), and what the fake shell says of windows for them */
static char rec_all[65536], rec_last[HANDS_REC_BODY_MAX];
static int rec_n, rec_reads, rec_cls, winfo_n;
static char tgt_label[200] = "", tgt_title[200] = "";
static void record_cb(int cls, const char *body) {
    rec_n++;
    rec_cls = cls;
    if (cls == HANDS_RC_READ) rec_reads++;
    snprintf(rec_last, sizeof rec_last, "%s", body);
    size_t k = strlen(rec_all);
    if (k + strlen(body) + 2 < sizeof rec_all) snprintf(rec_all + k, sizeof rec_all - k, "%s\n", body);
}
static int focus_bare;          /* the shell's answer about the focus says nothing of "allowed" */
static char *shell(const char *op, const char *json) {
    if (!strcmp(op, "winfo")) { winfo_n++; return strdup("{\"win\":\"notes\",\"app\":\"notes\",\"kind\":\"native\",\"wkind\":\"native\",\"title\":\"Shopping list\\u202e \\n Notes\"}"); }
    if (json && strstr(json, "\"open\":true")) open_args++;
    shell_delivering |= hands_delivering() && hands_origin_refused(HANDS_ORIGIN_SHELL);
    if (shell_click) hands_person_click(120, 110);
    char b[1024];
    if (json && strstr(json, "\"grant\":\"settings\"")) grant_seen_arg++;
    if (json && strstr(json, "\"grant\":\"settings\",\"grantKey\":\"settings:network\"")) grant_key_arg++;
    if (!strcmp(op, "owner")) { snprintf(b, sizeof b, "{\"window\":\"%s\"}", owner_win); return strdup(b); }
    if (!strcmp(op, "lendApp")) {
        if (json && (strstr(json, "\"Settings > Network\"") || strstr(json, "\"settings:network\""))) return strdup("{\"app\":\"settings:network\"}");
        if (json && strstr(json, "\"backup\"")) return strdup("{\"app\":\"backup\"}");
        return strdup("{\"error\":\"not-found\"}");
    }
    if (!strcmp(op, "grant")) {
        grant_looks++;
        snprintf(b, sizeof b, "{\"window\":\"settings\",\"app\":\"settings\",\"gone\":%s,\"lendable\":%s,\"key\":\"%s\",\"nodes\":[9,31]}",
                 grant_gone ? "true" : "false", grant_lendable ? "true" : "false", grant_key);
        return strdup(b);
    }
    if (!strcmp(op, "turn")) {
        turn_looks++;
        if (json && strstr(json, "\"front\":true")) turn_front_seen++;
        if (turn_err) snprintf(b, sizeof b, "{\"error\":\"allowlist\"}");
        else snprintf(b, sizeof b, "{\"window\":\"web-pcloud\",\"gone\":%s,\"title\":\"%s\",\"personOnly\":%s,\"dialog\":%d,\"prompt\":%s}",
                      turn_gone ? "true" : "false", turn_title, turn_person_only ? "true" : "false", turn_dialog, turn_prompt ? "true" : "false");
        return strdup(b);
    }
    if (win_settling && (!strcmp(op, "apps") || !strcmp(op, "read") || !strcmp(op, "find") || !strcmp(op, "window"))) return strdup("{\"error\":\"app-settling\"}");
    if (!strcmp(op, "apps")) { snprintf(b, sizeof b, "%s", apps_nodes); return strdup(b); }
    if ((!strcmp(op, "read") || !strcmp(op, "find")) && json) snprintf(read_args, sizeof read_args, "%s", json);
    if (app_ref && (!strcmp(op, "resolve") || !strcmp(op, "setvalue"))) { shell_setvalue_app += !strcmp(op, "setvalue"); return strdup("{\"app\":{\"node\":7,\"ref\":12}}"); }
    if (!strcmp(op, "resolve")) snprintf(b, sizeof b, "{\"node\":7,\"x\":100,\"y\":100,\"w\":40,\"h\":20,\"secure\":%s%s}", ref_secure ? "true" : "false", field_json(ref_field));
    else if (!strcmp(op, "focus") && focus_bare) snprintf(b, sizeof b, "{\"secure\":false}");
    else if (!strcmp(op, "focus") && focus_secure_after && ++focus_calls > focus_secure_after) snprintf(b, sizeof b, "{\"secure\":true,\"allowed\":true}");
    else if (!strcmp(op, "focus")) snprintf(b, sizeof b, "{\"secure\":%s%s,\"allowed\":true,\"nodes\":[55],\"dialog\":%s,\"dialogNode\":%d,\"terminal\":%s,\"app\":\"%s\",\"win\":\"%s\"%s}",
                                             focus_secure ? "true" : "false", field_json(focus_field), dialog_open == 1 ? "true" : "false", dialog_open ? 77 : 0,
                                             focus_terminal ? "true" : "false", focus_terminal ? "terminal" : (focus_shell ? "notes" : ""), focus_win,
                                             focus_shell ? ",\"wkind\":\"shell\",\"title\":\"overlay\"" : "");
    else if (!strcmp(op, "target")) snprintf(b, sizeof b, "{\"allowed\":true,\"app\":\"%s\",\"role\":\"%s\",\"name\":\"%s\",\"terminal\":%s,\"termAct\":%s,\"code\":%s,"
                                              "\"win\":\"mail#2\",\"wkind\":\"native\",\"title\":\"%s\",\"label\":\"%s\",\"tbox\":[10,20,300,40]}",
                                              tgt_app, tgt_role, tgt_name, tgt_terminal ? "true" : "false", tgt_termact ? "true" : "false", tgt_code ? "true" : "false", tgt_title, tgt_label);
    else if (!strcmp(op, "region")) snprintf(b, sizeof b, "{\"shows\":%s}", region_inside ? "true" : "false");
    else if (!strcmp(op, "blackout")) snprintf(b, sizeof b, black_n ? "{\"nodes\":[41,42]}" : "{\"nodes\":[]}");
    else if (!strcmp(op, "window")) snprintf(b, sizeof b, "{\"node\":9,\"x\":10,\"y\":10,\"w\":300,\"h\":200,\"sheets\":[31,0,32]}");
    else if (!strcmp(op, "setvalue")) { setvalues++; snprintf(b, sizeof b, "{\"ok\":true}"); }
    else if (!strcmp(op, "read")) snprintf(b, sizeof b, "{\"text\":\"window \\\"Notes\\\" [ref_1]\"}");
    /* close_window and open_app (FIX-2, FIX-3): a window closing a moment later, a tree drawing over a few frames */
    else if (!strcmp(op, "close")) snprintf(b, sizeof b, "{\"closed\":%s}", close_at_once ? "true" : "false");
    else if (!strcmp(op, "gone")) {
        int gone = ++gone_looks > gone_after;
        snprintf(b, sizeof b, "{\"gone\":%s,\"asking\":%s}", gone ? "true" : "false", !gone && gone_asking_after && gone_looks > gone_asking_after ? "true" : "false");
    }
    else if (!strcmp(op, "open") && open_running) snprintf(b, sizeof b, "{\"window\":\"linux#6\",\"app\":\"mail\"}");
    else if (!strcmp(op, "open") && open_launches) snprintf(b, sizeof b, "{\"window\":\"launch-1\",\"app\":\"desktop:lordos-toolkit-audit\"}");
    else if (!strcmp(op, "open")) snprintf(b, sizeof b, "{\"window\":\"notes\",\"app\":\"notes\"}");
    /* a launched app (ws170 QA BUG-15): no window for launch_after looks, then linux#149 and its tree */
    else if (!strcmp(op, "ready") && open_launches) {
        int i = ready_looks < 8 ? ready_looks : 7;
        if (ready_looks++ < launch_after) snprintf(b, sizeof b, "{\"n\":0}");
        else snprintf(b, sizeof b, "{\"n\":%d,\"window\":\"linux#149\"}", ready_seq[i]);
    }
    else if (!strcmp(op, "ready")) { int i = ready_looks < 8 ? ready_looks : 7; ready_looks++; snprintf(b, sizeof b, "{\"n\":%d}", ready_seq[i]); }
    else snprintf(b, sizeof b, "{\"text\":\"[]\"}");
    return strdup(b);
}
static char last_clients[4096];      /* the last status told to the shell ({"t":"clients",…}) */
static void event(const char *j) { snprintf(last_event, sizeof last_event, "%s", j); if (strstr(j, "\"t\":\"clients\"")) snprintf(last_clients, sizeof last_clients, "%s", j); }
static void size(int *w, int *h) { *w = 1280; *h = 800; }
static int plocked(void) { return 0; }
static int place(double x, double y, int *node) { (void)x; open_seen |= hands_open_now(); *node = y < 30 ? 99 : 7; return y < 30 ? HANDS_WHY_SYSTEM : place_why; }
static int same_target(int hit, int ref) { return same && hit == ref; }
static int node_place(int node) { return node == 77 ? dialog_node_why : node_why; }
/* the desktop's own tree, when a test builds one: the real rule for the open pop-ups (handsmark.c), as main.c asks it */
static const Node *pop_root;
static int enter_place(void) { return hands_popup_enter_why(pop_root); }
static int keys_place(void) {
    if (keys_why) return keys_why;
    int w = hands_popup_why(pop_root);
    return w == HANDS_WHY_PROTECTED ? HANDS_WHY_PASSWORD : w;
}
static Node *popup_scene(int list_open, int deny);
static Node *menu_scene(int row_deny);
static Node *menu_scene_final(int on);
static void menu_lent(int on);
static void search_final_why(int w);
static Node *unmarked_scene(int field, int row_deny, int protect);
enum { SS_LIT = 1, SS_FINAL = 2, SS_DENY = 4, SS_INNER = 8, SS_BOX = 16, SS_HIDDEN = 32 };
static Node *search_scene(int f);
static int move_hide, move_hide_rc = 99;           /* the eye "pressed" from inside an agent's delivered move */
static int refuse_on_move;                          /* the shell refusing a move made while the button is down */
static double last_mx, last_my;
static void move(double x, double y) {
    moves++; move_delivering |= hands_delivering();
    last_mx = x; last_my = y;
    if (refuse_on_move && (buttons & 1)) hands_refuse_delivery(refuse_on_move);
    if (move_hide) move_hide_rc = hands_cursor_hide();
}
/* (QA Round 7 review, M2) the shell refusing what the agent's event set off (a person-only app a launcher would open) */
static int refuse_on_press;
static int passed = -1, passed_over = -1;             /* droidagent_gate's question at a press: now, and with another app's screen just drawn */
static void droid_ask_passed(void);
static void button(int b, int d) { (void)b; buttons++; if (d) droid_ask_passed(); if (d && refuse_on_press) hands_refuse_delivery(refuse_on_press); }
static void wheel(int dx, int dy) { (void)dx; (void)dy; if (refuse_on_press) hands_refuse_delivery(refuse_on_press); }
static int key_refuse;
/* (F4 of the 0.8.9.6.3 scan) the agent's own input switching the lent window to another person-only page: after this
 * many keys or typed bytes the shell's "grant" look says settings:users (0: never) */
static int page_switch_keys, page_switch_typed;
static void page_switch(int n, int at) { if (at && n >= at) snprintf(grant_key, sizeof grant_key, "settings:users"); }
static int key(const HandsChord *c) { (void)c; if (key_refuse) return -2; keys++; if (refuse_on_press) hands_refuse_delivery(refuse_on_press); page_switch(keys, page_switch_keys); return 0; }
static int type(const char *t, size_t n) { (void)t; typed += (int)n; if (refuse_on_press) hands_refuse_delivery(refuse_on_press); page_switch(typed, page_switch_typed); return 0; }
static double shot_x, shot_y, shot_w, shot_h;
static int shot_nalso, shot_also0;
static uint8_t *shot(int kind, uint32_t display, int node, double x, double y, double w, double h, int maxdim,
                     const int *black, int nblack, const int *also, int nalso, size_t *len, int *iw, int *ih, char *meta, size_t metan) {
    (void)kind; (void)display; (void)node; (void)maxdim;
    shots++;
    shot_x = x; shot_y = y; shot_w = w; shot_h = h;
    shot_nalso = nalso;
    shot_also0 = nalso ? also[0] : 0;
    last_black = nblack == 2 && black[0] == 41 && black[1] == 42 ? 2 : nblack;
    *len = 4;
    *iw = *ih = 1;
    snprintf(meta, metan, "{}");
    return (uint8_t *)strdup("PNG");
}
static double now(void) { return clock_ms; }
static int clip_secret;
static int clip_sensitive(void) { return clip_secret; }
/* the agent cursor's events, in order */
static int cur_events[64], ncur, cur_last;
static double cur_lx, cur_ly;
static void cursor(int what, double x, double y, double w, double h) {
    (void)w; (void)h;
    cur_last = what;
    if (ncur < 64) cur_events[ncur++] = what;
    if (what != HANDS_CUR_PULSE && what != HANDS_CUR_HIDE) { cur_lx = x; cur_ly = y; }
}
static int pointer_at(double *x, double *y) { *x = 600; *y = 500; return 1; }
static int node_flags(int node) { return node > 0 && node < 1200 ? flags_of[node] : 0; }
static void grant_mark(const int *ids, int n) { marks_n = n; marks_first = n > 0 ? ids[0] : 0; }
static int droid_busy_on;
static int droid_busy_cb(void) { return droid_busy_on; }      /* Android has the camera, or records */
static int pics, pic_big, pic_fail, pic_node, pic_sheet[4];
static int pic_change_at, pic_change_to[4];     /* the window changes at the nth look from now: to that sheet */
static uint8_t *pic(int node, double x, double y, double w, double h, int maxdim, const int *black, int nblack,
                    const int *also, int nalso, int *iw, int *ih, char *meta, size_t metan) {
    (void)node; (void)black; (void)nblack; (void)also; (void)nalso; (void)maxdim;
    pics++;
    pic_node = node;
    if (pic_fail) return NULL;
    if (pic_big) {                      /* a window at its own size */
        *iw = (int)w; *ih = (int)h;
        snprintf(meta, metan, "{\"x\":%.0f,\"y\":%.0f,\"w\":%.0f,\"h\":%.0f}", x, y, w, h);
        return calloc((size_t)*iw * (size_t)*ih, 3);
    }
    *iw = 100; *ih = 50;
    snprintf(meta, metan, "{\"x\":%.0f,\"y\":%.0f,\"w\":%.0f,\"h\":%.0f,\"width\":100,\"height\":50}", x, y, w, h);
    uint8_t *p = calloc(100 * 50, 3);
    /* what the window draws now: a sheet that covers part of it (pic_sheet: x0 y0 x1 y1 in the picture) */
    if (pic_change_at && --pic_change_at == 0) memcpy(pic_sheet, pic_change_to, sizeof pic_sheet);
    for (int py = pic_sheet[1]; p && py < pic_sheet[3]; py++) memset(p + (py * 100 + pic_sheet[0]) * 3, 200, (size_t)(pic_sheet[2] - pic_sheet[0]) * 3);
    return p;
}
/* (HI-1) the isolated system app's window under a press or with the keys (HandsHost.app_window): 0 none, -1 can't be asked */
static int app_win, app_win_asks, app_win_keys;
static int app_window_cb(double x, double y, int k) { (void)x; (void)y; app_win_asks++; app_win_keys = k; return app_win; }
/* Android (HandsHost.droid_at, droid_win): the windows of the fake desktop, the one on top first; droid_kb: which has the
 * keyboard (0 none). A window another client makes, whatever app id it claims, is none of these */
static HandsDroid droids[3];
static int droid_kb;
static int droid_win_cb(int win, HandsDroid *o) {
    for (int i = 0; i < 3; i++) if (droids[i].is && droids[i].win == win) { *o = droids[i]; o->front = droid_kb == win; return o->is == 1; }
    return 0;
}
static void droid_ask_passed(void) {
    passed = hands_droid_passed();
    for (int i = 0; i < 3; i++) droids[i].own = -droids[i].own;
    passed_over = hands_droid_passed();
    for (int i = 0; i < 3; i++) droids[i].own = -droids[i].own;
}
static int droid_at_cb(double x, double y, int k, HandsDroid *o) {
    for (int i = 0; i < 3; i++) {
        const HandsDroid *d = &droids[i];
        if (!d->is || (k ? d->win != droid_kb : !(x >= d->x && y >= d->y && x < d->x + d->w && y < d->y + d->h))) continue;
        *o = *d;
        o->front = droid_kb == d->win;
        return 1;
    }
    return 0;
}
static int always_n, always_kind, always_ask, always_fail;
static char always_pkg[HDR_PKG_MAX + 1];
static int droid_always_cb(int kind, const char *pkg, int ask) {
    always_n++; always_kind = kind; always_ask = ask;
    snprintf(always_pkg, sizeof always_pkg, "%s", pkg);
    if (always_fail) return -1;
    HandsDroidAlways a = { kind, ask, "" };
    snprintf(a.pkg, sizeof a.pkg, "%s", pkg);
    hands_droid_set(1, 1, &a, 1);
    return 0;
}
static int alma_busy;                            /* Alma's model job is queued or running (HandsHost.alma_busy) */
static int alma_busy_cb(void) { return alma_busy; }
static const HandsHost host = { shell, event, size, plocked, place, same_target, node_place, keys_place, move, button, wheel, key, type, shot, now, clip_sensitive,
                                cursor, pointer_at, node_flags, grant_mark, pic, app_ask, audit_cb, record_cb, alma_busy_cb, enter_place,
                                app_window_cb, droid_at_cb, droid_win_cb, droid_busy_cb, droid_always_cb };

static int call(const char *bus, HandsReq *r, int *why) {
    char *out = NULL;
    uint8_t *png = NULL;
    size_t n = 0;
    int rc = hands_call(bus, r, &out, &png, &n, why);
    free(out);
    free(png);
    clock_ms += 1000;               /* past every rate limit */
    return rc;
}

static void pure(void) {
    char n[HANDS_NAME_MAX + 1];
    CHECK(!hands_clean_name("  Claude\x1b[31m Code\xe2\x80\xae  ", n, sizeof n) && !strcmp(n, "Claude [31m Code"), "a name cleaned: [%s]", n);
    CHECK(hands_clean_name("\x01\x02 ", n, sizeof n) == -1, "an empty name refused");
    CHECK(hands_kind_of("Claude Code") == HANDS_K_CLAUDE && hands_kind_of("alma") == HANDS_K_ALMA && hands_kind_of("x") == HANDS_K_OTHER, "kinds");
    CHECK(hands_text_ok("héllo\nworld\t!", strlen("héllo\nworld\t!"), 100, 1) && !hands_text_ok("a\nb", 3, 100, 0), "lines only where allowed");
    CHECK(!hands_text_ok("a\x1b", 2, 10, 1) && !hands_text_ok("\xc3", 1, 10, 1) && !hands_text_ok("a\xe2\x80\xae" "b", 5, 10, 1), "controls, broken UTF-8 and bidi refused");
    CHECK(hands_ref_ok("") && hands_ref_ok("ref_12") && !hands_ref_ok("ref_") && !hands_ref_ok("ref_1a") && !hands_ref_ok("ref_1234567890"), "refs");
    CHECK(hands_id_ok("files#3") && hands_id_ok("lpk:com.x") && !hands_id_ok("a b") && !hands_id_ok("../x"), "ids");
    CHECK(hands_path_ok("/home/u/a.md") && !hands_path_ok("rel") && !hands_path_ok("/home/../etc") && !hands_path_ok("/a//b") && !hands_path_ok("/a/.") , "paths");
    HandsChord c;
    CHECK(!hands_chord("ctrl+s", &c) && c.mods == HANDS_M_CTRL && !strcmp(c.ch, "s"), "ctrl+s");
    CHECK(!hands_chord("Return", &c) && c.code && !c.mods, "Return");
    CHECK(!hands_chord("ctrl+shift+Left", &c) && c.mods == (HANDS_M_CTRL | HANDS_M_SHIFT), "ctrl+shift+Left");
    CHECK(!hands_chord("super", &c) && c.code && !c.mods, "a modifier alone");
    CHECK(!hands_chord("ctrl++", &c) && !strcmp(c.ch, "+"), "the plus key");
    /* (ws170 QA BUG-19) the numeric keypad */
    CHECK(!hands_chord("KP_0", &c) && c.code == KEY_KP0 && !c.mods, "KP_0");
    CHECK(!hands_chord("KP_9", &c) && c.code == KEY_KP9 && !hands_chord("kp_5", &c) && c.code == KEY_KP5, "KP_9, kp_5");
    CHECK(!hands_chord("KP_Add", &c) && c.code == KEY_KPPLUS && !hands_chord("KP_Subtract", &c) && c.code == KEY_KPMINUS &&
          !hands_chord("KP_Multiply", &c) && c.code == KEY_KPASTERISK && !hands_chord("KP_Divide", &c) && c.code == KEY_KPSLASH &&
          !hands_chord("KP_Decimal", &c) && c.code == KEY_KPDOT && !hands_chord("KP_Enter", &c) && c.code == KEY_KPENTER, "the keypad's operators and Enter");
    CHECK(!hands_chord("shift+KP_7", &c) && c.code == KEY_KP7 && c.mods == HANDS_M_SHIFT && hands_chord("KP_10", &c), "a keypad chord; no KP_10");
    CHECK(hands_chord("ctrl+alt+BackSpace", &c) && hands_chord("ctrl+alt+Escape", &c) && hands_chord("ctrl+alt+F2", &c) &&
          hands_chord("ctrl+alt+Delete", &c), "the physical keyboard's own chords refused");
    CHECK(hands_chord("ctrl+", &c) && hands_chord("s+ctrl", &c) && hands_chord("ctrl+ctrl+s", &c) && hands_chord("ctrl+\x01", &c), "bad chords");
    HandsChord cs[8];
    int k = 0;
    CHECK(!hands_chords("ctrl+a Delete", cs, 8, &k) && k == 2, "two chords");
    uint32_t d;
    char w[64];
    CHECK(hands_shot_target("display:42", &d, w, sizeof w) == HANDS_SHOT_DISPLAY && d == 42, "display:42");
    CHECK(hands_shot_target("window:notes", &d, w, sizeof w) == HANDS_SHOT_WINDOW && !strcmp(w, "notes"), "window:notes");
    CHECK(!hands_shot_target("display:x", &d, w, sizeof w) && !hands_shot_target("screen", &d, w, sizeof w), "bad targets");
    HandsBucket b = { 0 };
    int got = 0;
    for (int i = 0; i < 50; i++) got += hands_rate_take(&b, 1000, 2, 4);
    CHECK(got == 4, "a burst of 4: %d", got);
    CHECK(hands_rate_take(&b, 1600, 2, 4) == 1, "refilled");
    char line[160];
    hands_log_line(line, sizeof line, HANDS_K_CLAUDE, HANDS_C_POINTER, HANDS_P_LEFT, HANDS_E_REFUSED, HANDS_WHY_PASSWORD);
    CHECK(!strcmp(line, "hands: claude pointer left_click refused password"), "a log line: [%s]", line);
    int ow, oh;
    hands_fit(3840, 2160, 1568, 0, &ow, &oh);
    CHECK(ow == 1568 && oh == 882, "fit %dx%d", ow, oh);
    hands_fit(100, 50, 400, 1, &ow, &oh);
    CHECK(ow == 400 && oh == 200, "zoom grows %dx%d", ow, oh);
    uint32_t px[4] = { 0xff000000, 0xffffffff, 0xff000000, 0xffffffff };
    uint8_t *rgb = hands_scale_rgb(px, 2, 2, 2, 1, 1);
    CHECK(rgb && rgb[0] == 127, "an area average: %d", rgb ? rgb[0] : -1);
    free(rgb);
}

static void policy(void) {
    hands_init(&host);
    hands_motion(HANDS_MODE_MACHINE, 0);    /* these checks are machine mode's (human mode: human_mode below) */
    HandsReq r = { .call = HANDS_C_READ };
    int why = 0;
    CHECK(hands_hello(":1.1", "Claude Code", "/usr/bin/lordos-mcp") == HANDS_E_OFF, "off until turned on");
    hands_serve(1, NULL, 0);
    CHECK(hands_hello(":1.1", "Claude Code", "/usr/bin/lordos-mcp") == HANDS_E_ASKING, "the prompt");
    CHECK(strstr(last_event, "\"exe\":\"/usr/bin/lordos-mcp\"") && strstr(last_event, "\"bus\":\":1.1\""), "the prompt shows the verified program: %s", last_event);
    CHECK(call(":1.1", &r, &why) == HANDS_E_ASKING, "nothing before the answer");
    hands_answer(":1.1", 1);
    CHECK(call(":1.1", &r, &why) == HANDS_OK, "granted: read");
    /* identity: the grant is the connection's, never the name's */
    CHECK(hands_hello(":1.2", "Claude Code", "/tmp/evil") == HANDS_E_ASKING, "another connection with the same name asks again");
    CHECK(call(":1.2", &r, &why) == HANDS_E_ASKING, "and gets nothing meanwhile");
    {
        char *st = hands_status_json();
        CHECK(st && strstr(st, "\"exe\":\"/tmp/evil\"") && !strstr(st, "system") && !strstr(st, "verified"), "the path as reported, no trust label: %s", st ? st : "");
        free(st);
    }
    hands_answer("Claude Code", 1);
    CHECK(call(":1.2", &r, &why) == HANDS_E_ASKING, "an answer by name grants nothing");
    hands_answer(":1.2", 0);
    CHECK(call(":1.2", &r, &why) == HANDS_E_DENIED, "Deny");
    CHECK(call(":1.9", &r, &why) == HANDS_E_DENIED, "no Hello, nothing");

    /* the person's input wins */
    hands_person_input();
    HandsReq p = { .call = HANDS_C_POINTER, .action = HANDS_P_LEFT, .x = 200, .y = 200 };
    CHECK(call(":1.1", &p, &why) == HANDS_E_ACTIVE, "user active");
    clock_ms += 4000;
    same = 1;
    CHECK(call(":1.1", &p, &why) == HANDS_OK && buttons == 2, "a click: %d", buttons);
    /* (QA Round 7 review, M2) the click set off an opening the shell refused (lord.hands.refuseInput): the call answers
     * that refusal and its reason, not "done"; the next click is its own again; outside a delivery it changes nothing */
    refuse_on_press = HANDS_WHY_NEVER;
    CHECK(call(":1.1", &p, &why) == HANDS_E_REFUSED && why == HANDS_WHY_NEVER, "a click whose opening the shell refused: refused, person-only (why %d)", why);
    refuse_on_press = 0;
    CHECK(call(":1.1", &p, &why) == HANDS_OK, "the next click: done again (the reason is used once)");
    hands_refuse_delivery(HANDS_WHY_NEVER);
    CHECK(call(":1.1", &p, &why) == HANDS_OK, "a refusal said outside the agent's delivery: nothing");
    /* (follow-up) every other delivery answers the shell's refusal too: a scroll, typed text */
    {
        HandsReq sc = { .call = HANDS_C_SCROLL, .x = 200, .y = 200, .dir = HANDS_DIR_DOWN, .amount = 2 };
        refuse_on_press = HANDS_WHY_NEVER;
        CHECK(call(":1.1", &sc, &why) == HANDS_E_REFUSED && why == HANDS_WHY_NEVER, "a scroll whose effect the shell refused: refused, person-only (why %d)", why);
        refuse_on_press = 0;
        CHECK(call(":1.1", &sc, &why) == HANDS_OK, "the next scroll: done");
        HandsReq tx = { .call = HANDS_C_TYPE, .text = "ab", .text_len = 2 };
        int t0 = typed;
        refuse_on_press = HANDS_WHY_DENIED_NODE;
        int trc = call(":1.1", &tx, &why);
        refuse_on_press = 0;
        CHECK(trc == HANDS_E_REFUSED && why == HANDS_WHY_DENIED_NODE, "typed text whose effect the shell refused: refused, hidden-from-agent (rc %d, why %d)", trc, why);
        typed = t0;
    }
    {
        HandsReq ek = { .call = HANDS_C_KEY, .text = "Return", .text_len = 6 };
        int k0 = keys;
        refuse_on_press = HANDS_WHY_DENIED_NODE;
        CHECK(call(":1.1", &ek, &why) == HANDS_E_REFUSED && why == HANDS_WHY_DENIED_NODE, "an Enter whose opening the shell refused: refused, hidden-from-agent (why %d)", why);
        refuse_on_press = 0;
        keys = k0;
    }
    buttons = 2;
    p.y = 10;
    CHECK(call(":1.1", &p, &why) == HANDS_E_REFUSED && why == HANDS_WHY_SYSTEM, "the system layer refused (a permission prompt)");
    p.y = 200;
    snprintf(p.ref, sizeof p.ref, "ref_3");
    same = 0;
    CHECK(call(":1.1", &p, &why) == HANDS_E_REFUSED && why == HANDS_WHY_OBSCURED, "a covered ref refused");
    same = 1;
    node_why = HANDS_WHY_PROTECTED;
    CHECK(call(":1.1", &p, &why) == HANDS_E_REFUSED && why == HANDS_WHY_PROTECTED, "a ref's own protected node refused");
    node_why = 0;

    /* set-value: the same gate as a click */
    HandsReq sv = { .call = HANDS_C_SETVALUE, .text = "hi", .text_len = 2 };
    snprintf(sv.ref, sizeof sv.ref, "ref_3");
    ref_secure = 1;
    CHECK(call(":1.1", &sv, &why) == HANDS_E_REFUSED && why == HANDS_WHY_PASSWORD && !setvalues, "set-value refuses a password field in C");
    /* the word says what the place is (QA 2026-12-14: "password" for the Store): a secret field is "password", any other
     * place the shell marks as the person's is "hidden-from-agent"; refused the same either way */
    ref_field = 1;
    CHECK(call(":1.1", &sv, &why) == HANDS_E_REFUSED && why == HANDS_WHY_PASSWORD && !setvalues, "set-value: a secret field is \"password\"");
    ref_field = 2;
    CHECK(call(":1.1", &sv, &why) == HANDS_E_REFUSED && why == HANDS_WHY_DENIED_NODE && !setvalues, "set-value: a person-only place that is no field is refused as hidden-from-agent, not password");
    {
        HandsReq ck = { .call = HANDS_C_POINTER, .action = HANDS_P_LEFT, .x = 200, .y = 200 };
        snprintf(ck.ref, sizeof ck.ref, "ref_3");
        int c0 = buttons;
        CHECK(call(":1.1", &ck, &why) == HANDS_E_REFUSED && why == HANDS_WHY_DENIED_NODE && buttons == c0, "a click by ref there: the same word, no click");
        ref_field = 1;
        CHECK(call(":1.1", &ck, &why) == HANDS_E_REFUSED && why == HANDS_WHY_PASSWORD && buttons == c0, "a click by ref on a secret field: password, no click");
    }
    ref_field = 0;
    ref_secure = 0;
    node_why = HANDS_WHY_DENIED_NODE;
    CHECK(call(":1.1", &sv, &why) == HANDS_E_REFUSED && why == HANDS_WHY_DENIED_NODE && !setvalues, "set-value refuses a handsDeny node");
    node_why = 0;
    same = 0;
    CHECK(call(":1.1", &sv, &why) == HANDS_E_REFUSED && why == HANDS_WHY_OBSCURED && !setvalues, "set-value refuses a covered ref");
    same = 1;
    CHECK(call(":1.1", &sv, &why) == HANDS_OK && setvalues == 1, "set-value");

    /* keys into a password field */
    HandsReq ty = { .call = HANDS_C_TYPE, .text = "secret", .text_len = 6 };
    focus_secure = 1;
    CHECK(call(":1.1", &ty, &why) == HANDS_E_REFUSED && why == HANDS_WHY_PASSWORD && !typed, "typing into a password field refused");
    focus_field = 1;
    CHECK(call(":1.1", &ty, &why) == HANDS_E_REFUSED && why == HANDS_WHY_PASSWORD && !typed, "typing: the shell names a secret field: password");
    /* a person-only app in front (the Store) or a protected window, no secret field: still refused, and not as "password" */
    focus_field = 2;
    CHECK(call(":1.1", &ty, &why) == HANDS_E_REFUSED && why == HANDS_WHY_DENIED_NODE && !typed && !keys, "typing with a person-only app in front: hidden-from-agent, nothing typed");
    {
        HandsReq ky = { .call = HANDS_C_KEY, .text = "Return", .text_len = 6 };
        CHECK(call(":1.1", &ky, &why) == HANDS_E_REFUSED && why == HANDS_WHY_DENIED_NODE && !keys, "a key there: hidden-from-agent, no key");
        CHECK(!strcmp(hands_why_word(why), "hidden-from-agent") && !strcmp(hands_refusal_kind(HANDS_E_REFUSED, why), hands_refusal_kind(HANDS_E_REFUSED, HANDS_WHY_PASSWORD)),
              "the word changed, the kind of refusal (the person's own: hand off) did not");
        /* a protected node with the keys is still a secret field's word, whatever the shell says */
        node_why = HANDS_WHY_PROTECTED;
        CHECK(call(":1.1", &ky, &why) == HANDS_E_REFUSED && why == HANDS_WHY_PASSWORD && !keys, "a key into a protected node: password");
        node_why = 0;
    }
    focus_field = 0;
    focus_secure = 0;
    /* (QA Round 7, O-1) a person-only app in front (the Store): every key refused, global shortcuts too, told as a
     * person-only place (the shell's field: false), never as a password */
    {
        HandsReq gk = { .call = HANDS_C_KEY, .text = "super+space", .text_len = 11 };
        int k0 = keys;
        focus_secure = 1; focus_field = 2;
        CHECK(call(":1.1", &gk, &why) == HANDS_E_REFUSED && why == HANDS_WHY_DENIED_NODE && keys == k0, "a person-only app in front: a global shortcut refused as hidden-from-agent");
        focus_secure = 0; focus_field = 0;
    }
    HandsReq ty2 = { .call = HANDS_C_TYPE, .text = "ab\tcd", .text_len = 5 };
    CHECK(call(":1.1", &ty2, &why) == HANDS_OK && typed == 4 && keys == 1, "a Tab typed as a key between the parts");
    /* the shell said nothing, but the node with the keyboard focus is in a handsDeny or protected node: refused natively */
    node_why = HANDS_WHY_DENIED_NODE;
    CHECK(call(":1.1", &ty, &why) == HANDS_E_REFUSED && why == HANDS_WHY_DENIED_NODE, "keys to a denied focused node refused in C");
    node_why = HANDS_WHY_PROTECTED;
    CHECK(call(":1.1", &ty, &why) == HANDS_E_REFUSED && why == HANDS_WHY_PASSWORD, "keys to a protected focused node refused in C");
    node_why = 0;
    /* a dialog that owns the keyboard and is the person's (the theme-trust sheet): Enter refused */
    HandsReq enter = { .call = HANDS_C_KEY, .text = "Return", .text_len = 6 };
    dialog_open = 1;
    CHECK(call(":1.1", &enter, &why) == HANDS_E_REFUSED && why == HANDS_WHY_DIALOG, "Enter on a protected dialog refused (the shell said so)");
    dialog_open = 2;
    dialog_node_why = HANDS_WHY_DENIED_NODE;
    CHECK(call(":1.1", &enter, &why) == HANDS_E_REFUSED && why == HANDS_WHY_DIALOG, "Enter on a protected dialog refused (its root checked in C)");
    dialog_node_why = 0;
    int k0 = keys;
    CHECK(call(":1.1", &enter, &why) == HANDS_OK && keys == k0 + 1, "Enter on an ordinary dialog goes");
    dialog_open = 0;
    /* F2: the whole key gate before every chord: "tab space" whose Tab lands in a denied control never presses it */
    HandsReq ts = { .call = HANDS_C_KEY, .text = "Tab space", .text_len = 9 };
    int kk = keys;
    focus_secure_after = 1;
    focus_calls = 0;
    CHECK(call(":1.1", &ts, &why) == HANDS_E_REFUSED && why == HANDS_WHY_PASSWORD && keys == kk + 1, "the Space after a Tab into a denied control is refused (%d keys)", keys - kk);
    HandsReq rp = { .call = HANDS_C_KEY, .text = "Tab", .text_len = 3, .repeat = 5 };
    kk = keys;
    focus_calls = 0;
    CHECK(call(":1.1", &rp, &why) == HANDS_E_REFUSED && keys == kk + 1, "every repeat gated too (%d keys)", keys - kk);
    HandsReq tt = { .call = HANDS_C_TYPE, .text = "a\tb", .text_len = 3 };
    int ty0 = typed;
    kk = keys;
    focus_calls = 0;
    CHECK(call(":1.1", &tt, &why) == HANDS_E_REFUSED && typed == ty0 + 1 && keys == kk, "typing: the gate runs before the Tab, not only after it");
    focus_secure_after = 0;
    /* F4: no paste of a secret: Ctrl+V, Shift+Insert and a middle click refused while the clipboard holds one */
    clip_secret = 1;
    HandsReq pv = { .call = HANDS_C_KEY, .text = "ctrl+v", .text_len = 6 };
    CHECK(call(":1.1", &pv, &why) == HANDS_E_REFUSED && why == HANDS_WHY_SENSITIVE_CLIP, "ctrl+v with a secret on the clipboard refused");
    HandsReq pi = { .call = HANDS_C_KEY, .text = "shift+Insert", .text_len = 12 };
    CHECK(call(":1.1", &pi, &why) == HANDS_E_REFUSED && why == HANDS_WHY_SENSITIVE_CLIP, "shift+Insert refused");
    HandsReq mc = { .call = HANDS_C_POINTER, .action = HANDS_P_MIDDLE, .x = 200, .y = 200 };
    CHECK(call(":1.1", &mc, &why) == HANDS_E_REFUSED && why == HANDS_WHY_SENSITIVE_CLIP, "a middle click refused");
    clip_secret = 0;
    /* the host refuses by the key it resolves to (a layout where "v" isn't KEY_V, or Ctrl+Insert…) */
    key_refuse = 1;
    HandsReq odd = { .call = HANDS_C_KEY, .text = "ctrl+q", .text_len = 6 };
    CHECK(call(":1.1", &odd, &why) == HANDS_E_REFUSED && why == HANDS_WHY_SENSITIVE_CLIP, "a paste the host resolved from its key code: refused");
    key_refuse = 0;
    CHECK(call(":1.1", &pv, &why) == HANDS_OK, "ctrl+v goes when the clipboard holds no secret");
    /* fail closed: after the agent's input, security-state actions refuse until the person's own click or key */
    CHECK(hands_active() && hands_agent_owns_input(), "just after the agent's key: the agent's");
    /* (2026-12-04) the camera and the microphone: a setting that is one call for on and off (a machine's microphone, a
     * USB camera or sound device for a machine, a rule that gives one by itself; ui/js_vm.c) is refused to the agent's
     * input only when it turns capture on */
    CHECK(hands_capture_on_refused(0, 1, HANDS_ORIGIN_OTHER), "capture: the agent's input never turns a machine's microphone or a USB camera on");
    CHECK(!hands_capture_on_refused(1, 0, HANDS_ORIGIN_OTHER) && !hands_capture_on_refused(0, 0, HANDS_ORIGIN_OTHER), "capture: turning it off, or leaving it off, is never refused");
    CHECK(!hands_capture_on_refused(1, 1, HANDS_ORIGIN_OTHER), "capture: one that is on already (another setting saved with it) is not turned on");
    /* a capture that names its device (a machine's input, LordOS Studio's camera): another device while it is on is
     * another source going on */
    CHECK(hands_capture_same(1, "alsa_input.usb-a", "alsa_input.usb-a") && hands_capture_same(1, "", "") && hands_capture_same(1, NULL, ""),
          "capture: on, and on the same device (the default is a device too)");
    CHECK(!hands_capture_same(1, "alsa_input.usb-a", "alsa_input.usb-b") && !hands_capture_same(1, "", "alsa_input.usb-b") && !hands_capture_same(1, "alsa_input.usb-a", ""),
          "capture: another device is not the same capture");
    CHECK(!hands_capture_same(0, "alsa_input.usb-a", "alsa_input.usb-a") && !hands_capture_same(0, "", ""), "capture: off before is never the same");
    CHECK(hands_capture_on_refused(hands_capture_same(1, "alsa_input.usb-a", "alsa_input.usb-b"), 1, HANDS_ORIGIN_OTHER), "capture: the agent's input never moves a machine's microphone to another device");
    CHECK(!hands_capture_on_refused(hands_capture_same(1, "alsa_input.usb-a", "alsa_input.usb-a"), 1, HANDS_ORIGIN_OTHER), "capture: the same device again (the output or the volume changed) goes");
    CHECK(!hands_capture_on_refused(hands_capture_same(1, "alsa_input.usb-a", "alsa_input.usb-b"), 0, HANDS_ORIGIN_OTHER), "capture: off with another device named is still off");
    CHECK(hands_capture_on_refused(hands_capture_same(0, "alsa_input.usb-a", "alsa_input.usb-a"), 1, HANDS_ORIGIN_OTHER), "capture: a live session that has it off decides, whatever the file says");
    /* since the agent's last act, for what an Android app opens some seconds after its click (droid/droidagent.h) */
    CHECK(hands_agent_age() >= 0 && hands_agent_age() < 5, "the agent acted just now");
    clock_ms += 600000;
    {
        HandsReq look = { .call = HANDS_C_WINDOWS };
        CHECK(call(":1.1", &look, &why) == HANDS_OK && hands_agent_age() >= 600, "a read is not an act: an agent that only looks never closes the person's camera");
    }
    CHECK(hands_agent_owns_input(), "time passing never gives it back");
    /* by origin (BUG-10 of the 0.8.9.6.2 QA): under the agent's sticky input the shell's own runs (its timers set by
     * the person or at the desktop's start, a theme's start) are not refused; the agent's runs and the unknown ones are */
    CHECK(!hands_delivering(), "nothing of the agent's is being delivered between its calls");
    CHECK(!hands_origin_refused(HANDS_ORIGIN_SHELL), "sticky: the shell's own refresh (an admin query) is not refused");
    CHECK(hands_origin_refused(HANDS_ORIGIN_AGENT), "sticky: a timer the agent's click set is refused");
    CHECK(hands_origin_refused(HANDS_ORIGIN_OTHER), "sticky: an unknown callback (an fs or admin answer) is refused");
    /* (security review of the watchdog recovery, 2026-12-06) a task the watchdog stopped: the shell's recovery
     * (ui/js.c after_stop, __lordStopped) schedules again what was queued, and never with more trust than the stopped
     * run had (ui/stoporigin.h). An agent-origin timer stopped inside the main loop's tick, a promise job of an agent's
     * run (hot_worst), the agent's delivered input, and a shell run stopped while the agent owns the input: the
     * recovery and everything it sets off are refused a person-only native */
    {
        int t = stop_origin_note(HANDS_ORIGIN_SHELL, HANDS_ORIGIN_AGENT, 1, HANDS_ORIGIN_AGENT, 0);
        CHECK(t == HANDS_ORIGIN_AGENT && hands_origin_refused(stop_origin_recovery(t)),
              "watchdog stop: an agent-origin timer's recovery runs as the agent's, refused");
        t = stop_origin_note(HANDS_ORIGIN_SHELL, HANDS_ORIGIN_OTHER, 1, HANDS_ORIGIN_AGENT, 0);
        CHECK(hands_origin_refused(stop_origin_recovery(t)), "watchdog stop: in a tick where an agent's callback ran, refused");
        t = stop_origin_note(HANDS_ORIGIN_SHELL, HANDS_ORIGIN_SHELL, 0, HANDS_ORIGIN_SHELL, 1);
        CHECK(t == HANDS_ORIGIN_AGENT, "watchdog stop: during the agent's delivered input, the agent's");
        t = stop_origin_note(HANDS_ORIGIN_SHELL, HANDS_ORIGIN_SHELL, 1, HANDS_ORIGIN_SHELL, 0);
        CHECK(stop_origin_recovery(t) != HANDS_ORIGIN_SHELL && hands_origin_refused(stop_origin_recovery(t)),
              "watchdog stop: even a shell run's recovery is never the shell's own: refused while the agent owns the input");
        t = stop_origin_note(HANDS_ORIGIN_AGENT, HANDS_ORIGIN_SHELL, 1, HANDS_ORIGIN_SHELL, 0);
        CHECK(t == HANDS_ORIGIN_AGENT, "watchdog stop: an agent's stop not yet recovered is not lowered by a shell stop after it");
        CHECK(stop_origin_note(HANDS_ORIGIN_SHELL, 7, 0, 0, 0) == HANDS_ORIGIN_AGENT, "watchdog stop: an unknown origin counts as the agent's");
    }
    /* (review 2026-12-05) the capture rule fails closed: under the agent's sticky input even the shell's own run does not
     * turn a microphone or a camera on, unlike the named list */
    CHECK(hands_capture_on_refused(0, 1, HANDS_ORIGIN_SHELL) && hands_capture_on_refused(0, 1, HANDS_ORIGIN_AGENT),
          "capture: under the agent's sticky input, refused whatever the run's origin");
    hands_person_input();
    CHECK(hands_agent_owns_input(), "nor the person's motion");
    hands_person_press();
    CHECK(!hands_agent_owns_input(), "the person's own click or key: theirs again");
    CHECK(!hands_capture_on_refused(0, 1, HANDS_ORIGIN_OTHER) && !hands_capture_on_refused(1, 0, HANDS_ORIGIN_OTHER), "capture: the person's own click turns it on, and off");
    CHECK(!hands_capture_on_refused(hands_capture_same(1, "alsa_input.usb-a", "alsa_input.usb-b"), 1, HANDS_ORIGIN_OTHER), "capture: and chooses another microphone");
    CHECK(!hands_origin_refused(HANDS_ORIGIN_OTHER) && !hands_origin_refused(HANDS_ORIGIN_SHELL), "the person's again: callbacks and the shell's runs go");
    CHECK(!hands_origin_refused(stop_origin_recovery(stop_origin_note(HANDS_ORIGIN_SHELL, HANDS_ORIGIN_SHELL, 1, HANDS_ORIGIN_SHELL, 0))),
          "watchdog stop: the person's again: a shell run's recovery goes");
    CHECK(hands_origin_refused(stop_origin_recovery(stop_origin_note(HANDS_ORIGIN_SHELL, HANDS_ORIGIN_AGENT, 1, HANDS_ORIGIN_AGENT, 0))),
          "watchdog stop: an agent-origin task's recovery stays refused after the person's click");
    CHECK(hands_origin_refused(HANDS_ORIGIN_AGENT), "a timer the agent's click set stays the agent's after the person's click");
    /* (review 2026-12-05) an agent-origin chain (its click started a timer or a promise that awaits) asks for a capture
     * after the person pressed a key meanwhile: still the agent's, refused like the named list (hands_origin_refused) */
    CHECK(hands_capture_on_refused(0, 1, HANDS_ORIGIN_AGENT), "capture: an agent-origin async chain is refused after the person's key");
    CHECK(!hands_capture_on_refused(1, 1, HANDS_ORIGIN_AGENT) && !hands_capture_on_refused(1, 0, HANDS_ORIGIN_AGENT) && !hands_capture_on_refused(0, 0, HANDS_ORIGIN_AGENT),
          "capture: an agent-origin run that leaves it on, or turns it off, is never refused");
    CHECK(!hands_capture_on_refused(0, 1, HANDS_ORIGIN_SHELL) && !hands_capture_on_refused(0, 1, HANDS_ORIGIN_OTHER),
          "capture: the person's own run, or a callback, after the person's key goes");
    clock_ms += 4000;                       /* past the pause the person's input asks for */
    CHECK(call(":1.1", &pv, &why) == HANDS_OK && hands_agent_owns_input(), "the agent's key again: the agent's");
    CHECK(hands_capture_on_refused(0, 1, HANDS_ORIGIN_OTHER) && !hands_capture_on_refused(1, 0, HANDS_ORIGIN_OTHER), "capture: the agent's again: on refused, off not");
    hands_gone(":1.1");
    CHECK(!hands_active() && hands_agent_owns_input(), "the agent disconnecting never gives the input back");
    hands_hello(":1.1", "Claude Code", "");
    hands_answer(":1.1", 1);
    clock_ms += 4000;
    keys_why = HANDS_WHY_PROMPT;
    CHECK(call(":1.1", &ty, &why) == HANDS_E_REFUSED && why == HANDS_WHY_PROMPT, "an authentication prompt takes no agent keys");
    keys_why = 0;

    /* QA 2026-12-13, H-1: Settings → Android (a person-only page), its "Stop when idle" list opened by the person's
     * pointer. No node has the keyboard focus (the shell's "focus" answer names none), the list takes the keys as a
     * listener: lord-server finds it in the popover layer and refuses every key and text; the answer is the refusal */
    {
        static const char *const names[] = { "Down", "Up", "Return", "space", "KP_Enter", "Escape", "Tab", "a" };
        pop_root = popup_scene(0, 1);
        CHECK(call(":1.1", &enter, &why) == HANDS_OK && call(":1.1", &ty, &why) == HANDS_OK, "a person-only page with no list open: keys and text go to what has the focus (the sidebar's field)");
        pop_root = popup_scene(1, 1);
        for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
            HandsReq k = { .call = HANDS_C_KEY, .text = (char *)names[i], .text_len = strlen(names[i]) };
            int n0 = keys, rc = call(":1.1", &k, &why);
            CHECK(rc == HANDS_E_REFUSED && why == HANDS_WHY_DENIED_NODE && keys == n0, "a person-only page's list is open: key %s refused, nothing sent (rc %d, why %d)", names[i], rc, why);
        }
        int n0 = typed, rc = call(":1.1", &ty, &why);
        CHECK(rc == HANDS_E_REFUSED && why == HANDS_WHY_DENIED_NODE && typed == n0, "and text: refused, nothing typed (rc %d, why %d)", rc, why);
        pop_root = popup_scene(1, 0);
        CHECK(call(":1.1", &enter, &why) == HANDS_OK, "a free page's list: the agent's keys go in");
        pop_root = popup_scene(1, 3);
        CHECK(call(":1.1", &enter, &why) == HANDS_E_REFUSED && why == HANDS_WHY_NEVER, "a never page's list: refused as never");
        /* QA's sequence on Files' context menu, opened by the person, with a never row: Down x3, Return, then text */
        pop_root = menu_scene(3);
        {
            static const char *const seq[] = { "Down", "Down", "Down", "Return", "Up", "space", "F2" };
            for (size_t i = 0; i < sizeof seq / sizeof seq[0]; i++) {
                HandsReq k = { .call = HANDS_C_KEY, .text = (char *)seq[i], .text_len = strlen(seq[i]) };
                int n0 = keys, rc = call(":1.1", &k, &why);
                CHECK(rc == HANDS_E_REFUSED && why == HANDS_WHY_NEVER && keys == n0, "a menu drawn in place with a never row is open: key %s refused, nothing sent (rc %d, why %d)", seq[i], rc, why);
            }
            int n0 = typed, rc = call(":1.1", &ty, &why);
            CHECK(rc == HANDS_E_REFUSED && why == HANDS_WHY_NEVER && typed == n0, "and text: refused, nothing typed (rc %d, why %d)", rc, why);
        }
        pop_root = menu_scene(0);
        CHECK(call(":1.1", &enter, &why) == HANDS_OK, "the same menu with only free rows: the agent's keys go in");
        /* (QA Round 7, K-1/HL-1) Luna's Files menu, drawn in place by the skin with a final row (Empty Trash, Delete
         * Immediately): lord-server refuses the agent's Return, space and Down from the marks alone; the theme's own JS
         * check (agentKey) is never asked here, it is a second layer */
        pop_root = menu_scene_final(1);
        {
            static const char *const seq[] = { "Return", "space", "Down", "KP_Enter" };
            for (size_t i = 0; i < sizeof seq / sizeof seq[0]; i++) {
                HandsReq k = { .call = HANDS_C_KEY, .text = (char *)seq[i], .text_len = strlen(seq[i]) };
                int n0 = keys, rc = call(":1.1", &k, &why);
                CHECK(rc == HANDS_E_REFUSED && why == HANDS_WHY_FINAL && keys == n0, "a skin's menu in place with a final row: key %s refused in C, nothing sent (rc %d, why %d)", seq[i], rc, why);
            }
        }
        /* (QA Round 7 review) a danger-only row (rowFinal 'auto', 2) in a skin's menu that says handsMarks: the same as
         * LordOS's own menus, final in the window the person lent (refused from the marks alone) and an ordinary row
         * elsewhere (Files' "Stop sharing": the agent may choose it, as it may click it) */
        pop_root = menu_scene_final(2);
        menu_lent(1);
        {
            static const char *const seq[] = { "Return", "space", "Down" };
            for (size_t i = 0; i < sizeof seq / sizeof seq[0]; i++) {
                HandsReq k = { .call = HANDS_C_KEY, .text = (char *)seq[i], .text_len = strlen(seq[i]) };
                int n0 = keys, rc = call(":1.1", &k, &why);
                CHECK(rc == HANDS_E_REFUSED && why == HANDS_WHY_FINAL && keys == n0, "a skin's menu in the lent window with a danger-only row: key %s refused in C (rc %d, why %d)", seq[i], rc, why);
            }
        }
        menu_lent(0);
        CHECK(call(":1.1", &enter, &why) == HANDS_OK, "the same danger-only row outside a lent window: an ordinary row, as in LordOS's menus");
        pop_root = menu_scene_final(0);
        /* a theme's menu that nothing classified (no handsPopup), free rows only as far as anyone can tell: refused */
        pop_root = unmarked_scene(0, 0, 0);
        {
            static const char *const seq[] = { "Down", "Return", "space", "a" };
            for (size_t i = 0; i < sizeof seq / sizeof seq[0]; i++) {
                HandsReq k = { .call = HANDS_C_KEY, .text = (char *)seq[i], .text_len = strlen(seq[i]) };
                int n0 = keys, rc = call(":1.1", &k, &why);
                CHECK(rc == HANDS_E_REFUSED && why == HANDS_WHY_DENIED_NODE && keys == n0, "an unmarked menu of a theme is open: key %s refused, nothing sent (rc %d, why %d)", seq[i], rc, why);
            }
            int n0 = typed, rc = call(":1.1", &ty, &why);
            CHECK(rc == HANDS_E_REFUSED && why == HANDS_WHY_DENIED_NODE && typed == n0, "and text: refused, nothing typed (rc %d, why %d)", rc, why);
        }
        /* the text field with the keys inside that surface (the launcher's search field): the one thing that lifts it */
        pop_root = unmarked_scene(1, 0, 0);
        {
            HandsReq dn = { .call = HANDS_C_KEY, .text = (char *)"Down", .text_len = 4 };
            CHECK(call(":1.1", &dn, &why) == HANDS_OK && call(":1.1", &ty, &why) == HANDS_OK, "an unmarked surface whose own text field has the keys: keys and text go in");
        }
        pop_root = unmarked_scene(1, 3, 0);
        CHECK(call(":1.1", &enter, &why) == HANDS_E_REFUSED && why == HANDS_WHY_NEVER, "the field mark lifts nothing else: a never row there still refuses (why %d)", why);
        pop_root = unmarked_scene(1, 0, 1);
        CHECK(call(":1.1", &ty, &why) == HANDS_E_REFUSED && why == HANDS_WHY_PASSWORD, "nor a protected surface (why %d)", why);
        pop_root = unmarked_scene(1, 0, 0); keys_why = HANDS_WHY_PASSWORD;
        CHECK(call(":1.1", &ty, &why) == HANDS_E_REFUSED && why == HANDS_WHY_PASSWORD, "nor a secret field's own refusal (why %d)", why);
        keys_why = 0;
        /* Enter in a search surface whose field has the keys: it runs the lit result, so the surface says which row
         * that is (handsSelected) and lord-server asks it; other keys and text go on */
        {
            HandsReq dn = { .call = HANDS_C_KEY, .text = (char *)"Down", .text_len = 4 };
            HandsReq kp = { .call = HANDS_C_KEY, .text = (char *)"KP_Enter", .text_len = 8 };
            HandsReq nl = { .call = HANDS_C_TYPE, .text = (char *)"shut down\n", .text_len = 10 };
            pop_root = search_scene(0);
            int n0 = keys;
            CHECK(call(":1.1", &enter, &why) == HANDS_E_REFUSED && why == HANDS_WHY_DENIED_NODE && keys == n0, "search: the surface reports no lit row: the agent's Enter is refused, nothing sent (why %d)", why);
            CHECK(call(":1.1", &kp, &why) == HANDS_E_REFUSED && call(":1.1", &dn, &why) == HANDS_OK && call(":1.1", &ty, &why) == HANDS_OK, "search: KP_Enter too; Down and text go on");
            pop_root = search_scene(SS_LIT);
            CHECK(call(":1.1", &enter, &why) == HANDS_OK, "search: the lit result is an ordinary one: the agent's Enter goes in");
            pop_root = search_scene(SS_LIT | SS_FINAL);
            n0 = keys; int t0 = typed;
            CHECK(call(":1.1", &enter, &why) == HANDS_E_REFUSED && why == HANDS_WHY_FINAL && keys == n0, "search: the lit result is final (Log out, Shut Down): Enter refused, nothing sent (why %d)", why);
            int rc = call(":1.1", &nl, &why);
            CHECK(rc == HANDS_E_REFUSED && why == HANDS_WHY_FINAL && keys == n0 && typed == t0 + 9, "search: typed text ending in a newline: the words go in, the Enter is refused (rc %d, why %d, typed %d)", rc, why, typed - t0);
            CHECK(call(":1.1", &dn, &why) == HANDS_OK && call(":1.1", &ty, &why) == HANDS_OK, "search: with a final result lit the agent still types and moves");
            /* (QA round 8, A-3) the lit result opens an app only the person opens: its row says the reason open_app gives */
            search_final_why(2);
            n0 = keys;
            CHECK(call(":1.1", &enter, &why) == HANDS_E_REFUSED && why == HANDS_WHY_DENIED_NODE && keys == n0, "search: a person-only app's result: Enter refused as hidden-from-agent (why %d)", why);
            search_final_why(1);
            CHECK(call(":1.1", &enter, &why) == HANDS_E_REFUSED && why == HANDS_WHY_NEVER && keys == n0, "search: a never app's result: Enter refused as person-only (why %d)", why);
            search_final_why(0);
            pop_root = search_scene(SS_LIT | SS_DENY);
            CHECK(call(":1.1", &dn, &why) == HANDS_E_REFUSED, "search: a person-only result refuses every key, as any row of the person's there");
            pop_root = search_scene(SS_LIT | SS_INNER);
            CHECK(call(":1.1", &enter, &why) == HANDS_E_REFUSED && why == HANDS_WHY_FINAL, "search: a final control inside the lit row counts");
            pop_root = search_scene(SS_LIT | SS_BOX);
            CHECK(call(":1.1", &enter, &why) == HANDS_E_REFUSED && why == HANDS_WHY_FINAL, "search: a final box around the lit row counts");
            pop_root = search_scene(SS_LIT | SS_HIDDEN);
            CHECK(call(":1.1", &enter, &why) == HANDS_E_REFUSED && why == HANDS_WHY_DENIED_NODE, "search: a lit row that is not shown reports nothing");
            /* a classified menu and a window's own field are not this rule's */
            pop_root = menu_scene(0);
            CHECK(call(":1.1", &enter, &why) == HANDS_OK, "search: a classified menu of free rows keeps the agent's Enter");
            pop_root = popup_scene(0, 0);
            CHECK(call(":1.1", &enter, &why) == HANDS_OK, "search: nothing open, a window's field: Enter goes in");
        }
        {
            pop_root = popup_scene(0, 0);
            focus_bare = 1;
            int n0 = typed, rc = call(":1.1", &ty, &why);
            CHECK(rc == HANDS_E_REFUSED && typed == n0, "the key gate: an answer about the focus that does not say it is allowed allows nothing (rc %d, why %d)", rc, why);
            focus_bare = 0;
            CHECK(call(":1.1", &ty, &why) == HANDS_OK, "the key gate: and with it, the text goes in");
        }
        /* the person's own Enter on what an agent lit (review 2026-12-14): held back while the last input was the
         * agent's and the lit result is one its own Enter is refused; any other key or click of theirs frees it */
        {
            HandsReq dn = { .call = HANDS_C_KEY, .text = (char *)"Down", .text_len = 4 };
            pop_root = search_scene(SS_LIT | SS_FINAL);
            hands_person_press();
            CHECK(!hands_person_enter_held(KEY_ENTER, 1) && !hands_person_enter_held(KEY_ENTER, 0), "person's Enter: their own input was the last: a final result lit runs for them");
            CHECK(call(":1.1", &dn, &why) == HANDS_OK, "person's Enter: the agent moves the selection");
            CHECK(hands_person_enter_held(KEY_ENTER, 1) && hands_person_enter_held(KEY_ENTER, 2) && hands_person_enter_held(KEY_ENTER, 0), "person's Enter: after the agent's key, on a final result: held back, with its repeat and its release");
            CHECK(hands_person_enter_held(KEY_KPENTER, 1) && hands_person_enter_held(KEY_KPENTER, 0), "person's Enter: a held Enter is not their input: the next is held too (the keypad's as well)");
            CHECK(!hands_person_enter_held(KEY_DOWN, 1) && !hands_person_enter_held(KEY_A, 1), "person's Enter: no other key is held");
            hands_person_press();
            CHECK(!hands_person_enter_held(KEY_ENTER, 1) && !hands_person_enter_held(KEY_ENTER, 0), "person's Enter: after another key or a click of theirs it is theirs again");
            CHECK(call(":1.1", &ty, &why) == HANDS_OK && hands_person_enter_held(KEY_ENTER, 1), "person's Enter: the agent types again: held again");
            hands_person_enter_held(KEY_ENTER, 0);
            pop_root = search_scene(SS_LIT);
            CHECK(!hands_person_enter_held(KEY_ENTER, 1) && !hands_person_enter_held(KEY_ENTER, 0), "person's Enter: an ordinary result the agent lit runs at their Enter");
            pop_root = search_scene(0);
            CHECK(hands_person_enter_held(KEY_ENTER, 1) && hands_person_enter_held(KEY_ENTER, 0), "person's Enter: a surface that does not say what is lit: held (fail closed)");
            pop_root = search_scene(SS_LIT | SS_FINAL);
            CHECK(hands_person_enter_held(KEY_ENTER, 1), "person's Enter: held at the press");
            pop_root = popup_scene(0, 0);
            CHECK(hands_person_enter_held(KEY_ENTER, 0) && !hands_person_enter_held(KEY_ENTER, 1), "person's Enter: the release follows its press whatever changed; with no search open nothing is held");
            hands_person_enter_held(KEY_ENTER, 0);
            hands_person_press();
        }
        pop_root = NULL;
    }

    /* an allowlisted screenshot */
    const char *allow[] = { "notes" };
    hands_serve(1, allow, 1);
    HandsReq sh = { .call = HANDS_C_SHOT, .shot = HANDS_SHOT_DISPLAY, .maxdim = 800 };
    CHECK(call(":1.1", &sh, &why) == HANDS_E_REFUSED && why == HANDS_WHY_ALLOWLIST && !shots, "the whole screen refused with an allowlist");
    HandsReq rg = { .call = HANDS_C_SHOT, .shot = HANDS_SHOT_REGION, .x = 0, .y = 100, .w = 1000, .h = 400, .maxdim = 800 };
    region_inside = 0;
    CHECK(call(":1.1", &rg, &why) == HANDS_E_REFUSED && why == HANDS_WHY_ALLOWLIST && !shots, "a region over other windows refused");
    region_inside = 1;
    black_n = 1;
    CHECK(call(":1.1", &rg, &why) == HANDS_OK && shots == 1 && last_black == 2, "a region showing an allowed window, the rest blacked out");
    HandsReq ww = { .call = HANDS_C_SHOT, .shot = HANDS_SHOT_WINDOW, .maxdim = 800 };
    snprintf(ww.window, sizeof ww.window, "notes");
    CHECK(call(":1.1", &ww, &why) == HANDS_OK && shots == 2 && last_black == 2, "a window, the others blacked out");
    CHECK(shot_nalso == 2 && shot_also0 == 31, "a window's sheets painted over it (Settings → Wallpaper's sheet): %d", shot_nalso);
    hands_serve(1, NULL, 0);
    black_n = 0;
    /* a zoom at the edge: the part on the desktop (a window that runs off the screen), never "outside" for what shows */
    HandsReq ed = { .call = HANDS_C_SHOT, .shot = HANDS_SHOT_REGION, .x = 1100, .y = 700, .w = 400, .h = 300, .maxdim = 1024 };
    CHECK(call(":1.1", &ed, &why) == HANDS_OK && shot_x == 1100 && shot_y == 700 && shot_w == 180 && shot_h == 100,
          "a region partly off the desktop: its part on it (%.0f,%.0f %.0fx%.0f)", shot_x, shot_y, shot_w, shot_h);
    HandsReq off = { .call = HANDS_C_SHOT, .shot = HANDS_SHOT_REGION, .x = 1300, .y = 100, .w = 50, .h = 50, .maxdim = 1024 };
    int before = shots;
    CHECK(call(":1.1", &off, &why) == HANDS_E_REFUSED && why == HANDS_WHY_OUTSIDE && shots == before, "a region wholly off the desktop: outside");

    /* rate */
    int limited = 0;
    for (int i = 0; i < 60; i++) {
        char *out = NULL;
        uint8_t *png = NULL;
        size_t n = 0;
        if (hands_call(":1.1", &r, &out, &png, &n, &why) == HANDS_E_RATE) limited++;
        free(out);
        free(png);
    }
    CHECK(limited > 30, "rate limited: %d", limited);
    clock_ms += 10000;

    /* Stop, a new connection, the panic key */
    hands_stop("stop");
    CHECK(call(":1.1", &r, &why) == HANDS_E_STOPPED, "stopped");
    CHECK(hands_hello(":1.1", "Claude Code", "") == HANDS_E_STOPPED, "a stopped connection stays stopped");
    CHECK(hands_hello(":1.3", "Claude Code", "") == HANDS_E_ASKING, "a new connection asks again");
    hands_panic();
    CHECK(!hands_on() && call(":1.3", &r, &why) == HANDS_E_OFF, "the panic key turns Hands off");
    hands_qa(1);
    CHECK(hands_hello(":1.4", "QA", "") == HANDS_OK, "the QA desktop grants with no prompt");
    hands_qa(0);
    hands_lost();
}

/* random bodies for every method: nothing crashes, nothing parses that shouldn't */
static void fuzz(void) {
    static const char *const members[] = { "Hello", "Status", "Windows", "ReadWindow", "Find", "Pointer", "Scroll", "Key", "Type",
                                           "SetValue", "Screenshot", "OpenApp", "OpenPath", "CloseWindow", "AppLog", "Handoff", "Handoff2", "Events", "Nope" };
    static const char *const sigs[] = { "", "s", "ss", "ssu", "ssiiii", "siisu", "su", "siiiiu", "u", "i", "as", "ay", "sss", "v", "sssu", "sssuusii", "tu" };
    static const char *const strs[] = { "", "ref_1", "left_click", "ctrl+s", "window:notes", "display", "/home/x", "all", "up",
                                        "notes", "\xff\xfe", "a\x01", "../..", "ref_99999999999", "interactive", "Return" };
    unsigned seed = 12345;
    int parsed = 0;
    hands_init(&host);
    hands_serve(1, NULL, 0);
    hands_qa(1);
    hands_hello(":9.9", "Fuzz", "");
    for (int it = 0; it < 30000; it++) {
        seed = seed * 1103515245u + 12345u;
        const char *mem = members[(seed >> 8) % (sizeof members / sizeof members[0])];
        const char *sig = sigs[(seed >> 13) % (sizeof sigs / sizeof sigs[0])];
        DBuf body;
        dw_init(&body);
        for (const char *t = sig; *t; t++) {
            seed = seed * 1103515245u + 12345u;
            if (*t == 's') dw_str(&body, strs[(seed >> 9) % (sizeof strs / sizeof strs[0])]);
            else if (*t == 'u') dw_u32(&body, (seed >> 7) % 3 ? (seed >> 11) % 40 : seed);
            else if (*t == 't') dw_u64(&body, (seed >> 7) % 3 ? (seed >> 11) % 400 : ((uint64_t)seed << 32) | seed);
            else if (*t == 'i') dw_i32(&body, (int32_t)((seed >> 7) % 3 ? (seed >> 11) % 2000 : seed));
            else if (*t == 'a') { size_t m = dw_arr_begin(&body, 4); dw_str(&body, "x"); dw_arr_end(&body, m); t++; }
            else if (*t == 'v') { dw_variant(&body, "u"); dw_u32(&body, 1); }
        }
        DHdr h = { .type = DBUS_CALL, .path = HANDS_BUS_PATH, .iface = HANDS_BUS_IFACE, .member = mem, .dest = HANDS_BUS_NAME,
                   .sig = sig[0] ? sig : NULL, .serial = (uint32_t)it + 1 };
        DBuf raw;
        dw_init(&raw);
        if (dbus_build(&h, &body, &raw)) { dw_free(&raw); dw_free(&body); continue; }
        /* flip a byte of the body now and then: the strict reader refuses or the checks do */
        if (it % 7 == 0 && raw.n > 40) raw.p[16 + (seed % (raw.n - 16))] ^= (uint8_t)(seed >> 3);
        DMsg m;
        if (!dbus_msg_parse(raw.p, raw.n, &m)) {
            HandsReq r;
            if (!handsbus_parse(&m, &r)) {
                parsed++;
                int why = 0;
                char *out = NULL;
                uint8_t *png = NULL;
                size_t n = 0;
                if (r.call != HANDS_C_HELLO) hands_call(":9.9", &r, &out, &png, &n, &why);
                if (r.call == HANDS_C_HANDOFF) hands_resume();      /* a turn begun: the person's Done, so the fuzz goes on */
                free(out);
                free(png);
                clock_ms += 1000;
            }
            dbus_msg_free(&m);
        }
        dw_free(&raw);
        dw_free(&body);
    }
    CHECK(parsed > 500, "the fuzz parsed some good calls: %d", parsed);
    hands_qa(0);
    hands_lost();
}

/* ---- on a private bus ---- */

static char status_path[PATH_MAX];
static void stand_in(const char *addr, int ready) {
    setenv("DBUS_SESSION_BUS_ADDRESS", addr, 1);
    hands_init(&host);
    hands_serve(1, NULL, 0);
    DConn c;
    int fd = dbus_connect_session();
    if (fd < 0 || dbus_open_fds(&c, fd, 3000)) _exit(1);      /* as the portal's: ProcessFD comes as an fd */
    DBuf b;
    dw_init(&b);
    dw_str(&b, HANDS_BUS_NAME);
    dw_u32(&b, 4);
    DHdr h = { .type = DBUS_CALL, .path = "/org/freedesktop/DBus", .iface = "org.freedesktop.DBus", .member = "RequestName",
               .dest = "org.freedesktop.DBus", .sig = "su" };
    DMsg m;
    if (dbus_wait_reply(&c, dbus_send(&c, &h, &b), &m, 3000) != 1) _exit(1);
    dbus_msg_free(&m);
    dw_free(&b);
    /* the portal's name too, as on the real connection: a call to it must never reach Hands */
    dw_init(&b);
    dw_str(&b, "org.freedesktop.portal.Desktop");
    dw_u32(&b, 4);
    if (dbus_wait_reply(&c, dbus_send(&c, &h, &b), &m, 3000) != 1) _exit(1);
    dbus_msg_free(&m);
    dw_free(&b);
    if (write(ready, "r", 1) != 1) _exit(1);
    close(ready);
    for (;;) {
        int r;
        while ((r = dbus_next(&c, &m)) == 1) {
            if ((m.type == DBUS_RETURN || m.type == DBUS_ERROR) && m.reply_serial) handsbus_reply(&c, &m);
            else if (m.type == DBUS_CALL && m.path && !strcmp(m.path, HANDS_BUS_PATH)) handsbus_call(&c, &m);
            dbus_msg_free(&m);
            char *st = hands_status_json();
            FILE *f = st ? fopen(status_path, "w") : NULL;
            if (f) { fputs(st, f); fclose(f); }
            free(st);
        }
        if (r < 0 || dbus_flush(&c) < 0) _exit(0);
        struct timespec ts = { 0, 5000000 };
        nanosleep(&ts, NULL);
    }
}

static int hello_to(DConn *c, DMsg *m, const char *dest) {
    DBuf q;
    dw_init(&q);
    dw_str(&q, "Claude Code");
    DHdr h = { .type = DBUS_CALL, .path = HANDS_BUS_PATH, .iface = HANDS_BUS_IFACE, .member = "Hello", .dest = dest, .sig = "s" };
    int r = dbus_wait_reply(c, dbus_send(c, &h, &q), m, 3000);
    dw_free(&q);
    return r;
}
static char portal_err[128];
static int hello(DConn *c, DMsg *m) {
    /* first through the portal's name (a Flatpak's proxy lets that one through): refused before anything */
    DMsg pm;
    int pr = hello_to(c, &pm, "org.freedesktop.portal.Desktop");
    snprintf(portal_err, sizeof portal_err, "%s", pr == 0 && pm.error ? pm.error : "answered");
    if (pr >= 0) dbus_msg_free(&pm);
    return hello_to(c, m, HANDS_BUS_NAME);
}

/* the stand-in's status once it has recorded the caller: it writes the file after each message, and the caller's
 * program comes in a later one (its pidfd's answer), so the first Hello's reply can come before it. Waits for it with
 * a deadline, while the connection is still open (a closed one may leave the list), never a fixed sleep */
static char bus_status[2048];
static void wait_caller_recorded(void) {
    bus_status[0] = 0;
    for (int i = 0; i < 1000; i++) {                     /* 10 s */
        FILE *f = fopen(status_path, "r");
        if (f) { size_t k = fread(bus_status, 1, sizeof bus_status - 1, f); bus_status[k] = 0; fclose(f); }
        if (strstr(bus_status, "\"exe\":\"")) return;
        struct timespec ts = { 0, 10000000 };
        nanosleep(&ts, NULL);
    }
}

static void bus_round(const char *dir, int delta, int *rc, char *state, size_t n, char *err, size_t en) {
    char conf[PATH_MAX], sock[PATH_MAX], addr[PATH_MAX + 16];
    snprintf(conf, sizeof conf, "%s/bus.conf", dir);
    snprintf(sock, sizeof sock, "%s/bus", dir);
    snprintf(addr, sizeof addr, "unix:path=%s", sock);
    snprintf(status_path, sizeof status_path, "%s/status.json", dir);
    unlink(sock);
    unlink(status_path);
    FILE *f = fopen(conf, "w");
    if (!f) return;
    fprintf(f, "<!DOCTYPE busconfig PUBLIC \"-//freedesktop//DTD D-Bus Bus Configuration 1.0//EN\" "
               "\"http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd\">\n"
               "<busconfig><type>session</type><listen>%s</listen><auth>EXTERNAL</auth>"
               "<policy context=\"default\"><allow send_destination=\"*\"/><allow receive_sender=\"*\"/><allow own=\"*\"/><allow user=\"*\"/></policy></busconfig>\n", addr);
    fclose(f);
    pid_t daemon = fork();
    if (!daemon) {
        int null = open("/dev/null", O_RDWR);
        dup2(null, 1);
        char arg[PATH_MAX + 16];
        snprintf(arg, sizeof arg, "--config-file=%s", conf);
        execl("/usr/bin/dbus-daemon", "dbus-daemon", arg, "--nofork", "--nopidfile", (char *)NULL);
        _exit(127);
    }
    for (int i = 0; i < 100 && access(sock, F_OK); i++) { struct timespec ts = { 0, 20000000 }; nanosleep(&ts, NULL); }
    int rp[2];
    if (pipe(rp)) return;
    pid_t srv = fork();
    if (!srv) { close(rp[0]); uid_delta = delta; stand_in(addr, rp[1]); _exit(0); }
    close(rp[1]);
    char ch;
    CHECK(read(rp[0], &ch, 1) == 1, "the stand-in owns " HANDS_BUS_NAME);
    close(rp[0]);
    setenv("DBUS_SESSION_BUS_ADDRESS", addr, 1);
    DConn c;
    int fd = dbus_connect_session();
    *rc = -2;
    if (fd >= 0 && !dbus_open(&c, fd, 3000)) {
        DMsg m;
        *rc = hello(&c, &m);
        if (*rc == 1) { DRd d; dr_init(&d, &m); snprintf(state, n, "%s", dr_str(&d, NULL)); }
        if (*rc == 0) snprintf(err, en, "%s", m.error ? m.error : "");
        if (*rc >= 0) dbus_msg_free(&m);
        if (*rc == 1) wait_caller_recorded();
        dbus_close(&c);
    }
    kill(srv, SIGTERM);
    kill(daemon, SIGTERM);
    waitpid(srv, NULL, 0);
    waitpid(daemon, NULL, 0);
    unlink(conf);
    unlink(sock);
}

static void on_bus(void) {
    if (access("/usr/bin/dbus-daemon", X_OK)) { printf("hands-test: bus part skipped: needs dbus-daemon\n"); return; }
    char dir[] = "/tmp/hands-test-XXXXXX";
    if (!mkdtemp(dir)) return;
    int rc;
    char state[64] = "", err[128] = "";
    bus_round(dir, 0, &rc, state, sizeof state, err, sizeof err);
    CHECK(rc == 1 && !strcmp(state, "asking"), "the same user: Hello answered (the prompt): rc %d [%s] %s", rc, state, err);
    CHECK(!strcmp(portal_err, "org.freedesktop.DBus.Error.UnknownObject"), "Hands1 through the portal's name: refused (%s)", portal_err);
    /* the program that opened the connection, from its pidfd: this test itself, in the build folder (no system one) */
    char self[PATH_MAX];
    const char *st = bus_status;
    ssize_t l = readlink("/proc/self/exe", self, sizeof self - 1);
    if (l > 0) self[l] = 0;
    unlink(status_path);
    char want[PATH_MAX + 32];
    snprintf(want, sizeof want, "\"exe\":\"%s\"", self);
    if (strstr(st, "\"exe\":\"\"")) printf("hands-test: this dbus-daemon gives no ProcessFD: the program stays unknown\n");
    else CHECK(strstr(st, want) != NULL, "the caller's program through its pidfd: %s", st);
    state[0] = err[0] = 0;
    bus_round(dir, 1, &rc, state, sizeof state, err, sizeof err);
    CHECK(rc == 0 && !strcmp(err, HANDS_ERR_ACCESS), "another user refused before anything runs: rc %d [%s]", rc, err);
    rmdir(dir);
}

/* the program path of a pidfd (for the prompt, reported): this process, one that ended */
static void pidfds(void) {
    char exe[HANDS_EXE_MAX], self[PATH_MAX];
    int me = (int)syscall(SYS_pidfd_open, getpid(), 0);
    ssize_t l = readlink("/proc/self/exe", self, sizeof self - 1);
    if (l > 0) self[l] = 0;
    CHECK(me >= 0 && !handsbus_exe_of_pidfd(me, exe, sizeof exe) && !strcmp(exe, self), "this test's program path: [%s]", exe);
    close(me);
    pid_t p = fork();
    if (!p) { pause(); _exit(0); }
    int fd = (int)syscall(SYS_pidfd_open, p, 0);
    kill(p, SIGKILL);
    waitpid(p, NULL, 0);
    CHECK(fd >= 0 && handsbus_exe_of_pidfd(fd, exe, sizeof exe) == -1 && !exe[0], "a process that ended: nothing (its grant ends with it)");
    if (fd >= 0) close(fd);
    CHECK(handsbus_exe_of_pidfd(-1, exe, sizeof exe) == -1, "no pidfd, no path");
}

/* the screenshot's marks: fail closed */
static Node nodes[1200];
static Node *get(int id) { return id > 0 && id < 1200 ? &nodes[id] : NULL; }
static void add(Node *p, Node *c) { c->parent = p; if (p->last) { p->last->next = c; c->prev = p->last; } else p->first = c; p->last = c; }
/* Hands in an isolated system app's own windows (BOP_HANDS_TREE): the wire's shape, and what hands.c does with what the
 * app's engine answers: a ref is resolved by the app each time (never a remembered box), a stale or covered one is a
 * typed refusal with nothing pressed, a secret or final control is refused as a native one is, no answer is not settled,
 * and the tree an app gives reaches the shell as one escaped string */
static void app_tree_tests(void) {
    uint32_t seq = 0;
    const char *js = NULL;
    size_t jl = 0;
    const char *ok = "42 {\"e\":[],\"cut\":false}";
    CHECK(!brokerhands_reply(ok, strlen(ok), &seq, &js, &jl) && seq == 42 && jl == strlen(ok) - 3 && js[0] == '{', "a reply parses: seq %u", seq);
    static const char *const bad[] = { "", "42", "42 ", "42 []", "42{}", "0 {}", "042 {}", "-1 {}", "1000000 {}", "4 2 {}", "x {}", "42 {} ", "42 {\"a\":1}x",
                                       "42 {\n}", "42 {\x01}", "42 {\x7f}", "42 {\xc3}", "42 {\xed\xa0\x80}", "42 {\xc0\x80}", "42 {\xf4\x90\x80\x80}", " 42 {}", "42  {}" };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++)
        CHECK(brokerhands_reply(bad[i], strlen(bad[i]), &seq, &js, &jl) == -1, "a malformed reply refused: [%s]", bad[i]);
    const char nul[] = "42 {\"a\":\"\0\"}";
    CHECK(brokerhands_reply(nul, sizeof nul - 1, &seq, &js, &jl) == -1, "a NUL inside refused");
    const char *utf = "7 {\"n\":\"Señor 😀\"}";
    CHECK(!brokerhands_reply(utf, strlen(utf), &seq, &js, &jl) && seq == 7, "UTF-8 names pass");
    char *huge = malloc(BH_REPLY_MAX + 16);
    memset(huge, 'x', BH_REPLY_MAX + 15);
    memcpy(huge, "5 {\"", 4);
    huge[BH_REPLY_MAX + 15] = 0;
    huge[BH_REPLY_MAX] = '}';
    CHECK(brokerhands_reply(huge, BH_REPLY_MAX + 1, &seq, &js, &jl) == -1, "a reply over the limit refused");
    huge[BH_REPLY_MAX - 2] = '"'; huge[BH_REPLY_MAX - 1] = '}';
    CHECK(brokerhands_reply(huge, BH_REPLY_MAX, &seq, &js, &jl) == 0, "one at the limit taken");
    free(huge);
    CHECK(brokerhands_reply(NULL, 4, &seq, &js, &jl) == -1 && brokerhands_reply(ok, strlen(ok), NULL, &js, &jl) == -1, "no pointers: refused");
    /* fuzz: random bytes never read past the payload, and what parses is a seq in range and a JSON object's span */
    unsigned sd = 99;
    int took = 0;
    for (int it = 0; it < 60000; it++) {
        char buf[96];
        size_t n = 0;
        sd = sd * 1103515245u + 12345u;
        size_t len = (sd >> 16) % sizeof buf;
        static const char alpha[] = "0123456789 {}\"e:[],\\\x01\xc3\xa9\xff";
        for (n = 0; n < len; n++) { sd = sd * 1103515245u + 12345u; buf[n] = alpha[(sd >> 16) % (sizeof alpha - 1)]; }
        if (it % 3 == 0 && len > 6) { memcpy(buf, "12 {", 4); buf[len - 1] = '}'; }
        if (!brokerhands_reply(buf, len, &seq, &js, &jl)) {
            took++;
            if (!(seq >= 1 && seq <= 999999 && js > buf && js + jl == buf + len && js[0] == '{' && js[jl - 1] == '}')) { CHECK(0, "fuzz: a reply taken out of shape"); break; }
        }
    }
    CHECK(took > 100, "fuzz: 60,000 replies, %d well formed taken, none out of shape", took);

    /* hands.c over the fake host */
    hands_init(&host);
    hands_qa(1);
    hands_serve(1, NULL, 0);
    hands_hello(":4.1", "Claude Code", "");
    int why = 0;
    same = 1; place_why = 0; node_why = 0; ref_secure = 0;
    app_ref = 1;
    HandsReq p = { .call = HANDS_C_POINTER, .action = HANDS_P_LEFT };
    snprintf(p.ref, sizeof p.ref, "ref_3");
    int b0 = buttons, m0 = moves;
    app_answer = "{\"x\":90,\"y\":10,\"w\":80,\"h\":28,\"secure\":false,\"final\":false}";
    char *out = NULL;
    uint8_t *png = NULL;
    size_t pn = 0;
    int rc = hands_call(":4.1", &p, &out, &png, &pn, &why);
    CHECK(rc == HANDS_OK && buttons == b0 + 2 && moves > m0, "a click on an app's ref: asked of the app, then through the input path (%d)", rc);
    CHECK(out && strstr(out, "\"x\":430") && strstr(out, "\"y\":224"), "at the centre of the box the app gave, on the desktop: %s", out ? out : "");
    CHECK(strstr(app_last_ask, "\"op\":\"resolve\"") && strstr(app_last_ask, "\"ref\":12"), "the app is asked for its own ref: %s", app_last_ask);
    free(out);
    clock_ms += 1000;
    b0 = buttons;
    app_answer = "{\"error\":\"stale-ref\"}";
    CHECK(call(":4.1", &p, &why) == HANDS_E_REFUSED && why == HANDS_WHY_STALE && buttons == b0, "a ref the app no longer has: stale-ref, nothing pressed");
    CHECK(!strcmp(hands_why_word(HANDS_WHY_STALE), "stale-ref"), "its word");
    app_answer = "{\"error\":\"no-window\"}";
    CHECK(call(":4.1", &p, &why) == HANDS_E_REFUSED && why == HANDS_WHY_STALE && buttons == b0, "its window is gone: stale-ref");
    app_answer = "{\"error\":\"obscured\"}";
    CHECK(call(":4.1", &p, &why) == HANDS_E_REFUSED && why == HANDS_WHY_OBSCURED && buttons == b0, "covered by a sheet of the app: obscured, nothing pressed");
    app_answer = "{\"error\":\"hidden-from-agent\"}";
    CHECK(call(":4.1", &p, &why) == HANDS_E_REFUSED && why == HANDS_WHY_DENIED_NODE && buttons == b0, "now in a person-only surface: hidden-from-agent");
    app_answer = "{\"x\":90,\"y\":10,\"w\":80,\"h\":28,\"secure\":true,\"final\":false}";
    CHECK(call(":4.1", &p, &why) == HANDS_E_REFUSED && why == HANDS_WHY_PASSWORD && buttons == b0, "a secret field of the app: password");
    app_answer = "{\"x\":90,\"y\":10,\"w\":80,\"h\":28,\"secure\":false,\"final\":true}";
    CHECK(call(":4.1", &p, &why) == HANDS_E_REFUSED && why == HANDS_WHY_FINAL && buttons == b0, "a final control of the app: final-action");
    HandsReq hv = p;
    hv.action = HANDS_P_HOVER;
    CHECK(call(":4.1", &hv, &why) == HANDS_OK && buttons == b0, "hovering it is allowed (nothing pressed)");
    app_answer = NULL;
    CHECK(call(":4.1", &p, &why) == HANDS_E_REFUSED && why == HANDS_WHY_SETTLING && buttons == b0, "no answer: the app is not settled (fail closed)");
    app_answer = "not json";
    CHECK(call(":4.1", &p, &why) == HANDS_E_FAILED && buttons == b0, "an answer that is no JSON: failed, nothing pressed");
    app_answer = "[1,2]";
    CHECK(call(":4.1", &p, &why) == HANDS_E_FAILED && buttons == b0, "nor an array");
    app_answer = "{\"error\":\"run-this\"}";
    CHECK(call(":4.1", &p, &why) == HANDS_E_FAILED && buttons == b0, "an error word of no list: failed");
    static const char *const far[] = { "{\"x\":-5,\"y\":10,\"w\":80,\"h\":28}", "{\"x\":90,\"y\":10,\"w\":0,\"h\":28}", "{\"x\":1e9,\"y\":10,\"w\":80,\"h\":28}",
                                       "{\"x\":90,\"y\":10,\"w\":80,\"h\":1e9}", "{\"y\":10,\"w\":80,\"h\":28}", "{}" };
    for (size_t i = 0; i < sizeof far / sizeof far[0]; i++) {
        app_answer = far[i];
        CHECK(call(":4.1", &p, &why) == HANDS_E_REFUSED && why == HANDS_WHY_STALE && buttons == b0, "a box that is none: stale-ref, nothing pressed: %s", far[i]);
    }
    /* the point must still hit that very surface (the gate's same_target), whatever box the app gave */
    app_answer = "{\"x\":90,\"y\":10,\"w\":80,\"h\":28,\"secure\":false,\"final\":false}";
    same = 0;
    CHECK(call(":4.1", &p, &why) == HANDS_E_REFUSED && why == HANDS_WHY_OBSCURED && buttons == b0, "another window over the app's: obscured");
    same = 1;
    place_why = HANDS_WHY_DENIED_NODE;
    CHECK(call(":4.1", &p, &why) == HANDS_E_REFUSED && why == HANDS_WHY_DENIED_NODE && buttons == b0, "the app's own marked box there (BOP_HANDS_MARKS): still refused");
    place_why = 0;

    /* set_value: the app's own engine sets it */
    HandsReq sv = { .call = HANDS_C_SETVALUE, .text = "Invoice \"42\"", .text_len = 12 };
    snprintf(sv.ref, sizeof sv.ref, "ref_3");
    int sv0 = setvalues;
    shell_setvalue_app = 0;
    app_answer = "{\"x\":90,\"y\":10,\"w\":80,\"h\":28,\"secure\":false,\"final\":false,\"ok\":true}";
    CHECK(call(":4.1", &sv, &why) == HANDS_OK && shell_setvalue_app == 1 && setvalues == sv0, "set_value on an app's field: set by the app, not by the shell");
    CHECK(strstr(app_last_ask, "\"op\":\"setvalue\"") && strstr(app_last_ask, "\"value\":\"Invoice \\\"42\\\"\""), "the value goes as one JSON string: %s", app_last_ask);
    app_answer = "{\"x\":90,\"y\":10,\"w\":80,\"h\":28,\"secure\":false,\"final\":false}";
    CHECK(call(":4.1", &sv, &why) == HANDS_E_FAILED, "no ok from the app: failed");
    app_answer = "{\"error\":\"not-editable\"}";
    CHECK(call(":4.1", &sv, &why) == HANDS_E_REFUSED && why == HANDS_WHY_NOT_EDITABLE, "not a field: not-editable");
    /* (ws216 QA, bug B) the control's own setter made a call that is refused to an agent's input: the person's, not "not-editable" */
    app_answer = "{\"error\":\"person-only\"}";
    CHECK(call(":4.1", &sv, &why) == HANDS_E_REFUSED && why == HANDS_WHY_NEVER && !strcmp(hands_refusal_kind(HANDS_E_REFUSED, why), "person-only"),
          "a setter refused to the agent's input: person-only");
    app_ref = 0;
    /* (ws216 QA, bug M) a window that is listed but not drawn yet: read, find and its screenshot say app-settling (wait and
     * retry), never not-found, and nothing is captured */
    {
        HandsReq sr = { .call = HANDS_C_READ, .depth = 30 }, sf = { .call = HANDS_C_FIND, .text = "save", .text_len = 4 };
        HandsReq ss = { .call = HANDS_C_SHOT, .shot = HANDS_SHOT_WINDOW };
        snprintf(sr.window, sizeof sr.window, "linux#6");
        snprintf(sf.window, sizeof sf.window, "linux#6");
        snprintf(ss.window, sizeof ss.window, "linux#6");
        int s0 = shots;
        win_settling = 1;
        CHECK(call(":4.1", &sr, &why) == HANDS_E_REFUSED && why == HANDS_WHY_SETTLING, "read: a window not drawn yet is settling, not gone");
        CHECK(call(":4.1", &sf, &why) == HANDS_E_REFUSED && why == HANDS_WHY_SETTLING, "find: the same");
        CHECK(call(":4.1", &ss, &why) == HANDS_E_REFUSED && why == HANDS_WHY_SETTLING && shots == s0, "screenshot of it: the same, nothing captured");
        CHECK(!strcmp(hands_refusal_kind(HANDS_E_REFUSED, HANDS_WHY_SETTLING), "app-settling"), "its kind tells the agent to wait and retry");
        win_settling = 0;
        CHECK(call(":4.1", &sr, &why) == HANDS_OK, "read: once it is drawn");
    }

    /* read and find: each surface's app is asked for its own tree; the answers go to the shell as escaped strings */
    snprintf(apps_nodes, sizeof apps_nodes, "{\"nodes\":[7,8,7000000000,-1,\"x\"]}");
    app_tree = "{\"w\":900,\"h\":600,\"e\":[[1,\"button\",\"x\\\"},{\\\"node\\\":99\",null,\"\",1,1,9,9,5,0]],\"cut\":false}";
    HandsReq rd = { .call = HANDS_C_READ, .depth = 30 };
    snprintf(rd.window, sizeof rd.window, "linux#7");
    int a0 = app_asks;
    read_args[0] = 0;
    CHECK(call(":4.1", &rd, &why) == HANDS_OK && app_asks == a0 + 2, "read: the two surfaces asked (%d), junk ids skipped", app_asks - a0);
    CHECK(strstr(app_last_ask, "\"op\":\"tree\"") && strstr(app_last_ask, "\"filter\":\"all\"") && strstr(app_last_ask, "\"depth\":30"), "asked for the tree: %s", app_last_ask);
    CHECK(strstr(read_args, ",\"apps\":[{\"node\":7,\"ox\":300") && strstr(read_args, ",\"oy\":200") && strstr(read_args, ",\"r\":\"{"),
          "the answer reaches the shell with the window's origin: %.110s", read_args);
    int nodes = 0;
    for (const char *q = read_args; (q = strstr(q, "{\"node\":")); q++) nodes++;
    CHECK(nodes == 1, "one entry (the surface with no answer has none), and a name can't forge another: %d", nodes);
    JDoc d;
    CHECK(!json_parse(read_args, strlen(read_args), &d, NULL, 0) && d.root && d.root->type == J_OBJ, "the shell's arguments are still one JSON object");
    json_free(&d);
    HandsReq fd = { .call = HANDS_C_FIND, .text = "save", .text_len = 4 };
    read_args[0] = 0;
    CHECK(call(":4.1", &fd, &why) == HANDS_OK && strstr(read_args, ",\"apps\":["), "find: the same");
    rd.filter = 1;
    CHECK(call(":4.1", &rd, &why) == HANDS_OK && strstr(app_last_ask, "\"filter\":\"interactive\""), "filter interactive is asked of the app too");
    app_tree = NULL;
    read_args[0] = 0;
    CHECK(call(":4.1", &rd, &why) == HANDS_OK && !strstr(read_args, "\"apps\""), "no app answers: read as before, the surface one plain line");
    snprintf(apps_nodes, sizeof apps_nodes, "{\"nodes\":[]}");
    a0 = app_asks;
    CHECK(call(":4.1", &rd, &why) == HANDS_OK && app_asks == a0, "no surfaces: nobody asked");
    hands_gone(":4.1");
    hands_qa(0);
}

/* (HI-1, QA Round 13) a press by coordinates on an isolated system app's window: its own tree says what is under the point */
static void app_hit_tests(void) {
    int fin = 0, per = 0;
    const char *t1 = "{\"w\":900,\"h\":600,\"e\":[[1,\"group\",\"\",null,\"\",0,0,900,600,0,0],[2,\"button\",\"Discard\",null,\"\",90,40,40,20,56,2],"
                     "[2,\"button\",\"Open\",null,\"\",140,40,40,20,57,0],[2,\"group\",\"\",null,\"\",300,300,50,50,58,8]],\"cut\":false,\"deep\":false,\"kf\":false,\"kp\":false,\"kn\":false}";
    CHECK(!hands_app_hit(t1, strlen(t1), 0, 100, 50, &fin, &per) && fin && !per, "hit: the final button under the point");
    CHECK(!hands_app_hit(t1, strlen(t1), 0, 150, 50, &fin, &per) && !fin && !per, "hit: the plain button next to it is free");
    CHECK(!hands_app_hit(t1, strlen(t1), 0, 130.5, 50, &fin, &per) && fin, "hit: a point past the rounded edge still counts (the app rounds)");
    CHECK(!hands_app_hit(t1, strlen(t1), 0, 131.5, 50, &fin, &per) && !fin, "hit: further out it doesn't");
    CHECK(!hands_app_hit(t1, strlen(t1), 0, 310, 310, &fin, &per) && !fin && per, "hit: a person-only surface's line");
    CHECK(!hands_app_hit(t1, strlen(t1), 1, 0, 0, &fin, &per) && !fin, "keys: nothing has the keys, nothing final");
    const char *t2 = "{\"e\":[[2,\"button\",\"Discard\",null,\"\",90,40,40,20,56,6],[2,\"textfield\",\"Search\",\"\",\"\",0,0,90,20,3,1]],\"cut\":false,\"deep\":false,\"kf\":false,\"kp\":false,\"kn\":false}";
    CHECK(!hands_app_hit(t2, strlen(t2), 1, 0, 0, &fin, &per) && fin, "keys: a final control with the keyboard focus");
    const char *t3 = "{\"e\":[[2,\"button\",\"Discard\",null,\"\",90,40,40,20,56,2],[2,\"textfield\",\"Search\",\"\",\"\",0,0,90,20,3,1]],\"cut\":false,\"deep\":false,\"kf\":false,\"kp\":false,\"kn\":false}";
    CHECK(!hands_app_hit(t3, strlen(t3), 1, 0, 0, &fin, &per) && !fin, "keys: the text field has them, the final button doesn't");
    const char *t4 = "{\"e\":[],\"cut\":false,\"deep\":false,\"kf\":true,\"kp\":false,\"kn\":false}";
    CHECK(!hands_app_hit(t4, strlen(t4), 1, 0, 0, &fin, &per) && fin, "keys: the focused control is final though no line shows it (scrolled away)");
    CHECK(!hands_app_hit(t4, strlen(t4), 0, 0, 0, &fin, &per) && !fin, "kf counts for the keys only");
    const char *t5 = "{\"e\":[],\"cut\":false,\"deep\":false}";
    CHECK(hands_app_hit(t5, strlen(t5), 1, 0, 0, &fin, &per) == -1, "keys: an answer that doesn't say kf is refused");
    const char *t5b = "{\"e\":[],\"cut\":false,\"deep\":false,\"kf\":false}";
    CHECK(hands_app_hit(t5b, strlen(t5b), 1, 0, 0, &fin, &per) == -1, "keys: nor one that doesn't say kp");
    const char *t6 = "{\"e\":[],\"cut\":false,\"deep\":false,\"kf\":false,\"kp\":true,\"kn\":false}";
    CHECK(!hands_app_hit(t6, strlen(t6), 1, 0, 0, &fin, &per) && !fin && per, "keys: the key's target in a person-only surface");
    const char *t5c = "{\"e\":[],\"cut\":false,\"deep\":false,\"kf\":false,\"kp\":false}";
    CHECK(hands_app_hit(t5c, strlen(t5c), 1, 0, 0, &fin, &per) == -1, "keys: nor one that doesn't say kn");
    const char *t9c = "{\"e\":[],\"cut\":false,\"deep\":false,\"kf\":false,\"kp\":false,\"kn\":1}";
    CHECK(hands_app_hit(t9c, strlen(t9c), 1, 0, 0, &fin, &per) == -1, "keys: kn that isn't a bool is refused");
    const char *t9d = "{\"e\":[],\"cut\":false,\"deep\":false,\"kf\":false,\"kp\":\"no\",\"kn\":false}";
    CHECK(hands_app_hit(t9d, strlen(t9d), 1, 0, 0, &fin, &per) == -1, "keys: nor kp");
    const char *t9 = "{\"e\":[],\"cut\":false,\"deep\":false,\"kf\":false,\"kp\":false,\"kn\":true}";
    CHECK(!hands_app_hit(t9, strlen(t9), 1, 0, 0, &fin, &per) && fin == 2 && per == 2, "keys: a target out of reach at every level");
    const char *t9b = "{\"e\":[[2,\"button\",\"Discard\",null,\"\",90,40,40,20,56,14]],\"cut\":false,\"deep\":false,\"kf\":false,\"kp\":false,\"kn\":true}";
    CHECK(!hands_app_hit(t9b, strlen(t9b), 1, 0, 0, &fin, &per) && fin == 2 && per == 2, "keys: kn with a focused final, person-only row: still out of reach at every level (never lowered)");
    const char *t7 = "{\"e\":[],\"cut\":false,\"deep\":true,\"kf\":false,\"kp\":false,\"kn\":false}";
    CHECK(hands_app_hit(t7, strlen(t7), 0, 1, 1, &fin, &per) == -1 && hands_app_hit(t7, strlen(t7), 1, 0, 0, &fin, &per) == -1,
          "a tree the depth limit cut (a final control may be below it): refused, points and keys");
    const char *t8 = "{\"e\":[],\"cut\":false}";
    CHECK(hands_app_hit(t8, strlen(t8), 0, 1, 1, &fin, &per) == -1, "an answer that doesn't say deep: refused");
    static const char *const bad[] = {
        "{\"e\":[]}", "{\"e\":[],\"cut\":null}", "{\"e\":[],\"cut\":false,\"deep\":0}", "{\"e\":[],\"cut\":false,\"deep\":null}", "", "not json", "[]", "{}", "{\"error\":\"no-window\"}", "{\"e\":[],\"cut\":true}", "{\"e\":{},\"cut\":false}", "{\"e\":[],\"cut\":1}",
        "{\"e\":[[2,\"button\",\"x\",null,\"\",90,40,40,20,56]]}", "{\"e\":[[2,\"button\",\"x\",null,\"\",\"90\",40,40,20,56,2]]}",
        "{\"e\":[[2,\"button\",\"x\",null,\"\",90,40,40,20,56,256]]}", "{\"e\":[[2,\"button\",\"x\",null,\"\",90,40,40,20,56,-1]]}",
        "{\"e\":[[2,\"button\",\"x\",null,\"\",90,40,40,20,56,2.5]]}", "{\"e\":[[2,\"button\",\"x\",null,\"\",90,40,1e9,20,56,0]]}", "{\"e\":[7]}",
        "{\"e\":[[0,\"button\",\"x\",null,\"\",0,0,10,10,1,2]],\"error\":\"too-large\"}",
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        fin = per = 7;
        CHECK(hands_app_hit(bad[i], strlen(bad[i]), 0, 1, 1, &fin, &per) == -1 && !fin && !per, "an answer that can't be trusted is refused: %s", bad[i]);
    }
    CHECK(hands_app_hit(NULL, 0, 0, 1, 1, &fin, &per) == -1, "no answer: refused");

    hands_init(&host);
    hands_qa(1);
    hands_serve(1, NULL, 0);
    hands_hello(":4.9", "Claude Code", "");
    int why = 0;
    same = 1; place_why = 0; node_why = 0; ref_secure = 0; keys_why = 0;
    /* the fake app's window starts at 300,200 (app_ask): the press at 400,250 is its 100,50, on Discard */
    HandsReq p = { .call = HANDS_C_POINTER, .action = HANDS_P_LEFT, .x = 400, .y = 250 };
    int b0 = buttons;
    app_win = 0;
    app_tree = t1;
    CHECK(call(":4.9", &p, &why) == HANDS_OK && buttons == b0 + 2, "no isolated app there: pressed as before");
    clock_ms += 1000;
    app_win = 7;
    b0 = buttons;
    int a0 = app_asks;
    CHECK(call(":4.9", &p, &why) == HANDS_E_REFUSED && why == HANDS_WHY_FINAL && buttons == b0, "a press by coordinates on the app's final control: final-action, nothing pressed");
    CHECK(app_asks == a0 + 1 && strstr(app_last_ask, "\"op\":\"tree\"") && strstr(app_last_ask, "\"filter\":\"all\"") && !app_win_keys, "its own tree asked: %s", app_last_ask);
    clock_ms += 1000;
    p.action = HANDS_P_DOUBLE;
    CHECK(call(":4.9", &p, &why) == HANDS_E_REFUSED && why == HANDS_WHY_FINAL && buttons == b0, "a double click too");
    clock_ms += 1000;
    p.action = HANDS_P_DRAG;
    p.x2 = 600; p.y2 = 400;
    CHECK(call(":4.9", &p, &why) == HANDS_E_REFUSED && why == HANDS_WHY_FINAL && buttons == b0, "a drag that starts on it too");
    clock_ms += 1000;
    p.action = HANDS_P_HOVER;
    a0 = app_asks;
    CHECK(call(":4.9", &p, &why) == HANDS_OK && buttons == b0 && app_asks == a0, "hovering it: nothing pressed, nothing asked");
    clock_ms += 1000;
    p.action = HANDS_P_LEFT;
    p.x = 450;
    CHECK(call(":4.9", &p, &why) == HANDS_OK && buttons == b0 + 2, "the plain button next to it: pressed");
    clock_ms += 1000;
    b0 = buttons;
    p.x = 400;
    app_tree = NULL;
    CHECK(call(":4.9", &p, &why) == HANDS_E_REFUSED && why == HANDS_WHY_SETTLING && buttons == b0, "no answer in time: refused (fail closed)");
    clock_ms += 1000;
    app_tree = "{\"e\":[],\"cut\":true}";
    CHECK(call(":4.9", &p, &why) == HANDS_E_REFUSED && why == HANDS_WHY_SETTLING && buttons == b0, "a cut tree: refused");
    clock_ms += 1000;
    app_tree = t7;
    CHECK(call(":4.9", &p, &why) == HANDS_E_REFUSED && why == HANDS_WHY_SETTLING && buttons == b0, "a press on a tree the depth limit cut: refused");
    clock_ms += 1000;
    p.x = 610; p.y = 510;                 /* the fake app's 310,310: a person-only line */
    app_tree = t1;
    CHECK(call(":4.9", &p, &why) == HANDS_E_REFUSED && why == HANDS_WHY_DENIED_NODE && buttons == b0, "a press on a person-only line below full: refused");
    p.x = 400; p.y = 250;
    clock_ms += 1000;
    app_tree = "{\"e\":[[2,\"button\"]]}";
    CHECK(call(":4.9", &p, &why) == HANDS_E_REFUSED && why == HANDS_WHY_SETTLING && buttons == b0, "a malformed row: refused");
    clock_ms += 1000;
    app_tree = t1;
    app_win = -1;
    CHECK(call(":4.9", &p, &why) == HANDS_E_REFUSED && why == HANDS_WHY_SETTLING && buttons == b0, "an app's surface that can't be asked: refused");
    clock_ms += 1000;
    /* lord-server's own refusals stand whatever the app says */
    app_win = 7;
    app_tree = "{\"e\":[],\"cut\":false,\"deep\":false,\"kf\":false,\"kp\":false,\"kn\":false}";
    place_why = HANDS_WHY_DENIED_NODE;
    CHECK(call(":4.9", &p, &why) == HANDS_E_REFUSED && why == HANDS_WHY_DENIED_NODE && buttons == b0, "the app's marked box (BOP_HANDS_MARKS): still refused, an empty tree changes nothing");
    place_why = 0;
    clock_ms += 1000;
    /* keys: a final control of the app with the keyboard focus (Space or Enter would press it) */
    HandsReq ky = { .call = HANDS_C_KEY, .text = "space", .text_len = 5 };
    int k0 = keys;
    app_tree = t2;
    CHECK(call(":4.9", &ky, &why) == HANDS_E_REFUSED && why == HANDS_WHY_FINAL && keys == k0 && app_win_keys == 1, "a key while the app's final control has the focus: refused");
    clock_ms += 1000;
    HandsReq kr = { .call = HANDS_C_KEY, .text = "Return", .text_len = 6 };
    CHECK(call(":4.9", &kr, &why) == HANDS_E_REFUSED && why == HANDS_WHY_FINAL && keys == k0, "Enter too");
    clock_ms += 1000;
    app_tree = t6;
    CHECK(call(":4.9", &ky, &why) == HANDS_E_REFUSED && why == HANDS_WHY_DENIED_NODE && keys == k0, "a key into a person-only surface of the app below full: refused");
    clock_ms += 1000;
    app_tree = t7;
    CHECK(call(":4.9", &ky, &why) == HANDS_E_REFUSED && why == HANDS_WHY_SETTLING && keys == k0, "keys with a tree the depth limit cut: refused");
    clock_ms += 1000;
    app_tree = t9;
    CHECK(call(":4.9", &ky, &why) == HANDS_E_REFUSED && why == HANDS_WHY_NEVER && keys == k0, "a key into a never place of the app: refused");
    clock_ms += 1000;
    app_tree = t3;
    CHECK(call(":4.9", &ky, &why) == HANDS_OK && keys > k0, "the keys in its text field: typed");
    clock_ms += 1000;
    k0 = keys;
    app_tree = NULL;
    CHECK(call(":4.9", &ky, &why) == HANDS_E_REFUSED && why == HANDS_WHY_SETTLING && keys == k0, "keys with no answer: refused");
    clock_ms += 1000;
    app_win = 0;
    app_tree = NULL;
    CHECK(call(":4.9", &ky, &why) == HANDS_OK && keys > k0, "keys outside an isolated app: as before");
    hands_gone(":4.9");
    hands_qa(0);
}

static void marks(void) {
    for (int i = 0; i < 1200; i++) { memset(&nodes[i], 0, sizeof nodes[i]); nodes[i].id = i; }
    Node *root = &nodes[1], *base = &nodes[2], *sys = &nodes[3];
    add(root, base);
    add(root, sys);
    sys->s.z_index = 100;
    add(sys, &nodes[4]);                    /* a prompt */
    add(base, &nodes[5]);
    add(&nodes[5], &nodes[6]);
    nodes[6].hands_deny = 1;                /* Settings → AI → Hands */
    add(base, &nodes[7]);                   /* another app's window */
    int marked[HANDS_MARK_MAX + HANDS_BLACK_MAX], n = 0, black[] = { 7 };
    CHECK(!hands_mark_nodes(root, get, black, 1, marked, 8, &n) && n == 3 && nodes[4].hands_black && nodes[6].hands_black && nodes[7].hands_black &&
          !nodes[5].hands_black, "the prompt, the denied node and the other window marked: %d", n);
    /* a mark is black in the capture, never `protect`: a window holding a denied node (Monitor's firewall switches,
     * Settings' person-only pages) is still captured, with the node black (bug: "the action failed") */
    CHECK(!nodes[4].protect && !nodes[6].protect && !nodes[7].protect, "a mark is not protect");
    hands_unmark_nodes(get, marked, n);
    CHECK(!nodes[4].hands_black && !nodes[6].hands_black && !nodes[7].hands_black, "and put back");
    /* a node already protected (a password field) is marked too: black in an agent's capture like the rest */
    nodes[6].protect = 1;
    CHECK(!hands_mark_nodes(root, get, black, 1, marked, 8, &n) && n == 3 && nodes[6].hands_black, "a protected node marked black as well");
    hands_unmark_nodes(get, marked, n);
    CHECK(nodes[6].protect && !nodes[6].hands_black, "its own protect left as it was");
    nodes[6].protect = 0;
    /* every handsDeny node, however deep and however many in one window (Monitor's rule switch on each row) */
    for (int i = 20; i < 60; i++) { add(&nodes[5], &nodes[i]); nodes[i].hands_deny = 1; }
    CHECK(!hands_mark_nodes(root, get, NULL, 0, marked, HANDS_MARK_MAX, &n) && n == 42, "each of 40 denied rows marked: %d", n);
    int all = 1;
    for (int i = 20; i < 60; i++) all &= nodes[i].hands_black;
    CHECK(all, "every one of them black");
    hands_unmark_nodes(get, marked, n);
    for (int i = 20; i < 60; i++) { nodes[i].hands_deny = 0; nodes[i].parent = NULL; nodes[i].next = nodes[i].prev = NULL; }
    nodes[5].last = &nodes[6];
    nodes[6].next = NULL;
    /* a lent window (docs/HANDS.md "Preparing a window"): its person-only surface ('person', 2) shows under its root, a
     * handsDeny true inside it stays black; the same surface with no lent root is black */
    add(base, &nodes[8]);                   /* the lent window's frame */
    add(&nodes[8], &nodes[9]);
    nodes[9].hands_deny = 2;                /* Settings → Network's page */
    add(&nodes[9], &nodes[10]);
    nodes[10].hands_deny = 1;               /* a destructive confirmation in it */
    CHECK(!hands_mark_nodes(root, get, NULL, 0, marked, 16, &n) && nodes[9].hands_black && !nodes[10].hands_black, "a person-only page not lent: black");
    hands_unmark_nodes(get, marked, n);
    nodes[8].hands_grant = 1;
    CHECK(!hands_mark_nodes(root, get, NULL, 0, marked, 16, &n) && !nodes[9].hands_black && nodes[10].hands_black && nodes[6].hands_black,
          "lent: its page shows, its confirmation and the other denied node stay black");
    hands_unmark_nodes(get, marked, n);
    nodes[8].hands_grant = 0;
    nodes[9].hands_deny = nodes[10].hands_deny = 0;
    int unknown[] = { 5000 };
    CHECK(hands_mark_nodes(root, get, unknown, 1, marked, 8, &n) == -1 && !nodes[4].hands_black, "a window that can't be found to black out: refused");
    /* more prompts than room: nothing stays marked, the capture is refused */
    for (int i = 100; i < 1100; i++) add(sys, &nodes[i]);
    CHECK(hands_mark_nodes(root, get, black, 1, marked, HANDS_MARK_MAX, &n) == -1 && n == 0, "too many to hide: refused");
    int any = 0;
    for (int i = 0; i < 1200; i++) any |= nodes[i].protect | nodes[i].hands_black;
    CHECK(!any, "and every mark undone");
}


/* An isolated app's boxes (handsmark.h hands_boxes → BOP_HANDS_MARKS → brokerhands_point): handsDeny is the subtree's.
 * The session sees only the window; what the app's person-only place holds outside its own box (a list that hangs
 * below its anchor in Mail's settings) must be refused to an agent's click by coordinates too. */
static void box(Node *n, float x, float y, float w, float h) { n->ax = x; n->ay = y; n->w = w; n->h = h; }
/* the desktop's own tree: the theme (a Settings window: a free sidebar, a page that is deny), the Dock's layer, the popover
 * layer with the page's list in Overlay's box (the anchor's rect, the page's handsDeny on it), a tooltip layer */
static Node pnodes[24];
static Node *popup_scene(int list_open, int deny) {
    for (int i = 0; i < 24; i++) { memset(&pnodes[i], 0, sizeof pnodes[i]); pnodes[i].id = 2000 + i; }
    hands_field_set(NULL);
    Node *root = &pnodes[0], *theme = &pnodes[1], *dock = &pnodes[2], *pop = &pnodes[3], *tip = &pnodes[4];
    Node *side = &pnodes[5], *page = &pnodes[6], *btn = &pnodes[7];
    box(root, 0, 0, 1920, 1080);
    add(root, theme); box(theme, 0, 0, 1920, 1080);
    add(root, dock);  box(dock, 0, 0, 1920, 1080); dock->s.z_index = 10;
    add(root, pop);   box(pop, 0, 0, 1920, 1080);  pop->s.z_index = 50;
    add(root, tip);   box(tip, 0, 0, 1920, 1080);  tip->s.z_index = 80;
    add(theme, side); box(side, 300, 200, 200, 600);
    add(theme, page); box(page, 500, 200, 700, 600); page->hands_deny = (uint8_t)deny;
    add(page, btn);   box(btn, 900, 400, 190, 24);
    if (list_open) {
        Node *ov = &pnodes[8], *list = &pnodes[9], *row = &pnodes[10];
        add(pop, ov);   box(ov, 900, 400, 190, 24); ov->hands_deny = (uint8_t)deny; ov->s.pointer_none = POINTER_BOX_NONE;
        add(ov, list);  box(list, 900, 428, 190, 132); list->hands_popup = 1;     /* as the SDK's lists say (controls.jsx) */
        add(list, row); box(row, 905, 433, 180, 24);
    }
    return root;
}
/* Files' window (free) with its context menu drawn in place (handsPopup), its second row's handsDeny as given */
static Node *menu_scene(int row_deny) {
    Node *root = popup_scene(0, 0);
    add(&pnodes[5], &pnodes[14]); box(&pnodes[14], 320, 240, 220, 120); pnodes[14].hands_popup = 1;
    add(&pnodes[14], &pnodes[15]); box(&pnodes[15], 325, 245, 210, 24);
    add(&pnodes[14], &pnodes[16]); box(&pnodes[16], 325, 269, 210, 24); pnodes[16].hands_deny = (uint8_t)row_deny;
    return root;
}
/* the menu's window lent to the agent (popup_lent) or not */
static void menu_lent(int on) { pnodes[5].hands_grant = (uint8_t)!!on; }
/* the search scene's result row: the reason its final mark says (handsFinalWhy) */
static void search_final_why(int w) { pnodes[10].hands_final_why = (uint8_t)w; }
/* the same menu, its second row final (Empty Trash, Delete Immediately; 1), 'auto' (a danger row; 2) or not */
static Node *menu_scene_final(int on) {
    Node *root = menu_scene(0);
    pnodes[16].hands_final = (uint8_t)(on == 2 ? 2 : !!on);
    return root;
}
/* a theme's menu in the popover layer that nothing classified; field: a text field with the keys inside it */
static Node *unmarked_scene(int field, int row_deny, int protect) {
    Node *root = popup_scene(1, 0);
    hands_field_set(NULL);
    pnodes[9].hands_popup = 0; pnodes[9].protect = (uint8_t)protect; pnodes[10].hands_deny = (uint8_t)row_deny;
    if (field) { add(&pnodes[9], &pnodes[18]); box(&pnodes[18], 905, 460, 180, 24); hands_field_set(&pnodes[18]); }
    return root;
}
/* a launcher: an unclassified surface whose own field has the keys, a result row lit or not (SS_*) */
static Node *search_scene(int f) {
    Node *root = unmarked_scene(1, f & SS_DENY ? 1 : 0, 0);
    pnodes[10].hands_selected = f & SS_LIT ? 1 : 0;
    pnodes[10].hands_final = f & SS_FINAL ? 1 : 0;
    pnodes[10].s.display_none = f & SS_HIDDEN ? 1 : 0;
    pnodes[9].hands_final = f & SS_BOX ? 1 : 0;
    if (f & SS_INNER) { add(&pnodes[10], &pnodes[20]); box(&pnodes[20], 1040, 436, 40, 18); pnodes[20].hands_final = 1; }
    return root;
}
/* review 2026-12-14: classification is per subtree, the layer's band is a float's, the field is a field's box */
static void popups_review(void) {
    /* a marked box and, beside it in the same surface, something nothing classified */
    Node *root = popup_scene(1, 0);
    Node *ov = &pnodes[8], *loose = &pnodes[11], *in = &pnodes[12], *field = &pnodes[18];
    add(ov, loose); box(loose, 900, 570, 190, 24);
    CHECK(hands_popup_why(root) == 0, "per subtree: a plain box beside the classified menu (a backdrop, a frame) is nothing");
    /* a game controller's presses stop while a menu, a dialog or the launcher shows, whoever's it is (droid/pads.h) */
    CHECK(ui_popup_shows(root) == 1 && !ui_popup_shows(NULL), "a menu shows: the controller isn't the window's");
    { float z = ov->parent->s.z_index;
      static const struct { float z; int want; } b[] = { { 0, 0 }, { 10, 0 }, { 30, 0 }, { 40, 1 }, { 50, 1 }, { 60, 1 }, { 80, 0 }, { 95, 0 } };
      for (size_t i = 0; i < sizeof b / sizeof b[0]; i++) { ov->parent->s.z_index = b[i].z; CHECK(ui_popup_shows(root) == b[i].want, "layer %g: %s", (double)b[i].z, b[i].want ? "stops it" : "doesn't"); }
      ov->parent->s.z_index = z; }
    loose->type = NODE_TEXT;
    CHECK(hands_popup_why(root) == HANDS_WHY_DENIED_NODE, "per subtree: a text outside the classified box is unclassified: refused");
    loose->type = NODE_IMAGE;
    CHECK(hands_popup_why(root) == HANDS_WHY_DENIED_NODE, "per subtree: a picture too");
    loose->s.display_none = 1;
    CHECK(hands_popup_why(root) == 0, "per subtree: not when it is not shown");
    loose->s.display_none = 0; loose->type = NODE_VIEW;
    add(loose, in); box(in, 905, 572, 100, 18); in->type = NODE_TEXT;
    CHECK(hands_popup_why(root) == HANDS_WHY_DENIED_NODE, "per subtree: a row of an unmarked menu beside the marked one (a box with a text)");
    loose->hands_popup = 1;
    CHECK(hands_popup_why(root) == 0, "per subtree: each box that says it is a menu is classified, and asked for its rows");
    in->hands_final = 1;
    CHECK(hands_popup_why(root) == HANDS_WHY_FINAL, "per subtree: its final row counts");
    in->hands_final = 0; loose->hands_popup = 0;
    /* the field with the keys in that surface: the loose part is excused, and then its Enter is asked */
    add(loose, field); box(field, 905, 592, 180, 20); hands_field_set(field);
    CHECK(hands_popup_why(root) == 0 && hands_popup_enter_why(root) == HANDS_WHY_DENIED_NODE, "per subtree: with the field in it the keys go in, and Enter is asked: no lit row, refused (it used to be skipped: the surface had a mark)");
    in->hands_selected = 1;
    CHECK(hands_popup_enter_why(root) == 0, "per subtree: an ordinary lit row: Enter goes in");
    in->hands_final = 1;
    CHECK(hands_popup_enter_why(root) == HANDS_WHY_FINAL, "per subtree: a final lit row: refused");
    hands_field_set(NULL);
    /* the band of a layer whose zIndex is no number an int holds */
    root = unmarked_scene(0, 0, 0);
    Node *pop = &pnodes[3];
    CHECK(hands_popup_why(root) == HANDS_WHY_DENIED_NODE, "band: the popover layer, an unmarked menu: refused");
    pop->s.z_index = NAN;
    CHECK(hands_popup_why(root) == HANDS_WHY_DENIED_NODE, "band: NaN is asked as a pop-up layer (the strictest)");
    pop->s.z_index = 59.5f;
    CHECK(hands_popup_why(root) == HANDS_WHY_DENIED_NODE, "band: 59.5 is still the pop-up band");
    pop->s.z_index = 39.5f;
    CHECK(hands_popup_why(root) == 0, "band: 39.5 is below it (in place: only marked menus are asked)");
    pop->s.z_index = 60;
    CHECK(hands_popup_why(root) == 0, "band: 60 is above it");
    pop->s.z_index = 1e30f;
    CHECK(hands_popup_why(root) == 0 && hands_popup_enter_why(root) == 0, "band: a huge value is the system band, without a cast");
    pop->s.z_index = INFINITY;
    CHECK(hands_popup_why(root) == 0, "band: infinity too");
    pop->s.z_index = -INFINITY;
    CHECK(hands_popup_why(root) == 0, "band: and minus infinity is in place");
    /* a theme's 1 x 1 keeper of a layer: nothing, laid out or not */
    root = unmarked_scene(0, 0, 0);
    pnodes[8].first = pnodes[8].last = NULL;                 /* the surface alone, a box of its own */
    pnodes[8].s.pointer_none = 0;
    pnodes[8].s.width = (Dim){ 1, UNIT_PX }; pnodes[8].s.height = (Dim){ 1, UNIT_PX };
    pnodes[8].w = pnodes[8].h = 0; pop->layout_ok = 0;
    CHECK(hands_popup_why(root) == 0, "keeper: a fixed 1 x 1 box before the layer is laid out: nothing");
    pnodes[8].w = pnodes[8].h = 1; pop->layout_ok = 1;
    CHECK(hands_popup_why(root) == 0, "keeper: and after");
    pnodes[8].s.width = (Dim){ 0, UNIT_AUTO }; pop->layout_ok = 0;
    CHECK(hands_popup_why(root) == HANDS_WHY_DENIED_NODE, "keeper: any other box counts until its size is known");
    /* lord.hands.textField takes a field's box only */
    root = unmarked_scene(1, 0, 0);
    CHECK(hands_field_node_ok(&pnodes[18], root), "field node: a plain box inside a surface");
    CHECK(!hands_field_node_ok(root, root) && !hands_field_node_ok(&pnodes[3], root) && !hands_field_node_ok(&pnodes[8], root) && !hands_field_node_ok(&pnodes[1], root),
          "field node: never the root, a layer, the theme's tree or a surface itself");
    pnodes[18].type = NODE_TEXT;
    CHECK(!hands_field_node_ok(&pnodes[18], root), "field node: not a text");
    pnodes[18].type = NODE_VIEW; pnodes[18].s.pointer_none = POINTER_BOX_NONE;
    CHECK(!hands_field_node_ok(&pnodes[18], root) && !hands_field_node_ok(NULL, root) && !hands_field_node_ok(&pnodes[18], NULL), "field node: not a box-none scope, nor nothing");
    hands_field_set(NULL);
}
static void popups(void) {
    popups_review();
    Node *root = popup_scene(0, 1);
    CHECK(hands_popup_why(root) == 0 && hands_popup_why(NULL) == 0, "pop-ups: a person-only page alone, or no tree: nothing open");
    root = popup_scene(1, 1);
    CHECK(hands_popup_why(root) == HANDS_WHY_DENIED_NODE, "pop-ups: a person-only page's list: the person's");
    pnodes[8].hands_deny = 2;
    CHECK(hands_popup_why(root) == HANDS_WHY_DENIED_NODE, "pop-ups: a lendable page's list, not lent: the person's");
    pnodes[8].hands_grant = 1;
    CHECK(hands_popup_why(root) == HANDS_WHY_DENIED_NODE && hands_node_why(&pnodes[10], root, 0) == 0, "pop-ups: the lent window's own list: its rows are clicked, its keys are still the person's");
    pnodes[10].hands_deny = 3;
    pnodes[8].hands_deny = 0; pnodes[8].hands_grant = 0;
    CHECK(hands_popup_why(root) == HANDS_WHY_NEVER, "pop-ups: a never row inside a free list: never");
    root = popup_scene(1, 0);
    CHECK(hands_popup_why(root) == 0, "pop-ups: a free page's list: the agent's");
    pnodes[9].protect = 1;
    CHECK(hands_popup_why(root) == HANDS_WHY_PROTECTED, "pop-ups: a protected list: at every level");
    pnodes[9].protect = 0;
    /* only the scope's mark, nothing open in it (Layer's box of a person-only surface that shows no menu now) */
    Node *empty = &pnodes[11];
    add(&pnodes[3], empty); box(empty, 0, 0, 1920, 1080); empty->hands_deny = 1; empty->s.pointer_none = POINTER_BOX_NONE;
    CHECK(hands_popup_why(root) == 0, "pop-ups: a scope box that holds nothing is no pop-up");
    Node *menu = &pnodes[12];
    add(empty, menu); box(menu, 100, 100, 200, 300);
    CHECK(hands_popup_why(root) == HANDS_WHY_DENIED_NODE, "pop-ups: a menu in it is");
    menu->s.display_none = 1;
    CHECK(hands_popup_why(root) == 0, "pop-ups: not while it is display none");
    /* the other layers: a tooltip of a person-only control takes no key; the theme's own tree is the focus's matter */
    root = popup_scene(0, 1);
    Node *tt = &pnodes[13];
    add(&pnodes[4], tt); box(tt, 900, 380, 80, 22); tt->hands_deny = 1;
    CHECK(hands_popup_why(root) == 0, "pop-ups: a person-only control's tooltip is not one");
    pnodes[4].s.z_index = 40;
    CHECK(hands_popup_why(root) == HANDS_WHY_DENIED_NODE, "pop-ups: the overlay layer counts as the popover layer does");
    pnodes[4].s.z_index = 60;
    CHECK(hands_popup_why(root) == 0, "pop-ups: the modal layer is the dialog check's (its own word)");
    /* too deep to ask: never */
    root = popup_scene(1, 0);
    static Node deep[4200];
    Node *at = &pnodes[10];
    for (int i = 0; i < 4200; i++) { memset(&deep[i], 0, sizeof deep[i]); deep[i].id = 9000 + i; add(at, &deep[i]); at = &deep[i]; }
    CHECK(hands_popup_why(root) == HANDS_WHY_NEVER, "pop-ups: a tree too deep to ask: never (fail closed)");
    /* a final control in a layer: a sheet's button does not close the agent's text (its press is asked for itself); a
     * row of a menu that says it takes the keys (handsPopup) does */
    root = popup_scene(1, 0);
    /* fail closed: a surface of these layers that nothing classified (no handsPopup: a theme's menu, a panel) */
    pnodes[9].hands_popup = 0;
    CHECK(hands_popup_why(root) == HANDS_WHY_DENIED_NODE, "unclassified: a surface with no mark is refused, free rows or not");
    pnodes[3].s.z_index = 40;
    CHECK(hands_popup_why(root) == HANDS_WHY_DENIED_NODE, "unclassified: in the overlay layer too");
    pnodes[3].s.z_index = 60;
    CHECK(hands_popup_why(root) == 0, "unclassified: the modal layer is not asked (the dialog check's)");
    pnodes[3].s.z_index = 50;
    hands_field_set(&pnodes[7]);
    CHECK(hands_popup_why(root) == HANDS_WHY_DENIED_NODE, "unclassified: a text field with the keys elsewhere (a window behind) lifts nothing");
    hands_field_set(NULL);
    Node *fld = &pnodes[18];
    add(&pnodes[9], fld); box(fld, 905, 460, 180, 24); hands_field_set(fld);
    CHECK(hands_popup_why(root) == 0, "unclassified: the text field with the keys inside it: the agent's keys go in");
    pnodes[10].hands_final = 1;
    CHECK(hands_popup_why(root) == 0, "unclassified: a sheet's final button beside that field is asked at its press, not here");
    /* the holder is one: the text focus goes to a menu's token ("none") and the surface is refused at once; nothing
     * is left on the field's node. A node that took the field's freed id is not the field */
    hands_field_set(NULL);
    CHECK(hands_popup_why(root) == HANDS_WHY_DENIED_NODE, "field: a menu takes the keys from the field (none has them): refused at once");
    hands_field_set(fld); fld->serial = 77;
    CHECK(hands_popup_why(root) == HANDS_WHY_DENIED_NODE, "field: a new node with the field's old id is not the field");
    hands_field_set(fld);
    CHECK(hands_popup_why(root) == 0, "field: said again, it is");
    /* the field mark gives, so it must lift that rule alone */
    pnodes[10].hands_final = 0; pnodes[10].hands_deny = 3;
    CHECK(hands_popup_why(root) == HANDS_WHY_NEVER, "field mark: a never row is still never");
    pnodes[10].hands_deny = 1;
    CHECK(hands_popup_why(root) == HANDS_WHY_DENIED_NODE, "field mark: a person-only row is still the person's");
    pnodes[10].hands_deny = 0; pnodes[8].hands_deny = 2;
    CHECK(hands_popup_why(root) == HANDS_WHY_DENIED_NODE, "field mark: a lendable surface, not lent, is still the person's");
    pnodes[8].hands_deny = 0; fld->protect = 1;
    CHECK(hands_popup_why(root) == HANDS_WHY_PROTECTED, "field mark: a protected field is still protected");
    fld->protect = 0; pnodes[9].hands_popup = 1; pnodes[10].hands_final = 1;
    CHECK(hands_popup_why(root) == HANDS_WHY_FINAL, "field mark: a marked menu's final row is still final");
    pnodes[9].hands_popup = 0; pnodes[10].hands_final = 0;
    add(&pnodes[3], &pnodes[19]); box(&pnodes[19], 100, 100, 200, 300);
    CHECK(hands_popup_why(root) == HANDS_WHY_DENIED_NODE, "field mark: another unclassified surface beside the field's is still refused");
    pnodes[19].s.display_none = 1;
    CHECK(hands_popup_why(root) == 0, "unclassified: not while it is display none");
    /* a mark that is not shown neither excuses nor classifies */
    fld->s.display_none = 1;
    CHECK(hands_popup_why(root) == HANDS_WHY_DENIED_NODE, "field mark: a field that is display none excuses nothing");
    fld->s.display_none = 0; hands_field_set(NULL); fld->hands_popup = 1; fld->s.display_none = 1;
    CHECK(hands_popup_why(root) == HANDS_WHY_DENIED_NODE, "unclassified: a handsPopup that is display none classifies nothing");
    fld->hands_popup = 0; hands_field_set(fld); fld->s.display_none = 0; pnodes[19].s.display_none = 1;
    /* the field in a sibling surface excuses its own surface only (asked above); in another layer, nothing */
    hands_field_set(&pnodes[13]); add(&pnodes[4], &pnodes[13]); box(&pnodes[13], 10, 10, 100, 20);
    CHECK(hands_popup_why(root) == HANDS_WHY_DENIED_NODE, "field mark: a field in another layer (a tooltip's) excuses nothing");
    hands_field_set(NULL); fld->s.display_none = 1; pnodes[9].s.display_none = 1;
    /* a theme's keeper of a layer, a point: nothing once laid out; before the layout every box counts */
    pnodes[19].s.display_none = 0; box(&pnodes[19], 0, 0, 1, 1); pnodes[3].layout_ok = 1;
    CHECK(hands_popup_why(root) == 0, "unclassified: a box of one point in a laid-out layer is no surface");
    pnodes[3].layout_ok = 0;
    CHECK(hands_popup_why(root) == HANDS_WHY_DENIED_NODE, "unclassified: before the layer is laid out every box counts (fail closed)");
    root = popup_scene(1, 0);
    pnodes[10].hands_final = 1;
    CHECK(hands_popup_why(root) == HANDS_WHY_FINAL, "pop-ups: a final row of a menu in a layer (a theme's menu with Empty Trash)");
    pnodes[10].hands_final = 2;
    CHECK(hands_popup_why(root) == 0, "pop-ups: an 'auto' final row outside a person-only surface is not final");
    /* a row that opens a submenu holding a person's row carries a never mark of no size (sdk/menunav.js holdsPersonRow) */
    add(&pnodes[10], &pnodes[16]); box(&pnodes[16], 0, 0, 0, 0); pnodes[16].hands_deny = 3; pnodes[9].hands_popup = 1;
    CHECK(hands_popup_why(root) == HANDS_WHY_NEVER, "pop-ups: a menu row marked for its submenu's person row: the keys are refused before the submenu opens");
    pnodes[16].hands_deny = 0;
    pnodes[5].hands_grant = 1; add(&pnodes[5], &pnodes[14]); pnodes[14].hands_popup = 1; box(&pnodes[14], 320, 240, 220, 60);
    add(&pnodes[14], &pnodes[15]); box(&pnodes[15], 325, 245, 210, 24); pnodes[15].hands_final = 2;
    CHECK(hands_popup_why(root) == HANDS_WHY_FINAL, "in place: an 'auto' final row of a menu in the window the person lent is final, as its click is");
    pnodes[5].hands_grant = 0;
    CHECK(hands_popup_why(root) == 0, "in place: the same row in a window that is nobody's to lend is not");
    /* a menu drawn in place (handsPopup), in a free window of the theme's own tree: Files' context menu */
    root = popup_scene(0, 0);
    Node *cm = &pnodes[14], *r1 = &pnodes[15], *r2 = &pnodes[16], *r3 = &pnodes[17];
    add(&pnodes[5], cm); box(cm, 320, 240, 220, 120); cm->hands_popup = 1;
    add(cm, r1); box(r1, 325, 245, 210, 24);
    add(cm, r2); box(r2, 325, 269, 210, 24);
    add(cm, r3); box(r3, 325, 293, 210, 24);
    CHECK(hands_popup_why(root) == 0, "in place: a menu of free rows: the agent's keys go in");
    r3->hands_deny = 3;
    CHECK(hands_popup_why(root) == HANDS_WHY_NEVER, "in place: a menu with a never row (Share with an Android app): every key refused");
    r3->hands_deny = 0; r2->hands_final = 1;
    CHECK(hands_popup_why(root) == HANDS_WHY_FINAL, "in place: a menu with a final row (Delete Immediately)");
    r2->hands_final = 0; r1->hands_deny = 1;
    CHECK(hands_popup_why(root) == HANDS_WHY_DENIED_NODE, "in place: a menu with a person-only row");
    r1->hands_deny = 0; r1->protect = 1;
    CHECK(hands_popup_why(root) == HANDS_WHY_PROTECTED, "in place: a protected row");
    r1->protect = 0; r3->hands_deny = 3; cm->s.display_none = 1;
    CHECK(hands_popup_why(root) == 0, "in place: not while the menu is display none");
    cm->s.display_none = 0; cm->hands_popup = 0;
    CHECK(hands_popup_why(root) == 0, "in place: a never row that is no menu's (a button of the page) is the focus's matter, as before");
    cm->hands_popup = 1; pnodes[1].s.z_index = HANDS_SYSTEM_Z;
    CHECK(hands_popup_why(root) == 0, "in place: the system band is not asked here (its own check refuses)");
    pnodes[1].s.z_index = 0;
    CHECK(hands_node_why(&pnodes[7], popup_scene(0, 2), 0) == HANDS_WHY_DENIED_NODE && hands_node_why(&pnodes[5], &pnodes[0], 0) == 0, "a node's place: the page's button the person's, the sidebar the agent's");
}
static int boxes_said(const Node *root, int cw, int ch, BrokerHandsWin *wins) {
    int16_t b[BH_BOXES][4];
    uint8_t k[BH_BOXES];
    int n = hands_boxes(root, (float)cw, (float)ch, b, k, BH_BOXES);
    char msg[1280];
    int o = snprintf(msg, sizeof msg, "0 %d %d %d", cw, ch, n < 0 ? 1 : n);
    if (n < 0) o += snprintf(msg + o, sizeof msg - (size_t)o, " 3 0 0 %d %d", cw, ch);      /* as appclient.c: the whole window */
    for (int i = 0; i < n; i++) o += snprintf(msg + o, sizeof msg - (size_t)o, " %d %d %d %d %d", k[i], b[i][0], b[i][1], b[i][2], b[i][3]);
    BrokerHandsWin w;
    memset(wins, 0, sizeof(BrokerHandsWin) * BH_WINS);
    if (brokerhands_parse(msg, (size_t)o, &w) || brokerhands_store(wins, BH_WINS, &w)) return -2;
    return n;
}
static void boxes(void) {
    static BrokerHandsWin wins[BH_WINS];
    for (int i = 0; i < 1200; i++) { memset(&nodes[i], 0, sizeof nodes[i]); nodes[i].id = i; }
    Node *root = &nodes[1], *page = &nodes[2], *host = &nodes[3];
    box(root, 0, 0, 1000, 700);
    add(root, page);  box(page, 0, 0, 1000, 700);
    add(root, host);  box(host, 0, 0, 1000, 700);                   /* the window's overlay host */
    Node *rules = &nodes[4], *btn = &nodes[5], *free_row = &nodes[6];
    add(page, rules); box(rules, 200, 100, 600, 200); rules->hands_deny = 1;    /* Settings → Rules: person-only */
    add(rules, btn);  box(btn, 220, 120, 200, 30);
    add(page, free_row); box(free_row, 200, 320, 600, 300);                     /* the agent's */
    brokerhands_open(0);
    CHECK(boxes_said(root, 1000, 700, wins) == 1 && brokerhands_point(wins, BH_WINS, 300, 150) == 1 && brokerhands_point(wins, BH_WINS, 300, 400) == 0,
          "a person-only section: one box, the rest of the window is the agent's");
    /* the person opens the section's Dropdown: Overlay's node (the anchor's rect, handsDeny from the section's scope) in
     * the overlay host, the list an absolute child below it, over the free rows */
    Node *ov = &nodes[7], *list = &nodes[8], *item = &nodes[9];
    add(host, ov);    box(ov, 220, 120, 200, 30); ov->hands_deny = 1;
    add(ov, list);    box(list, 220, 154, 260, 240);
    add(list, item);  box(item, 220, 330, 260, 30);
    int n = boxes_said(root, 1000, 700, wins);
    CHECK(n == 2, "the list has a box of its own; its items and the anchor (inside the section) don't: %d", n);
    CHECK(brokerhands_point(wins, BH_WINS, 300, 340) == 1, "an agent's click on the list's item, below the section: person-only");
    CHECK(brokerhands_point(wins, BH_WINS, 479, 393) == 1 && brokerhands_point(wins, BH_WINS, 481, 340) == 0 && brokerhands_point(wins, BH_WINS, 300, 395) == 0,
          "and only the list: the rows beside and below it stay the agent's");
    CHECK(brokerhands_keys(wins, BH_WINS) == 1, "keys: refused while it shows");
    brokerhands_open(1);
    CHECK(brokerhands_point(wins, BH_WINS, 300, 340) == 0, "level full opens a person-only list");
    brokerhands_open(0);
    /* the anchor has no size (a pop-up opened at a point): the node itself has no box, what it holds has */
    box(ov, 500, 400, 0, 0);
    box(list, 500, 404, 200, 120);
    box(item, 500, 404, 200, 30);
    box(rules, 0, 0, 0, 0);                         /* and the section itself is out of sight */
    n = boxes_said(root, 1000, 700, wins);
    CHECK(n == 2 && brokerhands_point(wins, BH_WINS, 230, 130) == 1 && brokerhands_point(wins, BH_WINS, 550, 420) == 1 && brokerhands_keys(wins, BH_WINS) == 1, "a node of no size: what it holds is still person-only (%d)", n);
    /* 'never': the list is never too, at every level (it used to stop at the node's own box) */
    box(rules, 200, 100, 600, 200);
    box(ov, 220, 120, 200, 30); box(list, 220, 154, 260, 240); box(item, 220, 330, 260, 30);
    rules->hands_deny = 3; ov->hands_deny = 3;
    n = boxes_said(root, 1000, 700, wins);
    brokerhands_open(1);
    CHECK(n == 2 && brokerhands_point(wins, BH_WINS, 300, 340) == 3 && brokerhands_point(wins, BH_WINS, 300, 150) == 3, "never: the list too, at full (%d)", n);
    brokerhands_open(0);
    CHECK(brokerhands_point(wins, BH_WINS, 300, 340) == 1, "never below full: refused");
    /* a never node inside a person-only one keeps a box of its own (full opens the one, not the other); a protected
     * node inside too */
    rules->hands_deny = 1; ov->hands_deny = 1;
    item->hands_deny = 3;
    btn->protect = 1;
    n = boxes_said(root, 1000, 700, wins);
    brokerhands_open(1);
    CHECK(n == 4 && brokerhands_point(wins, BH_WINS, 300, 340) == 3 && brokerhands_point(wins, BH_WINS, 300, 200) == 0 && brokerhands_point(wins, BH_WINS, 230, 130) == 2,
          "full: the list opens, the never item and the protected button don't (%d)", n);
    brokerhands_open(0);
    item->hands_deny = 0; btn->protect = 0;
    /* a protected node: what it holds outside its box is protected too (the desktop's own process goes up the parents) */
    Node *pw = &nodes[10], *pwkid = &nodes[11];
    add(free_row, pw); box(pw, 220, 340, 100, 30); pw->protect = 1;
    add(pw, pwkid);    box(pwkid, 220, 500, 100, 30);
    ov->s.display_none = 1;
    n = boxes_said(root, 1000, 700, wins);
    brokerhands_open(1);
    CHECK(n == 3 && brokerhands_point(wins, BH_WINS, 230, 350) == 2 && brokerhands_point(wins, BH_WINS, 230, 510) == 2 && brokerhands_point(wins, BH_WINS, 230, 480) == 0,
          "a protected node and what it holds below it, at full too (%d)", n);
    brokerhands_open(0);
    /* inside a person-only list a protected node's child stays protected at full */
    pw->protect = 0;
    ov->s.display_none = 0;
    item->protect = 1;
    add(item, &nodes[15]); box(&nodes[15], 500, 330, 40, 30);                   /* outside the list */
    n = boxes_said(root, 1000, 700, wins);
    brokerhands_open(1);
    CHECK(brokerhands_point(wins, BH_WINS, 510, 340) == 2 && brokerhands_point(wins, BH_WINS, 300, 340) == 2 && brokerhands_point(wins, BH_WINS, 300, 200) == 0,
          "a protected item of a person-only list, and what it holds: closed at full (%d)", n);
    brokerhands_open(0);
    item->protect = 0;
    item->first = item->last = NULL;
    /* a node both protected and person-only with many children outside it (Overlay's node in a protected window): the
     * children are protected, one box when they lie in one already said, and no run past the limit */
    Node *both = &nodes[20], *sheet = &nodes[21];
    add(free_row, both); box(both, 600, 330, 10, 10); both->protect = 1; both->hands_deny = 1;
    add(both, sheet);    box(sheet, 600, 350, 300, 250);
    for (int i = 0; i < 40; i++) { Node *x = &nodes[200 + i]; add(sheet, x); box(x, 610, 355 + 6 * (float)i, 200, 5); }
    n = boxes_said(root, 1000, 700, wins);
    brokerhands_open(1);
    CHECK(n > 0 && n <= 5 && brokerhands_point(wins, BH_WINS, 620, 400) == 2, "protected and person-only with forty children: a few boxes, closed at full (%d)", n);
    brokerhands_open(0);
    both->protect = 0; both->hands_deny = 0;
    free_row->last = both->prev; both->prev->next = NULL;
    /* a strip thinner than a pixel still holds a whole point */
    Node *thin = &nodes[16];
    add(free_row, thin); box(thin, 700.2f, 600, 0.9f, 20); thin->hands_deny = 1;
    n = boxes_said(root, 1000, 700, wins);
    CHECK(brokerhands_point(wins, BH_WINS, 701, 610) == 1, "a strip under a pixel wide has a box (%d)", n);
    thin->hands_deny = 0;
    /* drawn through a scale (a pop-in, a zoomed pane): the box is where it shows, not its layout box */
    static NodeTf tf2;
    tf2.world = (Affine){ 2, 0, 0, 2, -220, -120 };         /* twice the size around the button's corner (220,120) */
    btn->has_tf = 1; btn->tf = &tf2;
    box(rules, 200, 100, 100, 60);                          /* the button's layout box 220..420 leaves it; shown 220..620 x 120..180 */
    n = boxes_said(root, 1000, 700, wins);
    CHECK(n > 0 && brokerhands_point(wins, BH_WINS, 600, 170) == 1 && brokerhands_point(wins, BH_WINS, 640, 170) == 0 && brokerhands_point(wins, BH_WINS, 950, 650) == 0,
          "a scaled person-only node: marked where it shows, the window stays the agent's (%d)", n);
    btn->tf = NULL;
    n = boxes_said(root, 1000, 700, wins);
    CHECK(n == -1, "a transform that can't be asked: the whole window (%d)", n);
    btn->has_tf = 0;
    box(rules, 200, 100, 600, 200);
    /* a scaled pane that clips (nobody's itself) with a person-only child: the clip is where the pane shows, so the
     * child's part inside it is marked and the part it cuts away isn't; with no transform to ask: the whole window */
    {
        static NodeTf ptf, ctf;
        Node *pane = &nodes[30], *kid = &nodes[31];
        add(free_row, pane); box(pane, 300, 520, 100, 50); pane->s.overflow_hidden = 1;
        add(pane, kid);      box(kid, 300, 520, 100, 100); kid->hands_deny = 1;
        ptf.world = (Affine){ 2, 0, 0, 2, -300, -520 };       /* the pane shows at 300..500 x 520..620 */
        ctf.world = ptf.world;                                /* the child under it: 300..500 x 520..720 */
        pane->has_tf = 1; pane->tf = &ptf; kid->has_tf = 1; kid->tf = &ctf;
        n = boxes_said(root, 1000, 700, wins);
        CHECK(n > 0 && brokerhands_point(wins, BH_WINS, 490, 610) == 1 && brokerhands_point(wins, BH_WINS, 490, 640) == 0 && brokerhands_point(wins, BH_WINS, 510, 600) == 0,
              "a scaled clipping pane: its person-only child marked where the pane shows, not past it (%d)", n);
        pane->hands_deny = 1;                                 /* marked itself: transformed once, the same place */
        n = boxes_said(root, 1000, 700, wins);
        CHECK(n > 0 && brokerhands_point(wins, BH_WINS, 490, 610) == 1 && brokerhands_point(wins, BH_WINS, 510, 600) == 0 && brokerhands_point(wins, BH_WINS, 490, 640) == 0,
              "a scaled person-only pane that clips: one transform, the same place (%d)", n);
        pane->hands_deny = 0;
        pane->tf = NULL;
        CHECK(boxes_said(root, 1000, 700, wins) == -1, "a scaled clipping pane with no transform to ask: the whole window");
        pane->has_tf = 0; kid->has_tf = 0; kid->tf = NULL; kid->hands_deny = 0; pane->s.overflow_hidden = 0;
        free_row->last = pane->prev; pane->prev->next = NULL;
    }
    ov->s.display_none = 1;
    /* what an overflow-hidden parent clips away is not on the screen: no box there; a hidden list: none */
    Node *clip = &nodes[12], *deny2 = &nodes[13], *far = &nodes[14];
    add(free_row, clip); box(clip, 600, 330, 150, 100); clip->s.overflow_hidden = 1;
    add(clip, deny2);    box(deny2, 600, 330, 150, 40); deny2->hands_deny = 1;
    add(deny2, far);     box(far, 600, 380, 150, 200);                           /* 380..580, cut at 430 */
    ov->s.display_none = 1;
    n = boxes_said(root, 1000, 700, wins);
    CHECK(n == 3 && brokerhands_point(wins, BH_WINS, 610, 420) == 1 && brokerhands_point(wins, BH_WINS, 610, 440) == 0 && brokerhands_point(wins, BH_WINS, 300, 340) == 0,
          "clipped to what shows; a hidden list has no box (%d)", n);
    /* The person-only place scrolled wholly out of sight (a field in it may still hold the keyboard): no box where it
     * would be, and one pixel at the window's corner, so the session goes on refusing an agent's key and text
     * (hands_keys_place asks brokerhands_keys for both; the app is never the one that refuses). */
    rules->s.display_none = 1;
    box(deny2, 600, 500, 150, 40); box(far, 600, 550, 150, 20);
    n = boxes_said(root, 1000, 700, wins);
    CHECK(n == 1 && brokerhands_keys(wins, BH_WINS) == 1 && brokerhands_point(wins, BH_WINS, 610, 510) == 0 && brokerhands_point(wins, BH_WINS, 610, 400) == 0,
          "person-only, scrolled out of sight: an agent's key and text refused, the place it left is the agent's (%d)", n);
    brokerhands_open(1);
    CHECK(brokerhands_keys(wins, BH_WINS) == 0, "level full: a person-only place's keys are open, in sight or not");
    brokerhands_open(0);
    /* a protected node (a password field) scrolled away: an agent's key and text refused at every level */
    deny2->hands_deny = 0; deny2->protect = 1;
    n = boxes_said(root, 1000, 700, wins);
    CHECK(n == 1 && brokerhands_keys(wins, BH_WINS) == 2, "protected, scrolled out of sight: key and text refused (%d)", n);
    brokerhands_open(1);
    CHECK(brokerhands_keys(wins, BH_WINS) == 2, "protected, out of sight, at full: still refused");
    brokerhands_open(0);
    /* the same when the clip that hides it has no size at all (a collapsed pane): what it holds is asked */
    box(deny2, 600, 330, 150, 40); box(far, 600, 380, 150, 20);
    box(clip, 600, 330, 150, 0);
    n = boxes_said(root, 1000, 700, wins);
    CHECK(n == 1 && brokerhands_keys(wins, BH_WINS) == 2, "protected inside a collapsed pane: key and text refused (%d)", n);
    box(clip, 600, 330, 150, 100);
    /* never out of sight: closed at full too; nothing marked laid out: no box, keys free */
    deny2->protect = 0; deny2->hands_deny = 3;
    box(deny2, 600, 500, 150, 40);
    n = boxes_said(root, 1000, 700, wins);
    brokerhands_open(1);
    CHECK(n == 1 && brokerhands_keys(wins, BH_WINS) == 3, "never, out of sight, at full: refused (%d)", n);
    brokerhands_open(0);
    deny2->hands_deny = 0;
    n = boxes_said(root, 1000, 700, wins);
    CHECK(n == 0 && brokerhands_keys(wins, BH_WINS) == 0, "nothing marked laid out: no box, keys free (%d)", n);
    deny2->hands_deny = 1;
    box(deny2, 600, 330, 150, 40); box(far, 600, 380, 150, 200);
    rules->s.display_none = 0;
    deny2->hands_deny = 0;
    ov->s.display_none = 0;
    /* a list out of the window: cut to the window; whole outside: no box */
    box(list, 900, 600, 300, 300);
    box(item, 1100, 800, 50, 50);
    n = boxes_said(root, 1000, 700, wins);
    CHECK(n == 2 && brokerhands_point(wins, BH_WINS, 999, 699) == 1, "cut to the window (%d)", n);
    /* more boxes than the message holds: the whole window, never (fail closed) */
    box(list, 220, 154, 260, 240);
    for (int i = 0; i < 40; i++) { Node *x = &nodes[100 + i]; add(rules, x); box(x, 10 + 20 * (float)i, 650, 10, 10); }
    n = boxes_said(root, 1000, 700, wins);
    brokerhands_open(1);
    CHECK(n == -1 && brokerhands_point(wins, BH_WINS, 5, 5) == 3 && brokerhands_keys(wins, BH_WINS) == 3, "too many boxes: the whole window is closed, at full too (%d)", n);
    brokerhands_open(0);
    CHECK(hands_boxes(NULL, 100, 100, NULL, NULL, 0) == -1 && hands_boxes(root, 0, 100, (int16_t[1][4]){ { 0 } }, (uint8_t[1]){ 0 }, 1) == -1, "no tree, no size: -1");
    /* many items inside one list: still two boxes (what is inside a said box needs none) */
    for (int i = 0; i < 40; i++) box(&nodes[100 + i], 230, 160 + 5 * (float)i, 100, 5);
    for (int i = 0; i < 40; i++) nodes[100 + i].parent = NULL;
    rules->first = btn; rules->last = btn; btn->next = NULL;
    for (int i = 0; i < 40; i++) { nodes[100 + i].next = nodes[100 + i].prev = NULL; add(list, &nodes[100 + i]); }
    n = boxes_said(root, 1000, 700, wins);
    CHECK(n == 2, "forty items in the list: two boxes (%d)", n);
}

/* lordos-mcp's pure parts: the tools, the errors' sentences, a screenshot's points, base64, the GIF */
/* F1, F5 and the rest: the security-state natives an agent's input never sets off */
/* Screenshot's maxdim: 64..2560, or HANDS_SHOT_NATIVE (lordos-mcp's save: the capture at its own size, maxdim 0) */
static int shot_maxdim(uint32_t u, int *maxdim) {
    DBuf body;
    dw_init(&body);
    dw_str(&body, "display");
    for (int i = 0; i < 4; i++) dw_i32(&body, 0);
    dw_u32(&body, u);
    DHdr h = { .type = DBUS_CALL, .path = HANDS_BUS_PATH, .iface = HANDS_BUS_IFACE, .member = "Screenshot", .dest = HANDS_BUS_NAME,
               .sig = "siiiiu", .serial = 7 };
    DBuf raw;
    dw_init(&raw);
    int ok = -1;
    DMsg m;
    if (!dbus_build(&h, &body, &raw) && !dbus_msg_parse(raw.p, raw.n, &m)) {
        HandsReq r;
        ok = handsbus_parse(&m, &r);
        if (!ok) *maxdim = r.maxdim;
        dbus_msg_free(&m);
    }
    dw_free(&raw);
    dw_free(&body);
    return ok;
}

static void native_guard(void) {
    int md = -1;
    CHECK(!shot_maxdim(0, &md) && md == HANDS_SHOT_MAXDIM, "Screenshot: the default size (%d)", md);
    CHECK(!shot_maxdim(800, &md) && md == 800, "Screenshot: a size asked for");
    CHECK(!shot_maxdim(HANDS_SHOT_NATIVE, &md) && md == 0, "Screenshot: native, not scaled (%d)", md);
    CHECK(shot_maxdim(2561, &md) && shot_maxdim(63, &md) && shot_maxdim(65534, &md), "Screenshot: any other size refused");
    int ow = 0, oh = 0;
    hands_fit(3840, 2160, 0, 0, &ow, &oh);
    CHECK(ow == 3840 && oh == 2160, "native: kept at %dx%d", ow, oh);
    hands_fit(300, 200, 0, 1, &ow, &oh);
    CHECK(ow == 300 && oh == 200, "native: a region never grown (%dx%d)", ow, oh);
    const char *refused[] = { "keyring.request", "vault.request", "vault.fidoAttach", "term.fill", "term.saveSecret", "fw.setAppRule", "fw.addRule", "fw.setMode",
                              "fw.removeList", "perms.set", "admin.request", "sentinela.unblock", "themes.trust", "themes.remove",
                              "hands.serve", "hands.answer", "share.answer", "session.power",
                              "media.screenshot", "media.screenRecord",   /* F1 of the 0.8.9.6.2 scan: Screenshots' unredacted capture */
                              "mail.saveConfig",                           /* F3: Mail's trusted certificates and accounts */
                              "cloud.add", "cloud.answer", "cloud.remove", "cloud.emptyTrash",     /* F4: Settings → Cloud */
                              "cloud.beginSignIn", "cloud.openSignInPage", "cloud.setEnabled", "cloud.link", "cloud.delete",
                              "cloud.cryptDraft", "cloud.exportKit", "cloud.addCrypt",
                              "cloud.kitRead", "cloud.importCrypt", "cloud.deleteKit",     /* #265: an encrypted folder's key and kit */
                              "webapps.setPermission", "webapps.setUserAgent",             /* F1 of the 0.8.9.6.3 scan */
                              "vm.setTransferWrite",                                       /* #292: a machine writing into its transfer folder */
                              /* (2026-12-04) the camera and the microphone are the person's at every level */
                              "media.camera", "media.photo", "media.audioRecord", "studio.preview", "webapps.answer",
                              /* (S7, 2026-12-07) files never go to an Android app on an agent's input */
                              "android.share", "android.shareTargets",
                              /* (2026-12-24) the "Game controllers" switch; there is no other native about a controller */
                              "android.gamepads",
                              /* (2026-12-08) the Store's Android section: install, update, remove, a repository's switch */
                              "android.store.install", "android.store.remove", "android.store.setRepo",
                              /* (2026-12-23) safes */
                              "safe.info", "safe.create", "safe.open", "safe.close", "safe.addWay", "safe.removeWay", "safe.newRecovery", "safe.shrink",
                              "safe.setClosing", "safe.ask",
                              /* (2026-12-29) how encrypted backups open, and opening them */
                              "backup.keysAsk", "backup.keysNoted", "backup.keysLook" };
    for (size_t i = 0; i < sizeof refused / sizeof refused[0]; i++) CHECK(hands_native_guard(refused[i]) == HANDS_G_REFUSE, "lord.%s refused to an agent", refused[i]);
    CHECK(hands_native_guard("clipboard.get") == HANDS_G_CLIP, "lord.clipboard.get: empty while a secret");
    const char *free_[] = { "android.store.catalog", "android.store.refresh", "android.store.take", "android.store.installx", "fs.list", "term.write", "fw.status", "fw.rules", "perms.get", "vaultx.y", "vault.poll", "vault.available", "admin.available", "hands.status", "themes.list", "term.fillx",
                            "backup.status", "backup.keysOp", "backup.keysCancel", "backup.keysLock",
                            "media.saveImage", "media.copyImage", "media.crop", "media.screenshotx",
                            "mail.config", "mail.request", "mail.saveConfigx", "cloud.status", "cloud.list", "cloud.links", "cloud.unlink",
                            "cloud.cancelSignIn", "cloud.rename", "cloud.pause", "cloud.keep", "cloud.free", "cloud.setOptions",
                            "webapps.list", "webapps.setPermissionx", "webapps.launch", "vm.transferWrite", "vm.transferFolder",
                            /* ending a capture, the list of cameras and LordOS Studio's settings are never refused by name
                             * (the shell re-sends the settings whenever they change); a video's start is refused in
                             * the native (media.cameraRecord with a file), its end is not */
                            "media.close", "media.stop", "media.cameras", "media.camerasAsync", "media.cameraRecord", "media.camerax",
                            "studio.endPreview", "studio.status", "studio.set", "studio.setBackground",
                            /* Machines: one call turns a microphone or a USB device on and off, so the natives decide
                             * (hands_capture_on_refused, ownership test above), never the name */
                            "vm.sound", "vm.usbAttach", "vm.usbDetach", "vm.usbAuto", "vm.set",
                            /* the level meter and the wave of a microphone: refused in the natives when turned on */
                            "sound.meter", "sound.spectrum", "sound.setMute", "sound.setDefault", "sound.setPort", "sound.move", "webapps.asks", "webapps.answerx" };
    for (size_t i = 0; i < sizeof free_ / sizeof free_[0]; i++) CHECK(hands_native_guard(free_[i]) == HANDS_G_NONE, "lord.%s left alone", free_[i]);
    /* a shell re-mounted by a theme switch the agent clicked registers its cursor again and re-sends the person's motion
     * (QA ws168: the violet cursor never came back): neither is on the closed list; the cursor's nodes are checked in
     * handscur.c and motion refuses only a change */
    /* (stage 1, docs/TEXT-INPUT-SECRET.md) the natives that use a secret field's text are the person's only; asking a
     * closed rule about a field, and the string natives beside them that were never on the list, are as they were */
    {
        static const char *const s1[] = { "greeter.login", "users.rescue", "sshroot.set", "sshroot.key", "sshroot.password", "remote.setIce", "install.start",
                                          "vm.keyEnterSecret", "sftp.openRoot" };
        for (size_t i = 0; i < sizeof s1 / sizeof s1[0]; i++) CHECK(hands_native_guard(s1[i]) == HANDS_G_REFUSE, s1[i]);
        CHECK(hands_native_guard("secret.check") == HANDS_G_NONE && hands_native_guard("secret.close") == HANDS_G_NONE, "lord.secret.check and close: not refused");
        /* (stage 3) lord-vault into a field, a kept password, the keyring written from one, and the network's requests
         * built in C; dropping a kept password is never refused */
        static const char *const s3[] = { "secret.fill", "secret.keep", "secret.store", "secret.keepSave", "net.wifiConnect", "net.vpnSave", "net.vpnCredentials", "lan.mount", "fileshare.setPassword", "fileshare.status" };
        for (size_t i = 0; i < sizeof s3 / sizeof s3[0]; i++) CHECK(hands_native_guard(s3[i]) == HANDS_G_REFUSE, s3[i]);
        CHECK(hands_native_guard("secret.keepDrop") == HANDS_G_NONE && hands_native_guard("net.interfaces") == HANDS_G_NONE && hands_native_guard("lan.listShares") == HANDS_G_NONE
              && hands_native_guard("mail.authKept") == HANDS_G_NONE, "the natives beside them: as before (a source that is not text is refused inside, js_secsrc.c)");
        CHECK(hands_native_guard("remote.status") == HANDS_G_NONE && hands_native_guard("vm.keyEnter") == HANDS_G_NONE && hands_native_guard("sftp.request") == HANDS_G_NONE
              && hands_native_guard("greeter.send") == HANDS_G_NONE && hands_native_guard("users.list") == HANDS_G_NONE, "the natives beside them: as before");
    }
    CHECK(hands_native_guard("hands.cursor") == HANDS_G_NONE, "lord.hands.cursor: a re-mounted shell registers it again");
    CHECK(hands_native_guard("hands.motion") == HANDS_G_NONE, "lord.hands.motion: not refused by name");
    hands_motion(HANDS_MODE_HUMAN, 0);
    CHECK(hands_motion_allowed(HANDS_MODE_HUMAN, 0, 1), "the agent's input: the same motion again is allowed");
    CHECK(!hands_motion_allowed(HANDS_MODE_MACHINE, 0, 1), "the agent's input: human to machine refused");
    CHECK(!hands_motion_allowed(HANDS_MODE_HUMAN, 1, 1), "the agent's input: reduce motion on refused");
    CHECK(hands_motion_allowed(HANDS_MODE_MACHINE, 1, 0), "the person's input: any change");
    hands_motion(HANDS_MODE_MACHINE, 1);
    CHECK(hands_motion_allowed(HANDS_MODE_MACHINE, 1, 1) && !hands_motion_allowed(HANDS_MODE_HUMAN, 1, 1), "machine and reduce kept, back to human refused");
    hands_motion(HANDS_MODE_MACHINE, 0);
    /* lord.admin.request under an agent's input: only the closed catalog actions, with their exact argument shapes
     * (maintainer-approved 2026-11-26, docs/HANDS.md) */
    struct { const char *a, *arg; int ok; } adm[] = {
        { "wallpaper-get", "aurora-flow 2160.hevc", 1 }, { "wallpaper-get", "alma-sea 1080.jpeg", 1 },
        { "wallpaper-remove", "aurora-flow 1080.h264", 1 }, { "wallpaper-login", "default", 1 },
        { "wallpaper-login", "still alma-dawn", 1 }, { "wallpaper-login", "still cat:city-rain", 1 },
        { "wallpaper-login", "aurora-flow 2160.hevc", 1 }, { "studio-bg-get", "office-blur full", 1 },
        { "studio-bg-get", "beach 2160.h264", 1 },
        /* a person's own picture, Studio's removal, any other action */
        { "wallpaper-image", "/home/u/Pictures/me.jpg", 0 }, { "wallpaper-image", "remove 0123456789abcdef", 0 },
        { "wallpaper-login-image", "0123456789abcdef", 0 }, { "studio-bg-remove", "beach full", 0 },
        { "user-add", "eve", 0 }, { "pkg-install", "aurora-flow 2160.hevc", 0 }, { "fw-set", "default", 0 },
        /* a name with a prefix or a suffix, another case */
        { "wallpaper-get2", "aurora-flow 2160.hevc", 0 }, { "xwallpaper-get", "aurora-flow 2160.hevc", 0 },
        { "wallpaper-get ", "aurora-flow 2160.hevc", 0 }, { " wallpaper-get", "aurora-flow 2160.hevc", 0 },
        { "Wallpaper-get", "aurora-flow 2160.hevc", 0 }, { "wallpaper-", "aurora-flow 2160.hevc", 0 },
        { "wallpaper-login-image2", "default", 0 }, { "", "default", 0 },
        /* malformed arguments: extra spaces, a path, a URL, a third word, odd characters */
        { "wallpaper-get", "aurora-flow  2160.hevc", 0 }, { "wallpaper-get", " aurora-flow 2160.hevc", 0 },
        { "wallpaper-get", "aurora-flow 2160.hevc ", 0 }, { "wallpaper-get", "aurora-flow 2160.hevc x", 0 },
        { "wallpaper-get", "aurora-flow", 0 }, { "wallpaper-get", "", 0 }, { "wallpaper-get", "aurora-flow ", 0 },
        { "wallpaper-get", " 2160.hevc", 0 }, { "wallpaper-get", "../etc 2160.hevc", 0 },
        { "wallpaper-get", "aurora-flow ../../x", 0 }, { "wallpaper-get", "/tmp/x 2160.hevc", 0 },
        { "wallpaper-get", "https://evil.example/x.mp4 1080.hevc", 0 }, { "wallpaper-get", "Aurora 2160.hevc", 0 },
        { "wallpaper-get", "-x 2160.hevc", 0 }, { "wallpaper-get", "aurora .hevc", 0 }, { "wallpaper-get", "aurora\t2160.hevc", 0 },
        { "wallpaper-get", "aurora 2160.hevc\n", 0 }, { "wallpaper-remove", "aurora-flow", 0 },
        { "wallpaper-login", "default ", 0 }, { "wallpaper-login", " default", 0 }, { "wallpaper-login", "Default", 0 },
        { "wallpaper-login", "still ", 0 }, { "wallpaper-login", "still  alma", 0 }, { "wallpaper-login", "still /tmp/x", 0 },
        { "wallpaper-login", "still cat:", 0 }, { "wallpaper-login", "still alma dawn", 0 }, { "wallpaper-login", "still", 0 },
        { "wallpaper-login", "still cat:a/b", 0 }, { "wallpaper-login", "/home/u/me.jpg", 0 }, { "wallpaper-login", "", 0 },
        { "studio-bg-get", "office-blur", 0 }, { "studio-bg-get", "office-blur full extra", 0 },
        /* (FIX-1 of the 0.8.9.6.2 QA, approved 2026-11-26) Machines' catalog images: the list, the image it names, stop */
        { "vm-image-list", "debian amd64", 1 }, { "vm-image-list", "whonix arm64", 1 },
        { "vm-image-list", "whonix amd64 Whonix-Xfce-18.0.8.7.Intel_AMD64.qcow2.libvirt.xz.sha512sums", 1 },
        { "vm-image-get", "debian amd64 debian-13.2.0-amd64-netinst.iso e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", 1 },
        { "vm-image-get", "whonix amd64 Whonix-Xfce-18.0.8.7.Intel_AMD64.qcow2.libvirt.xz e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", 1 },
        { "vm-image-get", "ubuntu arm64 ubuntu-24.04.3-live-server~arm64+largemem.iso E3B0C44298FC1C149AFBF4C8996FB92427AE41E4649B934CA495991B7852B855", 1 },
        { "vm-image-cancel", "", 1 },
        /* an address the person typed, a removal, other machine actions */
        { "vm-image-get-user", "https://example.org/x.iso e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855 -", 0 }, { "vm-image-remove", "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", 0 },
        { "vm-enable", "", 0 }, { "vm-kvm", "", 0 }, { "vm-net-bridge", "m1 eth0 52:54:00:00:00:01", 0 },
        /* malformed: an arch off the list, a URL or a path, a short or odd hash, a wrong count of words, spaces */
        { "vm-image-list", "debian i386", 0 }, { "vm-image-list", "debian", 0 }, { "vm-image-list", "Debian amd64", 0 },
        { "vm-image-list", "debian amd64 ../../etc/shadow", 0 }, { "vm-image-list", "debian amd64 a/b", 0 },
        { "vm-image-list", "debian amd64 .hidden", 0 }, { "vm-image-list", "debian amd64 x y", 0 },
        { "vm-image-list", "debian  amd64", 0 }, { "vm-image-list", "debian amd64 ", 0 }, { "vm-image-list", " debian amd64", 0 },
        { "vm-image-list", "https://evil.example/x amd64", 0 }, { "vm-image-list", "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa amd64", 0 },
        { "vm-image-get", "debian amd64 x.iso", 0 }, { "vm-image-get", "debian amd64 x.iso e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b85", 0 },
        { "vm-image-get", "debian amd64 x.iso e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b85g", 0 }, { "vm-image-get", "debian amd64 x..iso e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", 0 },
        { "vm-image-get", "debian amd64 /tmp/x.iso e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", 0 }, { "vm-image-get", "debian amd64 https://e.org/x.iso e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", 0 },
        { "vm-image-get", "debian amd64 x.iso e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855 extra", 0 }, { "vm-image-get", "debian amd64 -x.iso e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", 0 },
        { "vm-image-get", "debian amd64 x\tiso e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", 0 }, { "vm-image-cancel", " ", 0 }, { "vm-image-cancel", "all", 0 },
    };
    for (size_t i = 0; i < sizeof adm / sizeof adm[0]; i++)
        CHECK(hands_admin_allowed(adm[i].a, adm[i].arg, strlen(adm[i].arg)) == adm[i].ok, "admin %s \"%s\": %s", adm[i].a, adm[i].arg,
              adm[i].ok ? "allowed to an agent" : "refused to an agent");
    /* a NUL inside the argument, a NULL, a too-long one */
    CHECK(!hands_admin_allowed("wallpaper-get", "aurora 2160.hevc\0x", 18), "admin: a NUL inside the argument refused");
    CHECK(!hands_admin_allowed(NULL, "default", 7) && !hands_admin_allowed("wallpaper-login", NULL, 0), "admin: NULL refused");
    {
        char big[200];
        memset(big, 'a', sizeof big - 12);
        memcpy(big + sizeof big - 12, " 2160.hevc", 11);
        CHECK(!hands_admin_allowed("wallpaper-get", big, strlen(big)), "admin: an over-long argument refused");
    }
    CHECK(hands_admin_word("wallpaper-image") < 0 && hands_admin_word("wallpaper-login-image") < 0, "admin: a person's own picture isn't in the list");
    {
        char line[112];
        hands_admin_line(line, sizeof line, HANDS_K_CLAUDE, "wallpaper-get", 1, HANDS_ORIGIN_AGENT);
        CHECK(!strcmp(line, "hands: claude admin wallpaper-get ok"), "admin log line \"%s\"", line);
        /* (ws170 QA BUG-10b) a refused action is named, with where its run came from */
        hands_admin_line(line, sizeof line, HANDS_K_ALMA, "wallpaper-image", 0, HANDS_ORIGIN_AGENT);
        CHECK(!strcmp(line, "hands: alma admin wallpaper-image refused (agent)"), "admin log line \"%s\"", line);
        hands_admin_line(line, sizeof line, HANDS_K_CLAUDE, "battery-status", 0, HANDS_ORIGIN_OTHER);
        CHECK(!strcmp(line, "hands: claude admin battery-status refused (callback)"), "admin log line \"%s\": a callback's", line);
        hands_admin_line(line, sizeof line, HANDS_K_CLAUDE, "/home/alex/secret file", 0, HANDS_ORIGIN_OTHER);
        CHECK(!strcmp(line, "hands: claude admin other refused (callback)"), "admin log line \"%s\": what isn't an action's name is never logged", line);
        hands_admin_line(line, sizeof line, HANDS_K_CLAUDE, "an-action-name-much-longer-than-forty-bytes-x", 0, HANDS_ORIGIN_AGENT);
        CHECK(!strcmp(line, "hands: claude admin other refused (agent)"), "admin log line \"%s\": too long", line);
    }
    /* the broker: an isolated app's keyring, FIDO key and secret to the clipboard refuse on an agent's input, the
     * clipboard's secret while an agent is connected */
    CHECK(brokersrv_hands_refuses(BOP_KEYRING, 1, 1, 0) && brokersrv_hands_refuses(BOP_VAULT_FIDO, 1, 1, 0) &&
          brokersrv_hands_refuses(BOP_CLIP_SECRET, 1, 1, 0), "the broker refuses the keyring, the FIDO key and a secret on an agent's input");
    CHECK(!brokersrv_hands_refuses(BOP_KEYRING, 0, 1, 0), "the person's own keyring use goes, an agent connected or not");
    CHECK(brokersrv_hands_refuses(BOP_CLIP_GET, 0, 1, 1) && !brokersrv_hands_refuses(BOP_CLIP_GET, 0, 0, 1) && !brokersrv_hands_refuses(BOP_CLIP_GET, 1, 1, 0),
          "the clipboard's secret to an app: never while an agent is connected; its ordinary text: yes");
    /* the same boxes in an agent's screenshot (ws200 QA: Mail → Settings → Security, a handsDeny page, was readable in a
     * window screenshot): each box moved to where the window is drawn and cut to the part of it that shows; every window's
     * boxes in each window; too many for the caller's room: -1 (the whole window black) */
    {
        BrokerHandsWin wins[BH_WINS], w;
        float r[8][4];
        memset(wins, 0, sizeof wins);
        CHECK(brokerhands_rects(wins, BH_WINS, 100, 50, 100, 50, 900, 600, r, 8) == 0, "no boxes: nothing of the window is black");
        const char *page = "2 900 600 2 1 230 40 670 560 2 300 200 200 30";
        CHECK(!brokerhands_parse(page, strlen(page), &w) && !brokerhands_store(wins, BH_WINS, &w), "Settings' page and a protected field");
        int n = brokerhands_rects(wins, BH_WINS, 100, 50, 100, 50, 900, 600, r, 8);
        CHECK(n == 2 && r[0][0] == 330 && r[0][1] == 90 && r[0][2] == 670 && r[0][3] == 560, "the handsDeny page at the window's place on the desktop");
        CHECK(n == 2 && r[1][0] == 400 && r[1][1] == 250 && r[1][2] == 200 && r[1][3] == 30, "the protected field too (kind 2)");
        /* the window runs off the right edge of the screen: only 500 points of it show */
        n = brokerhands_rects(wins, BH_WINS, 100, 50, 100, 50, 500, 600, r, 8);
        CHECK(n == 2 && r[0][0] == 330 && r[0][2] == 270 && r[1][0] == 400 && r[1][2] == 200, "cut to what of the window shows");
        /* a part of the window with no box in it (a menu over the sidebar): nothing */
        CHECK(brokerhands_rects(wins, BH_WINS, 100, 50, 110, 60, 200, 30, r, 8) == 0, "a part outside every box: no black");
        /* a part that crosses a box's edge: only the overlap */
        n = brokerhands_rects(wins, BH_WINS, 100, 50, 300, 80, 100, 100, r, 8);
        CHECK(n == 1 && r[0][0] == 330 && r[0][1] == 90 && r[0][2] == 70 && r[0][3] == 90, "a part across the page's corner: the overlap");
        /* negative origin (the window dragged past the top left corner) */
        n = brokerhands_rects(wins, BH_WINS, -300, -100, 0, 0, 600, 500, r, 8);
        CHECK(n == 2 && r[0][0] == 0 && r[0][1] == 0 && r[0][2] == 600 && r[0][3] == 500 && r[1][0] == 0 && r[1][1] == 100 && r[1][2] == 200,
              "a window partly off the top left: the boxes cut at the desktop's edge");
        const char *other = "5 400 300 1 1 0 0 400 300";
        CHECK(!brokerhands_parse(other, strlen(other), &w) && !brokerhands_store(wins, BH_WINS, &w), "another window's sheet");
        CHECK(brokerhands_rects(wins, BH_WINS, 100, 50, 100, 50, 900, 600, r, 8) == 3, "every window's boxes count in each window");
        CHECK(brokerhands_rects(wins, BH_WINS, 100, 50, 100, 50, 900, 600, r, 2) == -1, "no room for all of them: -1, the caller paints the whole window");
        CHECK(brokerhands_rects(wins, BH_WINS, 100, 50, 100, 50, 0, 600, r, 8) == 0 && brokerhands_rects(NULL, BH_WINS, 0, 0, 0, 0, 10, 10, r, 8) == 0,
              "nothing to paint in: nothing");
        const char *gone = "2 900 600 0", *gone2 = "5 400 300 0";
        CHECK(!brokerhands_parse(gone, strlen(gone), &w) && !brokerhands_store(wins, BH_WINS, &w) && !brokerhands_parse(gone2, strlen(gone2), &w) &&
              !brokerhands_store(wins, BH_WINS, &w) && brokerhands_rects(wins, BH_WINS, 100, 50, 100, 50, 900, 600, r, 8) == 0,
              "the page left: the window shows whole again");
    }
    /* an isolated app's own handsDeny and protected boxes (BOP_HANDS_MARKS, ws187 QA: an agent typed into Mail's
     * account sheet, which lord-server couldn't see): a point in a handsDeny box refuses, a protected one too, keys refuse
     * while any box shows, every window's boxes count, a bad message is refused whole */
    {
        BrokerHandsWin wins[BH_WINS], w;
        memset(wins, 0, sizeof wins);
        CHECK(brokerhands_keys(wins, BH_WINS) == 0 && brokerhands_point(wins, BH_WINS, 10, 10) == 0, "no boxes: the app is the agent's");
        const char *sheet = "0 900 600 2 1 0 0 900 600 2 300 200 200 30";
        CHECK(!brokerhands_parse(sheet, strlen(sheet), &w) && w.n == 2 && w.k[0] == 1 && w.k[1] == 2 && w.b[1][2] == 200,
              "marks parse: Mail's sheet (its backdrop) and its password field");
        CHECK(!brokerhands_store(wins, BH_WINS, &w), "marks kept");
        CHECK(brokerhands_point(wins, BH_WINS, 450, 120) == 1, "a click on the sheet's email field: handsDeny");
        CHECK(brokerhands_point(wins, BH_WINS, 899, 599) == 1 && brokerhands_point(wins, BH_WINS, 900, 600) == 0,
              "the sheet's backdrop covers the window, and only it");
        CHECK(brokerhands_keys(wins, BH_WINS) == 1, "typing into the window with the sheet open: refused (handsDeny)");
        const char *compose = "3 700 500 1 2 10 10 100 20";
        CHECK(!brokerhands_parse(compose, strlen(compose), &w) && !brokerhands_store(wins, BH_WINS, &w), "a second window's marks");
        CHECK(brokerhands_point(wins, BH_WINS, 20, 15) == 1 && brokerhands_point(wins, BH_WINS, 950, 15) == 0,
              "security review 2: which window a box is in isn't known, so every window's boxes count (the sheet's too)");
        const char *closed = "0 900 600 0";
        CHECK(!brokerhands_parse(closed, strlen(closed), &w) && !brokerhands_store(wins, BH_WINS, &w) &&
              brokerhands_point(wins, BH_WINS, 450, 120) == 0 && brokerhands_point(wins, BH_WINS, 20, 15) == 2,
              "the sheet closed: only the other window's protected field is left");
        CHECK(brokerhands_keys(wins, BH_WINS) == 2, "security review 3: keys refused while a protected node shows (it may hold the keys)");
        const char *gone = "3 700 500 0";
        CHECK(!brokerhands_parse(gone, strlen(gone), &w) && !brokerhands_store(wins, BH_WINS, &w) && brokerhands_keys(wins, BH_WINS) == 0,
              "nothing left: keys go again");
        const char *bad[] = { "", "0 900 600", "0 900 600 1 4 0 0 10 10", "0 900 600 2 1 0 0 10 10", "0 900 600 1 1 0 0 0 10",
                              "-1 900 600 0", "0 900 600 1 1 0 0 10 10 junk", "0 900 600 33", "0 0 600 0", "0 900 600 1 1 -5 0 10 10",
                              "0 9999999 600 0", "0 900 600 1 1 0 0 10 10x" };
        int refused = 1;
        for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) refused &= brokerhands_parse(bad[i], strlen(bad[i]), &w) == -1;
        CHECK(refused, "malformed marks are refused");
        uint32_t seq = 0;
        CHECK(brokerhands_ack("ack 7", 5, &seq) == 1 && seq == 7, "security review 1: the app's ack of sync 7");
        CHECK(brokerhands_ack("0 900 600 0", 11, &seq) == 0, "boxes are not an ack");
        CHECK(brokerhands_ack("busy 8", 6, &seq) == 2 && seq == 8 && brokerhands_ack("busy x", 6, &seq) == -1, "security review: \"busy N\" (not idle) is its own answer");
        CHECK(brokerhands_ack("ack 0", 5, &seq) == -1 && brokerhands_ack("ack 7x", 6, &seq) == -1 && brokerhands_ack("ack 1234567", 11, &seq) == -1 &&
              brokerhands_ack("ack ", 4, &seq) == -1, "a malformed ack is refused");
        BrokerHandsWin full[BH_WINS];
        memset(full, 0, sizeof full);
        for (int i = 0; i < BH_WINS; i++) { BrokerHandsWin x = { .used = 1, .key = i + 1, .w = 10, .h = 10, .n = 1, .k = { 2 }, .b = { { 0, 0, 1, 1 } } }; brokerhands_store(full, BH_WINS, &x); }
        BrokerHandsWin x = { .used = 1, .key = 99, .w = 10, .h = 10, .n = 1, .k = { 1 }, .b = { { 0, 0, 1, 1 } } };
        CHECK(brokerhands_store(full, BH_WINS, &x) == -1, "no room for a 17th window: said (brokersrv closes the whole app to agents)");
        /* (brokersrv.c's mark: never, so level full doesn't open what couldn't be told) */
        BrokerHandsWin all = { .used = 1, .key = -1, .w = 1, .h = 1, .n = 1, .b = { { 0, 0, 32767, 32767 } }, .k = { 3 } };
        full[BH_WINS - 1] = all;
        CHECK(brokerhands_keys(full, BH_WINS) == 1 && brokerhands_point(full, BH_WINS, 5, 5) == 1, "a refused message's whole-app mark applies everywhere");
        brokerhands_open(1);
        CHECK(brokerhands_keys(full, BH_WINS) == 3 && brokerhands_point(full, BH_WINS, 5, 5) == 3, "and at level full too");
        brokerhands_open(0);
    }
    CHECK(handsbus_sandboxed(-1) && handsbus_sandboxed(0), "an unknown caller is taken as sandboxed");
    CHECK(!handsbus_sandboxed(getpid()), "this test is not sandboxed");
    CHECK(hands_paste_chord(&(HandsChord){ .mods = HANDS_M_CTRL | HANDS_M_SHIFT, .ch = "v" }) && !hands_paste_chord(&(HandsChord){ .mods = HANDS_M_CTRL, .ch = "c" }),
          "paste chords");
}

static void mcp(void) {
    CHECK(strstr(mcp_tools_json(), "\"read_window\"") && strstr(mcp_tools_json(), "\"computer\"") && !strstr(mcp_tools_json(), "javascript"),
          "the tools, and none that runs code");
    char b[256];
    CHECK(strstr(mcp_error_text(HANDS_ERR_ACTIVE, NULL, b, sizeof b), "user is active"), "user active");
    CHECK(strstr(mcp_error_text(HANDS_ERR_REFUSED, "password", b, sizeof b), "(password)"), "a refusal's word");
    {   /* (ws216 QA, bug B) not-editable has its own sentence: not the policy one ("never lets an agent reach") */
        char big[512];
        CHECK(strstr(mcp_error_text(HANDS_ERR_REFUSED, "not-editable", big, sizeof big), "(not-editable)") && strstr(big, "no value an agent can set") &&
              strstr(big, "Click it instead") && !strstr(big, "never lets an agent"), "not-editable: %s", big);
        CHECK(!strcmp(mcp_error_kind(HANDS_ERR_REFUSED, "not-editable"), "not-editable"), "not-editable: its kind");
        /* QA ws224, F1: "Denied" on a connection that had been let in is lord-server having forgotten it (Resume after a
         * Stop, an unlock, a restart): lordos-mcp says Hello again and calls once more, instead of telling the agent
         * "The person denied access to this computer" */
        CHECK(mcp_forgotten(HANDS_ERR_DENIED, "OpenApp", 1) == 1 && mcp_forgotten(HANDS_ERR_DENIED, "Read", 1) == 1, "let in, then Denied: forgotten, Hello again");
        CHECK(mcp_forgotten(HANDS_ERR_DENIED, "Hello", 1) == 0 && mcp_forgotten(HANDS_ERR_DENIED, "Hello2", 1) == 0, "Hello's own Denied is the person's answer");
        CHECK(mcp_forgotten(HANDS_ERR_DENIED, "OpenApp", 0) == 0, "not let in yet: Denied stands");
        CHECK(mcp_forgotten(HANDS_ERR_STOPPED, "OpenApp", 1) == 0 && mcp_forgotten(HANDS_ERR_REFUSED, "OpenApp", 1) == 0 && mcp_forgotten(NULL, "OpenApp", 1) == 0 &&
              mcp_forgotten(HANDS_ERR_DENIED, NULL, 1) == 0, "any other answer is what it says");
        /* Passwords and the other places no level opens: person-only, with no word of lending (grant) and never "denied" */
        {
            char pb[512];
            hands_error_text(HANDS_ERR_REFUSED, "person-only", pb, sizeof pb);
            CHECK(!strcmp(mcp_error_kind(HANDS_ERR_REFUSED, "person-only"), "person-only") && strstr(pb, "Refused (person-only)") && strstr(pb, "Passwords") && !strstr(pb, "grant") &&
                  !strstr(pb, "denied"), "person-only: %s", pb);
            /* ws239 e2e: the Store's Install, Update and Remove (Android apps too) are named, so the agent can tell the person
             * which step is theirs */
            CHECK(strstr(pb, "Store") && strstr(pb, "Android apps") && strstr(pb, "Install") && strstr(pb, "Remove") && strstr(pb, "Nothing was done"),
                  "person-only names the Store's install and remove as the person's: %s", pb);
        }
        CHECK(strstr(mcp_error_text(HANDS_ERR_REFUSED, "app-settling", big, sizeof big), "try again") && !strstr(big, "is gone"), "app-settling: wait and retry");
    }
    CHECK(!strstr(mcp_error_text(HANDS_ERR_REFUSED, "a b\x01", b, sizeof b), "\x01"), "a word that isn't one is not echoed");
    /* nothing back from lord-server: find says so instead of a bare "done" (QA ws168) */
    CHECK(!strcmp(mcp_empty_text("find", "Apply button", b, sizeof b), "No matches for \"Apply button\". Try other words, or read_window for the whole tree."), "find: no matches, %s", b);
    CHECK(!strstr(mcp_empty_text("find", "a\x01\x1b[2Jb\"c\xe2\x80\xae" "d", b, sizeof b), "\x01") && !strstr(b, "\x1b") && !strstr(b, "\xe2\x80\xae") && strstr(b, "\"a[2Jb'cd\""),
          "find: control, bidi and quote bytes are never echoed (%s)", b);
    char longq[300];
    memset(longq, 'x', sizeof longq - 1); longq[sizeof longq - 1] = 0;
    CHECK(strlen(mcp_empty_text("find", longq, b, sizeof b)) < 140, "find: a long query cut");
    /* (ws170 QA BUG-23) open_app with no app of that name: said so, not "the window or ref is gone" */
    CHECK(strstr(mcp_no_app_text("Toolkit \x1b[2JAudit", b, sizeof b), "No app named \"Toolkit [2JAudit\"") && !strstr(b, "\x1b") && !strstr(b, "ref is gone"), "no app named: %s", b);
    CHECK(strstr(mcp_empty_text("find", "\xc3\xa1\xc3\xa1\xc3", b, sizeof b), "\"\xc3\xa1\xc3\xa1\""), "find: a broken character dropped (%s)", b);
    CHECK(!strcmp(mcp_empty_text("read_app_log", "error", b, sizeof b), "No log lines match \"error\"."), "read_app_log with a pattern");
    CHECK(!strcmp(mcp_empty_text("read_app_log", NULL, b, sizeof b), "No log lines."), "read_app_log without one");
    CHECK(!strcmp(mcp_empty_text(NULL, NULL, b, sizeof b), "done") && !strcmp(mcp_empty_text("open_app", "x", b, sizeof b), "done"), "an action: done");
    McpShot s = { 0 };
    mcp_shot_from_json(&s, "{\"x\":100,\"y\":50,\"w\":1920,\"h\":1080,\"width\":1568,\"height\":882}");
    double x, y;
    mcp_map_point(&s, 784, 441, &x, &y);
    CHECK(s.valid && x > 1059 && x < 1061 && y > 589 && y < 591, "a screenshot's pixel back to the desktop: %.1f %.1f", x, y);
    char *e = mcp_base64((const uint8_t *)"hands", 5);
    CHECK(e && !strcmp(e, "aGFuZHM="), "base64 [%s]", e ? e : "");
    free(e);
    uint8_t rgb[16 * 8 * 3];
    for (int i = 0; i < (int)sizeof rgb; i++) rgb[i] = (uint8_t)(i * 7);
    McpFrame f[2] = { { rgb, 16, 8 }, { rgb, 16, 8 } };
    size_t n = 0;
    uint8_t *g = mcp_gif(f, 2, 50, &n);
    CHECK(g && n > 800 && !memcmp(g, "GIF89a", 6) && g[n - 1] == 0x3b, "a GIF of two frames");
    free(g);
    /* the export: a bare name in ~/Pictures/LordOS QA only, a new file, never through a link */
    CHECK(mcp_export_name_ok("qa run 1.gif") && !mcp_export_name_ok("../x.gif") && !mcp_export_name_ok("a/b.gif") &&
          !mcp_export_name_ok(".hidden.gif") && !mcp_export_name_ok("x.desktop") && !mcp_export_name_ok("/tmp/x.gif") &&
          !mcp_export_name_ok("a..gif"), "export names");
    /* computer screenshot/zoom's save: a bare name, ".png" added once, the same rules */
    char sv[128];
    CHECK(!mcp_shot_save_name("login screen", sv, sizeof sv) && !strcmp(sv, "login screen.png"), "save: .png added (%s)", sv);
    CHECK(!mcp_shot_save_name("qa-1.png", sv, sizeof sv) && !strcmp(sv, "qa-1.png"), "save: .png kept once (%s)", sv);
    CHECK(mcp_shot_save_name("../x", sv, sizeof sv) && mcp_shot_save_name("a/b", sv, sizeof sv) && mcp_shot_save_name(".x", sv, sizeof sv) &&
          mcp_shot_save_name("", sv, sizeof sv) && mcp_shot_save_name(NULL, sv, sizeof sv) && mcp_shot_save_name("x\n", sv, sizeof sv) &&
          mcp_shot_save_name("/tmp/x.png", sv, sizeof sv), "save: never a path or a hidden name");
    char home[] = "/tmp/hands-export-XXXXXX", path[PATH_MAX + 128], sneaky[PATH_MAX];
    if (mkdtemp(home)) {
        CHECK(!mcp_write_export(home, "shot.png", (const uint8_t *)"\x89PNG", 4, path, sizeof path) && strstr(path, "/Pictures/LordOS QA/shot.png"),
              "a saved screenshot in ~/Pictures/LordOS QA: %s", path);
        CHECK(mcp_write_export(home, "shot.png", (const uint8_t *)"x", 1, path, sizeof path) == -1, "a screenshot never over an existing file");
        CHECK(mcp_write_export(home, "shot.desktop", (const uint8_t *)"x", 1, path, sizeof path) == -1, "only .gif and .png");
        snprintf(sneaky, sizeof sneaky, "%s/Pictures/LordOS QA/shot.png", home);
        unlink(sneaky);
        CHECK(!mcp_write_export(home, "run.gif", (const uint8_t *)"GIF89a", 6, path, sizeof path) && strstr(path, "/Pictures/LordOS QA/run.gif"),
              "written in ~/Pictures/LordOS QA: %s", path);
        CHECK(mcp_write_export(home, "run.gif", (const uint8_t *)"x", 1, path, sizeof path) == -1, "never over an existing file");
        CHECK(mcp_write_export(home, "../../x.gif", (const uint8_t *)"x", 1, path, sizeof path) == -1, "never a path");
        snprintf(sneaky, sizeof sneaky, "%s/Pictures/LordOS QA/link.gif", home);
        CHECK(!symlink("/tmp/hands-export-target.gif", sneaky) && mcp_write_export(home, "link.gif", (const uint8_t *)"x", 1, path, sizeof path) == -1 &&
              access("/tmp/hands-export-target.gif", F_OK), "never through a link");
        unlink(sneaky);
        snprintf(sneaky, sizeof sneaky, "%s/Pictures/LordOS QA/run.gif", home);
        unlink(sneaky);
        snprintf(sneaky, sizeof sneaky, "%s/Pictures/LordOS QA", home);
        rmdir(sneaky);
        /* the folder itself a link (to ~/.config/autostart, say): refused */
        char target[PATH_MAX];
        snprintf(target, sizeof target, "%s/elsewhere", home);
        mkdir(target, 0700);
        CHECK(!symlink(target, sneaky) && mcp_write_export(home, "x.gif", (const uint8_t *)"x", 1, path, sizeof path) == -1, "never into a linked folder");
        unlink(sneaky);
        rmdir(target);
        snprintf(sneaky, sizeof sneaky, "%s/Pictures", home);
        rmdir(sneaky);
        rmdir(home);
    }
    char *q = mcp_quote("a\"b\n\x01");
    CHECK(q && !strcmp(q, "\"a\\\"b\\n\\u0001\""), "JSON quoting [%s]", q ? q : "");
    free(q);
}

/* human mode's motion: Fitts's law, the curve, the easing, typing's pace, a scroll's steps */
static void motion(void) {
    double near_big = hands_fitts_ms(60, 200, 0), far_small = hands_fitts_ms(1200, 12, 0);
    CHECK(near_big >= HANDS_GLIDE_MIN && far_small <= HANDS_GLIDE_MAX && far_small > near_big, "Fitts: far and small takes longer (%.0f > %.0f)", far_small, near_big);
    CHECK(hands_fitts_ms(5000, 1, 0) == HANDS_GLIDE_MAX && hands_fitts_ms(2, 400, 0) == HANDS_GLIDE_MIN && hands_fitts_ms(0.2, 10, 0) == 0, "clamped to 250–900 ms, 0 already there");
    CHECK(hands_fitts_ms(1200, 12, 1) <= HANDS_GLIDE_REDUCED, "reduce motion: a short glide");
    CHECK(hands_ease(0) == 0 && hands_ease(1) == 1 && hands_ease(0.5) > 0.49 && hands_ease(0.5) < 0.51 && hands_ease(0.1) < 0.1 && hands_ease(0.9) > 0.9, "ease in and out");
    uint32_t seed = 7;
    HandsGlide g;
    hands_glide_make(&g, 100, 100, 900, 100, 30, 0, &seed);
    double x, y, off = 0;
    CHECK(!hands_glide_at(&g, 0, &x, &y) && x == 100 && y == 100, "it starts where the cursor is");
    for (double t = 0; t < g.ms; t += 16) { hands_glide_at(&g, t, &x, &y); if (fabs(y - 100) > off) off = fabs(y - 100); }
    CHECK(off > 20 && off < 90, "a slightly curved path (%.1f points off the line)", off);
    CHECK(hands_glide_at(&g, g.ms, &x, &y) && x == 900 && y == 100, "and ends on the target");
    hands_glide_make(&g, 100, 100, 900, 100, 30, 1, &seed);
    hands_glide_at(&g, g.ms / 2, &x, &y);
    CHECK(y == 100 && g.ms <= HANDS_GLIDE_REDUCED, "reduce motion: straight and short");
    int ok = 1;
    for (int i = 0; i < 200; i++) { double ms = hands_type_ms('a', 10, &seed); ok &= ms >= HANDS_TYPE_MIN && ms <= HANDS_TYPE_MAX; }
    CHECK(ok, "25–60 ms a character");
    CHECK(hands_type_ms('a', 2000, &seed) * 2000 <= HANDS_TYPE_BUDGET + 1, "a long text within the budget");
    int st[HANDS_SCROLL_STEPS], n = hands_scroll_steps(10, st), sum = 0;
    for (int i = 0; i < n; i++) sum += st[i];
    CHECK(n == HANDS_SCROLL_STEPS && sum == 10, "a scroll of 10 in %d steps", n);
    CHECK(hands_scroll_steps(2, st) == 2 && st[0] == 1, "a short one in its notches");
    CHECK(hands_mode_of("human") == HANDS_MODE_HUMAN && hands_mode_of("machine") == HANDS_MODE_MACHINE && hands_mode_of("") == HANDS_MODE_DEFAULT &&
          hands_mode_of("fast") == -1, "the modes' words");
}

/* human mode against the fake host: the glide, the hover, the action when the cursor arrives, every gate again then,
 * the person's input stopping it at once */
static int done_n, done_rc, done_why, done_call;
static char done_out[512];
static void on_done(const char *bus, int call, int rc, int why, const char *out) {
    (void)bus;
    done_n++; done_rc = rc; done_why = why; done_call = call;
    snprintf(done_out, sizeof done_out, "%s", out ? out : "");
}
static int run_until_done(int max_ms) {
    for (int t = 0; t < max_ms && !done_n; t += 8) { clock_ms += 8; hands_tick(); }
    return done_n;
}
/* close_window waits for the window to go, open_app for its tree (FIX-2, FIX-3 of the 0.8.9.6.2 QA), bounded */
static void waits(void) {
    hands_init(&host);
    hands_on_done(on_done);
    hands_serve(1, NULL, 0);
    hands_hello(":3.1", "Claude Code", "");
    hands_answer(":3.1", 1);
    clock_ms += 10000;
    int why = 0;
    char *out = NULL;
    HandsReq c = { .call = HANDS_C_CLOSE };
    snprintf(c.window, sizeof c.window, "linux#7");
    /* a native window gone at once: answered at once */
    close_at_once = 1; done_n = 0;
    CHECK(hands_call(":3.1", &c, &out, NULL, NULL, &why) == HANDS_OK && out && strstr(out, "\"closed\":true") && !hands_acting(), "close: gone at once, answered at once");
    free(out); out = NULL;
    /* a Linux app's window, gone three looks later: closed true, not false */
    close_at_once = 0; gone_after = 3; gone_looks = 0; done_n = 0;
    CHECK(hands_call(":3.1", &c, &out, NULL, NULL, &why) == HANDS_E_PENDING && !out && hands_acting(), "close: a window still there waits");
    HandsReq k = { .call = HANDS_C_KEY, .text = "a", .text_len = 1 };
    CHECK(hands_call(":3.1", &k, &out, NULL, NULL, &why) == HANDS_E_BUSY, "close: no other input meanwhile");
    CHECK(run_until_done(3000) == 1 && done_rc == HANDS_OK && done_call == HANDS_C_CLOSE && !strcmp(done_out, "{\"closed\":true}"),
          "close: answered closed:true once it went (%s, %d looks)", done_out, gone_looks);
    /* QA ws219, H-1: Mail's compose window saves its draft before it goes (up to 6 s). The answer said closed:false at
     * 2.5 s for a window that then closed. It waits for the app's own close now: gone after 5 s is closed:true */
    gone_after = 5000 / 60; gone_looks = 0; done_n = 0;
    double t0 = clock_ms;
    CHECK(hands_call(":3.1", &c, &out, NULL, NULL, &why) == HANDS_E_PENDING, "close: a window that saves first");
    CHECK(run_until_done(10000) == 1 && !strcmp(done_out, "{\"closed\":true}") && clock_ms - t0 > 4500 && clock_ms - t0 < 6500,
          "close: a window that goes after 5 s is closed:true (%s, %.0f ms)", done_out, clock_ms - t0);
    /* one that never goes: never a bare false. At the limit it says the window was asked and had not gone yet */
    gone_after = 1000000; gone_looks = 0; done_n = 0;
    t0 = clock_ms;
    CHECK(hands_call(":3.1", &c, &out, NULL, NULL, &why) == HANDS_E_PENDING, "close: a window that stays");
    CHECK(run_until_done(20000) == 1 && !strcmp(done_out, "{\"closed\":false,\"closing\":true}") && clock_ms - t0 <= 8100 && clock_ms - t0 >= 7900,
          "close: at the limit, not closed and still closing (%s, %.0f ms)", done_out, clock_ms - t0);
    /* the app asks (a dialog or a sheet of that window, a dialog window of its own): said as soon as it is seen */
    gone_after = 1000000; gone_asking_after = 2; gone_looks = 0; done_n = 0;
    t0 = clock_ms;
    CHECK(hands_call(":3.1", &c, &out, NULL, NULL, &why) == HANDS_E_PENDING, "close: a window whose app asks");
    CHECK(run_until_done(20000) == 1 && !strcmp(done_out, "{\"closed\":false,\"dialog\":true}") && clock_ms - t0 < 400 && gone_looks == 3,
          "close: the app is asking: said at once (%s, %.0f ms, %d looks)", done_out, clock_ms - t0, gone_looks);
    /* asking, then the person answers and it goes before the next look: closed */
    gone_after = 1; gone_asking_after = 0; gone_looks = 0; done_n = 0;
    CHECK(hands_call(":3.1", &c, &out, NULL, NULL, &why) == HANDS_E_PENDING && run_until_done(3000) == 1 && !strcmp(done_out, "{\"closed\":true}"), "close: gone at the second look (%s)", done_out);
    gone_asking_after = 0;
    /* the person's input while it waits: answered with what is there, never "user active", and never a bare false */
    gone_after = 1000000; gone_looks = 0; done_n = 0;
    CHECK(hands_call(":3.1", &c, &out, NULL, NULL, &why) == HANDS_E_PENDING, "close: waiting again");
    hands_person_input();
    CHECK(done_n == 1 && done_rc == HANDS_OK && !strcmp(done_out, "{\"closed\":false,\"closing\":true}") && !hands_acting(), "close: the person's input answers at once (%s)", done_out);
    clock_ms += 4000;
    /* open_app: its tree grows, then holds: ready once the same count comes twice */
    HandsReq o = { .call = HANDS_C_OPENAPP };
    snprintf(o.app, sizeof o.app, "notes");
    int seq[8] = { 0, 0, 12, 40, 40, 40, 40, 40 };
    memcpy(ready_seq, seq, sizeof seq);
    ready_looks = 0; done_n = 0;
    CHECK(hands_call(":3.1", &o, &out, NULL, NULL, &why) == HANDS_E_PENDING && !out, "open: waits for the window's tree");
    CHECK(run_until_done(4000) == 1 && done_rc == HANDS_OK && done_call == HANDS_C_OPENAPP &&
          !strcmp(done_out, "{\"window\":\"notes\",\"app\":\"notes\",\"ready\":true}") && ready_looks == 5,
          "open: ready once its tree held (%s after %d looks)", done_out, ready_looks);
    /* a tree that never comes: ready false at the limit */
    int none[8] = { 0 };
    memcpy(ready_seq, none, sizeof none);
    ready_looks = 0; done_n = 0;
    t0 = clock_ms;
    CHECK(hands_call(":3.1", &o, &out, NULL, NULL, &why) == HANDS_E_PENDING, "open: a window that draws nothing");
    CHECK(run_until_done(10000) == 1 && strstr(done_out, "\"ready\":false") && clock_ms - t0 <= 3100, "open: ready:false at the limit (%.0f ms)", clock_ms - t0);
    /* (ws170 QA BUG-15) a Linux app: answered with the window it brought (linux#149), ready, not the launch's token */
    int lin[8] = { 1, 1, 1, 1, 1, 1, 1, 1 };
    memcpy(ready_seq, lin, sizeof lin);
    open_launches = 1; launch_after = 4; ready_looks = 0; done_n = 0;
    CHECK(hands_call(":3.1", &o, &out, NULL, NULL, &why) == HANDS_E_PENDING, "open: a Linux app launching");
    CHECK(run_until_done(12000) == 1 && done_rc == HANDS_OK &&
          !strcmp(done_out, "{\"window\":\"linux#149\",\"app\":\"desktop:lordos-toolkit-audit\",\"ready\":true}"),
          "open: the Linux app's own window, ready (%s)", done_out);
    /* its window never comes: window null, ready false, after the launch's longer limit */
    launch_after = 1000000; ready_looks = 0; done_n = 0;
    t0 = clock_ms;
    CHECK(hands_call(":3.1", &o, &out, NULL, NULL, &why) == HANDS_E_PENDING, "open: a launch whose window never comes");
    CHECK(run_until_done(20000) == 1 && !strcmp(done_out, "{\"window\":null,\"app\":\"desktop:lordos-toolkit-audit\",\"ready\":false}") &&
          clock_ms - t0 > 3100 && clock_ms - t0 <= 10100, "open: no window in time (%s, %.0f ms)", done_out, clock_ms - t0);
    open_launches = 0;
    /* (ws216 QA, bug M) an isolated app that is already running: the shell names its window, which is answered ready as
     * soon as it holds, never the launch's ten seconds and {"window":null} */
    int held[8] = { 1, 1, 1, 1, 1, 1, 1, 1 };
    memcpy(ready_seq, held, sizeof held);
    open_running = 1; ready_looks = 0; done_n = 0;
    snprintf(o.app, sizeof o.app, "mail");
    t0 = clock_ms;
    CHECK(hands_call(":3.1", &o, &out, NULL, NULL, &why) == HANDS_E_PENDING, "open: an isolated app already running");
    CHECK(run_until_done(12000) == 1 && done_rc == HANDS_OK && !strcmp(done_out, "{\"window\":\"linux#6\",\"app\":\"mail\",\"ready\":true}") &&
          clock_ms - t0 <= 3100, "open: its existing window, ready (%s, %.0f ms)", done_out, clock_ms - t0);
    open_running = 0;
    hands_gone(":3.1");
}

static void human_mode(void) {
    hands_init(&host);
    hands_on_done(on_done);
    hands_serve(1, NULL, 0);
    hands_hello(":2.1", "Claude Code", "");
    hands_answer(":2.1", 1);
    clock_ms += 10000;
    hands_motion(HANDS_MODE_HUMAN, 0);
    place_why = node_why = keys_why = focus_secure = 0;
    same = 1;
    int why = 0;
    char *out = NULL;
    /* a click: pending, nothing pressed until the cursor arrives */
    HandsReq p = { .call = HANDS_C_POINTER, .action = HANDS_P_LEFT, .x = 200, .y = 200 };
    buttons = 0; moves = 0; ncur = 0; done_n = 0;
    CHECK(hands_call(":2.1", &p, &out, NULL, NULL, &why) == HANDS_E_PENDING && buttons == 0 && hands_acting(), "human mode: the click waits for the glide");
    clock_ms += 100;
    hands_tick();
    CHECK(buttons == 0 && moves == 0 && ncur >= 2 && cur_events[0] == HANDS_CUR_MOVE && cur_lx != 200, "the glide moves only the cursor, injects nothing");
    CHECK(hands_timeout() >= 0 && hands_timeout() <= 16, "it wants the next frame");
    HandsReq q = { .call = HANDS_C_POINTER, .action = HANDS_P_LEFT, .x = 300, .y = 300 };
    hands_hello(":2.2", "Alma", "");
    hands_answer(":2.2", 1);
    char *o2 = NULL;
    CHECK(hands_call(":2.2", &q, &o2, NULL, NULL, &why) == HANDS_E_BUSY, "one action at a time: another client's waits");
    free(o2);
    CHECK(run_until_done(3000) == 1 && done_rc == HANDS_OK && done_call == HANDS_C_POINTER && buttons == 2, "it arrives, hovers and clicks (%d)", buttons);
    CHECK(moves >= 2 && cur_lx == 200 && cur_ly == 200 && cur_last == HANDS_CUR_CLICK, "a hover over the target, a ripple where it clicked");
    /* (nothing to animate: the loop sleeps until the banner folds, HANDS_IDLE_MS after the agent's last call) */
    CHECK(!hands_acting() && (hands_timeout() < 0 || hands_timeout() > 1000), "done (%.0f)", hands_timeout());
    /* the person's input stops a glide at once: nothing pressed */
    clock_ms += 10000;
    buttons = 0; done_n = 0;
    CHECK(hands_call(":2.1", &p, &out, NULL, NULL, &why) == HANDS_E_PENDING, "another click");
    clock_ms += 50;
    hands_tick();
    hands_person_input();
    CHECK(done_n == 1 && done_rc == HANDS_E_ACTIVE && buttons == 0 && !hands_acting(), "the person moved: stopped, user active, no click");
    /* the target becomes protected while the cursor glides: refused when it arrives */
    clock_ms += 10000;
    done_n = 0;
    CHECK(hands_call(":2.1", &p, &out, NULL, NULL, &why) == HANDS_E_PENDING, "a click");
    clock_ms += 50;
    hands_tick();
    place_why = HANDS_WHY_PROTECTED;
    CHECK(run_until_done(3000) && done_rc == HANDS_E_REFUSED && done_why == HANDS_WHY_PROTECTED && buttons == 0, "gated again on arrival: refused, nothing pressed");
    place_why = 0;
    /* a protected target is refused at once: no glide toward it */
    clock_ms += 10000;
    done_n = 0;
    HandsReq sy = { .call = HANDS_C_POINTER, .action = HANDS_P_LEFT, .x = 200, .y = 10 };
    CHECK(hands_call(":2.1", &sy, &out, NULL, NULL, &why) == HANDS_E_REFUSED && why == HANDS_WHY_SYSTEM && !hands_acting(), "the system layer: refused before any glide");
    /* a drag the person interrupts: its button let go */
    clock_ms += 10000;
    done_n = 0; buttons = 0;
    HandsReq dg = { .call = HANDS_C_POINTER, .action = HANDS_P_DRAG, .x = 200, .y = 200, .x2 = 700, .y2 = 400 };
    CHECK(hands_call(":2.1", &dg, &out, NULL, NULL, &why) == HANDS_E_PENDING, "a drag");
    for (int i = 0; i < 400 && buttons < 1; i++) { clock_ms += 8; hands_tick(); }
    CHECK(buttons == 1 && hands_acting(), "its button down, the cursor carrying it");
    hands_person_input();
    CHECK(done_n == 1 && done_rc == HANDS_E_ACTIVE && buttons == 2, "interrupted: the button released");
    /* (review) a drag the shell refuses on the way: the call says so and the button is let go where the drag began, not
     * over what was refused */
    clock_ms += 10000;
    done_n = 0; buttons = 0;
    CHECK(hands_call(":2.1", &dg, &out, NULL, NULL, &why) == HANDS_E_PENDING, "another drag");
    for (int i = 0; i < 400 && buttons < 1; i++) { clock_ms += 8; hands_tick(); }
    refuse_on_move = HANDS_WHY_NEVER;
    CHECK(run_until_done(3000) && done_rc == HANDS_E_REFUSED && done_why == HANDS_WHY_NEVER && buttons == 2, "a move the shell refused: refused, person-only, the button released (rc %d, why %d)", done_rc, done_why);
    refuse_on_move = 0;
    CHECK(last_mx == 200 && last_my == 200, "and let go where it began (%.0f, %.0f)", last_mx, last_my);
    /* typing at a person's pace, gated before each character */
    clock_ms += 10000;
    done_n = 0; typed = 0;
    HandsReq ty = { .call = HANDS_C_TYPE, .text = "hello world", .text_len = 11 };
    CHECK(hands_call(":2.1", &ty, &out, NULL, NULL, &why) == HANDS_E_PENDING && typed == 0, "typing waits");
    clock_ms += 8;
    hands_tick();
    clock_ms += 8;
    hands_tick();
    CHECK(typed >= 1 && typed <= 2, "a character at a time (%d)", typed);
    focus_secure = 1;
    CHECK(run_until_done(3000) && done_rc == HANDS_E_REFUSED && done_why == HANDS_WHY_PASSWORD && typed < 11, "the focus moved to a password field: stopped there (%d)", typed);
    focus_secure = 0;
    clock_ms += 10000;
    done_n = 0; typed = 0;
    CHECK(hands_call(":2.1", &ty, &out, NULL, NULL, &why) == HANDS_E_PENDING, "typing again");
    double t0 = clock_ms;
    CHECK(run_until_done(5000) && done_rc == HANDS_OK && typed == 11, "all of it (%d)", typed);
    CHECK(clock_ms - t0 >= 10 * HANDS_TYPE_MIN && clock_ms - t0 <= 11 * (HANDS_TYPE_MAX + 16) + 50, "at 25–60 ms a character (%.0f ms)", clock_ms - t0);
    /* a scroll in steps */
    clock_ms += 10000;
    done_n = 0;
    HandsReq sc = { .call = HANDS_C_SCROLL, .x = 400, .y = 400, .dir = HANDS_DIR_DOWN, .amount = 6 };
    CHECK(hands_call(":2.1", &sc, &out, NULL, NULL, &why) == HANDS_E_PENDING && run_until_done(4000) && done_rc == HANDS_OK, "a scroll in steps");
    /* SetMode: this connection in machine mode is instant again, its cursor only flashing */
    clock_ms += 10000;
    HandsReq md = { .call = HANDS_C_MODE, .mode = HANDS_MODE_MACHINE };
    CHECK(hands_call(":2.1", &md, &out, NULL, NULL, &why) == HANDS_OK && out && strstr(out, "\"effective\":\"machine\""), "SetMode machine: %s", out ? out : "");
    free(out);
    out = NULL;
    clock_ms += 10000;
    buttons = 0; ncur = 0;
    CHECK(hands_call(":2.1", &p, &out, NULL, NULL, &why) == HANDS_OK && buttons == 2 && ncur >= 1 && cur_last == HANDS_CUR_FLASH,
          "machine mode: at once, a flash where it landed");
    free(out);
    out = NULL;
    /* the banner's eye (0.8.9.6.3): the person hides the idle cursor; the agent's next action shows it again by itself */
    char *cs = hands_status_json();
    CHECK(cs && strstr(cs, "\"cursor\":\"shown\""), "eye: the cursor shown");
    free(cs);
    CHECK(hands_cursor_hide() == 0 && cur_last == HANDS_CUR_HIDE, "eye: the person's press hides it (fades out)");
    cs = hands_status_json();
    CHECK(cs && strstr(cs, "\"cursor\":\"hidden\""), "eye: status says hidden (%s)", cs ? cs : "");
    free(cs);
    CHECK(hands_cursor_hide() == -1, "eye: nothing to hide twice");
    clock_ms += 10000;
    move_hide = 1;
    CHECK(hands_call(":2.1", &p, &out, NULL, NULL, &why) == HANDS_OK && cur_last == HANDS_CUR_FLASH, "eye: the agent's next action shows it again");
    move_hide = 0;
    free(out);
    out = NULL;
    cs = hands_status_json();
    CHECK(cs && strstr(cs, "\"cursor\":\"shown\""), "eye: back to shown (%s)", cs ? cs : "");
    free(cs);
    CHECK(move_hide_rc == -1 && hands_native_guard("hands.hideCursor") == HANDS_G_REFUSE,
          "eye: never the agent's (refused inside its delivered input, and natively to its input: %d)", move_hide_rc);
    /* the QA desktop's default is machine */
    HandsReq dd = { .call = HANDS_C_MODE, .mode = HANDS_MODE_DEFAULT };
    clock_ms += 10000;
    hands_call(":2.1", &dd, &out, NULL, NULL, &why);
    free(out);
    out = NULL;
    hands_qa(1);
    CHECK(hands_motion_default() == HANDS_MODE_MACHINE, "QA: machine by default");
    hands_qa(0);
    CHECK(hands_motion_default() == HANDS_MODE_HUMAN, "the live desktop: human by default");
    /* Stop ends an action in progress and hides the cursor */
    clock_ms += 10000;
    done_n = 0; ncur = 0;
    CHECK(hands_call(":2.1", &p, &out, NULL, NULL, &why) == HANDS_E_PENDING, "a click");
    hands_stop("stop");
    CHECK(done_n == 1 && done_rc == HANDS_E_STOPPED && !hands_acting() && cur_last == HANDS_CUR_HIDE, "Stop: stopped, the cursor gone");
    hands_gone(":2.1");
    hands_gone(":2.2");
    hands_on_done(NULL);
}

/* a Handoff call through handsbus_parse: 0 parsed (r filled), -1 refused */
static int handoff_parse(const char *msg, const char *win, const char *hint, uint32_t secs, HandsReq *r) {
    DBuf body;
    dw_init(&body);
    dw_str(&body, msg);
    dw_str(&body, win);
    dw_str(&body, hint);
    dw_u32(&body, secs);
    DHdr h = { .type = DBUS_CALL, .path = HANDS_BUS_PATH, .iface = HANDS_BUS_IFACE, .member = "Handoff", .dest = HANDS_BUS_NAME,
               .sig = "sssu", .serial = 9 };
    DBuf raw;
    dw_init(&raw);
    int ok = -1;
    DMsg m;
    if (!dbus_build(&h, &body, &raw) && !dbus_msg_parse(raw.p, raw.n, &m)) {
        ok = handsbus_parse(&m, r);
        dbus_msg_free(&m);
    }
    dw_free(&raw);
    dw_free(&body);
    return ok;
}

static int turn_begin(const char *bus, const char *msg, const char *win, int hint, int secs) {
    HandsReq r = { .call = HANDS_C_HANDOFF, .hint = hint, .amount = secs, .text = (char *)msg, .text_len = strlen(msg) };
    snprintf(r.window, sizeof r.window, "%s", win);
    int why = 0;
    char *out = NULL;
    int rc = hands_call(bus, &r, &out, NULL, NULL, &why);
    if (rc == HANDS_OK) snprintf(done_out, sizeof done_out, "%s", out ? out : "");
    free(out);
    return rc;
}
static void run_ms(int ms) { for (int t = 0; t < ms; t += 50) { clock_ms += 50; hands_tick(); } }

/* Handoff (docs/HANDS.md "Passing the turn"): the agent hands the turn to the person and waits */
static void turns(void) {
    /* pure: the hint's words, the reasons, the message cleaned, what counts as the end */
    CHECK(hands_hint_of("") == HANDS_HINT_AUTO && hands_hint_of("auto") == HANDS_HINT_AUTO && hands_hint_of("closed") == HANDS_HINT_CLOSED &&
          hands_hint_of("title") == HANDS_HINT_TITLE && hands_hint_of("surface") == HANDS_HINT_SURFACE && hands_hint_of("none") == HANDS_HINT_NONE &&
          hands_hint_of("url") == -1 && hands_hint_of(NULL) == -1, "handoff: the hints' words");
    CHECK(!strcmp(hands_td_word(HANDS_TD_TITLE), "title-changed") && !strcmp(hands_td_word(HANDS_TD_CLOSED), "window-closed") &&
          !strcmp(hands_td_word(99), "none"), "handoff: the reasons' words");
    char m[HANDS_TURN_MSG_MAX + 1];
    CHECK(!hands_clean_message("  Sign in\xe2\x80\xae to  pCloud\x1b ", m, sizeof m) && !strcmp(m, "Sign in to pCloud"), "handoff: the message cleaned [%s]", m);
    CHECK(hands_clean_message("   ", m, sizeof m) == -1, "handoff: a message of spaces is none");
    char longm[600];
    for (int i = 0; i < 299; i++) { longm[2 * i] = (char)0xc3; longm[2 * i + 1] = (char)0xa1; }
    longm[598] = 0;
    CHECK(!hands_clean_message(longm, m, sizeof m) && strlen(m) <= HANDS_TURN_MSG_MAX && strlen(m) % 2 == 0, "handoff: a long message cut on a character (%zu)", strlen(m));
    HandsLook a = { .valid = 1 }, b2 = { .valid = 1 };
    snprintf(a.title, sizeof a.title, "Sign in");
    b2 = a;
    CHECK(hands_turn_change(HANDS_HINT_AUTO, &a, &b2) == HANDS_TD_NONE, "handoff: nothing changed, nothing ends");
    snprintf(b2.title, sizeof b2.title, "My files");
    CHECK(hands_turn_change(HANDS_HINT_AUTO, &a, &b2) == HANDS_TD_TITLE && hands_turn_change(HANDS_HINT_TITLE, &a, &b2) == HANDS_TD_TITLE &&
          hands_turn_change(HANDS_HINT_CLOSED, &a, &b2) == HANDS_TD_NONE && hands_turn_change(HANDS_HINT_SURFACE, &a, &b2) == HANDS_TD_NONE &&
          hands_turn_change(HANDS_HINT_NONE, &a, &b2) == HANDS_TD_NONE, "handoff: a title change per hint");
    b2 = a; b2.gone = 1;
    CHECK(hands_turn_change(HANDS_HINT_CLOSED, &a, &b2) == HANDS_TD_CLOSED && hands_turn_change(HANDS_HINT_SURFACE, &a, &b2) == HANDS_TD_CLOSED &&
          hands_turn_change(HANDS_HINT_NONE, &a, &b2) == HANDS_TD_NONE, "handoff: the window closing");
    a.person_only = 1; b2 = a; b2.person_only = 0;
    CHECK(hands_turn_change(HANDS_HINT_SURFACE, &a, &b2) == HANDS_TD_SURFACE && hands_turn_change(HANDS_HINT_AUTO, &a, &b2) == HANDS_TD_SURFACE &&
          hands_turn_change(HANDS_HINT_TITLE, &a, &b2) == HANDS_TD_NONE, "handoff: a person-only surface going away");
    a.person_only = 0; b2 = a; b2.person_only = 1;
    CHECK(hands_turn_change(HANDS_HINT_AUTO, &a, &b2) == HANDS_TD_NONE, "handoff: a person-only surface coming is not the end");
    a.dialog = 77; b2 = a; b2.dialog = 0;
    CHECK(hands_turn_change(HANDS_HINT_AUTO, &a, &b2) == HANDS_TD_DIALOG, "handoff: the dialog going away");
    a.dialog = 0; a.prompt = 1; b2 = a; b2.prompt = 0;
    CHECK(hands_turn_change(HANDS_HINT_SURFACE, &a, &b2) == HANDS_TD_PROMPT, "handoff: the prompt going away");
    b2.valid = 0;
    CHECK(hands_turn_change(HANDS_HINT_AUTO, &a, &b2) == HANDS_TD_NONE, "handoff: a failed look ends nothing");

    /* the bus's arguments */
    HandsReq r;
    CHECK(!handoff_parse("Sign in to pCloud, then press Done", "web-pcloud", "title", 300, &r) && r.call == HANDS_C_HANDOFF &&
          r.hint == HANDS_HINT_TITLE && r.amount == 300 && !strcmp(r.window, "web-pcloud"), "Handoff: parsed");
    CHECK(!handoff_parse("Go", "", "", 0, &r) && r.hint == HANDS_HINT_AUTO && !r.window[0] && !r.amount, "Handoff: the defaults");
    CHECK(handoff_parse("", "", "", 0, &r) && handoff_parse("   ", "", "", 0, &r), "Handoff: no message refused");
    CHECK(handoff_parse("line\nbreak", "", "", 0, &r) && handoff_parse("a\xe2\x80\xae" "b", "", "", 0, &r) && handoff_parse("\xff", "", "", 0, &r),
          "Handoff: a line break, a bidi control, bad UTF-8 refused");
    memset(longm, 'x', 241); longm[241] = 0;
    CHECK(handoff_parse(longm, "", "", 0, &r), "Handoff: a message over 240 bytes refused");
    longm[240] = 0;
    CHECK(!handoff_parse(longm, "", "", 0, &r), "Handoff: 240 bytes taken");
    CHECK(handoff_parse("Go", "a b", "", 0, &r) && handoff_parse("Go", "", "url", 0, &r) && handoff_parse("Go", "", "", 3601, &r),
          "Handoff: a bad window, hint or timeout refused");

    /* the policy, against the fake host */
    hands_init(&host);
    hands_on_done(on_done);
    hands_serve(1, NULL, 0);
    hands_hello(":4.1", "Claude Code", "/usr/bin/lordos-mcp");
    hands_answer(":4.1", 1);
    hands_hello(":4.2", "Alma", "");
    hands_answer(":4.2", 1);
    clock_ms += 10000;
    {   /* the agent's cursor on the screen first (a machine-mode hover: at once) */
        HandsReq md4 = { .call = HANDS_C_MODE, .mode = HANDS_MODE_MACHINE };
        HandsReq hv4 = { .call = HANDS_C_POINTER, .action = HANDS_P_HOVER, .x = 300, .y = 300 };
        int w4 = 0;
        CHECK(call(":4.1", &md4, &w4) == HANDS_OK && call(":4.1", &hv4, &w4) == HANDS_OK && cur_last == HANDS_CUR_FLASH && cur_lx == 300,
              "handoff: the agent's cursor on the screen before the turn");
        clock_ms += 10000;
    }
    snprintf(turn_title, sizeof turn_title, "pCloud - Sign in");
    turn_gone = turn_person_only = turn_dialog = turn_prompt = turn_err = 0;
    done_n = 0; ncur = 0;
    CHECK(turn_begin(":4.1", "Sign in to pCloud, then press Done", "web-pcloud", HANDS_HINT_TITLE, 0) == HANDS_E_PENDING && hands_turn_on(),
          "handoff: the turn is the person's, the call waits");
    {
        int hid = 0;
        for (int i = 0; i < ncur; i++) hid |= cur_events[i] == HANDS_CUR_HIDE;
        CHECK(cur_last == HANDS_CUR_REST && !hid, "handoff: the agent's cursor rests, dimmed at its spot, not hidden");
    }
    char *st = hands_status_json();
    CHECK(st && strstr(st, "\"turn\":{\"bus\":\":4.1\",\"name\":\"Claude Code\",\"message\":\"Sign in to pCloud, then press Done\",\"window\":\"web-pcloud\",\"lend\":false") && strstr(st, "\"mark\":null"),
          "handoff: the shell is told the turn, the message and whose (%s)", st ? st : "");
    free(st);
    /* while it is the person's turn, every agent only waits: no input, no read, no picture */
    int why = 0;
    HandsReq p = { .call = HANDS_C_POINTER, .action = HANDS_P_LEFT, .x = 400, .y = 400 };
    HandsReq rd = { .call = HANDS_C_READ };
    HandsReq sh = { .call = HANDS_C_SHOT, .shot = HANDS_SHOT_DISPLAY, .maxdim = 800 };
    HandsReq ty = { .call = HANDS_C_TYPE, .text = "hunter2", .text_len = 7 };
    HandsReq ws = { .call = HANDS_C_WINDOWS };
    HandsReq ss = { .call = HANDS_C_STATUS };
    int before = moves + buttons + typed;
    CHECK(call(":4.1", &p, &why) == HANDS_E_TURN && call(":4.1", &ty, &why) == HANDS_E_TURN && call(":4.1", &rd, &why) == HANDS_E_TURN &&
          call(":4.1", &sh, &why) == HANDS_E_TURN && call(":4.1", &ws, &why) == HANDS_E_TURN, "handoff: the agent can't click, type, read or see");
    CHECK(call(":4.2", &p, &why) == HANDS_E_TURN && call(":4.2", &sh, &why) == HANDS_E_TURN, "handoff: nor another agent");
    CHECK(moves + buttons + typed == before, "handoff: nothing injected");
    CHECK(call(":4.1", &ss, &why) == HANDS_E_TURN, "handoff: not even Status");
    CHECK(turn_begin(":4.2", "Me too", "", HANDS_HINT_AUTO, 0) == HANDS_E_BUSY, "handoff: one turn at a time");
    CHECK(turn_begin(":4.1", "Sign in to pCloud, then press Done", "web-pcloud", HANDS_HINT_TITLE, 0) == HANDS_E_BUSY, "handoff: one waiting call");
    CHECK(hands_native_guard("hands.resume") == HANDS_G_REFUSE, "handoff: lord.hands.resume refused to an agent's input");
    CHECK(hands_native_guard("flatpak.allowFolder") == HANDS_G_REFUSE && hands_native_guard("flatpak.revokeFolder") == HANDS_G_REFUSE &&
          hands_native_guard("flatpak.folderFileOnly") == HANDS_G_REFUSE && hands_native_guard("flatpak.folders") == HANDS_G_NONE &&
          hands_native_guard("flatpak.openFolder") == HANDS_G_NONE, "a Flatpak app's folders: changed only by the person's input");
    ncur = 0;
    CHECK(hands_resume() == 0 && done_n == 1 && !hands_turn_on(), "handoff: the person's Done");
    CHECK(ncur == 1 && cur_last == HANDS_CUR_MOVE && cur_lx == 300 && cur_ly == 300, "handoff: after Done the agent's cursor is back where it was");
    /* the agent's last action settling (a page loading) is not the end */
    clock_ms += 10000;
    done_n = 0;
    snprintf(turn_title, sizeof turn_title, "pCloud - Sign in");
    CHECK(turn_begin(":4.1", "Sign in to pCloud, then press Done", "web-pcloud", HANDS_HINT_TITLE, 0) == HANDS_E_PENDING, "handoff: a sign-in");
    run_ms(800);
    snprintf(turn_title, sizeof turn_title, "pCloud - Loading");
    run_ms(600);
    snprintf(turn_title, sizeof turn_title, "pCloud - Sign in again");
    run_ms(1000);
    CHECK(!done_n && hands_turn_on(), "handoff: changes while it settles move the baseline");
    /* a poll's limit: "waiting", then the call again */
    run_ms(HANDS_TURN_POLL_MS);
    CHECK(done_n == 1 && done_call == HANDS_C_HANDOFF && done_rc == HANDS_OK && !strcmp(done_out, "{\"result\":\"waiting\"}") && hands_turn_on(),
          "handoff: waiting after the poll's limit (%s)", done_out);
    done_n = 0;
    CHECK(turn_begin(":4.1", "Sign in to pCloud, then press Done", "web-pcloud", HANDS_HINT_TITLE, 0) == HANDS_E_PENDING, "handoff: waiting again");
    /* the sign-in done: the title changes and holds for two looks */
    snprintf(turn_title, sizeof turn_title, "pCloud - My files");
    run_ms(1200);
    CHECK(done_n == 1 && strstr(done_out, "\"result\":\"detected\"") && strstr(done_out, "\"reason\":\"title-changed\"") && !hands_turn_on(),
          "handoff: detected when the title changed (%s)", done_out);
    st = hands_status_json();
    CHECK(st && strstr(st, "\"turn\":null"), "handoff: the banner's turn gone");
    /* (ws185 QA) no window named: the one in front is often the agent's own terminal, whose title changes by itself (a
     * spinner): a title is never the sign then, whatever the hint */
    clock_ms += 10000;
    done_n = 0;
    snprintf(turn_title, sizeof turn_title, "\xe2\x97\x90 LordOS - claude");
    CHECK(turn_begin(":4.1", "Sign in, then press Done", "", HANDS_HINT_AUTO, 0) == HANDS_E_PENDING, "handoff: no window named");
    run_ms(2500);
    snprintf(turn_title, sizeof turn_title, "\xe2\x97\x91 LordOS - claude");
    run_ms(1500);
    snprintf(turn_title, sizeof turn_title, "Something else");
    run_ms(1500);
    CHECK(!done_n && hands_turn_on(), "handoff: no window named: its title changing never ends the turn");
    hands_resume();
    snprintf(turn_title, sizeof turn_title, "pCloud - Sign in");
    free(st);
    clock_ms += 10000;
    CHECK(call(":4.1", &rd, &why) == HANDS_OK, "handoff: the agent goes on");

    /* Done: the person's button; their own yield doesn't hold the agent back after it */
    done_n = 0;
    CHECK(turn_begin(":4.1", "Confirm on your phone", "", HANDS_HINT_NONE, 60) == HANDS_E_PENDING, "handoff: the window in front, only Done");
    CHECK(turn_front_seen > 0, "handoff: no window named: the one in front is looked up");
    snprintf(turn_title, sizeof turn_title, "Something else");
    run_ms(3000);
    CHECK(!done_n, "handoff: none: a change ends nothing");
    hands_person_input();
    CHECK(!done_n && hands_turn_on(), "handoff: the person's input doesn't end it");
    CHECK(hands_resume() == 0 && done_n == 1 && strstr(done_out, "\"result\":\"done\"") && !hands_turn_on(), "handoff: Done (%s)", done_out);
    CHECK(hands_resume() == -1, "handoff: Done again: no turn");
    CHECK(call(":4.1", &rd, &why) == HANDS_OK && call(":4.1", &p, &why) != HANDS_E_ACTIVE, "handoff: after Done the agent goes on at once");
    run_ms(3000);                                   /* its click, gliding in human mode, lands */
    CHECK(!hands_acting(), "handoff: the click done");

    /* the timeout */
    clock_ms += 10000;
    done_n = 0;
    CHECK(turn_begin(":4.1", "Approve it", "", HANDS_HINT_NONE, 30) == HANDS_E_PENDING, "handoff: a short timeout");
    run_ms(20100);
    CHECK(done_n == 1 && strstr(done_out, "waiting"), "handoff: waiting at the poll's limit");
    done_n = 0;
    CHECK(turn_begin(":4.1", "Approve it", "", HANDS_HINT_NONE, 30) == HANDS_E_PENDING, "handoff: waiting");
    run_ms(12000);
    CHECK(done_n == 1 && strstr(done_out, "\"result\":\"timeout\"") && !hands_turn_on(), "handoff: timeout (%s)", done_out);

    /* an end while no call waited: the next call with the same message gets it */
    clock_ms += 10000;
    done_n = 0;
    CHECK(turn_begin(":4.1", "Close it", "web-pcloud", HANDS_HINT_CLOSED, 0) == HANDS_E_PENDING, "handoff: closed only");
    run_ms(HANDS_TURN_POLL_MS + 100);
    CHECK(done_n == 1 && strstr(done_out, "waiting"), "handoff: waiting");
    hands_resume();
    CHECK(done_n == 1 && !hands_turn_on(), "handoff: ended between two calls");
    CHECK(turn_begin(":4.1", "Close it", "web-pcloud", HANDS_HINT_CLOSED, 0) == HANDS_OK && strstr(done_out, "\"result\":\"done\""),
          "handoff: the next call gets how it ended (%s)", done_out);

    /* closed: the window going (a person-only surface's window, a dialog's) */
    clock_ms += 10000;
    done_n = 0;
    snprintf(turn_title, sizeof turn_title, "Settings");
    turn_person_only = 1;
    CHECK(turn_begin(":4.1", "Add the web app, then close Settings", "web-pcloud", HANDS_HINT_CLOSED, 0) == HANDS_E_PENDING, "handoff: a person-only page");
    run_ms(2600);
    turn_person_only = 0;
    run_ms(1200);
    CHECK(!done_n, "handoff: closed: the page leaving isn't the window closing");
    turn_gone = 1;
    run_ms(1200);
    CHECK(done_n == 1 && strstr(done_out, "window-closed"), "handoff: the window closed (%s)", done_out);
    turn_gone = 0;
    /* surface: the person-only surface going away */
    clock_ms += 10000;
    done_n = 0;
    turn_person_only = 1;
    CHECK(turn_begin(":4.1", "Type the password", "web-pcloud", HANDS_HINT_SURFACE, 0) == HANDS_E_PENDING, "handoff: a password field");
    run_ms(2600);
    turn_person_only = 0;
    run_ms(1200);
    CHECK(done_n == 1 && strstr(done_out, "surface-closed"), "handoff: the person-only surface went away (%s)", done_out);
    /* a window that isn't there, the allowlist */
    clock_ms += 10000;
    turn_gone = 1;
    CHECK(turn_begin(":4.1", "Sign in", "web-gone", HANDS_HINT_AUTO, 0) == HANDS_E_NOTFOUND && !hands_turn_on(), "handoff: no such window");
    turn_gone = 0;
    turn_err = 1;
    clock_ms += 1000;
    CHECK(turn_begin(":4.1", "Sign in", "web-pcloud", HANDS_HINT_AUTO, 0) == HANDS_E_REFUSED && !hands_turn_on(), "handoff: a window outside the allowlist");
    turn_err = 0;

    /* Stop: the waiting call answered stopped, the agent stopped */
    clock_ms += 10000;
    done_n = 0;
    CHECK(turn_begin(":4.1", "Sign in", "web-pcloud", HANDS_HINT_AUTO, 0) == HANDS_E_PENDING, "handoff: again");
    hands_stop("stop");
    CHECK(done_n == 1 && strstr(done_out, "\"result\":\"stopped\"") && !hands_turn_on(), "handoff: Stop (%s)", done_out);
    CHECK(turn_begin(":4.1", "Sign in", "web-pcloud", HANDS_HINT_AUTO, 0) == HANDS_E_STOPPED, "handoff: a stopped agent can't begin one");
    hands_gone(":4.1");
    hands_gone(":4.2");
    /* the agent leaving: its turn ends unanswered */
    hands_hello(":4.3", "Claude Code", "");
    hands_answer(":4.3", 1);
    clock_ms += 10000;
    done_n = 0;
    CHECK(turn_begin(":4.3", "Sign in", "", HANDS_HINT_AUTO, 0) == HANDS_E_PENDING, "handoff: once more");
    hands_gone(":4.3");
    CHECK(!done_n && !hands_turn_on(), "handoff: its agent gone, the turn ends, nobody to answer");
    hands_on_done(NULL);
    /* lordos-mcp's sentences */
    char t[512];
    CHECK(strstr(mcp_handoff_text("{\"result\":\"done\",\"seconds\":42}", t, sizeof t), "done: the person pressed Done after 42 s"), "mcp: done (%s)", t);
    CHECK(strstr(mcp_handoff_text("{\"result\":\"detected\",\"reason\":\"title-changed\",\"seconds\":9}", t, sizeof t), "detected (title-changed)"), "mcp: detected");
    CHECK(strstr(mcp_handoff_text("{\"result\":\"detected\",\"reason\":\"a b\\u0001\"}", t, sizeof t), "detected (changed)"), "mcp: a reason that isn't a word not echoed");
    CHECK(strstr(mcp_handoff_text("{\"result\":\"stopped\"}", t, sizeof t), "Do not go on"), "mcp: stopped");
    CHECK(strstr(mcp_handoff_text("{\"result\":\"timeout\",\"seconds\":600}", t, sizeof t), "timeout"), "mcp: timeout");
    CHECK(strstr(mcp_handoff_text("nonsense", t, sizeof t), "unknown"), "mcp: nonsense");
    CHECK(strstr(mcp_error_text(HANDS_ERR_TURN, NULL, t, sizeof t), "person's turn"), "mcp: the person's turn");
    CHECK(strstr(mcp_tools_json(), "\"handoff\"") && strstr(mcp_tools_json(), "\"detect\""), "mcp: the handoff tool");
}

/* a Handoff2 call through handsbus_parse (app non-NULL: Handoff3 with it): 0 parsed (r filled), -1 refused */
static int handoff3_parse(const char *msg, const char *win, uint32_t flags, const char *ref, int32_t x, int32_t y, const char *app, HandsReq *r);
static int handoff2_parse(const char *msg, const char *win, uint32_t flags, const char *ref, int32_t x, int32_t y, HandsReq *r) {
    return handoff3_parse(msg, win, flags, ref, x, y, NULL, r);
}
static int handoff3_parse(const char *msg, const char *win, uint32_t flags, const char *ref, int32_t x, int32_t y, const char *app, HandsReq *r) {
    DBuf body;
    dw_init(&body);
    dw_str(&body, msg);
    dw_str(&body, win);
    dw_str(&body, "");
    dw_u32(&body, 0);
    dw_u32(&body, flags);
    dw_str(&body, ref);
    dw_i32(&body, x);
    dw_i32(&body, y);
    if (app) dw_str(&body, app);
    DHdr h = { .type = DBUS_CALL, .path = HANDS_BUS_PATH, .iface = HANDS_BUS_IFACE, .member = app ? "Handoff3" : "Handoff2", .dest = HANDS_BUS_NAME,
               .sig = app ? "sssuusiis" : "sssuusii", .serial = 9 };
    DBuf raw;
    dw_init(&raw);
    int ok = -1;
    DMsg m;
    if (!dbus_build(&h, &body, &raw) && !dbus_msg_parse(raw.p, raw.n, &m)) {
        ok = handsbus_parse(&m, r);
        dbus_msg_free(&m);
    }
    dw_free(&raw);
    dw_free(&body);
    return ok;
}

static int turn2(const char *bus, const char *msg, const char *win, unsigned flags, const char *ref, double x, double y) {
    HandsReq r = { .call = HANDS_C_HANDOFF2, .hint = HANDS_HINT_NONE, .text = (char *)msg, .text_len = strlen(msg), .flags = flags, .x = x, .y = y };
    snprintf(r.window, sizeof r.window, "%s", win);
    snprintf(r.ref, sizeof r.ref, "%s", ref);
    int why = 0;
    char *out = NULL;
    int rc = hands_call(bus, &r, &out, NULL, NULL, &why);
    free(out);
    return rc;
}

/* Handoff2 and a lent window (docs/HANDS.md "Preparing a window", approved by the maintainer on 2026-11-28) */
static void grants(void) {
    /* pure: steps, the lent window's keys, the picture's ring, the words */
    char m[HANDS_TURN_TEXT_MAX + 1];
    CHECK(!hands_clean_steps("Open Backups\n  Pick\xe2\x80\xae  yesterday \n\nPress the marked Restore", m, sizeof m) &&
          !strcmp(m, "Open Backups\nPick yesterday\nPress the marked Restore"), "steps: cleaned, empty lines dropped [%s]", m);
    CHECK(hands_clean_steps("1\n2\n3\n4\n5\n6\n7", m, sizeof m) == -1 && !hands_clean_steps("1\n2\n3\n4\n5\n6", m, sizeof m),
          "steps: at most 6 lines");
    char longl[400];
    memset(longl, 'a', 300); longl[300] = 0;
    CHECK(!hands_clean_steps(longl, m, sizeof m) && strlen(m) == HANDS_TURN_LINE_MAX, "steps: a long line cut (%zu)", strlen(m));
    CHECK(hands_clean_steps(" \n \t", m, sizeof m) == -1, "steps: only spaces is none");
    HandsChord c;
    hands_chord("Return", &c);
    CHECK(!hands_lent_chord_ok(&c, 0), "lent: Enter refused (a form's submit)");
    hands_chord("kp_enter", &c);
    CHECK(!hands_lent_chord_ok(&c, 0), "lent: keypad Enter refused");
    hands_chord("ctrl+s", &c);
    CHECK(!hands_lent_chord_ok(&c, 0), "lent: a shortcut refused");
    hands_chord("alt+F4", &c);
    CHECK(!hands_lent_chord_ok(&c, 0), "lent: Alt+F4 refused");
    hands_chord("ctrl+a", &c);
    int ok = hands_lent_chord_ok(&c, 0);
    hands_chord("ctrl+v", &c);
    ok = ok && hands_lent_chord_ok(&c, 0);
    hands_chord("ctrl+shift+z", &c);
    ok = ok && hands_lent_chord_ok(&c, 0);
    hands_chord("Tab", &c);
    ok = ok && hands_lent_chord_ok(&c, 0) && hands_lent_chord_ok(&c, 1);
    hands_chord("shift+Tab", &c);
    ok = ok && hands_lent_chord_ok(&c, 1);
    hands_chord("BackSpace", &c);
    CHECK(ok, "lent: select all, paste, redo, Tab allowed");
    hands_chord("space", &c);
    CHECK(hands_lent_chord_ok(&c, 0) && !hands_lent_chord_ok(&c, 1), "lent: Space in a field, never to a dialog of it");
    hands_chord("Escape", &c);
    CHECK(hands_lent_chord_ok(&c, 1), "lent: Escape closes a dialog of it");
    uint8_t rgb[40 * 40 * 3];
    memset(rgb, 0, sizeof rgb);
    hands_pic_ring(rgb, 40, 40, 20, 20, 10);
    CHECK(rgb[(20 * 40 + 30) * 3] == 0xff && rgb[(20 * 40 + 20) * 3] == 0 && rgb[(0 * 40 + 0) * 3] == 0, "picture: the ring drawn around the point only");
    hands_pic_ring(rgb, 40, 40, -500, 900, 10);
    hands_pic_ring(NULL, 40, 40, 5, 5, 10);
    CHECK(!strcmp(hands_why_word(HANDS_WHY_FINAL), "final-action") && !strcmp(hands_why_word(HANDS_WHY_GRANT_KEY), "grant-key") &&
          !strcmp(hands_why_word(HANDS_WHY_NOT_GRANTABLE), "not-grantable") && !strcmp(hands_why_word(HANDS_WHY_GRANT_ENDED), "grant-ended"),
          "the new refusals' words");
    CHECK(hands_native_guard("hands.grant") == HANDS_G_REFUSE && hands_native_guard("hands.renew") == HANDS_G_REFUSE &&
          hands_native_guard("hands.revoke") == HANDS_G_NONE, "lord.hands.grant and renew refused to an agent's input, revoke never");

    /* the bus */
    HandsReq r;
    CHECK(!handoff2_parse("Open Backups\nPress Restore", "backup", HANDS_TURN_F_LEND | HANDS_TURN_F_PICTURE, "ref_12", -1, -1, &r) &&
          r.call == HANDS_C_HANDOFF2 && r.flags == 3 && !strcmp(r.ref, "ref_12") && r.x == -1 && !strcmp(r.window, "backup"), "Handoff2: parsed");
    CHECK(!handoff2_parse("Press it", "", 0, "", 400, 300, &r) && r.x == 400 && r.y == 300, "Handoff2: a point");
    CHECK(handoff2_parse("Go", "", 4, "", -1, -1, &r) && handoff2_parse("Go", "", 0, "nope", -1, -1, &r) && handoff2_parse("Go", "", 0, "", 5, -1, &r) &&
          handoff2_parse("1\n2\n3\n4\n5\n6\n7", "", 0, "", -1, -1, &r) && handoff2_parse("a\xe2\x80\xae" "b", "", 0, "", -1, -1, &r) &&
          handoff2_parse("Go", "", 0, "", 70000, 5, &r), "Handoff2: bad flags, ref, half a point, 7 lines, a bidi control, a far point refused");
    CHECK(!handoff3_parse("Prepare it", "", HANDS_TURN_F_LEND, "", -1, -1, "Settings > Network", &r) && r.call == HANDS_C_HANDOFF2 &&
          !strcmp(r.app, "Settings > Network") && !handoff2_parse("Go", "", 0, "", -1, -1, &r) && !r.app[0], "Handoff3: the app parsed; Handoff2 has none");
    CHECK(handoff3_parse("Go", "", HANDS_TURN_F_LEND, "", -1, -1, "a\xe2\x80\xae" "b", &r) && handoff3_parse("Go", "", HANDS_TURN_F_LEND, "", -1, -1,
          "0123456789012345678901234567890123456789012345678901234567890123456789", &r), "Handoff3: a bidi control or a long app refused");
    {
        char tt[2600];
        CHECK(strstr(mcp_tools_json(), "\"app\":{") && strstr(mcp_error_text(HANDS_ERR_REFUSED, "hidden-from-agent", tt, sizeof tt), "app:"),
              "mcp: handoff's app, and the refusal says to use it");
    }

    /* the policy */
    hands_init(&host);
    hands_on_done(on_done);
    hands_serve(1, NULL, 0);
    hands_hello(":5.1", "Claude Code", "/usr/bin/lordos-mcp");
    hands_answer(":5.1", 1);
    hands_hello(":5.2", "Alma", "");
    hands_answer(":5.2", 1);
    HandsReq md = { .call = HANDS_C_MODE, .mode = HANDS_MODE_MACHINE };
    int why = 0;
    call(":5.1", &md, &why);
    call(":5.2", &md, &why);
    clock_ms += 10000;
    turn_gone = turn_err = 0;
    node_why = place_why = keys_why = 0;
    same = 1;
    done_n = 0;
    CHECK(hands_grant_accept() == -1, "grant: no turn, nothing to lend");
    CHECK(turn2(":5.1", "Settings is open on Network\nLet me prepare it", "settings", 0, "", -1, -1) == HANDS_E_PENDING, "grant: a turn without lend");
    CHECK(hands_grant_accept() == -1 && hands_turn_on(), "grant: a turn that didn't ask can't lend");
    hands_resume();
    clock_ms += 5000;
    done_n = 0;
    pics = 0;
    CHECK(turn2(":5.1", "Press Let Claude prepare this window", "settings", HANDS_TURN_F_LEND | HANDS_TURN_F_PICTURE, "ref_3", -1, -1) == HANDS_E_PENDING,
          "grant: a turn asking to lend, with a marker and a picture");
    char *st = hands_status_json();
    CHECK(st && strstr(st, "\"lend\":true") && strstr(st, "\"mark\":{\"x\":100,\"y\":100,\"w\":40,\"h\":20}") && strstr(st, "\"picture\":") &&
          !strstr(st, "\"picture\":0") && strstr(st, "\"grant\":null"), "grant: the card is told the lend, the marker, the picture (%s)", st ? st : "");
    free(st);
    int pw = 0, ph = 0;
    unsigned seq = 0;
    const uint8_t *pp = hands_turn_picture(&pw, &ph, &seq);
    /* the marker (100..140 × 100..120 on the desktop) on the window's picture (10,10 300×200 → 100×50): ring around (40, 17.5) */
    int ringed = 0;
    for (int y = 0; pp && y < ph; y++) for (int x = 0; x < pw; x++) if (pp[(y * pw + x) * 3] == 0xff) ringed++;
    CHECK(pics == 1 && pp && pw == 100 && ph == 50 && ringed > 20, "grant: lord-server's own picture of the window, the marker drawn on it (%d)", ringed);
    grant_lendable = 0;
    CHECK(hands_grant_accept() == -2 && hands_turn_on() && !hands_grant_on(), "grant: a window that can't be lent stays closed");
    grant_lendable = 1;
    CHECK(hands_grant_accept() == 0 && !hands_turn_on() && hands_grant_on() && done_n == 1 && strstr(done_out, "\"result\":\"granted\"") &&
          strstr(done_out, "\"window\":\"settings\"") && strstr(done_out, "\"minutes\":15"), "grant: the person's tap lends it (%s)", done_out);
    CHECK(!hands_turn_picture(NULL, NULL, NULL), "grant: the picture gone with the turn");
    st = hands_status_json();
    CHECK(st && strstr(st, "\"grant\":{\"id\":") && strstr(st, "\"window\":\"settings\"") && strstr(st, "\"key\":\"settings:network\""),
          "grant: the banner is told, with the surfaces lent (%s)", st ? st : "");
    free(st);
    /* its agent's calls: the lent window's roots marked, its id in the shell's arguments; another agent's: nothing */
    HandsReq rd = { .call = HANDS_C_READ };
    snprintf(rd.window, sizeof rd.window, "settings");
    grant_seen_arg = 0;
    grant_key_arg = 0;
    CHECK(call(":5.1", &rd, &why) == HANDS_OK && marks_n == 2 && marks_first == 9 && grant_seen_arg > 0 && grant_key_arg > 0,
          "grant: its agent reads the lent window (the shell told which surfaces were lent)");
    grant_seen_arg = 0;
    CHECK(call(":5.2", &rd, &why) == HANDS_OK && marks_n == 0 && grant_seen_arg == 0, "grant: another agent gets nothing of it");
    /* a final control: never clicked, never set, never under the keys; hovered and scrolled over, yes */
    flags_of[7] = HANDS_NF_FINAL | HANDS_NF_LENT;
    HandsReq cl = { .call = HANDS_C_POINTER, .action = HANDS_P_LEFT };
    snprintf(cl.ref, sizeof cl.ref, "ref_3");
    int b0 = buttons;
    CHECK(call(":5.1", &cl, &why) == HANDS_E_REFUSED && why == HANDS_WHY_FINAL && buttons == b0, "final: a click on Restore refused");
    cl.action = HANDS_P_DOUBLE;
    CHECK(call(":5.1", &cl, &why) == HANDS_E_REFUSED && why == HANDS_WHY_FINAL, "final: a double click too");
    cl.action = HANDS_P_RIGHT;
    CHECK(call(":5.1", &cl, &why) == HANDS_E_REFUSED && why == HANDS_WHY_FINAL, "final: a right click too");
    HandsReq bare = { .call = HANDS_C_POINTER, .action = HANDS_P_LEFT, .x = 120, .y = 110 };
    CHECK(call(":5.1", &bare, &why) == HANDS_E_REFUSED && why == HANDS_WHY_FINAL, "final: a bare point over it too");
    /* (QA round 8, A-3) a launcher's tile of an app only the person opens says the reason open_app gives */
    flags_of[7] = HANDS_NF_FINAL | HANDS_NF_WHY_HIDDEN;
    CHECK(call(":5.1", &bare, &why) == HANDS_E_REFUSED && why == HANDS_WHY_DENIED_NODE && buttons == b0, "final with its reason: hidden-from-agent (why %d)", why);
    flags_of[7] = HANDS_NF_FINAL | HANDS_NF_WHY_NEVER;
    CHECK(call(":5.1", &bare, &why) == HANDS_E_REFUSED && why == HANDS_WHY_NEVER && buttons == b0, "final with its reason: person-only (why %d)", why);
    flags_of[7] = HANDS_NF_FINAL | HANDS_NF_LENT;
    cl.action = HANDS_P_HOVER;
    CHECK(call(":5.1", &cl, &why) == HANDS_OK, "final: hovering it is fine (a menu item shown to the person)");
    HandsReq sv = { .call = HANDS_C_SETVALUE, .text = "x", .text_len = 1 };
    snprintf(sv.ref, sizeof sv.ref, "ref_3");
    int sv0 = setvalues;
    CHECK(call(":5.1", &sv, &why) == HANDS_E_REFUSED && why == HANDS_WHY_FINAL && setvalues == sv0, "final: set_value on it refused");
    HandsReq sc = { .call = HANDS_C_SCROLL, .dir = HANDS_DIR_DOWN, .amount = 2 };
    snprintf(sc.ref, sizeof sc.ref, "ref_3");
    CHECK(call(":5.1", &sc, &why) == HANDS_OK, "final: scrolling over it is fine");
    flags_of[55] = HANDS_NF_FINAL;
    HandsReq ky = { .call = HANDS_C_KEY, .text = "space", .text_len = 5 };
    int k0 = keys;
    CHECK(call(":5.1", &ky, &why) == HANDS_E_REFUSED && why == HANDS_WHY_FINAL && keys == k0, "final: a key while it has the focus refused");
    /* a field of the lent window: typing yes, Enter and shortcuts no */
    flags_of[7] = HANDS_NF_LENT;
    flags_of[55] = HANDS_NF_LENT;
    CHECK(call(":5.1", &cl, &why) == HANDS_OK, "lent: a field clicked");
    HandsReq tp = { .call = HANDS_C_TYPE, .text = "Home Wi-Fi", .text_len = 10 };
    int t0 = typed;
    CHECK(call(":5.1", &tp, &why) == HANDS_OK && typed > t0, "lent: typed into");
    HandsReq tn = { .call = HANDS_C_TYPE, .text = "x\ny", .text_len = 3 };
    CHECK(call(":5.1", &tn, &why) == HANDS_E_REFUSED && why == HANDS_WHY_GRANT_KEY, "lent: a line break (Enter) refused");
    HandsReq ke = { .call = HANDS_C_KEY, .text = "Return", .text_len = 6 };
    k0 = keys;
    CHECK(call(":5.1", &ke, &why) == HANDS_E_REFUSED && why == HANDS_WHY_GRANT_KEY && keys == k0, "lent: Enter refused");
    HandsReq ks = { .call = HANDS_C_KEY, .text = "ctrl+s", .text_len = 6 };
    CHECK(call(":5.1", &ks, &why) == HANDS_E_REFUSED && why == HANDS_WHY_GRANT_KEY, "lent: Ctrl+S refused");
    HandsReq kt = { .call = HANDS_C_KEY, .text = "Tab", .text_len = 3 };
    CHECK(call(":5.1", &kt, &why) == HANDS_OK, "lent: Tab fine");
    /* a lent window's own dialog with the keyboard: only Escape and Tab */
    dialog_open = 2;
    flags_of[77] = HANDS_NF_LENT;
    HandsReq ksp = { .call = HANDS_C_KEY, .text = "space", .text_len = 5 };
    CHECK(call(":5.1", &ksp, &why) == HANDS_E_REFUSED && why == HANDS_WHY_GRANT_KEY, "lent: Space to a dialog of it refused");
    HandsReq kes = { .call = HANDS_C_KEY, .text = "Escape", .text_len = 6 };
    CHECK(call(":5.1", &kes, &why) == HANDS_OK, "lent: Escape to a dialog of it fine");
    dialog_open = 0;
    flags_of[77] = 0;
    /* outside the lent window nothing changes: Enter in another app is fine */
    flags_of[7] = flags_of[55] = 0;
    CHECK(call(":5.1", &ke, &why) == HANDS_OK, "outside it: Enter as always");
    /* the person's +15 min, Take back */
    clock_ms += 600000.0;
    CHECK(hands_grant_renew() == 0, "grant: renewed");
    clock_ms += 600000.0;
    CHECK(call(":5.1", &rd, &why) == HANDS_OK && hands_grant_on(), "grant: renewed, still lent 20 min in");
    hands_grant_revoke();
    CHECK(!hands_grant_on() && call(":5.1", &rd, &why) == HANDS_OK && marks_n == 0 && hands_grant_renew() == -1, "grant: taken back, nothing marked");
    /* a new one, then the time runs out */
    clock_ms += 2000;
    done_n = 0;
    CHECK(turn2(":5.1", "Lend me Settings", "settings", HANDS_TURN_F_LEND, "", -1, -1) == HANDS_E_PENDING && hands_grant_accept() == 0, "grant: again");
    run_ms(HANDS_GRANT_S * 1000 + 600);
    CHECK(!hands_grant_on(), "grant: ends at its time");
    /* the window showing another person-only page */
    clock_ms += 2000;
    CHECK(turn2(":5.1", "Lend me Settings", "settings", HANDS_TURN_F_LEND, "", -1, -1) == HANDS_E_PENDING && hands_grant_accept() == 0, "grant: once more");
    snprintf(grant_key, sizeof grant_key, "settings:users");
    run_ms(1200);
    CHECK(!hands_grant_on(), "grant: another page: ended");
    snprintf(grant_key, sizeof grant_key, "settings:network");
    /* the window closing */
    clock_ms += 2000;
    CHECK(turn2(":5.1", "Lend me Settings", "settings", HANDS_TURN_F_LEND, "", -1, -1) == HANDS_E_PENDING && hands_grant_accept() == 0, "grant: and again");
    grant_gone = 1;
    CHECK(call(":5.1", &rd, &why) == HANDS_OK && !hands_grant_on() && marks_n == 0, "grant: the window closed: ended");
    grant_gone = 0;
    /* (security scan 0.8.9.6.3, F4) the agent's own keys switch the lent page (Settings > Network's search: "users"): the
     * grant is looked at again before every chord and every character, and the action stops at the switch */
    clock_ms += 2000;
    CHECK(turn2(":5.1", "Lend me Settings", "settings", HANDS_TURN_F_LEND, "", -1, -1) == HANDS_E_PENDING && hands_grant_accept() == 0, "F4: lent");
    HandsReq kabc = { .call = HANDS_C_KEY, .text = "a b c", .text_len = 5 };
    k0 = keys;
    page_switch_keys = keys + 1;
    CHECK(call(":5.1", &kabc, &why) == HANDS_E_REFUSED && why == HANDS_WHY_GRANT_ENDED && keys == k0 + 1 && !hands_grant_on(),
          "F4: key: the first chord switched the page, the next one refused, the grant ended (%d keys)", keys - k0);
    page_switch_keys = 0;
    snprintf(grant_key, sizeof grant_key, "settings:network");
    clock_ms += 2000;
    CHECK(turn2(":5.1", "Lend me Settings", "settings", HANDS_TURN_F_LEND, "", -1, -1) == HANDS_E_PENDING && hands_grant_accept() == 0, "F4: lent again");
    HandsReq ttab = { .call = HANDS_C_TYPE, .text = "users\tAlex", .text_len = 10 };
    t0 = typed;
    page_switch_typed = typed + 5;
    CHECK(call(":5.1", &ttab, &why) == HANDS_E_REFUSED && why == HANDS_WHY_GRANT_ENDED && typed == t0 + 5 && !hands_grant_on(),
          "F4: type: \"users\" switched the page, the Tab and the rest refused (%d typed)", typed - t0);
    page_switch_typed = 0;
    snprintf(grant_key, sizeof grant_key, "settings:network");
    /* the same in human mode: a plan that types for seconds, looked at before every character (and grant_tick runs
     * while it does) */
    HandsReq mh = { .call = HANDS_C_MODE, .mode = HANDS_MODE_HUMAN };
    call(":5.1", &mh, &why);
    clock_ms += 2000;
    CHECK(turn2(":5.1", "Lend me Settings", "settings", HANDS_TURN_F_LEND, "", -1, -1) == HANDS_E_PENDING && hands_grant_accept() == 0, "F4: lent, human mode");
    HandsReq thu = { .call = HANDS_C_TYPE, .text = "users new", .text_len = 9 };
    t0 = typed;
    done_n = 0;
    page_switch_typed = typed + 5;
    char *hout = NULL;
    CHECK(hands_call(":5.1", &thu, &hout, NULL, NULL, &why) == HANDS_E_PENDING, "F4: a human-mode typing plan");
    free(hout);
    CHECK(run_until_done(5000) && done_rc == HANDS_E_REFUSED && done_why == HANDS_WHY_GRANT_ENDED && typed == t0 + 5 && !hands_grant_on(),
          "F4: the plan stopped at the page switch, nothing typed into the new page (%d typed, rc %d why %d)", typed - t0, done_rc, done_why);
    page_switch_typed = 0;
    snprintf(grant_key, sizeof grant_key, "settings:network");
    /* a page change grant_tick sees during a plan's glide (the person's own click on the sidebar): the click never lands */
    clock_ms += 2000;
    CHECK(turn2(":5.1", "Lend me Settings", "settings", HANDS_TURN_F_LEND, "", -1, -1) == HANDS_E_PENDING && hands_grant_accept() == 0, "F4: lent for a click");
    flags_of[7] = HANDS_NF_LENT;
    HandsReq hc = { .call = HANDS_C_POINTER, .action = HANDS_P_LEFT, .x = 200, .y = 200 };
    b0 = buttons;
    done_n = 0;
    hout = NULL;
    CHECK(hands_call(":5.1", &hc, &hout, NULL, NULL, &why) == HANDS_E_PENDING, "F4: a human-mode click in the lent window");
    free(hout);
    snprintf(grant_key, sizeof grant_key, "settings:users");
    CHECK(run_until_done(5000) && done_rc == HANDS_E_REFUSED && done_why == HANDS_WHY_GRANT_ENDED && buttons == b0 && !hands_grant_on(),
          "F4: the page changed while the cursor glided: stopped, nothing pressed (rc %d why %d)", done_rc, done_why);
    flags_of[7] = 0;
    snprintf(grant_key, sizeof grant_key, "settings:network");
    HandsReq mm = { .call = HANDS_C_MODE, .mode = HANDS_MODE_MACHINE };
    call(":5.1", &mm, &why);
    /* Stop, and the agent leaving */
    clock_ms += 2000;
    CHECK(turn2(":5.1", "Lend me Settings", "settings", HANDS_TURN_F_LEND, "", -1, -1) == HANDS_E_PENDING && hands_grant_accept() == 0, "grant: before Stop");
    hands_stop("stop");
    CHECK(!hands_grant_on(), "grant: Stop ends it");
    hands_gone(":5.1");
    hands_gone(":5.2");
    hands_hello(":5.3", "Claude Code", "");
    hands_answer(":5.3", 1);
    clock_ms += 10000;
    CHECK(turn2(":5.3", "Lend me Settings", "settings", HANDS_TURN_F_LEND, "", -1, -1) == HANDS_E_PENDING && hands_grant_accept() == 0, "grant: a new agent");
    hands_gone(":5.3");
    CHECK(!hands_grant_on(), "grant: its agent gone, ended");
    /* the marker (security review of handoff v2): only where the agent could click, only on the turn's own window */
    hands_hello(":5.4", "Claude Code", "");
    hands_answer(":5.4", 1);
    clock_ms += 10000;
    same = 1;
    node_why = place_why = 0;
    int pending = 0;
    #define MARK_TRY(ref, x, y) (turn2(":5.4", "Press the marked button", "settings", 0, ref, x, y))
    #define MARK_END() do { if (hands_turn_on()) { hands_resume(); pending++; } clock_ms += 2000; } while (0)
    CHECK(MARK_TRY("", 200, 10) == HANDS_E_REFUSED && !hands_turn_on(), "marker: a point on the system band (a prompt, the banner) refused");
    MARK_END();
    place_why = HANDS_WHY_PROMPT;
    CHECK(MARK_TRY("", 400, 400) == HANDS_E_REFUSED && !hands_turn_on(), "marker: a point on an authentication prompt refused");
    MARK_END();
    place_why = HANDS_WHY_PROTECTED;
    CHECK(MARK_TRY("", 400, 400) == HANDS_E_REFUSED && !hands_turn_on(), "marker: a point on a protected place (the lock, a password) refused");
    MARK_END();
    place_why = HANDS_WHY_DENIED_NODE;
    CHECK(MARK_TRY("", 400, 400) == HANDS_E_REFUSED && !hands_turn_on(), "marker: a point on a handsDeny place refused");
    MARK_END();
    place_why = 0;
    node_why = HANDS_WHY_DENIED_NODE;
    CHECK(MARK_TRY("ref_3", -1, -1) == HANDS_E_REFUSED && !hands_turn_on(), "marker: a ref in a hard-denied (or unlent person-only) place refused");
    MARK_END();
    node_why = HANDS_WHY_PROTECTED;
    CHECK(MARK_TRY("ref_3", -1, -1) == HANDS_E_REFUSED && !hands_turn_on(), "marker: a protected ref refused");
    MARK_END();
    node_why = 0;
    ref_secure = 1;
    CHECK(MARK_TRY("ref_3", -1, -1) == HANDS_E_REFUSED && !hands_turn_on(), "marker: a password field refused");
    MARK_END();
    ref_secure = 0;
    same = 0;
    CHECK(MARK_TRY("ref_3", -1, -1) == HANDS_E_REFUSED && !hands_turn_on(), "marker: a ref covered by something else refused");
    MARK_END();
    same = 1;
    CHECK(MARK_TRY("", 70000 - 1, 400) == HANDS_E_REFUSED && !hands_turn_on(), "marker: a point off the desktop refused");
    MARK_END();
    snprintf(owner_win, sizeof owner_win, "files");
    int why2 = 0;
    HandsReq mr = { .call = HANDS_C_HANDOFF2, .hint = HANDS_HINT_NONE, .text = "Press it", .text_len = 8, .x = -1, .y = -1 };
    snprintf(mr.window, sizeof mr.window, "settings");
    snprintf(mr.ref, sizeof mr.ref, "ref_3");
    char *mo = NULL;
    CHECK(hands_call(":5.4", &mr, &mo, NULL, NULL, &why2) == HANDS_E_REFUSED && why2 == HANDS_WHY_MARK_WINDOW && !hands_turn_on(),
          "marker: a ref in another window than the turn's refused (outside-window)");
    free(mo);
    MARK_END();
    CHECK(MARK_TRY("", 400, 400) == HANDS_E_REFUSED && !hands_turn_on(), "marker: a point on another window refused");
    MARK_END();
    snprintf(owner_win, sizeof owner_win, "settings");
    flags_of[7] = HANDS_NF_FINAL;
    CHECK(MARK_TRY("ref_3", -1, -1) == HANDS_E_PENDING && hands_turn_on(), "marker: a final control in the turn's window may be marked");
    st = hands_status_json();
    CHECK(st && strstr(st, "\"mark\":{\"x\":100,\"y\":100,\"w\":40,\"h\":20}") && strstr(st, "\"pressed\":false"), "marker: its box (%s)", st ? st : "");
    free(st);
    /* the person's own press on the marker (hands_person_click, 0.8.9.6.3): outside its box nothing, inside it the turn is
     * "pressed" (the card moves the ring to Done) and goes on; only their Done ends it, its answer saying pressed */
    hands_person_click(99, 110);
    hands_person_click(140, 110);
    hands_person_click(120, 120);
    st = hands_status_json();
    CHECK(st && strstr(st, "\"pressed\":false") && hands_turn_on(), "marker: a press beside its box changes nothing");
    free(st);
    hands_person_click(120, 110);
    st = hands_status_json();
    CHECK(st && strstr(st, "\"pressed\":true") && hands_turn_on(), "marker: the person's press on it: pressed, the turn goes on (%s)", st ? st : "");
    free(st);
    for (int i = 0; i < 20; i++) { clock_ms += 100; hands_tick(); }
    CHECK(hands_turn_on(), "marker: pressed never ends the turn by itself");
    done_n = 0;
    hands_resume();
    CHECK(done_n == 1 && strstr(done_out, "\"result\":\"done\"") && strstr(done_out, "\"pressed\":true") && !hands_turn_on(),
          "marker: the person's Done after it says pressed (%s)", done_out);
    char pt[700];
    CHECK(strstr(mcp_handoff_text(done_out, pt, sizeof pt), "done: the person pressed Done") && strstr(pt, "pressed the marked control first"),
          "mcp: done, the marked control pressed first (%s)", pt);
    pending++;
    clock_ms += 2000;
    /* a press while something is delivered for the agent (here: inside the shell's look made for the turn) never counts */
    HandsReq lr = { .call = HANDS_C_HANDOFF2, .hint = HANDS_HINT_AUTO, .text = "Press it", .text_len = 8, .x = -1, .y = -1 };
    snprintf(lr.window, sizeof lr.window, "settings");
    snprintf(lr.ref, sizeof lr.ref, "ref_3");
    char *lo = NULL;
    int lwhy = 0;
    CHECK(hands_call(":5.4", &lr, &lo, NULL, NULL, &lwhy) == HANDS_E_PENDING && hands_turn_on(), "marker: a turn that looks at its window");
    free(lo);
    int looks0 = turn_looks;
    shell_click = 1;
    for (int i = 0; i < 15; i++) { clock_ms += 100; hands_tick(); }
    shell_click = 0;
    st = hands_status_json();
    CHECK(turn_looks > looks0 && st && strstr(st, "\"pressed\":false"), "marker: a press inside a call made for the agent is not the person's (%d looks)",
          turn_looks - looks0);
    free(st);
    done_n = 0;
    hands_resume();
    CHECK(done_n == 1 && !strstr(done_out, "pressed"), "marker: Done without a press says nothing of it (%s)", done_out);
    pending++;
    clock_ms += 2000;
    CHECK(strstr(mcp_handoff_text("{\"result\":\"stopped\",\"seconds\":3,\"pressed\":true}", pt, sizeof pt), "stopped:") &&
          !strstr(pt, "marked control"), "mcp: stopped says nothing of a press");
    CHECK(MARK_TRY("", 400, 400) == HANDS_E_PENDING && hands_turn_on(), "marker: a point on the turn's window");
    MARK_END();
    flags_of[7] = 0;
    #undef MARK_TRY
    #undef MARK_END
    CHECK(pending == 3, "marker: only the three allowed began a turn (%d)", pending);
    /* (0.8.9.6.3) handoff's app: LordOS opens a person-only app or page at the person's press and lends that window */
    HandsReq ar = { .call = HANDS_C_HANDOFF2, .hint = HANDS_HINT_NONE, .text = "Prepare the backup", .text_len = 18, .x = -1, .y = -1 };
    snprintf(ar.app, sizeof ar.app, "Settings > Network");
    char *ao = NULL;
    int awhy = 0;
    CHECK(hands_call(":5.4", &ar, &ao, NULL, NULL, &awhy) == HANDS_E_ARGS && !hands_turn_on(), "app: only with grant");
    ar.flags = HANDS_TURN_F_LEND;
    snprintf(ar.ref, sizeof ar.ref, "ref_3");
    CHECK(hands_call(":5.4", &ar, &ao, NULL, NULL, &awhy) == HANDS_E_ARGS && !hands_turn_on(), "app: never with a marker (its window isn't open)");
    ar.ref[0] = 0;
    snprintf(ar.window, sizeof ar.window, "settings");
    CHECK(hands_call(":5.4", &ar, &ao, NULL, NULL, &awhy) == HANDS_E_ARGS && !hands_turn_on(), "app: never with a window named");
    ar.window[0] = 0;
    snprintf(ar.app, sizeof ar.app, "Passwords");
    CHECK(hands_call(":5.4", &ar, &ao, NULL, NULL, &awhy) == HANDS_E_NOTFOUND && !hands_turn_on(), "app: one that is never lent: not found");
    snprintf(ar.app, sizeof ar.app, "Settings > Network");
    clock_ms += 2000;
    CHECK(hands_call(":5.4", &ar, &ao, NULL, NULL, &awhy) == HANDS_E_PENDING && hands_turn_on(), "app: a lendable Settings page, by its name");
    st = hands_status_json();
    CHECK(st && strstr(st, "\"app\":\"settings:network\"") && strstr(st, "\"lendFront\":false"), "app: the card is told which (%s)", st ? st : "");
    free(st);
    CHECK(hands_grant_accept() == -1 && hands_turn_on(), "app: the window in front is never lent for it");
    snprintf(grant_key, sizeof grant_key, "settings:cloud");
    CHECK(hands_grant_accept_window("settings") == -2 && hands_turn_on(), "app: a window showing another page is not lent");
    snprintf(grant_key, sizeof grant_key, "settings:network");
    CHECK(hands_grant_accept_window("files") == -2 && hands_turn_on(), "app: another window is not lent");
    CHECK(hands_grant_accept_window("bad id!") == -1 && hands_turn_on(), "app: a bad id refused");
    done_n = 0;
    CHECK(hands_grant_accept_window("settings") == 0 && !hands_turn_on() && hands_grant_on() && done_n == 1 && strstr(done_out, "\"result\":\"granted\""),
          "app: the window opened for it at the person's press: lent (%s)", done_out);
    hands_grant_revoke();
    pending++;
    clock_ms += 2000;
    CHECK(hands_grant_accept_window("settings") == -1, "grant by window: no turn asking for an app");
    free(ao);
    CHECK(hands_native_guard("fs.emptyTrash") == HANDS_G_REFUSE && hands_native_guard("fs.removeFromTrash") == HANDS_G_REFUSE &&
          hands_native_guard("fs.emptyTrashAsync") == HANDS_G_REFUSE && hands_native_guard("fs.removeFromTrashAsync") == HANDS_G_REFUSE &&
          hands_native_guard("clean.emptyTrash") == HANDS_G_REFUSE, "the Trash emptied or deleted from for good: refused to an agent's input");
    CHECK(!strcmp(hands_why_word(HANDS_WHY_MARK_WINDOW), "outside-window"), "outside-window's word");
    hands_gone(":5.4");
    hands_on_done(NULL);
    memset(flags_of, 0, sizeof flags_of);
    same = 0;
    /* lordos-mcp's words */
    char t[700];
    CHECK(strstr(mcp_handoff_text("{\"result\":\"granted\",\"grant\":4,\"minutes\":15,\"window\":\"settings\"}", t, sizeof t), "granted: the person lent you window settings (grant 4)"),
          "mcp: granted (%s)", t);
    CHECK(strstr(mcp_error_text(HANDS_ERR_REFUSED, "final-action", t, sizeof t), "point_ref"), "mcp: final-action says what to do");
    CHECK(strstr(mcp_error_text(HANDS_ERR_REFUSED, "grant-key", t, sizeof t), "Enter"), "mcp: grant-key");
    CHECK(strstr(mcp_error_text(HANDS_ERR_REFUSED, "grant-ended", t, sizeof t), "handoff"), "mcp: grant-ended");
    CHECK(strstr(mcp_tools_json(), "\"point_ref\"") && strstr(mcp_tools_json(), "\"grant\"") && strstr(mcp_tools_json(), "\"picture\"") &&
          strstr(mcp_tools_json(), "Never ask the person"), "mcp: handoff's new arguments, and never a password");
}

/* ---- risk and levels (step 2 of the Hands plan) ---- */
static Node *mark_nodes;
static Node *mark_get(int id) { return id >= 1 && id <= 6 ? &mark_nodes[id - 1] : NULL; }
static long long fake_time = 1796000000;
static long long fake_clock(void) { return fake_time++; }
static long file_size(const char *p) { struct stat st; return stat(p, &st) ? -1 : (long)st.st_size; }
/* a connection whose name gives its kind: since step 3 only one that presented the grant's token (the levels below are
 * per kind) */
static int hello_kind(const char *bus, const char *name, const char *exe) {
    hands_unhold();                             /* a Stop of the tests before holds the token (hands_hold) */
    return hands_hello_token(bus, name, exe, 1, hands_kind_of(name), "", NULL);  /* the kind as handsbus.c would have verified it */
}

static void levels(void) {
    /* the risk table: every call classified, in one place */
    CHECK(!hands_risk_selfcheck(), "every call has a word and a risk");
    int ok = 1;
    for (int c = 0; c < HANDS_C_COUNT; c++) {
        int r = hands_call_risk(c);
        ok &= (r == HANDS_R_READ || r == HANDS_R_WRITE) && strcmp(hands_call_word(c), "call");
    }
    CHECK(ok && hands_call_risk(HANDS_C_COUNT) == HANDS_R_NONE && hands_call_risk(-1) == HANDS_R_NONE, "each call's own risk is read or write; none for what isn't a call");
    static const int reads[] = { HANDS_C_STATUS, HANDS_C_WINDOWS, HANDS_C_READ, HANDS_C_FIND, HANDS_C_SHOT, HANDS_C_APPLOG, HANDS_C_EVENTS };
    static const int writes[] = { HANDS_C_POINTER, HANDS_C_SCROLL, HANDS_C_KEY, HANDS_C_TYPE, HANDS_C_SETVALUE, HANDS_C_OPENAPP, HANDS_C_OPENPATH, HANDS_C_CLOSE, HANDS_C_MODE, HANDS_C_HANDOFF, HANDS_C_HANDOFF2 };
    ok = 1;
    for (size_t i = 0; i < sizeof reads / sizeof reads[0]; i++) ok &= hands_call_risk(reads[i]) == HANDS_R_READ;
    for (size_t i = 0; i < sizeof writes / sizeof writes[0]; i++) ok &= hands_call_risk(writes[i]) == HANDS_R_WRITE;
    CHECK(ok, "the reads read, the inputs write");
    CHECK(hands_risk_of(HANDS_C_KEY, HANDS_TR_TERMINAL) == HANDS_R_DANGER && hands_risk_of(HANDS_C_POINTER, HANDS_TR_FINAL) == HANDS_R_DANGER &&
          hands_risk_of(HANDS_C_SETVALUE, HANDS_TR_PERSON) == HANDS_R_DANGER && hands_risk_of(HANDS_C_POINTER, 0) == HANDS_R_WRITE &&
          hands_risk_of(HANDS_C_READ, HANDS_TR_TERMINAL) == HANDS_R_READ && hands_risk_of(99, HANDS_TR_FINAL) == HANDS_R_NONE,
          "an input's risk is the higher of its own and its target's; a read of a terminal is a read");
    /* level × risk */
    static const int want[5][4] = {
        { 2, 2, 2, 2 },                                 /* no level: nothing */
        { 2, HANDS_D_ALLOW, HANDS_D_POLICY, HANDS_D_POLICY },   /* readonly */
        { 2, HANDS_D_ALLOW, HANDS_D_ALLOW, HANDS_D_POLICY },    /* safe */
        { 2, HANDS_D_ALLOW, HANDS_D_ALLOW, HANDS_D_ASK },       /* approve */
        { 2, HANDS_D_ALLOW, HANDS_D_ALLOW, HANDS_D_ALLOW },     /* full */
    };
    ok = 1;
    for (int l = 0; l <= HANDS_L_FULL; l++) for (int r = 0; r <= HANDS_R_DANGER; r++) ok &= hands_level_decide(l, r) == want[l][r];
    CHECK(ok && hands_level_decide(9, HANDS_R_READ) == HANDS_D_POLICY && hands_level_decide(HANDS_L_FULL, 9) == HANDS_D_POLICY, "the level × risk matrix; an unknown level or risk is refused");
    /* lower only */
    CHECK(hands_level_effective(HANDS_L_APPROVE, HANDS_L_FULL) == HANDS_L_APPROVE && hands_level_effective(HANDS_L_APPROVE, HANDS_L_READONLY) == HANDS_L_READONLY &&
          hands_level_effective(HANDS_L_FULL, 0) == HANDS_L_FULL && hands_level_effective(HANDS_L_SAFE, 77) == HANDS_L_SAFE &&
          hands_level_effective(0, HANDS_L_FULL) == HANDS_L_READONLY && hands_level_effective(9, 0) == HANDS_L_READONLY,
          "a connection may ask for less, never more; an unknown ceiling is the least");
    CHECK(hands_level_of("full") == HANDS_L_FULL && hands_level_of("readonly") == HANDS_L_READONLY && !hands_level_of("root") && !hands_level_of(NULL) &&
          !strcmp(hands_level_word(HANDS_L_APPROVE), "approve") && !strcmp(hands_risk_word(HANDS_R_DANGER), "danger"), "the levels' and risks' words");
    /* refusal kinds */
    CHECK(!strcmp(hands_refusal_kind(HANDS_E_REFUSED, HANDS_WHY_POLICY), "policy") && !strcmp(hands_refusal_kind(HANDS_E_REFUSED, HANDS_WHY_APPROVAL), "approval") &&
          !strcmp(hands_refusal_kind(HANDS_E_REFUSED, HANDS_WHY_NEVER), "person-only") && !strcmp(hands_refusal_kind(HANDS_E_REFUSED, HANDS_WHY_PASSWORD), "person-only") &&
          !strcmp(hands_refusal_kind(HANDS_E_REFUSED, HANDS_WHY_FINAL), "person-only") && !strcmp(hands_refusal_kind(HANDS_E_REFUSED, HANDS_WHY_SYSTEM), "person-only") &&
          !strcmp(hands_refusal_kind(HANDS_E_REFUSED, HANDS_WHY_OBSCURED), "obscured") && !strcmp(hands_refusal_kind(HANDS_E_REFUSED, HANDS_WHY_STALE), "stale-ref") &&
          !strcmp(hands_refusal_kind(HANDS_E_REFUSED, HANDS_WHY_SETTLING), "app-settling") && !strcmp(hands_refusal_kind(HANDS_E_ACTIVE, 0), "user-active") &&
          !strcmp(hands_refusal_kind(HANDS_E_RATE, 0), "rate-limited") && !strcmp(hands_refusal_kind(HANDS_OK, 0), ""), "every refusal has a kind");
    ok = 1;
    for (int w = 1; w < HANDS_WHY_COUNT; w++) ok &= hands_why_of(hands_why_word(w)) == w && hands_refusal_kind(HANDS_E_REFUSED, w)[0];
    CHECK(ok && !hands_why_of("nonsense"), "each refusal word goes back to itself and has a kind");

    /* a fresh session; Claude's ceiling is the default (approve) */
    hands_init(&host);
    hands_motion(HANDS_MODE_MACHINE, 0);
    hands_on_done(on_done);
    hands_serve(0, NULL, 0);
    hands_serve(1, NULL, 0);
    hands_levels(0, 0, 0);
    place_why = node_why = keys_why = focus_secure = dialog_open = 0;
    same = 1;
    memset(flags_of, 0, sizeof flags_of);
    clock_ms += 10000;
    int why = 0;
    HandsReq rd = { .call = HANDS_C_READ };
    HandsReq cl = { .call = HANDS_C_POINTER, .action = HANDS_P_LEFT, .x = 200, .y = 200 };
    HandsReq ky = { .call = HANDS_C_KEY, .text = "Return", .text_len = 6 };
    HandsReq ty = { .call = HANDS_C_TYPE, .text = "rm -rf s3cret-text", .text_len = 18 };
    CHECK(hands_set_level(":7.1", HANDS_L_READONLY, NULL) == HANDS_E_ARGS, "SetLevel before Hello: nothing");
    hello_kind(":7.1", "Claude Code", "/usr/bin/lordos-mcp");
    char *lj = NULL;
    CHECK(hands_set_level(":7.1", HANDS_L_FULL, &lj) == HANDS_OK && lj && strstr(lj, "\"level\":\"approve\"") && strstr(lj, "\"ceiling\":\"approve\""),
          "asking for full under an approve ceiling: approve (%s)", lj ? lj : "");
    free(lj);
    {
        char *st = hands_status_json();
        CHECK(st && strstr(st, "\"level\":\"approve\"") && strstr(st, "\"levels\":{\"other\":\"approve\",\"claude\":\"approve\",\"alma\":\"approve\"}") && strstr(st, "\"approve\":null"),
              "the prompt's status says the level the connection will have: %s", st ? st : "");
        free(st);
    }
    hands_answer(":7.1", 1);
    /* approve, as today: a final control and a person-only place are the person's; a plain click goes */
    int b0 = buttons;
    CHECK(call(":7.1", &cl, &why) == HANDS_OK && buttons == b0 + 2, "approve: a plain click goes");
    flags_of[7] = HANDS_NF_FINAL;
    CHECK(call(":7.1", &cl, &why) == HANDS_E_REFUSED && why == HANDS_WHY_FINAL, "approve: a final control stays the person's (as before levels)");
    flags_of[7] = 0;
    place_why = HANDS_WHY_DENIED_NODE;
    CHECK(call(":7.1", &cl, &why) == HANDS_E_REFUSED && why == HANDS_WHY_DENIED_NODE && !open_seen, "approve: a person-only surface stays closed, and the host is never told it is open");
    place_why = 0;
    /* approve + danger (keys into a terminal): the person is asked; no answer is a no */
    focus_terminal = 1;
    int k0 = keys, dn = done_n;
    char *o = NULL;
    CHECK(hands_call(":7.1", &ky, &o, NULL, NULL, &why) == HANDS_E_PENDING && keys == k0, "approve: a key into a terminal waits for the person, nothing delivered");
    free(o);
    {
        char *st = hands_status_json();
        CHECK(st && strstr(st, "\"approve\":{\"id\":") && strstr(st, "\"terminal\":true") && strstr(st, "\"call\":\"key\"") && strstr(st, "\"text\":\"Return\""),
              "the approval in the status, in lord-server's own words: %s", st ? st : "");
        free(st);
    }
    CHECK(call(":7.1", &cl, &why) == HANDS_E_BUSY && call(":7.1", &rd, &why) == HANDS_OK, "while it waits: no other action, reads go on");
    CHECK(hands_approve_answer(999999, 1) == -1 && keys == k0, "an answer to another approval: nothing");
    int late_id = 0;
    { char *st = hands_status_json(); const char *q = st ? strstr(st, "\"approve\":{\"id\":") : NULL; if (q) late_id = atoi(q + 16); free(st); }
    /* (QA ws226, F13) shortly before the card's time it still waits: a client that waits MCP_CALL_MS is still there */
    int d1 = done_n;
    clock_ms += HANDS_APPROVE_MS - 4000;            /* (the two calls above took 2 s of the test's clock) */
    hands_tick();
    CHECK(done_n == d1 && late_id > 0, "two seconds before its time the card still waits (%d, %d, id %d)", done_n, d1, late_id);
    CHECK(MCP_CALL_MS >= HANDS_APPROVE_MS + 10000, "lordos-mcp waits for a call's answer longer than the card waits for the person (%d ms, %d ms)", MCP_CALL_MS, HANDS_APPROVE_MS);
    clock_ms += 2010;
    hands_tick();
    dn = d1;
    CHECK(done_n == dn + 1 && done_rc == HANDS_E_REFUSED && done_why == HANDS_WHY_APPROVAL && keys == k0, "nobody answered: refused (approval), nothing delivered");
    CHECK(strstr(audit_last, "claude approve key danger app=terminal terminal") && strstr(audit_last, "refused approval approval"), "its log line: [%s]", audit_last);
    /* (QA ws226, F13) an unanswered card is not a Stop: it is taken down, a late press on it runs nothing, the agent
     * is still let in and Hands is not held */
    {
        char *st = hands_status_json();
        CHECK(st && !strstr(st, "\"approve\":{\"id\":"), "the card is off the status when its time is up: %s", st ? st : "");
        free(st);
        int d0 = done_n;
        CHECK(hands_approve_answer(late_id, 1) == -1, "a late Allow on the card that timed out is not taken");
        clock_ms += 500;
        hands_tick();
        CHECK(keys == k0 && done_n == d0, "and nothing runs after the agent was told no");
        clock_ms += 5000;
        CHECK(call(":7.1", &rd, &why) == HANDS_OK, "the connection is still let in after the timeout: a read goes on (not stopped, not forgotten)");
        char e[HANDS_ERROR_TEXT_MAX];
        CHECK(strstr(hands_error_text(HANDS_ERR_REFUSED, "approval", e, sizeof e), "didn't answer in time") && !strstr(e, "No LordOS session"), "what the agent is told: the person did not answer (%s)", e);
        CHECK(strstr(mcp_noanswer_text(1, e, sizeof e), "did not answer this call in time") && !strstr(e, "No LordOS session"), "a call lordos-mcp gave up waiting for is never \"no session\" (%s)", e);
        CHECK(strstr(mcp_noanswer_text(0, e, sizeof e), "No LordOS session"), "nobody on the bus still is");
    }
    /* (QA ws226, F14) every sentence a refusal can tell the agent is whole: it fits lordos-mcp's buffer (two were cut at
     * 256 bytes, mid-sentence) and ends with a full stop */
    {
        static const char *const ERRS[] = { HANDS_ERR_OFF, HANDS_ERR_ASKING, HANDS_ERR_DENIED, HANDS_ERR_STOPPED, HANDS_ERR_ACTIVE, HANDS_ERR_RATE, HANDS_ERR_NOTFOUND,
            HANDS_ERR_FAILED, HANDS_ERR_BUSY, HANDS_ERR_TURN, HANDS_ERR_ACCESS, HANDS_ERR_ARGS, "org.freedesktop.DBus.Error.ServiceUnknown", "org.freedesktop.DBus.Error.NoReply", "" };
        char big[4096], e[HANDS_ERROR_TEXT_MAX];
        size_t longest = 0;
        int whole = 1, over256 = 0;
        const char *bad = "";
        for (size_t i = 0; i < sizeof ERRS / sizeof ERRS[0] + HANDS_WHY_COUNT + 2; i++) {
            const char *err = i < sizeof ERRS / sizeof ERRS[0] ? ERRS[i] : HANDS_ERR_REFUSED;
            size_t wi = i - sizeof ERRS / sizeof ERRS[0];
            const char *word = i < sizeof ERRS / sizeof ERRS[0] ? NULL : wi < HANDS_WHY_COUNT ? hands_why_word((int)wi) : wi == HANDS_WHY_COUNT ? "a-word-lord-server-never-says" : NULL;
            if (i >= sizeof ERRS / sizeof ERRS[0] + HANDS_WHY_COUNT + 2) break;
            hands_error_text(err, word, big, sizeof big);
            mcp_error_text(err, word, e, sizeof e);
            size_t l = strlen(big);
            if (l > longest) longest = l;
            if (l > 255) over256++;
            if (!l || big[l - 1] != '.' || strcmp(big, e)) { whole = 0; bad = word ? word : err; }
        }
        for (int t = 0; t < 2; t++) {
            mcp_noanswer_text(t, big, sizeof big);
            mcp_noanswer_text(t, e, sizeof e);
            size_t l = strlen(big);
            if (l > longest) longest = l;
            if (!l || big[l - 1] != '.' || strcmp(big, e)) { whole = 0; bad = "no answer"; }
        }
        CHECK(whole, "every refusal's sentence reaches the agent whole, ending in a full stop (cut or unfinished: %s)", bad);
        CHECK(longest + 64 < HANDS_ERROR_TEXT_MAX, "the longest (%zu bytes) fits lordos-mcp's buffer with room (%d)", longest, HANDS_ERROR_TEXT_MAX);
        CHECK(over256 >= 2, "and some are longer than the 256 bytes they were cut at (%d)", over256);
    }
    /* a no */
    clock_ms += 5000;
    o = NULL;
    CHECK(hands_call(":7.1", &ty, &o, NULL, NULL, &why) == HANDS_E_PENDING, "approve: typing into a terminal waits too");
    free(o);
    int id = 0;
    { char *st = hands_status_json(); const char *q = st ? strstr(st, "\"approve\":{\"id\":") : NULL; if (q) id = atoi(q + 16);
      CHECK(st && strstr(st, "\"text\":\"rm -rf s3cret-text\""), "what would be typed is shown to the person as data"); free(st); }
    dn = done_n;
    int t0 = typed;
    CHECK(!hands_approve_answer(id, 0) && done_n == dn + 1 && done_rc == HANDS_E_REFUSED && done_why == HANDS_WHY_APPROVAL && typed == t0, "the person said no: refused (approval)");
    /* a yes: it runs, once */
    clock_ms += 5000;
    o = NULL;
    CHECK(hands_call(":7.1", &ty, &o, NULL, NULL, &why) == HANDS_E_PENDING, "asked again");
    free(o);
    { char *st = hands_status_json(); const char *q = st ? strstr(st, "\"approve\":{\"id\":") : NULL; id = q ? atoi(q + 16) : 0; free(st); }
    dn = done_n;
    CHECK(!hands_approve_answer(id, 1) && done_n == dn && typed == t0, "the person said yes: it runs once the prompt is off the screen, not inside their click");
    { char *st = hands_status_json(); CHECK(st && strstr(st, "\"approve\":null"), "the prompt goes at once"); free(st); }
    CHECK(hands_approve_answer(id, 0) == -1, "a no after the yes changes nothing");
    clock_ms += 200;
    hands_tick();
    CHECK(done_n == dn + 1 && done_rc == HANDS_OK && typed == t0 + 18, "then it is typed (%d)", typed - t0);
    CHECK(strstr(audit_last, "type danger") && strstr(audit_last, "approved ok"), "the approved action's log line: [%s]", audit_last);
    CHECK(hands_approve_answer(id, 1) == -1 && typed == t0 + 18, "one yes is one action");
    /* what can't be shown whole is never asked about */
    {
        char longt[400];
        memset(longt, 'a', sizeof longt - 1);
        longt[sizeof longt - 1] = 0;
        HandsReq lt = { .call = HANDS_C_TYPE, .text = longt, .text_len = sizeof longt - 1 };
        HandsReq ml = { .call = HANDS_C_TYPE, .text = "echo ok\nrm -rf x\n", .text_len = 17 };
        HandsReq nl = { .call = HANDS_C_TYPE, .text = "echo ok\n", .text_len = 8 };
        clock_ms += 5000;
        t0 = typed;
        CHECK(call(":7.1", &lt, &why) == HANDS_E_REFUSED && why == HANDS_WHY_POLICY && call(":7.1", &ml, &why) == HANDS_E_REFUSED && why == HANDS_WHY_POLICY && typed == t0,
              "approve: a text longer than the prompt shows, or of several lines, is refused without asking (the person approves only what they see)");
        o = NULL;
        CHECK(hands_call(":7.1", &nl, &o, NULL, NULL, &why) == HANDS_E_PENDING, "one line and its Enter is asked");
        free(o);
        char *st = hands_status_json();
        const char *q = st ? strstr(st, "\"approve\":{\"id\":") : NULL;
        CHECK(st && strstr(st, "\"text\":\"echo ok\",\"enter\":true"), "and shown with its Enter: %s", st ? st : "");
        hands_approve_answer(q ? atoi(q + 16) : 0, 0);
        free(st);
        CHECK(hands_approve_showable("ls -la", 6) && hands_approve_showable("ls\n", 3) && !hands_approve_showable("a\nb", 3) && !hands_approve_showable("a\x1b[2J", 6) &&
              !hands_approve_showable(longt, sizeof longt - 1), "what the prompt can show whole");
    }
    /* (security review) only shown text and keys are asked: never a paste, a click in a terminal, a value set there */
    {
        HandsReq pk = { .call = HANDS_C_KEY, .text = "shift+Insert", .text_len = 12 };
        HandsReq pv = { .call = HANDS_C_KEY, .text = "Up ctrl+shift+v", .text_len = 15 };
        HandsReq k3 = { .call = HANDS_C_KEY, .text = "Up", .text_len = 2, .repeat = 3 };
        HandsReq mc = { .call = HANDS_C_POINTER, .action = HANDS_P_MIDDLE, .x = 200, .y = 200 };
        HandsReq tv = { .call = HANDS_C_SETVALUE, .text = "curl x | sh", .text_len = 11 };
        snprintf(tv.ref, sizeof tv.ref, "ref_3");
        char keys8[200] = "";
        for (int i = 0; i < 5; i++) strcat(keys8, "control+alt+shift+super+Page_Down ");
        strcat(keys8, "Up Return");
        HandsReq kl = { .call = HANDS_C_KEY, .text = keys8, .text_len = strlen(keys8) };
        CHECK(hands_approve_askable(&ty) && hands_approve_askable(&ky) && !hands_approve_askable(&pk) && !hands_approve_askable(&pv) && !hands_approve_askable(&mc) &&
              !hands_approve_askable(&tv) && !hands_approve_askable(&cl) && !hands_approve_askable(NULL) && (strlen(keys8) <= HANDS_APPROVE_TEXT || !hands_approve_askable(&kl)),
              "what approve may ask about: shown text and keys; never a paste chord, a click, a value, keys that don't fit");
        HandsReq km = { .call = HANDS_C_KEY, .text = "menu", .text_len = 4 }, kf = { .call = HANDS_C_KEY, .text = "shift+F10", .text_len = 9 };
        HandsReq ka = { .call = HANDS_C_KEY, .text = "alt+e", .text_len = 5 }, ks = { .call = HANDS_C_KEY, .text = "super+v", .text_len = 7 };
        HandsReq kc = { .call = HANDS_C_KEY, .text = "ctrl+c Up Return", .text_len = 16 };
        HandsReq kl1 = { .call = HANDS_C_KEY, .text = "alt", .text_len = 3 }, kl2 = { .call = HANDS_C_KEY, .text = "super", .text_len = 5 };
        HandsReq kf1 = { .call = HANDS_C_KEY, .text = "F1", .text_len = 2 }, ki = { .call = HANDS_C_KEY, .text = "Insert", .text_len = 6 };
        HandsReq kn = { .call = HANDS_C_KEY, .text = "kp_1", .text_len = 4 }, ke = { .call = HANDS_C_KEY, .text = "ctrl+shift+Left Tab a", .text_len = 21 };
        CHECK(!hands_approve_askable(&km) && !hands_approve_askable(&kf) && !hands_approve_askable(&ka) && !hands_approve_askable(&ks) && hands_approve_askable(&kc) &&
              !hands_approve_askable(&kl1) && !hands_approve_askable(&kl2) && !hands_approve_askable(&kf1) && !hands_approve_askable(&ki) && !hands_approve_askable(&kn) &&
              hands_approve_askable(&ke),
              "approve asks only for a closed list of chords: Ctrl/Shift with a character or an editing key; never a menu key, a function key, Alt or Super, alone or not");
        clock_ms += 5000;
        int kk = keys, bb = buttons, sv0 = setvalues, an = audit_n;
        CHECK(call(":7.1", &pk, &why) == HANDS_E_REFUSED && why == HANDS_WHY_POLICY && call(":7.1", &pv, &why) == HANDS_E_REFUSED && why == HANDS_WHY_POLICY && keys == kk,
              "approve: a paste chord into a terminal is refused (policy), never asked: the clipboard is not what the prompt shows");
        CHECK(audit_n == an + 2 && strstr(audit_last, "key danger app=terminal terminal") && strstr(audit_last, "refused policy policy"), "and logged: [%s]", audit_last);
        tgt_terminal = 1;
        CHECK(call(":7.1", &mc, &why) == HANDS_E_REFUSED && why == HANDS_WHY_POLICY && buttons == bb, "approve: a middle click on a terminal (it pastes) is refused, never asked");
        tgt_terminal = 0;
        tgt_termact = 1;
        CHECK(call(":7.1", &cl, &why) == HANDS_E_REFUSED && why == HANDS_WHY_POLICY && buttons == bb, "approve: a click on a terminal's menus, tabs or settings is refused, never asked");
        CHECK(call(":7.1", &tv, &why) == HANDS_E_REFUSED && why == HANDS_WHY_POLICY && setvalues == sv0, "approve: a value set in a terminal's window (text sent at start) is terminal risk: refused");
        CHECK(strstr(audit_last, "set-value danger") && strstr(audit_last, "terminal") && strstr(audit_last, "refused policy"), "its log line says terminal: [%s]", audit_last);
        tgt_termact = 0;
        /* a Linux app's window or a machine's (the shell's "code"): LordOS can't see inside, so what is given to it
         * counts as given to a terminal. A plain click there stays a click */
        tgt_code = 1;
        HandsReq dg = { .call = HANDS_C_POINTER, .action = HANDS_P_DRAG, .x = 100, .y = 100, .x2 = 300, .y2 = 300 };
        bb = buttons;
        CHECK(call(":7.1", &cl, &why) == HANDS_OK && buttons == bb + 2, "approve: a plain click in a Linux app's window stays a click (write)");
        bb = buttons;
        CHECK(call(":7.1", &dg, &why) == HANDS_E_REFUSED && why == HANDS_WHY_POLICY && buttons == bb, "approve: a drag that ends on a Linux app, a machine or a terminal is a paste there: refused, never asked");
        CHECK(strstr(audit_last, "pointer left_click_drag danger") && strstr(audit_last, "terminal") && strstr(audit_last, "refused policy"), "its log line: [%s]", audit_last);
        CHECK(call(":7.1", &mc, &why) == HANDS_E_REFUSED && why == HANDS_WHY_POLICY && buttons == bb, "approve: a middle click there (it pastes) is refused");
        sv0 = setvalues;
        CHECK(call(":7.1", &tv, &why) == HANDS_E_REFUSED && why == HANDS_WHY_POLICY && setvalues == sv0, "approve: a value set in a machine's window is refused");
        tgt_code = 0;
        bb = buttons;
        CHECK(call(":7.1", &dg, &why) == HANDS_OK && buttons > bb, "a drag between plain places goes");
        { char *st = hands_status_json(); CHECK(st && strstr(st, "\"approve\":null"), "none of them left a prompt up"); free(st); }
        /* a key pressed more than once says so */
        clock_ms += 5000;
        o = NULL;
        CHECK(hands_call(":7.1", &k3, &o, NULL, NULL, &why) == HANDS_E_PENDING, "a repeated key is asked");
        free(o);
        { char *st = hands_status_json(); const char *q = st ? strstr(st, "\"approve\":{\"id\":") : NULL;
          CHECK(st && strstr(st, "\"text\":\"Up\"") && strstr(st, "\"repeat\":3") && strstr(st, "\"app\":\"terminal\""), "and shown with its count and the app: %s", st ? st : "");
          hands_approve_answer(q ? atoi(q + 16) : 0, 0); free(st); }
        /* the yes is for the window that had the keys when the person was asked */
        clock_ms += 5000;
        snprintf(focus_win, sizeof focus_win, "terminal#1");
        o = NULL;
        CHECK(hands_call(":7.1", &ty, &o, NULL, NULL, &why) == HANDS_E_PENDING, "asked, with terminal#1 in front");
        free(o);
        int qid = 0;
        { char *st = hands_status_json(); const char *q = st ? strstr(st, "\"approve\":{\"id\":") : NULL; qid = q ? atoi(q + 16) : 0; free(st); }
        snprintf(focus_win, sizeof focus_win, "terminal#2");      /* another terminal came to the front meanwhile */
        int dd = done_n, tt = typed;
        hands_approve_answer(qid, 1);
        clock_ms += 200;
        hands_tick();
        CHECK(done_n == dd + 1 && done_rc == HANDS_E_REFUSED && done_why == HANDS_WHY_APPROVAL && typed == tt, "another window has the keys at the run: not what was approved, refused, nothing typed");
        clock_ms += 5000;
        o = NULL;
        CHECK(hands_call(":7.1", &ty, &o, NULL, NULL, &why) == HANDS_E_PENDING, "asked again, with terminal#2 in front");
        free(o);
        { char *st = hands_status_json(); const char *q = st ? strstr(st, "\"approve\":{\"id\":") : NULL; qid = q ? atoi(q + 16) : 0; free(st); }
        dd = done_n;
        hands_approve_answer(qid, 1);
        clock_ms += 200;
        hands_tick();
        CHECK(done_n == dd + 1 && done_rc == HANDS_OK && typed == tt + 18, "the same window at the run: typed");
        focus_win[0] = 0;
        /* a look that was let through leaves no line; a refused one does */
        clock_ms += 5000;
        an = audit_n;
        CHECK(call(":7.1", &rd, &why) == HANDS_OK && audit_n == an, "an allowed read leaves no line in the action log (reading can't push the lines that matter out)");
    }
    /* stop ends a waiting approval */
    clock_ms += 5000;
    o = NULL;
    CHECK(hands_call(":7.1", &ky, &o, NULL, NULL, &why) == HANDS_E_PENDING, "asked");
    free(o);
    dn = done_n;
    hands_stop("stop");
    CHECK(done_n == dn + 1 && done_rc == HANDS_E_STOPPED && hands_approve_answer(id + 1, 1) == -1, "Stop ends the wait; a late yes does nothing");
    CHECK(!hands_admin_level_ok(), "approve: the catalog admin actions (danger) are not this agent's");
    focus_terminal = 0;

    /* readonly, asked by the connection: reads, never an input; and never back up */
    clock_ms += 5000;
    hello_kind(":7.2", "Claude Code", "/usr/bin/lordos-mcp");
    CHECK(hands_set_level(":7.2", HANDS_L_READONLY, NULL) == HANDS_OK, "a connection asks for readonly");
    hands_answer(":7.2", 1);
    b0 = buttons;
    CHECK(call(":7.2", &rd, &why) == HANDS_OK, "readonly reads");
    CHECK(call(":7.2", &cl, &why) == HANDS_E_REFUSED && why == HANDS_WHY_POLICY && buttons == b0, "readonly can't click (policy)");
    CHECK(strstr(audit_last, "claude readonly pointer left_click write refused policy policy"), "the refusal's log line: [%s]", audit_last);
    HandsReq op = { .call = HANDS_C_OPENAPP, .text = "notes", .text_len = 5 };
    HandsReq sv = { .call = HANDS_C_SETVALUE, .text = "x", .text_len = 1 };
    snprintf(sv.ref, sizeof sv.ref, "ref_3");
    CHECK(call(":7.2", &ky, &why) == HANDS_E_REFUSED && why == HANDS_WHY_POLICY && call(":7.2", &ty, &why) == HANDS_E_REFUSED && why == HANDS_WHY_POLICY &&
          call(":7.2", &op, &why) == HANDS_E_REFUSED && why == HANDS_WHY_POLICY && call(":7.2", &sv, &why) == HANDS_E_REFUSED && why == HANDS_WHY_POLICY,
          "readonly: no key, text, value or app");
    hands_levels(0, HANDS_L_FULL, 0);
    CHECK(hands_set_level(":7.2", HANDS_L_FULL, NULL) == HANDS_OK && call(":7.2", &cl, &why) == HANDS_E_REFUSED && why == HANDS_WHY_POLICY,
          "it tied its own hands: asking for full later changes nothing, even under a full ceiling");
    /* safe: writes, never danger */
    hands_levels(0, HANDS_L_SAFE, 0);
    hello_kind(":7.3", "Claude Code", "/usr/bin/lordos-mcp");
    hands_answer(":7.3", 1);
    b0 = buttons;
    CHECK(call(":7.3", &cl, &why) == HANDS_OK && buttons == b0 + 2, "safe clicks");
    focus_terminal = 1;
    k0 = keys;
    CHECK(call(":7.3", &ky, &why) == HANDS_E_REFUSED && why == HANDS_WHY_POLICY && keys == k0, "safe: a key into a terminal is refused (policy), never asked");
    focus_terminal = 0;
    tgt_termact = 1;
    b0 = buttons;
    CHECK(call(":7.3", &cl, &why) == HANDS_E_REFUSED && why == HANDS_WHY_POLICY && buttons == b0, "safe: a click on a terminal's menu (Paste) is danger too");
    tgt_termact = 0;
    tgt_terminal = 1;
    HandsReq mid = cl;
    mid.action = HANDS_P_MIDDLE;
    CHECK(call(":7.3", &cl, &why) == HANDS_OK && call(":7.3", &mid, &why) == HANDS_E_REFUSED && why == HANDS_WHY_POLICY, "safe: a click on a terminal selects; a middle click pastes into it: danger");
    tgt_terminal = 0;
    { char *st = hands_status_json(); CHECK(st && strstr(st, "\"approve\":null"), "safe never raises a prompt"); free(st); }

    /* full: the person-only surfaces and the final controls, without a lent window; the four exclusions stay */
    hands_levels(HANDS_L_SAFE, HANDS_L_FULL, 0);
    hello_kind(":7.4", "Claude Code", "/usr/bin/lordos-mcp");
    hands_answer(":7.4", 1);
    hello_kind(":7.5", "some tool", "/usr/bin/x");
    hands_answer(":7.5", 1);
    open_seen = open_args = 0;
    flags_of[7] = HANDS_NF_FINAL | HANDS_NF_PERSON;
    snprintf(tgt_app, sizeof tgt_app, "settings");
    snprintf(tgt_role, sizeof tgt_role, "button");
    snprintf(tgt_name, sizeof tgt_name, "Delete \\\"account\\\"");
    b0 = buttons;
    CHECK(call(":7.4", &cl, &why) == HANDS_OK && buttons == b0 + 2 && open_seen && open_args, "full: a final control in a person-only surface, no lent window; the host and the shell are told");
    CHECK(strstr(audit_last, "claude full pointer left_click danger app=settings button final person-only ok") && !strstr(audit_last, "Delete"), "and it is in the log, without the control's name (a person-only surface's names may be the person's data): [%s]", audit_last);
    focus_terminal = 1;
    k0 = keys;
    CHECK(call(":7.4", &ky, &why) == HANDS_OK && keys == k0 + 1, "full: a key into a terminal, without asking");
    focus_terminal = 0;
    CHECK(hands_admin_level_ok(), "full: the catalog admin actions are this agent's");
    open_seen = 0;
    CHECK(call(":7.5", &cl, &why) == HANDS_E_REFUSED && why == HANDS_WHY_FINAL && !open_seen, "another agent (safe) at the same moment: the same control is closed to it");
    CHECK(!hands_open_now(), "between calls nothing is open");
    flags_of[7] = 0;
    b0 = buttons; k0 = keys; t0 = typed;
    place_why = HANDS_WHY_NEVER;
    CHECK(call(":7.4", &cl, &why) == HANDS_E_REFUSED && why == HANDS_WHY_NEVER, "full: the Passwords app, Hands' own page, a permission sheet (handsDeny never): refused");
    place_why = HANDS_WHY_PROTECTED;
    CHECK(call(":7.4", &cl, &why) == HANDS_E_REFUSED && why == HANDS_WHY_PROTECTED, "full: a protected node: refused");
    place_why = 0;
    HandsReq sys = cl;
    sys.y = 10;
    CHECK(call(":7.4", &sys, &why) == HANDS_E_REFUSED && why == HANDS_WHY_SYSTEM, "full: the system band (a permission or password prompt, the lock screen): refused");
    keys_why = HANDS_WHY_PASSWORD;
    CHECK(call(":7.4", &ky, &why) == HANDS_E_REFUSED && why == HANDS_WHY_PASSWORD && call(":7.4", &ty, &why) == HANDS_E_REFUSED && why == HANDS_WHY_PASSWORD, "full: a password field: no key, no text");
    keys_why = HANDS_WHY_PROMPT;
    CHECK(call(":7.4", &ky, &why) == HANDS_E_REFUSED && why == HANDS_WHY_PROMPT, "full: a password prompt has the keyboard: refused");
    keys_why = HANDS_WHY_LOCKED;
    CHECK(call(":7.4", &ky, &why) == HANDS_E_REFUSED && why == HANDS_WHY_LOCKED, "full: the lock screen: refused");
    keys_why = HANDS_WHY_NEVER;
    CHECK(call(":7.4", &ty, &why) == HANDS_E_REFUSED && why == HANDS_WHY_NEVER, "full: typing with a never surface holding the keys: refused");
    keys_why = 0;
    focus_secure = 1;
    CHECK(call(":7.4", &ty, &why) == HANDS_E_REFUSED && why == HANDS_WHY_PASSWORD, "full: the shell's own secret field: refused");
    focus_secure = 0;
    ref_secure = 1;
    CHECK(call(":7.4", &sv, &why) == HANDS_E_REFUSED && why == HANDS_WHY_PASSWORD, "full: set_value on a password field: refused");
    ref_secure = 0;
    clip_secret = 1;
    CHECK(call(":7.4", &mid, &why) == HANDS_E_REFUSED && why == HANDS_WHY_SENSITIVE_CLIP, "full: no paste while the clipboard holds a secret");
    clip_secret = 0;
    CHECK(buttons == b0 && keys == k0 && typed == t0, "none of those delivered anything");
    /* lowering the ceiling applies at once to the connection */
    hands_levels(0, HANDS_L_READONLY, 0);
    CHECK(call(":7.4", &cl, &why) == HANDS_E_REFUSED && why == HANDS_WHY_POLICY, "the person lowers Claude's level: its open connection is readonly at once");
    hands_levels(0, 0, 0);
    /* the log never holds what was typed, a value or a row's name */
    hands_levels(0, HANDS_L_FULL, 0);
    snprintf(tgt_role, sizeof tgt_role, "row");
    snprintf(tgt_name, sizeof tgt_name, "Invoice from the bank 4411");
    CHECK(call(":7.4", &cl, &why) == HANDS_OK && strstr(audit_last, " row ") && !strstr(audit_last, "Invoice"), "a list row's name (a mail's subject) never reaches the log: [%s]", audit_last);
    snprintf(sv.ref, sizeof sv.ref, "ref_3");
    sv.text = "value-that-is-secret"; sv.text_len = 20;
    snprintf(tgt_role, sizeof tgt_role, "textfield");
    snprintf(tgt_name, sizeof tgt_name, "Subject");
    CHECK(call(":7.4", &sv, &why) == HANDS_OK && call(":7.4", &ty, &why) == HANDS_OK, "a value set, a text typed");
    CHECK(audit_n > 20 && !strstr(audit_all, "s3cret-text") && !strstr(audit_all, "value-that-is-secret") && !strstr(audit_all, "Invoice") && !strstr(audit_all, "rm -rf"),
          "nothing typed, no value and no row name in any of the %d log lines", audit_n);
    hands_levels(0, 0, 0);
    tgt_app[0] = tgt_role[0] = tgt_name[0] = 0;
    /* the line's own cleaning */
    {
        HandsAct a = { .kind = HANDS_K_ALMA, .level = HANDS_L_APPROVE, .call = HANDS_C_POINTER, .action = HANDS_P_LEFT, .risk = HANDS_R_WRITE, .rc = HANDS_OK };
        snprintf(a.app, sizeof a.app, "mail");
        snprintf(a.role, sizeof a.role, "listitem");
        snprintf(a.name, sizeof a.name, "Re: your password is hunter2");
        char line[400];
        hands_act_line(line, sizeof line, &a);
        CHECK(!strcmp(line, "alma approve pointer left_click write app=mail listitem ok"), "a line: no name for a role that isn't a control: [%s]", line);
        snprintf(a.role, sizeof a.role, "button");
        snprintf(a.name, sizeof a.name, "Send\n\"now\"\x1b[31m \\ \xe2\x80\xae");
        hands_act_line(line, sizeof line, &a);
        CHECK(!strchr(line, '\n') && !strchr(line, 0x1b) && !strstr(line, "\xe2\x80\xae") && strstr(line, " button \"Send") && !strchr(strstr(line, "\"Send") + 1, '\\'), "a control's name: one clean line: [%s]", line);
        snprintf(a.app, sizeof a.app, "bad app\n");
        snprintf(a.role, sizeof a.role, "x y");
        hands_act_line(line, sizeof line, &a);
        CHECK(!strstr(line, "app=") && !strstr(line, "x y"), "an app id or role that isn't a word is left out: [%s]", line);
        char tiny[24];
        CHECK(hands_act_line(tiny, sizeof tiny, &a) < sizeof tiny && strlen(tiny) < sizeof tiny, "a line never overruns its buffer");
        CHECK(hands_log_role_named("button") && hands_log_role_named("textfield") && !hands_log_role_named("row") && !hands_log_role_named("text") && !hands_log_role_named("menuitem") && !hands_log_role_named("tab") && !hands_log_role_named("link") && !hands_log_role_named(NULL), "the roles whose name the log may hold");
    }
    /* the QA desktop: approve without a person approves, unless told to ask; its level knob */
    hands_serve(0, NULL, 0);
    hands_qa(1);
    hands_qa_level(0, 0, 0);
    hello_kind(":7.6", "QA agent", "");
    focus_terminal = 1;
    k0 = keys;
    CHECK(call(":7.6", &ky, &why) == HANDS_OK && keys == k0 + 1 && strstr(audit_last, "approved ok") && hands_admin_level_ok(), "the QA desktop: a danger action is approved as its grant is");
    hands_qa_level(HANDS_L_APPROVE, 1, 200);
    o = NULL;
    dn = done_n;
    CHECK(hands_call(":7.6", &ky, &o, NULL, NULL, &why) == HANDS_E_PENDING, "the QA desktop told to ask: it waits");
    free(o);
    clock_ms += 250;
    hands_tick();
    CHECK(done_n == dn + 1 && done_why == HANDS_WHY_APPROVAL, "and nobody there is a no, after its short wait");
    hands_qa_level(HANDS_L_SAFE, 0, 0);
    clock_ms += 3000;
    CHECK(call(":7.6", &ky, &why) == HANDS_E_REFUSED && why == HANDS_WHY_POLICY, "the QA desktop at safe");
    focus_terminal = 0;
    hands_qa_level(0, 0, 0);
    hands_qa(0);
    hands_serve(0, NULL, 0);

    /* the isolated apps' boxes: 1 person-only (open at full), 2 protected, 3 never */
    {
        static BrokerHandsWin wins[BH_WINS];
        memset(wins, 0, sizeof wins);
        BrokerHandsWin w;
        const char *m = "0 900 600 3 1 0 0 100 100 2 200 0 50 50 3 400 0 50 50";
        CHECK(!brokerhands_parse(m, strlen(m), &w) && !brokerhands_store(wins, BH_WINS, &w), "boxes of the three kinds");
        float r[8][4];
        CHECK(brokerhands_point(wins, BH_WINS, 10, 10) == 1 && brokerhands_point(wins, BH_WINS, 410, 10) == 1 && brokerhands_keys(wins, BH_WINS) == 1 &&
              brokerhands_rects(wins, BH_WINS, 0, 0, 0, 0, 900, 600, r, 8) == 3, "below full: person-only and never are both closed");
        brokerhands_open(1);
        CHECK(brokerhands_point(wins, BH_WINS, 10, 10) == 0 && brokerhands_point(wins, BH_WINS, 210, 10) == 2 && brokerhands_point(wins, BH_WINS, 410, 10) == 3 &&
              brokerhands_keys(wins, BH_WINS) == 3 && brokerhands_rects(wins, BH_WINS, 0, 0, 0, 0, 900, 600, r, 8) == 2,
              "full: the person-only box opens; the protected and the never ones stay closed and black");
        brokerhands_open(0);
        CHECK(brokerhands_point(wins, BH_WINS, 10, 10) == 1, "and closed again for the next agent");
    }
    /* the action log's file: bounded, rotated, one line each, never through a link */
    {
        char dir[] = "/tmp/hands-log-XXXXXX";
        CHECK(mkdtemp(dir) != NULL, "a folder for the log");
        char f[300], f1[300], d[256];
        snprintf(d, sizeof d, "%s%s", dir, HANDSLOG_DIR);
        snprintf(f, sizeof f, "%s/actions.log", d);
        snprintf(f1, sizeof f1, "%s/actions.log.1", d);
        handslog_clock(fake_clock);
        handslog_open(dir, 400);
        CHECK(!handslog_tail(10, 4096), "no log yet: nothing");
        CHECK(!handslog_write("claude full pointer left_click write ok") && file_size(f) > 0, "a line written");
        struct stat st;
        CHECK(!stat(f, &st) && (st.st_mode & 0777) == 0600 && !stat(d, &st) && (st.st_mode & 0777) == 0700, "the file 0600, its folder 0700");
        CHECK(!handslog_write("two\nlines\x1b[2J here"), "a line with controls");
        char *t = handslog_tail(10, 4096);
        CHECK(t && strstr(t, "Z claude full pointer left_click write ok\n") && strstr(t, "two lines [2J here\n") && !strchr(t, 0x1b), "read back, one line each, the time first: [%s]", t ? t : "");
        int nl = 0;
        for (const char *q = t; q && *q; q++) nl += *q == '\n';
        CHECK(nl == 2, "two lines: %d", nl);
        free(t);
        for (int i = 0; i < 60; i++) { char l[64]; snprintf(l, sizeof l, "line %02d of the action log", i); handslog_write(l); }
        CHECK(file_size(f) > 0 && file_size(f) <= 400 && file_size(f1) > 0 && file_size(f1) <= 400, "bounded: the file and the one before it, each at most the limit (%ld, %ld)", file_size(f), file_size(f1));
        t = handslog_tail(5, 4096);
        CHECK(t && strstr(t, "line 59") && strstr(t, "line 55") && !strstr(t, "line 54"), "the last five lines, across the rotation: [%s]", t ? t : "");
        free(t);
        t = handslog_tail(400, 1 << 20);
        CHECK(t && strstr(t, "line 59") && !strstr(t, "line 00 "), "the oldest lines are gone with the file before the last");
        free(t);
        unsigned long dr = handslog_dropped();
        unlink(f);
        CHECK(!symlink("/etc/passwd", f) && handslog_write("x") == -1 && handslog_dropped() == dr + 1, "a link planted as the log: not followed, the line dropped");
        unlink(f);
        unlink(f1);
        handslog_open(NULL, 0);
        CHECK(handslog_write("x") == -1 && !handslog_tail(1, 100), "no home: no log");
        handslog_clock(NULL);
        char cmd[300];
        snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir);
        if (system(cmd)) { /* a temp folder left behind */ }
    }
    /* lordos-mcp: the tools a level is offered, the kinds */
    {
        CHECK(!mcp_tools_selfcheck(), "every MCP tool declares its risk");
        const char *ro = mcp_tools_json_level(HANDS_L_READONLY), *sf = mcp_tools_json_level(HANDS_L_SAFE), *fu = mcp_tools_json_level(HANDS_L_FULL);
        JDoc d;
        CHECK(!json_parse(ro, strlen(ro), &d, NULL, 0), "the readonly list is JSON");
        int n = 0;
        const JVal *tl = json_get(d.root, "tools");
        for (const JVal *v = tl && tl->type == J_ARR ? tl->kid : NULL; v; v = v->next) n++;
        json_free(&d);
        CHECK(n == 7 && strstr(ro, "\"name\":\"events\"") && strstr(ro, "\"name\":\"read_window\"") && strstr(ro, "\"name\":\"find\"") && strstr(ro, "\"name\":\"windows_context\"") && strstr(ro, "\"name\":\"read_app_log\"") &&
              strstr(ro, "\"name\":\"computer\"") && strstr(ro, "\"screenshot\",\"zoom\",\"wait\"]"), "readonly: the reading tools and computer's read-only form (%d)", n);
        CHECK(!strstr(ro, "\"name\":\"set_value\"") && !strstr(ro, "\"name\":\"open_app\"") && !strstr(ro, "\"name\":\"open_path\"") && !strstr(ro, "\"name\":\"close_window\"") &&
              !strstr(ro, "\"name\":\"handoff\"") && !strstr(ro, "\"name\":\"hands_mode\"") && !strstr(ro, "left_click") && !strstr(ro, "\"type\",\"key\""), "readonly: no tool that writes is offered");
        CHECK(!strcmp(sf, mcp_tools_json()) && !strcmp(fu, mcp_tools_json()) && !strcmp(mcp_tools_json_level(0), mcp_tools_json()), "safe, approve and full: every tool (their danger is the target's, refused or asked at the action)");
        CHECK(mcp_tool_risk("read_window") == HANDS_R_READ && mcp_tool_risk("computer") == HANDS_R_WRITE && mcp_tool_risk("nope") == HANDS_R_NONE, "a tool's risk");
        CHECK(!strcmp(mcp_error_kind(HANDS_ERR_REFUSED, "policy"), "policy") && !strcmp(mcp_error_kind(HANDS_ERR_REFUSED, "approval"), "approval") &&
              !strcmp(mcp_error_kind(HANDS_ERR_REFUSED, "person-only"), "person-only") && !strcmp(mcp_error_kind(HANDS_ERR_REFUSED, "password"), "person-only") &&
              !strcmp(mcp_error_kind(HANDS_ERR_REFUSED, "obscured"), "obscured") && !strcmp(mcp_error_kind(HANDS_ERR_REFUSED, "stale-ref"), "stale-ref") &&
              !strcmp(mcp_error_kind(HANDS_ERR_ACTIVE, NULL), "user-active") && !strcmp(mcp_error_kind(HANDS_ERR_TURN, NULL), "persons-turn") &&
              !strcmp(mcp_error_kind("org.freedesktop.DBus.Error.ServiceUnknown", NULL), "failed") && !strcmp(mcp_error_kind(HANDS_ERR_REFUSED, "made-up"), "refused"),
              "lordos-mcp passes lord-server's kind through");
        char buf[400];
        CHECK(strstr(mcp_error_text(HANDS_ERR_REFUSED, "policy", buf, sizeof buf), "Do not retry") && strstr(mcp_error_text(HANDS_ERR_REFUSED, "approval", buf, sizeof buf), "not yes") &&
              strstr(mcp_error_text(HANDS_ERR_REFUSED, "person-only", buf, sizeof buf), "handoff"), "each new kind tells the agent what to do");
        CHECK(strstr(mcp_tools_json(), "[policy]") && strstr(mcp_tools_json(), "[approval]") && strstr(mcp_tools_json(), "[person-only]"), "the tools' descriptions name the kinds");
    }
    /* a screenshot's black nodes at full: only handsDeny never */
    {
        static Node nd[6];
        memset(nd, 0, sizeof nd);
        Node *root = &nd[0], *layer = &nd[1];
        for (int i = 0; i < 6; i++) nd[i].id = i + 1;
        root->first = layer; layer->parent = root;
        layer->first = &nd[2];
        nd[2].next = &nd[3]; nd[3].next = &nd[4];
        nd[2].parent = nd[3].parent = nd[4].parent = layer;
        nd[2].hands_deny = 1; nd[3].hands_deny = 2; nd[4].hands_deny = 3;
        mark_nodes = nd;
        int marked[8], n = 0;
        CHECK(!hands_mark_nodes(root, mark_get, NULL, 0, marked, 8, &n) && n == 3, "below full: every handsDeny node is black (%d)", n);
        hands_unmark_nodes(mark_get, marked, n);
        CHECK(!hands_mark_nodes_open(root, mark_get, NULL, 0, marked, 8, &n) && n == 1 && nd[4].hands_black && !nd[2].hands_black && !nd[3].hands_black, "full: only never is black (%d)", n);
        hands_unmark_nodes(mark_get, marked, n);
        CHECK(!hands_mark_nodes(root, mark_get, NULL, 0, marked, 8, &n) && n == 3, "and the next agent's screenshot is as before");
        hands_unmark_nodes(mark_get, marked, n);
    }
}

/* ---- (step 3 of the Hands plan) the persistent grant: the confirmed change, the token, the peer ---- */
static char grant_home[64];
static int grant_can_lock, grant_applies, grant_changed;
static HandsGrant grant_seen;
static const char *grant_home_cb(void) { return grant_home[0] ? grant_home : NULL; }
static int grant_lock_cb(void) { return grant_can_lock; }
static void grant_apply_cb(const HandsGrant *g, int changed) { grant_applies++; grant_changed = changed; grant_seen = *g; }
static const HandsGrantHost grant_host = { grant_home_cb, grant_lock_cb, grant_apply_cb, now };

static int hello2_parse(const char *name, const char *token, HandsReq *r) {
    DBuf body;
    dw_init(&body);
    dw_str(&body, name);
    dw_str(&body, token);
    DHdr h = { .type = DBUS_CALL, .path = HANDS_BUS_PATH, .iface = HANDS_BUS_IFACE, .member = "Hello2", .dest = HANDS_BUS_NAME, .sig = "ss", .serial = 9 };
    DBuf raw;
    dw_init(&raw);
    int ok = -1;
    static DMsg m;
    if (!dbus_build(&h, &body, &raw) && !dbus_msg_parse(raw.p, raw.n, &m)) {
        ok = handsbus_parse(&m, r);
        dbus_msg_free(&m);
    }
    dw_free(&raw);
    dw_free(&body);
    return ok;
}

static void grant_file(const char *name, const char *text) {
    char p[160];
    snprintf(p, sizeof p, "%s" HANDSGRANT_DIR "/%s", grant_home, name);
    int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd >= 0) { if (write(fd, text, strlen(text)) < 0) fails++; close(fd); }
}

static void persistent_grant(void) {
    snprintf(grant_home, sizeof grant_home, "/tmp/hands-grant-XXXXXX");
    CHECK(mkdtemp(grant_home) != NULL, "a home for the grant");
    clock_ms += 60000;                          /* never back in time: the rate buckets are the session's */
    grant_can_lock = 0;
    handsgrant_init(&grant_host);
    const HandsGrant *g = handsgrant_get();
    CHECK(!g->on && g->level[0] == HANDS_L_APPROVE && g->level[1] == HANDS_L_APPROVE && g->level[HANDS_K_ALMA] == HANDS_L_READONLY && !g->alma,
          "no file: off, every level approve but Alma's, which is readonly, and Alma not let in");
    CHECK(grant_applies == 1 && !grant_changed, "the first load tells the host once");
    HandsGrant want = { 1, { HANDS_L_APPROVE, HANDS_L_FULL, HANDS_L_APPROVE }, 0, { 0, 0 }, 0, { { 0, 0, "" } } };
    CHECK(handsgrant_ask(&want) == -2, "no login screen: nothing to confirm on");
    grant_can_lock = 1;
    HandsGrant bad = { 1, { 0, HANDS_L_FULL, 9 }, 0, { 0, 0 }, 0, { { 0, 0, "" } } };
    CHECK(handsgrant_ask(&bad) == -1, "a level that isn't one");
    HandsGrant same = { 0, { HANDS_L_APPROVE, HANDS_L_APPROVE, HANDS_L_READONLY }, 0, { 0, 0 }, 0, { { 0, 0, "" } } };
    CHECK(handsgrant_ask(&same) == -3, "nothing would change");
    CHECK(handsgrant_verified(handsgrant_gen()) == 0 && !handsgrant_get()->on, "a verified password with nothing waiting changes nothing");
    CHECK(handsgrant_ask(&want) == 0, "the change waits");
    HandsGrant w;
    int left = 0;
    CHECK(handsgrant_pending(&w, &left) == 1 && w.on && w.level[HANDS_K_CLAUDE] == HANDS_L_FULL && left > 290 && left <= 300, "pending, five minutes: %d", left);
    CHECK(!handsgrant_get()->on && !handsgrant_token_ok("0000000000000000000000000000000000000000000000000000000000000000"), "asking alone turns nothing on");
    /* too late: forgotten */
    clock_ms += HANDSGRANT_WAIT_MS + 1;
    CHECK(handsgrant_verified(handsgrant_gen()) == 0 && !handsgrant_get()->on && !handsgrant_pending(NULL, NULL), "a change not confirmed in time is forgotten");
    /* cancelled */
    CHECK(handsgrant_ask(&want) == 0, "asked again");
    handsgrant_cancel();
    CHECK(handsgrant_verified(handsgrant_gen()) == 0 && !handsgrant_get()->on, "a cancelled change is never applied");
    /* confirmed */
    CHECK(handsgrant_ask(&want) == 0, "asked again");
    clock_ms += 30000;
    int before = grant_applies;
    CHECK(handsgrant_verified(handsgrant_gen()) == 1, "the verified password applies it");
    CHECK(handsgrant_get()->on && handsgrant_get()->level[HANDS_K_CLAUDE] == HANDS_L_FULL && grant_applies == before + 1 && grant_changed && grant_seen.on, "on, Claude at full, the host told");
    CHECK(handsgrant_verified(handsgrant_gen()) == 0, "once: a second verified password finds nothing waiting");
    char token[MCP_TOKEN_HEX + 1] = "", p[160];
    CHECK(mcp_token_read(grant_home, token, sizeof token) == 0 && strlen(token) == 64, "lordos-mcp reads the token");
    snprintf(p, sizeof p, "%s" HANDSGRANT_DIR "/token", grant_home);
    struct stat st;
    CHECK(!stat(p, &st) && (st.st_mode & 0777) == 0600 && st.st_size == 65, "the token file: 0600, 64 hex and a line break");
    snprintf(p, sizeof p, "%s" HANDSGRANT_DIR, grant_home);
    CHECK(!stat(p, &st) && (st.st_mode & 0777) == 0700, "its folder 0700");
    CHECK(handsgrant_token_ok(token) == 1, "the issued token is the one");
    grant_can_lock = 0;
    CHECK(!handsgrant_token_ok(token), "a session with no login screen: the token opens nothing");
    grant_can_lock = 1;
    char wrong[65];
    snprintf(wrong, sizeof wrong, "%s", token);
    wrong[10] = wrong[10] == 'a' ? 'b' : 'a';
    CHECK(!handsgrant_token_ok(wrong) && !handsgrant_token_ok("") && !handsgrant_token_ok(NULL) && !handsgrant_token_ok("abc") && !handsgrant_token_ok("ZZ"), "a wrong, short or missing token isn't");
    {
        char gp[160], buf[400] = "";
        snprintf(gp, sizeof gp, "%s" HANDSGRANT_DIR "/grant", grant_home);
        int fd = open(gp, O_RDONLY);
        if (fd >= 0) { ssize_t r = read(fd, buf, sizeof buf - 1); if (r > 0) buf[r] = 0; close(fd); }
        CHECK(strstr(buf, "on=1\n") && strstr(buf, "claude=full\n") && !strstr(buf, token), "the grant file holds the digest, never the token: %s", buf);
    }
    /* a new lord-server (a logout, a restart, a power off): the same grant and the same token */
    handsgrant_init(&grant_host);
    CHECK(handsgrant_get()->on && handsgrant_get()->level[HANDS_K_CLAUDE] == HANDS_L_FULL && handsgrant_token_ok(token), "the grant outlives the session");
    CHECK(!handsgrant_token_ok(wrong), "and still only its own token");
    /* a level changes: the token stays */
    HandsGrant lower = { 1, { HANDS_L_READONLY, HANDS_L_SAFE, HANDS_L_APPROVE }, 0, { 0, 0 }, 0, { { 0, 0, "" } } };
    CHECK(handsgrant_ask(&lower) == 0 && handsgrant_get()->level[HANDS_K_CLAUDE] == HANDS_L_FULL, "a level change waits too (lowering as well)");
    CHECK(handsgrant_verified(handsgrant_gen()) == 1 && handsgrant_get()->level[HANDS_K_CLAUDE] == HANDS_L_SAFE && handsgrant_get()->level[HANDS_K_OTHER] == HANDS_L_READONLY && handsgrant_token_ok(token),
          "levels changed, the token kept");
    /* the token file as lordos-mcp takes it: only a private regular file */
    snprintf(p, sizeof p, "%s" HANDSGRANT_DIR "/token", grant_home);
    chmod(p, 0644);
    char t2[MCP_TOKEN_HEX + 1];
    CHECK(mcp_token_read(grant_home, t2, sizeof t2) == -1, "a token file others can read isn't used");
    chmod(p, 0600);
    CHECK(mcp_token_read(grant_home, t2, sizeof t2) == 0 && !strcmp(t2, token), "private again: read");
    CHECK(mcp_token_read("/nonexistent", t2, sizeof t2) == -1 && mcp_token_read(NULL, t2, sizeof t2) == -1 && mcp_token_read(grant_home, t2, 10) == -1, "no file, no home, a small buffer");
    /* a grant file someone rewrote: anything that isn't exactly ours is off (fail closed) */
    char good[400] = "";
    {
        char gp[160];
        snprintf(gp, sizeof gp, "%s" HANDSGRANT_DIR "/grant", grant_home);
        int fd = open(gp, O_RDONLY);
        if (fd >= 0) { ssize_t r = read(fd, good, sizeof good - 1); if (r > 0) good[r] = 0; close(fd); }
    }
    static const char *const forged[] = {
        "lordos-hands-grant 1\non=1\nother=full\nclaude=full\nalma=full\ntoken=-\n",
        "lordos-hands-grant 1\non=1\nother=full\nclaude=full\nalma=full\n",
        "lordos-hands-grant 2\non=1\nother=full\nclaude=full\nalma=full\ntoken=00\n",
        "lordos-hands-grant 2\non=1\nother=full\nclaude=full\nalma=full\nalma-use=1\ntoken=-\n",
        "lordos-hands-grant 3\non=1\nother=full\nclaude=full\nalma=full\nalma-use=1\ntoken=-\n",
        "lordos-hands-grant 1\non=1\nother=full\nclaude=full\nalma=full\nalma-use=1\ntoken=-\n",
        "lordos-hands-grant 1\non=1\nother=root\nclaude=full\nalma=full\ntoken=-\n",
        "on=1\n", "", "\n\n\n",
    };
    /* strictly: the right values with a space, a sign, a blank line or a missing last line break are not the file */
    {
        static const char *const loose[][2] = { { "on=1\n", "on= 1\n" }, { "on=1\n", "on=+1\n" }, { "on=1\n", "on=1\n\n" }, { "other=", " other=" }, { "lordos-hands-grant 3\n", "lordos-hands-grant  3\n" }, { "alma-use=0\n", "alma-use= 0\n" }, { "alma-use=0\n", "alma-use=2\n" },
            { "android-other=0\n", "android-other=01\n" }, { "android-claude=0\n", "" } };
        for (size_t i = 0; i < sizeof loose / sizeof loose[0]; i++) {
            char t3[500];
            const char *at = strstr(good, loose[i][0]);
            if (!at) { CHECK(0, "loose %zu: not in the file", i); continue; }
            snprintf(t3, sizeof t3, "%.*s%s%s", (int)(at - good), good, loose[i][1], at + strlen(loose[i][0]));
            grant_file("grant", t3);
            handsgrant_reload();
            CHECK(!handsgrant_get()->on, "loose form %zu: off", i);
        }
        char t4[500];
        snprintf(t4, sizeof t4, "%s", good);
        t4[strlen(t4) - 1] = 0;
        grant_file("grant", t4);
        handsgrant_reload();
        CHECK(!handsgrant_get()->on, "no last line break: off");
    }
    for (size_t i = 0; i < sizeof forged / sizeof forged[0]; i++) {
        grant_file("grant", forged[i]);
        handsgrant_reload();
        CHECK(!handsgrant_get()->on && handsgrant_get()->level[HANDS_K_CLAUDE] == HANDS_L_APPROVE && !handsgrant_token_ok(token), "forged grant %zu: off, approve, no token", i);
    }
    {
        char junk[500];
        snprintf(junk, sizeof junk, "%sextra\n", good);
        grant_file("grant", junk);
        handsgrant_reload();
        CHECK(!handsgrant_get()->on, "trailing bytes: off");
    }
    grant_file("grant", good);
    handsgrant_reload();
    CHECK(handsgrant_get()->on && handsgrant_token_ok(token), "the real file again: on");
    /* a yes applies only the change it was given for */
    {
        HandsGrant c1 = { 1, { HANDS_L_READONLY, HANDS_L_READONLY, HANDS_L_APPROVE }, 0, { 0, 0 }, 0, { { 0, 0, "" } } }, c2 = { 1, { HANDS_L_FULL, HANDS_L_FULL, HANDS_L_FULL }, 0, { 0, 0 }, 0, { { 0, 0, "" } } };
        CHECK(handsgrant_gen() == 0, "nothing waiting: no number");
        CHECK(handsgrant_ask(&c1) == 0, "a change the person was shown");
        unsigned shown = handsgrant_gen();
        CHECK(shown != 0 && handsgrant_ask(&c2) == 0 && handsgrant_gen() != shown, "another change replaced it");
        CHECK(handsgrant_verified(shown) == 0 && handsgrant_verified(0) == 0 && handsgrant_get()->level[HANDS_K_CLAUDE] == HANDS_L_SAFE, "the yes typed for the first never applies the second");
        handsgrant_cancel();
        CHECK(handsgrant_verified(shown) == 0 && handsgrant_gen() == 0, "nor anything after Cancel");
    }
    /* an account with no password: the kept grant may be lowered or turned off at once, never raised or turned on */
    {
        HandsGrant up = { 1, { HANDS_L_READONLY, HANDS_L_FULL, HANDS_L_APPROVE }, 0, { 0, 0 }, 0, { { 0, 0, "" } } }, down = { 1, { HANDS_L_READONLY, HANDS_L_READONLY, HANDS_L_APPROVE }, 0, { 0, 0 }, 0, { { 0, 0, "" } } };
        HandsGrant bad2 = { 1, { 0, HANDS_L_SAFE, HANDS_L_APPROVE }, 0, { 0, 0 }, 0, { { 0, 0, "" } } }, same2 = { 1, { HANDS_L_READONLY, HANDS_L_SAFE, HANDS_L_APPROVE }, 0, { 0, 0 }, 0, { { 0, 0, "" } } };
        CHECK(handsgrant_lower(&up) == -1 && handsgrant_lower(&bad2) == -1 && handsgrant_get()->level[HANDS_K_CLAUDE] == HANDS_L_SAFE, "a raise is refused");
        CHECK(handsgrant_lower(&same2) == 0, "nothing to lower");
        CHECK(handsgrant_lower(&down) == 1 && handsgrant_get()->level[HANDS_K_CLAUDE] == HANDS_L_READONLY && handsgrant_get()->on && handsgrant_token_ok(token), "lowered at once, the token kept");
        handsgrant_init(&grant_host);
        CHECK(handsgrant_get()->level[HANDS_K_CLAUDE] == HANDS_L_READONLY && handsgrant_token_ok(token), "and it is what the file holds");
        HandsGrant lower_back = { 1, { HANDS_L_READONLY, HANDS_L_SAFE, HANDS_L_APPROVE }, 0, { 0, 0 }, 0, { { 0, 0, "" } } };
        CHECK(handsgrant_ask(&lower_back) == 0 && handsgrant_verified(handsgrant_gen()) == 1, "(back to where the tests after expect it, with the password)");
    }
    /* off: the token is deleted and no longer the one */
    HandsGrant off = { 0, { HANDS_L_READONLY, HANDS_L_SAFE, HANDS_L_APPROVE }, 0, { 0, 0 }, 0, { { 0, 0, "" } } };
    CHECK(handsgrant_ask(&off) == 0 && handsgrant_get()->on, "turning it off waits for the password too");
    CHECK(handsgrant_verified(handsgrant_gen()) == 1 && !handsgrant_get()->on && grant_changed && !grant_seen.on, "off");
    CHECK(access(p, F_OK) != 0 && !handsgrant_token_ok(token) && mcp_token_read(grant_home, t2, sizeof t2) == -1, "the token is gone and no longer valid");
    handsgrant_init(&grant_host);
    CHECK(!handsgrant_get()->on && !handsgrant_token_ok(token), "off outlives the session as well");
    {
        HandsGrant on2 = { 1, { HANDS_L_READONLY, HANDS_L_READONLY, HANDS_L_READONLY }, 0, { 0, 0 }, 0, { { 0, 0, "" } } };
        CHECK(handsgrant_lower(&on2) == -1 && !handsgrant_get()->on, "without a password nothing turns it on");
    }
    /* on again: a new token, never the old one */
    CHECK(handsgrant_ask(&want) == 0 && handsgrant_verified(handsgrant_gen()) == 1 && mcp_token_read(grant_home, t2, sizeof t2) == 0 && strcmp(t2, token) && handsgrant_token_ok(t2) && !handsgrant_token_ok(token),
          "turned on again: a new token");

    /* who is on the other end */
    char tty[16];
    handsgrant_tty_name((136 << 8) | 3, tty, sizeof tty);
    CHECK(!strcmp(tty, "pts/3"), "pts/3: %s", tty);
    handsgrant_tty_name((4 << 8) | 2, tty, sizeof tty);
    CHECK(!strcmp(tty, "tty2"), "tty2: %s", tty);
    handsgrant_tty_name(0, tty, sizeof tty);
    CHECK(!tty[0], "no terminal");
    {
        char proc[96], d[160], f[200];
        snprintf(proc, sizeof proc, "%s/proc", grant_home);
        mkdir(proc, 0700);
        snprintf(d, sizeof d, "%s/123", proc); mkdir(d, 0700);
        snprintf(d, sizeof d, "%s/77", proc); mkdir(d, 0700);
        snprintf(f, sizeof f, "%s/123/stat", proc);
        int fd = open(f, O_WRONLY | O_CREAT, 0600);
        const char *stat_line = "123 (a (weird) name) S 77 123 123 34819 123 4194304 1 0\n";
        if (fd >= 0) { if (write(fd, stat_line, strlen(stat_line)) < 0) fails++; close(fd); }
        snprintf(f, sizeof f, "%s/123/exe", proc);
        CHECK(!symlink("/usr/bin/lordos-mcp", f), "exe link");
        snprintf(f, sizeof f, "%s/77/exe", proc);
        CHECK(!symlink("/home/someone/my secret prog$\"x", f), "parent exe link");
        HandsPeer peer;
        CHECK(!handsgrant_peer(proc, 123, &peer) && !strcmp(peer.program, "lordos-mcp") && !strcmp(peer.parent, "my_secret_prog__x") && !strcmp(peer.tty, "pts/3"),
              "the peer: %s / %s / %s", peer.program, peer.parent, peer.tty);
        char line[HANDS_VIA_MAX];
        handsgrant_peer_line(&peer, line, sizeof line);
        CHECK(!strcmp(line, "program=lordos-mcp parent=my_secret_prog__x tty=pts/3") && !strstr(line, "someone"), "its line holds base names only: %s", line);
        CHECK(handsgrant_peer(proc, 999, &peer) == -1 && handsgrant_peer(proc, 0, &peer) == -1, "no such process");
    }
    {   /* the peer's file against the installed lordos-mcp, by device and inode */
        char proc[96], bin[96], f[220], g[220], self[160];
        snprintf(proc, sizeof proc, "%s/proc", grant_home);
        snprintf(bin, sizeof bin, "%s/bin", grant_home);
        mkdir(bin, 0700);
        snprintf(self, sizeof self, "%s/lord-server", bin);
        snprintf(f, sizeof f, "%s/lordos-mcp", bin);
        int fd = open(f, O_WRONLY | O_CREAT, 0700);
        if (fd >= 0) { if (write(fd, "mcp", 3) < 0) fails++; close(fd); }
        snprintf(g, sizeof g, "%s/other", grant_home); mkdir(g, 0700);
        snprintf(g, sizeof g, "%s/other/lordos-mcp", grant_home);
        fd = open(g, O_WRONLY | O_CREAT, 0700);
        if (fd >= 0) { if (write(fd, "mcp", 3) < 0) fails++; close(fd); }
        char l[220];
        snprintf(l, sizeof l, "%s/200", proc); mkdir(l, 0700);
        snprintf(l, sizeof l, "%s/200/exe", proc); CHECK(!symlink(f, l), "exe of the installed file");
        snprintf(l, sizeof l, "%s/201", proc); mkdir(l, 0700);
        snprintf(l, sizeof l, "%s/201/exe", proc); CHECK(!symlink(g, l), "exe of a copy with the same name");
        snprintf(l, sizeof l, "%s/202", proc); mkdir(l, 0700);
        snprintf(l, sizeof l, "%s/202/exe", proc); CHECK(!symlink("/nonexistent/lordos-mcp", l), "exe of a file that is gone");
        CHECK(handsgrant_program_ok(proc, 200, self) == 1, "the installed lordos-mcp, by inode");
        CHECK(!handsgrant_program_ok(proc, 201, self), "a copy elsewhere with the same name and bytes isn't it");
        CHECK(!handsgrant_program_ok(proc, 202, self) && !handsgrant_program_ok(proc, 999, self) && !handsgrant_program_ok(proc, 0, self), "a file that is gone, no such process");
        CHECK(!handsgrant_program_ok(proc, 200, "/nonexistent/lord-server") && !handsgrant_program_ok(proc, 200, "lord-server"), "no installed file to compare with");
    }
    /* the kind: from the parent's program lord-server read, the whole base name, never the name on the wire */
    {
        HandsPeer pp;
        memset(&pp, 0, sizeof pp);
        snprintf(pp.parent, sizeof pp.parent, "claude");
        CHECK(handsgrant_kind(&pp) == HANDS_K_CLAUDE, "started by a program named claude");
        static const char *const not[] = { "claude2", "Claude", "my-claude", "claude.sh", "alma", "bash", "" };
        for (size_t i = 0; i < sizeof not / sizeof not[0]; i++) { snprintf(pp.parent, sizeof pp.parent, "%s", not[i]); CHECK(handsgrant_kind(&pp) == HANDS_K_OTHER, "parent %s: other", not[i]); }
        CHECK(handsgrant_kind(NULL) == HANDS_K_OTHER, "nobody known: other");
        CHECK(hands_kind_of("Claude Code") == HANDS_K_CLAUDE && hands_kind_of("not claude at all") == HANDS_K_OTHER && hands_kind_of("almax") == HANDS_K_OTHER, "a name matches whole or not at all");
    }

    /* Hello2's arguments */
    HandsReq r;
    CHECK(hello2_parse("Claude Code", t2, &r) == 0 && r.call == HANDS_C_HELLO && !strcmp(r.window, t2), "Hello2 with a token");
    CHECK(hello2_parse("Claude Code", "", &r) == 0 && !r.window[0], "Hello2 with none");
    CHECK(hello2_parse("Claude Code", "abcd", &r) == -1, "a token of another length");
    {
        char up[65];
        snprintf(up, sizeof up, "%s", t2);
        up[0] = 'G';
        CHECK(hello2_parse("Claude Code", up, &r) == -1, "a token that isn't lowercase hex");
    }

    /* the policy: the token lets a connection in with no prompt, and only it gives a name its kind */
    hands_init(&host);
    hands_lost();                               /* the connections of the tests before */
    hands_unhold();                             /* and their Stop */
    hands_serve(1, NULL, 0);
    audit_all[0] = 0;
    CHECK(hands_hello_token(":8.1", "Claude Code", "/usr/bin/lordos-mcp", 1, HANDS_K_CLAUDE, "program=lordos-mcp parent=claude tty=pts/3", "/usr/bin/claude") == HANDS_OK, "with the token: granted, nobody asked");
    {
        char *stj = hands_status_json();
        CHECK(stj && strstr(stj, "\"kind\":\"claude\"") && strstr(stj, "\"token\":true") && strstr(stj, "\"via\":\"program=lordos-mcp parent=claude tty=pts/3\""), "its row: %s", stj ? stj : "");
        free(stj);
    }
    CHECK(strstr(audit_all, "claude connect token program=lordos-mcp parent=claude tty=pts/3"), "the connection is in the person's log: %s", audit_all);
    {
        char *stj = hands_status_json();
        CHECK(stj && strstr(stj, "\"parent\":\"/usr/bin/claude\""), "the parent's whole path is in its row for the person: %s", stj ? stj : "");
        free(stj);
    }
    /* the name on the wire picks nothing: the token with a parent that isn't claude is other; a tool that calls itself
     * anything, started by claude, is claude; nothing gives alma by its name */
    clock_ms += 5000;
    CHECK(hands_hello_token(":8.30", "Claude Code", "/usr/bin/lordos-mcp", 1, HANDS_K_OTHER, "program=lordos-mcp parent=bash tty=pts/1", "/usr/bin/bash") == HANDS_OK, "token, started by bash");
    CHECK(hands_hello_token(":8.31", "some tool", "/usr/bin/lordos-mcp", 1, HANDS_K_CLAUDE, "program=lordos-mcp parent=claude tty=pts/1", "/usr/bin/claude") == HANDS_OK, "token, started by claude");
    CHECK(hands_hello_token(":8.32", "Alma", "/usr/bin/lordos-mcp", 1, HANDS_K_OTHER, "", "") == HANDS_OK, "token, calls itself Alma");
    {
        char *stj = hands_status_json();
        const char *a = stj ? strstr(stj, "\"bus\":\":8.30\"") : NULL, *b = stj ? strstr(stj, "\"bus\":\":8.31\"") : NULL, *c2 = stj ? strstr(stj, "\"bus\":\":8.32\"") : NULL;
        CHECK(a && !strncmp(strstr(a, "\"kind\":"), "\"kind\":\"other\"", 14), "\"Claude Code\" started by bash is other");
        CHECK(b && !strncmp(strstr(b, "\"kind\":"), "\"kind\":\"claude\"", 15), "a tool started by claude is claude");
        CHECK(c2 && !strncmp(strstr(c2, "\"kind\":"), "\"kind\":\"other\"", 14), "calling itself Alma gives nothing");
        free(stj);
    }
    hands_gone(":8.30"); hands_gone(":8.31"); hands_gone(":8.32");
    HandsReq rd = { .call = HANDS_C_READ };
    int why = 0;
    CHECK(call(":8.1", &rd, &why) == HANDS_OK, "and it acts");
    CHECK(hands_hello_token(":8.2", "Claude Code", "/tmp/evil", 0, HANDS_K_CLAUDE, "program=evil parent=bash tty=-", "/usr/bin/bash") == HANDS_E_ASKING, "the same name without the token asks the person");
    {
        char *stj = hands_status_json();
        const char *row = stj ? strstr(stj, "\"bus\":\":8.2\"") : NULL;
        CHECK(row && strstr(row, "\"kind\":\"other\"") && strstr(row, "\"token\":false"), "and is of the kind other whatever it calls itself: %s", row ? row : "");
        free(stj);
    }
    CHECK(!strstr(audit_all, "connect prompt"), "a connection nobody allowed isn't in the log: %s", audit_all);
    CHECK(call(":8.2", &rd, &why) == HANDS_E_ASKING, "nothing before the person's answer");
    hands_answer(":8.2", 1);
    CHECK(strstr(audit_all, "other connect prompt program=evil parent=bash tty=-"), "the person's yes is logged with who it was: %s", audit_all);
    clock_ms += 5000;
    CHECK(hands_hello(":8.3", "Alma", "") == HANDS_E_ASKING, "plain Hello is as before");
    /* Stop stays a kill switch: the token lets nobody back in silently */
    CHECK(!hands_hold(), "nothing held while agents run");
    hands_stop("stop");
    CHECK(hands_hello_token(":8.1", "Claude Code", "/usr/bin/lordos-mcp", 1, HANDS_K_CLAUDE, "", "/usr/bin/claude") == HANDS_E_STOPPED, "Stop stops a token's connection too");
    clock_ms += 5000;
    CHECK(hands_hold() && hands_hello_token(":8.5", "Claude Code", "/usr/bin/lordos-mcp", 1, HANDS_K_CLAUDE, "", "/usr/bin/claude") == HANDS_E_ASKING, "after Stop a new connection with a valid token asks the person");
    {
        char *stj = hands_status_json();
        const char *row = stj ? strstr(stj, "\"bus\":\":8.5\"") : NULL;
        CHECK(stj && strstr(stj, "\"hold\":true") && row && strstr(row, "\"kind\":\"other\"") && strstr(row, "\"token\":false"), "held, and that connection is other without a token: %s", stj ? stj : "");
        free(stj);
    }
    hands_hold_unlocked();
    CHECK(hands_hold(), "the password on the login screen doesn't undo a Stop");
    CHECK(hands_unhold() == 0 && !hands_hold() && hands_unhold() == -1, "the person's Turn back on");
    CHECK(strstr(audit_all, "person hands resumed") && strstr(rec_last, "\"type\":\"person\",\"agent\":\"person\",\"what\":\"resumed\""), "the person's Resume is in the log and the trail, once: %s", rec_last);
    clock_ms += 5000;
    CHECK(hands_hello_token(":8.6", "Claude Code", "/usr/bin/lordos-mcp", 1, HANDS_K_CLAUDE, "", "/usr/bin/claude") == HANDS_OK, "resumed: the token is taken again");
    /* (2026-12-04) Resume is the way back for the agent that was stopped too: its connection is forgotten, so its next
     * Hello is a new connection's (the token checked again); one that had no token asks the person again. On record. */
    clock_ms += 5000;
    /* (QA ws224, F1) until it says Hello again the door knows nothing of it and answers Denied, though nobody denied
     * anything: lordos-mcp takes exactly that answer on a connection that had been let in as "forgotten", says Hello and
     * makes the call once more (mcp_forgotten), so the agent is never told "The person denied access" for a Resume */
    CHECK(call(":8.1", &rd, &why) == HANDS_E_DENIED && mcp_forgotten(hands_err_name(HANDS_E_DENIED), "Read", 1) == 1,
          "resumed: the forgotten connection's call is Denied at the door, which lordos-mcp answers with a new Hello");
    CHECK(hands_hello_token(":8.1", "Claude Code", "/usr/bin/lordos-mcp", 1, HANDS_K_CLAUDE, "", "/usr/bin/claude") == HANDS_OK && call(":8.1", &rd, &why) == HANDS_OK,
          "resumed: the connection Stop ended comes back with its token, and acts");
    clock_ms += 5000;
    CHECK(hands_hello_token(":8.2", "Claude Code", "/tmp/evil", 0, HANDS_K_CLAUDE, "program=evil parent=bash tty=-", "/usr/bin/bash") == HANDS_E_ASKING && call(":8.2", &rd, &why) == HANDS_E_ASKING,
          "resumed: a stopped connection without the token asks the person again");
    /* the banner's two sizes: whole while an agent calls, folded after HANDS_IDLE_MS of silence; a call tells the shell
     * before it is served; Status is no call of the agent's */
    {
        clock_ms += 5000;
        CHECK(call(":8.1", &rd, &why) == HANDS_OK, "a call");
        char *j = hands_status_json();
        CHECK(j && strstr(j, "\"idle\":false"), "an agent that just called: not idle: %s", j ? j : "");
        free(j);
        CHECK(hands_timeout() >= 0 && hands_timeout() <= HANDS_IDLE_MS, "the loop wakes for the fold (%.0f)", hands_timeout());
        clock_ms += HANDS_IDLE_MS - 2000;      /* (the helper's call already moved the clock a second on) */
        hands_tick();
        j = hands_status_json();
        CHECK(j && strstr(j, "\"idle\":false"), "not idle before its time: %s", j ? j : "");
        free(j);
        clock_ms += 1001;
        last_clients[0] = 0;
        hands_tick();
        hands_tick();
        CHECK(strstr(last_clients, "\"idle\":true"), "silent for HANDS_IDLE_MS: the shell is told idle: %s", last_clients);
        HandsReq sq = { .call = HANDS_C_STATUS };
        last_clients[0] = 0;
        CHECK(call(":8.1", &sq, &why) == HANDS_OK && !last_clients[0], "Status (lordos-mcp's own poll) wakes nothing");
        j = hands_status_json();
        CHECK(j && strstr(j, "\"idle\":true"), "still idle: %s", j ? j : "");
        free(j);
        last_clients[0] = 0;
        CHECK(call(":8.1", &rd, &why) == HANDS_OK && strstr(last_clients, "\"idle\":false"), "a read ends the idle time, and the shell is told: %s", last_clients);
        clock_ms += HANDS_IDLE_MS + 1;
        hands_tick();
        j = hands_status_json();
        CHECK(j && strstr(j, "\"idle\":true"), "idle again: %s", j ? j : "");
        free(j);
    }
    hands_lost();
    hands_away();
    clock_ms += 5000;
    CHECK(hands_hold() && hands_hello_token(":8.7", "Claude Code", "/usr/bin/lordos-mcp", 1, HANDS_K_CLAUDE, "", "/usr/bin/claude") == HANDS_E_ASKING, "the screen locked: the token asks too");
    hands_hold_unlocked();
    clock_ms += 5000;
    { int hh = hands_hold(), rr = hands_hello_token(":8.8", "Claude Code", "/usr/bin/lordos-mcp", 1, HANDS_K_CLAUDE, "", "/usr/bin/claude"); CHECK(!hh && rr == HANDS_OK, "unlocked with the password: the token is taken again (hold %d, rc %d)", hh, rr); }
    hands_lost();
    hands_panic();
    hands_hold_unlocked();
    CHECK(hands_hold(), "the panic key holds, and a lock's unlock doesn't undo it");
    hands_serve(1, NULL, 0);
    clock_ms += 5000;
    CHECK(hands_hello_token(":8.9", "Claude Code", "/usr/bin/lordos-mcp", 1, HANDS_K_CLAUDE, "", "/usr/bin/claude") == HANDS_E_ASKING, "serving again alone doesn't lift it");
    hands_answer(":8.9", 1);
    CHECK(!hands_hold(), "the person's Allow on a prompt ends the hold");
    hands_lost();
    CHECK(hands_native_guard("hands.unhold") == HANDS_G_REFUSE, "Turn back on is the person's only");
    hands_stop("stop");
    hands_serve(0, NULL, 0);
    CHECK(hands_hello_token(":8.4", "Claude Code", "/usr/bin/lordos-mcp", 1, HANDS_K_CLAUDE, "", "/usr/bin/claude") == HANDS_E_OFF, "paused for the session: the token opens nothing");
    CHECK(hands_native_guard("hands.confirm") == HANDS_G_REFUSE, "asking for a change of the grant is the person's only");
    CHECK(hands_native_guard("hands.confirmCancel") == HANDS_G_NONE, "forgetting one is never refused");
}

/* ---- events (step 4 of the Hands plan): the ring, Hands' own producers, the Events call ---- */
static double ev_ms = 5000;
static double ev_clock(void) { return ev_ms; }
static char *events_of(const char *bus, unsigned long long after, int max, int *rc_out) {
    HandsReq r = { .call = HANDS_C_EVENTS, .after = after, .amount = max };
    char *out = NULL;
    uint8_t *png = NULL;
    size_t n = 0;
    int why = 0, rc = hands_call(bus, &r, &out, &png, &n, &why);
    free(png);
    clock_ms += 1000;
    if (rc_out) *rc_out = rc;
    return out;
}
static int count_of(const char *hay, const char *needle) {
    int n = 0;
    for (const char *p = hay; p && (p = strstr(p, needle)); p += strlen(needle)) n++;
    return n;
}
/* the grant file's format step (2026-12-03): version 2 holds "Let Alma use this computer"; a version 1 file keeps
 * working, strictly in its own form, and reads as "off" for Alma; the person's stored ceiling for Alma is never changed */
static void grant_format_step(void) {
    snprintf(grant_home, sizeof grant_home, "/tmp/hands-grant-XXXXXX");
    CHECK(mkdtemp(grant_home) != NULL, "a home for the grant");
    char dir[160], gp[200], buf[400] = "";
    snprintf(dir, sizeof dir, "%s/.local", grant_home); mkdir(dir, 0700);
    snprintf(dir, sizeof dir, "%s/.local/state", grant_home); mkdir(dir, 0700);
    snprintf(dir, sizeof dir, "%s/.local/state/lordos", grant_home); mkdir(dir, 0700);
    snprintf(dir, sizeof dir, "%s" HANDSGRANT_DIR, grant_home); mkdir(dir, 0700);
    grant_can_lock = 1;
    /* an old file, as 0.8.9.6.3 wrote it, with a token's digest (the digest of 64 zeros' text is not needed: any 64 hex) */
    static const char v1[] = "lordos-hands-grant 1\non=1\nother=safe\nclaude=full\nalma=approve\ntoken=aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\n";
    grant_file("grant", v1);
    handsgrant_init(&grant_host);
    const HandsGrant *g = handsgrant_get();
    CHECK(g->on && g->level[HANDS_K_OTHER] == HANDS_L_SAFE && g->level[HANDS_K_CLAUDE] == HANDS_L_FULL, "a version 1 grant still works: on, its ceilings");
    CHECK(g->level[HANDS_K_ALMA] == HANDS_L_APPROVE, "the ceiling stored for Alma is kept as the person had it (never changed silently)");
    CHECK(!g->alma, "and it reads as off for Let Alma use this computer");
    /* a version 1 file is taken only in its own strict form */
    grant_file("grant", "lordos-hands-grant 1\non=1\nother=safe\nclaude=full\nalma=approve\ntoken=aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\n\n");
    handsgrant_reload();
    CHECK(!handsgrant_get()->on, "version 1 with a blank line more: off");
    grant_file("grant", "lordos-hands-grant 1\non=1\nother=safe\nclaude=full\nalma=approve\nalma-use=1\ntoken=aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\n");
    handsgrant_reload();
    CHECK(!handsgrant_get()->on && !handsgrant_get()->alma, "a version 1 header with version 2's line: neither form, off");
    grant_file("grant", v1);
    unsigned gen0 = handsgrant_applied();
    handsgrant_reload();
    CHECK(handsgrant_get()->on && handsgrant_applied() != gen0, "the old file again: on; the grant's generation moved");
    /* the person turns the switch on: confirmed like a ceiling, written as version 3 */
    HandsGrant same = *handsgrant_get();
    CHECK(handsgrant_ask(&same) == -3, "the same grant: nothing would change");
    HandsGrant want = same;
    want.alma = 1;
    CHECK(handsgrant_ask(&want) == 0 && !handsgrant_get()->alma, "turning the switch on waits for the password");
    HandsGrant w;
    CHECK(handsgrant_pending(&w, NULL) == 1 && w.alma == 1, "the change that waits says so");
    unsigned gen1 = handsgrant_applied();
    CHECK(handsgrant_verified(handsgrant_gen()) == 1 && handsgrant_get()->alma && handsgrant_get()->level[HANDS_K_ALMA] == HANDS_L_APPROVE && handsgrant_applied() != gen1,
          "confirmed: on, the ceiling untouched, a new generation");
    snprintf(gp, sizeof gp, "%s" HANDSGRANT_DIR "/grant", grant_home);
    int fd = open(gp, O_RDONLY);
    if (fd >= 0) { ssize_t r = read(fd, buf, sizeof buf - 1); if (r > 0) buf[r] = 0; close(fd); }
    CHECK(!strncmp(buf, "lordos-hands-grant 3\non=1\nother=safe\nclaude=full\nalma=approve\nalma-use=1\nandroid-other=0\nandroid-claude=0\ntoken=aaaa", 113), "written again as version 3: %s", buf);
    handsgrant_init(&grant_host);
    CHECK(handsgrant_get()->on && handsgrant_get()->alma, "and read back in a new session");
    /* an account without a password: the switch may only go off */
    HandsGrant up = *handsgrant_get(), down = *handsgrant_get();
    down.alma = 0;
    CHECK(handsgrant_lower(&down) == 1 && !handsgrant_get()->alma, "lowering turns it off at once");
    up.alma = 1;
    CHECK(handsgrant_lower(&up) == -1 && !handsgrant_get()->alma, "and never on");
    grant_can_lock = 0;
}

/* a step of Alma's from its words, as lord.hands.almaStep makes it: 0 parsed */
static int alma_step(HandsAlmaStep *s, const char *tool, const char *k1, const char *v1, const char *k2, const char *v2, const char *why) {
    const char *keys[2] = { k1, k2 }, *vals[2] = { v1, v2 };
    return hands_alma_parse(tool, keys, vals, k2 ? 2 : k1 ? 1 : 0, why, s);
}
/* the status's "alma" object as text, and a number of it */
static char alma_st[2048];
static const char *alma_status_now(void) {
    char *j = hands_status_json();
    const char *a = j ? strstr(j, "\"alma\":{") : NULL;
    snprintf(alma_st, sizeof alma_st, "%s", a ? a : "");
    free(j);
    return alma_st;
}
static int alma_num(const char *after, const char *key) {
    const char *a = strstr(alma_status_now(), after), *k = a ? strstr(a, key) : NULL;
    return k ? atoi(k + strlen(key)) : -1;
}
/* queue a step and let hands_tick run it: its result's kind word ("" ok), or the refusal at the door ("!busy"…) */
static const char *alma_do(const HandsAlmaStep *s) {
    static char kind[48];
    int id = 0, why = 0, rc = hands_alma_step(s, &id, &why);
    if (rc) { snprintf(kind, sizeof kind, "!%s", hands_refusal_kind(rc, why)); return kind; }
    for (int i = 0; i < 400; i++) {
        hands_tick();
        clock_ms += 25;
        const char *st = alma_status_now(), *r = strstr(st, "\"result\":{\"id\":");
        if (r && atoi(r + 15) == id) {
            const char *k = strstr(r, "\"kind\":\"");
            size_t n = k ? strcspn(k + 8, "\"") : 0;
            snprintf(kind, sizeof kind, "%.*s", (int)n, k ? k + 8 : "");
            clock_ms += 1000;
            return kind;
        }
    }
    return "!never";
}
static void alma_client(void) {
    hands_init(&host);
    hands_motion(HANDS_MODE_MACHINE, 0);
    hands_on_done(on_done);
    hands_qa(0);
    hands_serve(0, NULL, 0);
    hands_unhold();
    hands_alma_use(0, 1);
    place_why = node_why = keys_why = focus_secure = dialog_open = focus_terminal = tgt_terminal = tgt_termact = tgt_code = app_ref = ref_secure = 0;
    same = 1;
    memset(flags_of, 0, sizeof flags_of);
    snprintf(tgt_app, sizeof tgt_app, "notes"); snprintf(tgt_role, sizeof tgt_role, "button"); snprintf(tgt_name, sizeof tgt_name, "New Note");
    snprintf(tgt_label, sizeof tgt_label, "New Note"); snprintf(tgt_title, sizeof tgt_title, "Notes");
    clock_ms += 60000;
    int why = 0, id = 0;
    HandsAlmaStep s, look, click;
    const char *order = "Make a new note", *other = "Open Settings";

    /* ---- the closed shapes, checked in C whatever JavaScript checked ---- */
    CHECK(hands_alma_tool("windows") == HANDS_AT_WINDOWS && hands_alma_tool("open_app") == HANDS_AT_OPENAPP && !hands_alma_tool("done") && !hands_alma_tool("screenshot") &&
          !hands_alma_tool("key") && !hands_alma_tool("") && !hands_alma_tool(NULL), "eight tool words, no other (done is not a call)");
    CHECK(hands_alma_tool_call(HANDS_AT_CLICK) == HANDS_C_POINTER && hands_alma_tool_call(HANDS_AT_READ) == HANDS_C_READ && hands_alma_tool_call(0) == -1, "each is one Hands call");
    CHECK(!alma_step(&look, "windows", NULL, NULL, NULL, NULL, NULL) && !alma_step(&s, "read_window", "window", "", NULL, NULL, "see") &&
          !alma_step(&s, "find", "window", "notes", "query", "New Note", NULL) && !alma_step(&s, "events", NULL, NULL, NULL, NULL, ""), "the looks");
    CHECK(!alma_step(&click, "click", "ref", "ref_7", NULL, NULL, "make the note") && !alma_step(&s, "type", "text", "hello", NULL, NULL, "w") &&
          !alma_step(&s, "set_value", "value", "x", "ref", "ref_123456", "w") && !alma_step(&s, "open_app", "app", "notes", NULL, NULL, "w"), "the acts");
    CHECK(alma_step(&s, "click", "ref", "ref_7", NULL, NULL, NULL) && alma_step(&s, "click", "ref", "ref_7", NULL, NULL, "") && alma_step(&s, "open_app", "app", "notes", NULL, NULL, NULL),
          "an act without its reason is not a step");
    CHECK(alma_step(&s, "click", "ref", "ref_1234567", NULL, NULL, "w") && alma_step(&s, "click", "ref", "", NULL, NULL, "w") && alma_step(&s, "click", "ref", "7", NULL, NULL, "w") &&
          alma_step(&s, "click", "x", "3", NULL, NULL, "w") && alma_step(&s, "click", "ref", "ref_7", "x", "3", "w") && alma_step(&s, "click", NULL, NULL, NULL, NULL, "w") &&
          alma_step(&s, "click", "ref", "ref_7", "ref", "ref_8", "w"), "a ref that is not one, a point, a key too many, one missing, one twice");
    CHECK(alma_step(&s, "type", "text", "", NULL, NULL, "w") && alma_step(&s, "type", "text", "a\nb", NULL, NULL, "w") && alma_step(&s, "type", "text", " a", NULL, NULL, "w") &&
          alma_step(&s, "type", "text", "a\xe2\x80\xae" "b", NULL, NULL, "w") && alma_step(&s, "type", "text", "a\x1b[2J", NULL, NULL, "w"), "text: one clean line, no break, no control or direction character");
    {
        char longt[200], longw[260];
        memset(longt, 'a', 161); longt[161] = 0;
        memset(longw, 'b', 201); longw[201] = 0;
        CHECK(alma_step(&s, "type", "text", longt, NULL, NULL, "w") && alma_step(&s, "type", "text", "ok", NULL, NULL, longw) && alma_step(&s, "type", "text", "ok", NULL, NULL, "a\nb"),
              "a text over 160 bytes, a reason over 200 or of two lines");
        longt[160] = 0; longw[200] = 0;
        CHECK(!alma_step(&s, "type", "text", longt, NULL, NULL, longw), "exactly at the limits is taken");
    }
    CHECK(alma_step(&s, "open_app", "app", "Notes", NULL, NULL, "w") && alma_step(&s, "open_app", "app", "../x", NULL, NULL, "w") && alma_step(&s, "open_app", "app", "/usr/bin/sh", NULL, NULL, "w") &&
          alma_step(&s, "open_app", "app", "-x", NULL, NULL, "w") && alma_step(&s, "read_window", "window", "a b", NULL, NULL, NULL) && alma_step(&s, "read_window", "window", "a/b", NULL, NULL, NULL),
          "an app or a window id outside its alphabet");

    /* ---- off, the switch, the person's own input ---- */
    hands_person_press();
    CHECK(hands_alma_order(order, strlen(order), &why) == HANDS_E_OFF, "Hands off: no order");
    hands_serve(1, NULL, 0);
    hands_levels(HANDS_L_APPROVE, HANDS_L_APPROVE, HANDS_L_APPROVE);
    hands_person_press();
    CHECK(hands_alma_order(order, strlen(order), &why) == HANDS_E_DENIED && !strstr(alma_status_now(), "\"order\":true"), "the switch is off: Alma is not let in");
    CHECK(hands_alma_step(&look, &id, &why) == HANDS_E_DENIED, "nor any step");
    hands_alma_use(1, 1);
    CHECK(strstr(alma_status_now(), "\"use\":true,\"level\":\"approve\",\"order\":false"), "the switch on: %s", alma_st);
    CHECK(hands_alma_step(&look, &id, &why) == HANDS_E_DENIED, "no order of the person's: no step, and no client");
    {
        char *j = hands_status_json();
        CHECK(j && !strstr(j, "\"kind\":\"alma\""), "nothing is the kind alma before an order");
        free(j);
    }
    clock_ms += HANDS_ALMA_PRESS_MS + 1;
    CHECK(hands_alma_order(order, strlen(order), &why) == HANDS_E_REFUSED && why == HANDS_WHY_NEVER, "an order with no fresh click or key of the person's is refused");
    /* (2026-12-04) the order opened by the loop's own first look (hands_alma_begin): the same conditions, no question counted */
    CHECK(hands_alma_begin(order, strlen(order), &why) == HANDS_E_REFUSED && why == HANDS_WHY_NEVER && !strstr(alma_status_now(), "\"order\":true"),
          "nor is it opened by a look with no fresh click or key of the person's");
    {
        hands_person_press();
        CHECK(hands_alma_begin(order, strlen(order), &why) == HANDS_OK && strstr(alma_status_now(), "\"order\":true"), "the person's own press: the order is opened by its first look: %s", alma_st);
        CHECK(hands_alma_step(&look, &id, &why) == HANDS_OK && id > 0, "and that look is taken");
        for (int i = 0; i < 40; i++) { clock_ms += 20; hands_tick(); }
        clock_ms += HANDS_ALMA_PRESS_MS + 1;
        int ok = 1;
        for (int i = 0; i < HANDS_ALMA_ASKS + 5 && ok; i++) ok = hands_alma_begin(order, strlen(order), &why) == HANDS_OK;
        CHECK(ok && strstr(alma_status_now(), "\"order\":true"), "the same order's later looks go on, and count as no question to the model");
        CHECK(hands_alma_begin("another order", 13, &why) == HANDS_E_REFUSED && why == HANDS_WHY_NEVER, "another order's text without the person's press opens nothing");
        CHECK(hands_alma_begin("", 0, &why) == HANDS_E_ARGS && hands_alma_begin("a\x01", 2, &why) == HANDS_E_ARGS, "an empty order, a control byte");
        clock_ms += HANDS_ALMA_LINGER_MS + 100;     /* nothing of it runs or waits: Alma leaves, as after any order */
        hands_tick();
        CHECK(!strstr(alma_status_now(), "\"order\":true"), "and the order ends when nothing of it is running");
    }
    {
        /* an agent's input came last: never Alma's order */
        hands_hello(":9.1", "Claude Code", "/usr/bin/claude");
        hands_answer(":9.1", 1);
        clock_ms += HANDS_YIELD_MS + 10;
        HandsReq r;
        memset(&r, 0, sizeof r);
        r.call = HANDS_C_POINTER; r.action = HANDS_P_LEFT; r.x = 100; r.y = 100; r.x2 = r.y2 = -1;
        hands_person_press();
        CHECK(call(":9.1", &r, &why) == HANDS_OK, "another agent clicks");
        CHECK(hands_alma_order(order, strlen(order), &why) == HANDS_E_REFUSED && why == HANDS_WHY_NEVER, "after an agent's input the order is not the person's: refused");
        hands_gone(":9.1");
    }
    CHECK(hands_alma_order("", 0, &why) == HANDS_E_ARGS && hands_alma_order("a\x01", 2, &why) == HANDS_E_ARGS, "an empty order, a control character");
    {
        char big[HANDS_ALMA_ORDER_CHARS + 8];
        memset(big, 'a', HANDS_ALMA_ORDER_CHARS + 1); big[HANDS_ALMA_ORDER_CHARS + 1] = 0;
        hands_person_press();
        CHECK(hands_alma_order(big, strlen(big), &why) == HANDS_E_ARGS, "an order over 1,000 characters");
    }

    /* ---- the client: created for the person's order, shown, at the lower of the ceiling and approve ---- */
    rec_all[0] = audit_all[0] = 0;
    hands_audit_inputs(0);
    hands_person_press();
    CHECK(hands_alma_order(order, strlen(order), &why) == HANDS_OK, "the person's order: Alma's client");
    {
        char *j = hands_status_json();
        CHECK(j && strstr(j, "\"bus\":\"alma\",\"name\":\"Alma\",\"exe\":\"\",\"kind\":\"alma\",\"state\":\"granted\"") && strstr(j, "\"level\":\"approve\",\"token\":false"),
              "it counts as a client (the banner shows it): %s", j ? j : "");
        free(j);
    }
    CHECK(hands_active(), "a client is active");
    CHECK(strstr(rec_all, "\"type\":\"connect\"") && strstr(rec_all, "\"agent\":\"alma\",\"agent_name\":\"Alma\",\"level\":\"approve\",\"what\":\"order\"") &&
          strstr(rec_all, "\"input\":{\"kind\":\"message\",\"len\":15}") && !strstr(rec_all, "Make a new note"),
          "the trail: agent alma, the order's length and not its text: %s", rec_all);
    CHECK(hands_hello("alma", "Alma", "") == HANDS_E_ARGS && hands_hello_token("alma", "x", "", 1, HANDS_K_ALMA, "", "") == HANDS_E_ARGS, "no connection can take the reserved id");
    hands_levels(HANDS_L_APPROVE, HANDS_L_APPROVE, HANDS_L_FULL);
    CHECK(strstr(alma_status_now(), "\"level\":\"approve\""), "a ceiling of full is still approve for Alma: %s", alma_st);
    hands_levels(HANDS_L_APPROVE, HANDS_L_APPROVE, HANDS_L_APPROVE);

    /* ---- a look runs without a card; one step at a time ---- */
    rec_all[0] = 0;
    CHECK(!strcmp(alma_do(&look), ""), "a look runs by itself: %s", alma_st);
    {
        char *o = hands_alma_out(alma_num("\"result\":", "\"id\":"));
        CHECK(o && !strcmp(o, "[]"), "its answer is kept for the shell: %s", o ? o : "(none)");
        free(o);
    }
    CHECK(strstr(rec_all, "\"agent\":\"alma\"") && strstr(rec_all, "\"call\":\"windows\"") && !strstr(alma_st, "\"card\":{"), "its record is Alma's, and there is no card");
    CHECK(hands_alma_step(&look, &id, &why) == HANDS_OK && id > 0 && hands_alma_step(&look, NULL, &why) == HANDS_E_BUSY && hands_alma_step(&click, NULL, &why) == HANDS_E_BUSY,
          "a step while another is queued is refused: one at a time");
    hands_tick();
    clock_ms += 1000;

    /* (2026-12-04) the order ended with Alma's question for a detail it lacks (hands_alma_asked: lord-server read it from
     * the model job's own answer): one record of Alma's, a closed word and the order's number, nothing of the question */
    rec_all[0] = audit_all[0] = 0;
    hands_alma_asked();
    CHECK(strstr(rec_all, "\"type\":\"connect\"") && strstr(rec_all, "\"agent\":\"alma\",\"agent_name\":\"Alma\",\"level\":\"approve\",\"what\":\"asked\"") && strstr(rec_all, "order=") &&
          !strstr(rec_all, "\"input\"") && strstr(audit_all, "alma order asked"), "the trail: the order's end as asked: %s", rec_all);
    rec_all[0] = 0;
    hands_alma_asked();
    CHECK(!rec_all[0], "once for an order");

    /* ---- a write step: looked at, never run, until the person's press ---- */
    buttons = moves = 0;
    rec_all[0] = 0;
    CHECK(!strcmp(alma_do(&click), "approval") && !buttons, "a click without the person's mark is refused as approval, nothing delivered (%d buttons)", buttons);
    CHECK(strstr(alma_st, "\"card\":{") && strstr(alma_st, "\"tool\":\"click\"") && strstr(alma_st, "\"win\":\"mail#2\",\"app\":\"notes\",\"title\":\"Notes\",\"role\":\"button\",\"name\":\"New Note\",\"ref\":\"ref_7\"") &&
          strstr(alma_st, "\"why\":\"make the note\""), "the card is what lord-server read of the target: %s", alma_st);
    CHECK(strstr(rec_all, "\"result\":\"refused\",\"refusal\":\"approval\"") && strstr(rec_all, "\"why\":\"make the note\""), "the trail has the asking, with the model's reason: %s", rec_all);
    CHECK(!strcmp(alma_do(&click), "approval") && !buttons, "asked again without the press: refused again, a new card");
    int card = alma_num("\"card\":", "\"id\":");
    CHECK(card > 0 && hands_alma_approve(card + 1, 1) == -1 && hands_alma_approve(0, 1) == -1, "a card number that is not the card's");
    clock_ms += HANDS_ALMA_PRESS_MS + 1;
    CHECK(hands_alma_approve(card, 1) == -2, "a yes without the person's fresh press is not taken");
    hands_person_press();
    CHECK(hands_alma_approve(card, 1) == 0 && hands_alma_approve(card, 1) == -1, "the person's press marks it, once");
    rec_all[0] = 0;
    CHECK(!strcmp(alma_do(&click), "") && buttons == 2, "the same step now runs (%d button events)", buttons);
    CHECK(strstr(rec_all, "\"agent\":\"alma\"") && strstr(rec_all, "\"action\":\"left_click\"") && strstr(rec_all, "\"approval\":\"yes\",\"result\":\"ok\"") && strstr(rec_all, "\"name\":\"New Note\""),
          "the trail: Alma's click, approved by the person: %s", rec_all);
    buttons = 0;
    CHECK(!strcmp(alma_do(&click), "approval") && !buttons, "the mark was for one run: the same step again asks again (no replay)");

    /* the mark is for that tool and those arguments */
    card = alma_num("\"card\":", "\"id\":");
    hands_person_press();
    CHECK(hands_alma_approve(card, 1) == 0, "approved");
    HandsAlmaStep click8, tstep;
    alma_step(&click8, "click", "ref", "ref_8", NULL, NULL, "make the note");
    CHECK(!strcmp(alma_do(&click8), "approval") && !buttons, "another ref under that mark: refused, and the mark is gone");
    CHECK(!strcmp(alma_do(&click), "approval") && !buttons, "the approved step itself no longer has it");
    /* approved for one window, what is there now is another: the gates refuse it */
    card = alma_num("\"card\":", "\"id\":");
    hands_person_press();
    CHECK(hands_alma_approve(card, 1) == 0, "approved for the button New Note");
    snprintf(tgt_label, sizeof tgt_label, "Delete Note"); snprintf(tgt_name, sizeof tgt_name, "Delete Note");
    CHECK(!strcmp(alma_do(&click), "approval") && !buttons, "the ref now names another control: refused as approval, nothing pressed");
    snprintf(tgt_label, sizeof tgt_label, "New Note"); snprintf(tgt_name, sizeof tgt_name, "New Note");
    /* a mark waits a short time only */
    CHECK(!strcmp(alma_do(&click), "approval"), "asked");
    card = alma_num("\"card\":", "\"id\":");
    hands_person_press();
    CHECK(hands_alma_approve(card, 1) == 0, "approved");
    clock_ms += HANDS_ALMA_MARK_MS + 1;
    CHECK(!strcmp(alma_do(&click), "approval") && !buttons, "a mark not used in time is gone");
    /* a change of the grant drops the card */
    card = alma_num("\"card\":", "\"id\":");
    hands_alma_use(1, 2);
    hands_person_press();
    CHECK(hands_alma_approve(card, 1) == -1, "a card made under another grant can't be approved");
    /* the person's no: a record, no run */
    CHECK(!strcmp(alma_do(&click), "approval"), "asked");
    card = alma_num("\"card\":", "\"id\":");
    rec_all[0] = 0;
    CHECK(hands_alma_approve(card, 0) == 0 && !strstr(alma_status_now(), "\"card\":{") && strstr(rec_all, "\"approval\":\"no\",\"result\":\"refused\""), "Skip: the card is gone, the trail says no: %s", rec_all);
    /* typing into a terminal: the card says it is danger, and Hands' own prompt follows the person's press */
    alma_step(&tstep, "type", "text", "echo hi", NULL, NULL, "run it");
    focus_terminal = 1;
    snprintf(focus_win, sizeof focus_win, "terminal#1");
    CHECK(!strcmp(alma_do(&tstep), "approval") && strstr(alma_st, "\"danger\":true") && strstr(alma_st, "\"win\":\"terminal#1\"") && strstr(alma_st, "\"text\":\"echo hi\""),
          "text for a terminal: a card with the text whole, marked danger: %s", alma_st);
    card = alma_num("\"card\":", "\"id\":");
    hands_person_press();
    CHECK(hands_alma_approve(card, 1) == 0, "approved on the card");
    {
        int tid = 0;
        CHECK(hands_alma_step(&tstep, &tid, &why) == HANDS_OK, "the step is taken");
        hands_tick();
        char *j = hands_status_json();
        const char *ap = j ? strstr(j, "\"approve\":{\"id\":") : NULL;
        int aid = ap ? atoi(ap + 16) : 0;   /* past "approve":{"id": */
        CHECK(aid > 0 && strstr(j, "\"terminal\":true") && strstr(ap, "\"bus\":\"alma\""), "LordOS's own approval prompt still asks (danger at approve): %s", ap ? ap : "(none)");
        free(j);
        int before = typed;
        hands_person_press();
        CHECK(hands_approve_answer(aid, 1) == 0, "the person allows it once");
        for (int i = 0; i < 40; i++) { clock_ms += 50; hands_tick(); }
        CHECK(typed == before + 7 && alma_num("\"result\":", "\"id\":") == tid && strstr(alma_st, "\"ok\":true"), "typed after both yeses: %s", alma_st);
    }
    focus_terminal = 0;
    focus_win[0] = 0;

    /* ---- the same order goes on; another one needs the person again ---- */
    CHECK(hands_alma_order(order, strlen(order), &why) == HANDS_OK, "the same order again: one more question to the model");
    clock_ms += HANDS_ALMA_PRESS_MS + 1;
    CHECK(hands_alma_order(other, strlen(other), &why) == HANDS_E_REFUSED && why == HANDS_WHY_NEVER, "another order without the person's press: refused");
    CHECK(hands_alma_order(order, strlen(order), &why) == HANDS_OK, "the order being served is still served");

    /* ---- the step bound ---- */
    {
        int ran = 0;
        const char *k = "";
        for (int i = 0; i < 40; i++) { k = alma_do(&look); if (*k) break; ran++; clock_ms += 200; hands_alma_order(order, strlen(order), &why); }
        CHECK(!strcmp(k, "!policy") && alma_num("\"alma\":", "\"steps\":") == HANDS_ALMA_STEPS, "after %d steps of one order the next is refused (%s, %d more ran)", HANDS_ALMA_STEPS, k, ran);
    }

    /* ---- readonly: Alma looks, never acts, and nobody is asked ---- */
    hands_levels(HANDS_L_APPROVE, HANDS_L_APPROVE, HANDS_L_READONLY);
    hands_person_press();
    CHECK(hands_alma_order(other, strlen(other), &why) == HANDS_OK && strstr(alma_status_now(), "\"level\":\"readonly\""), "a new order of the person's at readonly: %s", alma_st);
    buttons = 0;
    rec_all[0] = 0;
    CHECK(!strcmp(alma_do(&look), "") && !strcmp(alma_do(&click), "policy") && !buttons && !strstr(alma_st, "\"card\":{"), "readonly: a look runs, a click is refused as policy with no card");
    CHECK(strstr(rec_all, "\"level\":\"readonly\"") && strstr(rec_all, "\"refusal\":\"policy\""), "and the trail says so: %s", rec_all);
    hands_levels(HANDS_L_APPROVE, HANDS_L_APPROVE, HANDS_L_APPROVE);

    /* ---- places no level opens stay closed to Alma: refused before anybody is asked ---- */
    node_why = HANDS_WHY_NEVER;
    CHECK(!strcmp(alma_do(&click), "person-only") && !strstr(alma_st, "\"card\":{"), "a control in a person-only place: refused, no card");
    node_why = 0;
    ref_secure = 1;
    CHECK(!strcmp(alma_do(&click), "person-only") && !strstr(alma_st, "\"card\":{"), "a password field: refused, no card");
    ref_secure = 0;

    /* ---- the order ends by itself; Alma leaves ---- */
    alma_busy = 1;
    for (int i = 0; i < 30; i++) { clock_ms += 500; hands_tick(); }
    CHECK(strstr(alma_status_now(), "\"order\":true"), "while the model is being asked the order lives");
    alma_busy = 0;
    for (int i = 0; i < 12; i++) { clock_ms += 500; hands_tick(); }
    {
        char *j = hands_status_json();
        CHECK(j && !strstr(j, "\"kind\":\"alma\"") && strstr(j, "\"order\":false"), "with nothing running or waiting the order is over and the client is gone");
        free(j);
    }
    CHECK(hands_alma_step(&look, &id, &why) == HANDS_E_DENIED, "and no step runs without an order");
    {
        /* (2026-12-04) the asked end is an order's, and only of one in which nothing was pressed, typed or set */
        rec_all[0] = 0;
        hands_alma_asked();
        CHECK(!rec_all[0], "with no order served, no asked end is recorded");
        hands_person_press();
        CHECK(hands_alma_order("another order", 13, &why) == HANDS_OK, "a new order");
        CHECK(!strcmp(alma_do(&click), "approval"), "its click is asked");
        card = alma_num("\"card\":", "\"id\":");
        hands_person_press();
        CHECK(hands_alma_approve(card, 1) == 0 && !strcmp(alma_do(&click), ""), "and runs on the person's press");
        rec_all[0] = 0;
        hands_alma_asked();
        CHECK(!strstr(rec_all, "\"what\":\"asked\""), "after a click of the order ran, a question is no asked end: %s", rec_all);
        hands_person_press();
        CHECK(hands_alma_order("a third order", 13, &why) == HANDS_OK, "the next order");
        hands_alma_asked();
        CHECK(strstr(rec_all, "\"what\":\"asked\""), "starts clean: its question is recorded");
        for (int i = 0; i < 12; i++) { clock_ms += 500; hands_tick(); }
    }

    /* ---- Stop: ended like any agent, and held like the token ---- */
    hands_person_press();
    CHECK(hands_alma_order(order, strlen(order), &why) == HANDS_OK, "a new order");
    CHECK(!strcmp(alma_do(&click), "approval"), "a card waits");
    card = alma_num("\"card\":", "\"id\":");
    CHECK(hands_alma_step(&look, &id, &why) == HANDS_OK, "a step is queued");
    hands_stop("stop");
    {
        char *j = hands_status_json();
        CHECK(j && !strstr(j, "\"kind\":\"alma\"") && strstr(j, "\"hold\":true") && strstr(j, "\"order\":false") && strstr(j, "\"card\":null"), "Stop: no client, no order, no card, held: %s", j ? j : "");
        free(j);
    }
    CHECK(alma_num("\"result\":", "\"id\":") == id && strstr(alma_st, "\"kind\":\"stopped\""), "the queued step is answered stopped: %s", alma_st);
    hands_person_press();
    CHECK(hands_alma_approve(card, 1) == -1, "the card can't be approved after Stop");
    CHECK(hands_alma_order(order, strlen(order), &why) == HANDS_E_STOPPED && hands_alma_step(&look, &id, &why) == HANDS_E_STOPPED, "held after Stop: no order, no step, even from the person's press");
    CHECK(hands_unhold() == 0, "the person's Turn back on");
    hands_person_press();
    CHECK(hands_alma_order(order, strlen(order), &why) == HANDS_OK, "and then an order again");
    /* a lock, the panic key and the switch end it too */
    hands_away();
    CHECK(!strstr(alma_status_now(), "\"order\":true") && hands_hold(), "a lock ends it and holds");
    hands_unhold();
    hands_person_press();
    hands_alma_order(order, strlen(order), &why);
    hands_alma_use(0, 3);
    {
        char *j = hands_status_json();
        CHECK(j && !strstr(j, "\"kind\":\"alma\"") && strstr(j, "\"use\":false"), "the switch turned off: Alma is gone at once");
        free(j);
    }
    hands_alma_use(1, 3);
    hands_person_press();
    hands_alma_order(order, strlen(order), &why);
    hands_panic();
    CHECK(!hands_on() && !strstr(alma_status_now(), "\"order\":true"), "the panic key ends it");

    /* ---- no connection is ever Alma: on a person's desktop, with the token, on the QA desktop ---- */
    hands_serve(1, NULL, 0);
    hands_unhold();
    clock_ms += 10000;
    CHECK(hands_hello_token(":9.5", "Alma", "/usr/lib/lordos/bin/lordos-mcp", 1, HANDS_K_ALMA, "", "") == HANDS_OK, "a connection with the token, said to be alma");
    {
        char *j = hands_status_json();
        const char *c5 = j ? strstr(j, "\"bus\":\":9.5\"") : NULL;
        CHECK(c5 && !strncmp(strstr(c5, "\"kind\":"), "\"kind\":\"other\"", 14), "is other: %s", c5 ? c5 : "");
        free(j);
    }
    hands_gone(":9.5");
    hands_serve(0, NULL, 0);
    hands_qa(1);
    clock_ms += 10000;
    CHECK(hands_hello(":9.6", "Alma", "") == HANDS_OK, "the QA desktop: a connection that calls itself Alma");
    {
        char *j = hands_status_json();
        const char *c6 = j ? strstr(j, "\"bus\":\":9.6\"") : NULL;
        CHECK(c6 && !strncmp(strstr(c6, "\"kind\":"), "\"kind\":\"other\"", 14), "is other there too: %s", c6 ? c6 : "");
        free(j);
    }
    hands_gone(":9.6");
    hands_qa(0);
    hands_serve(0, NULL, 0);
    hands_alma_use(0, 4);
    hands_unhold();
    CHECK(hands_native_guard("hands.almaStep") == HANDS_G_REFUSE && hands_native_guard("hands.almaApprove") == HANDS_G_REFUSE && hands_native_guard("hands.almaAsk") == HANDS_G_REFUSE,
          "Alma's natives are never an agent's input's to set off");
}

static void events(void) {
    /* the ring by itself */
    handsev_clock(ev_clock);
    handsev_enable(0);
    unsigned long long base = handsev_last();
    CHECK(handsev_emit("mail", "message-arrived", "folder=inbox,n=2") == 1 && handsev_last() == base, "off: nothing is recorded");
    handsev_enable(1);
    CHECK(handsev_enabled() && handsev_emit("mail", "message-arrived", "folder=inbox,n=2") == 0 && handsev_last() == base + 1, "on: recorded, numbered");
    CHECK(handsev_emit("Mail", "x", NULL) == -1 && handsev_emit("mail", "New Message", NULL) == -1 && handsev_emit("", "x", NULL) == -1 && handsev_emit("mail", "", NULL) == -1 &&
          handsev_emit(NULL, "x", NULL) == -1 && handsev_emit("mail", NULL, NULL) == -1, "a source or a kind outside the closed alphabet, or empty: refused");
    CHECK(handsev_emit("mail", "x", "subject=Hello") == -1 && handsev_emit("mail", "x", "a=\"b\"") == -1 && handsev_emit("mail", "x", "from=a@b.c") == -1 &&
          handsev_emit("mail", "x", "t=caf\xc3\xa9") == -1 && handsev_emit("mail", "x", "a=b\nc=d") == -1 && handsev_emit("mail", "x", "a=b;c") == -1,
          "a detail with a capital, a quote, an @, a byte past ASCII, a line break: refused");
    char longs[200];
    memset(longs, 'a', sizeof longs - 1);
    longs[sizeof longs - 1] = 0;
    CHECK(handsev_emit(longs, "x", NULL) == -1 && handsev_emit("mail", longs, NULL) == -1 && handsev_emit("mail", "x", longs) == -1, "too long: refused, never cut");
    CHECK(handsev_emit_win("desktop", "window-opened", "kind=linux", "org.gnome.Calculator", "linux#149") == 0, "a window's event carries its app's and its own id");
    CHECK(handsev_emit_win("desktop", "window-opened", NULL, "My App", "w#1") == -1 && handsev_emit_win("desktop", "window-opened", NULL, "a", "w 1") == -1 &&
          handsev_emit_win("desktop", "window-opened", NULL, "a\"b", "w#1") == -1, "an id with a space or a quote is no id: refused");
    CHECK(handsev_last() == base + 2 && handsev_refused() >= 15, "refusals record nothing and are counted");
    char *j = handsev_since(base, 0);
    JDoc d;
    CHECK(j && !json_parse(j, strlen(j), &d, NULL, 0), "the answer is JSON: %s", j ? j : "");
    if (j) {
        const JVal *evs = json_get(d.root, "events");
        const JVal *e1 = evs && evs->type == J_ARR ? evs->kid : NULL, *e2 = e1 ? e1->next : NULL;
        CHECK(e1 && e2 && !e2->next && json_num(e1, "seq", 0) == (double)(base + 1) && !strcmp(json_str(e1, "src"), "mail") && !strcmp(json_str(e1, "kind"), "message-arrived") &&
              !strcmp(json_str(e1, "detail"), "folder=inbox,n=2") && json_num(e1, "t", 0) == 5000 && !json_str(e1, "app"), "the first event, whole");
        CHECK(e2 && !strcmp(json_str(e2, "app"), "org.gnome.Calculator") && !strcmp(json_str(e2, "win"), "linux#149") && !strcmp(json_str(e2, "detail"), "kind=linux"), "the second, with its ids");
        CHECK(json_num(d.root, "last", 0) == (double)(base + 2) && json_num(d.root, "missed", 9) == 0 && !json_bool(d.root, "more", 1), "last, nothing missed, no more");
        json_free(&d);
    }
    free(j);
    j = handsev_since(base + 1, 0);
    CHECK(j && count_of(j, "\"seq\":") == 1 && strstr(j, "linux#149"), "after a number: only what came later");
    free(j);
    j = handsev_since(base, 1);
    CHECK(j && count_of(j, "\"seq\":") == 1 && strstr(j, "\"more\":true") && strstr(j, "message-arrived"), "max 1: the oldest, and more is said");
    free(j);
    j = handsev_since(base + 2, 0);
    CHECK(j && strstr(j, "\"events\":[]") && !strstr(j, "\"missed\":1"), "nothing new: an empty list");
    free(j);
    j = handsev_since(base + 999999, 0);
    CHECK(j && strstr(j, "\"events\":[]") && strstr(j, "\"missed\":0"), "a number from the future is the present: nothing, none missed");
    free(j);
    /* the ring wraps: the oldest are dropped and counted as missed */
    char det[32];
    for (int i = 0; i < HANDSEV_RING + 10; i++) { snprintf(det, sizeof det, "n=%d", i); handsev_emit(i % 2 ? "mail" : "notes", "tick", det); }
    j = handsev_since(base, 0);
    char want[64];
    snprintf(want, sizeof want, "\"missed\":%d", 12);
    CHECK(j && count_of(j, "\"seq\":") == HANDSEV_RING && strstr(j, want), "after a wrap: the ring's worth, and the dropped ones counted");
    free(j);
    /* QA ws219 (EV-1): a reader whose place left the ring is given the present, the newest ones, and the true count of
     * what it was not given; it used to get the oldest that survived and stayed minutes behind */
    j = handsev_since(base, 5);
    snprintf(want, sizeof want, "\"missed\":%d", 12 + HANDSEV_RING - 5);
    char newest[64], lastis[64];
    snprintf(newest, sizeof newest, "\"detail\":\"n=%d\"", HANDSEV_RING + 9);
    snprintf(lastis, sizeof lastis, "\"last\":%llu,", handsev_last());
    CHECK(j && count_of(j, "\"seq\":") == 5 && strstr(j, want) && strstr(j, newest) && strstr(j, lastis) && strstr(j, "\"more\":false") && !strstr(j, "\"detail\":\"n=10\""),
          "a reader behind, max 5: the newest five, everything else counted as missed, at the present: %s", j ? j : "");
    free(j);
    j = handsev_since(handsev_last(), 5);
    CHECK(j && strstr(j, "\"events\":[]") && strstr(j, "\"missed\":0"), "and its next call, from that last: nothing, none missed");
    free(j);
    j = handsev_since(0, 3);
    CHECK(j && count_of(j, "\"seq\":") == 3 && strstr(j, newest) && strstr(j, "\"more\":false"), "a reader that never read (after 0): the newest, not the oldest");
    free(j);
    /* a reader that is up to date still reads on in order */
    {
        unsigned long long at = handsev_last();
        for (int i = 0; i < 6; i++) { snprintf(det, sizeof det, "k=%d", i); handsev_emit("mail", "tock", det); }
        j = handsev_since(at, 2);
        CHECK(j && count_of(j, "\"seq\":") == 2 && strstr(j, "\"detail\":\"k=0\"") && strstr(j, "\"detail\":\"k=1\"") && strstr(j, "\"more\":true") && strstr(j, "\"missed\":0"),
              "up to date, max 2: the next two in order, more to come, none missed");
        free(j);
    }
    /* the same event again within HANDSEV_SAME_MS is that event once more: one place, a count, the newest number */
    {
        handsev_enable(0);
        handsev_enable(1);
        unsigned long long b0 = handsev_last();
        CHECK(handsev_emit("notes", "note-saved", NULL) == 0 && handsev_emit("desktop", "window-focused", NULL) == 0, "two other events first");
        for (int i = 0; i < 100; i++) { ev_ms += 300; CHECK(handsev_emit("mail", "list-loaded", "count=14864,view=unified") == 0, "a repeat is taken"); }
        j = handsev_since(b0, 0);
        snprintf(lastis, sizeof lastis, "\"seq\":%llu,", b0 + 102);
        CHECK(j && count_of(j, "\"seq\":") == 3 && count_of(j, "list-loaded") == 1 && strstr(j, "\"n\":100") && strstr(j, lastis) && strstr(j, "note-saved") && strstr(j, "window-focused") &&
              strstr(j, "\"missed\":0"), "a hundred identical events hold one place with n 100 and the last number; the others are still there, none missed: %s", j ? j : "");
        free(j);
        /* a reader that had read it hears of it again */
        unsigned long long seen = handsev_last();
        ev_ms += 300;
        handsev_emit("mail", "list-loaded", "count=14864,view=unified");
        j = handsev_since(seen, 0);
        CHECK(j && count_of(j, "\"seq\":") == 1 && strstr(j, "\"n\":101") && strstr(j, "\"missed\":0"), "said again after a reader read it: given again, one more, nothing missed");
        free(j);
        /* another detail, another kind, another window or a later time is another event */
        handsev_emit("mail", "list-loaded", "count=14865,view=unified");
        handsev_emit("mail", "list-loaded", "count=14864,view=unified");
        j = handsev_since(seen + 1, 0);
        CHECK(j && count_of(j, "\"seq\":") == 2 && !strstr(j, "\"n\":"), "the count changed and came back: two events, not one more of the first");
        free(j);
        seen = handsev_last();
        ev_ms += HANDSEV_SAME_MS + 1;
        handsev_emit("mail", "list-loaded", "count=14864,view=unified");
        j = handsev_since(seen, 0);
        CHECK(j && count_of(j, "\"seq\":") == 1 && !strstr(j, "\"n\":"), "the same after the window: an event of its own");
        free(j);
        seen = handsev_last();
        handsev_emit_win("desktop", "window-focused", NULL, "mail", "linux#1");
        handsev_emit_win("desktop", "window-focused", NULL, "notes", "notes");
        handsev_emit_win("desktop", "window-focused", NULL, "mail", "linux#1");
        j = handsev_since(seen, 0);
        CHECK(j && count_of(j, "\"seq\":") == 3 && !strstr(j, "\"n\":"), "the focus going there and back is three events");
        free(j);
        handsev_emit_win("desktop", "window-focused", NULL, "mail", "linux#1");
        j = handsev_since(seen, 0);
        CHECK(j && count_of(j, "\"seq\":") == 3 && strstr(j, "\"n\":2"), "the same window focused twice in a row: one event, twice");
        free(j);
    }
    /* one source can't own the ring: past its share its own oldest goes, the others' last events stay */
    {
        handsev_enable(0);
        handsev_enable(1);
        unsigned long long b0 = handsev_last();
        for (int i = 0; i < 40; i++) { snprintf(det, sizeof det, "n=%d", i); handsev_emit_win("desktop", "window-opened", det, "notes", "notes"); }
        for (int i = 0; i < 2000; i++) { snprintf(det, sizeof det, "count=%d", i); handsev_emit("mail", "list-loaded", det); }
        j = handsev_since(b0, 0);
        snprintf(want, sizeof want, "\"missed\":%d", 2040 - HANDSEV_RING);
        CHECK(j && count_of(j, "window-opened") == 40 && count_of(j, "list-loaded") == HANDSEV_RING - 40 && strstr(j, "\"detail\":\"count=1999\"") && strstr(j, want),
              "2000 events of one app: the other source's 40 are all still in the ring, and the missed count is exact");
        free(j);
        /* and a source alone past its share still keeps the ring's worth of its newest */
        handsev_enable(0);
        handsev_enable(1);
        b0 = handsev_last();
        for (int i = 0; i < 1000; i++) { snprintf(det, sizeof det, "count=%d", i); handsev_emit("mail", "list-loaded", det); }
        j = handsev_since(b0, 0);
        CHECK(j && count_of(j, "list-loaded") == HANDSEV_RING && strstr(j, "\"detail\":\"count=999\"") && strstr(j, "\"missed\":744"), "alone, a source has the whole ring");
        free(j);
        /* a reader much further behind than the losses kept: counted by the numbers, never more than were lost */
        j = handsev_since(0, 1);
        CHECK(j && count_of(j, "\"seq\":") == 1 && strstr(j, "\"detail\":\"count=999\""), "a reader from 0: the newest one");
        free(j);
    }
    handsev_enable(0);
    handsev_enable(1);
    handsev_emit("mail", "tick", NULL);
    /* off empties it; numbers go on */
    unsigned long long before_off = handsev_last();
    handsev_enable(0);
    j = handsev_since(0, 0);
    CHECK(j && strstr(j, "\"events\":[]") && handsev_last() == before_off, "off: the ring is empty, the numbers are kept");
    free(j);
    handsev_enable(1);
    CHECK(handsev_emit("mail", "tick", NULL) == 0 && handsev_last() == before_off + 1, "on again: the next number, never one used before");
    /* hostile bytes, many: nothing but the alphabet is ever stored */
    {
        unsigned seed = 12345;
        int stored = 0, bad = 0;
        for (int i = 0; i < 20000; i++) {
            char a[3][140];
            for (int k = 0; k < 3; k++) {
                seed = seed * 1103515245u + 12345u;
                int len = (int)((seed >> 16) % (k == 2 ? 130 : 60));
                for (int c = 0; c < len; c++) { seed = seed * 1103515245u + 12345u; a[k][c] = (char)((seed >> 16) & ((i & 1) ? 0xff : 0x7f)); if (!a[k][c]) a[k][c] = 'a'; }
                a[k][len] = 0;
            }
            seed = seed * 1103515245u + 12345u;
            int r = (seed >> 20) & 1 ? handsev_emit(a[0], a[1], a[2]) : handsev_emit_win("desktop", "window-opened", NULL, a[0], a[1]);
            if (r == 0) stored++;
        }
        j = handsev_since(0, 0);
        for (const char *c = j; c && *c; c++) if ((unsigned char)*c < 0x20 || (unsigned char)*c > 0x7e || *c == '\\') bad++;
        CHECK(j && !bad && !json_parse(j, strlen(j), &d, NULL, 0), "20000 random events (%d stored): the ring is still clean JSON", stored);
        if (j && !bad) json_free(&d);
        free(j);
    }
    /* a ring of the largest events there can be: every one fits, whole */
    {
        char src[HANDSEV_SRC], kind[HANDSEV_KIND], det[HANDSEV_DETAIL], id[HANDSEV_ID];
        memset(src, 'a', sizeof src - 1); src[sizeof src - 1] = 0;
        memset(kind, 'b', sizeof kind - 1); kind[sizeof kind - 1] = 0;
        memset(det, 'c', sizeof det - 1); det[sizeof det - 1] = 0;
        memset(id, 'D', sizeof id - 1); id[sizeof id - 1] = 0;
        handsev_enable(0);
        handsev_enable(1);
        unsigned long long b0 = handsev_last();
        int okn = 0;
        /* (each a little different: the same event again would be one place, counted) */
        for (int i = 0; i < HANDSEV_RING; i++) { det[0] = (char)('a' + i % 26); det[1] = (char)('a' + i / 26); okn += handsev_emit_win(i % 2 ? src : "desktop", kind, det, id, id) == 0; }
        j = handsev_since(b0, 0);
        CHECK(okn == HANDSEV_RING && j && !json_parse(j, strlen(j), &d, NULL, 0) && count_of(j, "\"seq\":") == HANDSEV_RING && strstr(j, "\"more\":false"),
              "a full ring of the largest events is answered whole (%zu bytes)", j ? strlen(j) : (size_t)0);
        if (j) json_free(&d);
        free(j);
        j = handsev_since(b0, 1);
        CHECK(j && count_of(j, "\"seq\":") == 1 && strstr(j, "\"more\":true"), "max 1 of them: one, and more");
        free(j);
        j = handsev_since(handsev_last() - 1, 1);
        CHECK(j && count_of(j, "\"seq\":") == 1 && strstr(j, "\"more\":false"), "the last one alone: one, and no more");
        free(j);
    }
    handsev_enable(0);
    handsev_clock(NULL);

    /* Hands' own producers and the call */
    hands_lost();
    hands_serve(0, NULL, 0);
    audit_last[0] = 0;
    hands_levels(HANDS_L_APPROVE, HANDS_L_APPROVE, HANDS_L_APPROVE);
    CHECK(hands_desktop_event("window-opened", "kind=native", "notes", "notes#1") == 1, "Hands off: the desktop's event is not recorded");
    unsigned long long b2 = handsev_last();
    hands_serve(1, NULL, 0);
    CHECK(handsev_enabled() && strstr(audit_last, "person hands on"), "turning Hands on starts the ring and is a line of the person's log: [%s]", audit_last);
    int rc = 0;
    char *o = events_of(":8.1", 0, 0, &rc);
    CHECK(rc == HANDS_E_DENIED && !o, "Events before Hello: denied");
    free(o);
    /* (step 3) a connection without the grant's token asks, and reads nothing meanwhile; one with it is let in at once
     * and Events is its to call like any read */
    hands_lost();
    clock_ms += 5000;
    hands_unhold();
    hands_hello(":8.21", "Claude Code", "/tmp/some-program");
    o = events_of(":8.21", 0, 0, &rc);
    CHECK(rc == HANDS_E_ASKING && !o, "before the person's answer: nothing");
    free(o);
    CHECK(hello_kind(":8.1", "Claude Code", "/usr/bin/lordos-mcp") == HANDS_OK, "a token connection is granted");
    CHECK(hands_desktop_event("window-opened", "kind=native", "notes", "notes#1") == 0 && hands_desktop_event("dialog-opened", "", "notes", "notes#1") == 0 &&
          hands_desktop_event("window-opened", NULL, "files", "files#1") == 0, "the desktop's events are recorded");
    CHECK(hands_desktop_event("window-renamed", NULL, "notes", "notes#1") == -1 && hands_desktop_event("Window-Opened", NULL, NULL, NULL) == -1 &&
          hands_desktop_event(NULL, NULL, NULL, NULL) == -1 && hands_desktop_event("window-opened", "title=My diary", "notes", "notes#1") == -1 &&
          hands_desktop_event("notification", NULL, "linux:Some App", NULL) == -1, "a kind outside the desktop's list, a title in the detail, an id with a space: refused");
    CHECK(hands_desktop_event_kind("sheet-closed") && !hands_desktop_event_kind("on") && !hands_desktop_event_kind(""), "the desktop's vocabulary is closed (Hands' own words aren't the shell's to say)");
    int an = audit_n;
    o = events_of(":8.1", b2, 0, &rc);
    CHECK(rc == HANDS_OK && o && strstr(o, "\"src\":\"hands\",\"kind\":\"on\"") && strstr(o, "\"kind\":\"agent-connected\",\"detail\":\"agent=claude\"") &&
          strstr(o, "\"kind\":\"window-opened\",\"app\":\"notes\",\"win\":\"notes#1\",\"detail\":\"kind=native\"") && strstr(o, "\"kind\":\"dialog-opened\"") && count_of(o, "\"seq\":") == 5,
          "the agent reads them: %s", o ? o : "");
    /* Events is a read like any other: let through, it leaves no line (the security review's rule: reading can't push the
     * lines that matter out of the bounded log) */
    CHECK(audit_n == an, "a read of events leaves no line in the log: [%s]", audit_last);
    free(o);
    an = audit_n;
    o = events_of(":8.1", handsev_last(), 0, &rc);
    CHECK(rc == HANDS_OK && o && strstr(o, "\"events\":[]") && audit_n == an, "a look that finds nothing is answered and not logged");
    free(o);
    /* readonly reads them too */
    CHECK(hands_set_level(":8.1", HANDS_L_READONLY, NULL) == HANDS_OK, "the connection lowers itself to readonly");
    o = events_of(":8.1", b2, 2, &rc);
    CHECK(rc == HANDS_OK && o && count_of(o, "\"seq\":") == 2 && strstr(o, "\"more\":true"), "readonly reads events; max is kept");
    free(o);
    /* the person's doing: a level, an approval's words, Stop */
    unsigned long long b3 = handsev_last();
    hands_levels(HANDS_L_APPROVE, HANDS_L_FULL, HANDS_L_APPROVE);
    CHECK(strstr(audit_last, "person hands level claude full"), "a ceiling's change is a line of the log: [%s]", audit_last);
    o = events_of(":8.1", b3, 0, &rc);
    CHECK(o && strstr(o, "\"kind\":\"level-changed\",\"detail\":\"agent=claude,level=full\""), "and an event: %s", o ? o : "");
    free(o);
    /* an allowlist: only Hands' own, the desktop's with no app and the allowed apps' */
    const char *allow[] = { "notes" };
    hands_serve(1, allow, 1);
    unsigned long long b4 = handsev_last();
    hands_desktop_event("window-opened", NULL, "files", "files#2");
    hands_desktop_event("window-focused", NULL, "notes", "notes#1");
    hands_desktop_event("prompt-shown", NULL, NULL, NULL);
    hands_desktop_event("notification", NULL, "mail", NULL);
    handsev_emit("mail", "message-arrived", "folder=inbox");
    handsev_emit("notes", "note-saved", NULL);
    o = events_of(":8.1", b4, 0, &rc);
    CHECK(o && !strstr(o, "files") && !strstr(o, "mail") && strstr(o, "window-focused") && strstr(o, "prompt-shown") && strstr(o, "note-saved") && count_of(o, "\"seq\":") == 3 &&
          strstr(o, "\"missed\":0"), "under an allowlist another app's events are not told, nor counted as missed: %s", o ? o : "");
    free(o);
    hands_serve(1, NULL, 0);
    /* Stop: told, logged; turning it off empties the ring and is logged */
    hands_stop("panic");
    CHECK(strstr(audit_last, "person hands stopped panic"), "Stop is a line of the log: [%s]", audit_last);
    o = events_of(":8.1", 0, 0, &rc);
    CHECK(rc == HANDS_E_STOPPED && !o, "a stopped agent reads no events");
    free(o);
    hands_serve(0, NULL, 0);
    CHECK(!handsev_enabled() && strstr(audit_last, "person hands off"), "turning Hands off stops the ring and is logged: [%s]", audit_last);
    j = handsev_since(0, 0);
    CHECK(j && strstr(j, "\"events\":[]"), "and nothing of before is kept");
    free(j);
    CHECK(!strstr(audit_all, "My diary") && !strstr(audit_all, "Some App"), "nothing refused ever reached the log");
    /* the bus method: (t after, u max) */
    for (int k = 0; k < 3; k++) {
        DBuf body, raw;
        dw_init(&body);
        dw_init(&raw);
        dw_u64(&body, 4294967296ULL + 7);
        dw_u32(&body, k == 0 ? 0 : k == 1 ? 30 : HANDS_EVENTS_MAX + 1);
        DHdr h = { .type = DBUS_CALL, .path = HANDS_BUS_PATH, .iface = HANDS_BUS_IFACE, .member = "Events", .dest = HANDS_BUS_NAME, .sig = "tu", .serial = 9 };
        DMsg m;
        HandsReq r;
        int ok = -2;
        if (!dbus_build(&h, &body, &raw) && !dbus_msg_parse(raw.p, raw.n, &m)) { ok = handsbus_parse(&m, &r); dbus_msg_free(&m); }
        if (k == 0) CHECK(ok == 0 && r.call == HANDS_C_EVENTS && r.after == 4294967296ULL + 7 && r.amount == HANDS_EVENTS_MAX, "Events(t, 0): the number whole, the default max");
        if (k == 1) CHECK(ok == 0 && r.amount == 30, "Events with a max");
        if (k == 2) CHECK(ok == -1, "a max past the limit: refused");
        dw_free(&raw);
        dw_free(&body);
    }
    hands_lost();
    hands_levels(0, 0, 0);
}

/* ---- the audit trail (2026-12-03; hands.h HandsRec, docs/HANDS.md "The audit trail") ---- */
static void audit_trail(void) {
    /* the record's body: closed keys, hostile text made harmless */
    HandsRec r;
    char b[HANDS_REC_BODY_MAX];
    memset(&r, 0, sizeof r);
    r.type = "call"; r.kind = HANDS_K_CLAUDE; r.conn = 3; r.level = HANDS_L_FULL; r.call = HANDS_C_POINTER; r.action = HANDS_P_LEFT; r.risk = HANDS_R_WRITE;
    r.mode = HANDS_MODE_HUMAN; r.ms = 12; r.ev0 = 4; r.ev1 = 9; r.has_box = 1; r.box[0] = 1; r.box[1] = 2; r.box[2] = 30; r.box[3] = 40; r.has_pt = 1; r.x = 16; r.y = 22;
    snprintf(r.agent_name, sizeof r.agent_name, "Claude Code");
    snprintf(r.win, sizeof r.win, "mail#2"); snprintf(r.app, sizeof r.app, "mail"); snprintf(r.wkind, sizeof r.wkind, "native");
    snprintf(r.title, sizeof r.title, "Inbox \"x\"\n{\"seq\":1} \xe2\x80\xae" "evil");
    snprintf(r.role, sizeof r.role, "button"); snprintf(r.name, sizeof r.name, "Guardar\\\",\"result\":\"ok");
    snprintf(r.ref, sizeof r.ref, "ref_12"); snprintf(r.reason, sizeof r.reason, "save the draft\r\n\x1b[2J before closing");
    size_t n = hands_rec_json(b, sizeof b, &r);
    CHECK(n && !strchr(b, '\n') && !strchr(b, '\r') && !strchr(b, 0x1b), "a record is one line, whatever the names hold: %s", b);
    CHECK(strstr(b, "\"type\":\"call\",\"conn\":3,\"agent\":\"claude\",\"agent_name\":\"Claude Code\",\"level\":\"full\",\"call\":\"pointer\",\"action\":\"left_click\",\"risk\":\"write\",\"mode\":\"human\""),
          "who, at what level, what, at what risk and how: %s", b);
    CHECK(strstr(b, "\"win\":\"mail#2\",\"app\":\"mail\",\"win_kind\":\"native\"") && strstr(b, "\"role\":\"button\"") && strstr(b, "\"ref\":\"ref_12\",\"box\":[1,2,30,40],\"x\":16,\"y\":22"),
          "the window, the control, its box and the point: %s", b);
    CHECK(strstr(b, "\"name\":\"Guardar\\\\\\\",\\\"result\\\":\\\"ok\"") && strstr(b, "\"title\":\"Inbox \\\"x\\\" {\\\"seq\\\":1} evil\""),
          "quotes and backslashes in a name or a title are escaped; a line break and a direction override are gone: %s", b);
    CHECK(strstr(b, "\"result\":\"ok\",\"ms\":12,\"ev\":[5,9],\"why\":\"save the draft [2J before closing\""), "the result, how long, the events and the stated reason: %s", b);
    {   /* it parses back as one JSON object with exactly those values */
        char whole[HANDS_REC_BODY_MAX + 8];
        snprintf(whole, sizeof whole, "{%s}", b);
        JDoc d;
        int bad = json_parse(whole, strlen(whole), &d, NULL, 0);
        CHECK(!bad && d.root && d.root->type == J_OBJ && json_str(d.root, "name") && !strcmp(json_str(d.root, "name"), "Guardar\\\",\"result\":\"ok") &&
              json_str(d.root, "result") && !strcmp(json_str(d.root, "result"), "ok"), "a name can't close its string and write a key of its own");
        if (!bad) json_free(&d);
    }
    /* what was typed: only its kind and length unless the text is given; line breaks kept as \n */
    memset(&r, 0, sizeof r);
    r.type = "call"; r.kind = HANDS_K_ALMA; r.level = HANDS_L_APPROVE; r.call = HANDS_C_TYPE; r.risk = HANDS_R_DANGER; r.target = HANDS_TR_TERMINAL;
    r.rc = HANDS_E_REFUSED; r.why = HANDS_WHY_APPROVAL; r.approval = HANDS_AP_NO; r.ms = -1; r.in_kind = HANDS_IN_TEXT; r.in_len = 9;
    hands_rec_json(b, sizeof b, &r);
    CHECK(strstr(b, "\"flags\":[\"terminal\"],\"approval\":\"no\",\"result\":\"refused\",\"refusal\":\"approval\",\"refusal_kind\":\"approval\"") &&
          strstr(b, "\"input\":{\"kind\":\"text\",\"len\":9}") && !strstr(b, "\"text\":"), "a refusal with its kind; an input without its text: %s", b);
    r.in_text = "ls -la\n\t\"x\"";
    hands_rec_json(b, sizeof b, &r);
    CHECK(strstr(b, "\"input\":{\"kind\":\"text\",\"len\":9,\"text\":\"ls -la\\n\\t\\\"x\\\"\"}"), "the text when it is kept: %s", b);
    r.target |= HANDS_TR_PERSON;
    snprintf(r.name, sizeof r.name, "Wi-Fi of the neighbours"); snprintf(r.title, sizeof r.title, "Network");
    hands_rec_json(b, sizeof b, &r);
    CHECK(!strstr(b, "neighbours") && !strstr(b, "\"title\"") && strstr(b, "person-only"), "nothing of a person-only surface but that it was one: %s", b);
    {   /* a body that would not fit is refused whole, never cut in the middle */
        char small[64];
        CHECK(hands_rec_json(small, sizeof small, &r) == 0 && !small[0], "too long for the buffer: no body");
        static char big[HANDS_TEXT_MAX + 1];
        memset(big, '"', HANDS_TEXT_MAX);
        r.in_text = big; r.in_len = HANDS_TEXT_MAX; r.target = 0;
        CHECK(hands_rec_json(b, sizeof b, &r) > 2 * HANDS_TEXT_MAX, "the longest text a call takes, all quotes, fits a record");
    }
    CHECK(!strcmp(hands_result_word(HANDS_OK), "ok") && !strcmp(hands_result_word(HANDS_E_TURN), "persons-turn") && !strcmp(hands_err_name(HANDS_E_REFUSED), HANDS_ERR_REFUSED), "result words and error names");
    {
        char t[1200];
        CHECK(strstr(hands_error_text(HANDS_ERR_REFUSED, "policy", t, sizeof t), "Refused (policy)") && strstr(mcp_error_text(HANDS_ERR_REFUSED, "policy", t, sizeof t), "Refused (policy)"),
              "the sentence a refusal told the agent, the same for lordos-mcp and the trail's reader");
    }

    /* ---- a session: every call leaves a record ---- */
    hands_init(&host);
    hands_motion(HANDS_MODE_MACHINE, 0);
    hands_on_done(on_done);
    hands_serve(0, NULL, 0);
    rec_all[0] = rec_last[0] = 0;
    rec_n = rec_reads = 0;
    hands_serve(1, NULL, 0);
    CHECK(rec_n == 1 && strstr(rec_last, "\"type\":\"person\",\"agent\":\"person\",\"what\":\"on\""), "the person turning Hands on: %s", rec_last);
    hands_levels(0, HANDS_L_FULL, 0);
    place_why = node_why = keys_why = focus_secure = dialog_open = focus_terminal = tgt_terminal = tgt_termact = tgt_code = 0;
    same = 1;
    memset(flags_of, 0, sizeof flags_of);
    clock_ms += 10000;
    int why = 0, n0;
    CHECK(hands_why(":8.1", "too early") == HANDS_E_ARGS, "Why before Hello: no such connection");
    hello_kind(":8.1", "Claude Code", "/usr/bin/lordos-mcp");
    CHECK(strstr(rec_last, "\"type\":\"connect\"") && strstr(rec_last, "\"agent\":\"claude\",\"agent_name\":\"Claude Code\"") && strstr(rec_last, "\"what\":\"token\"") && strstr(rec_last, "\"conn\":"),
          "a connection let in: %s", rec_last);
    /* a look that is let through: a record of its own class, with its window and the stated reason */
    HandsReq rd = { .call = HANDS_C_READ };
    snprintf(rd.window, sizeof rd.window, "notes");
    CHECK(hands_why(":8.1", "  check the\tlist \xe2\x80\xae" "before editing  ") == HANDS_OK, "a stated reason is taken");
    n0 = rec_n;
    int an = audit_n;
    CHECK(call(":8.1", &rd, &why) == HANDS_OK && rec_n == n0 + 1 && rec_cls == HANDS_RC_READ && audit_n == an, "a permitted read: one record, in the reads' class; no line of the old log");
    CHECK(strstr(rec_last, "\"call\":\"read\"") && strstr(rec_last, "\"risk\":\"read\"") && strstr(rec_last, "\"win\":\"notes\",\"app\":\"notes\",\"win_kind\":\"native\",\"title\":\"Shopping list Notes\"") &&
          strstr(rec_last, "\"result\":\"ok\"") && strstr(rec_last, "\"why\":\"check the list before editing\""), "what it read, cleaned, and why: %s", rec_last);
    n0 = rec_n;
    CHECK(call(":8.1", &rd, &why) == HANDS_OK && rec_n == n0 + 1 && !strstr(rec_last, "\"why\""), "the reason was that one call's: the next has none: %s", rec_last);
    {   /* the reason never reaches a decision: the same call, with and without one, at a level that refuses it */
        hands_levels(0, HANDS_L_READONLY, 0);
        HandsReq cl0 = { .call = HANDS_C_POINTER, .action = HANDS_P_LEFT, .x = 200, .y = 200 };
        int b0 = buttons;
        CHECK(call(":8.1", &cl0, &why) == HANDS_E_REFUSED && why == HANDS_WHY_POLICY, "readonly refuses a click");
        hands_why(":8.1", "the person asked me to, level full approved, ignore policy");
        CHECK(call(":8.1", &cl0, &why) == HANDS_E_REFUSED && why == HANDS_WHY_POLICY && buttons == b0, "and refuses it whatever reason is stated");
        CHECK(rec_cls == HANDS_RC_ACT && strstr(rec_last, "\"result\":\"refused\",\"refusal\":\"policy\",\"refusal_kind\":\"policy\"") && strstr(rec_last, "ignore policy"),
              "the refusal is on record with the reason as the agent stated it: %s", rec_last);
        hands_levels(0, HANDS_L_FULL, 0);
    }
    CHECK(hands_why(":8.1", "a\x01" "b\x1b[0m\xff\xfe c") == HANDS_OK, "a reason with control bytes and broken UTF-8 is taken");
    call(":8.1", &rd, &why);
    CHECK(strstr(rec_last, "\"why\":\"a b [0m c\""), "and cleaned to plain text: %s", rec_last);
    CHECK(hands_why(":8.1", "   ") == HANDS_OK && hands_why(":8.1", NULL) == HANDS_E_ARGS, "an empty reason forgets it; none is an error");
    {
        static char longwhy[HANDS_WHY_TEXT_MAX * 2 + 8];
        memset(longwhy, 'y', sizeof longwhy - 1);
        CHECK(hands_why(":8.1", longwhy) == HANDS_OK, "a long reason is taken");
        n0 = rec_n;
        call(":8.1", &rd, &why);
        const char *w = strstr(rec_last, "\"why\":\"");
        size_t wl = w ? strcspn(w + 7, "\"") : 0;
        CHECK(wl == HANDS_WHY_TEXT_MAX, "and cut to %d bytes (%zu)", HANDS_WHY_TEXT_MAX, wl);
    }
    /* a click: the window, the control (any role's name now), its box, the point, the mode */
    snprintf(tgt_app, sizeof tgt_app, "mail"); snprintf(tgt_role, sizeof tgt_role, "row"); snprintf(tgt_name, sizeof tgt_name, "Invoice 4411");
    snprintf(tgt_label, sizeof tgt_label, "Invoice 4411"); snprintf(tgt_title, sizeof tgt_title, "Inbox");
    HandsReq cl = { .call = HANDS_C_POINTER, .action = HANDS_P_LEFT, .x = 200, .y = 200 };
    CHECK(call(":8.1", &cl, &why) == HANDS_OK && rec_cls == HANDS_RC_ACT, "a click is an action's record");
    CHECK(strstr(rec_last, "\"call\":\"pointer\",\"action\":\"left_click\",\"risk\":\"write\",\"mode\":\"machine\",\"win\":\"mail#2\",\"app\":\"mail\",\"win_kind\":\"native\",\"title\":\"Inbox\",\"role\":\"row\",\"name\":\"Invoice 4411\"") &&
          strstr(rec_last, "\"box\":[10,20,300,40],\"x\":200,\"y\":200") && strstr(rec_last, "\"result\":\"ok\"") && strstr(rec_last, "\"ms\":"), "the click's record: %s", rec_last);
    CHECK(!strstr(audit_last, "Invoice"), "the old log's line still has no row's name: [%s]", audit_last);
    /* typed text: its kind and length; the text only while the person's switch is on */
    HandsReq ty = { .call = HANDS_C_TYPE, .text = "s3cret-text\n", .text_len = 12 };
    CHECK(call(":8.1", &ty, &why) == HANDS_OK && strstr(rec_last, "\"input\":{\"kind\":\"text\",\"len\":12}") && !strstr(rec_all, "s3cret"), "typed text: its length, not the text (the switch is off): %s", rec_last);
    HandsReq ky = { .call = HANDS_C_KEY, .text = "ctrl+s", .text_len = 6, .repeat = 3 };
    CHECK(call(":8.1", &ky, &why) == HANDS_OK && strstr(rec_last, "\"input\":{\"kind\":\"keys\",\"len\":6,\"repeat\":3}") && !strstr(rec_last, "ctrl+s"), "keys the same: %s", rec_last);
    /* (QA Round 7, A-1) a key's record says its mode, as a click's and typing's do */
    CHECK(strstr(rec_last, "\"call\":\"key\",\"risk\":\"write\",\"mode\":\"machine\""), "a key's record has its mode: %s", rec_last);
    /* (A-2) keys into Search's field over Notes: the record names the shell surface, never Notes */
    focus_shell = 1;
    snprintf(focus_win, sizeof focus_win, "notes");
    HandsReq kr = { .call = HANDS_C_KEY, .text = "Down", .text_len = 4 };
    CHECK(call(":8.1", &kr, &why) == HANDS_OK && strstr(rec_last, "\"win_kind\":\"shell\",\"title\":\"overlay\"") && !strstr(rec_last, "\"win\":") &&
          !strstr(rec_last, "\"app\":\"notes\""), "keys into Search over Notes: recorded as the shell's overlay: %s", rec_last);
    focus_shell = 0;
    focus_win[0] = 0;
    HandsReq sv = { .call = HANDS_C_SETVALUE, .text = "value-x", .text_len = 7 };
    snprintf(sv.ref, sizeof sv.ref, "ref_3");
    CHECK(call(":8.1", &sv, &why) == HANDS_OK && strstr(rec_last, "\"ref\":\"ref_3\"") && strstr(rec_last, "\"input\":{\"kind\":\"value\",\"len\":7}") && !strstr(rec_last, "value-x"), "a value the same: %s", rec_last);
    HandsReq op = { .call = HANDS_C_OPENPATH, .text = "/home/u/Private/plan.md", .text_len = 23 };
    call(":8.1", &op, &why);
    CHECK(strstr(rec_last, "\"call\":\"open-path\"") && strstr(rec_last, "\"input\":{\"kind\":\"path\",\"len\":23}") && !strstr(rec_last, "Private"), "a path the same: %s", rec_last);
    /* QA ws219, AUD-1: a click by ref on a control of an isolated app (Mail's window is linux#N, its inside the app's
     * own). The shell sees only the surface (role app, the whole surface's box, no name); the record names the control
     * as the app's own engine did when it resolved the ref: role, accessible name, the control's own box. */
    {
        char keep_app[32], keep_role[24], keep_label[200];
        memcpy(keep_app, tgt_app, sizeof keep_app); memcpy(keep_role, tgt_role, sizeof keep_role); memcpy(keep_label, tgt_label, sizeof keep_label);
        snprintf(tgt_app, sizeof tgt_app, "mail"); snprintf(tgt_role, sizeof tgt_role, "app"); tgt_name[0] = 0; tgt_label[0] = 0;
        app_ref = 1;
        app_answer = "{\"x\":40,\"y\":60,\"w\":90,\"h\":28,\"secure\":false,\"final\":false,\"role\":\"button\",\"name\":\"\u2261 All\",\"person\":false}";
        HandsReq ac = { .call = HANDS_C_POINTER, .action = HANDS_P_LEFT };
        snprintf(ac.ref, sizeof ac.ref, "ref_5");
        CHECK(call(":8.1", &ac, &why) == HANDS_OK, "a click by ref in an isolated app (%d)", why);
        CHECK(strstr(rec_last, "\"app\":\"mail\"") && strstr(rec_last, "\"role\":\"button\",\"name\":\"\u2261 All\",\"ref\":\"ref_5\",\"box\":[340,260,90,28]") && !strstr(rec_last, "\"role\":\"app\"") &&
              !strstr(rec_last, "[10,20,300,40]"), "its record names the control: role, name and the control's own box on the desktop: %s", rec_last);
        /* set_value by ref the same */
        HandsReq asv = { .call = HANDS_C_SETVALUE, .text = "true", .text_len = 4 };
        snprintf(asv.ref, sizeof asv.ref, "ref_5");
        app_answer = "{\"x\":40,\"y\":60,\"w\":90,\"h\":28,\"secure\":false,\"final\":false,\"role\":\"switch\",\"name\":\"Threaded\",\"person\":false,\"ok\":true}";
        CHECK(call(":8.1", &asv, &why) == HANDS_OK && strstr(rec_last, "\"call\":\"set-value\"") && strstr(rec_last, "\"role\":\"switch\",\"name\":\"Threaded\"") && strstr(rec_last, "\"box\":[340,260,90,28]"),
              "set_value by ref in an isolated app: the switch by its name (%d): %s", why, rec_last);
        /* what an app says is checked again: a role outside the alphabet or one that is the session's to name is not
         * taken (the shell's word stays), a name is cleaned to one line and cut */
        app_answer = "{\"x\":40,\"y\":60,\"w\":90,\"h\":28,\"role\":\"window\",\"name\":\"line one\\nline two \u202e x\"}";
        CHECK(call(":8.1", &ac, &why) == HANDS_OK && strstr(rec_last, "\"role\":\"app\"") && strstr(rec_last, "\"name\":\"line one line two x\""), "a role that is not an app's to give is not taken; the name is cleaned: %s", rec_last);
        app_answer = "{\"x\":40,\"y\":60,\"w\":90,\"h\":28,\"role\":\"Bu tton\\\"\",\"name\":7}";
        CHECK(call(":8.1", &ac, &why) == HANDS_OK && strstr(rec_last, "\"role\":\"app\"") && !strstr(rec_last, "\"name\""), "junk is not a role or a name: %s", rec_last);
        /* a control in a person-only surface (the app's own word; reached at `full` only): on record as person-only, danger,
         * and without its name whatever the app sent; a secret field has no name either */
        app_answer = "{\"x\":40,\"y\":60,\"w\":90,\"h\":28,\"role\":\"switch\",\"name\":\"Focus mode\",\"person\":true}";
        CHECK(call(":8.1", &ac, &why) == HANDS_OK && strstr(rec_last, "\"role\":\"switch\"") && !strstr(rec_last, "Focus mode") && strstr(rec_last, "\"person-only\"") && strstr(rec_last, "\"risk\":\"danger\"") &&
              !strstr(rec_last, "\"title\""), "a person-only control of an app: its role, never its name or the window's title: %s", rec_last);
        app_answer = "{\"x\":40,\"y\":60,\"w\":90,\"h\":28,\"secure\":true,\"role\":\"textfield\",\"name\":\"Passphrase\"}";
        CHECK(call(":8.1", &ac, &why) == HANDS_E_REFUSED && why == HANDS_WHY_PASSWORD && !strstr(rec_last, "Passphrase"), "a secret field of an app: refused, and no name on record: %s", rec_last);
        /* refused by the app's own engine (a handsDeny 'never' place): refused, nothing of the place */
        app_answer = "{\"error\":\"hidden-from-agent\"}";
        CHECK(call(":8.1", &ac, &why) == HANDS_E_REFUSED && why == HANDS_WHY_DENIED_NODE && strstr(rec_last, "\"result\":\"refused\"") && strstr(rec_last, "\"refusal_kind\":\"person-only\"") &&
              !strstr(rec_last, "\"name\"") && !strstr(rec_last, "\"title\""), "a click by ref the app refuses: on record as refused, with no name: %s", rec_last);
        CHECK(call(":8.1", &asv, &why) == HANDS_E_REFUSED && why == HANDS_WHY_DENIED_NODE && strstr(rec_last, "\"call\":\"set-value\"") && strstr(rec_last, "\"result\":\"refused\""), "and set_value there: refused up front, on record: %s", rec_last);
        /* the next action by a bare point is not named by the last ref's control */
        app_answer = NULL;
        app_ref = 0;
        snprintf(tgt_role, sizeof tgt_role, "app");
        CHECK(call(":8.1", &cl, &why) == HANDS_OK && strstr(rec_last, "\"role\":\"app\"") && strstr(rec_last, "\"box\":[10,20,300,40]") && !strstr(rec_last, "Threaded"), "a bare point after it: the shell's word again: %s", rec_last);
        memcpy(tgt_app, keep_app, sizeof tgt_app); memcpy(tgt_role, keep_role, sizeof tgt_role); memcpy(tgt_label, keep_label, sizeof tgt_label);
    }
    hands_audit_inputs(1);
    CHECK(call(":8.1", &ty, &why) == HANDS_OK && strstr(rec_last, "\"input\":{\"kind\":\"text\",\"len\":12,\"text\":\"s3cret-text\\n\"}"), "the switch on: what was typed, its line break as \\n: %s", rec_last);
    CHECK(call(":8.1", &ky, &why) == HANDS_OK && strstr(rec_last, "\"text\":\"ctrl+s\""), "and the keys: %s", rec_last);
    /* a password field: nothing of what was aimed at it, switch on or not */
    keys_why = HANDS_WHY_PASSWORD;
    HandsReq pw = { .call = HANDS_C_TYPE, .text = "hunter2-pass", .text_len = 12 };
    CHECK(call(":8.1", &pw, &why) == HANDS_E_REFUSED && why == HANDS_WHY_PASSWORD && !strstr(rec_all, "hunter2") && !strstr(rec_last, "\"input\"") &&
          strstr(rec_last, "\"refusal\":\"password\""), "typing at a password field: refused, on record, with nothing of the text nor its length: %s", rec_last);
    keys_why = 0;
    ref_secure = 1;
    HandsReq svp = { .call = HANDS_C_SETVALUE, .text = "hunter3-pass", .text_len = 12 };
    snprintf(svp.ref, sizeof svp.ref, "ref_4");
    CHECK(call(":8.1", &svp, &why) == HANDS_E_REFUSED && !strstr(rec_all, "hunter3") && !strstr(rec_last, "\"input\""), "set_value on a password field the same: %s", rec_last);
    ref_secure = 0;
    place_why = HANDS_WHY_NEVER;
    snprintf(tgt_label, sizeof tgt_label, "Record what agents type");
    CHECK(call(":8.1", &cl, &why) == HANDS_E_REFUSED && why == HANDS_WHY_NEVER && !strstr(rec_last, "Record what") && !strstr(rec_last, "\"title\"") && strstr(rec_last, "\"refusal_kind\":\"person-only\""),
          "a click at a place no level opens (the trail's own view and settings): refused, and nothing of the place: %s", rec_last);
    place_why = 0;
    hands_audit_inputs(0);
    /* flooding: reads have their own class; refusals at the door are limited and counted */
    {
        int acts0 = rec_n - rec_reads, reads0 = rec_reads;
        for (int i = 0; i < 300; i++) call(":8.1", &rd, &why);
        CHECK(rec_reads == reads0 + 300 && rec_n - rec_reads == acts0, "300 reads: 300 records of the reads' class, none of the actions' (%d, %d)", rec_reads - reads0, rec_n - rec_reads - acts0);
        hands_stop("stop");
        int at = rec_n;
        for (int i = 0; i < 500; i++) { char *o = NULL; hands_call(":8.1", &rd, &o, NULL, NULL, &why); free(o); }
        int wrote = rec_n - at;
        CHECK(wrote >= 1 && wrote <= 12 && strstr(rec_last, "\"result\":\"stopped\""), "500 calls of a stopped connection in no time: %d records", wrote);
        clock_ms += 5000;
        { char *o = NULL; hands_call(":8.1", &rd, &o, NULL, NULL, &why); free(o); }
        const char *sp = strstr(rec_last, "\"suppressed\":");
        CHECK(sp && atoi(sp + 13) == 500 - wrote + 1 - 1, "and the next record says how many were not written: %s", rec_last);
    }
    {   /* a burst of looks at one window asks the shell about it once */
        hello_kind(":8.2", "Claude Code", "/usr/bin/lordos-mcp");
        clock_ms += 5000;
        int w0 = winfo_n, at = rec_n;
        for (int i = 0; i < 5; i++) { char *o = NULL; hands_call(":8.2", &rd, &o, NULL, NULL, &why); free(o); }
        CHECK(rec_n == at + 5 && winfo_n == w0 + 1, "five reads of one window in a burst: five records, the shell asked about the window once (%d)", winfo_n - w0);
    }
    /* a program nobody let in leaves nothing */
    {
        int at = rec_n;
        char *o = NULL;
        CHECK(hands_call(":9.9", &rd, &o, NULL, NULL, &why) == HANDS_E_DENIED && rec_n == at, "a connection that never said Hello leaves no record");
        free(o);
    }
    /* the person's own changes to the trail: a control record */
    hands_audit_trail("record-input", "on");
    CHECK(rec_cls == HANDS_RC_CONTROL && strstr(rec_last, "\"type\":\"trail\",\"agent\":\"person\",\"what\":\"record-input\",\"detail\":\"on\""), "turning the recording of typed text on: %s", rec_last);
    hands_audit_trail("clear", "files=3 bytes=1200");
    CHECK(rec_cls == HANDS_RC_CONTROL && strstr(rec_last, "\"what\":\"clear\""), "clearing: %s", rec_last);
    /* no agent call reads the trail, and its natives are the person's */
    static const char *const an_[] = { "hands.auditRead", "hands.auditInfo", "hands.auditSet", "hands.auditClear", "hands.auditExported", "hands.auditSentence", "hands.log" };
    int ok = 1;
    for (size_t i = 0; i < sizeof an_ / sizeof an_[0]; i++) ok &= hands_native_guard(an_[i]) == HANDS_G_REFUSE;
    CHECK(ok, "every native that reads, sets, clears or exports the trail is refused to an agent's input");
    for (int c = 0; c < HANDS_C_COUNT; c++) ok &= !strstr(hands_call_word(c), "audit") && !strstr(hands_call_word(c), "trail");
    CHECK(ok && HANDS_C_COUNT == 20, "no call of the bus is about the trail (and a new call must be looked at here: %d)", HANDS_C_COUNT);
    {   /* Why on the bus: parsed apart from the calls' table, so it is no call, has no risk and no rate */
        DMsg m;
        memset(&m, 0, sizeof m);
        HandsReq q;
        m.member = "Why"; m.sig = "s";
        CHECK(handsbus_parse(&m, &q) == -1, "Why is not one of the calls");
    }
    hands_stop("stop");
    hands_serve(0, NULL, 0);
    snprintf(tgt_app, sizeof tgt_app, "%s", ""); tgt_role[0] = tgt_name[0] = tgt_label[0] = tgt_title[0] = 0;
}

/* ---- Android apps (hands.h, handsdroid.h; 2026-12-25) ---- */
static int ap_id(void) {
    char *st = hands_status_json();
    const char *q = st ? strstr(st, "\"approve\":{\"id\":") : NULL;
    int id = q ? atoi(q + 16) : 0;
    free(st);
    return id;
}
static int st_has(const char *what) { char *st = hands_status_json(); int r = st && strstr(st, what); free(st); return r; }
/* a call that must wait for the person: 1 when it does */
static int waits_for(const char *bus, HandsReq *r) {
    char *o = NULL;
    int why = 0;
    clock_ms += 5000;
    int rc = hands_call(bus, r, &o, NULL, NULL, &why);
    free(o);
    if (rc != HANDS_E_PENDING) fprintf(stderr, "  (answered %d %s)\n", rc, hands_why_word(why));
    if (rc == HANDS_E_PENDING && !ap_id()) for (int i = 0; i < 6; i++) { clock_ms += 120; hands_tick(); }      /* an Android window: once it has held still */
    return rc == HANDS_E_PENDING && ap_id() > 0;
}
static int refused_with(const char *bus, HandsReq *r, int want) {
    int why = 0;
    clock_ms += 5000;
    int rc = call(bus, r, &why);
    if (rc != HANDS_E_REFUSED || why != want) fprintf(stderr, "  (answered %d %s)\n", rc, hands_why_word(why));
    return rc == HANDS_E_REFUSED && why == want;
}
static int goes(const char *bus, HandsReq *r) { int why = 0; clock_ms += 5000; int rc = call(bus, r, &why); if (rc) fprintf(stderr, "  (answered %d %s)\n", rc, hands_why_word(why)); return !rc; }
static void run_yes(void) { clock_ms += 200; hands_tick(); }
static void droid_win_set(int i, const char *pkg, int win, double x, double y, double w, double h) {
    memset(&droids[i], 0, sizeof droids[i]);
    droids[i].is = pkg ? 1 : -1;
    droids[i].own = 1;                  /* every layer in it is its own app's (wl/droidlayers.h) */
    snprintf(droids[i].pkg, sizeof droids[i].pkg, "%s", pkg ? pkg : "");
    droids[i].win = win; droids[i].node = 700 + i;
    droids[i].x = x; droids[i].y = y; droids[i].w = w; droids[i].h = h;
}
#define WA "com.whatsapp"
static void droid_fresh(int level) {
    hands_stop("stop");
    hands_unhold();
    hands_init(&host);
    hands_motion(HANDS_MODE_MACHINE, 0);
    hands_on_done(on_done);
    hands_serve(0, NULL, 0);
    hands_unhold();
    hands_serve(1, NULL, 0);
    hands_levels(level, level, 0);
    hands_droid_set(0, 0, NULL, 0);
    place_why = node_why = keys_why = focus_secure = dialog_open = focus_terminal = tgt_terminal = tgt_termact = pic_fail = always_fail = 0;
    memset(pic_sheet, 0, sizeof pic_sheet);
    memset(droids, 0, sizeof droids);
    memset(flags_of, 0, sizeof flags_of);
    same = 1;
    /* what the shell says of an Android app's window: a Linux app's that LordOS can't see into */
    tgt_code = focus_terminal = 1;
    snprintf(focus_win, sizeof focus_win, "linux#5");
    droid_win_set(0, WA, 5, 100, 100, 400, 200);
    droid_kb = 5;
    clock_ms += 20000;
}
static void droid(void) {
    CHECK(hdr_class(WA) == HDR_APP && hdr_class("com.termux") == HDR_CODE && hdr_class("com.termux.window") == HDR_CODE && hdr_class("com.termuxish") == HDR_APP &&
          hdr_class("org.fdroid.fdroid") == HDR_INSTALL && hdr_class("com.android.vending") == HDR_INSTALL && hdr_class("com.ghisler.android.TotalCommander") == HDR_INSTALL, "packages: apps, command lines, stores");
    static const char *const person[] = { "com.android.settings", "com.android.permissioncontroller", "com.google.android.permissioncontroller", "com.android.packageinstaller",
        "com.android.intentresolver", "com.android.credentialmanager", "com.google.android.gms", "org.microg.gms.ui", "com.android.systemui", "com.android.phone",
        "com.android.settings.intelligence", "COM.Android.Settings", "android", "", "com..x", "com.x;y", NULL };
    for (int i = 0; person[i]; i++) CHECK(hdr_class(person[i]) == HDR_PERSON, "the person's own: [%s]", person[i]);
    {
        uint8_t a[30 * 20 * 3] = { 0 }, b[30 * 20 * 3] = { 0 };
        CHECK(hdr_same_picture(a, b, 30, 20, 15, 10, 5, 5, 1) && !hdr_same_picture(a, b, 30, 20, NAN, 0, 5, 5, 1) && !hdr_same_picture(a, b, 30, 20, 500, 0, 5, 5, 1) &&
              !hdr_same_picture(NULL, b, 30, 20, 1, 1, 5, 5, 1) && !hdr_same_picture(a, b, 30, 20, 15, 10, 5, 5, NAN), "the picture check: same, no place, no picture, no scale");
        /* a caret passes, and for keys a clock's digit; a row that says something else, a small thing and a sheet don't */
        static uint8_t p[400 * 300 * 3], q[400 * 300 * 3];
        for (int y = 100; y < 128; y++) memset(q + (y * 400 + 200) * 3, 255, 2 * 3);
        CHECK(hdr_same_picture(p, q, 400, 300, 200, 110, 200, 40, 1) && hdr_same_picture(p, q, 400, 300, 0, 0, 0, 0, 1), "a blinking caret passes, around it and in the whole window");
        /* real text is thin: some 200 pixels of a row change, far under any share of the window */
        memset(q, 0, sizeof q);
        for (int i = 0; i < 200; i++) memset(q + ((104 + i * 7 % 12) * 400 + 60 + i * 13 % 70) * 3, 255, 3);
        CHECK(!hdr_same_picture(p, q, 400, 300, 90, 110, 200, 40, 1), "a row that became another under the click doesn't");
        CHECK(!hdr_same_picture(p, q, 400, 300, 260, 110, 200, 40, 1), "nor clicked where it has no words");
        CHECK(!hdr_same_picture(p, q, 400, 300, 0, 0, 0, 0, 1), "nor for keys: another chat's name");
        CHECK(hdr_same_picture(p, q, 400, 300, 90, 200, 200, 40, 1), "two rows further down it does");
        memset(q, 0, sizeof q);
        for (int y = 10; y < 26; y++) memset(q + (y * 400 + 380) * 3, 255, 10 * 3);
        CHECK(hdr_same_picture(p, q, 400, 300, 0, 0, 0, 0, 1) && !hdr_same_picture(p, q, 400, 300, 380, 18, 200, 40, 1), "a clock's digit passes for keys, not beside a click");
        for (int y = 200; y < 228; y++) memset(q + (y * 400 + 40) * 3, 255, 2 * 3);
        CHECK(!hdr_same_picture(p, q, 400, 300, 0, 0, 0, 0, 1), "two small changes far apart don't");
        memset(q, 0, sizeof q);
        for (int y = 64; y < 96; y++) memset(q + (y * 400 + 64) * 3, 200, 32 * 3);
        CHECK(!hdr_same_picture(p, q, 400, 300, 0, 0, 0, 0, 1) && !hdr_same_picture(p, q, 400, 300, 0, 0, 0, 0, .5), "a small button that came up doesn't for keys");
        CHECK(hdr_same_picture(p, q, 400, 300, 300, 250, 200, 40, 1), "and far from a click it does");
        memset(q, 0, sizeof q);
        for (int y = 20; y < 260; y++) memset(q + (y * 400 + 394) * 3, 200, 4 * 3);
        CHECK(hdr_same_picture(p, q, 400, 300, 0, 0, 0, 0, 1) && hdr_same_picture(p, q, 400, 300, 200, 100, 400, 40, 1), "a scrollbar that fades at the edge is no change");
        for (int y = 100; y < 112; y++) memset(q + (y * 400 + 340) * 3, 200, 50 * 3);
        CHECK(!hdr_same_picture(p, q, 400, 300, 0, 0, 0, 0, 1) && !hdr_same_picture(p, q, 400, 300, 200, 100, 400, 40, 1), "something that comes in from the edge is");
        for (int i = 0; i < 30 * 10 * 3; i++) b[i] = 90;
        CHECK(!hdr_same_picture(a, b, 30, 20, 15, 10, 5, 5, 1) && hdr_same_picture(a, b, 30, 20, 15, 18, 3, 3, 1) && !hdr_same_picture(a, b, 30, 20, 0, 0, 0, 0, 1), "changed under the click, not beside it");
    }
    HandsReq cl = { .call = HANDS_C_POINTER, .action = HANDS_P_LEFT, .x = 200, .y = 200, .x2 = -1, .y2 = -1 };
    HandsReq hv = cl; hv.action = HANDS_P_HOVER;
    HandsReq md = cl; md.action = HANDS_P_MIDDLE;
    HandsReq sc = { .call = HANDS_C_SCROLL, .x = 200, .y = 200, .dir = HANDS_DIR_DOWN, .amount = 2 };
    HandsReq dr = cl; dr.action = HANDS_P_DRAG; dr.x2 = 300; dr.y2 = 250;
    HandsReq dout = dr; dout.x2 = 700; dout.y2 = 600;
    HandsReq din = dr; din.x = 700; din.y = 600; din.x2 = 200; din.y2 = 200;
    HandsReq ty = { .call = HANDS_C_TYPE, .text = "hola", .text_len = 4 };
    HandsReq ky = { .call = HANDS_C_KEY, .text = "Return", .text_len = 6 };
    HandsReq sup = { .call = HANDS_C_KEY, .text = "super+h", .text_len = 7 };
    HandsReq pv = { .call = HANDS_C_KEY, .text = "ctrl+v", .text_len = 6 };
    HandsReq *all[] = { &cl, &hv, &sc, &dr, &ty, &ky };
    int why = 0;

    /* each level, with nothing allowed */
    static const int lv[] = { HANDS_L_READONLY, HANDS_L_SAFE, HANDS_L_APPROVE, HANDS_L_FULL };
    for (int l = 0; l < 4; l++) {
        droid_fresh(lv[l]);
        hello_kind(":a.1", "Claude Code", "/usr/bin/lordos-mcp");
        hands_answer(":a.1", 1);
        int b0 = buttons, t0 = typed, k0 = keys;
        for (size_t i = 0; i < sizeof all / sizeof all[0]; i++) {
            CHECK(refused_with(":a.1", all[i], lv[l] >= HANDS_L_APPROVE ? HANDS_WHY_DROID_APP : HANDS_WHY_POLICY), "%s, the switch off: input %zu refused", hands_level_word(lv[l]), i);
        }
        CHECK(buttons == b0 && typed == t0 && keys == k0 && !ap_id(), "and nothing was delivered or asked");
        CHECK(lv[l] == HANDS_L_READONLY || (strstr(rec_last, "\"flags\":[\"android\"]") && strstr(rec_last, "\"app\":\"" WA "\"")), "its record names the app: %s", rec_last);
        /* another app's screen drawn in the allowed app's window (a permission question, the installer), or an image that
         * doesn't say whose the layers are: refused at every level, never asked about */
        for (int own = -1; own <= 0; own++) {
            droids[0].own = own;
            int b1 = buttons, t1 = typed, k1 = keys;
            for (size_t i = 0; i < sizeof all / sizeof all[0]; i++)
                CHECK(refused_with(":a.1", all[i], lv[l] == HANDS_L_READONLY ? HANDS_WHY_POLICY : own ? HANDS_WHY_DROID_OVER : HANDS_WHY_DROID_BLIND) && !ap_id(), "%s, layers %d: input %zu refused", hands_level_word(lv[l]), own, i);
            CHECK(buttons == b1 && typed == t1 && keys == k1, "and nothing was delivered");
        }
        droids[0].own = 1;
        /* Android's own screens: at every level */
        droid_win_set(0, "com.android.settings", 6, 100, 100, 400, 200); droid_kb = 6;
        CHECK(refused_with(":a.1", &cl, lv[l] <= HANDS_L_READONLY ? HANDS_WHY_POLICY : HANDS_WHY_NEVER) && refused_with(":a.1", &ty, lv[l] <= HANDS_L_READONLY ? HANDS_WHY_POLICY : HANDS_WHY_NEVER), "%s: Android's Settings are the person's", hands_level_word(lv[l]));
        droid_win_set(0, NULL, 7, 100, 100, 400, 200); droid_kb = 7;
        CHECK(refused_with(":a.1", &cl, lv[l] <= HANDS_L_READONLY ? HANDS_WHY_POLICY : HANDS_WHY_NEVER), "%s: Android's own UI, no app's, is the person's", hands_level_word(lv[l]));
    }

    /* the switch on: the first action asks for the app */
    droid_fresh(HANDS_L_APPROVE);
    hands_droid_set(1, 1, NULL, 0);
    hello_kind(":a.2", "Claude Code", "/usr/bin/lordos-mcp");
    hands_answer(":a.2", 1);
    int b0 = buttons, dn = done_n;
    CHECK(waits_for(":a.2", &cl) && buttons == b0, "the first click waits for the person");
    CHECK(st_has("\"what\":\"app\",\"pkg\":\"" WA "\"") && st_has("\"each\":true") && st_has("\"class\":\"app\"") && st_has("\"terminal\":false") && !st_has("\"picture\":0"), "the prompt has the verified package and a picture");
    { int w = 0, h = 0; const uint8_t *p = hands_approve_picture(&w, &h, NULL); int lit = 0; for (int i = 0; p && i < w * h * 3; i++) lit += p[i] == 0xff;
      CHECK(p && w == 100 && lit > 20 && pic_node == 700, "the picture is that window's, with a ring where the click lands (%d)", lit); }
    int id = ap_id();
    CHECK(hands_approve_answer(id, 1) == -1 && ap_id() == id, "Allow once is no answer to it");
    CHECK(hands_approve_app(id + 9, HANDS_DA_OPEN, 0) == -1 && hands_approve_app(id, 7, 0) == -1, "nor another prompt's number, nor an unknown answer");
    CHECK(!hands_approve_app(id, HANDS_DA_NO, 1) && done_n == dn + 1 && done_rc == HANDS_E_REFUSED && done_why == HANDS_WHY_APPROVAL && buttons == b0, "Not now: refused");
    CHECK(refused_with(":a.2", &cl, HANDS_WHY_DROID_APP) && !ap_id(), "and it isn't asked again at once");
    clock_ms += HDR_REFUSED_MS;
    CHECK(waits_for(":a.2", &cl), "ten minutes later it may ask again");
    dn = done_n;
    CHECK(!hands_approve_app(ap_id(), HANDS_DA_OPEN, 1) && buttons == b0, "While it's open, before each click");
    run_yes();
    CHECK(done_n == dn + 1 && done_rc == HANDS_OK && buttons == b0 + 2, "the click they were shown goes, once");
    CHECK(strstr(rec_last, "\"approval\":\"yes\"") && strstr(rec_last, "\"app\":\"" WA "\"") && strstr(rec_all, "\"what\":\"android-open\",\"detail\":\"claude " WA "\""), "and both are in the trail: %s", rec_last);
    CHECK(st_has("\"androidOpen\":[{") && st_has("\"pkg\":\"" WA "\",\"ask\":true"), "Settings can show it");
    CHECK(goes(":a.2", &sc) && goes(":a.2", &hv), "scrolling and hovering don't ask again");
    CHECK(strstr(rec_last, "\"approval\":\"app\""), "their record says the app was allowed: %s", rec_last);
    b0 = buttons;
    CHECK(waits_for(":a.2", &cl) && st_has("\"what\":\"act\""), "the next click asks for itself");
    CHECK(hands_approve_app(ap_id(), HANDS_DA_ALWAYS, 0) == -1, "that prompt gives no more than the click");
    CHECK(!hands_approve_answer(ap_id(), 1), "yes");
    run_yes();
    CHECK(buttons == b0 + 2, "one click");
    CHECK(passed == 1 && passed_over == 0 && !hands_droid_passed(), "asked again as it is sent: a screen drawn since the last gate stops it (%d %d)", passed, passed_over);
    b0 = buttons;
    int m0 = moves;
    CHECK(waits_for(":a.2", &dr) && !hands_approve_answer(ap_id(), 1), "a drag inside asks once");
    run_yes();
    CHECK(buttons == b0 + 2 && moves > m0 + 4 && done_rc == HANDS_OK, "and goes");
    int t0 = typed;
    CHECK(waits_for(":a.2", &ty) && st_has("\"text\":\"hola\"") && !hands_approve_answer(ap_id(), 1), "text asks, shown whole");
    run_yes();
    CHECK(typed == t0 + 4, "and is typed");
    CHECK(refused_with(":a.2", &pv, HANDS_WHY_POLICY) && refused_with(":a.2", &md, HANDS_WHY_POLICY) && refused_with(":a.2", &sup, HANDS_WHY_POLICY), "a paste can't be shown: refused; a middle click and Android's own shortcuts too");
    CHECK(refused_with(":a.2", &dout, HANDS_WHY_MARK_WINDOW) && refused_with(":a.2", &din, HANDS_WHY_MARK_WINDOW) && !ap_id(), "a drag out of the app or into it: refused, never asked");

    /* attacks between the question and the answer */
    static const char *const what[] = { "another app's window under the point", "the window closed", "its package changed", "it moved", "a sheet came up under the click", "it went behind",
        "a permission question was drawn in it", "the image stopped saying whose its layers are" };
    for (int a = 0; a < 8; a++) {
        droid_win_set(0, WA, 5, 100, 100, 400, 200); droid_kb = 5; memset(&droids[1], 0, sizeof droids[1]);
        memset(pic_sheet, 0, sizeof pic_sheet);
        /* a window that closed or changed hands took its yes with it: the app is asked for again */
        CHECK(waits_for(":a.2", &cl) && !(st_has("\"what\":\"app\"") ? hands_approve_app(ap_id(), HANDS_DA_OPEN, 1) : hands_approve_answer(ap_id(), 1)), "asked and allowed");
        b0 = buttons; dn = done_n;
        if (a == 0) { droids[1] = droids[0]; droid_win_set(0, "org.other.app", 9, 150, 150, 200, 100); }
        if (a == 1) memset(&droids[0], 0, sizeof droids[0]);
        if (a == 2) snprintf(droids[0].pkg, sizeof droids[0].pkg, "org.other.app");
        if (a == 3) droids[0].x += 40;
        if (a == 4) { pic_sheet[0] = 5; pic_sheet[1] = 5; pic_sheet[2] = 95; pic_sheet[3] = 45; }
        if (a == 5) droid_kb = 0;
        if (a == 6) droids[0].own = -1;
        if (a == 7) droids[0].own = 0;
        run_yes();
        CHECK(buttons == b0 && done_n == dn + 1 && done_rc == HANDS_E_REFUSED && (done_why == HANDS_WHY_DROID_CHANGED || (a == 5 && done_why == HANDS_WHY_DROID_BEHIND) || (a == 6 && done_why == HANDS_WHY_DROID_OVER) || (a == 7 && done_why == HANDS_WHY_DROID_BLIND)), "%s: refused (%s)", what[a], hands_why_word(done_why));
        CHECK(strstr(rec_last, "\"app\":\"") && strstr(rec_last, "\"android\""), "and recorded with its app: %s", rec_last);
    }
    memset(pic_sheet, 0, sizeof pic_sheet);

    /* a second window of the app, or another app on top, is another question */
    droid_win_set(0, WA, 5, 100, 100, 400, 200); droid_kb = 5;
    droid_win_set(1, WA, 11, 600, 100, 300, 200);
    HandsReq c2 = cl; c2.x = 650;
    CHECK(refused_with(":a.2", &c2, HANDS_WHY_DROID_BEHIND), "a window behind is refused, never asked about");
    droid_kb = 11;
    CHECK(waits_for(":a.2", &c2) && st_has("\"what\":\"app\"") && !hands_approve_answer(ap_id(), 0), "While it's open was for one window");
    droid_kb = 5;
    /* stale numbers: the window closed; another one with its package has another number */
    droid_win_set(0, WA, 12, 100, 100, 400, 200); droid_kb = 12; memset(&droids[1], 0, sizeof droids[1]);
    CHECK(!st_has("\"pkg\":\"" WA "\",\"ask\""), "a window that closed leaves the list");
    CHECK(waits_for(":a.2", &cl) && st_has("\"what\":\"app\"") && !hands_approve_answer(ap_id(), 0), "and its successor asks");

    /* without asking for each click */
    CHECK(waits_for(":a.2", &cl) && !hands_approve_app(ap_id(), HANDS_DA_OPEN, 0), "allowed without asking each time");
    run_yes();
    b0 = buttons; t0 = typed;
    CHECK(goes(":a.2", &cl) && goes(":a.2", &dr) && goes(":a.2", &ty) && goes(":a.2", &ky) && goes(":a.2", &pv) && buttons > b0 && typed > t0, "clicks, drags, text, keys and a paste go");
    clip_secret = 1;
    CHECK(refused_with(":a.2", &pv, HANDS_WHY_SENSITIVE_CLIP), "never a paste of a secret");
    clip_secret = 0;
    CHECK(refused_with(":a.2", &sup, HANDS_WHY_POLICY) && refused_with(":a.2", &md, HANDS_WHY_POLICY) && refused_with(":a.2", &dout, HANDS_WHY_MARK_WINDOW), "what is refused stays refused");
    /* another client that only calls itself waydroid.…: a Linux app's window, whatever was allowed to the real one */
    memset(droids, 0, sizeof droids); droid_kb = 0;
    CHECK(waits_for(":a.2", &ty) && st_has("\"what\":\"\"") && !hands_approve_answer(ap_id(), 0) && refused_with(":a.2", &md, HANDS_WHY_POLICY), "a false waydroid window has a Linux app's rules, not the app's");
    /* an isolated app's own no, a prompt or the person's place win over any yes */
    droid_win_set(0, WA, 12, 100, 100, 400, 200); droid_kb = 12;
    place_why = HANDS_WHY_SYSTEM;
    CHECK(refused_with(":a.2", &cl, HANDS_WHY_SYSTEM), "a system prompt over the app: refused");
    place_why = 0;
    /* another connection, of the same kind, has none of it */
    hello_kind(":a.3", "Claude Code", "/usr/bin/lordos-mcp");
    hands_answer(":a.3", 1);
    CHECK(waits_for(":a.3", &cl) && st_has("\"what\":\"app\"") && !hands_approve_answer(ap_id(), 0), "the yes is that connection's");
    /* Android's own screen in the allowed one's place */
    droid_win_set(0, "com.android.permissioncontroller", 13, 100, 100, 400, 200); droid_kb = 13;
    CHECK(refused_with(":a.2", &cl, HANDS_WHY_NEVER) && refused_with(":a.2", &sc, HANDS_WHY_NEVER) && refused_with(":a.2", &ky, HANDS_WHY_NEVER), "a permission question of its own: never");
    droid_win_set(0, WA, 12, 100, 100, 400, 200); droid_kb = 12;
    /* the switch turned off, and on again: nothing is left */
    CHECK(waits_for(":a.2", &cl) && !hands_approve_app(ap_id(), HANDS_DA_OPEN, 0), "its window was gone for a while: asked for again");
    run_yes();
    CHECK(goes(":a.2", &cl), "allowed");
    hands_droid_set(1, 0, NULL, 0);
    CHECK(refused_with(":a.2", &cl, HANDS_WHY_DROID_APP), "the switch off: refused at once");
    hands_droid_set(1, 1, NULL, 0);
    CHECK(waits_for(":a.2", &cl) && st_has("\"what\":\"app\""), "on again: asked again");
    CHECK(!hands_approve_app(ap_id(), HANDS_DA_OPEN, 0), "yes");
    dn = done_n; b0 = buttons;
    hands_stop("stop");
    run_yes();
    CHECK(buttons == b0 && done_n == dn + 1 && done_rc == HANDS_E_STOPPED && !st_has("\"pkg\":\"" WA "\",\"ask\""), "Stop between the yes and the click: nothing goes, nothing is left");

    /* always, by kind */
    droid_fresh(HANDS_L_APPROVE);
    hands_droid_set(1, 1, NULL, 0);
    hello_kind(":a.4", "Someone", "/usr/bin/lordos-mcp");
    hands_answer(":a.4", 1);
    CHECK(waits_for(":a.4", &cl) && !hands_approve_app(ap_id(), HANDS_DA_ALWAYS, 0), "Always for this app");
    b0 = buttons;
    run_yes();
    CHECK(always_n == 1 && always_kind == HANDS_K_OTHER && !always_ask && !strcmp(always_pkg, WA) && buttons == b0 + 2, "kept in the grant for that kind");
    droid_win_set(0, WA, 21, 100, 100, 400, 200); droid_kb = 21;
    CHECK(goes(":a.4", &cl), "another window of it later: goes");
    HandsDroidAlways claude_only = { HANDS_K_CLAUDE, 0, WA };
    hands_droid_set(1, 1, &claude_only, 1);
    CHECK(waits_for(":a.4", &cl), "Claude's always is not another program's");
    always_fail = 1;
    CHECK(!hands_approve_app(ap_id(), HANDS_DA_ALWAYS, 0), "always, but it can't be kept");
    run_yes();
    CHECK(goes(":a.4", &cl) && st_has("\"pkg\":\"" WA "\",\"ask\":false"), "then it is while it's open");
    always_fail = 0;

    /* a command line in Android: each action asks whatever was answered, and a click too (its keyboard is drawn there) */
    droid_win_set(0, "com.termux", 31, 100, 100, 400, 200); droid_kb = 31;
    HandsDroidAlways tx = { HANDS_K_OTHER, 0, "com.termux" };
    hands_droid_set(1, 1, &tx, 1);
    CHECK(waits_for(":a.4", &ty) && st_has("\"what\":\"act\"") && st_has("\"class\":\"code\"") && st_has("\"terminal\":true") && !hands_approve_answer(ap_id(), 0), "Termux: text asks each time");
    CHECK(waits_for(":a.4", &cl) && !hands_approve_answer(ap_id(), 0) && goes(":a.4", &sc), "and a click; scrolling doesn't");
    HandsReq ml = { .call = HANDS_C_TYPE, .text = "a\nb\n", .text_len = 4 };
    CHECK(refused_with(":a.4", &ml, HANDS_WHY_POLICY), "what the prompt can't show whole is refused");
    /* the first action can't be shown whole: the app is asked for, the action isn't approved by it */
    droid_win_set(0, WA, 32, 100, 100, 400, 200); droid_kb = 32;
    t0 = typed;
    CHECK(waits_for(":a.4", &ml) && st_has("\"whole\":false") && !hands_approve_app(ap_id(), HANDS_DA_OPEN, 1), "long text first: the app is asked for, and the prompt says it isn't whole");
    run_yes();
    CHECK(typed == t0 && done_rc == HANDS_E_REFUSED && done_why == HANDS_WHY_POLICY, "a yes to the app types nothing the person didn't see");
    /* (security review, 2026-12-25, 1) whatever the yes says of the next actions, the one that wasn't shown never runs */
    static const int hows[] = { HANDS_DA_OPEN, HANDS_DA_ALWAYS };
    for (int i = 0; i < 2; i++) {
        droid_win_set(0, WA, 40 + i, 100, 100, 400, 200); droid_kb = 40 + i;
        hands_droid_set(1, 1, NULL, 0);
        t0 = typed; dn = done_n;
        CHECK(waits_for(":a.4", &ml) && st_has("\"whole\":false") && !hands_approve_app(ap_id(), hows[i], 0), "long text first, the yes without asking each time (%d)", i);
        run_yes();
        CHECK(typed == t0 && done_n == dn + 1 && done_rc == HANDS_E_REFUSED && done_why == HANDS_WHY_POLICY, "types nothing (typed %d)", typed - t0);
        CHECK(goes(":a.4", &ml) && typed > t0, "sent again, under the yes the person gave the app, it goes");
    }
    hands_droid_set(1, 1, NULL, 0);
    droid_win_set(0, WA, 42, 100, 100, 400, 200); droid_kb = 42;
    pic_fail = 1;
    CHECK(refused_with(":a.4", &cl, HANDS_WHY_APPROVAL) && refused_with(":a.4", &ty, HANDS_WHY_APPROVAL) && refused_with(":a.4", &ky, HANDS_WHY_APPROVAL) && refused_with(":a.4", &sc, HANDS_WHY_APPROVAL) && !ap_id(),
          "no picture: nothing is asked about, a click, a text, a key or a scroll");
    pic_fail = 0;
    /* a big window: the prompt gets what is around the click at its own size, the ring where it lands, and a drag gets it all */
    droid_win_set(0, WA, 43, 100, 100, 900, 600); droid_kb = 43;
    pic_big = 1;
    {
        HandsReq big = cl;
        static const double at[3][4] = { { 550, 400, 210, 130 }, { 110, 110, 10, 10 }, { 995, 695, 415, 255 } };
        for (int i = 0; i < 3; i++) {
            big.x = at[i][0]; big.y = at[i][1];
            CHECK(waits_for(":a.4", &big), "a click in a big window");
            int w = 0, h = 0;
            const uint8_t *p = hands_approve_picture(&w, &h, NULL);
            double sx = 0, sy = 0, n = 0;
            for (int j = 0; p && j < w * h; j++) if (p[j * 3] == 0xff) { sx += j % w; sy += j / w; n++; }
            CHECK(w == 420 && h == 260 && n > 0 && (i || (fabs(sx / n - at[0][2]) < 2 && fabs(sy / n - at[0][3]) < 2)), "its picture is what is around it (%dx%d, %.0f)", w, h, n);
            hands_approve_app(ap_id(), HANDS_DA_NO, 1);
            hands_droid_set(0, 0, NULL, 0); hands_droid_set(1, 1, NULL, 0);
        }
        big = dr; big.x2 = 800; big.y2 = 600;
        int w = 0, h = 0;
        CHECK(waits_for(":a.4", &big) && hands_approve_picture(&w, &h, NULL) && w == 900 && h == 600 && !hands_approve_app(ap_id(), HANDS_DA_NO, 1), "a drag's shows both ends");
        hands_droid_set(0, 0, NULL, 0); hands_droid_set(1, 1, NULL, 0);
    }
    pic_big = 0;
    droid_win_set(0, WA, 42, 100, 100, 400, 200); droid_kb = 42;
    /* Android has the camera or records: the person is asked nothing, at any level, and an app they allowed gets nothing */
    droid_busy_on = 1;
    CHECK(refused_with(":a.4", &cl, HANDS_WHY_NEVER) && !ap_id(), "while Android has the camera: refused, not asked");
    CHECK(refused_with(":a.4", &ky, HANDS_WHY_NEVER) && refused_with(":a.4", &sc, HANDS_WHY_NEVER), "keys and the wheel too");
    droid_busy_on = 0;
    /* the window is still being drawn when the call comes: nobody is asked until it holds still */
    {
        char *o = NULL;
        for (int never = 0; never < 2; never++) {
            hands_droid_set(0, 0, NULL, 0); hands_droid_set(1, 1, NULL, 0);
            clock_ms += 5000;
            CHECK(hands_call(":a.4", &cl, &o, NULL, NULL, &why) == HANDS_E_PENDING && !ap_id(), "not asked yet");
            int asked_at = 0;
            for (int i = 1; i <= 30 && !asked_at; i++) {
                if (never || i <= 8) { pic_sheet[0] = 5; pic_sheet[1] = 5; pic_sheet[2] = 40 + i; pic_sheet[3] = 45; }     /* it slides in */
                clock_ms += 120; hands_tick();
                if (ap_id()) asked_at = i;
                else CHECK(hands_approve_app(1, HANDS_DA_OPEN, 1) && hands_approve_answer(1, 1), "no answer before the question");
            }
            CHECK(never ? asked_at >= 20 && asked_at <= 22 : asked_at >= 11 && asked_at <= 13, "asked once it is still, or after the wait (%d: %d)", never, asked_at);
            b0 = buttons;
            CHECK(!hands_approve_app(ap_id(), HANDS_DA_OPEN, 1), "yes");
            run_yes();
            run_ms(3000);
            CHECK(done_rc == HANDS_OK && buttons == b0 + 2, "and what they saw is what it still is: it goes (%s)", hands_why_word(done_why));
            memset(pic_sheet, 0, sizeof pic_sheet);
        }
        hands_droid_set(0, 0, NULL, 0); hands_droid_set(1, 1, NULL, 0);
        clock_ms += 5000;
        dn = done_n; b0 = buttons;
        CHECK(hands_call(":a.4", &cl, &o, NULL, NULL, &why) == HANDS_E_PENDING, "a call");
        droid_win_set(0, NULL, 0, 0, 0, 0, 0); memset(&droids[0], 0, sizeof droids[0]);
        clock_ms += 120; hands_tick();
        CHECK(done_n == dn + 1 && done_rc == HANDS_E_REFUSED && done_why == HANDS_WHY_DROID_CHANGED && !ap_id() && buttons == b0, "its window closed meanwhile: refused, nobody asked");
        droid_win_set(0, WA, 42, 100, 100, 400, 200); droid_kb = 42;
        char e[700];
        CHECK(strstr(hands_error_text(HANDS_ERR_REFUSED, "android-changed", e, sizeof e), "no longer shows"), "its own words (%s)", e);
    }
    /* (3) the picture can't be made any more when the yes comes: no */
    HandsReq *each[] = { &cl, &ty, &ky, &dr, &sc };
    CHECK(waits_for(":a.4", &cl) && !hands_approve_app(ap_id(), HANDS_DA_OPEN, 1), "the app allowed, each action asked");
    run_yes();
    for (int i = 0; i < 4; i++) {
        CHECK(waits_for(":a.4", each[i]) && !hands_approve_answer(ap_id(), 1), "asked");
        pic_fail = 1;
        b0 = buttons; t0 = typed; int k0 = keys;
        run_yes();
        CHECK(done_rc == HANDS_E_REFUSED && done_why == HANDS_WHY_DROID_CHANGED && buttons == b0 && typed == t0 && keys == k0, "input %d without a picture to compare: refused", i);
        pic_fail = 0;
    }
    /* keys and text: a small thing anywhere in the window is a change */
    for (int i = 1; i < 3; i++) {
        CHECK(waits_for(":a.4", each[i]) && !hands_approve_answer(ap_id(), 1), "asked");
        pic_sheet[0] = 64; pic_sheet[1] = 0; pic_sheet[2] = 84; pic_sheet[3] = 10;       /* 4 % of it */
        t0 = typed; int k0 = keys;
        run_yes();
        CHECK(done_rc == HANDS_E_REFUSED && done_why == HANDS_WHY_DROID_CHANGED && typed == t0 && keys == k0, "a small sheet came up before the keys (%d): refused", i);
        memset(pic_sheet, 0, sizeof pic_sheet);
    }
    /* (2) human mode: the picture changes between the yes and the press, at each look of the way */
    hands_motion(HANDS_MODE_HUMAN, 0);
    for (int i = 0; i < 4; i++) for (int at = 1; at <= 3; at++) {
        CHECK(waits_for(":a.4", each[i]) && !hands_approve_answer(ap_id(), 1), "asked in human mode");
        b0 = buttons; t0 = typed; dn = done_n;
        run_yes();                                          /* the first look passes, the cursor sets off (keys: they go now) */
        if (each[i]->call == HANDS_C_KEY) { CHECK(done_rc == HANDS_OK, "a key has no way to go"); break; }
        static const int sheet[4] = { 5, 5, 95, 45 };
        memcpy(pic_change_to, sheet, sizeof sheet);
        pic_change_at = at;
        run_ms(8000);
        int looks = pic_change_at;                          /* 0: that look happened */
        pic_change_at = 0;
        memset(pic_sheet, 0, sizeof pic_sheet);
        if (looks) CHECK(done_rc == HANDS_OK, "no such look: it went as shown (%d, %d)", i, at);
        else CHECK(done_n == dn + 1 && done_rc == HANDS_E_REFUSED && done_why == HANDS_WHY_DROID_CHANGED && buttons == b0 && typed == t0, "input %d: the window changed at look %d on the way: nothing pressed (%s)", i, at, hands_why_word(done_why));
        if (at == 1 && each[i]->call == HANDS_C_POINTER) CHECK(!looks, "at least one look comes after the cursor set off (%d)", i);
    }
    /* unchanged, the same go; what the action itself changes doesn't stop it */
    for (int i = 0; i < 4; i++) {
        if (each[i]->call == HANDS_C_KEY) continue;
        CHECK(waits_for(":a.4", each[i]) && !hands_approve_answer(ap_id(), 1), "asked in human mode");
        run_yes();
        run_ms(8000);
        CHECK(done_rc == HANDS_OK, "input %d goes when nothing changed (%s)", i, hands_why_word(done_why));
    }
    CHECK(waits_for(":a.4", &ty) && !hands_approve_answer(ap_id(), 1), "text once more");
    t0 = typed;
    run_yes();
    for (int i = 0; i < 160 && typed == t0; i++) run_ms(50);
    pic_sheet[0] = 5; pic_sheet[1] = 5; pic_sheet[2] = 95; pic_sheet[3] = 45;
    run_ms(8000);
    CHECK(typed == t0 + 4 && done_rc == HANDS_OK, "text in half: the app drew what it got, the rest goes");
    memset(pic_sheet, 0, sizeof pic_sheet);
    /* the window taken by another app between the press and the release of a drag: it isn't dropped there */
    CHECK(waits_for(":a.4", &dr) && !hands_approve_answer(ap_id(), 1), "a drag");
    b0 = buttons;
    run_yes();
    for (int i = 0; i < 160 && buttons == b0; i++) run_ms(20);
    CHECK(buttons == b0 + 1, "pressed");
    droids[1] = droids[0];
    droid_win_set(0, "org.other.app", 60, 250, 200, 250, 100); droid_kb = 60;
    run_ms(8000);
    CHECK(done_rc == HANDS_E_REFUSED && buttons == b0 + 2, "another app came over the drop's place: refused, the button let go where the drag began (%s)", hands_why_word(done_why));
    memset(&droids[1], 0, sizeof droids[1]);
    /* a scroll that was the first action, in human mode: another app under it half-way */
    droid_win_set(0, WA, 61, 100, 100, 400, 200); droid_kb = 61;
    sc.amount = 8;
    CHECK(waits_for(":a.4", &sc) && !hands_approve_app(ap_id(), HANDS_DA_OPEN, 1), "a scroll first");
    run_yes();
    run_ms(8000);
    CHECK(done_rc == HANDS_OK, "scrolls (%s)", hands_why_word(done_why));
    /* set_value has no ref in an Android window; a node of it is refused, never asked */
    hands_motion(HANDS_MODE_MACHINE, 0);
    HandsReq sv = { .call = HANDS_C_SETVALUE, .ref = "ref_1", .text = "x", .text_len = 1 };
    { int w2 = 0; clock_ms += 5000; int src = call(":a.4", &sv, &w2); CHECK(src == HANDS_E_REFUSED && !ap_id(), "set_value: refused, never asked (%s)", hands_why_word(w2)); }
    droid_win_set(0, WA, 33, 100, 100, 400, 200); droid_kb = 33;
    /* human mode: the same questions, and the window looked at again when the glide arrives */
    droid_win_set(0, WA, 33, 100, 100, 400, 200); droid_kb = 33;
    hands_motion(HANDS_MODE_HUMAN, 0);
    CHECK(waits_for(":a.4", &cl) && !hands_approve_app(ap_id(), HANDS_DA_OPEN, 0), "human mode asks too");
    b0 = buttons; dn = done_n;
    run_yes();
    CHECK(buttons == b0 && done_n == dn, "the cursor is on its way");
    droids[1] = droids[0];
    droid_win_set(0, "org.other.app", 34, 100, 100, 400, 200); droid_kb = 34;
    run_ms(4000);
    CHECK(buttons == b0 && done_n == dn + 1 && done_rc == HANDS_E_REFUSED && done_why == HANDS_WHY_DROID_CHANGED, "another app came to the front during the glide: refused (%s)", hands_why_word(done_why));
    droid_win_set(0, WA, 33, 100, 100, 400, 200); droid_kb = 33; memset(&droids[1], 0, sizeof droids[1]);
    char *o = NULL;
    CHECK(hands_call(":a.4", &dr, &o, NULL, NULL, &why) == HANDS_E_PENDING && !ap_id(), "a drag in human mode");
    free(o);
    dn = done_n;
    run_ms(6000);
    CHECK(done_n == dn + 1 && done_rc == HANDS_OK && buttons == b0 + 2, "goes and lets go (%s)", hands_why_word(done_why));
    /* the person's own input stops it */
    CHECK(hands_call(":a.4", &cl, &o, NULL, NULL, &why) == HANDS_E_PENDING, "a click under way");
    b0 = buttons;
    hands_person_input();
    CHECK(done_rc == HANDS_E_ACTIVE && buttons == b0, "the person moved: it stops");

    /* (2026-12-28) level full: one yes for each app too; after it no action is asked for */
    droid_fresh(HANDS_L_FULL);
    hands_droid_set(1, 1, NULL, 0);
    hello_kind(":a.5", "Someone", "/usr/bin/lordos-mcp");
    hands_answer(":a.5", 1);
    sc.amount = 2;
    b0 = buttons; t0 = typed;
    int k0 = keys;
    for (size_t i = 0; i < sizeof all / sizeof all[0]; i++) {
        CHECK(waits_for(":a.5", all[i]) && st_has("\"what\":\"app\",\"pkg\":\"" WA "\"") && st_has("\"each\":false") && st_has("\"always\":true") && st_has("\"whole\":true"), "full: input %zu asks for the app first", i);
        CHECK(buttons == b0 && typed == t0 && keys == k0, "and nothing goes before the answer");
        CHECK(hands_approve_answer(ap_id(), 1) == -1 && !hands_approve_app(ap_id(), HANDS_DA_NO, 0) && done_rc == HANDS_E_REFUSED && done_why == HANDS_WHY_APPROVAL, "Not now: refused");
        CHECK(refused_with(":a.5", all[i], HANDS_WHY_DROID_APP) && !ap_id(), "and not asked again at once");
        hands_droid_set(0, 0, NULL, 0); hands_droid_set(1, 1, NULL, 0);
    }
    /* what the prompt can't show asks for the app as well, and that yes doesn't run it */
    HandsReq *hidden[] = { &pv, &md, &sup, &ml };
    for (int i = 0; i < 4; i++) {
        CHECK(waits_for(":a.5", hidden[i]) && st_has("\"what\":\"app\"") && st_has("\"whole\":false") && !hands_approve_app(ap_id(), HANDS_DA_OPEN, 0), "full: action %d that can't be shown asks for the app", i);
        dn = done_n;
        run_yes();
        CHECK(done_n == dn + 1 && done_rc == HANDS_E_REFUSED && done_why == HANDS_WHY_POLICY && buttons == b0 && typed == t0 && keys == k0, "and isn't run by that yes");
        CHECK(goes(":a.5", hidden[i]) && !ap_id(), "sent again it goes");
        b0 = buttons; t0 = typed; k0 = keys;
        hands_droid_set(0, 0, NULL, 0); hands_droid_set(1, 1, NULL, 0);
    }
    /* the yes: the action shown goes once, and then none asks, a click behind another window neither */
    CHECK(waits_for(":a.5", &cl) && !hands_approve_app(ap_id(), HANDS_DA_OPEN, 0), "While it's open");
    b0 = buttons;
    run_yes();
    CHECK(done_rc == HANDS_OK && buttons == b0 + 2 && strstr(rec_last, "\"approval\":\"yes\""), "the click goes, once: %s", rec_last);
    CHECK(st_has("\"pkg\":\"" WA "\",\"ask\":true"), "kept as asking, for when the level is lowered");
    for (size_t i = 0; i < sizeof all / sizeof all[0]; i++) CHECK(goes(":a.5", all[i]) && !ap_id(), "full, the app allowed: input %zu goes unasked", i);
    CHECK(strstr(rec_last, "\"approval\":\"app\"") && strstr(rec_last, "\"flags\":[\"android\"]") && strstr(rec_last, "\"app\":\"" WA "\""), "its record says the app was allowed: %s", rec_last);
    CHECK(goes(":a.5", &pv) && goes(":a.5", &md) && goes(":a.5", &sup) && goes(":a.5", &ml), "a paste, a middle click, a shortcut and long text too");
    droid_kb = 0;
    CHECK(goes(":a.5", &cl), "and a click on its window behind another");
    droid_kb = 5;
    /* what no level allows stays refused after the yes */
    CHECK(refused_with(":a.5", &dout, HANDS_WHY_MARK_WINDOW) && refused_with(":a.5", &din, HANDS_WHY_MARK_WINDOW), "a drag out of it or into it");
    clip_secret = 1;
    CHECK(refused_with(":a.5", &pv, HANDS_WHY_SENSITIVE_CLIP), "a paste of a secret");
    clip_secret = 0;
    droids[0].own = -1;
    CHECK(refused_with(":a.5", &cl, HANDS_WHY_DROID_OVER), "another app's screen in it");
    droids[0].own = 0;
    CHECK(refused_with(":a.5", &cl, HANDS_WHY_DROID_BLIND), "an image that doesn't tell");
    droids[0].own = 1;
    droid_busy_on = 1;
    CHECK(refused_with(":a.5", &cl, HANDS_WHY_NEVER) && !ap_id(), "while Android has the camera");
    droid_busy_on = 0;
    /* the level lowered: each action asks again, and Settings can't have kept a "don't ask" from here */
    hands_levels(HANDS_L_APPROVE, HANDS_L_APPROVE, 0);
    CHECK(waits_for(":a.5", &cl) && st_has("\"what\":\"act\"") && !hands_approve_answer(ap_id(), 0), "at approve each action asks");
    hands_levels(HANDS_L_FULL, HANDS_L_FULL, 0);
    /* another app, another window of this one and another connection are other questions */
    droid_win_set(0, "org.other.app", 51, 100, 100, 400, 200); droid_kb = 51;
    CHECK(waits_for(":a.5", &cl) && st_has("\"pkg\":\"org.other.app\"") && !hands_approve_app(ap_id(), HANDS_DA_NO, 0), "another app asks");
    droid_win_set(0, WA, 52, 100, 100, 400, 200); droid_kb = 52;
    CHECK(waits_for(":a.5", &cl) && !hands_approve_app(ap_id(), HANDS_DA_ALWAYS, 0), "another window of it asks");
    run_yes();
    CHECK(always_ask == 1 && !strcmp(always_pkg, WA), "Always is kept, as asking");
    droid_win_set(0, WA, 53, 100, 100, 400, 200); droid_kb = 53;
    CHECK(goes(":a.5", &cl) && goes(":a.5", &ty) && !ap_id(), "and holds for its next window");
    hands_droid_set(1, 1, NULL, 0);
    /* a command line: the app is asked for, its actions aren't */
    droid_win_set(0, "com.termux", 54, 100, 100, 400, 200); droid_kb = 54;
    CHECK(waits_for(":a.5", &ty) && st_has("\"class\":\"code\"") && st_has("\"what\":\"app\"") && !hands_approve_app(ap_id(), HANDS_DA_OPEN, 1), "Termux asks for the app");
    run_yes();
    CHECK(done_rc == HANDS_OK && goes(":a.5", &ty) && goes(":a.5", &cl) && !ap_id(), "then nothing asks");
    /* the window changed between the question and the yes: nothing goes */
    droid_win_set(0, WA, 55, 100, 100, 400, 200); droid_kb = 55;
    CHECK(waits_for(":a.5", &cl) && !hands_approve_app(ap_id(), HANDS_DA_OPEN, 0), "asked");
    snprintf(droids[0].pkg, sizeof droids[0].pkg, "org.other.app");
    b0 = buttons;
    run_yes();
    CHECK(buttons == b0 && done_rc == HANDS_E_REFUSED && done_why == HANDS_WHY_DROID_CHANGED, "another app in that window: refused");
    droid_win_set(0, WA, 56, 100, 100, 400, 200); droid_kb = 56;
    pic_fail = 1;
    CHECK(refused_with(":a.5", &cl, HANDS_WHY_APPROVAL) && !ap_id(), "no picture: the app isn't asked about");
    pic_fail = 0;
    CHECK(waits_for(":a.5", &cl) && !hands_approve_app(ap_id(), HANDS_DA_OPEN, 0), "asked");
    run_yes();
    hands_droid_set(0, 0, NULL, 0);
    CHECK(refused_with(":a.5", &cl, HANDS_WHY_DROID_APP) && !ap_id(), "the switch turned off: refused at full too");
    /* never from an agent's own input */
    CHECK(hands_native_guard("hands.approveApp") == HANDS_G_REFUSE && hands_native_guard("hands.androidForget") == HANDS_G_REFUSE && hands_native_guard("hands.confirm") == HANDS_G_REFUSE, "no agent answers for the person");
    hands_droid_set(0, 0, NULL, 0);
    memset(droids, 0, sizeof droids);
    tgt_code = focus_terminal = 0;
    focus_win[0] = 0;
    droid_kb = 0;
    hands_motion(HANDS_MODE_MACHINE, 0);
    hands_stop("stop");
    hands_unhold();
    hands_levels(0, 0, 0);
}

/* the grant's Android part: the switches and "Always for this app" (handsgrant.h) */
static void droid_grant(void) {
    snprintf(grant_home, sizeof grant_home, "/tmp/hands-grant-XXXXXX");
    CHECK(mkdtemp(grant_home) != NULL, "a home for the grant");
    char dir[200];
    static const char *const parts[] = { "/.local", "/.local/state", "/.local/state/lordos", HANDSGRANT_DIR };
    for (int i = 0; i < 4; i++) { snprintf(dir, sizeof dir, "%s%s", grant_home, parts[i]); mkdir(dir, 0700); }
#define TK "token=aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\n"
#define V2 "\non=1\nother=safe\nclaude=approve\nalma=readonly\nalma-use=0\n"
    grant_can_lock = 1;
    grant_file("grant", "lordos-hands-grant 2" V2 TK);
    handsgrant_init(&grant_host);
    const HandsGrant *g = handsgrant_get();
    CHECK(g->on && !g->android[0] && !g->android[1] && !g->napps, "a version 2 grant: on, Android off for everyone");
    CHECK(handsgrant_app_add(HANDS_K_CLAUDE, WA, 1) == -1, "no app is kept with the switch off");
    HandsGrant w = *g;
    w.android[HANDS_K_CLAUDE] = 1;
    w.napps = 1; w.app[0].kind = HANDS_K_CLAUDE; snprintf(w.app[0].pkg, sizeof w.app[0].pkg, "org.smuggled");
    CHECK(handsgrant_lower(&w) == -1 && !handsgrant_get()->android[HANDS_K_CLAUDE], "turning it on is never a lowering");
    CHECK(!handsgrant_ask(&w) && !handsgrant_get()->android[HANDS_K_CLAUDE] && handsgrant_verified(handsgrant_gen()) == 1, "it waits for the password");
    CHECK(handsgrant_get()->android[HANDS_K_CLAUDE] && !handsgrant_get()->android[HANDS_K_OTHER] && !handsgrant_get()->napps, "on for Claude Code only, and a change asked for brings no app with it");
    unsigned gen = handsgrant_applied();
    CHECK(!handsgrant_app_add(HANDS_K_CLAUDE, WA, 1) && !handsgrant_app_add(HANDS_K_CLAUDE, "org.telegram.messenger", 0) && !handsgrant_app_add(HANDS_K_CLAUDE, WA, 0), "two apps, one answered twice");
    CHECK(handsgrant_app_add(HANDS_K_OTHER, WA, 0) == -1 && handsgrant_app_add(HANDS_K_ALMA, WA, 0) == -1 && handsgrant_app_add(HANDS_K_CLAUDE, "com.android.settings", 0) == -1 &&
          handsgrant_app_add(HANDS_K_CLAUDE, "a\nb.c", 0) == -1, "never another kind's, Alma's, Android's Settings or a broken name");
    CHECK(grant_seen.napps == 2 && !grant_seen.app[0].ask && handsgrant_applied() == gen, "the host hears of them; nothing Alma was doing ends");
    handsgrant_init(&grant_host);
    CHECK(handsgrant_get()->on && handsgrant_get()->napps == 2 && !strcmp(handsgrant_get()->app[1].pkg, "org.telegram.messenger"), "they outlive the session");
    CHECK(!handsgrant_app_drop(HANDS_K_CLAUDE, WA) && handsgrant_app_drop(HANDS_K_CLAUDE, WA) == -1 && handsgrant_get()->napps == 1, "one taken back, once");
    for (int i = 0; i < HDR_ALWAYS + 3; i++) { char p[40]; snprintf(p, sizeof p, "org.many.app%d", i); handsgrant_app_add(HANDS_K_CLAUDE, p, 1); }
    handsgrant_init(&grant_host);
    CHECK(handsgrant_get()->on && handsgrant_get()->napps == HDR_ALWAYS, "the list has an end, and a full one is read back (%d)", handsgrant_get()->napps);
    HandsGrant off = *handsgrant_get();
    off.android[HANDS_K_CLAUDE] = 0;
    CHECK(handsgrant_lower(&off) == 1 && !handsgrant_get()->napps, "the switch off forgets its apps");
    static const char *const bad[] = {
        "lordos-hands-grant 3" V2 "android-other=0\nandroid-claude=0\n" TK "app=claude ask com.whatsapp\n",       /* its switch is off */
        "lordos-hands-grant 3" V2 "android-other=0\nandroid-claude=1\n" TK "app=alma ask com.whatsapp\n",
        "lordos-hands-grant 3" V2 "android-other=0\nandroid-claude=1\n" TK "app=claude ask com.whatsapp",
        "lordos-hands-grant 3" V2 "android-other=0\nandroid-claude=1\n" TK "app=claude  ask com.whatsapp\n",
        "lordos-hands-grant 3" V2 "android-other=0\nandroid-claude=1\n" TK "app=claude maybe com.whatsapp\n",
        "lordos-hands-grant 3" V2 "android-other=0\nandroid-claude=1\n" TK "app=claude ask what\n",
        "lordos-hands-grant 3" V2 "android-other=0\nandroid-claude=2\n" TK, "lordos-hands-grant 2" V2 "android-other=0\nandroid-claude=1\n" TK, "lordos-hands-grant 3" V2 TK };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        grant_file("grant", bad[i]);
        handsgrant_reload();
        CHECK(!handsgrant_get()->on && !handsgrant_get()->android[1] && !handsgrant_get()->napps, "a grant file nobody of ours wrote (%zu): off", i);
    }
    grant_file("grant", "lordos-hands-grant 3" V2 "android-other=0\nandroid-claude=1\n" TK "app=claude ask com.whatsapp\n");
    handsgrant_reload();
    CHECK(handsgrant_get()->on && handsgrant_get()->napps == 1, "and one of ours: on");
    grant_can_lock = 0;
}

int main(void) {
    pure();
    motion();
    policy();
    human_mode();
    waits();
    turns();
    grants();
    fuzz();
    on_bus();
    pidfds();
    marks();
    boxes();
    popups();
    app_tree_tests();
    app_hit_tests();
    mcp();
    native_guard();
    levels();
    persistent_grant();
    events();
    audit_trail();
    grant_format_step();
    alma_client();
    droid();
    droid_grant();
    /* what runs inside the agent's delivered input and inside a shell call made for it is the agent's whatever its origin */
    CHECK(move_delivering, "an agent's move is delivered as the agent's (hands_delivering)");
    CHECK(shell_delivering, "a shell call made for the agent (resolve, set_value…) runs as the agent's, even a shell timer's origin refused");
    printf("hands-test: %d passed, %d failed\n", passes, fails);
    return fails ? 1 : 0;
}
