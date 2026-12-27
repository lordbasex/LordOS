/* handsmark.c — the nodes an agent's screenshot paints black (see handsmark.h) */
#include <math.h>
#include "handsmark.h"
#include "hands.h"

static int mark(Node *n, int *marked, int max, int *k) {
    if (n->hands_black) return 0;                   /* already marked: nothing to undo twice */
    if (*k >= max) return -1;
    n->hands_black = 1;
    marked[(*k)++] = n->id;
    return 0;
}

/* lent: under the root of the window the person lent to the agent taking it (hands_grant): its person-only surfaces
 * (handsDeny 'person', 2) show; handsDeny true never does */
static int mark_open;       /* the agent taking it is at level `full`: only handsDeny 'never' (3) is black */
static int walk(Node *n, int depth, int lent, int *marked, int max, int *k) {
    if (!n) return 0;
    if (depth > 4096) return -1;                    /* deeper than any real tree: refused */
    lent = lent || n->hands_grant;
    if (n->hands_deny == 3 || (n->hands_deny && !mark_open && !(n->hands_deny == 2 && lent))) return mark(n, marked, max, k);
    for (Node *c = n->first; c; c = c->next) if (walk(c, depth + 1, lent, marked, max, k)) return -1;
    return 0;
}

void hands_unmark_nodes(Node *(*get)(int id), const int *marked, int n) {
    for (int i = 0; i < n; i++) { Node *x = get(marked[i]); if (x) x->hands_black = 0; }
}

int hands_mark_nodes_open(Node *root, Node *(*get)(int id), const int *black, int nblack, int *marked, int max, int *n) {
    mark_open = 1;
    int r = hands_mark_nodes(root, get, black, nblack, marked, max, n);
    mark_open = 0;
    return r;
}
int hands_mark_nodes(Node *root, Node *(*get)(int id), const int *black, int nblack, int *marked, int max, int *n) {
    int k = 0, bad = 0;
    for (Node *l = root ? root->first : NULL; l && !bad; l = l->next) {
        if (l->s.z_index >= HANDS_SYSTEM_Z) {
            for (Node *c = l->first; c && !bad; c = c->next) bad = mark(c, marked, max, &k);
        } else bad = walk(l, 0, 0, marked, max, &k);
    }
    for (int i = 0; i < nblack && !bad; i++) {
        Node *b = get(black[i]);
        bad = b ? mark(b, marked, max, &k) : -1;
    }
    if (bad) { hands_unmark_nodes(get, marked, k); *n = 0; return -1; }
    *n = k;
    return 0;
}

/* ---- an isolated app's boxes (handsmark.h hands_boxes) ---- */
typedef struct { int n, max, over, hidden; int16_t (*b)[4]; uint8_t *k; } Boxes;
typedef struct { float x0, y0, x1, y1; } BRect;
/* a box already said holds all of it and closes as much: the same kind, never, or protected over person-only (no Hands
 * level opens a protected box, so what is person-only inside one needs no box of its own) */
