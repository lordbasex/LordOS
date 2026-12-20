// files_split_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself): Files' split view (apps/files/splitmodel.js,
// splitpane.jsx). F3 opens a second pane at the same place; Tab makes the other pane the active one (its strip marked,
// each pane keeping its own place); a double click in the active pane opens a folder there only; F5 and F6 copy and move
// the selection into the other pane's folder through the copy engine; a press on an item of the other pane makes that
// pane active with the item selected; F3 again closes it. The stub's catalog is empty, so the texts are their keys.
// Prints "ok <name>" or "FAIL <name> <detail>".
import { fsCalls } from './files_split_scene_lord.js';
import React from 'react';
import * as rt from '@lordos/runtime';
import { AppWindowContext } from '../../sdk/components.jsx';
import Files from '../../apps/files/index.jsx';

const { styles, parents, texts, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 20)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const H = '/home/test';

rt.render(h(rt.View, { style: { width: 1100, height: 700 } },
  h(AppWindowContext.Provider, { value: { id: 'files-split', args: {}, focused: true } }, h(Files))));
await flush();

const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const textNodes = (label) => [...texts].filter(([id, s]) => s === label && inTree(id)).map(([id]) => parents.get(id));
const count = (label) => textNodes(label).length;
const ev = globalThis.__lordEvent;
const key = async (name, flags = 0) => { globalThis.__lordKey(0, 1, name, '', name.toLowerCase(), flags); globalThis.__lordKey(0, 0, name, '', '', flags); await flush(); };
const press = async (n) => { ev('down', n, 10, 10, 0); ev('up', n, 10, 10, 0); await flush(); };
// the strips over the panes: their titles, the active one bold
const strips = () => [...styles].filter(([id, s]) => inTree(id) && s.height === 24 && s.borderBottomWidth === 2).map(([id]) => id);
const stripTitle = (id) => { const t = [...parents].find(([c, p]) => p === id && texts.has([...parents].find(([cc, pp]) => pp === c)?.[0]))?.[0]; const raw = [...parents].find(([c, p]) => p === t)?.[0]; return { text: texts.get(raw), bold: styles.get(t)?.fontWeight === 600 }; };
// sorted by title: the stub keeps no order among siblings, so which pane is drawn first is splitmodel.js paneOrder's test
const stripState = () => strips().map(stripTitle).sort((a, b) => a.text.localeCompare(b.text));
const boldOf = (text) => stripState().filter((s) => s.text === text).map((s) => s.bold);

check('one pane at first', strips().length === 0 && count('notes.txt') === 1);
await key('F3');
check('F3 opens a second pane at the same place', strips().length === 2 && count('notes.txt') === 2, JSON.stringify(stripState()));
check('one pane is the active one', JSON.stringify(boldOf('files.place.home').sort()) === '[false,true]', JSON.stringify(stripState()));

// Tab: the second pane becomes the active one
await key('Tab');
check('Tab keeps one pane active', JSON.stringify(boldOf('files.place.home').sort()) === '[false,true]', JSON.stringify(stripState()));

// a double click on Dest in the active pane opens it there only
{
  const dest = textNodes('Dest');
  // the active pane's Dest: the other pane's list is drawn in a node made after the active pane's
  const n = dest[0];
  ev('down', n, 500, 100, 0); ev('up', n, 500, 100, 0); ev('down', n, 500, 100, 0); ev('up', n, 500, 100, 0);
  await flush();
}
check('the active pane went into Dest, the other stayed at Home', count('inside.txt') === 1 && count('notes.txt') === 1, JSON.stringify(stripState()));
check('the strips say where each pane is', JSON.stringify(stripState()) === JSON.stringify([{ text: 'Dest', bold: true }, { text: 'files.place.home', bold: false }]), JSON.stringify(stripState()));

// back to the Home pane with Tab, notes.txt selected, F5 copies it into Dest, F6 moves it
await key('Tab');
check('Tab goes back to the Home pane', JSON.stringify(boldOf('files.place.home')) === '[true]' && JSON.stringify(boldOf('Dest')) === '[false]', JSON.stringify(stripState()));
await press(textNodes('notes.txt')[0]);
await key('F5');
check('F5 copies the selection into the other pane\'s folder', JSON.stringify(fsCalls) === JSON.stringify([`copy ${H}/notes.txt ${H}/Dest/notes.txt`]), JSON.stringify(fsCalls));
fsCalls.length = 0;
await key('F6');
check('F6 moves it', JSON.stringify(fsCalls) === JSON.stringify([`move ${H}/notes.txt ${H}/Dest/notes.txt`]), JSON.stringify(fsCalls));

// a press on an item of the other pane makes that pane active, with the item selected (F5 then copies it to Home)
fsCalls.length = 0;
ev('down', textNodes('inside.txt')[0], 700, 100, 0); ev('up', textNodes('inside.txt')[0], 700, 100, 0);
await flush();
check('a press in the other pane makes it active', JSON.stringify(boldOf('Dest')) === '[true]' && JSON.stringify(boldOf('files.place.home')) === '[false]', JSON.stringify(stripState()));
await key('F5');
check('the pressed item is selected there', JSON.stringify(fsCalls) === JSON.stringify([`copy ${H}/Dest/inside.txt ${H}/inside.txt`]), JSON.stringify(fsCalls));

// a right click on an item of the other pane (Home) makes it active and opens that item's menu
ev('down', textNodes('photo.png')[0], 300, 100, 2); ev('up', textNodes('photo.png')[0], 300, 100, 2);
await flush();
check('a right click in the other pane makes it active', JSON.stringify(boldOf('files.place.home')) === '[true]', JSON.stringify(stripState()));
check('and opens the item menu there', count('files.menu.getInfo') > 0 && count('files.split.copy') > 0, '');
await key('Escape');
await key('Tab');

// F3 closes the split: the active pane (Dest) stays
await key('F3');
check('F3 again closes it, the active pane stays', strips().length === 0 && count('inside.txt') === 1 && count('notes.txt') === 0, JSON.stringify(stripState()));
// without a split, F5 does nothing
fsCalls.length = 0;
await key('F5');
check('one pane: F5 does nothing', fsCalls.length === 0, JSON.stringify(fsCalls));
process.exit(0);
