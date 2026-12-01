// mail_editor_table_scene.mjs — a scene of tests/textfield_menu_test.mjs (not run by itself): Mail's rich text editor
// (apps/mail/RichEditor.jsx) with a table and the ribbon's formats, driven through its handle, the keys and the mouse.
// The stub lord gives every node the box [0, 0, 1920, 1080] and every character 10 px, so with the editor's padding of
// 14 a table of three columns has cells 628 px wide. Prints "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import { RichEditor } from '../../apps/mail/RichEditor.jsx';
import { emptyDoc, docFromText, tablesOf, tableAt, cellRange, styleOf, OBJ } from '../../apps/mail/richdoc.js';

const { parents, texts } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 30)); for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const SHIFT = 1, CTRL = 2;
const key = async (name, chr = '', flags = 0) => { __lordKey(0, 1, name, chr, (chr || name).toLowerCase(), flags); __lordKey(0, 0, name, '', '', flags); await flush(); };
const type = async (s) => { for (const ch of s) await key(ch, ch); };
const sleep = (ms) => new Promise((res) => setTimeout(res, ms));

const colors = { text: '#111111', dim: '#888888', accent: '#0a6fd8', link: '#1a63d8', selection: '#0a6fd855', caret: '#0a6fd8', quoteBar: '#cccccc' };
let doc, api;
function Host({ first }) {
  const [d, setD] = React.useState(first);
  const ref = React.useRef(null);
  doc = d;
  api = ref;
  return h(rt.View, { style: { width: 1920, height: 1080 } }, h(RichEditor, { doc: d, onChange: setD, colors, apiRef: ref, autoFocus: true, spellCheck: false, imgs: { k1: { w: 100, h: 50 } } }));
}
let k0 = 0;
const show = async (first) => { rt.render(h(Host, { key: ++k0, first })); await flush(); await flush(); };
const grid = () => tablesOf(doc).map((t) => `${t.rows}x${t.cols}${t.header ? 'h' : ''}@${t.first}`).join(',');
const cell = (r, c) => { const t = tablesOf(doc)[0]; const [a, b] = cellRange(doc, t, r, c); return doc.text.slice(a, b); };
const st = () => api.current.state();
// a press at a point of the editor: every node has the same box, so the press goes to the editor's own area, the parent
// of the row of text that says `word`
const inTree = (id) => { for (let x = id; x; x = parents.get(x)) if (globalThis.__lordTest.removed.has(x)) return false; return true; };
const target = (word) => parents.get([...texts].filter(([id, x]) => inTree(id) && String(x) === word).pop()[0]);
const press = async (x, y, word) => { await sleep(450); const t = target(word); __lordEvent('down', t, x, y, 0); await flush(); __lordEvent('up', t, x, y, 0); await flush(); };

// ---- a table from the handle, then typed in ----
await show(emptyDoc());
check('insertTable(2, 3) is done', api.current.insertTable(2, 3) === true);
check('tableOp("header") right after it, in the same turn, works on the new table', api.current.tableOp('header') === true);
await flush();
check('the document has a 2 × 3 table with a header row', grid() === '2x3h@0', grid());
check('the caret is in its first cell', st().inTable && st().tableHeader && api.current.table()?.r === 0 && api.current.table()?.c === 0, JSON.stringify(api.current.table()));
check('a table inside a table is refused', api.current.insertTable(2, 2) === false);
await key('Z', 'Z', CTRL);
check('insertTable and the header made in one turn are one step to undo', grid() === '' && doc.text === '', `${grid()} ${JSON.stringify(doc.text)}`);
await key('Z', 'Z', CTRL | SHIFT);
check('and one to redo', grid() === '2x3h@0', grid());
await type('Ab');
check('typing goes into the first cell', cell(0, 0) === 'Ab' && grid() === '2x3h@0', cell(0, 0));
await key('Tab');
await type('B');
check('Tab goes to the next cell', cell(0, 1) === 'B', JSON.stringify(doc.text));
await key('Tab'); await key('Tab');
await type('c');
check('across the end of a row to the next one', cell(1, 0) === 'c', JSON.stringify(doc.text));
await key('Tab', '', SHIFT);
await type('X');
check('Shift+Tab goes back', cell(0, 2) === 'X', JSON.stringify(doc.text));
await key('Tab'); await key('Tab'); await key('Tab'); await key('Tab');
check('Tab in the last cell adds a row', grid() === '3x3h@0' && api.current.table()?.r === 2 && api.current.table()?.c === 0, `${grid()} ${JSON.stringify(api.current.table())}`);
await type('new');
check('and the caret is in its first cell', cell(2, 0) === 'new', JSON.stringify(doc.text));
await key('Enter');
check('Enter in the last row adds a row and stays in the column', grid() === '4x3h@0' && api.current.table()?.r === 3 && api.current.table()?.c === 0, grid());
check('no line break ever lands in a cell', doc.text.split('\n').length === 13, String(doc.text.split('\n').length));
// the edges of a cell
const before = doc.text;
await key('Backspace');
check('Backspace at the start of a cell deletes nothing', doc.text === before && grid() === '4x3h@0');
await key('Delete');
check('Delete at the end of a cell deletes nothing', doc.text === before && grid() === '4x3h@0');
await key('ArrowUp');
check('Arrow up goes to the cell above, in the same column', api.current.table()?.r === 2 && api.current.table()?.c === 0, JSON.stringify(api.current.table()));
await key('ArrowUp'); await key('ArrowUp');
check('and up again to the first row', api.current.table()?.r === 0 && api.current.table()?.c === 0, JSON.stringify(api.current.table()));
await key('ArrowDown');
check('Arrow down to the cell below', api.current.table()?.r === 1 && api.current.table()?.c === 0, JSON.stringify(api.current.table()));
await key('End'); await key('ArrowRight');
check('Arrow right at a cell\'s end goes to the next cell', api.current.table()?.r === 1 && api.current.table()?.c === 1, JSON.stringify(api.current.table()));
// the mouse: a press in the second column of the first row
await press(14 + 628 + 300, 14 + 12, 'Ab');
check('a press in a cell puts the caret in it', api.current.table()?.r === 0 && api.current.table()?.c === 1, JSON.stringify(api.current.table()));
await press(14 + 628 * 2 + 300, 14 + 12 + 40, 'Ab');
check('and in another row and column', api.current.table()?.r === 1 && api.current.table()?.c === 2, JSON.stringify(api.current.table()));
// operations from the handle
for (const [op, want] of [['colRight', '4x4h@0'], ['delCol', '4x3h@0'], ['rowAbove', '5x3h@0'], ['delRow', '4x3h@0'], ['header', '4x3@0'], ['header', '4x3h@0']]) {
  check(`tableOp("${op}")`, api.current.tableOp(op) === true); await flush();
  check(`… gives ${want}`, grid() === want && st().inTable, grid());
}
check('an unknown operation is refused', api.current.tableOp('merge') === false);
// everything selected and deleted: the cells are emptied, the grid stays; undo brings the text back
await key('A', 'A', CTRL);
await key('Delete');
check('Select All + Delete empties the cells and keeps the table', grid() === '4x3h@0' && doc.text.replace(/\n/g, '') === '', JSON.stringify(doc.text));
await key('Z', 'Z', CTRL);
check('undo brings the text back', cell(0, 0) === 'Ab' && cell(2, 0) === 'new', JSON.stringify(doc.text));
await key('A', 'A', CTRL);
await type('q');
check('typing over everything keeps the table too', grid() === '4x3h@0' && cell(0, 0) === 'q', JSON.stringify(doc.text));
await key('Z', 'Z', CTRL);
check('with the caret after the table there is nothing to operate on', api.current.tableOp('delTable') === false);
await key('Home', '', CTRL);
check('delTable removes it', api.current.tableOp('delTable') === true); await flush();
check('… and the caret is in plain text', grid() === '' && !st().inTable && !st().tableHeader, grid());