static int boxes_has(const Boxes *m, int kind, float x0, float y0, float x1, float y1) {
    for (int i = 0; i < m->n; i++)
        if ((m->k[i] == kind || m->k[i] == 3 || (kind == 1 && m->k[i] == 2)) && x0 >= m->b[i][0] && y0 >= m->b[i][1] && x1 <= m->b[i][0] + m->b[i][2] && y1 <= m->b[i][1] + m->b[i][3]) return 1;
    return 0;
}
static int boxes_add(Boxes *m, int kind, float fx, float fy, float fw, float fh) {
    if (boxes_has(m, kind, fx, fy, fx + fw, fy + fh)) return 0;
    if (m->n >= m->max) { m->over = 1; return -1; }
    m->k[m->n] = (uint8_t)kind;
    m->b[m->n][0] = (int16_t)fx; m->b[m->n][1] = (int16_t)fy; m->b[m->n][2] = (int16_t)fw; m->b[m->n][3] = (int16_t)fh;
    m->n++;
    return 0;
}
/* the strongest kind among what n holds (itself too), for a subtree an overflow-hidden parent cuts away whole */
static int boxes_kind_under(const Node *n, int depth, int deny, int prot) {
    if (!n || n->s.display_none) return 0;
    if (depth > 4096) return 3;                     /* too deep to ask: as if never were there */
    int own = n->hands_deny == 3 ? 3 : n->hands_deny ? 1 : 0;
    if (own > deny) deny = own;
    if (n->protect) prot = 1;
    int kind = n->w > 0 && n->h > 0 ? (deny == 3 ? 3 : prot ? 2 : deny) : 0;
    for (const Node *c = n->first; c && kind < 3; c = c->next) { int k = boxes_kind_under(c, depth + 1, deny, prot); if (k > kind) kind = k; }
    return kind;
}
/* deny: the handsDeny kind that comes from above (0 none, 1 person-only, 3 never); prot: a protected node is above */
static void boxes_walk(const Node *n, int depth, BRect clip, int deny, int prot, Boxes *m) {
    if (!n || n->s.display_none || m->over) return;
    if (depth > 4096) { m->over = 1; return; }
    BRect r = { n->ax, n->ay, n->ax + n->w, n->ay + n->h };
    int own = n->hands_deny == 3 ? 3 : n->hands_deny ? 1 : 0;
    if (own > deny) deny = own;
    if (n->protect) prot = 1;
    /* protected wins over a person-only mark on the same node: `full` opens kind 1, never kind 2 */
    int kind = deny == 3 ? 3 : prot ? 2 : deny;
    if (kind) {
        /* drawn through a scale or a rotation (its own or one above): where it shows is the transformed rectangle's
         * bounding box, as paint.c's hit test goes through the transform. None to ask: the whole window (fail closed) */
        if (n->has_tf) {
            if (!n->tf) { m->over = 1; return; }
            Box t = affine_box(n->tf->world, (Box){ r.x0, r.y0, r.x1, r.y1 });
            if (!(t.x1 >= t.x0) || !(t.y1 >= t.y0)) { m->over = 1; return; }      /* NaN */
            r = (BRect){ t.x0, t.y0, t.x1, t.y1 };
        }
        BRect a = { r.x0 > clip.x0 ? r.x0 : clip.x0, r.y0 > clip.y0 ? r.y0 : clip.y0, r.x1 < clip.x1 ? r.x1 : clip.x1, r.y1 < clip.y1 ? r.y1 : clip.y1 };
        if (a.x1 > a.x0 && a.y1 > a.y0) {
            float fx = floorf(a.x0), fy = floorf(a.y0);
            /* what lies whole inside a box already said needs none of its own (a list's items, a sheet's fields) */
            if (boxes_add(m, kind, fx, fy, ceilf(a.x1 - fx), ceilf(a.y1 - fy))) return;
        } else if (n->w > 0 && n->h > 0 && kind > m->hidden) m->hidden = kind;   /* laid out, and out of sight (scrolled away) */
    }
    /* what it clips away is not on the screen. A transformed clip narrows by the bounding box of where it shows (r,
     * above for a marked node; asked here for the others): more may stay marked, never less */
    if (n->s.overflow_hidden) {
        if (n->has_tf && !kind) {
            if (!n->tf) { m->over = 1; return; }
            Box t = affine_box(n->tf->world, (Box){ r.x0, r.y0, r.x1, r.y1 });
            if (!(t.x1 >= t.x0) || !(t.y1 >= t.y0)) { m->over = 1; return; }
            r = (BRect){ t.x0, t.y0, t.x1, t.y1 };
        }
        if (r.x0 > clip.x0) clip.x0 = r.x0;
        if (r.y0 > clip.y0) clip.y0 = r.y0;
        if (r.x1 < clip.x1) clip.x1 = r.x1;
        if (r.y1 < clip.y1) clip.y1 = r.y1;
        if (clip.x1 <= clip.x0 || clip.y1 <= clip.y0) {          /* all it holds is cut away: no box, but it is there */
            for (const Node *c = n->first; c; c = c->next) { int k = boxes_kind_under(c, depth + 1, deny, prot); if (k > m->hidden) m->hidden = k; }
            return;
        }
    }
    for (const Node *c = n->first; c; c = c->next) boxes_walk(c, depth + 1, clip, deny, prot, m);
}
int hands_boxes(const Node *root, float cw, float ch, int16_t b[][4], uint8_t *k, int max) {
    if (!root || !b || !k || max < 0 || !(cw >= 1) || !(ch >= 1) || cw > 32767 || ch > 32767) return -1;
    Boxes m = { .max = max, .b = b, .k = k };
    boxes_walk(root, 0, (BRect){ 0, 0, cw, ch }, 0, 0, &m);
    /* A person-only or protected place that is laid out but scrolled or clipped wholly out of sight has no box, and a
     * field in it may still hold the keyboard. The session refuses an agent's keys and text while a box of the app
     * shows (brokerhands_keys), so the place keeps one: a pixel at the window's corner, of its kind (protected over
     * person-only: a password field's keys are no level's). It is the session that refuses, never the app. */
    if (!m.over && m.hidden) {
        int seen = 0;
        for (int i = 0; i < m.n; i++) if (m.k[i] == m.hidden || m.k[i] == 3 || (m.hidden == 1 && m.k[i] == 2)) seen = 1;
        if (!seen) boxes_add(&m, m.hidden, 0, 0, 1, 1);
    }
    return m.over ? -1 : m.n;
}

