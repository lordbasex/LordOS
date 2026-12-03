/* mcp.c — lordos-mcp's pure parts (see mcp.h) */
#include "mcp.h"
#include "hands.h"
#include "../sec/json.h"

#include <errno.h>
#include <limits.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>

static const char TOOLS[] =
"{\"tools\":["
"{\"name\":\"windows_context\",\"description\":\"List the open windows of the LordOS desktop: id, app, title, display, focused, minimized, kind (native, linux, package) and frame. Start here, as tabs_context in a browser.\","
"\"inputSchema\":{\"type\":\"object\",\"properties\":{}}},"
"{\"name\":\"open_app\",\"description\":\"Open an app by its id or its name (\\\"notes\\\", \\\"Files\\\"). Returns the new window's id.\","
"\"inputSchema\":{\"type\":\"object\",\"properties\":{\"app\":{\"type\":\"string\"}},\"required\":[\"app\"]}},"
"{\"name\":\"open_path\",\"description\":\"Open a file or folder of the home folder or a disk in its default app, through LordOS's own safe open path (a file that would run code is only shown in Files).\","
"\"inputSchema\":{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\",\"description\":\"absolute path\"}},\"required\":[\"path\"]}},"
"{\"name\":\"close_window\",\"description\":\"Close a window (the app may ask about unsaved changes).\","
"\"inputSchema\":{\"type\":\"object\",\"properties\":{\"window_id\":{\"type\":\"string\"}},\"required\":[\"window_id\"]}},"
"{\"name\":\"read_window\",\"description\":\"Read a window's UI as a tree: one line per button, field, menu, list row, checkbox, tab or text, with its role, name, state, value (never a password's) and box (@x,y wxh in desktop points), and a ref_N to act on. window_id \\\"\\\" is the window in front (with the menu bar and open menus), \\\"desktop\\\" every window. A LordOS app in its own process (Mail, Calendar, Contacts, Passwords…) is read the same way: its lines hang under its `app` line and their refs work as any other. A Linux app's window has no tree: take a screenshot of it.\","
"\"inputSchema\":{\"type\":\"object\",\"properties\":{\"window_id\":{\"type\":\"string\"},\"filter\":{\"type\":\"string\",\"enum\":[\"all\",\"interactive\"]},\"depth\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":60}}}},"
"{\"name\":\"find\",\"description\":\"Find UI elements by words (\\\"save button\\\", \\\"search field\\\", \\\"Import\\\") in a window or the desktop; returns matching lines with their refs.\","
"\"inputSchema\":{\"type\":\"object\",\"properties\":{\"window_id\":{\"type\":\"string\"},\"query\":{\"type\":\"string\"}},\"required\":[\"query\"]}},"
"{\"name\":\"computer\",\"description\":\"Use the mouse and keyboard and see the screen, through LordOS's own input path. Actions: screenshot (target \\\"display\\\", \\\"display:<id>\\\" or \\\"window:<id>\\\"), left_click, right_click, middle_click, double_click, triple_click, hover (at ref or coordinate), left_click_drag (start_coordinate to coordinate), type (text), key (text: chords such as \\\"ctrl+s\\\", \\\"Return\\\", \\\"ctrl+a Delete\\\"; repeat), scroll (ref or coordinate, scroll_direction, scroll_amount), zoom (region [x0, y0, x1, y1]: a closer screenshot; screenshot and zoom take save, a file name, to also write the capture at its full resolution, with the same black areas, as ~/Pictures/LordOS QA/<save>.png for the person), wait (duration seconds, at most 10). Coordinates are pixels of the last screenshot (desktop points before any). Password fields, permission and password prompts and the lock screen are never reachable; the person's own input pauses you for a few seconds. The person sees your own violet cursor: in human mode (the live desktop's default) it glides to each target, hovers, then acts, and types at a person's pace; in machine mode every action is at once and the cursor only flashes where it lands. mode sets it for this call; hands_mode for the session. Your cursor is never in your screenshots. Typing or pasting into a terminal runs code: at level approve LordOS asks the person first and shows them the text, so send a terminal one line of at most 160 bytes at a time; at level safe it is refused. A refusal starts with its kind in brackets: [policy] your level never allows it: do not retry or look for another way, tell the person (they set levels in Settings > AI > Hands); [approval] the person was asked and did not say yes: do not repeat it unless they ask you to; [person-only] the person's own place or step: call handoff; [obscured], [stale-ref], [not-found]: read the window again and retry; [app-settling], [user-active], [rate-limited], [busy]: wait a moment and retry; [stopped], [denied], [off]: stop and ask the person.\","
"\"inputSchema\":{\"type\":\"object\",\"properties\":{"
"\"action\":{\"type\":\"string\",\"enum\":[\"screenshot\",\"left_click\",\"right_click\",\"middle_click\",\"double_click\",\"triple_click\",\"hover\",\"left_click_drag\",\"type\",\"key\",\"scroll\",\"zoom\",\"wait\"]},"
"\"ref\":{\"type\":\"string\"},\"coordinate\":{\"type\":\"array\",\"items\":{\"type\":\"number\"},\"minItems\":2,\"maxItems\":2},"
"\"start_coordinate\":{\"type\":\"array\",\"items\":{\"type\":\"number\"},\"minItems\":2,\"maxItems\":2},"
"\"text\":{\"type\":\"string\"},\"repeat\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":20},"
"\"scroll_direction\":{\"type\":\"string\",\"enum\":[\"up\",\"down\",\"left\",\"right\"]},\"scroll_amount\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":30},"
"\"region\":{\"type\":\"array\",\"items\":{\"type\":\"number\"},\"minItems\":4,\"maxItems\":4},"
"\"duration\":{\"type\":\"number\",\"minimum\":0,\"maximum\":10},\"target\":{\"type\":\"string\"},"
"\"save\":{\"type\":\"string\",\"description\":\"screenshot and zoom: also save the capture at full resolution (the same black areas) as ~/Pictures/LordOS QA/<save>.png; a bare file name (letters, digits, spaces, . _ -), never a path; an existing file is never replaced\"},"
"\"mode\":{\"type\":\"string\",\"enum\":[\"human\",\"machine\"],\"description\":\"how this action moves: human (a visible glide, a hover, a person's typing pace) or machine (at once)\"}},\"required\":[\"action\"]}},"
"{\"name\":\"set_value\",\"description\":\"Set a control's value directly: a text field or text area (the text), a checkbox or switch (true/false), a pop-up or option list (an option's value or label), a slider (a number). Never a password field.\","
"\"inputSchema\":{\"type\":\"object\",\"properties\":{\"ref\":{\"type\":\"string\"},\"value\":{\"type\":[\"string\",\"boolean\",\"number\"]},"
"\"mode\":{\"type\":\"string\",\"enum\":[\"human\",\"machine\"]}},\"required\":[\"ref\",\"value\"]}},"
"{\"name\":\"hands_mode\",\"description\":\"Choose how your actions move for the rest of this session: human (your cursor glides to each target, hovers, then acts; text at a person's pace; the person can follow you) or machine (every action at once; the cursor only flashes where it lands; faster). default goes back to the desktop's choice (Settings, human on the live desktop, machine on a --headless QA desktop).\","
"\"inputSchema\":{\"type\":\"object\",\"properties\":{\"mode\":{\"type\":\"string\",\"enum\":[\"human\",\"machine\",\"default\"]}},\"required\":[\"mode\"]}},"
"{\"name\":\"read_app_log\",\"description\":\"Read an app's own log lines (its log file, a web app's, or its lines of the shell's log), optionally only those holding a pattern.\","
"\"inputSchema\":{\"type\":\"object\",\"properties\":{\"app\":{\"type\":\"string\"},\"pattern\":{\"type\":\"string\"},\"max_lines\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":400}},\"required\":[\"app\"]}},"
"{\"name\":\"events\",\"description\":\"What happened on the desktop since you last asked, as closed words with no content: a window opened, closed, focused, minimized or restored (app and window id), a dialog or a sheet opened or closed in a window, a system prompt shown or gone, a notification arrived (the app only), an app's own events (Mail: a message arrived, a send finished...), and Hands' own (a level changed, an approval asked or answered, the person's turn started or ended, a window lent or returned). Use it instead of a screenshot to find out whether something happened, and with wait to wait for it (after a click that opens a dialog, after closing one, while something loads): it returns as soon as an event comes. An event never says what a window shows: read_window or a screenshot for that. Without after it continues from the last event you were given; missed counts events that were dropped before you read them (then look at the desktop again).\","
"\"inputSchema\":{\"type\":\"object\",\"properties\":{\"after\":{\"type\":\"integer\",\"minimum\":0,\"description\":\"a sequence number: only events after it\"},\"wait\":{\"type\":\"number\",\"minimum\":0,\"maximum\":10,\"description\":\"seconds to wait for the next event when there is none yet\"},\"max\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":100}}}},"
"{\"name\":\"handoff\",\"description\":\"Pass the turn to the person for a step only they may do, then go on by yourself: a sign-in on a web page, typing a password, a person-only page or app (any Refused (hidden-from-agent), Refused (password), Refused (protected-dialog) or Refused (final-action)), a dialog only they may confirm, the final button of a task. Do everything you can first, then call this instead of giving up or asking in the chat. LordOS shows your message in an amber Your turn card on the display of that window (the person can move it), under your name, with Done, continue and Stop, and plays a sound. Write the message as short numbered steps, one per line (at most 6 lines), in the person's language, plain text. point_ref (a ref from read_window or find) or point_coordinate marks the exact control the person must press with a pulsing ring, and the card says to press the marked button: use it for every final button. picture adds a small picture of the window (as you may see it) with that mark on it. grant asks the person to lend you a person-only window (Backups; Settings > Network, Cloud, Web apps, Users, Privacy; Disks): the card shows a Let Claude prepare this window button that only the person can press; if they press it the call returns granted and for up to 15 minutes you may read, see and act in that one window (it ends when the window closes or shows another page, on Stop, or when they take it back). Even then you never reach password fields, prompts or controls marked {final} (Restore, Delete, Connect, Save…), and Enter and shortcuts are refused there: prepare everything, then hand off again with point_ref on the final button. Open the window first (or, with no window_id, ask the person to open it in your steps: the window in front when they press the button is lent). A person-only app or page you can't open yourself (open_app says Refused (hidden-from-agent)): pass app (Backups, Disks, Settings > Network, Cloud, Web apps, Users or Privacy) with grant: true and no window_id: the card's button then says Open <app> and let you prepare it, and when the person presses it LordOS opens it and lends you that window (granted names it). While it is their turn you can't read, click, type or take screenshots. It blocks until the turn ends and says how: done (they pressed Done), granted (they lent you the window), detected (LordOS saw the step end by itself: the window closed, its title changed, or the person-only surface, dialog or prompt in it went away), stopped (they pressed Stop or the panic key: do not go on; ask them in the chat), timeout (no answer in time). After done or detected, look again (read_window or a screenshot) before going on: the step may not be over (a sign-in in two steps); hand the turn over again if it isn't. Never ask the person to tell you or type for you a password, a passphrase or any secret, in the chat or in your message.\","
"\"inputSchema\":{\"type\":\"object\",\"properties\":{"
"\"message\":{\"type\":\"string\",\"description\":\"what the person should do, as short steps one per line (at most 6 lines of 160 bytes), plain text, in the person's language (e.g. Open Backups\\nPress the marked Restore button). Shown numbered as your words, never as LordOS's\"},"
"\"window_id\":{\"type\":\"string\",\"description\":\"the window the step is in (windows_context's id); default the window in front\"},"
"\"detect\":{\"type\":\"string\",\"enum\":[\"auto\",\"closed\",\"title\",\"surface\",\"none\"],\"description\":\"what else ends the turn besides the Done button: auto (default: the window closing, its title changing, or a person-only surface, dialog or prompt going away), closed (only the window closing), title (its title changing, e.g. a web page after a sign-in), surface (a person-only page, dialog or prompt going away), none (only Done)\"},"
"\"timeout\":{\"type\":\"integer\",\"minimum\":10,\"maximum\":3600,\"description\":\"seconds before it ends as timeout (default 600)\"},"
"\"point_ref\":{\"type\":\"string\",\"description\":\"the ref of the control the person must press (marked on screen with a pulsing ring)\"},"
"\"point_coordinate\":{\"type\":\"array\",\"items\":{\"type\":\"number\"},\"minItems\":2,\"maxItems\":2,\"description\":\"or a point of the last screenshot to mark\"},"
"\"picture\":{\"type\":\"boolean\",\"description\":\"show a small picture of the window, as you may see it, with the mark on it\"},"
"\"grant\":{\"type\":\"boolean\",\"description\":\"ask the person to lend you this person-only window to prepare it (they press the button, never you)\"},"
"\"app\":{\"type\":\"string\",\"description\":\"with grant: true and no window_id: the person-only app or Settings page LordOS opens and lends you when the person presses the card's button (backup, disks, settings:network, settings:cloud, settings:webapps, settings:users, settings:privacy, or its name)\"}},\"required\":[\"message\"]}},"
"{\"name\":\"record\",\"description\":\"Record what you do as an animated GIF for a QA report: start, then every action adds a frame; stop; export returns the GIF, or with name (a bare file name ending in .gif, no folders) saves it as a new file in ~/Pictures/LordOS QA, the only place lordos-mcp writes.\","
"\"inputSchema\":{\"type\":\"object\",\"properties\":{\"action\":{\"type\":\"string\",\"enum\":[\"start\",\"stop\",\"export\"]},\"name\":{\"type\":\"string\"}},\"required\":[\"action\"]}}"
"]}";

