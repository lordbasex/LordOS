/* droidagent.h — whether what an Android app starts now is an AI agent's doing. The camera and the microphone are the
 * person's at every Hands level (AGENTS.md, 2026-12-04), but an Android app opens them itself, some time after the click
 * that asked for it, and Android never says which click that was. So a camera or a recording that begins is the agent's
 * when any of these holds (it fails closed: the person closes it in the app and opens it again):
 *   - the last input on this computer was the agent's (hands.h hands_agent_owns_input);
 *   - the agent's last input was less than DROIDAGENT_WAIT_S ago, whatever the person pressed since;
 *   - Android's last press, key, wheel step or launch was the agent's: the person has not touched Android after it, only
 *     something else. */
#ifndef LORD_DROID_DROIDAGENT_H
#define LORD_DROID_DROIDAGENT_H

#define DROIDAGENT_WAIT_S 10.0

/* wl.c, js_sys.c: an input goes to an Android window now, or an Android app is launched; agent: it is an agent's (or late) */
void droidagent_input(int agent);
/* a camera or a recording Android begins now is an agent's */
int  droidagent_now(void);
/* wl.c, wl_textinput.c, before a press, a key or text (DROIDAGENT_KEY) or a wheel step (DROIDAGENT_WHEEL) goes to an
 * Android window: 1 when it is an agent's and Android has the camera open or records now, so it would be able to take the
 * photo or start the video. LordOS can't tell which of the app's buttons it is, nor which app captures: none goes, and
 * the agent's call is answered "person-only". A key is also the agent's while the last input is its own, not only while
 * its event is delivered: what the shell sends a moment later for it (the on-screen keyboard's taps, a panel's paste, an
 * input method's text). A person's press or key makes the input theirs before it gets here; their wheel doesn't. */
enum { DROIDAGENT_KEY, DROIDAGENT_WHEEL };
int  droidagent_refused(int what);
/* Something that goes to Android later than it was asked for (a paste that waits, queued taps). Whose it is, is decided
 * when it is asked for, with droidagent_asks(); what is sent between droidagent_late(that) and droidagent_late(0) is then
 * the agent's, whatever the person pressed meanwhile. */
int  droidagent_asks(void);
void droidagent_late(int agent);
/* the rule alone (build/droidcam-test). age_s: seconds since the agent's last input, < 0 never; droid_agent: Android's
 * last input was the agent's */
int  droidagent_rule(int owns, double age_s, int droid_agent);

#endif
