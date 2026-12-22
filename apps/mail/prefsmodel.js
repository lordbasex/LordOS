// prefsmodel.js — Mail's own view settings, the pure part (server/tests/mail_prefs_model_test.mjs; docs/MAIL.md "Mail's view
// file"). They are display choices with no security meaning, kept in Mail's own versioned file (prefs.js reads and writes
// it): where the reading pane goes, Focused / Other, My Day, conversations, when a message is marked as read, the format
// of a new message, and the
// due dates of flagged messages (a flag is on the server; its due date is this computer's).
//
//   PREFS_VERSION                   the file's version; normalizePrefs migrates older ones (MIGRATIONS below)
//   normalizePrefs(raw)             a complete, valid object from whatever the file held (junk → the defaults)
//   setPref(prefs, key, value)      one choice, validated
//   setSize(prefs, kind, cls, v)    one of the panes' sizes (sideW, listW, sideHidden per size class; gridCols; gridSort)
//   dueKey(it)                      the key of a list item's (or a conversation's) due date
//   setDue(prefs, key, ms | null)   at most MAX_DUE dates; the oldest go first
//   dueOf(prefs, it)                ms or null
//   duePresets(now)                 { today, tomorrow, nextWeek } as ms (the end of that day, 17:00)
//   dueState(ms, now)               'overdue' | 'today' | 'tomorrow' | 'later'

import { normalizeReplacements } from './autocorrect.js';
import { UNDO_CHOICES } from './schedulemodel.js';
import { LAYOUTS, normalizeSizes } from './layoutmodel.js';

export const PREFS_VERSION = 2;
export const MAX_DUE = 2000;

export const READING = LAYOUTS;             // 'right' | 'bottom' | 'off' | 'grid' (layoutmodel.js)
export const MARK_READ = ['delay', 'open', 'never'];
export const COMPOSE = ['rich', 'markdown', 'plain'];
export const APPEARANCE = ['system', 'light', 'dark'];
export const RIBBON = ['simple', 'classic'];
export const RIBBON_TABS = ['message', 'insert', 'format', 'draw', 'options'];
export const SEARCH_PLACES = ['band', 'toolbar'];

export const PREFS_DEFAULTS = Object.freeze({
  v: PREFS_VERSION,
  reading: 'right',          // the layout: the reading pane on the right, at the bottom, off (a message opens in place of
                             // the list), or 'grid' (the list as full-width columns, a message in its place)
  focused: true,             // Focused / Other on the inbox views
  tab: 'focused',            // the one shown: 'focused' | 'other'
  myDay: false,              // the My Day panel at the end of the window
  threaded: true,            // conversations
  markRead: 'delay',         // 'delay' (after a moment), 'open' (right away), 'never'
  compose: 'rich',           // the format of a new message: 'rich' | 'markdown' | 'plain'
  due: {},                   // dueKey → ms
  // stage 2 (version 2): sending and spelling
  undoSend: 10,              // seconds a sent message waits for Undo (0 = off; 5, 10, 20, 30)
  autocorrect: true,         // the person's replacements and the spell checker's one close suggestion, as you type
  capitalize: true,          // a capital at a sentence's start
  warnSpelling: true,        // ask before sending a message with misspelled words
  replacements: [],          // [{ from, to }] (autocorrect.js normalizeReplacements)
  // stage 3: signing and encrypting (docs/MAIL-SIGN-ENCRYPT.md); defaults for a new message, changed per message
  signAll: false,            // sign every message (with the account's key, when it has one)
  encryptWhenAll: false,     // encrypt when every recipient has a public key
  attachKey: false,          // the account's OpenPGP public key in an Autocrypt header
  brandLine: true,           // "Encrypted with … · Sent with LordOS Mail — lordos.org" inside encrypted mail
  // Mail's own mode, whatever the system's (sdk/appearancemodel.js): 'system' follows it
  appearance: 'system',      // 'system' | 'light' | 'dark'
  // the compose window's ribbon (ribbon/Ribbon.jsx): the one-row bar or the classic ribbon, and the tab last shown
  ribbon: 'simple',          // 'simple' | 'classic'
  ribbonTab: 'message',      // 'message' | 'insert' | 'format' | 'draw' | 'options'
  // (0.8.10.3, GitHub #449) the main window's search field: in the title band on the account's color, or at the end of the
  // command bar, with no band (one row less)
  search: 'band',            // 'band' | 'toolbar'
  // the panes' widths, the hidden folder pane and the grid's columns and sort, per window size class (layoutmodel.js)
  sizes: normalizeSizes(null),
});

// [version, (prefs) => prefs]: each runs once, in order, when the file is older
const MIGRATIONS = [
  // 2 (Mail stage 2): undo send, autocorrect and the warning before sending start with their defaults
  [2, (p) => ({ ...p, undoSend: PREFS_DEFAULTS.undoSend, autocorrect: true, capitalize: true, warnSpelling: true, replacements: [] })],
];

const pick = (v, list, dflt) => (list.includes(v) ? v : dflt);

