/* handsmark.c — the nodes an agent's screenshot paints black (see handsmark.h) */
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
