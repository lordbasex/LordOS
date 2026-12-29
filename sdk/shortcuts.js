// shortcuts.js — the keyboard shortcuts of the desktop, one dispatcher for every theme
// (docs/SHORTCUTS.md).
//
// It sees each key before any listener (runtime/events.js setKeyFilter). A key it takes reaches
// nobody else, so one key never fires twice: not a theme's action and an app's as well.
//
//   BASE                      the keys every theme shares
//   useShortcuts({ grabs, table, onSuperTap, appsPaste })  a theme's own: its table, which fixed list
//                             of keys lord-server keeps from apps ('flow' or 'classic',
//                             server/src/wl/keygrab.c), what ❖ pressed alone does and whether ❖V
//                             belongs to the apps
//   addShortcuts(entries)     a module's own (Screenshots, the Terminal's drop-down window);
//                             runShortcut(id) runs one from elsewhere
//   addMenuBarKeys({ can, run })  a menu bar that F10, or ⌥ pressed and released alone, opens from the keyboard
//   shortcutList()            what is active now, for Settings → Keyboard
//   shortcutReserved(combo)   is it one of the shell's at all (whatever `when` says now): a Linux app's
//                             global shortcut never gets one (sdk/globalshortcuts.jsx)
//   captureKeys(fn)           while a field records a combination, every key goes to it and runs nothing
//   setLastShortcut(fn)       who is asked about a key no entry took: the person's app shortcuts (sdk/appshortcuts.js)
//
// An entry: { id, keys: ['Meta+Shift+V', …], run, label?, group?, when?, repeat? }. `run` is always a
// function, called with the key event, and `when(e)` says whether the entry applies now: when it
// does not, the key goes on to the app. Without `repeat`, a held key runs once and its repeats are
// still taken. `label` (a locale key) lists it in Settings; `show` replaces its keys there; `listed`
// keeps it out of the list while it returns false.
// Letters follow the keyboard layout; other keys their position, in every layout.
import { useEffect, useRef } from 'react';
import { setKeyFilter, addListener } from '@lordos/runtime';
import { createStore } from './store.js';
import { t } from './i18n.js';
import { keyboard } from './keyboard.js';
import { settings } from './settings.js';
import { grabNameWithSources } from './switchermodel.js';
import { spotlight, spotlightOpen } from './spotlight.js';
import { toggleClipboardPanel, clipboardPanel } from './clipboard.js';
import { toggleEmojiPanel } from './emoji.jsx';
import { quitFrontApp } from './dock.js';
import { hasNowPlaying, mediaToggle, mediaNext, mediaPrev, mediaStop } from './media.js';
import { volumeUp, volumeDown, volumeMute, brightnessUp, brightnessDown, keyLightUp, keyLightDown } from './hwkeys.js';
import { wm, canFullScreen } from './windows.js';
import { switcherOpen, switcherKey } from './appswitcher.jsx';
import { shortcutsKey } from './kbinhibit.js';
import { speakSelection } from './voice.js';
import { liveSpeech } from './livespeech.jsx';
import { openFocusedWindowMenu, canOpenFocusedWindowMenu } from './windowmenu.js';

const MOD_BITS = { Shift: 1, Alt: 2, Ctrl: 4, Meta: 8 };
const NAMED = {
  1: 'Escape', 15: 'Tab', 28: 'Enter', 96: 'Enter', 41: '`', 51: ',', 52: '.', 53: '/', 57: 'Space', 60: 'F2', 62: 'F4', 68: 'F10', 85: 'ZenkakuHankaku', 87: 'F11', 88: 'F12', 99: 'PrintScreen',
  103: 'ArrowUp', 105: 'ArrowLeft', 106: 'ArrowRight', 108: 'ArrowDown',
  163: 'MediaNext', 164: 'MediaPlayPause', 165: 'MediaPrev', 166: 'MediaStop', 200: 'MediaPlay', 201: 'MediaPause',
  113: 'VolumeMute', 114: 'VolumeDown', 115: 'VolumeUp', 224: 'BrightnessDown', 225: 'BrightnessUp', 229: 'KeyLightDown', 230: 'KeyLightUp',
};
for (let d = 1; d <= 9; d++) NAMED[d + 1] = String(d);
const LETTERS = { 16: 'q', 17: 'w', 18: 'e', 19: 'r', 20: 't', 21: 'y', 22: 'u', 23: 'i', 24: 'o', 25: 'p', 30: 'a', 31: 's', 32: 'd',
  33: 'f', 34: 'g', 35: 'h', 36: 'j', 37: 'k', 38: 'l', 44: 'z', 45: 'x', 46: 'c', 47: 'v', 48: 'b', 49: 'n', 50: 'm' };
