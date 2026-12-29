/* hands.h — "Hands" (Manos): an AI agent uses the LordOS desktop through lord-server (docs/HANDS.md). Approved by the
 * maintainer on 2026-11-26 (AGENTS.md).
 *
 * The agent is a program of the person's own (Claude Code, Alma) talking to the session's lord-server over the session
 * bus (org.lordos.Hands1, ui/handsbus.c), most often through /usr/bin/lordos-mcp (cli/lordosmcp.c). lord-server never
 * runs a command for it. What it can do is a closed list (see HandsReq): read the windows and their UI tree, press,
 * type and scroll through lord-server's own input path, take a screenshot, open an app or a file through the shell's
 * existing paths, read an app's log. Every rule below is checked here, in C, before anything happens:
 *
 *   - off until the person turns it on for this login session (Settings → AI → Hands: lord.hands.serve, never kept on
 *     disk), and each new bus connection asks in a system-layer prompt ("This session" / "Deny") answered only by the
 *     person's real input; it shows the name the client gave and its program's path as reported, not verified (a
 *     program of the same user can't be told apart reliably: same-user processes are one trust boundary, as for any
 *     desktop automation); a grant is that connection's alone and ends when it closes or its process exits;
 *   - Stop (the banner), the panic key (Ctrl+Alt+Esc on a real keyboard, before any JavaScript), locking the screen and
 *     turning the switch off end every client at once; a stopped client gets HANDS_E_STOPPED from then on;
 *   - the person's real input wins: for HANDS_YIELD_MS after a key, a click or a move of theirs the agent's input is
 *     refused with HANDS_E_ACTIVE ("user is active");
 *   - an optional per-app allowlist (the shell's app ids);
 *   - never the system layer (permission, keyring, password and polkit prompts, the file chooser of Linux apps, the
 *     banner itself; sdk/layers.js `system` and above), a protected window or field (a password field, the vault), a
 *     node marked handsDeny (Settings → AI → Hands, the theme-trust sheet), the lock screen or the greeter (another
 *     process: Hands1 is never served there);
 *   - rate limits per kind of call; every call logged as a line of closed words (never text, names or values).
 *   - Handoff (2026-11-28, docs/HANDS.md "Passing the turn"): an agent may hand the turn to the person for a step only
 *     they may do; until the person's "Done, continue" (lord.hands.resume, person-only), the step's end seen in what the
 *     shell knows of the window, Stop or the timeout, every call of every client but Handoff is refused
 *     (HANDS_E_TURN): no input, no read, no picture.
 *   - a lent window (2026-11-28, approved by the maintainer as a security exception, docs/HANDS.md "Preparing a window"):
 *     the person's own tap may lend one person-only window to the agent that asked (Handoff2); only that agent, only
 *     there, never its passwords, prompts, handsDeny true nodes or final controls (handsFinal), never Enter there.
 *
 * The input it injects goes through the normal path (hit test, focus, Wayland clients) tagged as the agent's: lord-server
 * counts it (hands_ai_events) and the shell can tell (lord.hands.injecting()). It is never /dev/uinput or evdev.
 *
 * This file holds the state and the policy with no D-Bus and no compositor: the bus (handsbus.c) parses and checks the
 * arguments, then calls hands_*; what touches the screen is the HandsHost main.c gives. tests/hands_test.c drives it all
 * with a fake host. */
#ifndef LORD_HANDS_HANDS_H
#define LORD_HANDS_HANDS_H

#include "handsdroid.h"
#include <stddef.h>
#include <stdint.h>

#define HANDS_BUS_NAME  "org.lordos.Hands1"
#define HANDS_BUS_PATH  "/org/lordos/Hands1"
#define HANDS_BUS_IFACE "org.lordos.Hands1"

#define HANDS_CLIENTS     8         /* bus connections at once */
#define HANDS_EXE_MAX     256       /* the program the bus vouched for, shown in the prompt */
#define HANDS_BLACK_MAX   1024      /* windows of other apps blacked out of an allowlisted screenshot */
#define HANDS_NAME_MAX    40        /* bytes of a client's shown name */
#define HANDS_TEXT_MAX    2000      /* bytes one Type call takes */
#define HANDS_VALUE_MAX   2000      /* bytes of a SetValue */
#define HANDS_QUERY_MAX   200       /* bytes of a Find query, an AppLog pattern */
#define HANDS_ID_MAX      128       /* a window id, an app id or name, a ref */
#define HANDS_PATH_MAX    4096
#define HANDS_ALLOW_MAX   16        /* apps in the allowlist */
#define HANDS_YIELD_MS    3000      /* the person's input wins for this long */
#define HANDS_IDLE_MS     20000     /* no call from any agent for this long: the banner folds into its small pill */
#define HANDS_SHOT_MAXDIM 1568      /* a screenshot's longest side by default (and at most 2560) */
#define HANDS_SHOT_NATIVE 65535u     /* Screenshot's maxdim for the capture at its own resolution (lordos-mcp's save) */
#define HANDS_DEPTH_MAX   60
#define HANDS_REPEAT_MAX  20
#define HANDS_SCROLL_MAX  30
#define HANDS_LOG_MAX     400       /* AppLog lines */
/* Handoff (docs/HANDS.md "Passing the turn"): the agent's message to the person, how long the turn lasts at most and how
 * long one Handoff call waits before it answers "waiting" (lordos-mcp calls it again until the turn ends) */
#define HANDS_TURN_MSG_MAX    240       /* bytes of the agent's message, one line, plain text */
#define HANDS_TURN_DEFAULT_S  600
#define HANDS_TURN_MAX_S      3600
#define HANDS_TURN_POLL_MS    20000
#define HANDS_TURN_LOOK_MS    500       /* how often the window is looked at for the end of the person's step */
#define HANDS_TURN_SETTLE_MS  2000      /* changes in the first moments are the agent's last action settling */
/* Handoff2 (2026-11-28, docs/HANDS.md "Passing the turn"): the message as numbered steps, a marker on the control the
 * person must press, a small picture of the window with the marker on it, and asking the person to lend the window */
#define HANDS_TURN_STEPS      6         /* lines (steps) of the agent's message at most */
#define HANDS_TURN_LINE_MAX   160       /* bytes of one step */
#define HANDS_TURN_TEXT_MAX   1000      /* bytes of Handoff2's whole message (steps joined by line breaks) */
#define HANDS_TURN_F_LEND     1u        /* Handoff2 flags: ask the person to lend the window ("Let Claude prepare this window") */
#define HANDS_TURN_F_PICTURE  2u        /* show a picture of the window (as the agent may see it) with the marker drawn on it */
#define HANDS_TURN_F_ALL      3u
#define HANDS_DROID_SEEN      1280      /* an Android window as the person was asked about it (what is compared before the press) */
#define HANDS_PIC_MAXDIM      360       /* the picture's longest side */
#define HANDS_MARK_R          26.0      /* a marker on a bare point: its radius */
/* A lent window (2026-11-28, approved by the maintainer; docs/HANDS.md "Preparing a window", AGENTS.md): the person's tap on
 * "Let Claude prepare this window" lends one person-only window to the agent that asked, for HANDS_GRANT_S (renewable by
 * the person), until the window closes or shows another person-only surface, Stop, the panic key, the lock, the switch,
 * or the person takes it back. Inside it the agent reads, sees and acts; never on a password field, a prompt, a node
 * handsDeny true, or a control marked final (handsFinal), and never Enter (a form's submit) or a shortcut there. */
#define HANDS_GRANT_S         900
#define HANDS_GRANT_ROOTS     12        /* the lent window's frame, its sheets, menus and pop-ups */
#define HANDS_GRANT_KEY_MAX   256       /* what person-only surfaces it shows (the shell's "grant" key) */

/* D-Bus error names (handsbus.c); their message is one closed word */
#define HANDS_ERR_OFF      "org.lordos.Hands1.Error.Off"         /* Settings → AI → Hands is off */
#define HANDS_ERR_ASKING   "org.lordos.Hands1.Error.Asking"      /* the person hasn't answered the prompt yet */
#define HANDS_ERR_DENIED   "org.lordos.Hands1.Error.Denied"      /* the person said Deny */
#define HANDS_ERR_STOPPED  "org.lordos.Hands1.Error.Stopped"     /* Stop, the panic key, the lock, the switch */
#define HANDS_ERR_ACTIVE   "org.lordos.Hands1.Error.UserActive"  /* the person is using the computer */
#define HANDS_ERR_REFUSED  "org.lordos.Hands1.Error.Refused"     /* a place or a field the agent never reaches */
#define HANDS_ERR_RATE     "org.lordos.Hands1.Error.RateLimited"
#define HANDS_ERR_NOTFOUND "org.lordos.Hands1.Error.NotFound"    /* no such window or ref (any more) */
#define HANDS_ERR_FAILED   "org.lordos.Hands1.Error.Failed"
#define HANDS_ERR_BUSY     "org.lordos.Hands1.Error.Busy"        /* too many clients */
#define HANDS_ERR_TURN     "org.lordos.Hands1.Error.PersonsTurn" /* an agent handed the turn to the person: only wait */
#define HANDS_ERR_ACCESS   "org.freedesktop.DBus.Error.AccessDenied"
#define HANDS_ERR_ARGS     "org.freedesktop.DBus.Error.InvalidArgs"

