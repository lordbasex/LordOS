// launching.js — the apps being opened, for the Dock and the taskbars: a click on a big app gave no sign of anything until
// its window came, 10 to 20 s later the first time after starting the computer from a hard disk (GitHub #484).
//
//   noteOpening(id)      a launch that lord-server took ("desktop:chromium", "flatpak:…", "web:…"); apps.js and webapps.js
//   openingApps          store of launchingmodel.js's map
//   openingWindows(…)    the windows changed (dock.js, which draws the marked apps with openingicon.js)
import { createStore } from './store.js';
import { openingBegin, openingSettle, openingWait } from './launchingmodel.js';

export const openingApps = createStore({});
let openIds = [];
let timer = null;

function put(map) {
  if (map !== openingApps.get()) openingApps.set(() => map);     // (a function: an object would be merged, and nothing ever leave)
  clearTimeout(timer);
  timer = null;
  const wait = openingWait(map, Date.now());
  if (wait != null) timer = setTimeout(() => put(openingSettle(openingApps.get(), { open: openIds, now: Date.now() })), wait + 50);
}

export function noteOpening(id) { put(openingBegin(openingApps.get(), id, openIds, Date.now())); }

// one started with a file or an address (sysopen.js, Files' Open With): what lord-server answered goes through
export function notedOpening(desktopId, ok) {
  if (ok === true) noteOpening(`desktop:${desktopId}`);
  return ok;
}

// from dock.js, each time the windows change: the launcher id of every window, and of the ones that weren't there before
export function openingWindows(open, fresh) {
  openIds = open;
  if (Object.keys(openingApps.get()).length) put(openingSettle(openingApps.get(), { open, fresh, now: Date.now() }));
}
