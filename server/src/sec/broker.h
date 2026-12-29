/* broker.h — the "broker": the only channel between an isolated .lpk app (lord-server --app) and
 * lord-server. The SDK inside the app process proxies the lord.* calls over this socket;
 * lord-server checks the permission for each one (server/src/sec/perms.c) and, if needed, draws
 * the system prompt. See appclient.c (app side), brokersrv.c (server side) and
 * docs/PRIVACY.md.
 *
 * Protocol: SOCK_SEQPACKET messages. Each message = BrokerHdr + payload (text/JSON). Replies
 * carry the same reqid. The file picker (powerbox) and the devices pass
 * fds via SCM_RIGHTS. */
#ifndef LORD_SEC_BROKER_H
#define LORD_SEC_BROKER_H

#include <stddef.h>
#include <stdint.h>
#include <poll.h>

#define BROKER_FD_ENV "LORD_BROKER_FD"
#define BROKER_MAX_MSG (1024 * 1024)

enum BrokerOp {
    BOP_FS_HOME = 1,    /* → path of the app's data folder */
    BOP_FS_READ,        /* payload: path relative to the data folder → contents */
    BOP_FS_WRITE,       /* payload: "path\0contents" inside the data folder */
    BOP_FS_LIST,        /* payload: path → JSON [{name,dir}] */
    BOP_CLIP_GET,       /* (clipboard permission) → clipboard text */
    BOP_CLIP_SET,       /* payload: text → to the clipboard */
    BOP_PERM,           /* payload: permission name → "1"/"0" (asks if needed) */
    BOP_DEVICE,         /* payload: "camera on" | "microphone off" → sets the indicator */
    BOP_PICK,           /* (powerbox) opens the system dialog → fd of the chosen file */
    BOP_THEME,          /* → JSON of the theme tokens */
    BOP_QUIT,           /* the app is closing */
    BOP_STATE,          /* → JSON { theme, locale, keyboard }: the current state, at startup */
    BOP_MENU,           /* payload: JSON of the app's menus (for the system menu bar) */
    BOP_MIC,            /* payload "1"/"0": request/release the microphone. With permission, → read-only fd of the ring */
    BOP_CAMERA,         /* payload "list" | "open dev w h [tag codec kbps]" | "live tag" | "mic sid 0|1" | "ring sid" (→ read-only ring fd) | "ack sid id" |
                         * "size sid w h" | "photo sid mirror name" | "record sid mirror mic name" |
                         * "recstop sid" | "close sid". See brokercam.c */
    BOP_VAULT_FIDO = 40,/* (Passwords only; payload: the number of another vault whose channel it has, or nothing) open the FIDO2 key for lord-vault after the `usb` permission →
                         * "name"; the app never gets the device (docs/PASSWORDS.md). Payload "state" or "state <number>": what is plugged in, for its sheets, and the same
                         * for lord-vault when it is one → {"keys":0} | {"keys":2} | {"keys":1,"name":…}: the product's name, never a serial number. Only for the person at
                         * this computer. From then on that app is told when a device comes or goes (event "vault-key", with nothing in it), as the kernel says it */
    BOP_CLIP_SECRET,    /* payload "seconds\0text": a secret to the clipboard, marked sensitive (out of
                         * the history, x-kde-passwordManagerHint) and cleared after `seconds` if unchanged */
    BOP_KEYRING,        /* payload "op\0service\0account\0label\0secret" (op: get | set | delete | list) → the
                         * app's own session-keyring items, owner = the verified app id (brokerkr.c,
                         * docs/PASSWORDS.md). Error replies carry an error code line (keyring.*) */
    BOP_MAIL,           /* (system Mail, Calendar, Contacts, Reminders only) lord-maild through lord-server:
                         * payload "verb\0rest", fds via SCM_RIGHTS for "req"/"reqm". Replies and events
                         * come back as "mail" events, in chunks. See brokermail.c, docs/PRIVACY.md */
    BOP_SYS_OPEN,       /* (those same system apps only) payload "app\0new\0json": open another of them
                         * with these args (Mail → Calendar for an invitation, Contacts → a new message) */
    BOP_PROBE,          /* (the system package `sysprobe` only, app/probe.c) payload: JSON of what its sandbox
                         * refused; lord-server adds the process's own status and keeps it for lord.sysinfo */
    BOP_TEXT_FOCUS,     /* payload "on y h": a text field of the app took or lost focus (window coordinates).
                         * Only a hint for the on-screen keyboard: no text, and no way to press a key */
    BOP_COMPANION,      /* (a packaged app only) no payload, nothing taken from the app: the id is the connection's.
                         * Starts the signed binary its manifest names (app/companion.c) → the socket to it */
    BOP_STATUS,         /* (permission status-item) payload: JSON of its item by the clock, "" to take it off
                         * (sec/statusitem.c); the shell draws it. A choice comes back as a "status" event */
    BOP_CLIP_STATUS,    /* payload "" or "keep" → "mine <seconds left>" | "cleared" | "replaced" | "none": only whether
                         * the app's own last copy is still on the clipboard, for 3 s after it or until its secret
                         * is cleared (sec/brokerclip.c), never what it holds; "keep" cancels the clearing of its
                         * secret. Refused under the firewall's no-clipboard restriction */
    BOP_HANDS_MARKS,    /* payload "key w h n (k x y w h)*n": the boxes of window `key` (w x h) that are handsDeny (k 1; k 3 never) or
                         * protected (k 2), sent before the frame that shows them (app/appclient.c). It only takes an
                         * AI agent's input away from the app's own window (Hands, brokerhands.c): never a power */
    BOP_SPELL,          /* (system apps only, 0.8.10) the spell checker the desktop's fields use (spell/spellsvc.h):
                         * payload "state" | "installed" | "defaults\0locale" | "words" | "check\0[words JSON]" → job id |
                         * "suggest\0word" → job id | "take\0id" (the connection's own jobs only) | "add\0word" |
                         * "remove\0word" (refused on an AI agent's input). Never the languages: the shell sets them.
                         * See sec/brokerspell.c, docs/SPELLING.md */
    BOP_WRITING,        /* (system apps only, 0.8.10) ✨ AI Writing (llm/writing.c's fixed actions, the shell's switch and
                         * model, ui/writebus.h writebus_model_now): payload "status" | "start\0action\0target\0text" →
                         * job id | "peek\0id" | "take\0id" | "cancel\0id" (the connection's own jobs only). Never a model
                         * or a prompt of the app's. See sec/brokerspell.c, docs/AI.md */
    BOP_VOICE,          /* (system apps only, 0.8.10) reading aloud and dictation (sec/brokervoice.c): payload "available" |
                         * "speak\0lang\0text" | "stop" | "pause\0[01]" | "replay" | "state" | "levels" (the connection's own
                         * reading only) | "dictate-start\0lang" (the microphone permission, no AI agent on the input) |
                         * "dictate-stop" | "dictate-cancel" | "dictate-state" | "dictate-take" (its own dictation only). The app
                         * gets text, never audio. See docs/VOICE.md */
    BOP_HANDS_TREE,     /* (system apps only, 0.8.10) payload "<seq> <json>": the app's answer to the session's "hands-ask" event
                         * of that seq (sec/brokerhands.c brokerhands_reply, at most BH_REPLY_MAX bytes): its own windows' UI
                         * tree as lines an AI agent may read (never a handsDeny subtree, a protected node's content or a
                         * password's value: sdk/handsappmodel.js), where one of its refs is now, or the result of setting a
                         * field's value. It only describes the app's own window: never a power. See docs/HANDS.md */
    BOP_HANDS_EVENT,    /* (system apps only, 0.8.10) payload "kind" or "kind key=value,key=value": something that happened in
                         * the app, for Hands' events bus (hands/handsapp.h). The source is the connection's verified id, never
                         * the app's to say; the kind and each key and value must be in that app's closed table in lord-server
                         * (numbers and closed words only: no text, name or address fits); rate-limited per app; dropped
                         * before it is looked at while Hands isn't recording. → "on" recorded, "off" not recording. It only
                         * adds a line an AI agent may read: never a power. See docs/HANDS.md "App events" */
    BOP_SECRET,         /* (system apps only, 0.8.10) secret fields: password fields whose text never is in the app (secret/
                         * secfield.h; approved by the maintainer on 2026-12-03). The field lives in the session's lord-server;
                         * the app owns a handle. payload "add" | "focus\0h" | "close\0h" | "chars\0h" | "same\0a\0b" |
                         * "paste\0h" | "check\0h\0rule" | "caps" | "usable" | "use\0verb\0fields\0rid\0json" (+ files): the one
                         * use of the fields named, through the CLOSED table of secret/secuse_app.c. Events come back as
                         * "secret" {h, what, chars, caps}. See sec/brokersecret.c, docs/TEXT-INPUT-SECRET.md */
    BOP_VAULT_PLACE,    /* (Passwords only) where its vault goes, chosen by the person in the system's dialog: payload
                         * "suggested\0folder\0name" (no dialog: a folder of its own in the home) | "save\0name" | "open" → JSON
                         * {"to":n,"folder","name",…}: a number, never a path or a descriptor (vault/vplace.h); an error is why
                         * that place can't be. Refused on an AI agent's input. AGENTS.md "Passwords on a .kdbx", K2 */
    BOP_SAFE,           /* (Passwords only, 2026-12-23) safes: payload "rows" → the list the desktop last published | "ask\0kind\0path"
                         * → "1" the desktop was asked for that sheet, "0" not (refused on an AI agent's input). Event "safes": the
                         * list changed. No password, key or file goes through it. See sec/brokersafe.c, docs/ENCRYPTED-DISKS.md */
    BOP_VAULTS,         /* (Passwords only, 2026-12-28) the person's vaults: payload "list" | "open\0no" (→ a descriptor: the channel to
                         * that vault's own lord-vault) | "new\0name\0color\0icon" | "set\0no\0name\0color\0icon\0typed" |
                         * "remove\0no\0versions" | "pipe\0from\0to" | "left\0no". Event "vaults": the list changed. Refused on an AI agent's input. See
                         * sec/brokervaults.c, AGENTS.md "Several vaults" */
    BOP_EVENT = 100,    /* server → app, unrequested (reqid 0): payload "type\0json" */
};