const char *mcp_tools_json(void) { return TOOLS; }

/* ---- the tools a level is offered (hands.h "risk and levels") ----
 * Every tool's risk, next to its name: what it can do at most. tools/list leaves out the ones above the connection's
 * level (lord-server refuses them anyway: this only keeps them out of the agent's sight). A tool of TOOLS with no row
 * here fails mcp_tools_selfcheck, and lordos-mcp doesn't start: never a default. `computer` is both: at readonly its
 * read-only form is offered (screenshot, zoom, wait). `record` only keeps lordos-mcp's own screenshots. */
static const struct { const char *name; int risk; } TOOL_RISK[] = {
    { "windows_context", HANDS_R_READ }, { "read_window", HANDS_R_READ }, { "find", HANDS_R_READ }, { "read_app_log", HANDS_R_READ }, { "events", HANDS_R_READ },
    { "record", HANDS_R_READ },
    { "computer", HANDS_R_WRITE }, { "set_value", HANDS_R_WRITE }, { "open_app", HANDS_R_WRITE }, { "open_path", HANDS_R_WRITE },
    { "close_window", HANDS_R_WRITE }, { "hands_mode", HANDS_R_WRITE }, { "handoff", HANDS_R_WRITE },
};
static const char COMPUTER_RO[] =
"{\"name\":\"computer\",\"description\":\"See the screen. Your level is read-only: you can't click, type, press keys or scroll, and nothing you do changes the desktop. Actions: screenshot (target \\\"display\\\", \\\"display:<id>\\\" or \\\"window:<id>\\\"), zoom (region [x0, y0, x1, y1]: a closer screenshot), wait (duration seconds, at most 10). Password fields, prompts and what LordOS keeps from agents are black. A refusal starts with its kind in brackets: [policy] your level never allows it: do not retry, tell the person (they set levels in Settings > AI > Hands).\","
"\"inputSchema\":{\"type\":\"object\",\"properties\":{"
"\"action\":{\"type\":\"string\",\"enum\":[\"screenshot\",\"zoom\",\"wait\"]},"
"\"region\":{\"type\":\"array\",\"items\":{\"type\":\"number\"},\"minItems\":4,\"maxItems\":4},"
"\"duration\":{\"type\":\"number\",\"minimum\":0,\"maximum\":10},\"target\":{\"type\":\"string\"},"
"\"save\":{\"type\":\"string\"}},\"required\":[\"action\"]}}";

