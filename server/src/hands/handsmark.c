/* handsmark.c — the nodes an agent's screenshot paints black (see handsmark.h) */
#include <math.h>
#include "handsmark.h"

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
typedef struct { int n, max, over; int16_t (*b)[4]; uint8_t *k; } Boxes;
typedef struct { float x0, y0, x1, y1; } BRect;
/* a box of the same kind (or never, which closes more) already said holds all of it */
static int boxes_has(const Boxes *m, int kind, float x0, float y0, float x1, float y1) {
    for (int i = 0; i < m->n; i++)
        if ((m->k[i] == kind || m->k[i] == 3) && x0 >= m->b[i][0] && y0 >= m->b[i][1] && x1 <= m->b[i][0] + m->b[i][2] && y1 <= m->b[i][1] + m->b[i][3]) return 1;
    return 0;
}
/* deny: the handsDeny kind that comes from above (0 none, 1 person-only, 3 never) */
static void boxes_walk(const Node *n, int depth, BRect clip, int deny, Boxes *m) {
    if (!n || n->s.display_none || m->over) return;
    if (depth > 4096) { m->over = 1; return; }
    BRect r = { n->ax, n->ay, n->ax + n->w, n->ay + n->h };
    int own = n->hands_deny == 3 ? 3 : n->hands_deny ? 1 : 0;
    if (own > deny) deny = own;
    /* protected wins over a person-only mark on the same node: `full` opens kind 1, never kind 2 */
    int kind = deny == 3 ? 3 : n->protect ? 2 : deny;
    if (kind) {
        BRect a = { r.x0 > clip.x0 ? r.x0 : clip.x0, r.y0 > clip.y0 ? r.y0 : clip.y0, r.x1 < clip.x1 ? r.x1 : clip.x1, r.y1 < clip.y1 ? r.y1 : clip.y1 };
        if (a.x1 - a.x0 >= 1 && a.y1 - a.y0 >= 1) {
            float fx = floorf(a.x0), fy = floorf(a.y0), fw = ceilf(a.x1 - fx), fh = ceilf(a.y1 - fy);
            /* what lies whole inside a box already said needs none of its own (a list's items, a sheet's fields) */
            if (!boxes_has(m, kind, fx, fy, fx + fw, fy + fh)) {
                if (m->n >= m->max) { m->over = 1; return; }
                m->k[m->n] = (uint8_t)kind;
                m->b[m->n][0] = (int16_t)fx; m->b[m->n][1] = (int16_t)fy; m->b[m->n][2] = (int16_t)fw; m->b[m->n][3] = (int16_t)fh;
                m->n++;
            }
        }
    }
    if (n->s.overflow_hidden) {                     /* what it clips away is not on the screen */
        if (r.x0 > clip.x0) clip.x0 = r.x0;
        if (r.y0 > clip.y0) clip.y0 = r.y0;
        if (r.x1 < clip.x1) clip.x1 = r.x1;
        if (r.y1 < clip.y1) clip.y1 = r.y1;
        if (clip.x1 <= clip.x0 || clip.y1 <= clip.y0) return;
    }
    for (const Node *c = n->first; c; c = c->next) boxes_walk(c, depth + 1, clip, deny, m);
}
int hands_boxes(const Node *root, float cw, float ch, int16_t b[][4], uint8_t *k, int max) {
    if (!root || !b || !k || max < 0 || !(cw >= 1) || !(ch >= 1) || cw > 32767 || ch > 32767) return -1;
    Boxes m = { .max = max, .b = b, .k = k };
    boxes_walk(root, 0, (BRect){ 0, 0, cw, ch }, 0, &m);
    return m.over ? -1 : m.n;
}
