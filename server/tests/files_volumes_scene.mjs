// files_volumes_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself): Files looks at the disks every 4 s
// (apps/files/index.jsx, sidebarmodel.js sameVolumes). A write anywhere on the computer moves their free bytes: Files
// must not draw one node for it (it drew its whole window at every look, found by tests/idle_rerender_headless.sh while
// a build was writing to the disk). A disk that comes or goes still shows in the sidebar at the next look.
// Prints "ok <name>" or "FAIL <name> <detail>".
import './files_volumes_scene_lord.js';
import React from 'react';
import * as rt from '@lordos/runtime';
import { AppWindowContext } from '../../sdk/components.jsx';
import Files from '../../apps/files/index.jsx';

const { parents, texts, removed } = globalThis.__lordTest;
const h = React.createElement;
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const wait = (ms) => new Promise((res) => setTimeout(res, ms));
const ops = () => globalThis.__lordReactOps();
const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const shows = (label) => [...texts].some(([id, s]) => s === label && inTree(id));

let looks = 0, freeBytes = 1e11;                         // 93 GB
// the status bar's text
const freeText = () => [...texts].filter(([id, s]) => /\bGB\b/.test(s) && inTree(id)).map(([, s]) => s).join('|');
let disks = [{ path: '/mnt/data', name: 'Data disk', fs: 'ext4', total: 1e12, free: 5e11 }];
const fsApi = globalThis.lord.fs;
globalThis.lord.fs = new Proxy({}, { get: (o, k) => (k === 'volumes' ? () => { looks++; return disks.map((v) => ({ ...v })); } : k === 'free' ? () => ({ free: freeBytes, total: 2e11 }) : fsApi[k]) });

rt.render(h(rt.View, { style: { width: 1100, height: 700 } },
  h(AppWindowContext.Provider, { value: { id: 'files-volumes', args: {} } }, h(Files))));
await wait(1500);
check('the disk is in the sidebar', shows('Data disk'));

// each look finds other free bytes; two looks at least
const looks0 = looks, ops0 = ops();
const busy = setInterval(() => { disks = disks.map((v) => ({ ...v, free: v.free - 4096 })); }, 200);
await wait(8600);
clearInterval(busy);
check('it looked at the disks at least twice meanwhile', looks - looks0 >= 2, String(looks - looks0));
check('a disk being written to draws nothing again (not one node)', ops() === ops0, `${ops() - ops0} nodes`);

// the status bar's free space: writes that don't change its rounded text draw nothing (above); one that does is shown at
// the next look, though nothing happened in the folder on screen (a download into another one)
check('the free space is shown', /\b93 GB\b/.test(freeText()), JSON.stringify(freeText()));
const text0 = freeText(), ops1 = ops();
freeBytes -= 4096;
await wait(4300);
check('a few bytes less: the same text, nothing drawn', freeText() === text0 && ops() === ops1, `${ops() - ops1} nodes, ${freeText()}`);
freeBytes -= 20 * 1024 ** 3;
await wait(4300);
check('20 GB less: the status bar says so', freeText() !== text0 && /73 GB/.test(freeText()), `${text0} → ${freeText()}`);

disks = [...disks, { path: '/mnt/usb', name: 'USB stick', fs: 'vfat', total: 1e10, free: 1e9 }];
await wait(4300);
check('a disk that comes shows at the next look', shows('USB stick') && shows('Data disk'));
disks = disks.slice(0, 1);
await wait(4300);
check('and one that goes leaves', !shows('USB stick') && shows('Data disk'));
process.exit(0);