int mcp_tool_risk(const char *name) {
    for (size_t i = 0; name && i < sizeof TOOL_RISK / sizeof TOOL_RISK[0]; i++) if (!strcmp(name, TOOL_RISK[i].name)) return TOOL_RISK[i].risk;
    return HANDS_R_NONE;
}
/* the next tool object of TOOLS at or after *p: its start and length, its name into name[]; 0 when there is no more */
static int next_tool(const char **p, const char **start, size_t *len, char *name, size_t nn) {
    const char *s = *p;
    while (*s && *s != '{') { if (*s == ']') return 0; s++; }
    if (!*s) return 0;
    int depth = 0, str = 0;
    const char *e = s;
    for (; *e; e++) {
        if (str) { if (*e == '\\' && e[1]) e++; else if (*e == '"') str = 0; continue; }
        if (*e == '"') str = 1;
        else if (*e == '{') depth++;
        else if (*e == '}' && !--depth) { e++; break; }
    }
    if (depth) return 0;
    name[0] = 0;
    static const char key[] = "{\"name\":\"";
    if (!strncmp(s, key, sizeof key - 1)) {
        const char *n = s + sizeof key - 1, *q = strchr(n, '"');
        if (q && (size_t)(q - n) < nn) { memcpy(name, n, (size_t)(q - n)); name[q - n] = 0; }
    }
    *start = s;
    *len = (size_t)(e - s);
    *p = e;
    return 1;
}
int mcp_tools_selfcheck(void) {
    const char *p = TOOLS + 1, *s;          /* past the outer { */
    size_t len;
    char name[48];
    int n = 0;
    while (next_tool(&p, &s, &len, name, sizeof name)) {
        if (!name[0] || mcp_tool_risk(name) == HANDS_R_NONE) return -1;
        n++;
    }
    return n == (int)(sizeof TOOL_RISK / sizeof TOOL_RISK[0]) ? 0 : -1;
}
const char *mcp_tools_json_level(int level) {
    static char *cache[HANDS_L_FULL + 1];
    if (level < HANDS_L_READONLY || level >= HANDS_L_FULL) return TOOLS;        /* full, or not known yet: every tool */
    if (cache[level]) return cache[level];
    size_t cap = sizeof TOOLS + sizeof COMPUTER_RO + 16, k = 0;
    char *out = malloc(cap);
    if (!out) return "{\"tools\":[]}";
    k += (size_t)snprintf(out + k, cap - k, "{\"tools\":[");
    const char *p = TOOLS + 1, *s;
    size_t len;
    char name[48];
    int first = 1;
    while (next_tool(&p, &s, &len, name, sizeof name)) {
        int risk = mcp_tool_risk(name);
        int ro = level == HANDS_L_READONLY && !strcmp(name, "computer");
        if (!ro && hands_level_decide(level, risk) != HANDS_D_ALLOW) continue;
        if (!first) out[k++] = ',';
        first = 0;
        if (ro) { memcpy(out + k, COMPUTER_RO, sizeof COMPUTER_RO - 1); k += sizeof COMPUTER_RO - 1; }
        else { memcpy(out + k, s, len); k += len; }
    }
    snprintf(out + k, cap - k, "]}");
    cache[level] = out;
    return out;
}