enum {
    HANDS_OK = 0,
    HANDS_E_OFF = -1, HANDS_E_ASKING = -2, HANDS_E_DENIED = -3, HANDS_E_STOPPED = -4, HANDS_E_ACTIVE = -5,
    HANDS_E_REFUSED = -6, HANDS_E_RATE = -7, HANDS_E_NOTFOUND = -8, HANDS_E_FAILED = -9, HANDS_E_ARGS = -10,
    HANDS_E_BUSY = -11,
    HANDS_E_PENDING = -12,      /* never sent: a human-mode action runs over the next frames, its answer comes through
                                 * the done callback (hands_on_done) */
    HANDS_E_TURN = -13,         /* it is the person's turn (Handoff): no agent may read, click, type or take a picture */
};

/* why a place or a field was refused (HANDS_E_REFUSED's word) */
enum {
    HANDS_WHY_NONE = 0, HANDS_WHY_SYSTEM, HANDS_WHY_PROTECTED, HANDS_WHY_PASSWORD, HANDS_WHY_DENIED_NODE,
    HANDS_WHY_ALLOWLIST, HANDS_WHY_PROMPT, HANDS_WHY_LOCKED, HANDS_WHY_POINTER_LOCK, HANDS_WHY_OUTSIDE,
    HANDS_WHY_OBSCURED, HANDS_WHY_NOT_EDITABLE, HANDS_WHY_DIALOG, HANDS_WHY_SENSITIVE_CLIP,
    HANDS_WHY_FINAL,            /* "final-action": a control marked final (handsFinal): only the person presses it */
    HANDS_WHY_GRANT_KEY,        /* "grant-key": Enter or a shortcut in a lent window (a form's submit is the person's) */
    HANDS_WHY_NOT_GRANTABLE,    /* "not-grantable": the window can't be lent (not a person-only surface the person may lend) */
    HANDS_WHY_MARK_WINDOW,      /* "outside-window": a marker on something that isn't the turn's window */
    HANDS_WHY_SETTLING,         /* "app-settling": an isolated app hasn't said yet where its person-only surfaces are after
                                 * the agent's last input (BOP_HANDS_MARKS's ack, brokersrv_hands_settle): fail closed */
    HANDS_WHY_GRANT_ENDED,      /* "grant-ended": the lent window changed (another person-only page), closed or timed out
                                 * in the middle of the agent's action: the action stops there (security scan 0.8.9.6.3 F4) */
    HANDS_WHY_STALE,            /* "stale-ref": a ref of an isolated app's node that app no longer has (it went away, or its
                                 * window did): read the window again; never a click on whatever is there now */
    /* (step 2 of the Hands plan, 2026-12-01: risk and levels) */
    HANDS_WHY_POLICY,           /* "policy": the connection's level never allows this (final for this connection) */
    HANDS_WHY_APPROVAL,         /* "approval": the level asked the person and the answer wasn't yes (no, no answer in time) */
    HANDS_WHY_NEVER,            /* "person-only": one of the places no level opens (Passwords, Hands' own page, a prompt) */
    HANDS_WHY_ANDROID_OFF,      /* "android-off": open_app of an Android app while Android is stopped or paused: starting or
                                 * waking it is an administrator action, never run for an agent (QA 2026-12-13, B5) */
    /* (2026-12-25, handsdroid.h: an agent in an Android app at `approve`) */
    HANDS_WHY_DROID_APP,        /* "android-not-allowed": the person hasn't let this kind of agent use Android apps, or said
                                 * "Not now" for this one */
    HANDS_WHY_DROID_BLIND,      /* "android-unverified": the image doesn't say which app draws the window's top layer (or not
                                 * now: something moves over it), so no agent acts there, at any level (wl/droidlayers.h) */
    HANDS_WHY_DROID_OVER,       /* "android-other-screen": another app's screen is drawn in the window */
    HANDS_WHY_DROID_BEHIND,     /* "android-behind": the Android window under the pointer isn't the one in front: Android
                                 * delivers a click by its own stacking, so it could land in another app */
    HANDS_WHY_DROID_CHANGED,    /* "android-changed": the person said yes, but the window no longer shows what they saw */
    HANDS_WHY_COUNT,
};
const char *hands_why_word(int why);       /* "system-layer", "protected", "password", "protected-dialog", … */

/* the calls (handsbus.c's methods), each its own closed word in the log */
enum {
    HANDS_C_HELLO = 0, HANDS_C_STATUS, HANDS_C_WINDOWS, HANDS_C_READ, HANDS_C_FIND, HANDS_C_POINTER, HANDS_C_SCROLL,
    HANDS_C_KEY, HANDS_C_TYPE, HANDS_C_SETVALUE, HANDS_C_SHOT, HANDS_C_OPENAPP, HANDS_C_OPENPATH, HANDS_C_CLOSE,
    HANDS_C_APPLOG, HANDS_C_MODE, HANDS_C_HANDOFF, HANDS_C_HANDOFF2,
    HANDS_C_LEVEL,              /* SetLevel: a connection asks for a lower level than its ceiling (never a higher one) */
    HANDS_C_EVENTS,             /* Events: what happened on the desktop since a sequence number (hands/handsev.h; step 4) */
    HANDS_C_COUNT,
};
const char *hands_call_word(int call);

/* ---- risk and levels (step 2 of the Hands plan, approved by the maintainer on 2026-12-01; docs/HANDS.md "Levels") ----
 * Every call declares a risk next to its name (hands.c CALLS, one table: a call with none fails the build's size check
 * and hands_risk_selfcheck, never a default):
 *   read    observes and changes nothing;
 *   write   drives the desktop: the pointer, keys, text, a value, opening and closing windows;
 *   danger  runs code, touches the system or does a final step: never a call's own risk, always its TARGET's (below).
 * An input call's risk is the higher of its own and its target's, known only at the gate, where the click or the key
 * would land (HANDS_TR_*): the keys go into a terminal (what is typed there runs); the control is marked final
 * (handsFinal: Restore, Delete, Send…); the place is a person-only surface (handsDeny). The two last are reached at all
 * only at `full`; the first is what `safe` refuses and `approve` asks the person about.
 * The levels, each a ceiling on risk:
 *   readonly  read;   safe  read + write;   approve  danger asks the person (lord-server's own prompt; anything but a
 *   yes is a no);   full  everything the levels govern, without asking (but for one yes to each Android app), and the
 *   person-only surfaces without a lent window. Out at every level: password fields and protected windows, the system band (permission, password and
 *   authentication prompts, the lock screen, Hands' own prompt and banner), handsDeny 'never' (Settings → AI → Hands,
 *   the Passwords app, the permission sheets), the clipboard while it holds a secret. */
enum { HANDS_R_NONE = 0, HANDS_R_READ, HANDS_R_WRITE, HANDS_R_DANGER };
enum { HANDS_L_NONE = 0, HANDS_L_READONLY, HANDS_L_SAFE, HANDS_L_APPROVE, HANDS_L_FULL };
enum { HANDS_TR_TERMINAL = 1, HANDS_TR_FINAL = 2, HANDS_TR_PERSON = 4, HANDS_TR_ADMIN = 8,
       HANDS_TR_ANDROID = 16 /* an Android app's window (handsdroid.h): LordOS can't see what a button there does */ };
enum { HANDS_D_ALLOW = 0, HANDS_D_ASK, HANDS_D_POLICY };
int  hands_call_risk(int call);                  /* HANDS_R_*; HANDS_R_NONE only for a call that isn't one */
int  hands_risk_selfcheck(void);                 /* 0 every call has a risk and a word; -1 otherwise (hands_init refuses) */
const char *hands_risk_word(int risk);           /* "read", "write", "danger" */
const char *hands_level_word(int level);         /* "readonly", "safe", "approve", "full" */
int  hands_level_of(const char *s);              /* those words → HANDS_L_*; HANDS_L_NONE otherwise */
int  hands_risk_of(int call, unsigned target);   /* the higher of the call's own and its target's (HANDS_TR_*) */
int  hands_level_decide(int level, int risk);    /* HANDS_D_ALLOW, HANDS_D_ASK (approve + danger), HANDS_D_POLICY */
/* a connection's level: its ceiling, or what it asked for when that is lower; never above the ceiling */
int  hands_level_effective(int ceiling, int asked);
/* the kind of a refusal or failure, for a program to act on without reading the sentence: "policy", "approval",
 * "person-only", else the refusal's own word ("obscured", "stale-ref", "app-settling"…) or the result's ("user-active",
 * "rate-limited", "persons-turn"…) */
