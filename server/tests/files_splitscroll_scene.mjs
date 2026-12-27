// files_splitscroll_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself), GitHub #407 point 2 with the
// split view (#506): each pane keeps where its list was scrolled to. F3 opens the other pane where the active one is
// scrolled to; with Documents in one pane and Images in the other, each scrolled to its own spot, Tab (the panes swap)
// and Tab again find both lists where they were left; F3 closes the split and opens it again from the active pane's
// spot. Prints "ok <name>" or "FAIL <name> <detail>".
import { kids } from './files_tabscroll_scene_lord.js';
import React from 'react';
import * as rt from '@lordos/runtime';
import { AppWindowContext } from '../../sdk/components.jsx';
import Files from '../../apps/files/index.jsx';

const { styles, parents, texts, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 70)); };
// a list goes to its spot in passes of its own after it is drawn: up to 5 s for that on a busy computer; one that never gets
// there still fails
const placed = async (want) => { for (let i = 0; i < 70 && JSON.stringify(shifts()) !== want; i++) await flush(); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const ev = globalThis.__lordEvent;

rt.render(h(rt.View, { style: { width: 1100, height: 700 } },
  h(AppWindowContext.Provider, { value: { id: 'files-splitscroll', args: {}, focused: true } }, h(Files))));
await flush();

const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const textNodes = (label) => [...texts].filter(([id, s]) => s === label && inTree(id)).map(([id]) => id);
// the scrolled box of a view: the translateY ancestor of a file's name
const shiftAt = (textId) => { for (let n = textId; n; n = parents.get(n)) if ('translateY' in (styles.get(n) || {})) return -styles.get(n).translateY || 0; return null; };
// both panes show file000.txt (Documents and Images hold the same names): their offsets, sorted
const shifts = () => textNodes('file000.txt').map(shiftAt).sort((a, b) => a - b);
const click = async (n, b = 0) => { ev('down', n, 40, 100, b); ev('up', n, 40, 100, b); await flush(); };
const key = async (name) => { globalThis.__lordKey(0, 1, name, '', name.toLowerCase(), 0); globalThis.__lordKey(0, 0, name, '', '', 0); await flush(); };
const wheelAt = async (textId, notches) => { ev('wheel', parents.get(textId), 500, 300, -notches); await flush(); };
const sideItem = (label) => parents.get(textNodes(label)[0]);

await click(sideItem('files.place.documents'));
await wheelAt(textNodes('file000.txt')[0], 10);
const docsAt = shifts()[0];
check('Documents scrolls', textNodes('file000.txt').length === 1 && docsAt > 0, JSON.stringify(shifts()));

await key('F3');
await placed(JSON.stringify([docsAt, docsAt]));
check('F3: the other pane opens where the active one is', JSON.stringify(shifts()) === JSON.stringify([docsAt, docsAt]), JSON.stringify(shifts()));

// the active pane goes to Images (the other pane stays in Documents) and is scrolled to its own spot
await click(sideItem('files.place.pictures'));
check('the active pane opens Images at the top', JSON.stringify(shifts()) === JSON.stringify([0, docsAt]), JSON.stringify(shifts()));
await wheelAt(textNodes('file000.txt').find((id) => shiftAt(id) === 0), 4);
const picsAt = shifts().find((y) => y !== docsAt);
check('Images scrolls to its own spot', picsAt > 0 && picsAt !== docsAt && shifts().includes(docsAt), JSON.stringify(shifts()));
const both = JSON.stringify([docsAt, picsAt].sort((a, b) => a - b));

await key('Tab');
check('Tab: both lists stay where they were left', JSON.stringify(shifts()) === both, `${JSON.stringify(shifts())} want ${both}`);
await key('Tab');
check('Tab again: still where they were left', JSON.stringify(shifts()) === both, `${JSON.stringify(shifts())} want ${both}`);

// F3 closes the split (the active pane, Images, stays where it was) and F3 opens it again from there
await key('F3');
await placed(JSON.stringify([picsAt]));
check('F3 closes it, the active list stays put', JSON.stringify(shifts()) === JSON.stringify([picsAt]), JSON.stringify(shifts()));
await key('F3');
await placed(JSON.stringify([picsAt, picsAt]));
check('F3 again: the new other pane opens at the active one\'s spot', JSON.stringify(shifts()) === JSON.stringify([picsAt, picsAt]), JSON.stringify(shifts()));
void kids;
process.exit(0);
