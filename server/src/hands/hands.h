/* hands.h — "Hands" (Manos): an AI agent uses the LordOS desktop through lord-server (docs/HANDS.md). Approved by the
 * maintainer on 2026-11-26 (AGENTS.md).
 *
 * The agent is a program of the person's own (Claude Code, Lumo) talking to the session's lord-server over the session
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
 *
 * The input it injects goes through the normal path (hit test, focus, Wayland clients) tagged as the agent's: lord-server
 * counts it (hands_ai_events) and the shell can tell (lord.hands.injecting()). It is never /dev/uinput or evdev.
 *
 * This file holds the state and the policy with no D-Bus and no compositor: the bus (handsbus.c) parses and checks the
 * arguments, then calls hands_*; what touches the screen is the HandsHost main.c gives. tests/hands_test.c drives it all
 * with a fake host. */
#ifndef LORD_HANDS_HANDS_H
#define LORD_HANDS_HANDS_H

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
    HANDS_WHY_OBSCURED, HANDS_WHY_NOT_EDITABLE, HANDS_WHY_DIALOG, HANDS_WHY_SENSITIVE_CLIP, HANDS_WHY_COUNT,
};
const char *hands_why_word(int why);       /* "system-layer", "protected", "password", "protected-dialog", … */

/* the calls (handsbus.c's methods), each its own closed word in the log */
enum {
    HANDS_C_HELLO = 0, HANDS_C_STATUS, HANDS_C_WINDOWS, HANDS_C_READ, HANDS_C_FIND, HANDS_C_POINTER, HANDS_C_SCROLL,
    HANDS_C_KEY, HANDS_C_TYPE, HANDS_C_SETVALUE, HANDS_C_SHOT, HANDS_C_OPENAPP, HANDS_C_OPENPATH, HANDS_C_CLOSE,
    HANDS_C_APPLOG, HANDS_C_MODE, HANDS_C_HANDOFF, HANDS_C_COUNT,
};
const char *hands_call_word(int call);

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
enum { HANDS_CUR_MOVE = 1, HANDS_CUR_CLICK, HANDS_CUR_FLASH, HANDS_CUR_PULSE, HANDS_CUR_HIDE };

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

/* the clients' kinds, the only thing of a client's name that reaches a log line */
enum { HANDS_K_OTHER = 0, HANDS_K_CLAUDE, HANDS_K_LUMO };
const char *hands_kind_word(int kind);

/* ---- pure checks (tests/hands_test.c, the fuzz) ---- */

/* A client's shown name: printable UTF-8 with no control, bidi or format characters, spaces collapsed, at most
 * HANDS_NAME_MAX bytes cut on a character; into out (HANDS_NAME_MAX + 1). 0, or -1 nothing left. */
int  hands_clean_name(const char *in, char *out, size_t n);
int  hands_kind_of(const char *name);       /* "Claude Code" → HANDS_K_CLAUDE, "Lumo" → HANDS_K_LUMO */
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
int  hands_chord(const char *s, HandsChord *c);  /* 0, or -1 not a chord the agent may press */
/* chords separated by spaces ("ctrl+a Delete"): at most 8; 0 each into c[], their count in *n */
int  hands_chords(const char *s, HandsChord *c, int max, int *n);
int  hands_paste_chord(const HandsChord *c);  /* Ctrl/Super+V, Ctrl+Shift+V, Shift+Insert */

/* a token bucket: at most `burst` at once, `per_s` a second after that */
typedef struct { double tokens, last; int init; } HandsBucket;
int  hands_rate_take(HandsBucket *b, double now_ms, double per_s, double burst);   /* 1 taken, 0 limited */

/* "hands: <kind> <call>[ <action>] <result>[ <why>]" — words only from the closed tables */
size_t hands_log_line(char *out, size_t n, int kind, int call, int action, int result, int why);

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
     * action lands, a pulse at a field it types into (x, y, w, h: its box, 0 0 0 0 unknown), gone (HIDE). May be NULL. */
    void (*cursor)(int what, double x, double y, double w, double h);
    /* where the person's pointer is (the first glide starts there): 1, or 0 unknown. May be NULL. */
    int  (*pointer_at)(double *x, double *y);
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
int  hands_turn_on(void);                   /* a turn is the person's now */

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
/* Fail closed: the agent's input is being delivered, or the agent's input came after the person's last real click or key
 * (motion never counts, time never clears it, nor the agent disconnecting): a security-state change now is the
 * agent's doing and is refused (js.c prof_call, the broker, term.fill). hands_agent_recent is the same. */
int  hands_agent_owns_input(void);
int  hands_agent_recent(void);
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
int  hands_origin_refused(int origin);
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
/* {"on","qa","allow":[…],"clients":[{"bus","name","exe","kind","state","actions"}],"events","turn":null|{"bus","name",
 * "message","window","since"}} for the shell */
char *hands_status_json(void);

/* ---- a bus client (handsbus.c) ---- */

/* the client named itself; exe the program path handsbus.c read for its process ("" unknown), shown as reported, never
 * as an identity: HANDS_OK granted, HANDS_E_ASKING (a prompt
 * is up), or an error */
int  hands_hello(const char *bus, const char *name, const char *exe);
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
    double x, y, x2, y2, w, h;
    int shot;
    uint32_t display;
    int maxdim;
    char *text;                                 /* Type, SetValue, Find, Key, AppLog pattern, OpenPath, Handoff's message (borrowed) */
    size_t text_len;
} HandsReq;
/* HANDS_E_PENDING: a human-mode action began; its answer comes through hands_on_done's callback (r's text is copied) */
int  hands_call(const char *bus, const HandsReq *r, char **out, uint8_t **png, size_t *png_len, int *why);

#endif
