// files_refresh_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself): Files' Refresh (GitHub #602): the button
// next to New Folder, Ctrl+R and F5 list the shown folder and the unfolded ones again, the selection stays, and a Cloud
// account's folder is asked of the provider first and listed when it answered, once however many times it is pressed.
// The stub's catalog is empty, so the texts are their keys. Prints "ok <name>" or "FAIL <name> <detail>".
import { fsCalls, resetDisk, addFile, listed } from './files_selection_scene_lord.js';
import React from 'react';
import * as rt from '@lordos/runtime';
import { AppWindowContext } from '../../sdk/components.jsx';
import { cloudState } from '../../sdk/cloud.js';
import Files from '../../apps/files/index.jsx';

const { parents, texts, removed } = globalThis.__lordTest;
const h = React.createElement;
const wait = (ms) => new Promise((res) => setTimeout(res, ms));
const settle = async (ms = 60) => { for (let k = 0; k < 2; k++) { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); await wait(ms); } };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const nodeOf = (label) => parents.get([...texts].filter(([id, s]) => s === label && inTree(id)).map(([id]) => id).pop());
const ev = globalThis.__lordEvent;
const key = async (name, flags = 0, char = '') => { globalThis.__lordKey(0, 1, name, char, name.toLowerCase(), flags); globalThis.__lordKey(0, 0, name, '', '', flags); await settle(); };
const click = async (name) => { const n = nodeOf(name); if (!n) { check(`${name} is on the screen`, false); return; } ev('down', n, 300, 200, 0); ev('up', n, 300, 200, 0); await settle(); };
const CTRL = 2, HOME = '/home/test', MOUNT = `${HOME}/Docs`;      // (the made-up account's mount is a folder of the scene's disk)
const browsed = [];
globalThis.lord.cloud = { available: () => true, state: () => null, status: () => ({}), browse: (p, force) => { if (force) browsed.push(p); }, refreshAbout: () => true };
const account = (n) => ({ id: 'c1', name: 'Work', kind: 'webdav', mount: MOUNT, mounted: true, state: 'ok', kept: [], listed: n });
const setAcc = (n) => cloudState.set((s) => ({ ...s, available: true, accounts: [account(n)] }));

let show = null, args = null;
const Root = () => { const [k, set] = React.useState(0); show = set; return k ? h(AppWindowContext.Provider, { key: k, value: { id: `files-${k}`, args, focused: true } }, h(Files)) : null; };
rt.render(h(rt.View, { style: { width: 1100, height: 700 } }, h(Root)));
await settle();
let nth = 0;
const open = async (path) => { resetDisk(); args = { path, view: 'list' }; show(++nth); await settle(); };

await open(HOME);
await click('Soft'); await key('ArrowRight'); await click('2two.txt');
addFile(`${HOME}/new.txt`); addFile(`${HOME}/Soft/new-inside.txt`);
check('something added from outside isn\'t shown by itself here', !nodeOf('new.txt'));
listed();
check('the button is next to New Folder', !!nodeOf('↻'));
await click('↻');
const l = listed();
check('the button lists the shown folder and the unfolded one again', l.includes(HOME) && l.includes(`${HOME}/Soft`), l.join());
check('and what was added shows', !!nodeOf('new.txt') && !!nodeOf('new-inside.txt'));
fsCalls.length = 0; await key('Delete');
check('the selection stayed', fsCalls.join() === 'trash Soft/2two.txt', fsCalls.join());
for (const [name, press] of [['Ctrl+R', () => key('r', CTRL, 'r')], ['F5', () => key('F5')]]) {
  addFile(`${HOME}/by-${name}.txt`);
  await press();
  check(`${name} does the same`, !!nodeOf(`by-${name}.txt`));
}

setAcc(3);
await open(MOUNT);
browsed.length = 0;
addFile(`${MOUNT}/remote.txt`);
await click('↻'); await key('F5'); await key('r', CTRL, 'r');
check('cloud: the provider is asked once, however many times it is pressed', browsed.join() === MOUNT, browsed.join());
check('cloud: nothing new until it answers', !nodeOf('remote.txt'));
await wait(250);
check('cloud: meanwhile the button shows it is working', !nodeOf('↻'));
setAcc(4); await settle();
check('cloud: listed again when it did', !!nodeOf('remote.txt'));
check('cloud: and the button is back', !!nodeOf('↻'));
await click('↻');
check('cloud: another press asks again', browsed.length === 2, browsed.join());
process.exit(0);
