// windowmemory.js — each app reopens where it was (docs/WINDOWS.md, "Remembered places"): size, place, maximized and which
// display, per app, in settings.windowPlaces. Session restore's frames come first; an assignment in the Dock chooses the display.
// A Linux app's own request doesn't override this, except a dialog or a window of fixed size (sdk/wayland.js).
import { screen, displayFor, mainDisplay } from '@lordos/runtime';
import { settings } from './settings.js';
import { windows, workAreaOf, getApp, setWindowMemory, assignedDisplayOf, isLiveSystem, onPersonMove } from './windows.js';
import { dockIdOfWindow } from './dock.js';
import { placeOf, putPlace, restoreFrame, personPlacesOnly, personPlaced, personFrame } from './placemodel.js';
import { placeKeyOf, remembersPlace } from './shellxmodel.js';

const SAVE_MS = 800;
let timer = 0;
const last = new Map();                 // window id → the JSON of the place saved for it
const own = new Map();                  // window id → the frame it was given when it opened, or last took by itself
const moved = new Map();                // window id → its frame right after the person's last move or resize (personFrame)

// A Linux window's frame that wasn't the person's doing: where LordOS put it when it mapped, or the size the app took by
// itself (sdk/wayland.js). An Android app's place is saved only once its window is somewhere else (placemodel.js).
export function noteOwnFrame(id, f) {
  if (f && [f.x, f.y, f.w, f.h].every(Number.isFinite)) own.set(id, { x: f.x, y: f.y, w: f.w, h: f.h });
}

// a Linux window with a tag (xdg-toplevel-tag: "main window", "preferences") has a place of its own beside its app's
const keyOf = (w) => placeKeyOf(dockIdOfWindow(w) || w.app, w.args?.tag);

function save() {
  timer = 0;
  let all = settings.get().windowPlaces || {};
  let changed = false;
  for (const w of windows.get()) {
    if (w.args?.dialog || (getApp(w.app)?.builtin && !String(w.id).startsWith('linux#'))) continue;
    if (w.args?.guest) continue;                       // a guest's window: the guest says where it is (Machines' apps mode)
    const base = dockIdOfWindow(w) || w.app;
    if (base.startsWith('linux:linux#') || base === 'linux:') continue;   // nothing names this app
    if (!remembersPlace(keyOf(w))) continue;          // the toolkit audit's windows (shellxmodel.js)
    let p;
    if (personPlacesOnly(keyOf(w))) {               // an Android app: only where the person put it, never a tiler's frame
      const pf = moved.get(w.id);
      if (!personPlaced(pf, own.get(w.id))) continue;
      p = placeOf({ ...pf, snapped: null, restore: null, oskFrame: null }, displayFor(pf));
      if (p) p.person = true;
    } else p = placeOf(w, displayFor(w.snapped && w.restore ? w.restore : w));
    if (!p) continue;
    const json = JSON.stringify(p);
    if (last.get(w.id) === json) continue;
    last.set(w.id, json);
    all = putPlace(all, keyOf(w), p);
    changed = true;
  }
  const open = new Set(windows.get().map((w) => w.id));
  for (const id of last.keys()) if (!open.has(id)) last.delete(id);
  for (const id of own.keys()) if (!open.has(id)) own.delete(id);
  for (const id of moved.keys()) if (!open.has(id)) moved.delete(id);
  if (changed) settings.set({ windowPlaces: all });
}

export function rememberedFrame(key, opts = {}) {
  if (!remembersPlace(key)) return null;
  const p = (settings.get().windowPlaces || {})[key];
  if (!p || (personPlacesOnly(key) && p.person !== true)) return null;   // (one LordOS saved by itself: not the person's)
  const twins = windows.get().filter((w) => keyOf(w) === key).length;
  return restoreFrame(p, screen.displays, workAreaOf, { main: mainDisplay(), assigned: assignedDisplayOf(key), shift: twins * 30, ...opts });
}

export function startWindowMemory() {
  if (typeof lord === 'undefined' || typeof lord.appId === 'string' || typeof lord.greeter !== 'undefined' || isLiveSystem()) return;
  setWindowMemory((appId) => {
    const a = getApp(appId);
    return a && !a.builtin ? rememberedFrame(keyOf({ id: appId, app: appId }), { fixed: a.fixed === true, size: a.size }) : null;
  });
  onPersonMove((id) => { const f = personFrame(windows.get().find((x) => x.id === id)); if (f) moved.set(id, f); });
  windows.subscribe(() => { if (!timer) timer = setTimeout(save, SAVE_MS); });
}