const SUPER = (code) => code === 125 || code === 126;
const LEFT_ALT = 56;          // the right one is AltGr on most layouts: it types, it never opens the bar

// As keygrab_letter in server/src/wl/keygrab.c: the layout's letter, or the position's on a layout
// without Latin letters.
function keyName(e) {
  const b = String(e.base || '').toLowerCase();
  if (/^[a-z]$/.test(b)) return b;
  if (LETTERS[e.code] && !/^[\x20-\x7e]$/.test(b)) return LETTERS[e.code];
  return NAMED[e.code] || '';
}

function parseCombo(combo) {
  const parts = combo.split('+');
  const key = parts.pop();
  let mods = 0;
  for (const m of parts) mods |= MOD_BITS[m];
  return `${mods}:${key.toLowerCase()}`;
}

// ---- the base every theme shares ----

// (QA Round 7 review) locking is the person's (final in Search and every theme's menu): an AI agent's ❖L doesn't lock
const agentKeys = () => { try { return typeof lord.hands?.injecting === 'function' && !!lord.hands.injecting(); } catch (e) { return true; } };
const lockScreen = () => { if (agentKeys()) { console.log('hands: an agent\'s key does not lock the screen'); return; } if (typeof lord.session !== 'undefined' && lord.session.managed()) lord.session.lock(); };
const canLock = () => typeof lord.session !== 'undefined' && lord.session.managed();
const toggleSearch = () => spotlight.toggle();
const nextKeyboard = () => keyboard.next();
const severalKeyboards = () => keyboard.configured().length > 1;
// only while that window has the keyboard: with Search or another surface of the shell holding it, the key is not the
// window's behind it
const frontWindowHasKeys = () => { const id = wm.focused(); return !!id && !!wm.get(id) && wm.hasKeyboard(id); };
const closeFrontWindow = () => { const id = wm.focused(); if (id && wm.get(id)) wm.close(id); };
const quickClipboard = () => toggleClipboardPanel('quick');
const fullClipboard = () => toggleClipboardPanel('full');
// Ctrl+Space stays with the program in the Terminal (in emacs it marks the start of a selection).
const notInTerminal = () => spotlightOpen.get() || String(wm.focused() || '').split('#')[0] !== 'terminal';

// F10, or ⌥ alone, opens the menu bar of the window in front from the keyboard (Flow's bar on the focused
// window's display, Classic's strip under the focused window's title): the first bar whose can() says yes.
// The Terminal keeps F10 (programs in it use it) and a Linux app has its own menus and gets its keys first (wl.c).
let menuBars = [];
export function addMenuBarKeys(bar) {
  menuBars = [...menuBars, bar];
  return () => { menuBars = menuBars.filter((x) => x !== bar); };
}
const frontBar = () => {
  const id = String(wm.focused() || '');
  if (id.split('#')[0] === 'terminal' || id.startsWith('linux#')) return null;
  return [...menuBars].reverse().find((b) => b.can()) || null;
};
const openMenuBar = () => frontBar()?.run();

// With `appsPaste` (Flow) ❖V is paste in a LordOS app inside the session, as it is in a Linux app:
// the key goes to the app, and ❖⇧V is the clipboard. An isolated app never receives ❖V (wl.c).
let appsPaste = false;
const clipboardKeyIsOurs = () => {
  const id = String(wm.focused() || '');
  return !appsPaste || !id || id.startsWith('linux#') || !!clipboardPanel.get();
};