// ---- the formats ----
await show(docFromText('H2O is water'));
await key('A', 'A', CTRL);
api.current.toggle('sub'); await flush();
check('toggle("sub")', st().sub && !st().sup && styleOf(doc, 1).sub === true);
api.current.toggle('sup'); await flush();
check('toggle("sup") takes subscript off', st().sup && !st().sub && styleOf(doc, 1).sup === true && !styleOf(doc, 1).sub);
api.current.toggle('sup'); await flush();
check('and off again', !st().sup && !st().sub);
api.current.format({ z: 16 }); await flush();
check('format({ z: 16 })', st().z === 16);
api.current.grow(1); await flush();
check('grow(+1) → 18', st().z === 18, String(st().z));
api.current.grow(-1); api.current.grow(-1); await flush(); api.current.grow(-1); await flush();
check('grow(-1) steps down', st().z === 14 || st().z === 16, String(st().z));
api.current.lineSpacing(1.5); await flush();
check('lineSpacing(1.5)', st().ls === 1.5 && doc.paras[0].ls === 1.5);
api.current.lineSpacing(7); await flush();
check('a spacing that isn\'t one of ours is ignored', st().ls === 1.5);
api.current.lineSpacing(1); await flush();
check('lineSpacing(1) clears it', st().ls === 1 && doc.paras[0].ls === undefined);
api.current.direction('rtl'); await flush();
check('direction("rtl")', st().dir === 'rtl' && doc.paras[0].dir === 'rtl');
api.current.direction(null); await flush();
check('direction(null)', st().dir === null);
api.current.align('justify'); await flush();
check('align("justify")', st().al === 'justify');
// the format painter
api.current.format({ b: true, c: '#ff0000' }); await flush();
const style = api.current.copyFormat();
check('copyFormat() gives the character formats', style.b === true && style.c === '#ff0000' && style.z !== undefined && style.a === undefined, JSON.stringify(style));
await show(docFromText('plain text here'));
await key('A', 'A', CTRL);
api.current.applyFormat(style); await flush();
check('applyFormat(style) on a selection', styleOf(doc, 3).b === true && styleOf(doc, 3).c === '#ff0000' && !st().painter, JSON.stringify(styleOf(doc, 3)));
api.current.applyFormat({}); await flush();
check('an empty style clears what the source didn\'t have', styleOf(doc, 3).b === undefined && styleOf(doc, 3).c === undefined);
await key('End');
api.current.applyFormat(style); await flush();
check('with no selection the painter waits', st().painter === true);
api.current.applyFormat(null); await flush();
check('applyFormat(null) gives up', st().painter === false);
// a picture and its description
await show(emptyDoc());
api.current.insertImage('k1'); await flush();
check('no picture selected: no fmt.img', st().img === null && api.current.imageAlt('x') === false);
await key('A', 'A', CTRL);
check('one picture selected: fmt.img', st().img && st().img.key === 'k1' && st().img.alt === '', JSON.stringify(st().img));
check('imageAlt(text)', api.current.imageAlt('Sales chart') === true); await flush();
check('… is in the document and in fmt.img', doc.text === OBJ && styleOf(doc, 0).alt === 'Sales chart' && st().img.alt === 'Sales chart');
api.current.imageAlt(''); await flush();
check('an empty description clears it', styleOf(doc, 0).alt === undefined && styleOf(doc, 0).img === 'k1');
await key('End');
await type('w');
await press(14 + 50, 14 + 20, 'w');
check('a press on a picture selects it', st().img && st().img.key === 'k1', JSON.stringify(api.current.selRange()));

process.exit(0);
