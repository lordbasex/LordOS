// files_selection_test.mjs — apps/files/selmodel.js: what the arrows, Shift, Home, End and Shift + click select over the
// rows shown (GitHub #600). Run by tests/run_suites.sh.
import { indexRows, endsOf, selectTo, clickRange, stepIndex, columnRows, columnOf, typedIndex, heldSteps, topmost } from '../../apps/files/selmodel.js';
import { listEntries, columnEntries } from '../../apps/files/colview.js';

let bad = 0, n = 0;
const eq = (what, got, want) => {
  n++;
  const a = JSON.stringify(got), b = JSON.stringify(want);
  if (a !== b) { bad++; console.log(`✗ ${what}: ${a}, expected ${b}`); }
};
const f = (path, dir = false) => ({ path, name: path.split('/').pop(), dir });
const kids = { '/h/Soft': ['a', 'b', 'c'].map((x) => f(`/h/Soft/${x}`)), '/h': [f('/h/Docs', true), f('/h/Soft', true), f('/h/z')] };
const rows = listEntries(kids['/h'], new Set(['/h/Soft']), (e) => kids[e.path]);
const at = indexRows(rows);
const none = { selected: new Set(), anchor: null, lead: null };
const one = (p) => ({ selected: new Set([p]), anchor: p, lead: p });
const names = (s) => [...s.selected].map((p) => p.split('/').pop());
const move = (s, step, extend) => selectTo(rows, at, s, stepIndex(endsOf(at, s).lead, rows.length, step), extend);

eq('the rows', rows.map((e) => e.name), ['Docs', 'Soft', 'a', 'b', 'c', 'z']);
// the report: the first file of the unfolded folder, then Shift + ↓
let s = move(one('/h/Soft/a'), 1, true);
eq('Shift + ↓ inside an unfolded folder', names(s), ['a', 'b']);
s = move(s, 1, true);
eq('again', names(s), ['a', 'b', 'c']);
s = move(s, -1, true);
eq('Shift + ↑ takes the last one back', names(s), ['a', 'b']);
s = move(move(s, -1, true), -1, true);
eq('past the anchor it goes on the other way', names(s), ['Soft', 'a']);
eq('and the anchor stays', s.anchor, '/h/Soft/a');
eq('Shift + click on the last file of the folder', names(clickRange(rows, at, one('/h/Soft/a'), '/h/Soft/c')), ['a', 'b', 'c']);
eq('Shift + click upwards, out of the folder', names(clickRange(rows, at, one('/h/Soft/b'), '/h/Docs')), ['Docs', 'Soft', 'a', 'b']);
eq('Shift + click again goes from the same anchor', names(clickRange(rows, at, clickRange(rows, at, one('/h/Soft/b'), '/h/z'), '/h/Soft/a')), ['a', 'b']);
eq('↓ from inside goes to the next row', names(move(one('/h/Soft/c'), 1)), ['z']);
eq('↓ at the end stays', names(move(one('/h/z'), 1)), ['z']);
eq('nothing selected: the first row', names(move(none, 1)), ['Docs']);
eq('nothing selected and Shift: one row', names(move(none, 1, true)), ['Docs']);
eq('End, then Shift + Home from the anchor', names(move(move(none, 'end'), 'home', true)), rows.map((e) => e.name));

// an end that isn't there any more never selects something else
const gone = { selected: new Set(['/h/Soft/b']), anchor: '/h/gone', lead: '/h/gone' };
eq('an anchor that is gone: from the item still selected', names(move(gone, 1)), ['c']);
eq('Shift + click with it: the same', names(clickRange(rows, at, gone, '/h/z')), ['b', 'c', 'z']);
eq('nothing selected, an old anchor: only the item clicked', names(clickRange(rows, at, { ...none, anchor: '/h/Docs', lead: '/h/Docs' }, '/h/Soft/c')), ['c']);
eq('the folder folded again with its file selected: nothing is', endsOf(indexRows(kids['/h']), one('/h/Soft/a')), { anchor: -1, lead: -1 });
eq('an item taken out with Ctrl is no anchor', names(clickRange(rows, at, { selected: new Set(['/h/Soft/b']), anchor: '/h/Docs', lead: '/h/Docs' }, '/h/Soft/c')), ['b', 'c']);
eq('for every pair, exactly what is between', rows.every((a, i) => rows.every((b, j) => {
  const r = clickRange(rows, at, one(a.path), b.path);
  return JSON.stringify([...r.selected]) === JSON.stringify(rows.slice(Math.min(i, j), Math.max(i, j) + 1).map((e) => e.path)) && r.anchor === a.path && r.lead === b.path;
})), true);

