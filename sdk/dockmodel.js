// dockmodel.js — the Dock's pinned list as plain data, with no runtime or React (so it can be
// unit tested with node: server/tests/dock_model_test.mjs).
//
// A pinned item is a typed id, so the kinds of app can never collide:
//   "app:<id>"      a LordOS app bundled with the theme (apps/<id>), opened with wm.open
//   "lpk:<id>"      an installed .lpk package, launched with lord.apps.launchPackage(id)
//   "desktop:<id>"  a Linux app's .desktop entry, launched with lord.apps.launch(id)
//   "web:<id>"      an installed web app (docs/WEBAPPS.md), started with lord.webapps.launch(id, its first profile)
//   "flatpak:<id>"  an installed Flatpak app (docs/FLATPAK.md), launched with lord.apps.launchFlatpak(id)
// Lists written before 0.8.1 hold untyped ids ("files", "store"); normalizePinned() migrates them.
//
// Positions passed to moveItem/pinItem count only the items the Dock shows (isShown): an
// uninstalled app keeps its place in settings.json, hidden, and comes back if it is reinstalled.
import { onDesktop } from './desktopmodel.js';

//   "shell:launcher" the theme's app launcher (the only "shell" item): it moves like an app
export const DOCK_KINDS = ['app', 'lpk', 'desktop', 'shell', 'web', 'flatpak'];
export const LAUNCHER = 'shell:launcher';
// The Dock's rules:
//   - Files, Settings and the app launcher can't be removed (no «Remove from Dock»; dragging them out
//     or onto the Trash puts them back) but move freely, like any other app (0.8.8.6, issue #62: Files
//     used to be fixed in the first place); Files is first in the theme's defaults;
//   - the Trash is always the last one, drawn by the theme after a separator (not a pinned item);
//   - every other app is added, moved and removed freely.
// "First" and "last" follow the Dock's reading order (the theme mirrors a bottom Dock in RTL).
export const FIRST = 'app:files';
export const LOCKED = [FIRST, LAUNCHER, 'app:settings'];

// The same rules as the server: lpk_valid_id (server/src/lpk.c) and valid_id (server/src/apps.c).
const APP_RE = /^[a-z][a-z0-9-]{0,39}$/;
const LPK_RE = /^[a-z][a-z0-9-]{1,39}$/;
const DESKTOP_RE = /^[A-Za-z0-9_][A-Za-z0-9._-]{0,61}$/;
const WEB_RE = /^[a-z0-9][a-z0-9-]{0,39}$/;          // webreg_id_ok (server/src/web/webreg.c)
// fpak_id_ok (server/src/fpak.c): three or more elements, none starting with a digit, '-' only in the last one
const FLATPAK_RE = /^[A-Za-z_][A-Za-z0-9_]*(\.[A-Za-z_][A-Za-z0-9_]*)*\.[A-Za-z_][A-Za-z0-9_-]*$/;
const validKey = {
  app: (k) => APP_RE.test(k),
  shell: (k) => k === 'launcher',
  lpk: (k) => LPK_RE.test(k),
  desktop: (k) => DESKTOP_RE.test(k) && !k.includes('..') && !k.startsWith('lpk-'),
  web: (k) => WEB_RE.test(k),
  flatpak: (k) => k.length <= 59 && FLATPAK_RE.test(k) && k.split('.').length >= 3,
};

// "lpk:notes" → { kind: 'lpk', key: 'notes' }; null if it isn't a valid typed id.
export function parseDockId(id) {
  if (typeof id !== 'string') return null;
  const i = id.indexOf(':');
  if (i <= 0) return null;
  const kind = id.slice(0, i), key = id.slice(i + 1);
  return DOCK_KINDS.includes(kind) && validKey[kind](key) ? { kind, key } : null;
}

export const dockId = (kind, key) => (DOCK_KINDS.includes(kind) && typeof key === 'string' && validKey[kind](key) ? `${kind}:${key}` : null);
export const isDockId = (id) => parseDockId(id) !== null;

// The theme's defaults with the default browser (QA ws231: Chromium, the default browser, was in no one's Dock): its
// .desktop id ("chromium.desktop", sdk/defaults.js defaultFor('browser')) as "desktop:chromium", right after the app
// launcher (else at the end). Only defaults: a Dock the person arranged (settings.dockPinned) is never rewritten, and
// an uninstalled browser isn't shown. A LordOS app (lordos-*.desktop), a bad id or one already there: unchanged.
export function withDefaultBrowser(defaults, desktopId) {
  if (typeof desktopId !== 'string' || !desktopId.endsWith('.desktop') || desktopId.startsWith('lordos-')) return defaults;
  const id = dockId('desktop', desktopId.slice(0, -8));
  if (!id || defaults.includes(id)) return defaults;
  const out = [...defaults], at = out.indexOf(LAUNCHER);
  out.splice(at >= 0 ? at + 1 : out.length, 0, id);
  return out;
}

