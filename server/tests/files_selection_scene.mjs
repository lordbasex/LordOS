// files_selection_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself): what the keyboard and the mouse
// select in Files' four views, told by what Delete then sends to the Trash (GitHub #600: inside an unfolded folder Shift
// and the arrows took folders nobody had chosen). The stub's catalog is empty, so the texts are their keys.
// Prints "ok <name>" or "FAIL <name> <detail>".
import { fsCalls, resetDisk } from './files_selection_scene_lord.js';
import React from 'react';
import * as rt from '@lordos/runtime';
import { AppWindowContext } from '../../sdk/components.jsx';
import Files from '../../apps/files/index.jsx';

const { parents, texts, removed } = globalThis.__lordTest;
const h = React.createElement;
const wait = (ms) => new Promise((res) => setTimeout(res, ms));
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const SHIFT = 1, CTRL = 2;
const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const nodeOf = (label) => parents.get([...texts].filter(([id, s]) => s === label && inTree(id)).map(([id]) => id).pop());
const ev = globalThis.__lordEvent;
const key = async (name, flags = 0, char = '') => { globalThis.__lordKey(0, 1, name, char, name.toLowerCase(), flags); globalThis.__lordKey(0, 0, name, '', '', flags); await flush(); };
const mod = (flags) => { globalThis.__lordKey(0, flags ? 1 : 0, flags & CTRL ? 'Control' : 'Shift', '', '', flags); };
let clock = 0;
const click = async (name, flags = 0) => {
  const n = nodeOf(name);
  if (!n) { check(`${name} is on the screen`, false); return; }
  if (flags) mod(flags);
  clock += 40;                                                    // never a double click: each one elsewhere
  ev('down', n, 300 + clock, 200, 0); ev('up', n, 300 + clock, 200, 0);
  if (flags) mod(0);
  await flush();
};
let nth = 0, show = null;
const Root = () => { const [k, set] = React.useState(0); show = set;
  return k ? h(AppWindowContext.Provider, { key: k, value: { id: `files-${k}`, args: { path: '~', view: viewNow }, focused: true } }, h(Files)) : null; };
let viewNow = 'list';
rt.render(h(rt.View, { style: { width: 1100, height: 700 } }, h(Root)));
await flush();
// each case in a window of its own over the disk as it was
const open = async (view) => {
  resetDisk();
  viewNow = view;
  show(++nth);
  await flush(); await wait(60); await flush();
};
const deleted = async () => { fsCalls.length = 0; await key('Delete'); return fsCalls.map((c) => c.replace(/^trash /, '')).join(' '); };
const is = async (name, want) => { const got = await deleted(); check(name, got === want, `Delete took: ${got || 'nothing'}; expected: ${want}`); };
const unfoldSoft = async () => { await open('list'); await click('Soft'); await key('ArrowRight'); await wait(30); await flush(); };
const S = (...n) => n.map((x) => `Soft/${x}`).join(' ');

// ---- the list, inside an unfolded folder (the report) ----
await unfoldSoft();
check('the folder is unfolded', !!nodeOf('1one.txt') && !!nodeOf('4four.txt'));
await click('1one.txt'); await key('ArrowDown', SHIFT); await key('ArrowDown', SHIFT);
await is('list: Shift + ↓ twice takes the three files, no folder', S('1one.txt', '2two.txt', '3three.txt'));
await unfoldSoft();
await click('1one.txt'); await click('4four.txt', SHIFT);
await is('list: Shift + click on the last file takes the four', S('1one.txt', '2two.txt', '3three.txt', '4four.txt'));
await unfoldSoft();
await click('1one.txt'); await key('ArrowDown', SHIFT); await key('ArrowDown', SHIFT); await key('ArrowUp', SHIFT);
await is('list: Shift + ↑ takes the last one back', S('1one.txt', '2two.txt'));
await unfoldSoft();
await click('2two.txt'); await key('ArrowDown');
await is('list: ↓ goes to the next file', S('3three.txt'));
await unfoldSoft();
await click('4four.txt'); await key('ArrowDown');
await is('list: ↓ from the last file goes out to the next folder', 'Videos');
await unfoldSoft();
await click('3three.txt'); await key('ArrowUp');
await is('list: ↑ goes to the file before', S('2two.txt'));
await unfoldSoft();
await click('2two.txt'); await key('End', SHIFT);
await is('list: Shift + End goes to the last row', `${S('2two.txt', '3three.txt', '4four.txt')} Videos zeta.txt`);
await unfoldSoft();
await key('3', 0, '3'); await key('ArrowDown', SHIFT);
await is('list: a name typed finds a file inside, and Shift goes on from it', S('3three.txt', '4four.txt'));
await unfoldSoft();
await click('4four.txt'); await click('Docs', SHIFT);
await is('list: a range with a folder and what is in it is taken once', 'Docs Soft');
// folded again, what was selected inside isn't an end any more
await unfoldSoft();
await click('2two.txt'); await click('Soft', CTRL); await key('ArrowLeft');
check('the folder is folded again', !nodeOf('1one.txt'));
await key('ArrowUp', SHIFT);
await is('list: the folder folded with a file of it selected, Shift + ↑', 'Docs Soft');
// a click on one of several takes that one alone (it kept them all, so Delete took them all)
await unfoldSoft();
await click('1one.txt'); await click('4four.txt', SHIFT); await click('1one.txt');
await is('list: a click on one of the selected leaves only it', S('1one.txt'));
await unfoldSoft();
await click('1one.txt'); await click('3three.txt', CTRL); await click('4four.txt', CTRL); await click('3three.txt', CTRL);
await is('list: Ctrl puts in and takes out one by one', S('1one.txt', '4four.txt'));
// the copy of a range with a folder and its files: the folder once
await unfoldSoft();
await click('2two.txt', SHIFT); fsCalls.length = 0; await key('d', CTRL); await flush();
check('list: Duplicate copies the folder once, not its files again', fsCalls.join() === 'copy Soft', fsCalls.join());

