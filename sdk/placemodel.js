// placemodel.js — where an app's window goes when it opens again (docs/WINDOWS.md, "Remembered places"), no screen. A place
// is kept relative to its display, and a display is known by what it is, not by its index: name (from its EDID) plus connector.
export const MAX_PLACES = 200;
const num = (v) => Number.isFinite(v) ? Math.round(v) : null;

export const displayKey = (d) => `${d.name || ''}|${d.connector || ''}`;

// The same monitor on the same port; then the same monitor on another; then that port with another monitor is NOT it.
export function findDisplay(key, displays) {
  if (!key) return null;
  const hit = displays.find((d) => displayKey(d) === key);
  if (hit) return hit;
  const name = key.slice(0, key.lastIndexOf('|'));
  const same = name ? displays.filter((d) => d.name === name) : [];
  return same.length === 1 ? same[0] : null;
}

// What a window leaves: its normal frame (not the snapped or keyboard-lifted one), and whether it was maximized.
// (its normal frame: the one before the keyboard lifted it, or before it was snapped)
export const normalFrame = (w) => w.oskFrame || (w.snapped && w.restore) || w;
export function placeOf(w, display) {
  if (w.pip || w.fullscreen) return null;
  const f = normalFrame(w);
  if (!(f.w > 0 && f.h > 0)) return null;
  return { d: displayKey(display), x: Math.round(f.x - display.x), y: Math.round(f.y - display.y), w: Math.round(f.w), h: Math.round(f.h), max: !!(w.oskFrame ? w.oskFrame.maximized : w.maximized) };
}

// A saved value is settings data: anything odd is no place at all.
export function cleanPlace(p) {
  if (!p || typeof p !== 'object' || typeof p.d !== 'string' || p.d.length > 300) return null;
  const x = num(p.x), y = num(p.y), w = num(p.w), h = num(p.h);
  if (x === null || y === null || !(w >= 40 && w <= 32768) || !(h >= 40 && h <= 32768)) return null;
  const out = { d: p.d, x, y, w, h, max: p.max === true };
  if (p.person === true) out.person = true;
  return out;
}

// Android apps' windows (app id `waydroid.<package>`, lord-droid's composer; a Dock id `linux:` or `desktop:` with it):
// their place is remembered only once the person moved or resized one (person: true on the place). Android gives a new
// window the size it wants; a place LordOS saved from where it put a window by itself came back in every later launch (a
// window Android first drew at the display's size kept the whole work area). Any client may choose that app id: it only
// decides where its own windows open.
export const personPlacesOnly = (key) => typeof key === 'string' && /^(?:linux|desktop):waydroid\./i.test(key);

// What a person's move leaves (windows.js onPersonMove): the window's normal frame and whether it is maximized, at that
// moment. Window memory saves an Android app's place from this, never from where a tiler or the theme put it later.
export function personFrame(w) {
  if (!w) return null;
  const f = normalFrame(w);
  return [f.x, f.y, f.w, f.h].every(Number.isFinite) ? { x: f.x, y: f.y, w: f.w, h: f.h, maximized: !!(w.oskFrame ? w.oskFrame.maximized : w.maximized) } : null;
}

// A person's move as window memory keeps it (windowmemory.js): its frame (personFrame) with the frame LordOS or the app had
// given the window right before it (auto), decided then. Android answers a resize with a buffer of the new size a moment
// later (hook N2, wl.c droid_resize_note), and that size, noted as the app's own (noteOwnFrame), made the person's frame
// look like LordOS's at the save 800 ms on, so a resized Android window's size was never kept (ws239 e2e).
export function personMove(w, auto) {
  const f = personFrame(w);
  if (!f) return null;
  const a = auto && [auto.x, auto.y, auto.w, auto.h].every(Number.isFinite) ? { x: auto.x, y: auto.y, w: auto.w, h: auto.h } : null;
  return { ...f, auto: a };
}
// The input being handled now is an AI agent's (l: the lord object; lord.hands.injecting): its drag, resize or Super+arrow
// is never the person's move (windows.js personMoved). No Hands, or a call that throws: the person's.
export function agentInputNow(l) {
  try { return !!l && typeof l.hands?.injecting === 'function' && l.hands.injecting() === true; } catch (e) { return false; }
}
// Whether a kept person's move (personMove) put the window somewhere else than the frame it had before it.
export const personMoveCounts = (m) => !!m && personPlaced(m, m.auto);

// Whether the person moved or resized a window: its normal frame (normalFrame, screen coordinates) differs from the one
// it was given when it opened, or last took by itself (auto: { x, y, w, h }); a pixel of rounding is no move. Without an
// auto frame (a window that opened before this was noted) nothing says the person did it.
export function personPlaced(w, auto) {
  if (!w || !auto) return false;
  const f = normalFrame(w);
  const away = (a, b) => !Number.isFinite(a) || !Number.isFinite(b) || Math.abs(a - b) > 1;
  return away(f.x, auto.x) || away(f.y, auto.y) || away(f.w, auto.w) || away(f.h, auto.h);
}

// A frame on a display that exists, fully usable: the title bar reachable and at least part of the window in the work area.
// fixed: the app's size can't change, so only the position gives way. shift: windows of this app already there.
export function restoreFrame(p, displays, areaOf, { main, fixed, assigned, size, shift = 0 } = {}) {
  const c = cleanPlace(p);
  if (!c) return null;
  const known = findDisplay(c.d, displays);
  const d = assigned || known || main || displays[0];
  const a = areaOf(d);
  const w = fixed && size ? size[0] : Math.min(c.w, a.w), h = fixed && size ? size[1] : Math.min(c.h, a.h);
  const wanted = known && known === d ? { x: d.x + c.x, y: d.y + c.y } : { x: a.x + Math.round((a.w - w) / 2), y: a.y + Math.round((a.h - h) / 2) };
  const x = wanted.x + shift, y = wanted.y + shift;
  return {
    x: Math.round(Math.max(a.x, Math.min(x, a.x + Math.max(0, a.w - w)))),
    y: Math.round(Math.max(a.y, Math.min(y, a.y + Math.max(0, a.h - h)))),
    w, h, maximized: c.max && !fixed,
  };
}

// The newest last, at most MAX_PLACES: an app not opened in a long time gives its place up.
export function putPlace(all, key, p) {
  const out = { ...all };
  delete out[key];
  out[key] = p;
  const keys = Object.keys(out);
  for (let i = 0; i < keys.length - MAX_PLACES; i++) delete out[keys[i]];
  return out;
}
