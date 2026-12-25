// isolatedlaunch.js — opening an app that runs as its own process (Passwords, an installed .lpk): lord.apps.launchPackage,
// and what to say when it can't.
//
//   launchIsolated(id)   'started' | 'told' (it can't, and the person was told why) | 'no' (no such process here)
//
// 'told' is never a reason to run the app inside the desktop instead: it is kept apart on purpose.
import { errorText } from './errors.js';
import { notify } from './notify.js';
import { appName } from './i18n.js';

// Why an app didn't open, under the app's name. The whole text, until it is closed: what to do comes at its end.
export function tellNoLaunch(name, code) {
  return notify({ app: 'settings', title: name, body: errorText(code), sticky: true, whole: true });
}

export function launchIsolated(id) {
  if (typeof lord === 'undefined' || !lord.apps || typeof lord.apps.launchPackage !== 'function') return 'no';
  if (lord.apps.launchPackage(id)) return 'started';
  let code = '';
  try { code = typeof lord.apps.lastError === 'function' ? lord.apps.lastError() : ''; } catch (e) { /* not for this theme */ }
  if (!code) return 'no';
  tellNoLaunch(appName({ id, name: id }), code);
  return 'told';
}