enum BrokerStatus { BST_OK = 0, BST_DENIED = 1, BST_ERROR = 2, BST_PENDING = 3 };

typedef struct {
    uint32_t reqid;
    uint16_t op;        /* BrokerOp (request) */
    uint16_t status;    /* BrokerStatus (reply); 0xffff in a request */
    uint32_t len;       /* payload bytes that follow */
} BrokerHdr;

#define BROKER_REQ 0xffff

/* ---- server side (lord-server, brokersrv.c) ---- */

/* Registers a new broker for app <id> (pid, for the cgroup/monitor). Returns -1 if there is no
 * room. main.c polls the fd. */
int  brokersrv_add(int fd, const char *id, int pid);
/* fds for poll(); returns how many it wrote and their indices. */
int  brokersrv_pollfds(struct pollfd *pfd, int max);
void brokersrv_dispatch(struct pollfd *pfd, int n);
/* Delivers pending prompts and indicator changes to JS. */
typedef void (*BrokerEventFn)(const char *kind, const char *json);
void brokersrv_events(BrokerEventFn fn);
/* User's answer to a prompt (from JS: lord.broker.resolve). */
void brokersrv_resolve(uint32_t reqid, int allow);
int  brokersrv_count(void);
/* The app on broker fd `fd` was spawned with a channel to lord-vault (system Passwords app): it may
 * use BOP_VAULT_FIDO. */