const char *hands_refusal_kind(int rc, int why);
int  hands_why_of(const char *word);             /* a refusal's word back to its HANDS_WHY_*; 0 unknown */
/* the person's ceilings by the kind a client's name gives (Settings → AI → Hands; HANDS_L_APPROVE each until set): a
 * change applies at once to every connection of that kind */
void hands_levels(int other, int claude, int alma);
int  hands_level_ceiling(int kind);
/* the QA desktop (hands_qa): its ceiling for every client (HANDS_L_APPROVE), whether `approve` asks there (0: there is
 * no person, a danger call is approved as the grant itself is) and how long an approval waits (ms; 0 the default) */
void hands_qa_level(int level, int ask, int wait_ms);
#define HANDS_APPROVE_MS      60000     /* an approval waits this long for the person; then it is a no */
/* A client's wait for one call's answer must outlast every wait lord-server holds a call for (the approval's is the
 * longest): lordos-mcp waited 30 s, gave up on a card nobody answered, closed its connection (which ended the card as
 * "stopped") and told the agent no LordOS session answered (QA ws226, F13). mcp.h MCP_CALL_MS is built from this. */
#define HANDS_CALL_SLACK_MS   15000
/* The longest sentence hands_error_text writes fits this (tests/hands_test.c checks every one whole, ending in a full
 * stop): lordos-mcp kept them in 256 bytes and two reached the agent cut mid-sentence (QA ws226, F14). */
#define HANDS_ERROR_TEXT_MAX  1024
#define HANDS_APPROVE_TEXT    160       /* bytes of the call's text shown in the approval prompt (what would be typed) */
/* the person's answer to an approval prompt (lord.hands.approve, refused natively to an agent's input like resume): 0, or
 * -1 no such approval waiting */
int  hands_approve_answer(int id, int allow);
/* ---- an agent in an Android app (handsdroid.h; docs/HANDS.md "Android apps") ----
 * Any input to an Android window is danger. `readonly` and `safe` refuse it; at `approve` and at `full` it needs, in this
 * order: the person's switch for that kind of agent (part of the grant, confirmed with their password) and their yes to
 * that app (LordOS's own prompt, once per window or "always"). After it `full` asks for no action; `approve` also needs, while "Ask before each click" is on or the app runs
 * commands or installs apps, their yes to each click, drag, key and text (scrolling and hovering don't ask). Android's own
 * screens (hdr_class HDR_PERSON) are the person's at every level. Alma keeps her own rule: a card for each action. */
typedef struct { int kind, ask; char pkg[HDR_PKG_MAX + 1]; } HandsDroidAlways;
/* the switches by kind (other, claude) and "Always for this app", as the grant in force holds them. A switch that
 * changes forgets the windows allowed while open */
void hands_droid_set(int other, int claude, const HandsDroidAlways *a, int n);
enum { HANDS_DA_NO = 0, HANDS_DA_OPEN, HANDS_DA_ALWAYS };
/* the person's answer to "Let <agent> use <app>?" (lord.hands.approveApp, refused natively to an agent's input): 0, or -1
 * no such prompt waiting (hands_approve_answer's yes is never taken for it) */
int  hands_approve_app(int id, int how, int ask);
/* the picture of the window in that prompt, with a ring where the click would land: RGB, borrowed; NULL none */
const uint8_t *hands_approve_picture(int *w, int *h, unsigned *seq);
/* a text for a terminal the approval prompt can show whole (one line of at most HANDS_APPROVE_TEXT bytes, a line break
 * only at its end): 1. Anything else is never asked about: refused (policy), the agent sends it in pieces */
int  hands_approve_showable(const char *t, size_t n);
/* the level of the connection whose call (or human-mode action) runs now is `full`: main.c's place checks open the
 * person-only surfaces (handsDeny true and 'person') and the final controls for it, never 'never' */
/* SetLevel (handsbus serves it in any state, as Hello): the connection asks for `level`; only ever lower. *out (malloc'd)
 * {"level","ceiling"}: what it has now and the person's ceiling for its kind */
int  hands_set_level(const char *bus, int level, char **out);
int  hands_open_now(void);
/* the same for the agent whose input came last (the shell's own key path asks: lord.hands.agentOpen) */
int  hands_agent_open(void);
/* lord.admin.request under an agent's input: the catalog actions are `danger`: 1 only at `full`, or at `approve` on the
 * QA desktop when it doesn't ask; the level is that of the connection whose input came last */
int  hands_admin_level_ok(void);

/* ---- the action log (step 2; hands/handslog.h writes it) ----
 * One line per call that reached the policy, for the person: who, what, at what risk, on what, and how it ended. Words
 * from closed tables, numbers, and of the target only what names a control: its window's app id, its role and, for the
 * roles that are controls (HANDS_LOG_ROLES: button, tab, menuitem, checkbox, switch, radio, link, textfield, textarea,
 * combobox, slider), its name cleaned to one line of HANDS_LOG_NAME_MAX bytes. Never typed text, a value, a path, a
 * query, a list row's or a text's name (a mail's subject, a file's name), nor anything of a place no level opens. */
#define HANDS_LOG_NAME_MAX 60
typedef struct {
    int kind;                               /* HANDS_K_* */
    int level;                              /* HANDS_L_* of the connection */
    int call, action;                       /* HANDS_C_*, HANDS_P_* */
    int risk;                               /* HANDS_R_* (with the target's) */
    unsigned target;                        /* HANDS_TR_* */
    int rc, why;                            /* the result */
    int approved;                           /* the person said yes to this call (or the QA desktop did) */
    char app[HANDS_ID_MAX + 1];             /* the target window's app id, "" unknown */
    char role[24];                          /* the control's role, "" a bare point or none */
    char name[HANDS_LOG_NAME_MAX + 1];      /* its name, only for HANDS_LOG_ROLES */
} HandsAct;
int  hands_log_role_named(const char *role);    /* 1 for a role whose name the log may hold */
/* "<kind> <level> <call>[ <action>] <risk> [app=<id>] [<role>[ \"<name>\"]] [terminal] [final] [person-only] [approved]
 *  <result>[ <why>] [<kind-of-refusal>]": no newline; the name with " and \ and controls removed. Returns its length. */
size_t hands_act_line(char *out, size_t n, const HandsAct *a);

/* ---- the audit trail (asked for by the maintainer on 2026-12-03; hands/handsaudit.h stores it, docs/HANDS.md "The
 * audit trail" is its schema) ----
 * One record per agent call that reached a connection the person let in, the looks that were let through included
 * (HANDS_RC_READ: their own stream, so they can't push the rest out), plus the person's own doing, each connection
 * and each catalog action. hands.c fills a HandsRec and hands_rec_json writes its body: closed keys, closed words,
 * numbers, and of what the call landed on its window (id, app, kind, title), the control's role, name and box.
 * Never what a place no level opens holds (no name, no title there), never a name or a title inside a person-only
 * surface, never screen content. What was typed (text, keys, a value, a path, a query, a message) is in the record
 * only while the person's switch "Record what agents type" is on (hands_audit_inputs); otherwise its kind and length.
 * A text refused because it was aimed at a password or protected place is never kept, switch or not. `why` is the
 * agent's own stated reason (Why, below): data for the reader, never read by any gate. */
enum { HANDS_RC_ACT = 0, HANDS_RC_READ, HANDS_RC_CONTROL };
enum { HANDS_AP_NONE = 0, HANDS_AP_YES, HANDS_AP_NO, HANDS_AP_TIMEOUT, HANDS_AP_STOPPED, HANDS_AP_QA,
       HANDS_AP_APP /* "app": the person let this agent use that Android app, without asking for each action */ };
