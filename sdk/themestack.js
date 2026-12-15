// themestack.js — keeps the windows' front-to-back order across a live theme switch (QA Round 9 TS-1; the rules are in
// themestackmodel.js). themes.use saves the order (settings.themeStack); the new context reads it once at start
// (startThemeStack, from reopenAfterThemeSwitch) and puts it back after reopening the LordOS app windows, then again each
// time lord-server announces one of the windows that stayed connected (sdk/wayland.js 'map'), for a short while only:
// those maps come after the theme's start, and each new one would otherwise take the front and the keyboard.
import { windows } from './windows.js';
import { settings } from './settings.js';
import { stackOf, cleanStack, restack, holdsFront, stackKey } from './themestackmodel.js';

export const HOLD_MS = 10000;          // the remap of a switch arrives within the first seconds of the new context
let held = null;                       // { keys, until }

// themes.use: what the next JS context needs
export const themeStackForSwitch = () => stackOf(windows.get());

// true when a saved order was put back (still within HOLD_MS); the saved front window on top of everything, so a window an
// app brought back as it started doesn't take the keyboard either
function apply() {
  if (!held) return false;
  if (Date.now() > held.until) { held = null; return false; }
  windows.set((ws) => restack(ws, held.keys, true));
  return true;
}

// startShell (reopenAfterThemeSwitch), once: the saved order, read and cleared
export function startThemeStack() {
  const keys = cleanStack(settings.get().themeStack);
  if (settings.get().themeStack != null) settings.set({ themeStack: null });
  if (!keys.length) return;
  held = { keys, until: Date.now() + HOLD_MS };
  apply();
}

// after the reopened windows settle (their apps may bring windows of their own back); true when it put the order back
export const reapplyThemeStack = () => apply();

// sdk/wayland.js, right after a map: a window that was open before the switch goes back to its place in the order
export function themeStackMapped(win) {
  if (!held || !holdsFront(held.keys, stackKey(win))) return;
  apply();
}
