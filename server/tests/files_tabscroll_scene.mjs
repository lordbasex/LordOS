// files_tabscroll_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself), GitHub #407 point 2: each tab of
// Files keeps where its list was scrolled to. Two tabs (Documents and Images) are scrolled to different spots; going
// from one to the other and back finds each where it was left; a tab that goes to another folder opens it at the top.
// Prints "ok <name>" or "FAIL <name> <detail>".
import { kids } from './files_tabscroll_scene_lord.js';
import React from 'react';
import * as rt from '@lordos/runtime';
import { AppWindowContext } from '../../sdk/components.jsx';
import Files from '../../apps/files/index.jsx';

const { styles, parents, texts, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 70)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const ev = globalThis.__lordEvent;

rt.render(h(rt.View, { style: { width: 1100, height: 700 } },
  h(AppWindowContext.Provider, { value: { id: 'files-1', args: {} } }, h(Files))));
await flush();

const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const textNode = (label) => [...texts].find(([id, s]) => s === label && inTree(id))?.[0];
const nodeOf = (label) => parents.get(textNode(label));
const allNodes = (label) => [...texts].filter(([id, s]) => s === label && inTree(id)).map(([id]) => parents.get(id));
// the scrolled box of the files' view: the translateY ancestor of a file's name
const shiftOf = (label) => { for (let n = textNode(label); n; n = parents.get(n)) if ('translateY' in (styles.get(n) || {})) return -styles.get(n).translateY || 0; return null; };
const click = async (n, b = 0) => { ev('down', n, 40, 100, b); ev('up', n, 40, 100, b); await flush(); };
const wheel = async (label, notches) => { ev('wheel', nodeOf(label), 500, 300, -notches); await flush(); };

// a tab for Documents and one for Images (right click on the sidebar item → Open in New Tab)
const openTab = async (place) => {
  await click(nodeOf(place), 2);
  const item = allNodes('files.menu.openTab').pop();
  await click(item);
};
await openTab('files.place.documents');
check('Documents opens in a new tab', !!textNode('file000.txt'), JSON.stringify([...texts.values()].slice(-10)));
await wheel('file000.txt', 10);
const docsAt = shiftOf('file000.txt');
check('Documents scrolls', docsAt > 0, String(docsAt));
await openTab('files.place.pictures');
check('Images opens at the top', shiftOf('file000.txt') === 0, String(shiftOf('file000.txt')));
await wheel('file000.txt', 4);
const picsAt = shiftOf('file000.txt');
check('Images scrolls to its own spot', picsAt > 0 && picsAt !== docsAt, `${picsAt} vs ${docsAt}`);

// the tab strip: Home, Documents, Images; back to Documents
const tabLabel = (label) => allNodes(label).find((n) => n && inTree(n));
const tabs = () => [...texts].filter(([id, s]) => inTree(id) && /^files\.place\.(documents|pictures)$/.test(s)).map(([id, s]) => [parents.get(id), s]);
const tabOf = (label) => { const all = tabs().filter(([, s]) => s === label).map(([n]) => n); return all[all.length - 1]; };
await click(tabOf('files.place.documents'));
check('back to Documents: where it was left', shiftOf('file000.txt') === docsAt, `${shiftOf('file000.txt')} want ${docsAt}`);
await click(tabOf('files.place.pictures'));
check('back to Images: where it was left', shiftOf('file000.txt') === picsAt, `${shiftOf('file000.txt')} want ${picsAt}`);
// a tab that goes to another folder opens it at the top
await click(nodeOf('files.place.documents'));
check('Images tab going to Documents opens it at the top', shiftOf('file000.txt') === 0, String(shiftOf('file000.txt')));
void tabLabel; void kids;
process.exit(0);
