// files_split_model_test.mjs — Files' split view (apps/files/splitmodel.js): opening it at the tab's place with a history
// of its own, swapping the panes (each keeps its place, history, view and selection), the side the active pane is on,
// the keys (F3, Tab, F5, F6 and what they leave alone), where Copy/Move to Other Pane may go, and a kept split read back.
// Also checks that apps/files/index.jsx wires it: the menus, the keys and the skin's actions.
import assert from 'node:assert';
import { readFileSync } from 'node:fs';
import {
  PANE_FIELDS, SPLIT_STACK_W, otherSide, paneOf, splitOpen, splitToggle, swapPanes, paneOrder, splitStacked, otherDir, transferPlan,
  otherNavigate, cleanSplit, splitKey, transferCheck,
} from '../../apps/files/splitmodel.js';

const home = { type: 'dir', path: '/home/u' };
const docs = { type: 'dir', path: '/home/u/Documents' };
const tab = { id: 7, loc: home, back: [{ type: 'recent', chain: [] }], fwd: [], view: 'list', sort: { by: 'size', desc: true }, zoom: { list: 1 }, group: 'kind', chain: ['/home/u/x'], sortChosen: true };

// a pane is a tab's own fields, never its id
assert.deepEqual(Object.keys(paneOf(tab)).sort(), [...PANE_FIELDS].sort());
assert.equal(paneOf(tab).id, undefined);
assert.deepEqual(paneOf({ loc: home }), { loc: home, back: [], fwd: [], chain: [] });

// on: the other pane at the same place and view, its own empty history; the active pane at the start
const s0 = splitOpen(tab);
assert.deepEqual(s0.other.loc, home);
assert.equal(s0.other.view, 'list');
assert.deepEqual([s0.other.back, s0.other.fwd, s0.other.chain, s0.sel, s0.side], [[], [], [], [], 'start']);
assert.notStrictEqual(s0.other.back, tab.back);
assert.equal(splitToggle(null, tab).side, 'start');
assert.equal(splitToggle(s0, tab), null);                                    // off drops the other pane

// the other pane somewhere else, with a selection of its own
const s1 = { ...s0, other: { ...s0.other, loc: docs, view: 'icons', back: [home] }, sel: ['/home/u/Documents/a.pdf'] };
const r = swapPanes(tab, s1, new Set(['/home/u/notes.txt']));
assert.equal(r.tab.id, 7);                                                   // the tab stays the tab
assert.deepEqual(r.tab.loc, docs);
assert.equal(r.tab.view, 'icons');
assert.deepEqual(r.tab.back, [home]);
assert.deepEqual(r.selected, ['/home/u/Documents/a.pdf']);
assert.deepEqual(r.split.other.loc, home);
assert.equal(r.split.other.view, 'list');
assert.deepEqual(r.split.other.back, tab.back);
assert.deepEqual(r.split.sel, ['/home/u/notes.txt']);
assert.equal(r.split.side, 'end');                                           // the active pane is now the one drawn second
// swapping back gives everything back where it was
const r2 = swapPanes(r.tab, r.split, r.selected);
assert.deepEqual(paneOf(r2.tab), paneOf(tab));
assert.deepEqual(r2.selected, ['/home/u/notes.txt']);
assert.deepEqual(r2.split.sel, ['/home/u/Documents/a.pdf']);
assert.equal(r2.split.side, 'start');
// a pane without a chosen sort (Recents) never keeps the outgoing folder's (its date order stays)
{
  const rec = swapPanes({ ...tab, sortChosen: true }, { other: { loc: { type: 'recent' }, back: [], fwd: [], chain: [] }, sel: [], side: 'start' }, []);
  assert.equal(rec.tab.sortChosen, false);
  assert.equal(rec.tab.view, undefined);
  assert.equal(rec.split.other.sortChosen, true);
}
// no split: nothing swaps
assert.strictEqual(swapPanes(tab, null, []).tab, tab);