void brokersrv_set_vault(int fd, unsigned tag);
/* Opens for an app what the person picked in the system's dialog: that file and no other, even if something is put in its place
 * between the choice and this. save: to write it, empty (made if it isn't there). The Passwords vault is no app's (AGENTS.md
 * "Passwords on a .kdbx", K3). The descriptor, or -1 */
int  brokersrv_open_picked(const char *path, int save);
/* The app on broker fd `fd` is a system package (assets/sysapps, verified by app_package_dir): it
 * keeps the keyring owner and lord-maild access it had in-process. */
void brokersrv_set_system(int fd);
/* The app on broker fd `fd` lives in the third root (sec/pkgapp.h), as lord-server found it, not as it says. */
void brokersrv_set_packaged(int fd);
/* The user chose an item of an app's status menu. */
void brokersrv_status_click(const char *app, const char *item);
/* Args for an isolated app (wm.open(id, { args }) in the session): sent now if it is running, or
 * kept and sent when it starts. `json` is a JSON object (≤ 16 KiB). 0 if sent or kept. */
int  brokersrv_open_args(const char *id, const char *json, size_t len, int new_window);
/* The app <id> is running: ask it for a new window. 0 if sent, -1 if it is not running. */
int  brokersrv_new_window(const char *id);
/* Quit app <id> (❖Q, Dock → Quit): the app host closes all its windows, its close guards still
 * apply, and the process ends when the last one closes. 0 if sent, -1 if it is not running. */