// cards: a line up or down, each group on lines of its own
const down = (i, c, groups, k) => stepIndex(i, k, { rows: 1, cols: c, groups }), up = (i, c, groups, k) => stepIndex(i, k, { rows: -1, cols: c, groups });
eq('↓ goes one line down', down(1, 4, null, 10), 5);
eq('↓ to a shorter last line: its last card', down(7, 4, null, 10), 9);
eq('↓ on the last line stays', down(8, 4, null, 10), 8);
eq('↑ on the first line stays', up(2, 4, null, 10), 2);
eq('↓ into the next group, the same column', down(5, 4, [6, 5], 11), 7);
eq('↓ into a group with fewer cards', down(3, 4, [4, 2], 6), 5);
eq('↑ into the group above, its last line', up(7, 4, [6, 5], 11), 5);
eq('↑ into the group above, a full column', up(6, 4, [6, 5], 11), 4);
eq('a line of one is the list', [down(0, 1, [2, 2], 4), down(1, 1, [2, 2], 4), up(2, 1, [2, 2], 4)], [1, 2, 1]);

// the column view: the keys stay in the column they are in
const cpool = columnEntries('/h', ['/h/Soft', '/h/Soft/a'], (d) => kids[d]);
const cat = indexRows(cpool);
eq('the column of the selected file', columnRows(cpool, cat, one('/h/Soft/b')).map((e) => e.name), ['a', 'b', 'c']);
eq('nothing selected: the deepest column picked', columnRows(cpool, cat, none, ['/h/Soft', '/h/Soft/a']).map((e) => e.name), ['a', 'b', 'c']);
eq('nothing picked: the first one', columnRows(cpool, cat, none).map((e) => e.name), ['Docs', 'Soft', 'z']);
const col = columnOf(cpool, '/h/Soft/c');
eq('Shift + click from another column: only the item', names(clickRange(col, indexRows(col), one('/h/Docs'), '/h/Soft/c')), ['c']);
eq('Shift + click in one column', names(clickRange(col, indexRows(col), one('/h/Soft/a'), '/h/Soft/c')), ['a', 'b', 'c']);

eq('typing finds an item inside an unfolded folder', rows[typedIndex(rows, 'c')].path, '/h/Soft/c');
eq('typing something that isn\'t there', typedIndex(rows, 'q'), -1);
eq('a folder and what is in it is one item', topmost(['/h/Soft', '/h/Soft/a', '/h/Soft/b', '/h/z']), ['/h/Soft', '/h/z']);
eq('a name that only starts the same isn\'t inside', topmost(['/h/So', '/h/Soft/a']), ['/h/So', '/h/Soft/a']);
eq('a grandchild goes with the folder', topmost(['/h/Soft/x/y', '/h/Soft']), ['/h/Soft']);

// ---- an arrow held down (GitHub #484): its repeats go once a frame, together ----
{
  const frames = [], done = [];
  const held = heldSteps((p) => done.push([p.key, p.shift, p.lead, p.n]), (fn) => frames.push(fn));
  const frame = () => { for (const fn of frames.splice(0)) fn(); };
  for (let i = 0; i < 30; i++) held.add('ArrowDown', false, 'a');
  eq('30 repeats before a frame: nothing applied, one frame asked for', [done.length, frames.length], [0, 1]);
  frame();
  eq('at the frame: once, the 30 of them', done.splice(0), [['ArrowDown', false, 'a', 30]]);
  held.add('ArrowDown', false, 'b'); held.add('ArrowDown', false, 'b'); held.drop(); frame();
  eq('another key first: what was not drawn is not applied', done.splice(0), []);
  held.add('ArrowDown', false, 'b'); held.drop(); held.add('ArrowDown', false, 'b'); frame();
  eq('and the next hold starts again from one', done.splice(0), [['ArrowDown', false, 'b', 1]]);
  held.add('ArrowDown', false, 'b'); held.add('ArrowDown', true, 'b'); frame();
  eq('Shift pressed meanwhile: the last way counts', done.splice(0), [['ArrowDown', true, 'b', 1]]);
}

console.log(`files-selection: ${n} checks, ${bad} failures`);
process.exit(bad ? 1 : 0);