export const BASE = [
  { id: 'search', keys: ['Meta+Space'], run: toggleSearch, label: 'shell.shortcuts.search', group: 'system' },
  { id: 'searchCtrl', keys: ['Ctrl+Space'], run: toggleSearch, when: notInTerminal, label: 'shell.shortcuts.search', group: 'system' },
  { id: 'nextKeyboard', keys: ['Meta+Alt+Space', 'Ctrl+Alt+Space'], run: nextKeyboard, when: severalKeyboards, label: 'shell.shortcuts.nextKeyboard', group: 'system' },
  { id: 'nextKeyboardJapanese', keys: ['ZenkakuHankaku'], run: nextKeyboard, when: severalKeyboards },   // 半角/全角 (#675); not listed: only Japanese keyboards have it
  { id: 'clipboard', keys: ['Meta+V'], run: quickClipboard, when: clipboardKeyIsOurs, label: 'shell.shortcuts.clipboard', group: 'system' },
  { id: 'clipboardFull', keys: ['Meta+Shift+V'], run: fullClipboard, label: 'shell.shortcuts.clipboardFull', group: 'system' },
  { id: 'emoji', keys: ['Meta+.', 'Meta+Ctrl+Space'], run: toggleEmojiPanel, label: 'shell.shortcuts.emoji', group: 'system' },
  { id: 'lock', keys: ['Meta+L', 'Meta+Ctrl+Q'], run: lockScreen, when: canLock, label: 'shell.shortcuts.lock', group: 'system' },
  { id: 'quit', keys: ['Meta+Q'], run: quitFrontApp, label: 'shell.shortcuts.quit', group: 'apps' },
  { id: 'menuBar', keys: ['F10'], show: ['F10', '⌥'], run: openMenuBar, when: frontBar, label: 'shell.shortcuts.menuBar', group: 'apps' },
  // (0.8.9.6.3) the window menu of the window in front, in every theme (sdk/windowmenu.js): lord-server keeps Alt+Space
  // from a Linux app (server/src/wl/keygrab.c); the Terminal keeps it for the programs in it, as it keeps Ctrl+Space
  { id: 'windowMenu', keys: ['Alt+Space'], run: openFocusedWindowMenu, when: () => notInTerminal() && canOpenFocusedWindowMenu(), label: 'shell.shortcuts.windowMenu', group: 'apps' },
  // ⌥F4 closes the window in front, in every theme (QA 2026-12-14, K-1): the window menu's Close shows it everywhere
  // (sdk/windowmenu.js), but only Classic and Luna had the key. lord-server keeps it from a Linux, Android or isolated
  // LordOS app in front (server/src/wl/keygrab.c); a machine holding the shortcuts still gets it (sdk/kbinhibit.js).
  { id: 'closeWindow', keys: ['Alt+F4'], run: closeFrontWindow, when: frontWindowHasKeys, label: 'shell.shortcuts.closeWindow', group: 'windows' },
  // (0.8.10) ❖⌃F, macOS's ⌃⌘F: the window in front enters or leaves full screen (wm.toggleFullScreen, the Window menu's
  // Enter Full Screen); a LordOS app's window only, so with a Linux app in front the key is that app's
  { id: 'fullScreen', keys: ['Meta+Ctrl+F'], run: () => wm.toggleFullScreen(wm.focused()), when: () => canFullScreen(wm.get(wm.focused())), label: 'shell.shortcuts.fullScreen', group: 'apps' },
  // ❖Esc reads the selection aloud, or stops reading (⌥Esc on a Mac); a full-screen app or a locked pointer keeps it (wl.c)
  { id: 'speakSelection', keys: ['Meta+Escape'], run: speakSelection, label: 'shell.shortcuts.speakSelection', group: 'system' },
  { id: 'liveSpeech', keys: ['Meta+Shift+Escape'], run: liveSpeech.toggle, label: 'shell.shortcuts.liveSpeech', group: 'system' },
  { id: 'mediaPlay', keys: ['MediaPlayPause', 'MediaPlay', 'MediaPause'], run: mediaToggle, when: hasNowPlaying },
  { id: 'mediaNext', keys: ['MediaNext'], run: mediaNext, when: hasNowPlaying },
  { id: 'mediaPrev', keys: ['MediaPrev'], run: mediaPrev, when: hasNowPlaying },
  { id: 'mediaStop', keys: ['MediaStop'], run: mediaStop, when: hasNowPlaying },
  { id: 'volumeMute', keys: ['VolumeMute'], run: volumeMute },
  { id: 'volumeDown', keys: ['VolumeDown'], run: volumeDown, repeat: true },
  { id: 'volumeUp', keys: ['VolumeUp'], run: volumeUp, repeat: true },
  { id: 'brightnessDown', keys: ['BrightnessDown'], run: brightnessDown, repeat: true },
  { id: 'brightnessUp', keys: ['BrightnessUp'], run: brightnessUp, repeat: true },
  { id: 'keyLightDown', keys: ['KeyLightDown'], run: keyLightDown, repeat: true },
  { id: 'keyLightUp', keys: ['KeyLightUp'], run: keyLightUp, repeat: true },
];