enum { HANDS_IN_NONE = 0, HANDS_IN_TEXT, HANDS_IN_KEYS, HANDS_IN_VALUE, HANDS_IN_PATH, HANDS_IN_QUERY, HANDS_IN_PATTERN, HANDS_IN_MESSAGE };
#define HANDS_REC_NAME_MAX   80
#define HANDS_REC_TITLE_MAX  120
#define HANDS_WHY_TEXT_MAX   200        /* bytes of an agent's stated reason */
#define HANDS_REC_BODY_MAX   7600       /* bytes of a record's body at most (handsaudit.h HANDSAUDIT_LINE holds it) */
typedef struct {
    const char *type;                       /* "call", "connect", "person", "admin", "trail" */
    unsigned conn;                          /* the connection's number in this session, 0 none */
    int kind;                               /* HANDS_K_*; -1 the person */
    char agent_name[HANDS_NAME_MAX + 1];    /* the name the connection gave (reported, not verified) */
    int level, call, action, risk;
    const char *act;                        /* a call's own closed word where it has one: a scroll's direction, a
                                             * screenshot's target kind, a mode, a level, "lend" */
    int amount;                             /* a scroll's steps, 0 none */
    unsigned target;                        /* HANDS_TR_* */
    int lent;                               /* the call went through the lent window */
    int mode;                               /* HANDS_MODE_HUMAN or _MACHINE for an input, 0 otherwise */
    int rc, why;
    int approval;                           /* HANDS_AP_* */
    char win[HANDS_ID_MAX + 1], app[HANDS_ID_MAX + 1], wkind[16], title[HANDS_REC_TITLE_MAX + 1];
    char role[24], name[HANDS_REC_NAME_MAX + 1], ref[16];
    int has_box, has_pt, has_pt2;
    double box[4], x, y, x2, y2;
    double ms;                              /* how long the call took, -1 unknown */
    unsigned long long ev0, ev1;            /* the events it produced: after ev0 up to ev1 (equal: none) */
    char reason[HANDS_WHY_TEXT_MAX + 1];    /* the agent's stated reason, "" none */
    int in_kind;                            /* HANDS_IN_* */
    size_t in_len;                          /* its bytes */
    int in_repeat;                          /* Key's repeat, 0 none */
    const char *in_text;                    /* what was typed, only when it may be kept (NULL otherwise) */
    unsigned suppressed;                    /* refusals at the door not written since the last record (their rate limit) */
    char what[24], detail[128];             /* "person", "connect", "admin", "trail": a closed word and its detail */
} HandsRec;
/* the record's body (the inside of a JSON object, no braces, no line break), at most n bytes: its length, 0 too long */
size_t hands_rec_json(char *out, size_t n, const HandsRec *r);
/* "Record what agents type" (handsaudit.h audit.conf; the person's only): 1 typed text is kept in the records */
void hands_audit_inputs(int on);
/* the person changed something of the trail itself (js_hands.c, person-only natives): one HANDS_RC_CONTROL record,
 * what a closed word ("record-input", "retention", "size", "clear", "export"), detail closed words and numbers */
void hands_audit_trail(const char *what, const char *detail);
/* Why (handsbus.c): the reason a connection states for its next call: one line, hands_clean_message's rules, at most
 * HANDS_WHY_TEXT_MAX bytes; kept for that call's record and forgotten with it. Nothing reads it but the record.
 * HANDS_OK, HANDS_E_ARGS (not a text, or no such connection) */
int  hands_why(const char *bus, const char *text);
/* the D-Bus error name of a result (HANDS_ERR_*), for handsbus.c and the record's sentence */
const char *hands_err_name(int rc);
/* the agent-facing sentence for a D-Bus error name (and its closed word), as lordos-mcp says it (mcp_error_text) and
 * as the audit trail's reader shows it: never the person's data */
const char *hands_error_text(const char *error, const char *word, char *buf, size_t n);
/* the result's closed word: "ok", "off", "asking", "denied", "stopped", "user-active", "refused", "rate-limited",
 * "not-found", "failed", "args", "busy", "persons-turn" */
const char *hands_result_word(int rc);

/* ---- events (step 4 of the Hands plan; hands/handsev.h holds the ring, docs/HANDS.md "Events" the vocabulary) ----
 * Recorded only while Hands is on; the ring is emptied when it goes off. Hands' own ("hands": on, stopped, an agent
 * connected or left, a ceiling changed, an approval asked and answered, a turn started and ended, a window lent and
 * returned) are emitted in hands.c. The desktop's ("desktop") come from the shell through lord.hands.event, which ends
 * here: kind must be one of HANDS_EV_DESKTOP's closed words, detail and the ids pass handsev's alphabets. 0 recorded,
 * 1 Hands is off, -1 refused. */
#define HANDS_EVENTS_MAX 100                    /* events one Events call returns */
int  hands_desktop_event(const char *kind, const char *detail, const char *app, const char *win);
int  hands_desktop_event_kind(const char *kind);    /* 1 for a word of the desktop's vocabulary */
/* The action log also holds the person's own doing, so it reads as one story: "person hands on", "person hands off
 * [panic]", "person hands stopped <why>" (when an agent was connected), "person hands level <agent> <level>": closed
 * words only, written by hands.c through HandsHost.audit. */

/* pointer actions (Pointer's first argument) */
enum {
    HANDS_P_NONE = 0, HANDS_P_LEFT, HANDS_P_RIGHT, HANDS_P_MIDDLE, HANDS_P_DOUBLE, HANDS_P_TRIPLE, HANDS_P_HOVER,
    HANDS_P_DRAG, HANDS_P_COUNT,
};
int hands_pointer_action(const char *s);   /* "left_click" … "left_click_drag"; HANDS_P_NONE otherwise */
const char *hands_pointer_word(int a);

enum { HANDS_DIR_NONE = 0, HANDS_DIR_UP, HANDS_DIR_DOWN, HANDS_DIR_LEFT, HANDS_DIR_RIGHT };
int hands_direction(const char *s);

/* How the agent's cursor moves (docs/HANDS.md "The agent's cursor"). Human: before each pointer action the cursor glides
 * to the target (Fitts's law, a slight curve, eased), hovers, then acts; text is typed at a person's pace and a scroll
 * comes in steps. Machine: at once, as before, the cursor only flashing where the action lands. The live desktop's
 * default is Settings → AI → Hands → Agent motion (human); the QA desktop's is machine; a client may choose its own
 * (SetMode: lordos-mcp's hands_mode tool and the mode of one computer or set_value call). */
enum { HANDS_MODE_DEFAULT = 0, HANDS_MODE_HUMAN, HANDS_MODE_MACHINE };
int hands_mode_of(const char *s);           /* "human", "machine", "default" or ""; -1 otherwise */
const char *hands_mode_word(int mode);

/* the agent cursor's visual events (HandsHost.cursor) */
/* (REST: the person's turn, it stays dimmed at its spot; HIDE: the session ended, it fades out) */
enum { HANDS_CUR_MOVE = 1, HANDS_CUR_CLICK, HANDS_CUR_FLASH, HANDS_CUR_PULSE, HANDS_CUR_HIDE, HANDS_CUR_REST };

/* Handoff's detection hint (docs/HANDS.md "Passing the turn"): what ends the person's turn besides their Done button.
 * auto: the window closed, its title changed, a person-only surface in it or a dialog or system prompt that was up went
 * away; closed: only the window closing; title: its title changing (or it closing); surface: a person-only surface, a
 * dialog or a prompt going away (or it closing); none: only the button (or the timeout) */
enum { HANDS_HINT_AUTO = 0, HANDS_HINT_CLOSED, HANDS_HINT_TITLE, HANDS_HINT_SURFACE, HANDS_HINT_NONE };
int hands_hint_of(const char *s);           /* "", "auto", "closed", "title", "surface", "none"; -1 otherwise */
/* why a turn was detected as over */
enum { HANDS_TD_NONE = 0, HANDS_TD_CLOSED, HANDS_TD_TITLE, HANDS_TD_SURFACE, HANDS_TD_DIALOG, HANDS_TD_PROMPT, HANDS_TD_COUNT };
const char *hands_td_word(int td);          /* "window-closed", "title-changed", "surface-closed", "dialog-closed", … */
/* one look at what a turn waits on (the shell's "turn": only what the shell already knows of windows, never their
 * content): the window gone, its title, whether it shows a person-only surface (handsDeny, protected, a person-only
 * app), the dialog that owns the keyboard (its node, 0 none), a system prompt up */
typedef struct {
    int valid, gone, person_only, dialog, prompt;
    char title[257];
} HandsLook;
/* what changed from base to now that ends the turn under hint: HANDS_TD_*, or HANDS_TD_NONE */
int hands_turn_change(int hint, const HandsLook *base, const HandsLook *now);
/* the agent's message for the person: hands_text_ok one line, spaces collapsed, at most HANDS_TURN_MSG_MAX bytes cut on a
 * character; 0, or -1 nothing left */
int hands_clean_message(const char *in, char *out, size_t n);
/* Handoff2's message: at most HANDS_TURN_STEPS lines, each cleaned as hands_clean_message (HANDS_TURN_LINE_MAX bytes),
 * empty ones dropped, joined by '\n', at most HANDS_TURN_TEXT_MAX bytes; 0, or -1 nothing left or too many lines */
int hands_clean_steps(const char *in, char *out, size_t n);
/* the picture's marker: an amber ring of radius r (and a dark edge) around (cx, cy) on an RGB picture */
void hands_pic_ring(uint8_t *rgb, int w, int h, double cx, double cy, double r);

