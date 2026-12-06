/* trigger.h — which of the person's presses may open the cube (docs/CUBE.md "Opening"; security review 2026-12-06).
 * Only these become an activation (cube_gate_activation, gate.h), and lord.cube.open needs a fresh, unused one:
 *   - the cube's own shortcuts, matched in C before any JavaScript sees the key: ❖⇧↑ (free rotation) and ❖⌃← / ❖⌃→
 *     (a one-face switch), and not when a Linux app's keyboard-shortcuts inhibitor takes the key;
 *   - a primary press, from this computer's mouse or touchpad, on a node the shell marked cubeTrigger (its pager, its
 *     cube button), never inside an app's surface, terminal or video.
 * Typing in an app or a text field, a click in a window, an agent's, the remote desktop's, the test hooks' or the
 * screen-sharing API's input never are. */
#ifndef LORD_CUBE_TRIGGER_H
#define LORD_CUBE_TRIGGER_H

#include <linux/input-event-codes.h>
#include "gate.h"
#include "../ui/ui.h"

/* the activation a key press with these modifiers is: CUBE_ACT_ROTATE, CUBE_ACT_SWITCH or 0 */
static inline int cube_shortcut_kind(int code, int meta, int ctrl, int alt, int shift) {
    if (!meta || alt) return 0;
    if (code == KEY_UP && shift && !ctrl) return CUBE_ACT_ROTATE;
    if ((code == KEY_LEFT || code == KEY_RIGHT) && ctrl && !shift) return CUBE_ACT_SWITCH;
    return 0;
}

/* a press on n may open the cube: n or an ancestor is marked cubeTrigger, neither it nor an ancestor is an app's
 * surface, a terminal or a video, and the marked node is a control-sized one (at most a quarter of the screen) */
static inline int cube_node_trigger(const Node *n) {
    const Node *marked = NULL, *root = n;
    for (const Node *p = n; p; p = p->parent) {
        if (p->type == NODE_SURFACE || p->type == NODE_TERM || p->type == NODE_MEDIA) return 0;
        if (p->cube_trigger && !marked) marked = p;
        root = p;
    }
    if (!marked || marked == root) return 0;
    /* a control, not a backdrop: the marked node is at most a quarter of the screen's area and half its width and height
     * (a theme that marks its whole desktop would make every click on the wallpaper open the cube) */
    float mw = marked->prev_box.x1 - marked->prev_box.x0, mh = marked->prev_box.y1 - marked->prev_box.y0;
    float rw = root->prev_box.x1 - root->prev_box.x0, rh = root->prev_box.y1 - root->prev_box.y0;
    if (!(mw > 0 && mh > 0 && rw > 0 && rh > 0)) return 0;
    return mw * mh <= 0.25f * rw * rh && mw <= 0.5f * rw && mh <= 0.5f * rh;
}

#endif
