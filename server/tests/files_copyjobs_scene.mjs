// files_copyjobs_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself), 2026-12-24: Files' drag moves on the same
// disk and copies onto another one, with the + by the pointer telling which, also when ⌥ or Shift changes with the pointer
// still, and Undo takes each back; the bar of a copy says how much is written and answers its ✕ at once, once; what failed
// stays on screen until the person puts it away. The stub's catalog is empty, so the texts are their keys.
import { fsCalls, disk, trash, jobs, hold } from './files_copyjobs_scene_lord.js';
import React from 'react';
import * as rt from '@lordos/runtime';
import { AppWindowContext } from '../../sdk/components.jsx';
import Files from '../../apps/files/index.jsx';
import { windows } from '../../sdk/windows.js';
import { jobErrors } from '../../sdk/fileops.js';

const { parents, texts, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); };
const settle = async () => { await flush(); await new Promise((res) => setTimeout(res, 300)); await flush(); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const H = '/home/test';

rt.render(h(rt.View, { style: { width: 1100, height: 700 } },
  h(AppWindowContext.Provider, { value: { id: 'files-1', args: {}, focused: true } }, h(Files))));
await flush();
await new Promise((res) => setTimeout(res, 80));
await flush();

const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const nodeOf = (label) => parents.get([...texts].find(([id, s]) => s === label && inTree(id))?.[0]);
const shownWith = (part) => [...texts].some(([id, s]) => typeof s === 'string' && s.includes(part) && inTree(id));
const ev = globalThis.__lordEvent;
// flags: 1 Shift, 2 Ctrl (runtime/keymap.js nativeKey); the last key's flags are the pointer's modifiers too
const key = async (name, flags = 0, base = name.toLowerCase()) => {
  globalThis.__lordKey(0, 1, name, flags & 2 ? '' : name, base, flags); globalThis.__lordKey(0, 0, name, '', '', flags);
  globalThis.__lordKey(0, 0, 'Control', '', '', 0); await settle();     // the modifiers let go, as a person does
};
const select = async (name) => { const n = nodeOf(name); ev('down', n, 300, 200, 0); ev('up', n, 300, 200, 0); await settle(); };
const drag = async (name, onto) => {
  const a = nodeOf(name), b = nodeOf(onto);
  ev('down', a, 300, 200, 0); await flush();
  ev('move', a, 320, 220, 0); await flush();
  ev('move', b, 400, 300, 0); await flush();
  ev('up', b, 400, 300, 0); await settle();
};


const pluses = () => [...texts].filter(([id, s]) => s === '+' && inTree(id)).length;
const before = pluses();                    // the window's own (a new tab)
const plus = () => pluses() > before;
const mod = async (name, down, flags) => { globalThis.__lordKey(0, down ? 1 : 0, name, '', '', flags); await flush(); };
// press on name, over onto; during(): with the pointer there; then the release
const dragOver = async (name, onto, during) => {
  const a = nodeOf(name), b = nodeOf(onto);
  ev('down', a, 300, 200, 0); await flush();
  ev('move', a, 320, 220, 0); await flush();
  ev('move', b, 400, 300, 0); await flush();
  if (during) await during();
  ev('up', nodeOf(onto), 400, 300, 0); await settle();
};
const did = () => { const s = fsCalls.join(' | '); fsCalls.length = 0; return s; };

let seen = [];
await dragOver('a.txt', 'Dest', async () => { seen = [plus()]; await mod('Alt', true, 4); seen.push(plus()); await mod('Alt', false, 0); seen.push(plus()); });
check('same disk: no +, a + while the copy key is held', seen.join() === 'false,true,false', seen.join());
check('same disk: it moved', did() === `move ${H}/a.txt ${H}/Dest/a.txt`);
await key('z', 2); did();
await dragOver('a.txt', 'Stick', async () => { seen = [plus()]; await mod('Shift', true, 1); seen.push(plus()); await mod('Shift', false, 0); seen.push(plus()); });
check('another disk: a +, none while Shift is held', seen.join() === 'true,false,true', seen.join());
check('another disk: it was copied', did() === `copy ${H}/a.txt ${H}/Stick/a.txt` && disk.has(`${H}/a.txt`));
await key('z', 2);
check('Undo of the copy: to the Trash, the original stays', did() === `trash ${H}/Stick/a.txt` && disk.has(`${H}/a.txt`));
await dragOver('a.txt', 'Stick', () => mod('Shift', true, 1));
check('Shift moves to another disk', did() === `move ${H}/a.txt ${H}/Stick/a.txt`);
await mod('Shift', false, 0);

// the bar
hold.on = true;
await dragOver('b.txt', 'Stick');
did();
const tick = async () => { await new Promise((res) => setTimeout(res, 300)); await flush(); };
Object.assign(jobs[0], { bytes: 25 * 1048576, total: 100 * 1048576 });
await tick();
check('the bar says how much is written', shownWith('files.job.copying') && shownWith('files.job.progress'));
const cross = () => [...texts].filter(([id, s]) => s === '✕' && inTree(id)).map(([id]) => parents.get(id)).pop();
const x = cross();
ev('down', x, 5, 5, 0); ev('up', x, 5, 5, 0); await flush();
check('✕: Cancelling at once', shownWith('files.job.cancelling') && !shownWith('files.job.copying'));
{ const c = did(); check('✕: asked for once', /^cancel \d+$/.test(c), c); }
ev('down', x, 5, 5, 0); ev('up', x, 5, 5, 0); await flush();
check('a second press does nothing', did() === '');
Object.assign(jobs[0], { done: true, failed: true, error: 'sys.errno errno=ECANCELED' });
await tick();
check('a cancel is no error', !shownWith('ECANCELED') && !shownWith('files.job.cancelling'));

// with no Files window (this scene draws Files without one) a failure isn't kept for later: the desktop's notification says it
await dragOver('b.txt', 'Stick');
Object.assign(jobs[0], { done: true, failed: true, error: 'sys.errno errno=ENOSPC' });
await tick();
check('no Files window: not kept', jobErrors.get().length === 0);

// with one, it stays until it is put away
windows.set([{ id: 'files-1', app: 'files' }]);
await dragOver('b.txt', 'Stick');
Object.assign(jobs[0], { done: true, failed: true, error: 'sys.errno errno=ENOSPC' });
await tick();
check('a failure is said', shownWith('ENOSPC'));
await new Promise((res) => setTimeout(res, 4600)); await flush();
check('and is still there after 4 seconds', shownWith('ENOSPC'));
const y = cross();
ev('down', y, 5, 5, 0); ev('up', y, 5, 5, 0); await settle();
check('until its ✕', !shownWith('ENOSPC'));
process.exit(0);