// ---- the dispatcher ----

let themeTable = [];
let added = [];
let onSuperTap = null;
let lookup = null;            // 'mods:key' → entries, the first that applies wins
// changes when the active shortcuts do: Settings → Keyboard redraws
export const shortcutsRev = createStore(0);

function changed() { lookup = null; shortcutsRev.set((v) => v + 1); }
function index() {
  const map = new Map();
  for (const entry of [...added, ...themeTable, ...BASE]) {
    for (const combo of entry.keys) {
      const k = parseCombo(combo);
      if (!map.has(k)) map.set(k, []);
      map.get(k).push(entry);
    }
  }
  return map;
}

// Is this combination the shell's right now? A menu shows another key for what the theme takes (Files in Classic).
export function shortcutTaken(combo) {
  lookup = lookup || index();
  return (lookup.get(parseCombo(combo)) || []).some((e) => !e.when || e.when());
}
export function shortcutReserved(combo) {
  lookup = lookup || index();
  return (lookup.get(parseCombo(combo)) || []).length > 0;
}

// Is this combination one of the keys every theme shares (BASE)? A community theme's table never takes one
// (sdk/themeapi.js themeUseShortcuts): a theme's entries come before BASE's in the lookup.
let baseCombos = null;
export function shortcutInBase(combo) {
  if (!baseCombos) baseCombos = new Set(BASE.flatMap((e) => e.keys.map(parseCombo)));
  return typeof combo === 'string' && baseCombos.has(parseCombo(combo));
}

// A field recording a new combination (an app's global shortcut) gets every press that is not a modifier, and
// no key runs anything meanwhile: fn(e) with the key event. The returned function ends it.
const MODIFIER_CODES = new Set([29, 97, 42, 54, 56, 100, 125, 126]);
let capture = null;
export function captureKeys(fn) {
  capture = fn;
  return () => { if (capture === fn) capture = null; };
}

// Asked about a pressed key no entry took: fn(e) → true when it ran something (sdk/appshortcuts.js sets it once).
let lastShortcut = null;
export function setLastShortcut(fn) { lastShortcut = typeof fn === 'function' ? fn : null; }

const taken = new Set();      // keys whose press was taken: their repeats and release are too
const repeating = new Set();  // the same, for an entry that runs again while held
let superAlone = false;
let altAlone = false;         // the same for ⌥ (the menu bar)
// a click while ❖ is held is ❖ + click (the Terminal's links and file names, a window's move): its release isn't a tap
addListener('pointerdown', () => { superAlone = false; altAlone = false; });
// ❖Esc ended a pointer lock (Machines' "Capture mouse", lord.input.lockPointer): lord-server took the Esc, so ❖'s
// release isn't a tap either
addListener('pointerlock', (e) => { if (e.type === 'lockend' && e.why === 1) { superAlone = false; altAlone = false; } });

