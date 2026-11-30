// automode.js — (0.8.9.6.3) Settings → Appearance → Mode → Automatic: dark from sunset to sunrise in the person's time
// zone (sdk/hardware.jsx sunTimes, from tzdata's coordinates, never the network), 19:00 to 07:00 without them.
// settings.modeAuto (new key, no migration: absent is off) turns it on; it only sets settings.mode when the hour
// crosses, so every theme follows it as it follows a mode chosen by hand. Choosing Dark or Light turns it off
// (sdk/themecatalog.js modePatch). Started once by startShell, in LordOS's own code.
import { settings } from './settings.js';
import { sunTimes } from './hardware.jsx';
import { autoModeAt } from './themecatalog.js';

let timer = 0, lastWant = null;     // the mode last applied: a change by hand (Control Center) stays until the next sunrise or sunset
function tick() {
  clearTimeout(timer);
  let s = {};
  try { s = settings.get() || {}; } catch (e) { return; }
  if (!s.modeAuto) return;
  const now = new Date();
  let sun = null;
  try { sun = sunTimes(now); } catch (e) { sun = null; }
  const want = autoModeAt(now.getHours() * 60 + now.getMinutes(), sun);
  if (want !== lastWant) { lastWant = want; if (s.mode !== want) settings.set({ mode: want }); }
  timer = setTimeout(tick, 60000);          // a minute: survives clock and time zone changes
}

let started = false;
export function startAutoMode() {
  if (started) return;
  started = true;
  let last = null;
  tick();
  settings.subscribe(() => { const on = !!settings.get().modeAuto; if (on !== last) { last = on; lastWant = null; tick(); } });
}
