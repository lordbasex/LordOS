// isolatedlaunch.js — opening an app that runs as its own process (Passwords, an installed .lpk): lord.apps.launchPackage,
// and what to say when it can't.
//
//   launchIsolated(id)   'started' | 'told' (it can't, and the person was told why) | 'no' (no such process here)
//   isStarting(id)       it was started a moment ago and has no window yet: an app with a single window (Passwords) isn't started twice
//
// 'told' is never a reason to run the app inside the desktop instead: it is kept apart on purpose.
import { errorText } from './errors.js';
import { notify } from './notify.js';
import { appName } from './i18n.js';
import { windows } from './windows.js';

// Why an app didn't open, under the app's name. The whole text, until it is closed: what to do comes at its end.
export function tellNoLaunch(name, code) {
  return notify({ app: 'settings', title: name, body: errorText(code), sticky: true, whole: true });
}

const START_MS = 15000;                        // one that never got to open a window doesn't keep the person from trying again
const started = new Map();
const shown = (id) => windows.get().some((w) => w.args?.pkg && w.args?.appId === id);
export const isStarting = (id) => started.has(id) && Date.now() - started.get(id) < START_MS;
function starting(id) {
  started.set(id, Date.now());
  const off = windows.subscribe(() => { if (shown(id) || !isStarting(id)) { started.delete(id); off(); } });
}

export function launchIsolated(id) {
  if (typeof lord === 'undefined' || !lord.apps || typeof lord.apps.launchPackage !== 'function') return 'no';
  if (lord.apps.launchPackage(id)) { starting(id); return 'started'; }
  let code = '';
  try { code = typeof lord.apps.lastError === 'function' ? lord.apps.lastError() : ''; } catch (e) { /* not for this theme */ }
  if (!code) return 'no';
  tellNoLaunch(appName({ id, name: id }), code);
  return 'told';
}