/* the kind of a failed call, for a program (hands_refusal_kind's words): from the D-Bus error's name and its word */
const char *mcp_error_kind(const char *error, const char *word) {
    const char *e = error ? error : "";
    static const struct { const char *err; int rc; } MAP[] = {
        { HANDS_ERR_OFF, HANDS_E_OFF }, { HANDS_ERR_ASKING, HANDS_E_ASKING }, { HANDS_ERR_DENIED, HANDS_E_DENIED },
        { HANDS_ERR_STOPPED, HANDS_E_STOPPED }, { HANDS_ERR_ACTIVE, HANDS_E_ACTIVE }, { HANDS_ERR_RATE, HANDS_E_RATE },
        { HANDS_ERR_NOTFOUND, HANDS_E_NOTFOUND }, { HANDS_ERR_ARGS, HANDS_E_ARGS }, { HANDS_ERR_BUSY, HANDS_E_BUSY },
        { HANDS_ERR_TURN, HANDS_E_TURN },
    };
    if (!strcmp(e, HANDS_ERR_REFUSED)) return hands_refusal_kind(HANDS_E_REFUSED, hands_why_of(word));
    for (size_t i = 0; i < sizeof MAP / sizeof MAP[0]; i++) if (!strcmp(e, MAP[i].err)) return hands_refusal_kind(MAP[i].rc, 0);
    return "failed";
}

