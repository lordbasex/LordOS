/* handsmark.h — what an agent's screenshot leaves out (docs/HANDS.md "Screenshots"): every surface of the system band
 * (the root's layers at zIndex 100 and above), every handsDeny node and, with an allowlist, the nodes hands.c names
 * (other apps' windows) are marked hands_black for the length of the capture, then put back: the capture (paint.c, in
 * paint_hands_capture) paints each solid black over its whole box, in every path (a display, a window, a region). A
 * mark is not `protect`, so a window holding a marked node is still captured (with the node black). Fail closed:
 * when not every one of them can be marked, none stays marked and the capture must not happen. Tested by
 * tests/hands_test.c on a tree of its own. */
#ifndef LORD_HANDS_HANDSMARK_H
#define LORD_HANDS_HANDSMARK_H

#include "../ui/ui.h"

#define HANDS_SYSTEM_Z 100
#define HANDS_MARK_MAX 512          /* system surfaces and handsDeny nodes (with HANDS_BLACK_MAX more for an allowlist) */

/* marks into marked[max] (their ids, *n of them): 0, or -1 with every mark undone (too many, or a black id unknown) */
int  hands_mark_nodes(Node *root, Node *(*get)(int id), const int *black, int nblack, int *marked, int max, int *n);
/* the same for an agent at level `full` (hands.h): of the handsDeny nodes only 'never' (3) is black; the system band and
 * the black list as always */
int  hands_mark_nodes_open(Node *root, Node *(*get)(int id), const int *black, int nblack, int *marked, int max, int *n);
void hands_unmark_nodes(Node *(*get)(int id), const int *marked, int n);

/* An isolated app's handsDeny and protected boxes (sec/broker.h BOP_HANDS_MARKS; app/appclient.c says them to the
 * session, which sees only the window). root is laid out; cw x ch is the window. Kinds: 1 person-only (Hands level
 * `full` opens it), 2 protected, 3 handsDeny 'never'. handsDeny and protected are the subtree's, as in the desktop's own
 * process (hands_node_place goes up the parents): what such a node holds is marked wherever it is drawn, so a list that
 * hangs below its anchor, a menu, or what a node of no size holds, has a box of its own when it leaves the boxes
 * already said (before, only the node's own box was marked). What an overflow-hidden parent clips away is not on the
 * screen and has no box where it would be; but while a marked place is laid out and wholly out of sight (scrolled
 * away: a field in it may still hold the keyboard) one box of a pixel at the window's corner, of its kind, keeps an
 * agent's keys and text refused by the session (brokerhands_keys). → how many boxes
 * (0..max), or -1: more than max, or too deep; the caller then closes the whole window (fail closed). A marked node drawn
 * through a scale or rotation says the bounding box of where it shows. */
int  hands_boxes(const Node *root, float cw, float ch, int16_t b[][4], uint8_t *k, int max);

/* Where a node of the desktop's own process is, for an agent's click, key or text: 0 (the agent's), or a HANDS_WHY_*
 * (hands.h): PROTECTED (it or a parent is protected), NEVER (handsDeny 'never'), DENIED_NODE (handsDeny true below
 * `full`; handsDeny 'person' below `full` and not under the root of the lent window, hands_grant), SYSTEM (a layer of the
 * system band). open: the call's connection is at level `full`. */
int  hands_node_why(const Node *n, const Node *root, int open);
/* The pop-ups open now (QA 2026-12-13, H-1). A list, a menu or a popover the person opened with the pointer takes the
 * keys as a listener, with no node holding the keyboard focus, so the focused node says nothing of it: what is drawn in
 * the root's `overlay` and `popover` layers (HANDS_POPUP_Z0 <= zIndex < HANDS_POPUP_Z1: the launcher and search, menus,
 * select lists, popovers, panels; sdk/layers.js) is asked instead. → 0, or the HANDS_WHY_* of the first node there that
 * is a person-only surface's (handsDeny of any kind on it or above it), protected, or never: an agent's keys and text are
 * then refused whatever has the focus. At every level and in a lent window too: the keys into a list have no node, so
 * none of what a click on a row is checked for (final, the lent window's keys, the action's risk) could be asked;
 * the agent that may reach the list clicks its rows. A box that takes no click itself (pointerEvents box-none: Layer's
 * and Overlay's scope box, there even with nothing open in it) is no pop-up; what it holds is. Not asked: the modal
 * layer (a dialog that owns the keyboard is refused by its root, hands.c GATE_KEYS, with its own word), tooltips, drag
 * images and notifications (they take no key), the system band (hands_prompt_up). Too deep to ask: NEVER (fail closed).
 * A menu says it takes the keys with handsPopup (ui.h hands_popup; the SDK's context menu and list controls): in one,
 * a final row (handsFinal true) counts as well: FINAL (not in a sheet, whose fields the agent may fill). And a menu
 * drawn in place, in no layer, is found by that mark wherever it shows in the tree, and what it holds is asked the
 * same way (QA 2026-12-13: Files' menu with "Share with an Android app", a never row, took an agent's Down, and the
 * person's Return then chose the row the agent had moved to).
 * Fail closed: in those two layers the mark also says "this surface has been classified". A surface there that shows
 * and holds no handsPopup (a theme's menu or panel that nothing marked) answers DENIED_NODE whatever it holds, since a
 * menu takes the keys with a token and no node, and its rows cannot be known. One thing lifts that, and only that:
 * the text field that has the keys sits inside that very surface (the launcher's and Search's field). Which field
 * that is, is held here (hands_field_set), not on a node: the SDK's focus code says it at every change of the text
 * focus (lord.hands.textField, js_hands.c), a menu's token says "none", and the next word replaces the last, so
 * nothing stale can stay. It GIVES, so it is asked last: a person-only surface, a protected one, a never or final
 * row are refused above whatever it holds. handsPopup is the theme's or the SDK's own declaration: the rule catches
 * a surface nobody classified, not one classified falsely. A community theme's code on the stack can only clear the
 * holder. */
#define HANDS_POPUP_Z0 40
#define HANDS_POPUP_Z1 60
#define UI_MODAL_Z1 80          /* the modal layer (60) ends below the tooltips' (sdk/layers.js LAYERS) */
int  hands_popup_why(const Node *root);
/* a menu, a dialog, the launcher or Search shows (the overlay, popover and modal layers), whoever's: the keys are LordOS's, not
 * the window's in front (a game controller's presses stop there, droid/pads.h). Tooltips and notifications don't count. */
int  ui_popup_shows(const Node *root);
/* An agent's Enter (Return, KP_Enter, a newline in typed text) where the field excuses a surface: a launcher's or
 * Search's Enter runs the lit result, which is no node the key gate could ask. The surface says which row that is
 * (handsSelected, ui.h hands_selected). → 0, or: the HANDS_WHY_* of a lit row that is the person's (never,
 * person-only, protected → PASSWORD, final → FINAL: "Log out", a power action, anything final a search finds);
 * DENIED_NODE when the surface holds the field with the keys and no lit row at all (it does not report what its Enter
 * runs: fail closed, an empty list too). Other keys and text are not asked here: the agent goes on typing. Not asked
 * for a classified surface (handsPopup: its rows refuse every key already) nor outside the pop-up layers. */
int  hands_popup_enter_why(const Node *root);
/* the text field with the keys now (its box), or NULL for none */
void hands_field_set(const Node *n);
/* n can be a text field's box (lord.hands.textField takes nothing else): a plain box that takes the pointer, below a
 * surface of a layer; not the root, a layer, a surface (a layer's child), a text, a picture or a box-none scope */
int  hands_field_node_ok(const Node *n, const Node *root);

#endif
