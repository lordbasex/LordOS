/* handsgrant.h — Hands' persistent grant (docs/HANDS.md "Staying on"; step 3 of the Hands plan, approved by the
 * maintainer on 2026-12-01).
 *
 * Hands stays on until the person turns it off: across a logout, a restart and a power off. Turning it on, changing a
 * level and turning it off are confirmed with the session's login password, in place (the maintainer's option B of
 * 2026-12-02): the shell asks for the change (handsgrant_ask, a person-only native) and shows LordOS's own prompt, in the
 * system band, saying exactly what is being confirmed; the password typed there goes to the root helper's closed action
 * user-verify (admin.c, users/users_admin.c: only "is this the session user's own password?", with root's own limit on
 * guessing), and its yes applies the change (handsgrant_verified). lord-server compares no password itself and keeps
 * none. A change that isn't confirmed within HANDSGRANT_WAIT_MS is forgotten. An account without a password has nothing
 * to confirm with: there Hands is the session's alone, as where there is no root helper.
 *
 * Turning it on issues a token (32 random bytes, as 64 hex digits) in
 *
 *     ~/.local/state/lordos/hands/token      (0600; its folder 0700, in fsops_protected and out of fsops_readable)
 *
 * which lordos-mcp presents with Hello2. A connection that presents it, from the installed lordos-mcp, is granted with
 * no prompt and gets the level of the kind its name gives; any other connection is of the kind "other" whatever it
 * calls itself and asks the person as before. Turning Hands off deletes the token. lord-server keeps only the token's
 * SHA-256, with the switch, the three ceilings and "Let Alma use this computer" (approved 2026-12-03), in
 *
 *     ~/.local/state/lordos/hands/grant      (0600)
 *
 * The limit, said plainly: both files are the person's own. A program that already runs in their account (and an agent
 * that types in a terminal is one) can read the token or rewrite the grant; LordOS's own file APIs cannot. The record
 * of who connected (program, parent program, terminal) is there so the person can see it, not as a wall. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "hands.h"

#define HANDSGRANT_WAIT_MS   (5 * 60 * 1000)
#define HANDSGRANT_TOKEN_HEX 64
#define HANDSGRANT_DIR       "/.local/state/lordos/hands"

typedef struct {
    int on;                     /* the person's switch */
    int level[3];               /* HANDS_L_* by HANDS_K_* (other, claude, alma) */
    int alma;                   /* "Let Alma use this computer" (hands.h "Alma"): off unless the person turned it on */
    /* (2026-12-25) "Use Android apps" by kind (other, claude; Alma has none), off unless the person turned it on, and the
     * apps they answered "Always for this app" for. The list is this file's own: a change asked for (handsgrant_ask) or a
     * lowering never carries one, it only loses the apps of a kind that was turned off */
    int android[2];
    int napps;
    HandsDroidAlways app[HDR_ALWAYS];
} HandsGrant;

typedef struct {
    /* the session user's home, or NULL while it isn't known yet */
    const char *(*home)(void);
    /* 1 when a change can be confirmed here: there is a root helper to verify the password with, and the account wasn't
     * found to have none */
    int  (*lockable)(void);
    /* the grant as it is now: at the first load and after every confirmed change (main.c tells hands.c and the shell) */
    void (*apply)(const HandsGrant *g, int changed);
    double (*now)(void);        /* ms, monotonic */
} HandsGrantHost;

void handsgrant_init(const HandsGrantHost *h);
/* the grant now (loaded at the first call once the home is known; until then, and with no file, off: every ceiling
 * `approve` but Alma's, which is `readonly`, and Alma not let in) */
const HandsGrant *handsgrant_get(void);
int  handsgrant_lockable(void);
/* the person asks for a change (the caller made sure it is the person): kept until confirmed. 0, -1 a level that isn't
 * one, -2 nowhere to confirm it, -3 nothing would change */
int  handsgrant_ask(const HandsGrant *want);
void handsgrant_cancel(void);
/* the change waiting, and the seconds left: 1, or 0 none (an expired one is dropped here) */
int  handsgrant_pending(HandsGrant *want, int *left_s);
/* the root helper said the password the person typed is right: the change waiting is applied. 1 applied, 0 none
 * waiting (or too late), -1 it couldn't be written (nothing changed) */
int  handsgrant_verified(unsigned gen);
/* the number of the change that waits (0 none): taken when the password is sent, given back to handsgrant_verified, so a
 * yes applies only the change the person was shown */
unsigned handsgrant_gen(void);
/* an account with no password (nothing to confirm with): the stored grant turned off or lowered at once, never turned
 * on or raised. 1 applied, 0 nothing to do, -1 not a lowering, -2 not written */
int  handsgrant_lower(const HandsGrant *want);
/* "Always for this app" (the person's answer to LordOS's prompt): only while the grant is on and that kind's Android
 * switch is. ask: before each click. Kept at once, without the password (the switch had it). 0, -1 not kept (off, not a
 * package's name, the list is full, not written) */
int  handsgrant_app_add(int kind, const char *pkg, int ask);
/* the person takes one back (Settings): 0, -1 not there or not written */
int  handsgrant_app_drop(int kind, const char *pkg);
/* the token a connection presented: 1 when Hands is on, a change can be confirmed in this session (lockable) and it
 * is the one issued; constant time over the digest */
int  handsgrant_token_ok(const char *hex);
/* the host is told the grant again (apply, changed 0): what it may do with it changed (lockable did) */
void handsgrant_refresh(void);
/* what the files hold, re-read (tests; a new lord-server) */
void handsgrant_reload(void);
/* a number that changes each time the grant in force does (a confirmed change, a lowering, a reload): what a mark made
 * under one grant is bound to (hands.h "Alma") */
unsigned handsgrant_applied(void);

/* ---- who is on the other end (shown and logged, never an identity by itself) ---- */
typedef struct {
    char program[40];           /* the base name of the process's program, "" unknown */
    char parent[40];            /* its parent's */
    char parent_path[256];      /* the parent's program, whole, for the person to see ("" unknown) */
    char tty[16];               /* "pts/3", "tty2", "" none */
} HandsPeer;
/* reads <proc>/<pid>/stat and the exe links (proc NULL: "/proc"). 0, or -1 nothing known */
int  handsgrant_peer(const char *proc, long pid, HandsPeer *out);
/* a controlling terminal's number (the 7th field of /proc/<pid>/stat) as a name: "pts/N", "ttyN", "" */
void handsgrant_tty_name(long tty_nr, char *out, size_t n);
/* "program=<p> parent=<p> tty=<t>" with only [A-Za-z0-9._/-] in each; into out */
size_t handsgrant_peer_line(const HandsPeer *p, char *out, size_t n);
/* 1 when the process runs the lordos-mcp file installed next to this lord-server, by device and inode (proc NULL:
 * "/proc"; self: lord-server's own path, NULL: /proc/self/exe). The caller holds the process by its pidfd. A record and
 * a bar, not a wall: a program of the same account that starts lordos-mcp and speaks to it gets what it gets. */
int  handsgrant_program_ok(const char *proc, long pid, const char *self);
/* the kind of a connection that presented the token: HANDS_K_CLAUDE when its parent's program file is named exactly
 * "claude", else HANDS_K_OTHER (never from the name it reports; never HANDS_K_ALMA: no connection is Alma) */
int  handsgrant_kind(const HandsPeer *p);