/* the clients' kinds, the only thing of a client's name that reaches a log line. HANDS_K_ALMA is never a connection's:
 * only lord-server's own client is (below, "Alma") */
enum { HANDS_K_OTHER = 0, HANDS_K_CLAUDE, HANDS_K_ALMA };
const char *hands_kind_word(int kind);

/* ---- pure checks (tests/hands_test.c, the fuzz) ---- */

/* A client's shown name: printable UTF-8 with no control, bidi or format characters, spaces collapsed, at most
 * HANDS_NAME_MAX bytes cut on a character; into out (HANDS_NAME_MAX + 1). 0, or -1 nothing left. */
int  hands_clean_name(const char *in, char *out, size_t n);
int  hands_kind_of(const char *name);       /* "Claude Code" → HANDS_K_CLAUDE, "Alma" → HANDS_K_ALMA (a label: hello gives no connection that kind) */
/* Valid UTF-8 of at most max bytes, no NUL, and no control characters but \n and \t (allow_lines) or none at all. */
int  hands_text_ok(const char *s, size_t n, size_t max, int allow_lines);
int  hands_ref_ok(const char *s);           /* "" or "ref_" and 1 to 9 digits */
int  hands_id_ok(const char *s);            /* a window or app id: [A-Za-z0-9._:#@+-], 1..HANDS_ID_MAX */
int  hands_name_ok(const char *s);          /* an app's id or shown name: hands_text_ok, 1..HANDS_ID_MAX, one line */
int  hands_path_ok(const char *s);          /* absolute, one line, no "/../" or "/./" parts, < HANDS_PATH_MAX */
int  hands_filter(const char *s);           /* "all" 0, "interactive" 1, "" 0; -1 otherwise */
/* A target for Screenshot: "display", "display:<id>", "window:<id>", "region"; *id gets the number or window id */
enum { HANDS_SHOT_NONE = 0, HANDS_SHOT_DISPLAY, HANDS_SHOT_WINDOW, HANDS_SHOT_REGION };
int  hands_shot_target(const char *s, uint32_t *display, char *win, size_t n);

/* A key chord: "ctrl+s", "Return", "alt+Tab", "shift+F10", "super", "a", "ctrl+shift+Left". Modifiers ctrl, alt, shift,
 * super (meta, cmd, win); one key: a named key (HandsKey) or one printable character looked up on the layout. Names
 * are case-insensitive. Never a chord the physical keyboard keeps for itself (Ctrl+Alt+Backspace, Ctrl+Alt+Fn, the
 * panic key): those are only on_input's. */
enum { HANDS_M_CTRL = 1, HANDS_M_ALT = 2, HANDS_M_SHIFT = 4, HANDS_M_SUPER = 8 };
typedef struct {
    unsigned mods;
    int code;                   /* an evdev code of a named key, or 0 */
    char ch[8];                 /* else one character (UTF-8) to find on the active layout */
} HandsChord;
/* the keys an agent may press in an Android app: a character, Enter, Tab, Escape and the editing and arrow keys, with
 * Ctrl or Shift at most. Alt, Super, function and menu keys are Android's own shortcuts */
int  hands_droid_chord_ok(const HandsChord *c);
int  hands_chord(const char *s, HandsChord *c);  /* 0, or -1 not a chord the agent may press */
/* chords separated by spaces ("ctrl+a Delete"): at most 8; 0 each into c[], their count in *n */
int  hands_chords(const char *s, HandsChord *c, int max, int *n);
int  hands_paste_chord(const HandsChord *c);  /* Ctrl/Super+V, Ctrl+Shift+V, Shift+Insert */
/* a key in a lent window (hands_node_flags HANDS_NF_LENT): never Enter (a form's submit) nor a shortcut but select all,
 * copy, cut, paste, undo and redo; with a dialog of the lent window owning the keyboard only Escape and Tab. 1 allowed. */
int hands_lent_chord_ok(const HandsChord *c, int dialog);

/* (HI-1, QA Round 13) an isolated system app's own `tree` answer (sdk/handsappmodel.js treeAnswer; rows [depth, role,
 * name, value, states, x, y, w, h, ref, flags], boxes in window coordinates) looked at for the gate: keys 0, the rows
 * whose box holds the point (px, py: window coordinates), whatever is over or under them (no z-order is known: fail
 * closed); keys 1, the rows that have the keyboard (HANDS_AF_FOCUSED or HANDS_AF_KEY) and the answer's kf / kp (the key's
 * own target, seen whole by the app). *fin: one of them is final; *person: one is in a person-only surface. 0, or -1 when
 * the answer can't be trusted to hold every control there: an error word, not an object, a row that isn't one, `cut` or
 * `deep` true or missing, keys without kf, kp and kn (the caller refuses). kn true (the key's target is out of reach at every level): *fin and
 * *person 2. Pure, for tests. */
#define HANDS_AF_FOCUSED 1      /* the text field with the keys */
#define HANDS_AF_FINAL   2      /* final: handsFinal on it or on a node it is in */
#define HANDS_AF_KEY     4      /* the keyboard focus or the dialog that owns the keys is it or holds it */
#define HANDS_AF_PERSON  8      /* inside a person-only surface (only in the tree at level `full`) */
int hands_app_hit(const char *json, size_t len, int keys, double px, double py, int *fin, int *person);

/* a token bucket: at most `burst` at once, `per_s` a second after that */
typedef struct { double tokens, last; int init; } HandsBucket;
int  hands_rate_take(HandsBucket *b, double now_ms, double per_s, double burst);   /* 1 taken, 0 limited */

/* "hands: <kind> <call>[ <action>] <result>[ <why>]" — words only from the closed tables */
size_t hands_log_line(char *out, size_t n, int kind, int call, int action, int result, int why);

/* what a node is to an agent beyond its place (HandsHost.node_flags): a control marked final (handsFinal true, or 'auto'
 * inside a person-only surface), reached only through the lent window (a handsDeny 'person' surface under its root) */
/* HANDS_NF_PERSON: inside a person-only surface (handsDeny true or 'person'), reached at `full` */
/* HANDS_NF_WHY_NEVER / _HIDDEN: the final control's reason (handsFinalWhy) is "person-only" / "hidden-from-agent" */
enum { HANDS_NF_FINAL = 1, HANDS_NF_LENT = 2, HANDS_NF_PERSON = 4, HANDS_NF_WHY_NEVER = 8, HANDS_NF_WHY_HIDDEN = 16 };

/* ---- the host: what lord-server's main.c and js.c do for it ---- */