const char *mcp_error_text(const char *error, const char *word, char *buf, size_t n) {
    const char *e = error ? error : "";
    const char *w = word && hands_id_ok(word) ? word : "";
    if (!strcmp(e, HANDS_ERR_OFF)) snprintf(buf, n, "Hands is off. Ask the person to turn on Settings > AI > Hands for this session, then try again.");
    else if (!strcmp(e, HANDS_ERR_ASKING)) snprintf(buf, n, "Waiting for the person to answer LordOS's prompt (This session / Deny) on their screen. Try again in a moment.");
    else if (!strcmp(e, HANDS_ERR_DENIED)) snprintf(buf, n, "The person denied access to this computer. Do not retry; ask them.");
    else if (!strcmp(e, HANDS_ERR_STOPPED)) snprintf(buf, n, "The person stopped the agent (Stop or Ctrl+Alt+Esc). Do not retry; ask them what to do.");
    else if (!strcmp(e, HANDS_ERR_ACTIVE)) snprintf(buf, n, "user is active: the person is using the computer right now. Wait a few seconds and try again.");
    else if (!strcmp(e, HANDS_ERR_REFUSED) && !strcmp(w, "protected-dialog"))
        snprintf(buf, n, "Refused (protected-dialog): a protected dialog is open; only the person answers it. Ask them.");
    else if (!strcmp(e, HANDS_ERR_REFUSED) && !strcmp(w, "final-action"))
        snprintf(buf, n, "Refused (final-action): this control does the final step (it is marked final); only the person presses it. Prepare everything else, then call handoff with point_ref on it.");
    else if (!strcmp(e, HANDS_ERR_REFUSED) && !strcmp(w, "grant-key"))
        snprintf(buf, n, "Refused (grant-key): in a lent window Enter and shortcuts are the person's (they submit or apply). Type, Tab and click fields only; hand off for the final step.");
    else if (!strcmp(e, HANDS_ERR_REFUSED) && !strcmp(w, "not-grantable"))
        snprintf(buf, n, "Refused (not-grantable): that window can't be lent to an agent. Hand off without grant and tell the person what to do.");
    else if (!strcmp(e, HANDS_ERR_REFUSED) && !strcmp(w, "grant-ended"))
        snprintf(buf, n, "Refused (grant-ended): the lent window changed (another page), closed or its time ran out during your action, so it stopped there and the window is no longer lent. Take a screenshot, then call handoff with grant: true if you still need it.");
    else if (!strcmp(e, HANDS_ERR_REFUSED) && !strcmp(w, "policy"))
        snprintf(buf, n, "Refused (policy): the level the person gave you doesn't allow this. Do not retry and do not look for another way to do it; tell the person what you needed (they set each agent's level in Settings > AI > Hands). One exception you may act on: at the level that asks the person, a terminal, a Linux app (except a web browser) or a virtual machine takes only typed text or keys that fit the prompt whole (one line of at most 160 bytes) - never a paste (keys, middle click, menu or a drag dropped there), a click on a terminal's menus, tabs or settings, or set_value there; type the text in short lines instead.");
    else if (!strcmp(e, HANDS_ERR_REFUSED) && !strcmp(w, "approval"))
        snprintf(buf, n, "Refused (approval): LordOS asked the person to approve this action and the answer was not yes (they said no, or didn't answer in time). Nothing was done. Do not repeat it unless the person asks you to.");
    else if (!strcmp(e, HANDS_ERR_REFUSED) && !strcmp(w, "person-only"))
        snprintf(buf, n, "Refused (person-only): this place is the person's own at every level (Passwords, Settings > AI > Hands, a permission or password prompt). Call handoff and tell the person what to do there.");
    else if (!strcmp(e, HANDS_ERR_REFUSED) && !strcmp(w, "stale-ref"))
        snprintf(buf, n, "Refused (stale-ref): that control is gone or changed since you read the window. Nothing was pressed. Read the window again for fresh refs.");
    else if (!strcmp(e, HANDS_ERR_REFUSED) && !strcmp(w, "obscured"))
        snprintf(buf, n, "Refused (obscured): something covers that control (a sheet, a menu, another window). Nothing was pressed. Read the window again and deal with what is on top first.");
    else if (!strcmp(e, HANDS_ERR_REFUSED) && !strcmp(w, "app-settling"))
        snprintf(buf, n, "Refused (app-settling): the app or its window isn't settled yet (it hasn't finished taking your last action, or the window is there but not drawn yet). Nothing was done. Wait a moment and try again.");
    else if (!strcmp(e, HANDS_ERR_REFUSED) && !strcmp(w, "not-editable"))
        snprintf(buf, n, "Refused (not-editable): this control has no value an agent can set this way (it isn't a field, a switch, a list or a slider, the value doesn't fit it, or it is busy). Nothing was changed. Click it instead, or read the window again.");
    else if (!strcmp(e, HANDS_ERR_REFUSED) && !strcmp(w, "hidden-from-agent"))
        snprintf(buf, n, "Refused (hidden-from-agent): a person-only surface. Call handoff (with grant: true if you need to prepare that window; for a person-only app or Settings page you can't open, with app: and grant: true, so the person's press opens it and lends it to you) instead of giving up.");
    else if (!strcmp(e, HANDS_ERR_REFUSED)) snprintf(buf, n, "Refused (%s): LordOS never lets an agent reach that place or field.", w[0] ? w : "refused");
    else if (!strcmp(e, HANDS_ERR_RATE)) snprintf(buf, n, "Too many actions: slow down and try again in a second.");
    else if (!strcmp(e, HANDS_ERR_NOTFOUND)) snprintf(buf, n, "Not found: the window or ref is gone. Read the window again for fresh refs.");
    else if (!strcmp(e, HANDS_ERR_ACCESS)) snprintf(buf, n, "Access denied: LordOS serves only programs of the person's own account.");
    else if (!strcmp(e, HANDS_ERR_ARGS)) snprintf(buf, n, "Invalid arguments.");
    else if (!strcmp(e, HANDS_ERR_TURN)) snprintf(buf, n, "It is the person's turn (handoff): wait until it ends; nothing can be read or done meanwhile.");
    else if (!strcmp(e, HANDS_ERR_BUSY)) snprintf(buf, n, "Busy: another agent's action is in progress, or too many agents are connected. Try again in a moment.");
    else if (!strcmp(e, "org.freedesktop.DBus.Error.ServiceUnknown") || !strcmp(e, "org.freedesktop.DBus.Error.NameHasNoOwner") ||
             !strcmp(e, "org.freedesktop.DBus.Error.UnknownObject") || !strcmp(e, "org.freedesktop.DBus.Error.UnknownMethod"))
        snprintf(buf, n, "No LordOS session answers on this bus (is this LordOS, and is the desktop running?).");
    else snprintf(buf, n, "The action failed.");
    return buf;
}