// which pane is drawn at the start edge (the row flips by itself in right to left)
assert.deepEqual(paneOrder({ side: 'start' }), ['active', 'other']);
assert.deepEqual(paneOrder({ side: 'end' }), ['other', 'active']);
assert.equal(otherSide('start'), 'end');
assert.equal(otherSide('end'), 'start');
// a narrow files' area (a Workspaces tile) stacks the panes
assert.equal(splitStacked(SPLIT_STACK_W - 1), true);
assert.equal(splitStacked(SPLIT_STACK_W), false);
assert.equal(splitStacked(0), false);

// Copy/Move to Other Pane goes only to a folder on disk
assert.equal(otherDir(s1), '/home/u/Documents');
for (const loc of [{ type: 'recent' }, { type: 'trash' }, { type: 'network' }, { type: 'tag', color: 'red' }, { type: 'archive', path: '/home/u/a.zip', inner: '' }, { type: 'dir', path: 'rel' }]) {
  assert.equal(otherDir({ other: { loc } }), null, loc.type);
}
assert.equal(otherDir(null), null);
// items already in that folder, the folder itself and a folder into its own subfolder are left out
assert.deepEqual(transferPlan(s1, ['/home/u/notes.txt', '/home/u/Documents/a.pdf']), { dir: '/home/u/Documents', paths: ['/home/u/notes.txt'] });
assert.equal(transferPlan(s1, ['/home/u/Documents/a.pdf']), null);
assert.equal(transferPlan(s1, ['/home/u/Documents']), null);
assert.equal(transferPlan(s1, ['/home/u']), null);                           // Documents is inside it
assert.equal(transferPlan(s1, []), null);
// and why nothing goes: the same folder (F5 right after F3), nothing on disk (the Trash's ids), no folder there
assert.deepEqual(transferCheck(s0, ['/home/u/notes.txt']), { reason: 'same' });
assert.deepEqual(transferCheck(s1, ['trash-id-1', 'app:files']), { reason: 'none' });
assert.deepEqual(transferCheck({ other: { loc: { type: 'recent' } } }, ['/home/u/x']), { reason: 'noFolder' });
assert.equal(transferPlan({ other: { loc: { type: 'trash' } } }, ['/home/u/x']), null);
assert.deepEqual(transferPlan({ other: { loc: { type: 'dir', path: '/' } } }, ['/home/u/x']), { dir: '/', paths: ['/home/u/x'] });
assert.equal(transferPlan({ other: { loc: { type: 'dir', path: '/' } } }, ['/x']), null);

// Open in Other Pane: a history step there, the pane's selection cleared, the active side unchanged
const n = otherNavigate(s1, home, () => ({ view: 'columns' }));
assert.deepEqual(n.other.loc, home);
assert.equal(n.other.view, 'columns');
assert.deepEqual(n.other.back.map((x) => x.path), ['/home/u', '/home/u/Documents']);
assert.deepEqual([n.sel, n.side], [[], 'start']);
assert.strictEqual(otherNavigate(s1, docs), s1);                              // already there
assert.equal(otherNavigate(null, home), null);
const long = { other: { loc: { type: 'dir', path: '/0' }, back: Array.from({ length: 60 }, (_, i) => ({ type: 'dir', path: `/b${i}` })), fwd: [], chain: [] }, sel: [], side: 'start' };
assert.equal(otherNavigate(long, home).other.back.length, 50);

// a split read back: malformed is none, extra fields go
assert.equal(cleanSplit(null), null);
assert.equal(cleanSplit({ other: { loc: null } }), null);
assert.equal(cleanSplit({ other: 'x' }), null);
const c = cleanSplit({ other: { loc: docs, view: 'list', evil: 1 }, sel: ['/a', 3], side: 'up' });
assert.deepEqual(c, { other: { loc: docs, view: 'list', back: [], fwd: [], chain: [] }, sel: ['/a'], side: 'start' });