typedef struct {
    /* the shell's answer to op with args (JSON text), malloc'd JSON; NULL when the shell has none */
    char *(*shell)(const char *op, const char *json);
    /* tell the shell: the clients changed, a prompt, a log line (sdk/hands.jsx __lordHandsEvent) */
    void (*event)(const char *json);
    /* the desktop's logical size, and whether a pointer lock (a game, Machines' captured mouse) holds the pointer */
    void (*size)(int *w, int *h);
    int  (*pointer_locked)(void);
    /* 0, or HANDS_WHY_* when (x, y) is a place the agent never reaches; *node the node hit there (0 none) */
    int  (*place)(double x, double y, int *node);
    /* the node is ref's node, inside it, or holds it (the click lands on what the ref named) */
    int  (*same_target)(int hit, int ref_node);
    /* 0, or HANDS_WHY_* when the node itself is one the agent never reaches (the system band, protected, handsDeny) */
    int  (*node_place)(int node);
    /* 0, or HANDS_WHY_* when a key now would go to a place the agent never reaches (a Linux app's password field, a
     * protected window, an authentication prompt) */
    int  (*keys_place)(void);
    /* the input, through the normal path; x, y logical */
    void (*move)(double x, double y);
    void (*button)(int button, int down);
    void (*wheel)(int dx, int dy);
    /* 0 pressed and released; -1 no key types that character; -2 refused: a paste (by the key it resolves to) while the
     * clipboard holds a secret */
    int  (*key)(const HandsChord *c);
    int  (*type)(const char *text, size_t n);       /* 0, or HANDS_WHY_* stopped part-way */
    /* a PNG (malloc'd) of a display, a window's node or a logical region, the system layer and denied nodes black; *w,
     * *h its size; meta gets {"x","y","w","h","width","height"} of the logical area it really shows (a window partly off
     * the screen: the part on it). NULL on failure. */
    /* black: more nodes painted black (other apps' windows, with an allowlist); also: a window's sheets (wm.addSheet),
     * painted over it in a window's capture */
    uint8_t *(*shot)(int kind, uint32_t display, int node, double x, double y, double w, double h, int maxdim,
                     const int *black, int nblack, const int *also, int nalso, size_t *len, int *iw, int *ih, char *meta, size_t metan);
    double (*now)(void);                            /* ms, monotonic */
    int  (*clip_sensitive)(void);                   /* the clipboard holds a secret (Passwords' copy): no agent paste */
    /* the agent's cursor (HANDS_CUR_*): where it is now (MOVE), a ripple where it clicks, a flash where a machine-mode
     * action lands, a pulse at a field it types into (x, y, w, h: its box, 0 0 0 0 unknown), dimmed at its spot for the
     * person's turn (REST), gone at the session's end (HIDE). It stays while the session does. May be NULL. */
    void (*cursor)(int what, double x, double y, double w, double h);
    /* where the person's pointer is (the first glide starts there): 1, or 0 unknown. May be NULL. */
    int  (*pointer_at)(double *x, double *y);
    /* HANDS_NF_* of a node (0 none or unknown). May be NULL (nothing final, nothing lent). */
    int  (*node_flags)(int node);
    /* the lent window's roots (its frame, sheets, menus and pop-ups) for the agent's call now; n 0 none: under them a
     * handsDeny 'person' surface is the agent's to read, see and act on (hands_node_place, handsmark.c). May be NULL. */
    void (*grant_mark)(const int *nodes, int n);
    /* Handoff2's picture: a window's capture as the agent's screenshot (the same black areas), RGB (malloc'd), at most
     * maxdim on its longest side; meta as shot's. NULL on failure. May be NULL. */
    uint8_t *(*pic)(int node, double x, double y, double w, double h, int maxdim, const int *black, int nblack,
                    const int *also, int nalso, int *iw, int *ih, char *meta, size_t metan);
    /* an isolated system app's own answer about the window that node (a surface) shows (docs/HANDS.md "Isolated apps",
     * sec/broker.h BOP_HANDS_TREE): ask is the inside of a JSON object ("\"op\":\"tree\",…"); → malloc'd JSON text and the
     * desktop point of the window's 0,0, or NULL (not such a window, the app not settled, no answer). May be NULL. */
    char *(*app_ask)(int node, const char *ask, double *ox, double *oy);
    /* one line of the action log (hands_act_line's), as it was before the audit trail: tests read it. May be NULL. */
    void (*audit)(const char *line);
    /* one record of the audit trail: cls HANDS_RC_*, body hands_rec_json's. May be NULL. */
    void (*record)(int cls, const char *body);
    /* Alma (below): the model job of the order being served is queued or running (llm/engine.h). May be NULL. */
    int  (*alma_busy)(void);
    /* 0, or HANDS_WHY_* when an Enter now would run something the agent never runs: the lit result of a search surface
     * (handsmark.h hands_popup_enter_why). Asked after keys_place, for Return, KP_Enter and a typed newline. May be NULL. */
    int  (*enter_place)(void);
    /* (HI-1, QA Round 13) the isolated system app's window an agent's press at (x, y) lands on, or (keys 1) that has the
     * keyboard: its surface's node for app_ask; 0 none (no app to ask: the rules stay lord-server's own); -1 a system
     * app's surface that can't be asked (refused: fail closed). May be NULL. */
    int  (*app_window)(double x, double y, int keys);
    /* (2026-12-25) the Android window at (x, y), or (keys 1) with the keyboard: 0 none, else out filled and its `is`
     * (handsdroid.h: verified by the security context, never by an app id alone). May be NULL (no Android). */
    int  (*droid_at)(double x, double y, int keys, HandsDroid *out);
    /* that window by its number, as it is now: 1, or 0 closed. May be NULL. */
    int  (*droid_win)(int win, HandsDroid *out);
    int (*droid_busy)(void);            /* Android has the camera or records: no agent's input goes there (droid/droidagent.h) */
    /* the person chose "Always for this app": kept in the grant (handsgrant_app_add). 0, -1 not kept. May be NULL. */
    int  (*droid_always)(int kind, const char *pkg, int ask);
} HandsHost;

void hands_init(const HandsHost *h);
const HandsHost *hands_host(void);

/* ---- the session's state (the shell and main.c) ---- */

/* Settings → AI → Hands: on for this session, and the allowlist (app ids, "" none = every app) */
void hands_serve(int on, const char *const *allow, int nallow);
int  hands_on(void);
/* the person's answer to the prompt for one connection (its unique bus name): 1 This session, 0 Deny */
void hands_answer(const char *bus, int allow);
/* the banner's Stop (and turning it off): every client stopped, every grant forgotten */
void hands_stop(const char *why_word);
/* the panic key: hands_stop, and Hands off for the session */
void hands_panic(void);
/* the screen was locked or the session left the monitor: as Stop */
void hands_away(void);
/* a physical key, click or move (on_input): the agent waits HANDS_YIELD_MS */
void hands_person_input(void);
/* Handoff: the person's "Done, continue" in the banner (lord.hands.resume, refused natively to an agent's input: hands.c
 * hands_native_guard). Ends the turn as done; the person's own yield (HANDS_YIELD_MS) is cleared, since they handed the
 * turn back themselves. 0, or -1 no turn. */
int  hands_resume(void);
/* Handoff2 with a marker: the person's own primary press at (x, y), logical desktop pixels (main.c's dispatch_pointer,
 * for presses from their mouse, touchpad, touch screen, tablet, a remote viewer or the test hooks; never one delivered
 * for an agent). Inside the marker's box it marks the turn "pressed": the ring goes, the card says so, and the turn's
 * answer carries "pressed":true. It never ends the turn (a press may open a dialog or need more steps). */
void hands_person_click(double x, double y);
/* the banner's eye (lord.hands.hideCursor, person-only like resume): the agent's cursor fades out now (it was idle or at
 * rest) and shows again by itself at the agent's next action (status "cursor": "shown" | "hidden" | "none"). 0, or -1
 * (refused while the agent's input is delivered, or no cursor shown) */
int  hands_cursor_hide(void);
int  hands_turn_on(void);                   /* a turn is the person's now */
/* the person's tap on "Let Claude prepare this window" in the Your turn card (lord.hands.grant, refused natively to an
 * agent's input like resume): lends the window the turn names (or, when it named none, the one in front now) to the
 * agent whose turn it is, and ends the turn as granted. 0, -1 no turn asking for it, -2 that window can't be lent. */
int  hands_grant_accept(void);
/* (0.8.9.6.3) a turn with app (handoff's app, docs/HANDS.md "Preparing a window"): the card's "Open <app> and let <agent>
 * prepare it" opened that app or Settings page at the person's press (the shell, sdk/hands.jsx); this lends the window it
 * opened, only when it is that app's (or shows exactly that page). Person-only like hands_grant_accept (lord.hands.grant
 * with the window's id). 0, -1 no such turn, -2 that window can't be lent (not yet laid out: the shell tries again) */
int  hands_grant_accept_window(const char *opened);
int  hands_grant_renew(void);               /* the person's "+15 min" (lord.hands.renew, person-only): 0, or -1 none */
void hands_grant_revoke(void);              /* the person's "Take back" (lord.hands.revoke) */
int  hands_grant_on(void);                  /* a window is lent now */
/* the turn's picture (Handoff2 with HANDS_TURN_F_PICTURE): RGB, its size; NULL none. Borrowed until the turn changes. */
const uint8_t *hands_turn_picture(int *w, int *h, unsigned *seq);

/* Settings → AI → Hands → Agent motion (HANDS_MODE_HUMAN or _MACHINE) and Settings' reduce motion: the live desktop's
 * default for a client that chose none. On the QA desktop the default stays machine. */
void hands_motion(int mode, int reduce);
/* lord.hands.motion while the agent owns the input (agent 1): only re-sending what is set already (a shell re-mounted by
 * a theme switch the agent clicked), never a change; any call when agent is 0 */
int  hands_motion_allowed(int mode, int reduce, int agent);
int  hands_motion_default(void);            /* the default now: HANDS_MODE_HUMAN or HANDS_MODE_MACHINE */
/* Human mode's frames: main.c calls hands_tick each loop and wakes for hands_timeout (ms, -1 nothing to do). An action
 * in progress is stopped by the person's input (HANDS_E_ACTIVE), Stop, the panic key, the lock and the switch
 * (HANDS_E_STOPPED); a button an agent's drag held is released. */
void hands_tick(void);
double hands_timeout(void);
int  hands_acting(void);                    /* a human-mode action is in progress */
/* the answer to a call hands_call left pending (HANDS_E_PENDING): handsbus.c replies with it. out is the answer's
 * text (borrowed, may be NULL). */
typedef void (*HandsDone)(const char *bus, int call, int rc, int why, const char *out);
void hands_on_done(HandsDone fn);
/* lord-server --headless --hands-qa: a private desktop for an agent's QA (docs/HANDS.md): on, every client granted with
 * no prompt, no person to yield to. Never on a monitor or the login screen (main.c checks). */