/* the agent's own text, to say it back: printable ASCII and UTF-8 only (no control or format bytes), " as ', at most
 * 64 bytes, cut at a character */
static void echo_of(const char *s, char *out, size_t n) {
    size_t o = 0;
    for (const unsigned char *p = (const unsigned char *)(s ? s : ""); *p && o + 5 < n && o < 64;) {
        size_t l = *p < 0x80 ? 1 : (*p & 0xe0) == 0xc0 ? 2 : (*p & 0xf0) == 0xe0 ? 3 : (*p & 0xf8) == 0xf0 ? 4 : 0;
        if (!l) { p++; continue; }
        int ok = 1;
        for (size_t i = 1; i < l; i++) if ((p[i] & 0xc0) != 0x80) ok = 0;
        if (!ok) { p++; continue; }
        if (l == 1 && (*p < 0x20 || *p == 0x7f)) { p++; continue; }
        /* U+200B..U+200F, U+202A..U+202E, U+2066..U+2069: direction and zero-width marks are never echoed */
        if (l == 3 && p[0] == 0xe2 && ((p[1] == 0x80 && ((p[2] >= 0x8b && p[2] <= 0x8f) || (p[2] >= 0xaa && p[2] <= 0xae))) ||
                                       (p[1] == 0x81 && p[2] >= 0xa6 && p[2] <= 0xa9))) { p += l; continue; }
        if (o + l > 64) break;
        if (l == 1 && *p == '"') out[o++] = '\'';
        else { memcpy(out + o, p, l); o += l; }
        p += l;
    }
    out[o] = 0;
}

const char *mcp_no_app_text(const char *app, char *buf, size_t n) {
    char e[72];
    echo_of(app, e, sizeof e);
    snprintf(buf, n, "No app named \"%s\". Use its name as the launcher shows it, its .desktop name or id (desktop:<id>), or a LordOS app's id.", e);
    return buf;
}

const char *mcp_empty_text(const char *tool, const char *arg, char *buf, size_t n) {
    char e[72];
    echo_of(arg, e, sizeof e);
    if (tool && !strcmp(tool, "find")) snprintf(buf, n, "No matches for \"%s\". Try other words, or read_window for the whole tree.", e);
    else if (tool && !strcmp(tool, "read_app_log") && e[0]) snprintf(buf, n, "No log lines match \"%s\".", e);
    else if (tool && !strcmp(tool, "read_app_log")) snprintf(buf, n, "No log lines.");
    else snprintf(buf, n, "done");
    return buf;
}

const char *mcp_handoff_text(const char *json, char *buf, size_t n) {
    JDoc d;
    const char *res = NULL, *why = NULL;
    double secs = 0;
    int parsed = json && !json_parse(json, strlen(json), &d, NULL, 0) && d.root && d.root->type == J_OBJ;
    if (parsed) {
        res = json_str(d.root, "result");
        why = json_str(d.root, "reason");
        secs = json_num(d.root, "seconds", 0);
    }
    if (secs < 0 || secs > 1e6) secs = 0;
    /* the person's own press landed on the marked control before the turn ended (hands.c hands_person_click) */
    int pressed = parsed && json_bool(d.root, "pressed", 0);
    if (!res) snprintf(buf, n, "The turn ended (unknown).");
    else if (!strcmp(res, "done"))
        snprintf(buf, n, "done: the person pressed Done after %.0f s. Look again (read_window or a screenshot) before going on; hand the turn over again if the step isn't over.", secs);
    else if (!strcmp(res, "detected"))
        snprintf(buf, n, "detected (%s): LordOS saw the step end after %.0f s. The person may still be at the keyboard: look again before going on, and hand the turn over again if the step isn't over.",
                 why && hands_id_ok(why) ? why : "changed", secs);
    else if (!strcmp(res, "granted") && parsed && json_str(d.root, "window") && hands_id_ok(json_str(d.root, "window")))
        snprintf(buf, n, "granted: the person lent you window %s (grant %.0f) for %.0f minutes. Read it again now: you may read, see and act in that window only. Password fields, prompts and controls marked {final} stay the person's, and Enter and shortcuts are refused there. Prepare everything, then call handoff with point_ref on the final button.",
                 json_str(d.root, "window"), json_num(d.root, "grant", 0), json_num(d.root, "minutes", 15));
    else if (!strcmp(res, "stopped")) snprintf(buf, n, "stopped: the person stopped the agent. Do not go on; ask them in the chat what to do.");
    else if (!strcmp(res, "timeout")) snprintf(buf, n, "timeout: the person did not finish in time (%.0f s). Ask them in the chat, or hand the turn over again.", secs);
    else snprintf(buf, n, "The turn ended (unknown).");
    size_t k = strlen(buf);
    if (pressed && res && (!strcmp(res, "done") || !strcmp(res, "detected") || !strcmp(res, "timeout")) && k + 1 < n)
        snprintf(buf + k, n - k, " The person pressed the marked control first.");
    if (parsed) json_free(&d);
    return buf;
}

void mcp_shot_from_json(McpShot *s, const char *meta) {
    JDoc d;
    s->valid = 0;
    if (!meta || json_parse(meta, strlen(meta), &d, NULL, 0) || !d.root) return;
    s->x = json_num(d.root, "x", 0);
    s->y = json_num(d.root, "y", 0);
    s->w = json_num(d.root, "w", 0);
    s->h = json_num(d.root, "h", 0);
    s->width = (int)json_num(d.root, "width", 0);
    s->height = (int)json_num(d.root, "height", 0);
    s->valid = s->w > 0 && s->h > 0 && s->width > 0 && s->height > 0;
    json_free(&d);
}