// One stored entry → a typed id, or null to drop it. classify(untypedId) says what an old untyped
// id is now: 'app', 'lpk' or null (unknown: kept as a LordOS app id if it looks like one).
export function toTypedId(id, classify = () => null) {
  if (typeof id !== 'string' || !id) return null;
  if (parseDockId(id)) return id;
  if (id.includes(':')) return null;                    // "linux:…" (a window with no .desktop) or junk
  const kind = classify(id) || 'app';
  return dockId(kind, id);
}

// The stored list → { list, changed }: typed, valid and without repeats.
export function normalizePinned(list, classify) {
  if (!Array.isArray(list)) return { list: [], changed: list != null };
  const out = [];
  for (const raw of list) {
    const id = toTypedId(raw, classify);
    if (id && !out.includes(id)) out.push(id);
  }
  return { list: out, changed: out.length !== list.length || out.some((x, i) => x !== list[i]) };
}

// Inserts id before the shown item at position index (null, past the end or not a number: after the
// last item). list must not contain id.
function insertAt(list, id, index, isShown) {
  const shown = list.filter(isShown);
  const k = Number.isFinite(+index) && index !== null ? Math.max(0, Math.round(+index)) : shown.length;
  if (k >= shown.length) return [...list, id];
  const at = list.indexOf(shown[k]);
  return [...list.slice(0, at), id, ...list.slice(at)];
}

const same = (a, b) => a.length === b.length && a.every((x, i) => x === b[i]);

// Moves a pinned item to position toIndex among the shown items (counted without it).
export function moveItem(list, id, toIndex, isShown = () => true) {
  if (!list.includes(id)) return list;
  const next = insertAt(list.filter((x) => x !== id), id, toIndex, isShown);
  return same(next, list) ? list : next;
}

// Pins id at position atIndex among the shown items (at the end without it); already pinned: moves.
export function pinItem(list, id, atIndex, isShown = () => true) {
  if (!isDockId(id)) return list;
  if (list.includes(id)) return atIndex == null ? list : moveItem(list, id, atIndex, isShown);
  return insertAt(list, id, atIndex, isShown);
}

export const isLocked = (id, locked = LOCKED) => locked.includes(id);
// Can the item change place? Every pinned item, Files included (the Trash is not in the list at all).
export const isMovable = (id) => isDockId(id);
export const unpinItem = (list, id, locked = LOCKED) => (list.includes(id) && !isLocked(id, locked) ? list.filter((x) => x !== id) : list);

// Puts back every required item missing from list (an older settings file, or one edited by
// hand), each after the item that comes before it in defaults (Files, first in the defaults, goes
// back first); an item already there keeps the place the person gave it.
export function ensureItems(list, required = LOCKED, defaults = []) {
  let out = list;
  for (const id of required) {
    if (out.includes(id) || !isDockId(id)) continue;
    const d = defaults.indexOf(id);
    let at = out.length;
    if (d >= 0) {
      at = 0;
      for (let i = d - 1; i >= 0; i--) { const k = out.indexOf(defaults[i]); if (k >= 0) { at = k + 1; break; } }
    }
    out = [...out.slice(0, at), id, ...out.slice(at)];
  }
  return out;
}

// Quick actions at the top of an app's Dock menu: [{ id, label, args }], from its manifest
// ("dockActions") or its module (registerDockActions). Anything malformed is left out.
const ACTION_RE = /^[A-Za-z0-9][A-Za-z0-9._-]{0,47}$/;
const plainArgs = (a) => {
  if (a == null) return {};
  if (typeof a !== 'object' || Array.isArray(a)) return null;
  const out = {};
  for (const [k, v] of Object.entries(a)) {
    if (!/^[A-Za-z_][A-Za-z0-9_]{0,31}$/.test(k) || k === 'nonce') return null;
    if (v === null || ['string', 'number', 'boolean'].includes(typeof v)) out[k] = v;
    else return null;
  }
  return out;
};
export function cleanActions(list, max = 40) {
  if (!Array.isArray(list)) return [];
  const out = [];
  for (const a of list) {
    if (!a || typeof a !== 'object' || !ACTION_RE.test(String(a.id ?? '')) || out.some((x) => x.id === a.id)) continue;
    const label = typeof a.label === 'string' ? a.label : '';
    const args = plainArgs(a.args);
    if (!label || !args) continue;
    out.push({ id: a.id, label, args, new: !!a.new });
    if (out.length >= max) break;
  }
  return out;
}

