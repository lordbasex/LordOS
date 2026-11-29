/* handscur.h — the agent's cursor on the screen (docs/HANDS.md "The agent's cursor"; approved by the maintainer on
 * 2026-11-26 with Hands).
 *
 * While an AI agent acts, the person sees its own cursor: a violet arrow with a small label of the name the client
 * gave ("Claude Code · reported"), separate from the person's pointer, which never moves for it. The shell builds its
 * nodes once, out of React's sight (sdk/handscursor.js), in a layer of its own at zIndex HANDSCUR_Z: above every layer a
 * theme draws in (notification, 95), below the system band (100: permission, password and polkit prompts, Hands'
 * banner), so it never covers a prompt. It takes no clicks (pointerEvents none). lord-server moves it here, from C, at the
 * compositor's pace: each frame changes only its position (its box is the damage), no JavaScript per frame.
 *
 *   move    where it is (a human-mode glide's frames, a machine-mode jump)
 *   click   a ripple where it clicks (human mode)
 *   flash   a quick ring where a machine-mode action lands
 *   pulse   a short ring at a field it types into or presses keys at
 *   rest    the person's turn (Handoff): it stays at its spot, dimmed (HANDSCUR_REST_OPACITY), until the agent acts again
 *   hide    the session ended (Stop, the panic key, the screen locked, Hands turned off, no agent left): it fades out
 *           (HANDSCUR_FADE_MS) where it is, then is gone
 *
 * It stays on the screen for the whole session, as Claude in Chrome's does (the maintainer's request, 2026-11-29): after
 * HANDSCUR_IDLE_MS with no action it dims a little (HANDSCUR_IDLE_OPACITY) and then sits still at its last spot, so it is
 * on the display where the agent last acted and nowhere else. A cursor at rest costs nothing: no timer, no frame, no
 * damage until its next event (handscur_timeout -1); a fade is a few opacity steps over its own box. A new shell (a theme
 * switch) that registers its nodes again gets it back where it was, as it was.
 *
 * It is never in an agent's own screenshot (main.c hands_shot leaves it out: the agent sees the screen as it is), nor in
 * the tree read_window reads (it is no React node). The nodes are checked when the shell hands them over and again at
 * each use (the layer's place, its zIndex, pointerEvents none, the ids' serials): lord-server never moves another node. */
#ifndef LORD_HANDS_HANDSCUR_H
#define LORD_HANDS_HANDSCUR_H

#define HANDSCUR_Z        99.5f     /* sdk/handscursor.js: between notification (95) and system (100) */
#define HANDSCUR_TIP      24        /* the arrow's tip inside the root node (its left and top) */
#define HANDSCUR_IDLE_MS  4000      /* no action for this long: it dims to its idle look, and stays */
#define HANDSCUR_FADE_MS  400       /* to idle, to rest, and out at the session's end */
#define HANDSCUR_IDLE_OPACITY  0.75
#define HANDSCUR_REST_OPACITY  0.4

/* what it shows now (handscur_state; the tests) */
enum { HANDSCUR_HIDDEN = 0, HANDSCUR_ACTIVE, HANDSCUR_IDLE, HANDSCUR_REST, HANDSCUR_LEAVING };

/* the shell's nodes: the root (the layer), the ripple ring; 0, or -1 refused (not where the cursor's layer must be) */
int  handscur_set(int root, int ring);
int  handscur_root(void);                   /* the root's id while it is valid, else 0 */
/* an event of hands.c's (HANDS_CUR_*), at now (ms) */
void handscur_event(int what, double x, double y, double w, double h, double now);
/* its animations: the ripple and the fades (main.c each loop); the ms until its next frame, -1 none (idle, rest, hidden) */
void handscur_tick(double now);
double handscur_timeout(double now);
int  handscur_state(void);                  /* HANDSCUR_* */
/* while an agent's action goes on (hands_acting), it doesn't fade */
void handscur_keep(int on);

#endif
