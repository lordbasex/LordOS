/* trigger.h — which of the person's presses may open the cube (docs/CUBE.md "Opening"; security review 2026-12-06).
 * Only these become an activation (cube_gate_activation, gate.h), and lord.cube.open needs a fresh, unused one:
 *   - the cube's own shortcuts, matched in C before any JavaScript sees the key: ❖⇧↑ (free rotation) and ❖⌃← / ❖⌃→
 *     (a one-face switch), and not when a Linux app's keyboard-shortcuts inhibitor takes the key;
 *   - a primary press, from this computer's mouse or touchpad, on a node the shell marked cubeTrigger (its pager, its
 *     cube button, a menu row such as "Turn the cube"), never inside an app's surface, terminal or video;
 *   - Enter, keypad Enter or Space from this computer's keyboard, with no modifier and no Linux app holding the
 *     keyboard, while exactly one shown node is marked cubeTrigger 'key' (CUBE_TRIGGER_KEY): the row a shell menu's
 *     keyboard highlight is on. That is the person choosing the menu's "Turn the cube" with the keys (cube VM QA,
 *     2026-12-06: a menu choice never opened the cube). The node passes the same rules as a press.
 * Typing in an app or a text field, a click in a window, an agent's, the remote desktop's, the test hooks' or the
 * screen-sharing API's input never are. */
#ifndef LORD_CUBE_TRIGGER_H
#define LORD_CUBE_TRIGGER_H

#include <linux/input-event-codes.h>
#include "gate.h"
#include "../ui/ui.h"

/* Node.cube_trigger: 1 a press on it counts; 2 also the choice keys while it is the only such node shown */
enum { CUBE_TRIGGER_PRESS = 1, CUBE_TRIGGER_KEY = 2 };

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

/* the keys that choose a menu's highlighted row: Enter, keypad Enter, Space, with no modifier held */
static inline int cube_choice_key(int code, int meta, int ctrl, int alt) {
    return !meta && !ctrl && !alt && (code == KEY_ENTER || code == KEY_KPENTER || code == KEY_SPACE);
}

/* shown: neither it nor an ancestor has display: none or opacity 0 */
static inline int cube_node_shown(const Node *n) {
    for (const Node *p = n; p; p = p->parent) if (p->s.display_none || !(p->s.opacity > 0.001f)) return 0;
    return 1;
}

/* a choice key may open the cube: exactly one node under root is marked CUBE_TRIGGER_KEY and shown, and it passes
 * cube_node_trigger (control-sized, not the root, not in an app, a terminal or a video). Two or more marked: none
 * (a menu highlights one row). Bounded walk: at most max_nodes nodes are looked at, more is a refusal. */
static inline int cube_key_trigger(const Node *root, int max_nodes) {
    const Node *found = NULL;
    int seen = 0;
    for (const Node *n = root; n; ) {
        if (++seen > max_nodes) return 0;
        if (n->cube_trigger == CUBE_TRIGGER_KEY && cube_node_shown(n)) {
            if (found) return 0;
            found = n;
        }
        if (n->first) { n = n->first; continue; }
        while (n && n != root && !n->next) n = n->parent;
        if (!n || n == root) break;
        n = n->next;
    }
    return found && cube_node_trigger(found);
}

#endif
