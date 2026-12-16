// themecarrymodel.js — what a theme switch does with the LordOS app windows' unsaved work (themes.use; QA Round 12
// TL-1: the Text Editor's unsaved "Untitled" came back empty in the new desktop). Pure logic, no lord.*.
//
// A switch discards this JS context and the new theme opens the windows again (themeReopen), so anything that lived
// only in a window's React state is gone unless the window said something about it. A window does so through
// wm.setUnsavedWork(id, { dirty, carry }) (sdk/windows.js):
//   dirty()  → true while the window holds work that isn't saved anywhere
//   carry()  → a JSON-able object the same app gets back in the new theme (takeCarried(id)), or null
// A window that is dirty and carries its state loses nothing (the Text Editor: its tabs' text, paths and cursors).
// A dirty window that can't carry (no carry, carry threw, or past the size budget) is "unsaved": themes.use refuses
// to switch while there is one, unless the person chose Switch anyway in Settings' dialog (Appearance.jsx).
//
// The carried states go to a file of the person's own (CARRY_FILE, written before lord.themes.use, read by the new
// context and emptied a few seconds after it started: sdk/index.js readCarry): never settings.json, whose window args the session autosave keeps for days.

export const CARRY_FILE = '.cache/lordos/theme-carry.json';
export const CARRY_DIR = '.cache/lordos';
// characters of JSON for every window together: at most 3 UTF-8 bytes each stays under lord.fs.write's 32 MB
// (FS_WRITE_MAX, js_sys.c); the editor opens files up to 8 MB
export const CARRY_MAX = 10 * 1024 * 1024;
export const REOPEN_MAX = 8;                  // windows the new theme opens again, besides those carrying unsaved work
const FORMAT = 1;

// wins: the windows in stack order (front last), [{ id, app }]; hooksOf(id) → { dirty, carry } or null.
// → { carry: { [id]: state }, unsaved: [{ id, app }], keep: Set of ids the new theme must open again (beyond the last
//   REOPEN_MAX: a window with a carried state or unsaved work is never left out), bytes }
export function planSwitch(wins, hooksOf, max = CARRY_MAX) {
  const carry = {};
  const unsaved = [];
  const keep = new Set();
  let bytes = 0;
  const list = Array.isArray(wins) ? wins.filter((w) => w && typeof w.id === 'string') : [];
  list.slice(-REOPEN_MAX).forEach((w) => keep.add(w.id));
  for (const w of list) {
    const h = hooksOf(w.id);
    if (!h) continue;
    let dirty = false;
    if (typeof h.dirty === 'function') {
      try { dirty = !!h.dirty(); } catch (e) { dirty = true; }   // a hook that throws: asked about, never dropped
    }
    let json = '';
    if (typeof h.carry === 'function') {
      try {
        const s = h.carry();
        json = s == null ? '' : JSON.stringify(s);
      } catch (e) { json = ''; }
      if (typeof json !== 'string') json = '';
    }
    // the budget: a state that doesn't fit is not carried (a clean window's is only a convenience; a dirty one's goes
    // to the dialog)
    if (json && bytes + json.length + w.id.length + 8 <= max) {
      carry[w.id] = JSON.parse(json);
      bytes += json.length + w.id.length + 8;
      keep.add(w.id);
    } else if (dirty) {
      unsaved.push({ id: w.id, app: w.app });
      keep.add(w.id);
    }
  }
  return { carry, unsaved, keep, bytes };
}

// The file's text for a plan's carried states (null when there is nothing to carry).
export function encodeCarry(carry) {
  const ids = carry ? Object.keys(carry) : [];
  if (!ids.length) return null;
  return JSON.stringify({ format: FORMAT, windows: carry });
}

// The file's text read back → a Map id → state (empty for anything else: an old or broken file, another format).
// A window id is what wm.open gives a LordOS app ("editor", "editor#2"): anything else is dropped.
export function decodeCarry(text) {
  const out = new Map();
  if (typeof text !== 'string' || !text || text.length > CARRY_MAX + 1024) return out;
  let o = null;
  try { o = JSON.parse(text); } catch (e) { return out; }
  if (!o || o.format !== FORMAT || !o.windows || typeof o.windows !== 'object' || Array.isArray(o.windows)) return out;
  for (const [id, s] of Object.entries(o.windows)) {
    if (/^[A-Za-z0-9][\w.-]{0,63}(#[\w.:-]{1,64})?$/.test(id) && s && typeof s === 'object') out.set(id, s);
  }
  return out;
}

// The apps named in Settings' dialog, once each, in the order their windows are: [{ app, count }].
export function unsavedApps(unsaved) {
  const out = [];
  for (const u of Array.isArray(unsaved) ? unsaved : []) {
    const at = out.find((x) => x.app === u.app);
    if (at) at.count++;
    else if (u && typeof u.app === 'string') out.push({ app: u.app, count: 1 });
  }
  return out;
}
