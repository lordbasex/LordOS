/* pastewait.h — a paste that waits for the app to fetch the new clipboard (wl.c wl_send_paste, PASTE_WAIT_MS): whether it
 * still goes when its time comes. Whoever asked for it asked for one window and one clipboard. */
#ifndef LORD_WL_PASTEWAIT_H
#define LORD_WL_PASTEWAIT_H

typedef struct { const void *client; int win; unsigned gen; int agent; } PasteWait;     /* win: its Surf id (every Android app's window is of one client) */
/* the window with the keyboard now, the clipboard now; refused: an AI agent's keys could not go there now, or it was
 * stopped (asked only for an agent's) */
static inline int paste_goes(const PasteWait *p, const void *client, int win, unsigned gen, int refused) {
    if (!p->client || p->client != client || p->win != win) return 0;
    return !p->agent || (p->gen == gen && !refused);
}

#endif