// ---- the column view: the keys stay in the column ----
await open('columns');
await click('Soft'); await wait(30); await flush();
check('columns: the folder opens beside', !!nodeOf('2two.txt'));
await click('1one.txt'); await key('ArrowDown', SHIFT); await key('ArrowDown', SHIFT);
await is('columns: Shift + ↓ twice stays in the column', S('1one.txt', '2two.txt', '3three.txt'));
await open('columns');
await click('Soft'); await wait(30); await flush();
await click('2two.txt'); await key('ArrowDown');
await is('columns: ↓ goes to the next file of the column', S('3three.txt'));
await open('columns');
await click('Soft'); await wait(30); await flush();
await click('1one.txt'); await key('End');
await is('columns: End goes to the last of the column', S('4four.txt'));
await open('columns');
await click('Docs'); await key('ArrowDown'); await wait(250); await flush();
check('columns: ↓ onto a folder opens it beside, the one before closed', !!nodeOf('1one.txt') && !nodeOf('d1.txt'));
await is('columns: and selects it', 'Soft');

// ---- icons and gallery ----
for (const view of ['icons', 'gallery']) {
  await open(view);
  await key('Home'); await key('ArrowRight', SHIFT); await key('ArrowRight', SHIFT); await key('ArrowLeft', SHIFT);
  await is(`${view}: Shift + → → ←`, 'Docs Soft');
  await open(view);
  await key('End'); await key('Home', SHIFT); await key('ArrowRight', SHIFT);
  await is(`${view}: End, Shift + Home, Shift + →`, 'Soft Videos zeta.txt');
}
// ---- an arrow held down: its repeats arrive faster than the list is drawn (GitHub #484) ----
const hold = (n, flags = 0) => { for (let i = 0; i < n; i++) globalThis.__lordKey(0, 2, 'ArrowDown', '', 'arrowdown', flags); };
await unfoldSoft();
await click('1one.txt'); hold(2, SHIFT); await wait(60); await flush();
await is('↓ held with Shift: two repeats in one frame take two more', S('1one.txt', '2two.txt', '3three.txt'));
await unfoldSoft();
await click('1one.txt'); hold(3);
await is('Delete before the repeats are drawn takes what is seen selected', S('1one.txt'));
await unfoldSoft();
await click('1one.txt'); hold(3); await click('Docs'); await wait(60); await flush();
await is('a click before they are drawn: the item clicked', 'Docs');
await unfoldSoft();
await click('1one.txt'); hold(3);
{ const n = nodeOf('1one.txt'); ev('down', n, 300, 200, 2); ev('up', n, 300, 200, 2); }
await wait(60); await flush();
check('a right click before they are drawn: the menu is open', [...texts].some(([id, s]) => s === 'files.menu.rename' && inTree(id)));
await key('Escape'); await wait(60); await flush();
await is('and the selection doesn\'t move under it', S('1one.txt'));
await open('icons');
await click('Docs'); await click('Videos', SHIFT);
await is('icons: Shift + click', 'Docs Soft Videos');
process.exit(0);
