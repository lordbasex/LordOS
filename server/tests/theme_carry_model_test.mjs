// theme_carry_model_test.mjs — (QA Round 12 TL-1) a theme switch and the windows' unsaved work: which windows carry
// their state across (sdk/themecarrymodel.js planSwitch), which ones Settings must ask about, the carry file's format
// read back, and the Text Editor's tabs (apps/editor/carrymodel.js) with its real Doc: an unsaved Untitled comes back
// with its text and still unsaved, a saved file is read again, the cursor stays. Plain node, pure modules only.
import { planSwitch, encodeCarry, decodeCarry, unsavedApps, REOPEN_MAX } from '../../sdk/themecarrymodel.js';
import { tabsToCarry, carryToTabs, CARRY_TABS_MAX } from '../../apps/editor/carrymodel.js';
import { Doc, cursorAt } from '../../apps/editor/buffer.js';

let n = 0, bad = 0;
const eq = (what, got, want) => {
  n++;
  const g = JSON.stringify(got), w = JSON.stringify(want);
  if (g !== w) { bad++; console.log(`✗ ${what}\n    got  ${g}\n    want ${w}`); }
};

// ---- planSwitch ----
const wins = [{ id: 'files', app: 'files' }, { id: 'editor', app: 'editor' }, { id: 'photos', app: 'photos' }, { id: 'pdf', app: 'pdf' }, { id: 'notes', app: 'notes' }];
const hooks = {
  editor: { dirty: () => true, carry: () => ({ format: 1, tabs: [{ text: 'hola' }] }) },   // dirty, carried: nothing lost
  photos: { dirty: () => true },                                                          // dirty, can't carry: asked
  pdf: { dirty: () => false },                                                            // clean: nothing
  notes: { dirty: () => { throw new Error('boom'); } },                                   // a hook that throws: asked
};
let p = planSwitch(wins, (id) => hooks[id] || null);
eq('carried: the editor', Object.keys(p.carry), ['editor']);
eq('carried state as given', p.carry.editor, { format: 1, tabs: [{ text: 'hola' }] });
eq('unsaved: photos and the hook that threw, in window order', p.unsaved, [{ id: 'photos', app: 'photos' }, { id: 'notes', app: 'notes' }]);
eq('a window without hooks is neither', p.unsaved.some((u) => u.id === 'files') || 'files' in p.carry, false);

// a carry that throws or returns something that isn't JSON: a dirty window goes to the dialog
p = planSwitch([{ id: 'editor', app: 'editor' }], () => ({ dirty: () => true, carry: () => { throw new Error('x'); } }));
eq('carry threw: asked', p.unsaved.map((u) => u.id), ['editor']);
p = planSwitch([{ id: 'editor', app: 'editor' }], () => ({ dirty: () => true, carry: () => null }));
eq('carry gave null while dirty: asked', p.unsaved.map((u) => u.id), ['editor']);
p = planSwitch([{ id: 'editor', app: 'editor' }], () => ({ dirty: () => false, carry: () => null }));
eq('clean and nothing to carry: neither', [p.unsaved.length, Object.keys(p.carry).length], [0, 0]);

// the budget: what doesn't fit isn't carried; dirty → asked, clean → dropped
const big = 'x'.repeat(1000);
p = planSwitch([{ id: 'editor', app: 'editor' }, { id: 'editor#2', app: 'editor' }, { id: 'editor#3', app: 'editor' }],
  (id) => ({ dirty: () => id !== 'editor#3', carry: () => ({ t: big }) }), 1500);
eq('budget: the first fits', Object.keys(p.carry), ['editor']);
eq('budget: the dirty one past it is asked about, the clean one dropped', p.unsaved.map((u) => u.id), ['editor#2']);

// reopened: the last REOPEN_MAX, plus every window that carries something or holds unsaved work
const many = Array.from({ length: REOPEN_MAX + 4 }, (_, i) => ({ id: `files#${i}`, app: 'files' }));
many[0] = { id: 'editor', app: 'editor' };
many[1] = { id: 'photos', app: 'photos' };
p = planSwitch(many, (id) => hooks[id] || null);
eq('reopen keeps the last ones', p.keep.has(many[many.length - 1].id) && !p.keep.has(many[2].id), true);
eq('reopen keeps an old window with carried or unsaved work', p.keep.has('editor') && p.keep.has('photos'), true);
eq('reopen size', p.keep.size, REOPEN_MAX + 2);

