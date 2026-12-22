// Mail's view file (apps/mail/prefsmodel.js), from server/: node tests/mail_prefs_model_test.mjs
import assert from 'node:assert/strict';
import { PREFS_VERSION, PREFS_DEFAULTS, MAX_DUE, normalizePrefs, setPref, dueKey, setDue, dueOf, duePresets, dueState } from '../../apps/mail/prefsmodel.js';

// nothing, junk, or an older file: the defaults, at this version
for (const raw of [null, undefined, 7, 'x', [], {}]) assert.deepEqual(normalizePrefs(raw), { ...PREFS_DEFAULTS, due: {}, replacements: [] });
assert.equal(normalizePrefs({ v: 0 }).v, PREFS_VERSION);
// valid choices stay, invalid ones fall back one by one
const p = normalizePrefs({ v: 1, reading: 'bottom', focused: false, tab: 'other', myDay: true, threaded: false, markRead: 'never', compose: 'plain', extra: 1 });
assert.deepEqual(p, { v: 2, reading: 'bottom', focused: false, tab: 'other', myDay: true, threaded: false, markRead: 'never', compose: 'plain', due: {},
  undoSend: 10, autocorrect: true, capitalize: true, warnSpelling: true, replacements: [],
  signAll: false, encryptWhenAll: false, attachKey: false, brandLine: true, appearance: 'system', ribbon: 'simple', ribbonTab: 'message', search: 'band',
  sizes: { sideW: {}, listW: {}, sideHidden: {}, gridCols: {}, gridSort: { key: 'date', dir: 'desc' } } }, 'version 1 → 2: the stage 2 choices start with their defaults');
// stage 2's choices, validated
const q2 = normalizePrefs({ v: 2, undoSend: 30, autocorrect: false, capitalize: false, warnSpelling: false,
  replacements: [{ from: 'teh', to: 'the' }, { from: 'TEH', to: 'x' }, { from: 'two words', to: 'x' }, { from: 'a', to: 'a' }, { from: 'b' }, 7] });
assert.equal(q2.undoSend, 30); assert.equal(q2.autocorrect, false); assert.equal(q2.capitalize, false); assert.equal(q2.warnSpelling, false);
assert.deepEqual(q2.replacements, [{ from: 'teh', to: 'the' }], 'one word, once, never to itself');
assert.equal(normalizePrefs({ v: 2, undoSend: 7 }).undoSend, 10, 'only 0, 5, 10, 20 or 30 s');
assert.equal(normalizePrefs({ v: 2, undoSend: 0 }).undoSend, 0, 'off');
assert.equal(setPref(q2, 'undoSend', 20).undoSend, 20);
assert.equal(normalizePrefs({ compose: 'html' }).compose, 'rich');
// Mail's own mode: system, light or dark
assert.deepEqual(['light', 'dark', 'system', 'auto', 1].map((v) => normalizePrefs({ appearance: v }).appearance), ['light', 'dark', 'system', 'system', 'system']);
assert.equal(setPref(q2, 'appearance', 'light').appearance, 'light');
// (GitHub #449) where the main window's search field goes: the title band (default) or the command bar
assert.deepEqual(['band', 'toolbar', 'top', null, 1].map((v) => normalizePrefs({ search: v }).search), ['band', 'toolbar', 'band', 'band', 'band']);
assert.equal(setPref(q2, 'search', 'toolbar').search, 'toolbar');
assert.equal(setPref(q2, 'search', 'nowhere').search, 'band');
assert.equal(normalizePrefs({ reading: 'left', focused: 'yes', tab: 'x', markRead: 3 }).reading, 'right');
assert.equal(normalizePrefs({ focused: 'yes' }).focused, true);
// setPref: one validated choice; never the version or the due dates
assert.equal(setPref(p, 'reading', 'off').reading, 'off');
assert.equal(setPref(p, 'reading', 'nowhere').reading, 'right');
assert.equal(setPref(p, 'v', 9), p);
assert.equal(setPref(p, 'due', { x: 1 }), p);
assert.equal(setPref(p, 'unknown', 1), p);

// due dates of flagged messages
const it = { acct: 'a1', folder: 'INBOX', uid: 42 };
assert.equal(dueKey(it), 'a1|INBOX|42');
assert.equal(dueKey({ acct: 'a1' }), '');
let q = setDue(p, dueKey(it), 1000);
assert.equal(dueOf(q, it), 1000);
q = setDue(q, dueKey(it), null);
assert.equal(dueOf(q, it), null);
assert.equal(setDue(q, '', 5), q);
// junk in the file is dropped; at most MAX_DUE, the newest kept
assert.deepEqual(normalizePrefs({ due: { a: 'x', b: -1, c: 5, d: Infinity } }).due, { c: 5 });
let many = normalizePrefs({});
for (let i = 0; i < MAX_DUE + 10; i++) many = setDue(many, `k${i}`, i + 1);
assert.equal(Object.keys(many.due).length, MAX_DUE);
assert.equal(dueOf(many, { acct: 'k', folder: 'x', uid: 1 }), null);
assert.ok(!('k0' in many.due) && ('k' + (MAX_DUE + 9)) in many.due);

// presets: today and tomorrow at 17:00, next week on its first day
const wed = new Date(2026, 10, 25, 9, 0).getTime();
const d = duePresets(wed, 1);
assert.equal(d.today, new Date(2026, 10, 25, 17).getTime());
assert.equal(d.tomorrow, new Date(2026, 10, 26, 17).getTime());
assert.equal(d.nextWeek, new Date(2026, 10, 30, 17).getTime());
// on the week's first day, next week is a week later
assert.equal(duePresets(new Date(2026, 10, 30, 9).getTime(), 1).nextWeek, new Date(2026, 11, 7, 17).getTime());
assert.equal(duePresets(wed, 0).nextWeek, new Date(2026, 10, 29, 17).getTime());
// states
assert.equal(dueState(new Date(2026, 10, 24, 17).getTime(), wed), 'overdue');
assert.equal(dueState(d.today, wed), 'today');
assert.equal(dueState(d.tomorrow, wed), 'tomorrow');
assert.equal(dueState(d.nextWeek, wed), 'later');
assert.equal(dueState(null, wed), null);

console.log('mail-prefs-model-test: ok');