// the keys
const k = (key, mods = {}) => ({ key, shift: false, ctrl: false, alt: false, meta: false, ...mods });
assert.equal(splitKey(k('F3'), { split: false }), 'toggle');
assert.equal(splitKey(k('F3'), { split: true }), 'toggle');
assert.equal(splitKey(k('Tab'), { split: false }), null);                     // one pane: Tab moves the keyboard focus
assert.equal(splitKey(k('Tab'), { split: true }), 'switch');
assert.equal(splitKey(k('Tab', { shift: true }), { split: true }), null);       // Shift+Tab enters the controls
assert.equal(splitKey(k('Tab'), { split: true, ringed: true }), null);        // going through the controls: left alone
assert.equal(splitKey(k('Tab', { ctrl: true }), { split: true }), null);      // Ctrl+Tab: the tabs
assert.equal(splitKey(k('Tab', { alt: true }), { split: true }), null);       // ⌥Tab: the shell
assert.equal(splitKey(k('F5'), { split: true }), 'copy');
assert.equal(splitKey(k('F6'), { split: true }), 'move');
assert.equal(splitKey(k('F5'), { split: false }), null);
assert.equal(splitKey(k('F3', { ctrl: true }), { split: true }), null);
assert.equal(splitKey(k('F3', { shift: true }), { split: false }), null);
assert.equal(splitKey(null), null);

// Files wires it: the View menu's check and keys, Edit's copy and move, the item menu, the skin's actions and view model
{
  const src = (p) => readFileSync(new URL(`../../${p}`, import.meta.url), 'utf8');
  const idx = src('apps/files/index.jsx');
  assert.match(idx, /label: tr\('files\.split\.toggle'\), hint: 'F3', checked: !!split/);
  assert.match(idx, /label: tr\('files\.split\.switch'\), hint: 'Tab'/);
  assert.match(idx, /label: tr\('files\.split\.copy'\), hint: 'F5'/);
  assert.match(idx, /label: tr\('files\.split\.move'\), hint: 'F6'/);
  assert.match(idx, /files\.split\.openOther/);
  assert.match(idx, /splitKey\(e, \{ split: !!split, ringed: !!keyFocused\(\) \}\)/);
  assert.match(idx, /e\.preventDefault\?\.\(\); activatePane\(\)/);
  for (const a of ['toggleSplit', 'switchPane', 'copyToOther', 'moveToOther']) assert.match(idx, new RegExp(`${a}: \\(\\) =>`));
  assert.match(idx, /winStates\.set\(wid, \{ tabs, active, split \}\)/);           // remembered per window
  assert.match(idx, /cleanSplit\(saved\?\.split\)/);
  // the copy and the move go through the same engine as a drag (names taken are asked about)
  assert.match(idx, /send\(plan\.paths, dir, move, knownNames\(dir\)\)/);
  // the strip's text goes to the start edge in every language
  assert.match(src('apps/files/splitpane.jsx'), /textAlign: 'start'/);
  // every language has the split view's texts
  const langs = ['ar', 'az', 'bg', 'bn', 'ca', 'de', 'el', 'en', 'es', 'fa', 'fi', 'fil', 'fr', 'hi', 'hu', 'id', 'it', 'ja', 'ko', 'lt', 'ms', 'nl', 'pl', 'pt', 'ro', 'ru', 'sv', 'sw', 'th', 'tr', 'uk', 'ur', 'vi', 'zh-Hans', 'zh-Hant'];
  for (const l of langs) {
    const d = JSON.parse(src(`assets/locales/${l}/files.json`));
    for (const key of ['toggle', 'switch', 'copy', 'move', 'openOther', 'noFolder', 'clickToShow', 'sameFolder']) assert.ok(typeof d[`split.${key}`] === 'string' && d[`split.${key}`].trim(), `${l} split.${key}`);
  }
}

console.log('files-split-model-test: ok');
