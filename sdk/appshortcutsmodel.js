// appshortcutsmodel.js — the person's own shortcuts that open an app (Settings → Keyboard → App shortcuts, GitHub
// #310; docs/SHORTCUTS.md "App shortcuts"). Pure: node-tested by server/tests/app_shortcuts_model_test.mjs. The
// keys are told and the app is opened by sdk/appshortcuts.js.
//
// A binding is { id, kind, name, keys, focus }:
//   id, kind   the app as the launcher lists it ("files" 'lordos', "desktop:firefox" 'linux', "flatpak:org.x.Y"
//              'flatpak', a web app's key 'web', a packaged app's id 'package'). Never a command, an argument or a
//              path: launchApp(id) is the only thing a binding can lead to, and only for an app the launcher lists now.
//   name       what the app was called when it was chosen: shown for a binding whose app is gone, never used to find one
//   keys       the combination, as globalshortcutsmodel.js comboOfKey writes it ("Ctrl+Meta+F")
//   focus      true (the default): with a window open, bring it to the front instead of opening another
//
// Which combinations: ❖ with Ctrl, Alt or Shift, and one more key. lord-server gives every ❖ combination to the
// desktop whatever app is in front (wl.c), so such a shortcut works over a Linux app too, and no Linux app's global
// shortcut can hold one (gshort.c GS_LOGO). ❖ with a letter alone is left to the apps (copy, new, close…): Flow sends
// those to a Linux app as Ctrl. LordOS's and the theme's own shortcuts always come first (sdk/shortcuts.js asks these
// last), so a binding never takes one of them over.

export const APP_SHORTCUTS_MAX = 32;
// the kinds of app a shortcut may open: what launchApp starts through an approved path. Not a machine's guest app
// ('machine'): that starts a machine.
export const APP_SHORTCUT_KINDS = ['lordos', 'package', 'linux', 'flatpak', 'web'];

const MODS = ['Ctrl', 'Alt', 'Shift', 'Meta'];
const KEY_RE = /^(?:[A-Z0-9]|F(?:[1-9]|1[0-9]|2[0-4])|[-=[\];'`\\,./]|Enter|Space|Backspace|Home|End|PageUp|PageDown|Insert|Delete|ArrowUp|ArrowDown|ArrowLeft|ArrowRight|Pause|ScrollLock|Escape|Tab|PrintScreen)$/;

// "Ctrl+Meta+F" → { ctrl, alt, shift, meta, key }, or null when it is not a combination in the canonical form
// (modifiers in the order Ctrl, Alt, Shift, Meta, each at most once, then one key)
export function parseKeys(combo) {
  if (typeof combo !== 'string' || combo.length < 1 || combo.length > 40) return null;
  const parts = combo.split('+');               // no key is named "+" (globalshortcutsmodel.js NAMES)
  const key = parts.pop();
  if (!key || !KEY_RE.test(key)) return null;
  let at = -1;
  const out = { ctrl: false, alt: false, shift: false, meta: false, key };
  for (const m of parts) {
    const i = MODS.indexOf(m);
    if (i <= at) return null;               // unknown, repeated or out of order
    at = i;
    out[m.toLowerCase()] = true;
  }
  return out;
}

// Why a combination can't be an app shortcut, or null when it can:
//   'invalid'    not a combination
//   'needKeys'   without ❖, or ❖ with no other modifier: it would not reach the desktop over every app
//   'system'     a key LordOS keeps whatever is held with it (Esc, Tab, Print Screen; ⌃⌥ with Backspace, Delete or F1…F12)
//   'shell'      one of LordOS's or the theme's own shortcuts (reserved(combo), sdk/shortcuts.js shortcutReserved)
//   'duplicate'  another app shortcut has it (others: their keys)
export function comboProblem(combo, { reserved = () => false, others = [] } = {}) {
  const k = parseKeys(combo);
  if (!k) return 'invalid';
  if (!k.meta || !(k.ctrl || k.alt || k.shift)) return 'needKeys';
  if (k.key === 'Escape' || k.key === 'Tab' || k.key === 'PrintScreen') return 'system';
  if (k.ctrl && k.alt && (k.key === 'Backspace' || k.key === 'Delete' || /^F\d+$/.test(k.key))) return 'system';
  if (reserved(combo)) return 'shell';
  if (others.includes(combo)) return 'duplicate';
  return null;
}

const text = (v, max) => (typeof v === 'string' && v.length > 0 && v.length <= max && !/[\u0000-\u001f\u007f]/.test(v) ? v : '');

// settings.appShortcuts as read from disk → the bindings that are well formed: anything else is left out (a file
// edited by hand never yields a binding the pane could not have made). keys '' is a binding still without a key.
export function cleanBindings(raw) {
  const out = [];
  const seen = new Set();
  for (const b of Array.isArray(raw) ? raw : []) {
    if (out.length >= APP_SHORTCUTS_MAX) break;
    if (!b || typeof b !== 'object') continue;
    const id = text(b.id, 256);
    if (!id || !APP_SHORTCUT_KINDS.includes(b.kind)) continue;
    let keys = typeof b.keys === 'string' ? b.keys : '';
    if (keys && (comboProblem(keys) || seen.has(keys))) keys = '';
    if (keys) seen.add(keys);
    out.push({ id, kind: b.kind, name: text(b.name, 120) || id, keys, focus: b.focus !== false });
  }
  return out;
}

// The apps the picker offers: what the launcher lists, of the kinds a shortcut may open, without the ones bound already.
export function pickable(apps, bindings = []) {
  const have = new Set(bindings.map((b) => `${b.kind}\n${b.id}`));
  return (Array.isArray(apps) ? apps : []).filter((a) => a && typeof a.id === 'string' && APP_SHORTCUT_KINDS.includes(a.kind) && !a.off &&
    !have.has(`${a.kind}\n${a.id}`));
}

// The installed app a binding means now, or null: the same id AND the same kind, among the apps the launcher lists
// (an app removed, turned off or replaced by another kind of app under that id opens nothing). Never by name.
export function resolveBinding(b, apps) {
  if (!b || !APP_SHORTCUT_KINDS.includes(b.kind)) return null;
  return (Array.isArray(apps) ? apps : []).find((a) => a && a.id === b.id && a.kind === b.kind && !a.off) || null;
}

// The binding a pressed combination means: the first with those keys ('' never matches).
export const bindingFor = (bindings, combo) => (combo ? bindings.find((b) => b.keys === combo) || null : null);

// What pressing it does: 'focus' (bring a window to the front) or 'launch'
export const actionFor = (b, openWindows) => (b.focus !== false && openWindows > 0 ? 'focus' : 'launch');

export function withBinding(bindings, app) {
  if (bindings.length >= APP_SHORTCUTS_MAX || !app || !APP_SHORTCUT_KINDS.includes(app.kind)) return bindings;
  if (bindings.some((b) => b.id === app.id && b.kind === app.kind)) return bindings;
  return [...bindings, { id: app.id, kind: app.kind, name: String(app.name || app.id).slice(0, 120), keys: '', focus: true }];
}
export const withoutBinding = (bindings, i) => bindings.filter((_, j) => j !== i);
export const withKeys = (bindings, i, keys) => bindings.map((b, j) => (j === i ? { ...b, keys: keys || '' } : b));
export const withFocus = (bindings, i, focus) => bindings.map((b, j) => (j === i ? { ...b, focus: !!focus } : b));