void mcp_map_point(const McpShot *s, double px, double py, double *lx, double *ly) {
    if (!s || !s->valid) { *lx = px; *ly = py; return; }
    *lx = s->x + px * s->w / s->width;
    *ly = s->y + py * s->h / s->height;
}

char *mcp_base64(const uint8_t *p, size_t n) {
    static const char T[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    char *o = malloc((n + 2) / 3 * 4 + 1);
    if (!o) return NULL;
    size_t k = 0;
    for (size_t i = 0; i < n; i += 3) {
        uint32_t v = (uint32_t)p[i] << 16 | (i + 1 < n ? (uint32_t)p[i + 1] << 8 : 0) | (i + 2 < n ? p[i + 2] : 0);
        o[k++] = T[v >> 18 & 63];
        o[k++] = T[v >> 12 & 63];
        o[k++] = i + 1 < n ? T[v >> 6 & 63] : '=';
        o[k++] = i + 2 < n ? T[v & 63] : '=';
    }
    o[k] = 0;
    return o;
}

char *mcp_quote(const char *s) {
    size_t n = strlen(s ? s : "");
    char *o = malloc(n * 6 + 3);
    if (!o) return NULL;
    size_t k = 0;
    o[k++] = '"';
    for (const unsigned char *p = (const unsigned char *)(s ? s : ""); *p; p++) {
        if (*p == '"' || *p == '\\') { o[k++] = '\\'; o[k++] = (char)*p; }
        else if (*p == '\n') { o[k++] = '\\'; o[k++] = 'n'; }
        else if (*p == '\t') { o[k++] = '\\'; o[k++] = 't'; }
        else if (*p < 0x20 || *p == 0x7f) k += (size_t)sprintf(o + k, "\\u%04x", *p);
        else o[k++] = (char)*p;
    }
    o[k++] = '"';
    o[k] = 0;
    return o;
}

/* ---- the export ---- */

static int file_name_ok(const char *name, const char *ext) {
    size_t n = name ? strlen(name) : 0;
    if (n < 5 || n > 100 || name[0] == '.' || name[0] == ' ' || strcmp(name + n - 4, ext)) return 0;
    for (size_t i = 0; i < n; i++) {
        char c = name[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == '.' || c == '_' || c == '-')) return 0;
    }
    return !strstr(name, "..");
}
int mcp_export_name_ok(const char *name) { return file_name_ok(name, ".gif"); }

int mcp_shot_save_name(const char *save, char *out, size_t n) {
    size_t l = save ? strlen(save) : 0;
    if (!l || l > 100 || n < 101) return -1;
    if (l >= 4 && !strcmp(save + l - 4, ".png")) snprintf(out, n, "%s", save);
    else snprintf(out, n, "%s.png", save);
    return file_name_ok(out, ".png") ? 0 : -1;
}

