/* sndroid.h — Android's recordings and AI agents (snd.c; droid/droidagent.h): the decisions alone, for build/droidcam-test.
 * A recording is asked about when it begins, or goes on after a pause; one an agent set off is gated: muted for as long as
 * it lasts, or until the person unmutes it.
 *
 * The sound server remembers an app's mute and puts it back on its next recording, some milliseconds after that one began.
 * left says that the mute it remembers may be ours, so a recording that is the person's is unmuted in its first
 * SNDROID_SETTLE_S, as often as the sound server puts the mute back (it can come after our unmute). A mute seen later, or
 * any word of theirs on an Android recording (sndroid_person), is their choice: it ends left and is never undone. So left
 * outlives the unmute, and does no harm: while it holds, no mute of theirs was seen.
 *
 * What was known is lost with the connection. A recording that was there before the first list, muted while left, stays
 * gated; so does any that begins within SNDROID_BACK_S of a connection that came back after one was gated (lost), as
 * Android's recordings begin again when the sound server does. It fails closed: the person's own is muted then too, until
 * they unmute it. */
#ifndef LORD_SOUND_SNDROID_H
#define LORD_SOUND_SNDROID_H

#define SNDROID_SETTLE_S 3.0
#define SNDROID_BACK_S 10.0

typedef struct { int left, lost; double connected; } SnDroid;    /* connected: when, in seconds */
typedef struct { int gated; double began; } SnDroidRec;          /* one recording; carried from one report to the next */
enum { SNDROID_NOTHING, SNDROID_MUTE, SNDROID_UNMUTE, SNDROID_FORGET };   /* FORGET: the mute remembered isn't ours now */

/* known: reported before; first: before the first list of this connection ended. agent(1): it was gated before the
 * connection was lost, only tell the person; agent(0): is it an agent's? */
static inline int sndroid_step(const SnDroid *d, SnDroidRec *r, int known, int first, int was_corked, int corked, int muted, double now, int (*agent)(int)) {
    int begins = !corked && (!known || was_corked);
    if (!known) *r = (SnDroidRec){ 0, 0 };
    if (begins) {
        int before = !known && ((first && d->left && muted) || (d->lost && now - d->connected < SNDROID_BACK_S));
        r->began = now;
        r->gated = agent(before);
    }
    if (r->gated) return muted ? SNDROID_NOTHING : SNDROID_MUTE;
    if (corked || !muted || !d->left) return SNDROID_NOTHING;
    return now - r->began < SNDROID_SETTLE_S ? SNDROID_UNMUTE : SNDROID_FORGET;
}
/* the person muted or unmuted this recording in LordOS */
static inline void sndroid_person(SnDroid *d, SnDroidRec *r) { r->gated = 0; d->left = 0; }
/* the connection ended; any: a recording was gated */
static inline void sndroid_disconnected(SnDroid *d, int any, double now) {
    d->lost = any || (d->lost && now - d->connected < SNDROID_BACK_S);
    if (any) d->left = 1;
}

#endif
