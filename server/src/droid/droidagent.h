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

/* The one gate of everything that goes to an Android window (wl.c wl__input, which every sender in src/wl passes before its
 * first event; tests/wl_input_gate_test.mjs fails for one that doesn't). 1: send it, 0: don't.
 *   PRESS: a button, a key, a touch, a pen or text goes down there, or files are dropped. While Android has the camera
 *     open or records, an agent's would be able to take the photo or start the video: LordOS can't tell which of the app's
 *     buttons it is, nor which app captures, so none goes, and the agent's call is answered "person-only". What goes is
 *     Android's last input, whoever's it is.
 *   WHEEL: a wheel step, a scroll or a gesture. Refused only while it is the agent's own: a person's wheel doesn't make the
 *     input theirs (hands.h), so while the last input is the agent's theirs still goes. It says nothing about the person.
 *   STATE: the window gets the keyboard, another size or state, or is asked to close. Always goes; an agent's is noted, as
 *     an app may open the camera when it comes to the front.
 *   MOVE: a move, a release. Always goes: nothing begins with it. Android is told whose it is, as with PRESS and WHEEL.
 *   PASS: an end, an offer of the clipboard. The same, and whose it is doesn't matter. */
enum { DROIDAGENT_PRESS, DROIDAGENT_WHEEL, DROIDAGENT_STATE, DROIDAGENT_MOVE, DROIDAGENT_PASS };
/* An agent's press or wheel is also only what Hands let through just now (hands.h hands_droid_passed: its level, the
 * person's permission for the app, the picture they saw): what comes from anywhere else (LordOS's own panels, a timer) is
 * refused, when it is asked for and again when it is sent. The two are asked in this order: capture, then Hands. Hands' answer includes that every layer in the window is
 * still the allowed app's at this moment (wl/droidlayers.h). */
int  droidagent_gate(int what);
int  droidagent_busy(void);                 /* Android has the camera open or records: Hands asks the person nothing then */
/* Whose a request is now: the agent's while its event is delivered, while the last input is its own, or inside
 * droidagent_late. What is sent later than it was asked for (a paste that waits, queued taps) keeps the answer it had when
 * it was asked for, and is sent between droidagent_late(that) and droidagent_back(what it returned): the agent's then,
 * whatever the person pressed meanwhile. js.c does so for every call of JavaScript whose run an agent set off, a timer
 * included. */
int  droidagent_asks(void);
int  droidagent_late(int agent);
void droidagent_back(int was);
/* an Android app is launched, or gets files from the person: whose it is counts as Android's last input */
void droidagent_input(int agent);
/* a camera or a recording Android begins now is an agent's */
int  droidagent_now(void);
/* the rule alone (build/droidcam-test). age_s: seconds since the agent's last input, < 0 never; droid_agent: Android's
 * last input was the agent's */
int  droidagent_rule(int owns, double age_s, int droid_agent);

#endif