/* ---- a node's place and the open pop-ups (handsmark.h) ---- */
int hands_node_why(const Node *n, const Node *root, int open) {
    int soft = 0;
    for (const Node *a = n; a; a = a->parent) {
        if (a->protect) return HANDS_WHY_PROTECTED;
        if (a->hands_deny == 3) return HANDS_WHY_NEVER;
        if (a->hands_deny == 2) soft = 1;
        else if (a->hands_deny && !open) return HANDS_WHY_DENIED_NODE;
        if (a->hands_grant) soft = 0;           /* what is under the lent window's root is lent */
        if (root && a->parent == root && a->s.z_index >= HANDS_SYSTEM_Z) return HANDS_WHY_SYSTEM;
    }
    return soft && !open ? HANDS_WHY_DENIED_NODE : 0;
}
/* A layer's band by its zIndex, compared as the float it is: a cast to int of a NaN or of a value outside an int's
 * range is undefined in C. NaN says nothing of where the layer is drawn: the pop-up layers' rules, the strictest. */
enum { BAND_PLACE, BAND_POPUP, BAND_SYSTEM };
static int z_band(float z) {
    if (z != z) return BAND_POPUP;
    if (z >= (float)HANDS_SYSTEM_Z) return BAND_SYSTEM;
    return z >= (float)HANDS_POPUP_Z0 && z < (float)HANDS_POPUP_Z1 ? BAND_POPUP : BAND_PLACE;
}
/* a person-only surface's, whatever opens it for a click: level `full`, the lent window's root */
static int popup_persons(const Node *n) {
    for (const Node *a = n; a; a = a->parent) if (a->hands_deny) return 1;
    return 0;
}
static int popup_lent(const Node *n) {
    for (const Node *a = n; a; a = a->parent) if (a->hands_grant) return 1;
    return 0;
}
/* the reason a final node is refused with (handsFinalWhy): the final step's own, or the launch's (QA round 8, A-3) */
static int final_why(const Node *n) {
    return n->hands_final_why == 1 ? HANDS_WHY_NEVER : n->hands_final_why == 2 ? HANDS_WHY_DENIED_NODE : HANDS_WHY_FINAL;
}
/* menu: n is in a menu or list that says it takes the keys (handsPopup), where a final row counts */
static int popup_walk(const Node *n, const Node *root, int depth, int menu) {
    if (!n || n->s.display_none) return 0;
    if (depth > 4096) return HANDS_WHY_NEVER;
    if (n->hands_popup == 1) menu = 1;           /* (2, a panel of LordOS's own, is classified but no menu) */
    /* a box that takes no click itself (box-none: the layer's and Overlay's scope boxes) is no pop-up, what it holds is */
    if (n->s.pointer_none != POINTER_BOX_NONE) {
        int w = hands_node_why(n, root, 0);
        if (w) return w;
        if (popup_persons(n)) return HANDS_WHY_DENIED_NODE;
        /* a menu's final row (Delete Immediately, Empty Trash): the keys could choose it, and a key has no row to be
         * asked for ('auto', 2, is final inside a person-only surface only: refused above, or here in the window
         * the person lent, as its click is, main.c hands_final_place). Only in a menu:
         * a sheet with a final button and fields keeps the agent's text (the final button is asked at its press) */
        if (menu && (n->hands_final == 1 || (n->hands_final == 2 && popup_lent(n)))) return final_why(n);
    }
    for (const Node *c = n->first; c; c = c->next) { int w = popup_walk(c, root, depth + 1, menu); if (w) return w; }
    return 0;
}
/* the menus and lists drawn in place (handsPopup) under n, which is not one of the pop-up layers */
static int inplace_walk(const Node *n, const Node *root, int depth) {
    if (!n || n->s.display_none) return 0;
    if (depth > 4096) return HANDS_WHY_NEVER;
    if (n->hands_popup == 1) return popup_walk(n, root, depth, 1);
    for (const Node *c = n->first; c; c = c->next) { int w = inplace_walk(c, root, depth + 1); if (w) return w; }
    return 0;
}
/* The text field that has the keys now: one holder, here, said by the SDK's focus code at every change of the text
 * focus (lord.hands.textField; hands_field_set). Saying the next one, or none, replaces it: there is no mark on a node
 * to clear, so none can be left behind. id and serial: a node that took a freed id is not it. */