export function normalizePrefs(raw) {
  let p = raw && typeof raw === 'object' && !Array.isArray(raw) ? { ...raw } : {};
  const from = Number.isInteger(p.v) ? p.v : 0;
  for (const [to, fn] of MIGRATIONS) if (from < to) p = { ...fn(p), v: to };
  const due = {};
  if (p.due && typeof p.due === 'object' && !Array.isArray(p.due)) {
    const rows = Object.entries(p.due).filter(([k, v]) => typeof k === 'string' && k.length <= 600 && Number.isFinite(v) && v > 0);
    for (const [k, v] of rows.slice(-MAX_DUE)) due[k] = v;
  }
  return {
    v: PREFS_VERSION,
    reading: pick(p.reading, READING, PREFS_DEFAULTS.reading),
    focused: typeof p.focused === 'boolean' ? p.focused : PREFS_DEFAULTS.focused,
    tab: pick(p.tab, ['focused', 'other'], PREFS_DEFAULTS.tab),
    myDay: typeof p.myDay === 'boolean' ? p.myDay : PREFS_DEFAULTS.myDay,
    threaded: typeof p.threaded === 'boolean' ? p.threaded : PREFS_DEFAULTS.threaded,
    markRead: pick(p.markRead, MARK_READ, PREFS_DEFAULTS.markRead),
    compose: pick(p.compose, COMPOSE, PREFS_DEFAULTS.compose),
    due,
    undoSend: pick(p.undoSend, UNDO_CHOICES, PREFS_DEFAULTS.undoSend),
    autocorrect: typeof p.autocorrect === 'boolean' ? p.autocorrect : PREFS_DEFAULTS.autocorrect,
    capitalize: typeof p.capitalize === 'boolean' ? p.capitalize : PREFS_DEFAULTS.capitalize,
    warnSpelling: typeof p.warnSpelling === 'boolean' ? p.warnSpelling : PREFS_DEFAULTS.warnSpelling,
    replacements: normalizeReplacements(p.replacements),
    signAll: typeof p.signAll === 'boolean' ? p.signAll : PREFS_DEFAULTS.signAll,
    encryptWhenAll: typeof p.encryptWhenAll === 'boolean' ? p.encryptWhenAll : PREFS_DEFAULTS.encryptWhenAll,
    attachKey: typeof p.attachKey === 'boolean' ? p.attachKey : PREFS_DEFAULTS.attachKey,
    brandLine: typeof p.brandLine === 'boolean' ? p.brandLine : PREFS_DEFAULTS.brandLine,
    appearance: pick(p.appearance, APPEARANCE, PREFS_DEFAULTS.appearance),
    ribbon: pick(p.ribbon, RIBBON, PREFS_DEFAULTS.ribbon),
    ribbonTab: pick(p.ribbonTab, RIBBON_TABS, PREFS_DEFAULTS.ribbonTab),
    search: pick(p.search, SEARCH_PLACES, PREFS_DEFAULTS.search),
    sizes: normalizeSizes(p.sizes),
  };
}

export function setPref(prefs, key, value) {
  if (key === 'due' || key === 'v' || !(key in PREFS_DEFAULTS)) return prefs;
  return normalizePrefs({ ...prefs, [key]: value });
}

// kind: 'sideW' | 'listW' | 'sideHidden' (cls: the window's size class), 'gridCols' (cls: the column), 'gridSort' (v: the sort)
export function setSize(prefs, kind, cls, v) {
  const sizes = prefs.sizes || normalizeSizes(null);
  if (kind === 'gridSort') return normalizePrefs({ ...prefs, sizes: { ...sizes, gridSort: v } });
  if (!['sideW', 'listW', 'sideHidden', 'gridCols'].includes(kind) || typeof cls !== 'string') return prefs;
  const part = { ...sizes[kind] };
  if (v == null) delete part[cls]; else part[cls] = v;
  return normalizePrefs({ ...prefs, sizes: { ...sizes, [kind]: part } });
}

export const dueKey = (it) => (it && it.acct != null && it.folder != null && it.uid != null ? `${it.acct}|${it.folder}|${it.uid}` : '');

export function setDue(prefs, key, ms) {
  if (!key) return prefs;
  const due = { ...prefs.due };
  delete due[key];
  if (Number.isFinite(ms) && ms > 0) due[key] = ms;
  const keys = Object.keys(due);
  for (const k of keys.slice(0, Math.max(0, keys.length - MAX_DUE))) delete due[k];
  return { ...prefs, due };
}

export const dueOf = (prefs, it) => { const v = prefs?.due?.[dueKey(it)]; return Number.isFinite(v) ? v : null; };

const at17 = (d) => { const x = new Date(d); x.setHours(17, 0, 0, 0); return x.getTime(); };
const addDays = (d, n) => { const x = new Date(d); x.setDate(x.getDate() + n); return x; };
const dayStart = (d) => { const x = new Date(d); x.setHours(0, 0, 0, 0); return x.getTime(); };

// firstDay: the week's first day (0 Sunday, 1 Monday); next week is its first day after today
export function duePresets(now, firstDay = 1) {
  const d = new Date(now);
  const ahead = ((firstDay - d.getDay() + 7) % 7) || 7;
  return { today: at17(d), tomorrow: at17(addDays(d, 1)), nextWeek: at17(addDays(d, ahead)) };
}

export function dueState(ms, now) {
  if (!Number.isFinite(ms)) return null;
  const t0 = dayStart(now), t1 = dayStart(addDays(new Date(now), 1)), t2 = dayStart(addDays(new Date(now), 2));
  if (ms < t0) return 'overdue';
  if (ms < t1) return 'today';
  if (ms < t2) return 'tomorrow';
  return 'later';
}