// Icon sizes (Settings → Desktop & Dock): dockSize from DOCK_SIZE_MIN to DOCK_SIZE_MAX px, the
// magnified size from dockSize to DOCK_MAGNIFY_MAX. The minimum was 36 until 0.8.8.8 (issue #128:
// on a small HiDPI screen 36 still looked large); a stored value only ever became valid, so nothing
// needs migrating. Junk (not a number, null) falls back to the defaults.
export const DOCK_SIZE_MIN = 20, DOCK_SIZE_MAX = 80, DOCK_MAGNIFY_MAX = 128;
export function dockSizes(size, magnifySize) {
  const s = Math.max(DOCK_SIZE_MIN, Math.min(DOCK_SIZE_MAX, Math.round(+size) || 54));
  return { dockSize: s, dockMagnifySize: Math.max(s, Math.min(DOCK_MAGNIFY_MAX, Math.round(+magnifySize) || 86)) };
}
// The unread badge on a Dock icon: 18 px high at the usual sizes, smaller on a small Dock so it
// never covers most of the icon.
export function dockBadgeMetrics(size) {
  const h = Math.max(12, Math.min(18, Math.round(size * 0.45)));
  return { height: h, font: h >= 16 ? 11 : h >= 14 ? 10 : 9, pad: h >= 16 ? 5 : 3 };
}

// Where the name over an icon of a Dock at the bottom starts: centred on the icon, and whole between the display's sides
// lo and hi with a small margin. One wider than the display starts at its left side.
export function dockTipLeft(center, width, lo, hi, margin = 6) {
  return Math.max(lo + margin, Math.min(hi - margin - width, center - width / 2));
}

// ---- Hiding (Settings → Desktop & Dock; issue #46) ----
// Three modes, stored as two booleans so that a settings file read by an older LordOS still means
// something close (it doesn't know dockIntellihide: the Dock just hides, as with 'always'):
//   'never'    dockAutohide false                        the Dock stays; windows don't go under it
//   'overlap'  dockAutohide true, dockIntellihide true   it hides only while a window covers its place
//   'always'   dockAutohide true, dockIntellihide false  it hides until the pointer touches the edge
// Both hiding modes give windows the whole display (the theme's work area), and in both the pointer
// at the edge brings the Dock back. dockIntellihide is kept when 'never' is chosen, so the Dock's
// keyboard shortcut (which flips dockAutohide) goes back to the mode the person picked.
export const DOCK_HIDE_MODES = ['never', 'overlap', 'always'];
export const dockHideMode = (p) => (!p || p.dockAutohide !== true ? 'never' : p.dockIntellihide === true ? 'overlap' : 'always');
export function dockHideSettings(mode) {
  if (mode === 'overlap') return { dockAutohide: true, dockIntellihide: true };
  if (mode === 'always') return { dockAutohide: true, dockIntellihide: false };
  return { dockAutohide: false };
}

// Does a window cover the Dock's place? rect: where the Dock is when shown, { x0, y0, x1, y1 } in
// global coordinates (on its own display, so windows on other displays never touch it). list: every
// window, bottom to top; active: the desktop in view. Only what is seen counts: not minimized, on this
// desktop, and not picture-in-picture (small, floating over everything, and it can be moved aside).
// frameOf(w) → { x, y, w, h }: where the window is drawn (a maximized one fills its work area: wm.frame).
// displayOf(w) → { x, y, w, h }: the display of a fullscreen window, which covers all of it.
const meets = (f, r) => !!f && f.w > 0 && f.h > 0 && f.x < r.x1 && r.x0 < f.x + f.w && f.y < r.y1 && r.y0 < f.y + f.h;
export function dockCovered(list, active, rect, { frameOf = (w) => w, displayOf = () => null } = {}) {
  if (!rect || !Array.isArray(list) || !(rect.x1 > rect.x0 && rect.y1 > rect.y0)) return false;
  for (const w of list) {
    if (!w || w.minimized || w.pip || !onDesktop(w, active)) continue;
    if (meets(w.fullscreen ? displayOf(w) : frameOf(w), rect)) return true;
  }
  return false;
}

