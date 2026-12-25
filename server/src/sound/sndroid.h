/* sndroid.h — Android's recordings and AI agents (snd.c; droid/droidagent.h): the decision alone, for build/droidcam-test.
 * A recording is asked about when it begins, or goes on after a pause; one an agent set off is muted for as long as it
 * lasts. The sound server remembers an app's mute and puts it back on its next recording, some milliseconds after that one
 * began, so a recording that is the person's is unmuted whenever a mute of ours (left) shows on it: never one of theirs. */
#ifndef LORD_SOUND_SNDROID_H
#define LORD_SOUND_SNDROID_H

enum { SNDROID_NOTHING, SNDROID_MUTE, SNDROID_UNMUTE };
static inline int sndroid_step(int known, int was_corked, int corked, int muted, int *gated, int left, int (*agent)(void)) {
    int begins = !corked && (!known || was_corked);
    if (!known) *gated = 0;
    if (begins) *gated = agent();
    if (*gated) return muted ? SNDROID_NOTHING : SNDROID_MUTE;
    return !corked && muted && left ? SNDROID_UNMUTE : SNDROID_NOTHING;
}

#endif