function filter(e) {
  if (!e.code) return false;                       // text an input method committed
  if (capture) {
    if (e.down) taken.add(e.code); else taken.delete(e.code);
    if (e.down && !e.repeat && !MODIFIER_CODES.has(e.code)) capture(e);
    superAlone = altAlone = false;
    return true;
  }
  if (switcherOpen()) { if (e.down) taken.add(e.code); else taken.delete(e.code); return switcherKey(e); }
  // a window holding the shortcuts (Machines' VM, sdk/kbinhibit.js) gets them; its ❖Esc is nobody's
  const held = shortcutsKey(e, keyName(e));
  if (held === 'app') return false;
  if (held === 'taken') { superAlone = false; altAlone = false; return true; }
  if (!e.down) {
    const tap = SUPER(e.code) && superAlone;
    if (SUPER(e.code)) superAlone = false;
    if (tap) onSuperTap?.();
    const altTap = e.code === LEFT_ALT && altAlone;
    if (e.code === LEFT_ALT) altAlone = false;
    if (altTap) openMenuBar();
    return taken.delete(e.code) || !!repeating.delete(e.code);
  }
  if (SUPER(e.code)) { altAlone = false; if (!e.repeat) superAlone = true; return false; }
  superAlone = false;
  if (e.code === LEFT_ALT) { if (!e.repeat) altAlone = !e.ctrl && !e.shift && !e.meta; return false; }
  altAlone = false;
  if (e.forwarded) return true;                    // a Linux app got it as Ctrl
  // The repeats of a key held down. A new press of a key still marked lost its release: pressed with no
  // Linux app in front, released with one (the key that switched to its desktop), it went to the app.
  if (taken.has(e.code)) { if (e.repeat) return true; taken.delete(e.code); }
  const entries = (lookup = lookup || index()).get(`${e.mods}:${keyName(e).toLowerCase()}`);
  const entry = entries?.find((x) => !x.when || x.when(e));
  if (!entry) {
    // a key nobody took: the person's own app shortcuts (sdk/appshortcuts.js), asked last so that a theme's key and
    // LordOS's always win. Its repeats and release are taken with it.
    if (!lastShortcut || e.repeat || !lastShortcut(e)) return false;
    taken.add(e.code);
    return true;
  }
  (entry.repeat ? repeating : taken).add(e.code);
  entry.run(e);
  return true;
}

// startShell: the base only, and no keys kept from apps, until the theme says otherwise.
export function resetShortcuts() {
  themeTable = [];
  onSuperTap = null;
  appsPaste = false;
  setGrabs('');
  setKeyFilter(filter);
  changed();
}
// The theme's grabs plus "+kbd" while the person has two or more input sources (#529: ⌃⌥Space over a Linux app);
// sent again when a source is added or removed in Settings → Keyboard
let grabsName = '', grabsSent = null;
function sendGrabs() {
  const name = grabNameWithSources(grabsName, severalKeyboards() ? 2 : 1);
  if (name === grabsSent || typeof lord.wayland === 'undefined') return;
  grabsSent = name;
  // an older lord-server (updated, not yet restarted) refuses "+kbd": keep the theme's own table then
  if (!lord.wayland.grabKeys(name) && name !== grabsName) lord.wayland.grabKeys(grabsName);
}
function setGrabs(name) { grabsName = name; grabsSent = null; sendGrabs(); }
settings.subscribe(sendGrabs);