void hands_qa(int on);
int  hands_qa_mode(void);
/* the agent's input is being delivered now (lord.hands.injecting) and how many events it has sent */
int  hands_injecting(void);
int  hands_keys_refused(void);           /* an agent's keys would be refused where they go now: HANDS_WHY_*, 0 none */
/* Fail closed: the agent's input is being delivered, or the agent's input came after the person's last real click or key
 * (motion never counts, time never clears it, nor the agent disconnecting): a security-state change now is the
 * agent's doing and is refused (js.c prof_call, the broker, term.fill). hands_agent_recent is the same. */
int  hands_agent_owns_input(void);
int  hands_agent_recent(void);
/* seconds since an agent last acted (a click, keys, a value set, a window opened; never a read), < 0 never (droid/droidagent.h) */
double hands_agent_age(void);
double hands_press_age(void);               /* the same of the person's last click or key, a remote viewer's too (not motion) */
/* what is delivered now is an agent's input to an Android window that droid_gate has just let through */
int  hands_droid_passed(void);              /* and at this very moment every layer of it is still that app's */
const char *hands_droid_passed_pkg(void);   /* its package */
/* (maintainer, 2026-12-04) The camera and the microphone are the person's at every level. For a setting that is one
 * call for on and for off (a machine's microphone, a USB camera or sound device given to a machine, a rule that gives
 * one by itself): 1 when the change turns capture on and an agent's input set it off (delivered now, or the last
 * input); turning it off, or leaving it as it was, is never refused. The one place this is decided for such settings;
 * the natives that only start a capture are in hands_native_guard by name. origin is the JavaScript run's
 * (HANDS_ORIGIN_*, js.h js_run_origin): an agent-origin run (a timer or a promise its click started) is refused even
 * after the person's own key, like the named list; the sticky check stays for every origin (fail closed; review
 * 2026-12-05). */
int  hands_capture_on_refused(int was_on, int now_on, int origin);
/* "was on" for a capture that names its device (a machine's input, LordOS Studio's camera): on before, and on that very
 * device. Another device while it is (or becomes) on is another capture source going on, so it counts as turning on.
 * "" is the system's default device; NULL is read as "". */
int  hands_capture_same(int was_on, const char *was_dev, const char *now_dev);
int  hands_active(void);                     /* a Hands client is granted and connected */
/* Where a JavaScript run came from, for the security-state natives (js.c prof_call; BUG-10 of the 0.8.9.6.2 QA: the
 * shell's own refreshes were refused while the agent's input was sticky, 237 times in one session).
 *   HANDS_ORIGIN_AGENT: the agent's input being delivered, a shell call made for the agent (open_app, set_value…), or a
 *     timer or animation frame one of those set (inherited along the chain): always refused.
 *   HANDS_ORIGIN_SHELL: the shell's own: the person's input, a theme's start, and a timer or frame one of those set (an
 *     interval set at the desktop's start, Monitor's refresh of a process the person opened): never refused for the
 *     agent's sake.
 *   HANDS_ORIGIN_OTHER: anything else (a native callback: a file watch, an admin or fs answer, a Wayland event, the
 *     person's own motion): unknown, so the sticky check (hands_agent_owns_input) as before.
 * The agent's input being delivered refuses whatever the origin says. */
enum { HANDS_ORIGIN_SHELL = 0, HANDS_ORIGIN_OTHER = 1, HANDS_ORIGIN_AGENT = 2 };
int  hands_delivering(void);                 /* the agent's input is delivered, or a shell call for it runs, now */
void hands_refuse_delivery(int why);            /* the shell refused what the agent's delivered event set off: the call answers that reason (refuses only) */
int  hands_origin_refused(int origin);
/* the person's Enter is held back (not delivered, not counted as theirs): the last input was an agent's and the lit result
 * of a search surface is one an agent never runs. value: 1 down, 2 repeat, 0 up (the decision is the down's) */
int  hands_person_enter_held(int code, int value);
void hands_person_press(void);               /* a real click or key (on_input, a remote viewer): the person's own again */
/* what a lord.<ns>.<fn> native is to an agent's input: HANDS_G_REFUSE (a security-state change), HANDS_G_CLIP
 * (lord.clipboard.get: "" while the clipboard holds a secret) or HANDS_G_NONE (js.c prof_call) */
enum { HANDS_G_NONE = 0, HANDS_G_REFUSE, HANDS_G_CLIP };
int  hands_native_guard(const char *name);
/* lord.admin.request under an agent's input (js.c prof_call): 1 only for the closed catalog actions with their exact
 * argument shapes (wallpaper-get/-remove "<id> <variant>", wallpaper-login "default"|"still [cat:]<id>"|"<id> <variant>",
 * studio-bg-get "<id> <variant>"; and Machines' catalog images: vm-image-list "<id> <arch>[ <list name>]", vm-image-get
 * "<id> <arch> <file> <sha256|sha512>", vm-image-cancel ""), 0 for anything else (docs/HANDS.md, AGENTS.md 2026-11-26) */
int  hands_admin_allowed(const char *action, const char *arg, size_t len);
int  hands_admin_word(const char *action);            /* its index in that closed list, -1 not there */
/* "hands: <kind> admin <action> ok|refused[ (<origin>)]" and the shell's Hands log. The action is named when it is an
 * action name's shape ([a-z0-9-], at most 40 bytes: admin.c's names are, never the person's data), else "other"; a
 * refusal says where the run came from ("agent", "shell", "callback": a native callback that came after the agent's
 * input, refused by the sticky check; ws170 QA BUG-10b) */
size_t hands_admin_line(char *out, size_t n, int kind, const char *action, int ok, int origin);
void hands_admin_log(const char *action, int ok, int origin);
unsigned long hands_ai_events(void);
/* {"on","qa","allow":[…],"clients":[{"bus","name","exe","kind","state","actions"}],"events","cursor":"shown"|"hidden"|"none","turn":null|{"bus","name",
 * "message","window","lend","lendFront","mark":null|{x,y,w,h},"pressed","app","picture"},"grant":null|{"id","bus","name","window","left"},
 * "levels":{"other","claude","alma"},"approve":null|{"id","bus","name","call","action","app","text","left"}} (a client also has "level")
 * for the shell */
char *hands_status_json(void);

/* ---- a bus client (handsbus.c) ---- */

/* the client named itself; exe the program path handsbus.c read for its process ("" unknown), shown as reported, never
 * as an identity: HANDS_OK granted, HANDS_E_ASKING (a prompt
 * is up), or an error */
int  hands_hello(const char *bus, const char *name, const char *exe);
/* (step 3) the same for Hello2: token 1 when the connection presented the grant's token from the installed lordos-mcp
 * (hands/handsgrant.h; handsbus.c checked both): granted with no prompt, and of the kind handsbus.c verified (kind:
 * HANDS_K_CLAUDE when the program that started lordos-mcp is named exactly "claude"; the reported name picks nothing).
 * Otherwise the kind is "other" and the person is asked. via: "program=… parent=… tty=…" (handsgrant_peer_line) and
 * parent, the whole path of the program that started it: shown in Settings and written to the action log with the
 * connection, never an identity by themselves. */
#define HANDS_VIA_MAX 128
/* (step 3) Stop stays a kill switch: after any stop (the banner's, the panic key, a lock, Hands turned off) the token is
 * ignored: a new connection asks the person and is "other". hands_hold: that is so now. hands_unhold: the person's "Turn
 * back on" (lord.hands.unhold, refused to an agent's input); 0, or -1 nothing held. hands_hold_unlocked: lord-sessiond
 * verified the password on the login screen: a hold that was only the lock is over (never one of Stop or the panic key).
 * The person's Allow on a prompt ends any hold too. */
int  hands_hold(void);
int  hands_unhold(void);
void hands_hold_unlocked(void);
int  hands_hello_token(const char *bus, const char *name, const char *exe, int token, int kind, const char *via, const char *parent);
void hands_gone(const char *bus);           /* left the bus */
void hands_lost(void);                      /* the bus went away */
/* 0 when that client may act now (on, granted, not stopped, not throttled for this kind); else HANDS_E_* */
int  hands_may(const char *bus, int call);

/* The calls, after handsbus.c checked every argument. *out (malloc'd) is the answer text; *why the refusal's word. */
typedef struct {
    int call;
    char window[HANDS_ID_MAX + 1], ref[16], app[HANDS_ID_MAX + 1];
    int filter, depth, action, dir, amount, repeat;
    int mode;                                   /* SetMode: HANDS_MODE_* */
    int hint;                                   /* Handoff: HANDS_HINT_*; amount its timeout in seconds, window its window */
    unsigned flags;                             /* Handoff2: HANDS_TURN_F_*; ref the marker's ref, x y its point (-1 none) */
    double x, y, x2, y2, w, h;
    int shot;
    uint32_t display;
    int maxdim;
    char *text;                                 /* Type, SetValue, Find, Key, AppLog pattern, OpenPath, Handoff's message (borrowed) */
    size_t text_len;
    unsigned long long after;                   /* Events: the last sequence number the reader has; amount its max */
} HandsReq;
/* a call the level `approve` may ask the person about: text to type or keys to press that the prompt shows whole
 * (hands_approve_showable), with no paste chord among the keys. Anything else that is danger at that level (a paste, a
 * click on a terminal's menus or controls, a value set from outside) is refused ("policy"), never asked */