/* a folder under dirfd, made when missing, opened without following a link */
static int sub(int dirfd, const char *name) {
    if (mkdirat(dirfd, name, 0700) && errno != EEXIST) return -1;
    return openat(dirfd, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
}

int mcp_write_export(const char *home, const char *name, const uint8_t *d, size_t n, char *out, size_t on) {
    if (out && on) out[0] = 0;
    if (!home || home[0] != '/' || !(file_name_ok(name, ".gif") || file_name_ok(name, ".png"))) { errno = EINVAL; return -1; }
    int h = open(home, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    int pics = h >= 0 ? sub(h, "Pictures") : -1;
    int qa = pics >= 0 ? sub(pics, "LordOS QA") : -1;
    int e = errno;
    if (h >= 0) close(h);
    if (pics >= 0) close(pics);
    if (qa < 0) { errno = e; return -1; }
    int fd = openat(qa, name, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    e = errno;
    close(qa);
    if (fd < 0) { errno = e; return -1; }
    size_t done = 0;
    while (done < n) {
        ssize_t w = write(fd, d + done, n - done);
        if (w <= 0) { e = errno; close(fd); errno = e ? e : EIO; return -1; }
        done += (size_t)w;
    }
    if (close(fd)) return -1;
    if (out && on) snprintf(out, on, "%s/%s/%s", home, MCP_EXPORT_DIR, name);
    return 0;
}

/* ---- GIF89a ---- */

typedef struct { uint8_t *p; size_t n, cap; int oom; } Out;
static void put(Out *o, const void *d, size_t n) {
    if (o->oom) return;
    if (o->n + n > o->cap) {
        size_t c = o->cap ? o->cap * 2 : 65536;
        while (c < o->n + n) c *= 2;
        uint8_t *q = realloc(o->p, c);
        if (!q) { o->oom = 1; return; }
        o->p = q;
        o->cap = c;
    }
    memcpy(o->p + o->n, d, n);
    o->n += n;
}
static void put8(Out *o, int v) { uint8_t b = (uint8_t)v; put(o, &b, 1); }
static void put16(Out *o, int v) { put8(o, v & 255); put8(o, v >> 8 & 255); }

/* the bit writer of LZW codes, in sub-blocks of 255 bytes */
typedef struct { Out *o; uint8_t blk[255]; int nblk; uint32_t acc; int bits; } Bits;
static void bits_byte(Bits *b, uint8_t v) {
    b->blk[b->nblk++] = v;
    if (b->nblk == 255) { put8(b->o, 255); put(b->o, b->blk, 255); b->nblk = 0; }
}
static void bits_put(Bits *b, int code, int size) {
    b->acc |= (uint32_t)code << b->bits;
    b->bits += size;
    while (b->bits >= 8) { bits_byte(b, (uint8_t)b->acc); b->acc >>= 8; b->bits -= 8; }
}
static void bits_end(Bits *b) {
    if (b->bits > 0) bits_byte(b, (uint8_t)b->acc);
    if (b->nblk) { put8(b->o, b->nblk); put(b->o, b->blk, (size_t)b->nblk); }
    put8(b->o, 0);
}

/* 6 × 7 × 6 levels of red, green and blue */
static uint8_t pal_index(const uint8_t *rgb) { return (uint8_t)((rgb[0] * 6 / 256) * 42 + (rgb[1] * 7 / 256) * 6 + rgb[2] * 6 / 256); }

static void lzw(Out *o, const uint8_t *idx, size_t n) {
    enum { CLEAR = 256, END = 257, MAXC = 4096, HASH = 8192 };
    static int16_t hk[HASH];
    static int32_t hv[HASH];
    Bits b = { .o = o };
    put8(o, 8);
    int size = 9, next = 258;
    memset(hk, -1, sizeof hk);
    bits_put(&b, CLEAR, size);
    if (!n) { bits_put(&b, END, size); bits_end(&b); return; }
    int prefix = idx[0];
    for (size_t i = 1; i < n; i++) {
        int c = idx[i];
        int32_t key = prefix << 8 | c;
        unsigned h = ((unsigned)key * 2654435761u) >> 19 & (HASH - 1);
        int found = -1;
        while (hk[h] >= 0) { if (hv[h] == key) { found = hk[h]; break; } h = (h + 1) & (HASH - 1); }
        if (found >= 0) { prefix = found; continue; }
        bits_put(&b, prefix, size);
        if (next < MAXC) {
            hk[h] = (int16_t)next;
            hv[h] = key;
            if (next == (1 << size) && size < 12) size++;
            next++;
        } else {
            bits_put(&b, CLEAR, size);
            memset(hk, -1, sizeof hk);
            size = 9;
            next = 258;
        }
        prefix = c;
    }
    bits_put(&b, prefix, size);
    bits_put(&b, END, size);
    bits_end(&b);
}

uint8_t *mcp_gif(const McpFrame *f, int n, int delay_cs, size_t *len) {
    *len = 0;
    if (!f || n < 1 || f[0].w < 1 || f[0].h < 1 || f[0].w > 1024 || f[0].h > 1024) return NULL;
    int W = f[0].w, H = f[0].h;
    Out o = { 0 };
    put(&o, "GIF89a", 6);
    put16(&o, W);
    put16(&o, H);
    put8(&o, 0xf7);                         /* a global table of 256 colours */
    put8(&o, 0);
    put8(&o, 0);
    for (int i = 0; i < 256; i++) {
        int r = i / 42, g = i / 6 % 7, b = i % 6;
        uint8_t c[3] = { (uint8_t)(i < 252 ? r * 255 / 5 : 0), (uint8_t)(i < 252 ? g * 255 / 6 : 0), (uint8_t)(i < 252 ? b * 255 / 5 : 0) };
        put(&o, c, 3);
    }
    put(&o, "\x21\xff\x0bNETSCAPE2.0\x03\x01\x00\x00\x00", 19);   /* loop forever */
    uint8_t *idx = malloc((size_t)W * H);
    if (!idx) { free(o.p); return NULL; }
    for (int k = 0; k < n; k++) {
        if (!f[k].rgb || f[k].w < 1 || f[k].h < 1) continue;
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                int sx = (int)((long)x * f[k].w / W), sy = (int)((long)y * f[k].h / H);
                idx[(size_t)y * W + x] = pal_index(f[k].rgb + ((size_t)sy * f[k].w + sx) * 3);
            }
        put(&o, "\x21\xf9\x04\x04", 4);     /* a graphic control: the delay, drawn over (disposal 1) */
        put16(&o, delay_cs);
        put8(&o, 0);
        put8(&o, 0);
        put8(&o, 0x2c);
        put16(&o, 0);
        put16(&o, 0);
        put16(&o, W);
        put16(&o, H);
        put8(&o, 0);
        lzw(&o, idx, (size_t)W * H);
    }
    free(idx);
    put8(&o, 0x3b);
    if (o.oom) { free(o.p); return NULL; }
    *len = o.n;
    return o.p;
}

int mcp_token_read(const char *home, char *out, size_t n) {
    if (!out || n <= MCP_TOKEN_HEX) return -1;
    out[0] = 0;
    char p[PATH_MAX];
    if (!home || home[0] != '/' || (size_t)snprintf(p, sizeof p, "%s/.local/state/lordos/hands/token", home) >= sizeof p) return -1;
    int fd = open(p, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return -1;
    struct stat st;
    char buf[MCP_TOKEN_HEX + 2];
    ssize_t r = -1;
    if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_uid == getuid() && !(st.st_mode & 077) && st.st_size == MCP_TOKEN_HEX + 1)
        r = read(fd, buf, sizeof buf);
    close(fd);
    int ok = r == MCP_TOKEN_HEX + 1 && buf[MCP_TOKEN_HEX] == '\n';
    for (int i = 0; ok && i < MCP_TOKEN_HEX; i++) ok = (buf[i] >= '0' && buf[i] <= '9') || (buf[i] >= 'a' && buf[i] <= 'f');
    if (ok) { memcpy(out, buf, MCP_TOKEN_HEX); out[MCP_TOKEN_HEX] = 0; }
    explicit_bzero(buf, sizeof buf);
    return ok ? 0 : -1;
}
