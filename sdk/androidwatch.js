// androidwatch.js — the launcher's list follows Android's entries (~/.local/share/applications/waydroid.*.desktop) as
// lord-droid-wm writes and removes them (QA 0.8.10.3 R5: after a removal and a new start, an open Settings page kept the
// old Android's apps, though their entries were gone).
//
// While Android runs, that folder is watched (lord.fs.watch: read-only inotify, no names); a change reads the list
// again (sdk/apps.js refreshApps), which Settings, every launcher, the Dock and the Store draw from. Read too when
// Android starts and stops. Where the folder can't be watched (it isn't there yet, a home on the network), each change of
// Android's state reads it (androidsys.js's own readings, no timer here): one stat when nothing changed.
import { androidSys } from './androidsys.js';
import { refreshApps } from './apps.js';
import { watch, home } from './fs.js';

let started = false, running = false, stop = null;

function unwatch() { if (stop) stop(); stop = null; }
function begin() {
  try {
    stop = watch(`${home()}/.local/share/applications`, (ev) => {
      if (ev && (ev.gone || ev.overflow)) unwatch();      // resolved again at the next change of state
      refreshApps();
    });
  } catch (e) { stop = null; }
}
function follow() {
  const now = androidSys.get().running === true;
  if (now === running && (!now || stop)) return;
  running = now;
  if (!now) unwatch(); else if (!stop) begin();
  refreshApps();                                          // after the watch began: nothing falls between the two
}

export function startAndroidWatch() {
  if (started || typeof lord === 'undefined' || !lord.android) return;
  started = true;
  androidSys.subscribe(follow);
  follow();
}