int  hands_approve_askable(const HandsReq *r);
/* HANDS_E_PENDING: a human-mode action began; its answer comes through hands_on_done's callback (r's text is copied) */
int  hands_call(const char *bus, const HandsReq *r, char **out, uint8_t **png, size_t *png_len, int *why);

/* ---- Alma: lord-server's own Hands client (approved by the maintainer on 2026-12-03, point by point; docs/HANDS.md
 * "Alma as a client", AGENTS.md "Alma as a Hands client") ----
 * Alma, LordOS's built-in assistant, uses the desktop through this same file: a client with no bus connection, whose id
 * is the reserved word HANDS_ALMA_BUS (no bus name can be it: hands_hello_token refuses it, and no connection is ever of
 * the kind HANDS_K_ALMA). It exists only while Hands is on and not held, the person's "Let Alma use this computer" is
 * on (the grant's switch, hands_alma_use) and an order of the person's own is being served (hands_alma_order: started
 * right after their real click or key, never under an agent's input). Its level is the lower of the person's ceiling
 * for Alma and `approve`. It counts as a client: the banner shows it; Stop, the panic key, a lock and turning Hands off
 * end it, and after a stop it is held like the token (hands_hold).
 *
 * The model never calls anything (sdk/almahandsmodel.js reads its answer strictly into a step). A step is one of eight
 * tool words, each exactly one existing call made as that client through hands_call: the same gate, level, exclusions,
 * rate limits, approval prompt and audit trail as a call that came over the bus.
 *   windows → Windows      read_window(window) → ReadWindow, interactive      find(window, query) → Find
 *   events → Events        click(ref) → Pointer left_click at a ref           type(text) → Type
 *   set_value(ref, value) → SetValue                                           open_app(app) → OpenApp
 * One step at a time: a step is queued here and run by hands_tick (never inside the JavaScript call that asked for
 * it); another one asked meanwhile is refused (HANDS_E_BUSY). At most HANDS_ALMA_STEPS steps for one order.
 *
 * Asked first, enforced here: a `write` step (click, type, set_value, open_app) never runs because JavaScript said
 * so. Its first hands_alma_step only looks: the step's target goes through the gates as the call itself would, and
 * what lord-server would act on (the window, its app and title, the control's role and name, the text or value, the app
 * to open) becomes the card (hands_status_json "alma".card): what Alma's panel shows is read back from here, never the
 * model's description. The step is answered refused, `approval`. The person's own press on that card
 * (hands_alma_approve: only right after their real click, never under an agent's input) marks it, once; the next
 * hands_alma_step with the same tool, arguments and reason, for the same order and under the same grant, consumes the
 * mark and runs, and the gates then refuse it (`approval`) when what the action lands on is no longer the window and
 * the control the card showed. A different step, HANDS_ALMA_MARK_MS without it, a change of the grant, a new order, Stop:
 * the mark is gone. Hands' own approval prompt (danger at `approve`: text for a terminal) still follows. */
#define HANDS_ALMA_BUS         "alma"
#define HANDS_ALMA_NAME        "Alma"
#define HANDS_ALMA_STEPS       12        /* steps for one order (sdk/almahandsmodel.js ALMA_STEPS_MAX) */
#define HANDS_ALMA_ASKS        40        /* model jobs for one order */
#define HANDS_ALMA_LINE        160       /* bytes of a text, a value or a query: what the approval prompt shows whole */
#define HANDS_ALMA_APP_MAX     64
#define HANDS_ALMA_ORDER_CHARS 1000      /* characters of the person's order */
#define HANDS_ALMA_ORDER_BYTES 4000
#define HANDS_ALMA_OUT_MAX     48000     /* bytes of a step's answer kept for the shell, which makes the short view of it the model reads (2400 characters) */
#define HANDS_ALMA_PRESS_MS    5000      /* how fresh the person's own click or key must be to start an order or approve a card */
#define HANDS_ALMA_CARD_MS     120000    /* a card waits this long for the person; then it is a no */
#define HANDS_ALMA_MARK_MS     10000     /* an approved card's mark waits this long for its step */
#define HANDS_ALMA_LINGER_MS   3000      /* with nothing running or waiting for this long the order is over and Alma leaves */
enum { HANDS_AT_NONE = 0, HANDS_AT_WINDOWS, HANDS_AT_READ, HANDS_AT_FIND, HANDS_AT_EVENTS, HANDS_AT_CLICK, HANDS_AT_TYPE,
       HANDS_AT_SETVALUE, HANDS_AT_OPENAPP, HANDS_AT_COUNT };
typedef struct {
    int tool;                                   /* HANDS_AT_* */
    char window[HANDS_ID_MAX + 1], ref[16], app[HANDS_ALMA_APP_MAX + 1];
    char text[HANDS_ALMA_LINE + 1];             /* type's text, set_value's value, find's query */
    char why[HANDS_WHY_TEXT_MAX + 1];           /* the model's stated reason: required for a write step */
} HandsAlmaStep;
int  hands_alma_tool(const char *word);         /* "windows" … "open_app" → HANDS_AT_*; HANDS_AT_NONE otherwise */
const char *hands_alma_tool_word(int tool);
int  hands_alma_tool_call(int tool);            /* the HANDS_C_* it is; -1 */
/* the closed shapes, checked again here whatever JavaScript checked: n (key, value) pairs must be exactly the tool's
 * arguments (window: "" or an id; ref: ref_ and 1 to 6 digits; app: [a-z0-9][a-z0-9-]{0,63}; text, value, query: one
 * clean line of 1 to HANDS_ALMA_LINE bytes with no space at its ends), why one clean line of at most
 * HANDS_WHY_TEXT_MAX bytes, required for a write tool. 0 with *out filled, or -1 */
int  hands_alma_parse(const char *tool, const char *const *keys, const char *const *vals, int n, const char *why, HandsAlmaStep *out);
/* the grant's "Let Alma use this computer" and the grant's generation (handsgrant_applied): a change ends what Alma was
 * doing and drops any card or mark */
void hands_alma_use(int on, unsigned grant_gen);
/* the order the model is being asked about (js_hands.c, before each model job). A new order starts only from the
 * person's own input: HANDS_E_REFUSED (HANDS_WHY_NEVER) under an agent's input or without a real click or key in the
 * last HANDS_ALMA_PRESS_MS; it ends the order before and creates the client. The same order again goes on (at most
 * HANDS_ALMA_ASKS times). HANDS_OK, or HANDS_E_OFF, _STOPPED (held), _DENIED (the switch is off), _ARGS, _BUSY (no room
 * for a client), _RATE */
int  hands_alma_order(const char *text, size_t len, int *why);
/* (2026-12-04) the same, for the order's first step when it is a look the shell's loop makes before any question to the
 * model (the windows, to hand them to the model with the order): the order is opened under the same conditions (the
 * person's own fresh input, the switch, not held) and no question is counted. An order already being served with the
 * same text simply goes on. */
int  hands_alma_begin(const char *text, size_t len, int *why);
/* one step of the order being served: queued (its number in *id; its answer comes in the status, "alma".result), or
 * refused at once: HANDS_E_OFF, _STOPPED, _DENIED (the switch is off, or no order of the person's), _BUSY (a step is
 * queued or running), _REFUSED with HANDS_WHY_NEVER (an agent's input) or HANDS_WHY_POLICY (the order's steps are used
 * up), _ARGS */
int  hands_alma_step(const HandsAlmaStep *s, int *id, int *why);
/* the person's answer to the card: yes marks it once (only right after their own click or key, never under an agent's
 * input), no drops it. 0, -1 no such card (or it ran out), -2 not the person's own press */
int  hands_alma_approve(int card, int yes);
/* (2026-12-04) the model ended the order being served with a question for a detail it lacks (llm_agent_asks: read by
 * lord-server from the job's own answer, never from the shell's word). Recorded once per order in the audit trail as a
 * `connect` record of Alma's, what `asked`, detail `order=<n>`: no word of the question. Not recorded when a click, a
 * typed text or a value of this order already ran (then it is no question before acting), or with no order served. */
void hands_alma_asked(void);
/* the answer text of the step whose result the status shows (malloc'd; NULL none) */
char *hands_alma_out(int id);

#endif