// ---- minimized windows in their own section (GitHub #314, 0.8.10) ----
// With Settings → Desktop & Dock → "Show minimized windows in their own section" on, each minimized window has an item
// of its own between the apps and the Trash: [{ id: 'min:<window id>', win, entry }] in the Dock's order (the apps as
// the Dock shows them, each app's windows oldest first), so two windows of one app are two items. entries:
// useDockEntries()'s ({ id, windows }). Off (the default): none, and a window minimizes into its app's icon as always.
// Picture in picture is never minimized into the Dock; a window is listed once even if two entries held it.
export function minimizedSection(entries, on) {
  if (on !== true || !Array.isArray(entries)) return [];
  const out = [], seen = new Set();
  for (const e of entries) {
    for (const w of (e && Array.isArray(e.windows) ? e.windows : [])) {
      if (!w || !w.minimized || w.pip || w.id == null || seen.has(w.id)) continue;
      seen.add(w.id);
      out.push({ id: `min:${w.id}`, win: w.id, entry: e.id });
    }
  }
  return out;
}

// ---- click to minimize (GitHub #427, 0.8.10.3) ----
// With Settings → Desktop & Dock → "Minimize on click" on, what a click on a running app's Dock or taskbar item does
// beyond the usual: { action: 'minimize', ids } when the app is in front (the focused window is one of its windows):
// every one of its windows on this desktop that is showing minimizes, so the whole app steps aside, not one window;
// { action: 'restore', ids } when all of its windows on this desktop are minimized: the ones the last such click
// minimized come back (`remembered`, in stacking order so the most recent ends on top), or else only the most recent;
// null for the usual (the app is behind another one, or only on another desktop: focus or jump as always). Off (the
// default): always null. Picture in picture is neither minimized nor brought back by it.
// wins: the entry's windows in stacking order; focused: wm.focused(); active: the showing desktop.
export function dockClickAction(wins, { on = false, focused = null, active = 1, remembered = null } = {}) {
  if (on !== true || !Array.isArray(wins) || !wins.length) return null;
  const here = wins.filter((w) => w && w.id != null && !w.pip && onDesktop(w, active));
  if (!here.length) return null;
  if (focused != null && here.some((w) => w.id === focused && !w.minimized)) {
    return { action: 'minimize', ids: here.filter((w) => !w.minimized).map((w) => w.id) };
  }
  if (here.every((w) => w.minimized)) {
    const back = Array.isArray(remembered) ? here.filter((w) => remembered.includes(w.id)) : [];
    return { action: 'restore', ids: (back.length ? back : [here[here.length - 1]]).map((w) => w.id) };
  }
  return null;
}

// ---- What starts at login (Settings → Session, GitHub #500) ----
// settings.loginApps (the Dock's Open at Login) as rows: each valid id once, in its order, with the installed app it opens
// (apps: the launcher's list, { id, kind, name, package }) or app null when it is no longer installed, so the row can
// still be removed. Linux, web and Flatpak apps are listed under "<kind>:<key>", LordOS's own under their key, as the
// Dock looks them up.
const LOGIN_OUTSIDE = ['desktop', 'web', 'flatpak'];
export function loginAppItems(ids, apps) {
  const byId = new Map((Array.isArray(apps) ? apps : []).filter((a) => a && typeof a.id === 'string').map((a) => [a.id, a]));
  const seen = new Set();
  const out = [];
  for (const id of Array.isArray(ids) ? ids : []) {
    const p = parseDockId(id);
    if (!p || p.kind === 'shell' || seen.has(id)) continue;
    seen.add(id);
    let app = LOGIN_OUTSIDE.includes(p.kind) ? byId.get(`${p.kind}:${p.key}`) : byId.get(p.key);
    if (app && !LOGIN_OUTSIDE.includes(p.kind) && (app.kind === 'linux' || app.kind === 'flatpak' || (p.kind === 'lpk') !== !!app.package)) app = null;
    out.push({ id, key: p.key, app: app || null });
  }
  return out;
}
// the list without one id (the Dock's menu and Settings' Remove)
export const withoutLoginApp = (ids, id) => (Array.isArray(ids) ? ids : []).filter((x) => x !== id);

// ---- recent apps (#638) ----
// One switch, settings.dockRecents, for writing them down and for showing them: the Dock's last three and Classic's
// Start menu. Not chosen yet: on in Classic, whose Start menu always had them, and off everywhere else. null: the
// theme isn't known yet, so nothing is written down and nothing is erased.
export function recentsOn(s, theme) {
  if (s && typeof s.dockRecents === 'boolean') return s.dockRecents;
  return theme ? theme === 'classic' : null;
}
export const RECENTS_MAX = 8;
// the saved list after `fresh` apps opened a window; off, it is emptied (also of what earlier versions wrote down)
export function nextRecents(cur, fresh, on) {
  const list = Array.isArray(cur) ? cur : [];
  if (on === false) return [];
  if (on !== true) return list;
  return [...fresh, ...list.filter((x) => !fresh.includes(x))].slice(0, RECENTS_MAX);
}