// A theme's shortcuts. The table is read when the grabs change: `run` should be stable or go through a ref.
export function useShortcuts({ grabs = '', table = [], onSuperTap: tap = null, appsPaste: paste = false }) {
  const tapRef = useRef(tap);
  tapRef.current = tap;
  useEffect(() => {
    themeTable = table;
    appsPaste = paste;
    onSuperTap = () => tapRef.current?.();
    setGrabs(grabs);
    changed();
    return () => { themeTable = []; onSuperTap = null; changed(); };
  }, []);
  // a setting can change the table of keys while the theme runs (Flow's ⌃ arrows, the switcher's keys)
  useEffect(() => { themeTable = table; setGrabs(grabs); changed(); }, [grabs]);
}

// Runs a module's entry by its id (Classic's ❖⇧S is Screenshots' area capture).
export function runShortcut(id) { added.find((x) => x.id === id)?.run(); }

export function addShortcuts(entries) {
  added = [...added, ...entries];
  changed();
  return () => { added = added.filter((x) => !entries.includes(x)); changed(); };
}

// ---- the list in Settings → Keyboard ----

const SYMBOLS = { Meta: '❖', Ctrl: '⌃', Alt: '⌥', Shift: '⇧' };
const LONE_MODS = new Set(Object.values(SYMBOLS));
const KEY_LABELS = { Escape: 'Esc', ArrowLeft: '←', ArrowRight: '→', ArrowUp: '↑', ArrowDown: '↓' };
export function comboLabel(combo) {
  const parts = combo.split('+');
  const key = parts.pop();
  const name = key === 'Space' ? t('shell.shortcuts.space') : key === 'PrintScreen' ? t('shell.shortcuts.printScreen') : KEY_LABELS[key] || key;
  return parts.map((m) => SYMBOLS[m]).join('') + name;
}

// The same in words, as hints write them ("Super+Alt+Space", never "❖⌥Space": ⌥Space was read as Alt+Space, the
// window menu, #348). shortcutWords(id) gives a BASE entry's keys this way, so a hint names the keys it really has.
const WORDS = { Meta: 'Super', Ctrl: 'Ctrl', Alt: 'Alt', Shift: 'Shift' };
export function comboWords(combo) {
  const parts = combo.split('+');
  const key = parts.pop();
  const name = key === 'Space' ? t('shell.shortcuts.space') : key === 'Escape' ? 'Esc' : key;
  return [...parts.map((m) => WORDS[m] || m), name].join('+');
}
export function shortcutWords(id) {
  const entry = BASE.find((e) => e.id === id);
  return entry ? entry.keys.map(comboWords) : [];
}

// [{ group, items: [{ id, label, keys: '❖Space · ⌃Space' }] }], groups in a fixed order. Entries with
// the same label become one row.
// from: where it comes from ('app' a module's or an app's own, Screenshots…; 'theme'; 'lordos' the base every theme
// shares), and combos: the keys one by one (keys is them joined, for a single line).
export function shortcutList() {
  const groups = new Map([['system', []], ['windows', []], ['desktops', []], ['apps', []]]);
  const from = new Map([...added.map((e) => [e, 'app']), ...themeTable.map((e) => [e, 'theme']), ...BASE.map((e) => [e, 'lordos'])]);
  for (const entry of [...added, ...themeTable, ...BASE]) {
    if (!entry.label || (entry.listed && !entry.listed())) continue;
    // a modifier shown by itself is that key pressed and released alone ("❖ alone"), never part of the next one: Flow's
    // Apps row read "❖ · F4" and was taken for ❖+F4 (ws170 QA BUG-21)
    const keys = (entry.show || entry.keys.map(comboLabel)).map((k) => (LONE_MODS.has(k) ? t('shell.shortcuts.alone', { key: k }) : k));
    const list = groups.get(entry.group) || groups.get('system');
    const same = list.find((x) => x.labelKey === entry.label);
    if (same) same.keys.push(...keys.filter((k) => !same.keys.includes(k)));
    else list.push({ id: entry.id, labelKey: entry.label, label: t(entry.label), keys: [...keys], from: from.get(entry) });
  }
  return [...groups].filter(([, items]) => items.length)
    .map(([group, items]) => ({ group, items: items.map((x) => ({ ...x, combos: x.keys, keys: x.keys.join(' · ') })) }));
}