int  brokersrv_quit(const char *id);
/* The id of the isolated app whose process is `pid` (a Wayland client's pid), or NULL. */
const char *brokersrv_app_of_pid(int pid);
/* The compositor delivered a paste (Ctrl+V, Shift+Insert, the clipboard panel) to isolated app `app`'s window: it
 * may read the clipboard once, right away (brokerclip.h, bclip_paste_gesture). */
void brokersrv_paste_gesture(const char *app);
/* The compositor's keyboard went to the window of process `pid` (0: to no app): an isolated app's secret field has the
 * keys only while one of its windows has the keyboard (sec/brokersecret.c). */
void brokersecret_wl_focus(int pid);
/* a secret field of the isolated app in process `owner` (secret/secfield.h owner_event): told to that app alone */
void brokersecret_event(int owner, int handle, const char *what, size_t chars);
/* can a secret field be typed into now? (main.c secfield_usable) */
void brokersecret_set_usable(int (*fn)(void));
/* Hands: 1 when an isolated app's request op is refused (the keyring, the FIDO key, a secret to the clipboard on an AI
 * agent's input; the clipboard's secret while an agent is connected). Pure, for tests (tests/hands_test.c). */
int  brokersrv_hands_refuses(int op, int agent_owns, int active, int sensitive);
/* Hands in an isolated app's own windows (BOP_HANDS_MARKS, docs/HANDS.md): what of a window is handsDeny or protected,
 * as the app's own engine marked it. Pure, for tests (tests/hands_test.c). */
#define BH_BOXES 32
#define BH_WINS 16
typedef struct { int used, key, w, h, n; int16_t b[BH_BOXES][4]; uint8_t k[BH_BOXES]; } BrokerHandsWin;
/* 0 and *out filled when the payload is well formed, -1 otherwise (nothing taken) */
int  brokerhands_parse(const char *p, size_t len, BrokerHandsWin *out);
/* keeps w in wins[max] (replacing the window of the same key; n 0 forgets it); -1 when there is no room */
int  brokerhands_store(BrokerHandsWin *wins, int max, const BrokerHandsWin *w);
/* a point (window coordinates) of one of the app's windows: 0 free, 1 handsDeny, 2 protected. lord-server can't tell which
 * of the app's windows a box belongs to (its Wayland toplevel and the app's window key aren't tied), so every window's
 * boxes count (fail closed: a sheet open in one window keeps the same area of the others) */
int  brokerhands_point(const BrokerHandsWin *wins, int max, double x, double y);
/* the agent looked at is at Hands level `full` (hands_open_now): kind 1 boxes open for point, keys and rects; kind 3
 * (never) is then told as 3, else as 1. Set before each use (wl.c). */
void brokerhands_open(int open);
/* an agent's key to the app: 1 refused while a handsDeny surface is open in any of its windows, 2 while a protected
 * node shows in one (a password field may hold the keys), 0 else */
int  brokerhands_keys(const BrokerHandsWin *wins, int max);
/* An agent's screenshot (hands_capture): the boxes to paint black in one of the app's windows. Every window's boxes (as
 * brokerhands_point: which window a box is in isn't known), moved to where this window is drawn (ox, oy: the desktop point
 * of its window coordinate 0,0) and cut to what of the window shows (cx, cy, cw, ch, desktop points); a box with nothing
 * left inside is dropped. → how many were written to out[][4] = { x, y, w, h }, or -1 when they don't all fit in outmax
 * (the caller then paints the whole window black: fail closed). */
int  brokerhands_rects(const BrokerHandsWin *wins, int max, double ox, double oy, double cx, double cy, double cw, double ch,
                       float out[][4], int outmax);
/* "ack N": the app has taken every input sent before sync N and said its boxes (1); "busy N": it couldn't get idle (input
 * or work still pending), its boxes may be stale (2: not settled, refused); 0 neither; -1 malformed */
