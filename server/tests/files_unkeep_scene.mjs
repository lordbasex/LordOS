// files_unkeep_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself): a Cloud folder no longer kept (GitHub
// #598): Files says that its copies are still here and offers to free them, only by a click on it; Enter and "Not Now"
// leave them; what was skipped is said; nothing is offered when nothing stops being kept.
// The stub's catalog is empty, so the texts are their keys. Prints "ok <name>" or "FAIL <name> <detail>".
import { resetDisk } from './files_selection_scene_lord.js';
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
const shown = (part) => [...texts].some(([id, s]) => String(s).includes(part) && inTree(id));
const ev = globalThis.__lordEvent;
const click = async (name, button = 0) => { const n = nodeOf(name); if (!n) { check(`${name} is on the screen`, false); return; } ev('down', n, 300, 200, button); ev('up', n, 300, 200, button); await settle(); };
const key = async (name) => { globalThis.__lordKey(0, 1, name, '', name.toLowerCase(), 0); globalThis.__lordKey(0, 0, name, '', '', 0); await settle(); };

const HOME = '/home/test';
const calls = [];
let kept = [], answer = { freed: 0, skipped: [] };
globalThis.lord.cloud = { available: () => true, state: () => null, websiteUrl: () => null, links: () => [], browse: () => {}, refreshAbout: () => true,
  status: (paths) => Object.fromEntries(paths.map((p) => [p, { st: moving || (kept.some((k) => p === k || p.startsWith(`${k}/`)) ? 'kept' : 'cloud') }])),
  unkeep: (p) => { calls.push(`unkeep ${p.map((x) => x.slice(HOME.length + 1)).join()}`); kept = kept.filter((k) => !p.includes(k)); push(); return true; },
  keep: (p) => { calls.push(`keep ${p.map((x) => x.slice(HOME.length + 1)).join()}`); return true; },
  free: (p) => { calls.push(`free ${p.map((x) => x.slice(HOME.length + 1)).join()}`); return answer; } };
let sizes = [], moving = null;
const push = () => cloudState.set((s) => ({ ...s, available: true, accounts: [{ id: 'c1', name: 'Home', kind: 'webdav', mount: HOME, mounted: true, state: 'ok', kept, keptSizes: sizes, listed: 1 }] }));

let show = null;
const Root = () => { const [k, set] = React.useState(0); show = set; return k ? h(AppWindowContext.Provider, { key: k, value: { id: `files-${k}`, args: { path: '~', view: 'list' }, focused: true } }, h(Files)) : null; };
rt.render(h(rt.View, { style: { width: 1100, height: 700 } }, h(Root)));
await settle();
let nth = 0;
const open = async (k, s) => { resetDisk(); kept = k; sizes = s; calls.length = 0; push(); show(++nth); await settle(); };
const stopKeeping = async (name) => { await click(name); await click(name, 2); await click('cloud.keep'); };

await open([`${HOME}/Soft`], [5000000]);
await stopKeeping('Soft');
check('it is no longer kept, and nothing was freed', calls.join() === 'unkeep Soft', calls.join());
check('the offer says so', shown('cloud.unkept.title') && shown('cloud.freeUpHint'));
await key('Enter');
check('Enter leaves the copies', calls.join() === 'unkeep Soft' && !shown('cloud.unkept.title'), calls.join());

await open([`${HOME}/Soft`], [5000000]);
await stopKeeping('Soft');
await click('cloud.unkept.notNow');
check('Not Now leaves them', calls.join() === 'unkeep Soft' && !shown('cloud.unkept.title'), calls.join());

await open([`${HOME}/Soft`], [5000000]);
answer = { freed: 4000000, skipped: [{ path: `${HOME}/Soft/1one.txt`, reason: 'pending' }] };
await stopKeeping('Soft');
await click('cloud.freeUp');
check('Free Up Space frees that folder only', calls.join('; ') === 'unkeep Soft; free Soft', calls.join('; '));
check('and says what it had to leave', shown('cloud.freedSkipped'));

await open([`${HOME}/Soft`], [0]);
await stopKeeping('Soft');
check('nothing of it here: nothing is offered', calls.join() === 'unkeep Soft' && !shown('cloud.unkept.title'), calls.join());

// kept through a folder above it: said, and that folder is no longer kept only by a click
await open([HOME], [9]);
await stopKeeping('Soft');
check('kept through the account: it says so, and nothing is freed or offered yet', shown('cloud.keptWith.title') && !shown('cloud.unkept.title') && !calls.some((c) => c.startsWith('free')), calls.join('; '));
await key('Enter');
check('Enter leaves it kept', !shown('cloud.keptWith.title') && kept.join() === HOME, kept.join());
await stopKeeping('Soft');
await click('cloud.stopKeeping');
check('Stop Keeping lets go of the folder above, then offers its space', kept.length === 0 && shown('cloud.unkept.title') && !calls.some((c) => c.startsWith('free')), calls.join('; '));

// something in the kept folder goes up: it is still kept, so the same click lets go of it (it asked to keep it again)
await open([`${HOME}/Soft`], [5000000]);
moving = 'up';
push(); await settle(700);
await stopKeeping('Soft');
check('kept while something in it goes up: the click stops keeping it', calls.join() === 'unkeep Soft' && shown('cloud.unkept.title'), calls.join());
moving = null;
process.exit(0);