static int field_id;
static uint64_t field_serial;
int hands_field_node_ok(const Node *n, const Node *root) {
    if (!n || !root || n->type != NODE_VIEW || n->s.pointer_none == POINTER_BOX_NONE) return 0;
    if (n == root || n->parent == root || (n->parent && n->parent->parent == root)) return 0;
    return 1;
}
void hands_field_set(const Node *n) { field_id = n ? n->id : 0; field_serial = n ? n->serial : 0; }
/* under n: the classified menu (handsPopup), or the text field with the keys */
static int popup_has(const Node *n, int depth, int field) {
    if (!n || n->s.display_none || depth > 4096) return 0;
    if (field ? (field_id > 0 && n->id == field_id && n->serial == field_serial) : n->hands_popup) return 1;
    for (const Node *c = n->first; c; c = c->next) if (popup_has(c, depth + 1, field)) return 1;
    return 0;
}
/* n is bigger than a point: by its box once the layer is laid out (laid), before that by its style (a theme's keeper
 * of a layer is a box of a fixed 1 x 1: nothing, laid out or not; any other box counts until its size is known) */
static int bigger_than_point(const Node *n, int laid) {
    if (laid) return n->w > 1 && n->h > 1;
    return !(n->s.width.unit == UNIT_PX && n->s.width.v <= 1 && n->s.height.unit == UNIT_PX && n->s.height.v <= 1);
}
/* something of n shows: a box of its own (not box-none), bigger than a point */
static int popup_shows(const Node *n, int depth, int laid) {
    if (!n || n->s.display_none) return 0;
    if (depth > 4096) return 1;
    if (n->s.pointer_none != POINTER_BOX_NONE && bigger_than_point(n, laid)) return 1;
    for (const Node *c = n->first; c; c = c->next) if (popup_shows(c, depth + 1, laid)) return 1;
    return 0;
}
/* content of n that no handsPopup box holds: something drawn that is not a plain box (a text, a picture, a terminal, a
 * window's surface…), outside every classified box. A plain box around or beside the menu (a backdrop that closes it, a
 * frame, a spacer) is nothing a key could choose; a row is read by its text or its icon. */
static int popup_loose(const Node *n, int depth, int laid) {
    if (!n || n->s.display_none) return 0;
    if (depth > 4096) return 1;
    if (n->hands_popup) return 0;
    if (n->type != NODE_VIEW && bigger_than_point(n, laid)) return 1;
    for (const Node *c = n->first; c; c = c->next) if (popup_loose(c, depth + 1, laid)) return 1;
    return 0;
}
/* the surface c of a pop-up layer holds something nothing classified. With no handsPopup box in it: whatever shows.
 * With one: what is drawn outside it (security review 2026-12-14: one mark anywhere used to classify the whole
 * surface, so a marked box beside an unmarked menu switched both rules off for it). */
