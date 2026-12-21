// themestack.js — keeps the windows' front-to-back order across a live theme switch (QA Round 9 TS-1; the rules are in
// themestackmodel.js). themes.use saves the order (settings.themeStack); the new context reads it once at start
// (startThemeStack, from reopenAfterThemeSwitch) and puts it back after reopening the LordOS app windows, then again each
// time lord-server announces one of the windows that stayed connected (sdk/wayland.js 'map'), for a short while only:
// those maps come after the theme's start, and each new one would otherwise take the front and the keyboard.
// (QA Round 10 TS-1) Two more holds: a window announced again is put back in its place before the keyboard is given to
// anyone (themeStackPlaces: no window gets the keyboard for a moment, which moved Android's focus to its task and made
// Android's composer ask to raise it), and for RAISE_HOLD_MS an Android window's raise of one of the windows the saved
// order places is dropped (themeStackDropsRaise; Android also moves its focus when its windows are configured again).
import { windows, wm } from './windows.js';
import { settings } from './settings.js';
import { isAndroidAppId } from './androidmodel.js';
import { stackOf, cleanStack, restack, holdsFront, raiseDropped, stackKey, minimizedOf } from './themestackmodel.js';

export const HOLD_MS = 10000;          // the remap of a switch arrives within the first seconds of the new context
export const RAISE_HOLD_MS = 30000;    // Android's late raises (QA saw them still between 8 and 18 s after the switch)
let held = null;                       // { keys, until, raiseUntil }

// themes.use: what the next JS context needs
export const themeStackForSwitch = () => stackOf(windows.get());
// (QA 0.8.10.2 RC1-06) and which of the windows that stay connected were minimized (settings.themeMinimized): each is
// minimized again as lord-server announces it, within HOLD_MS
export const themeMinimizedForSwitch = () => minimizedOf(windows.get());
let minHeld = null;                    // { keys: Set, until }

const holding = (now = Date.now()) => {
  if (held && now > held.raiseUntil) held = null;
  return !!held && now <= held.until;
};

// true when a saved order was put back (still within HOLD_MS); the saved front window on top of everything, so a window an
// app brought back as it started doesn't take the keyboard either
function apply() {
  if (!holding()) return false;
  windows.set((ws) => restack(ws, held.keys, true));
  return true;
}

// startShell (reopenAfterThemeSwitch), once: the saved order, read and cleared
export function startThemeStack() {
  const keys = cleanStack(settings.get().themeStack);
  if (settings.get().themeStack != null) settings.set({ themeStack: null });
  const mins = cleanStack(settings.get().themeMinimized).filter((k) => k.startsWith('s:'));
  if (settings.get().themeMinimized != null) settings.set({ themeMinimized: null });
  const now = Date.now();
  minHeld = mins.length ? { keys: new Set(mins), until: now + HOLD_MS } : null;
  if (!keys.length) return;
  held = { keys, until: now + HOLD_MS, raiseUntil: now + RAISE_HOLD_MS };
  apply();
}

// after the reopened windows settle (their apps may bring windows of their own back); true when it put the order back
export const reapplyThemeStack = () => apply();

// sdk/wayland.js, before a map is handled: whether this window (by its Linux surface) is one the saved order will put
// back; the keyboard then waits until it is in its place
export const themeStackPlaces = (surface) => holding() && holdsFront(held.keys, stackKey({ args: { surface } }));

// sdk/wayland.js, right after a map: a window that was open before the switch goes back to its place in the order
export function themeStackMapped(win) {
  const k = stackKey(win);
  if (minHeld && Date.now() > minHeld.until) minHeld = null;
  if (minHeld && k && minHeld.keys.delete(k) && !win.minimized) wm.minimize(win.id);
  if (!holding() || !holdsFront(held.keys, k)) return;
  apply();
}

// sdk/wayland.js 'activate': true when this raise is dropped (an Android window the saved order placed, within
// RAISE_HOLD_MS of the switch)
export function themeStackDropsRaise(win) {
  holding();
  return !!held && raiseDropped(held.keys, stackKey(win), isAndroidAppId(win?.args?.appId));
}
