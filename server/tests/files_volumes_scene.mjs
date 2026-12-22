// files_volumes_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself): Files looks at the disks every 4 s
// (apps/files/index.jsx, sidebarmodel.js sameVolumes). A write anywhere on the computer moves their free bytes: Files
// must not draw one node for it (it drew its whole window at every look, found by tests/idle_rerender_headless.sh while
// a build was writing to the disk). A disk that comes or goes still shows in the sidebar at the next look.
// Prints "ok <name>" or "FAIL <name> <detail>".
import './files_sidebar_scene_lord.js';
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

let looks = 0;
let disks = [{ path: '/mnt/data', name: 'Data disk', fs: 'ext4', total: 1e12, free: 5e11 }];
const fsApi = globalThis.lord.fs;
globalThis.lord.fs = new Proxy({}, { get: (o, k) => (k === 'volumes' ? () => { looks++; return disks.map((v) => ({ ...v })); } : fsApi[k]) });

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

disks = [...disks, { path: '/mnt/usb', name: 'USB stick', fs: 'vfat', total: 1e10, free: 1e9 }];
await wait(4300);
check('a disk that comes shows at the next look', shows('USB stick') && shows('Data disk'));
disks = disks.slice(0, 1);
await wait(4300);
check('and one that goes leaves', !shows('USB stick') && shows('Data disk'));
process.exit(0);