// ---- the carry file ----
eq('nothing to carry: no file', encodeCarry({}), null);
const text = encodeCarry({ editor: { a: 1 }, 'editor#2': { b: 2 } });
eq('read back', [...decodeCarry(text)], [['editor', { a: 1 }], ['editor#2', { b: 2 }]]);
eq('empty file', decodeCarry('').size, 0);
eq('not JSON', decodeCarry('{').size, 0);
eq('another format', decodeCarry(JSON.stringify({ format: 2, windows: { editor: {} } })).size, 0);
eq('odd ids and non-objects are dropped', [...decodeCarry(JSON.stringify({ format: 1, windows: { '../x': {}, 'x#a/b': {}, editor: 'text', 'notes#a b': {}, ok: {} } })).keys()], ['ok']);

// ---- the dialog's list ----
eq('one line per app', unsavedApps([{ id: 'photos', app: 'photos' }, { id: 'pdf', app: 'pdf' }, { id: 'photos#2', app: 'photos' }]),
  [{ app: 'photos', count: 2 }, { app: 'pdf', count: 1 }]);

// ---- the Text Editor's tabs ----
const tab = (id, path, text, edit) => {
  const doc = new Doc(text);
  if (edit) { doc.transact([{ from: { l: 0, c: 0 }, to: { l: 0, c: 0 }, text: edit }], (rs) => [cursorAt(rs[0].end)]); }
  return { id, path, doc, langId: path ? 'js' : 'plain', tabSize: 2, useTabs: false };
};
const untitled = tab(1, null, '', 'unsaved words');
eq('typed into Untitled: dirty', untitled.doc.dirty, true);
const clean = tab(2, '/home/u/a.js', 'const a = 1;\n');
clean.doc.cursors = [cursorAt({ l: 0, c: 6 })];
const changed = tab(3, '/home/u/b.js', 'b\n', '// new\n');
const c = tabsToCarry([untitled, clean, changed], 3, 'src');
eq('carried tabs', c.tabs.map((x) => [x.path, x.dirty, 'text' in x]), [[null, true, true], ['/home/u/a.js', false, false], ['/home/u/b.js', true, true]]);
eq('untitled text', c.tabs[0].text, 'unsaved words');
eq('active and root', [c.active, c.root], [2, 'src']);
eq('cursor', c.tabs[1].cur, { l: 0, c: 6 });
eq('one empty Untitled: nothing to carry', tabsToCarry([tab(9, null, '')], 9, ''), null);
eq('carried state is JSON', JSON.parse(JSON.stringify(c)).tabs.length, 3);
const back = carryToTabs(JSON.parse(JSON.stringify(c)));
eq('restored: texts, dirty, paths', back.tabs.map((x) => [x.path, x.text, x.dirty]),
  [[null, 'unsaved words', true], ['/home/u/a.js', null, false], ['/home/u/b.js', '// new\nb\n', true]]);
eq('restored: active, root, cursor', [back.active, back.root, back.tabs[1].cur], [2, 'src', { l: 0, c: 6 }]);
// a restored unsaved tab is still unsaved for the editor (Doc.markUnsaved), and saving clears it
const d = new Doc(back.tabs[0].text);
eq('a new Doc is clean', d.dirty, false);
d.markUnsaved();
eq('markUnsaved: dirty again (closing asks)', d.dirty, true);
d.markSaved();
eq('then saved: clean', d.dirty, false);
// what isn't a carried state
eq('not a state', carryToTabs(null), null);
eq('other format', carryToTabs({ format: 2, tabs: [] }), null);
eq('relative path and no text: dropped', carryToTabs({ format: 1, tabs: [{ path: 'etc/passwd' }] }), null);
eq('dirty without text is not dirty', carryToTabs({ format: 1, tabs: [{ path: '/home/u/x', dirty: true }] }).tabs[0].dirty, false);
eq('active counts the tabs kept', carryToTabs({ format: 1, active: 2, tabs: [{ path: 'rel' }, { text: 'a' }, { text: 'b' }] }).active, 1);
eq('active out of range: 0', carryToTabs({ format: 1, active: 7, tabs: [{ text: 'a' }] }).active, 0);
eq('bad tab size: 2', carryToTabs({ format: 1, tabs: [{ text: 'a', tabSize: 99 }] }).tabs[0].tabSize, 2);
eq('at most CARRY_TABS_MAX tabs', carryToTabs({ format: 1, tabs: Array.from({ length: CARRY_TABS_MAX + 5 }, () => ({ text: 'a' })) }).tabs.length, CARRY_TABS_MAX);

console.log(bad ? `theme-carry-model: ${bad} of ${n} failed` : `theme-carry-model: ${n} ok`);
process.exit(bad ? 1 : 0);