int  brokerhands_ack(const char *p, size_t len, uint32_t *seq);
/* Hands reads an isolated system app's own tree (BOP_HANDS_TREE, docs/HANDS.md "Isolated apps"). The session asks with a
 * "hands-ask" event {"seq":N,…}; the app answers "<N> <json object>". Pure, for tests (tests/hands_test.c):
 * 0 and *seq, *json, *jlen (inside p) when the payload is "<1..999999> {…}" of at most BH_REPLY_MAX bytes, valid UTF-8
 * with no NUL and no control character; -1 otherwise (nothing taken) */
#define BH_REPLY_MAX (256 * 1024)
#define BH_ASK_MAX   (8 * 1024)      /* the session's question (a set_value's text is at most HANDS_VALUE_MAX) */
#define BH_ASK_MS    600             /* how long the session waits for the answer */
int  brokerhands_reply(const char *p, size_t len, uint32_t *seq, const char **json, size_t *jlen);
/* Asks the isolated SYSTEM app whose process is `pid` (never a third-party one): `ask` is a JSON object's inside
 * ("\"op\":\"tree\",…", at most BH_ASK_MAX bytes) sent as {"seq":N,<ask>}; waits at most timeout_ms for its answer.
 * → the answer's JSON text (malloc'd), or NULL (no such app, not a system app, no answer in time, a malformed one) */
char *brokersrv_hands_ask(int pid, const char *ask, int timeout_ms);
/* the same, for the isolated app whose process is `pid` (the Wayland client's); 0 for any other client */
int  brokersrv_hands_point(int pid, double x, double y);
int  brokersrv_hands_keys(int pid);
/* the isolated app whose process is `pid` is a system one (it answers brokersrv_hands_ask); 0 otherwise */
int  brokersrv_is_system_pid(int pid);
/* brokerhands_rects over the boxes of the isolated app whose process is `pid` (0 boxes when it is no isolated app) */
int  brokersrv_hands_rects(int pid, double ox, double oy, double cx, double cy, double cw, double ch, float out[][4], int outmax);
/* Hands gave input to isolated apps: every one must say its boxes again before the next gated action into it */
void brokersrv_hands_touch(void);
/* before a gated action into the app of `pid`: when it has had agent input since its last ack, a sync event is sent (the
 * caller flushed its Wayland input first) and its broker messages are handled until it acks, at most timeout_ms.
 * 0 settled (or not an isolated app), -1 not in time (the action is refused: fail closed) */
int  brokersrv_hands_settle(int pid, int timeout_ms);
/* 1 when `pid` is an isolated app's process */
int  brokersrv_is_app_pid(int pid);
/* The theme publishes its state (type "theme" or "locale", JSON) and it's forwarded live to every
 * isolated app; it's also kept for the ones that start later (BOP_STATE). */
int  brokersrv_publish(const char *kind, const char *json, size_t len);
void brokersrv_keys_changed(void);                         /* a HID device came or went (hw.h hw_on_hidraw): Passwords asks again, if it had asked */
/* On every loop iteration: forwards the keyboard layout if it changed and retries the sends
 * that didn't fit (the server never blocks waiting on an app). */
void brokersrv_tick(void);
/* ms until a question to a vault has gone without an answer for too long (brokerkr.c), or -1: how long the main loop may sleep */
int  brokerkr_wait(void);
/* The user revoked a permission in Settings → Privacy: the app is notified (it releases the
 * device) and its indicator is turned off. */
void brokersrv_revoke(const char *app, const char *perm);
/* The user picked a file in the system dialog (powerbox): lord-server opens it and passes
 * the fd to the app. Empty or NULL path = cancelled. */
void brokersrv_pick_result(uint32_t reqid, const char *path);
int  brokersrv_pick_reads(uint32_t ui);         /* 1: a file asked for to read, not to save */
/* The user picked an item from an app's menu (from the system menu bar): the app is notified
 * through the broker. */
void brokersrv_menu_click(const char *app, const char *item);
/* JSON of the menus an app published (for the system menu bar); "[]" if none. */
const char *brokersrv_menus(const char *app);
/* System Information's last sandbox probe (BOP_PROBE): JSON { probe, proc, at } or NULL. */
const char *brokersrv_probe_result(void);
/* The microphone (and later the camera) runs in lord-server: its PipeWire socket has to be
 * serviced in the main loop. */
int  brokersrv_audio_pollfds(struct pollfd *pfd, int max);
void brokersrv_audio_dispatch(struct pollfd *pfd, int n);


#endif