static int popup_unclassified(const Node *c, int laid) {
    return popup_has(c, 0, 0) ? popup_loose(c, 0, laid) : popup_shows(c, 0, laid);
}
int ui_popup_shows(const Node *root) {
    for (const Node *l = root ? root->first : NULL; l; l = l->next) {
        float z = l->s.z_index;
        if (!(z >= (float)HANDS_POPUP_Z0 && z < (float)UI_MODAL_Z1)) continue;
        for (const Node *c = l->first; c; c = c->next) if (popup_shows(c, 0, l->layout_ok)) return 1;
    }
    return 0;
}
int hands_popup_why(const Node *root) {
    for (const Node *l = root ? root->first : NULL; l; l = l->next) {
        int band = z_band(l->s.z_index);
        if (band == BAND_SYSTEM) continue;                  /* the system band: hands_prompt_up, and never an agent's */
        if (band == BAND_PLACE) { int w = inplace_walk(l, root, 0); if (w) return w; continue; }
        /* the layer's own container is not a pop-up: what it holds is */
        for (const Node *c = l->first; c; c = c->next) { int w = popup_walk(c, root, 0, 0); if (w) return w; }
    }
    /* Fail closed (Claude Security on H-1, 2026-12-14): a surface of those layers that nothing classified. A theme's
     * menu takes the keys with a token, no node, and lord-server cannot know its rows: with no handsPopup in it, it is
     * refused whatever it holds. Asked after everything above, so the one thing that lifts it, the text field with the
     * keys inside that very surface (hands_field_set), lifts nothing else. */
    for (const Node *l = root ? root->first : NULL; l; l = l->next) {
        if (z_band(l->s.z_index) != BAND_POPUP) continue;
        for (const Node *c = l->first; c; c = c->next)
            if (!popup_has(c, 0, 1) && popup_unclassified(c, l->layout_ok)) return HANDS_WHY_DENIED_NODE;
    }
    return 0;
}

/* the lit rows (handsSelected) under n: *seen counts them; → the HANDS_WHY_* of the first that is the person's */
static int enter_walk(const Node *n, const Node *root, const Node *top, int depth, int *seen) {
    if (!n || n->s.display_none) return 0;
    if (depth > 4096) return HANDS_WHY_NEVER;
    if (n->hands_selected) {
        (*seen)++;
        /* the row and what it holds, as a menu's row is asked (never, person-only, protected, final) */
        int w = popup_walk(n, root, depth, 1);
        if (w) return w;
        /* and what it is drawn in, up to the surface: a final box around the row */
        for (const Node *a = n->parent; a && a != top->parent; a = a->parent)
            if (a->hands_final == 1 || (a->hands_final == 2 && popup_lent(a))) return final_why(a);
    }
    for (const Node *c = n->first; c; c = c->next) { int w = enter_walk(c, root, top, depth + 1, seen); if (w) return w; }
    return 0;
}
int hands_popup_enter_why(const Node *root) {
    for (const Node *l = root ? root->first : NULL; l; l = l->next) {
        if (z_band(l->s.z_index) != BAND_POPUP) continue;
        for (const Node *c = l->first; c; c = c->next) {
            /* the surface that holds the field with the keys: its lit row is asked, classified or not (the SDK's own
             * Search is a panel) */
            if (!popup_has(c, 0, 1)) continue;
            int seen = 0, w = enter_walk(c, root, c, 0, &seen);
            if (w) return w == HANDS_WHY_PROTECTED ? HANDS_WHY_PASSWORD : w;
            /* nothing lit: one of LordOS's own (classified whole) has a field whose Enter is the field's (Live Speech,
             * a form); one with anything unclassified says nothing of what its Enter runs: fail closed */
            if (!seen && popup_unclassified(c, l->layout_ok)) return HANDS_WHY_DENIED_NODE;
        }
    }
    return 0;
}
