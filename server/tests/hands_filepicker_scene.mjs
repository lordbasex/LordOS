// hands_filepicker_scene.mjs — the scene of `node tests/focus_scene_test.mjs hands_filepicker_scene.mjs` (GitHub #698): whose
// press chooses in the file dialog. A save asks about the file on a worker, so its answer comes when lord.hands.injecting() no
// longer says whose input it was: with finalPick an AI agent's Enter, click or double click never reaches onPick, not after
// the answer, not with a share that answers late, not mixed with the person's; the person's does. Without finalPick
// an agent's pick is made inside its event, where whoever is called still sees that it is the agent's. Prints "ok <name>" or
// "FAIL <name> <detail>".
import './battery_settings_scene_stubs.js';
import React from 'react';
import * as rt from '@lordos/runtime';
import { FilePicker } from '../../sdk/filepicker.jsx';

const { texts, removed, parents } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);

let agent = false;
const HOME = '/home/u', SHARE = '/media/u/Images';
const known = () => { lord.hands = { injecting: () => agent }; };
known();
const file = (name) => ({ name, dir: false, size: 1, mtime: 0 });
const stat = (p) => {
  if ([HOME, SHARE].includes(p)) return { dir: true, writable: true, size: 0, mtime: 0 };
  if (p.endsWith('/old.txt')) return { dir: false, writable: true, size: 1, mtime: 0 };
  throw Object.assign(new Error('x'), { code: 'sys.errno', params: { errno: 'ENOENT' } });
};
const asks = [];        // the questions a worker has: answered when the scene says so
let req = 0;
lord.fs = { home: () => HOME, volumes: () => [], mounts: () => [{ path: SHARE, fs: 'cifs' }], read: () => '',
  list: () => [file('old.txt')], stat,
  listAsync: () => { const id = ++req; setImmediate(() => globalThis.__lordFsReply(id, { entries: [file('old.txt')] })); return id; },
  statAsync: (p) => { asks.push([++req, p]); return req; } };
const answer = async () => { for (const [id, p] of asks.splice(0)) globalThis.__lordFsReply(id, p.endsWith('/old.txt') ? { stat: stat(p) } : { error: 'sys.errno errno=ENOENT' }); await flush(); };

const picks = [];       // [what, was the agent's input being delivered]
let shown = 0;
const open = async (props) => {
  rt.render(h(rt.View, null)); await flush(); texts.clear();       // nothing of the dialog before is found
  asks.length = 0; picks.length = 0;
  rt.render(h(rt.View, { style: { width: 900, height: 600 } }, h(FilePicker, { key: ++shown, title: 'T', onClose() {}, onPick: (p) => picks.push([p, agent]), ...props })));
  await flush(); await new Promise((r) => setTimeout(r, 60)); await flush();
};
const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const node = (s) => [...texts].filter(([id, x]) => String(x) === s && inTree(id)).map(([id]) => id)[0];       // the row's, before the name field's
const as = async (who, fn) => { agent = who === 'agent'; fn(); agent = false; await flush(); };
const enter = () => { __lordKey(0, 1, 'Enter', '', 'enter', 0); __lordKey(0, 0, 'Enter', '', '', 0); };
const press = (s, times = 1) => () => { const id = parents.get(node(s)) || node(s); for (let i = 0; i < times; i++) { __lordEvent('down', id, 2, 2, 0); __lordEvent('up', id, 2, 2, 0); } };
const BUTTON = 'Go';
const one = () => JSON.stringify([picks, asks]);

for (const [where, start] of [['this computer', HOME], ['a share', SHARE]]) {
  const final = { mode: 'save', finalPick: true, name: 'new.txt', accept: BUTTON, askReplace: false, start };
  for (const [how, act] of [['Enter', enter], ['click', press(BUTTON)], ['double click', press('old.txt', 2)]]) {
    await open(final);
    check(`${where}: the dialog is shown (${how})`, !!node('old.txt') && !!node(BUTTON), [...texts.values()].join('|'));
    await as('agent', act); await answer(); await new Promise((r) => setTimeout(r, 30)); await answer();
    check(`${where}: an agent's ${how} never picks`, !picks.length, one());
    await new Promise((r) => setTimeout(r, 600));       // not one more click of the agent's
    await as('person', act);
    check(`${where}: the person's ${how} waits for the answer`, !picks.length && asks.length === 1, one());
    await answer();
    check(`${where}: the person's ${how} picks`, picks.length === 1, one());
  }
  // mixed: the person's press is waiting, the agent presses, the answers come
  await open(final);
  await as('person', enter); await as('agent', enter); await answer();
  check(`${where}: the person's own press isn't lost to the agent's, and is one`, picks.length === 1, one());
  await open(final);
  await as('agent', enter); agent = false; await answer(); await as('person', () => {}); await answer();
  check(`${where}: nothing of the agent's is left waiting for the person`, !picks.length && !asks.length, one());

  // nobody can say whose input it is
  await open(final);
  lord.hands = {}; await as('person', enter); await answer();
  check(`${where}: unknown is an agent's`, !picks.length, one());
  lord.hands = { injecting: () => { throw new Error('x'); } }; await as('person', enter); await answer();
  check(`${where}: and so is one that fails`, !picks.length, one());
  known();

  // a pick that isn't final is the agent's too, and whoever is called still sees it
  await open({ ...final, finalPick: false });
  await as('agent', enter);
  check(`${where}: not final: an agent's pick is made inside its event`, picks.length === 1 && picks[0][1] === true && !asks.length, one());
}
// a file or a folder: chosen at once
for (const [mode, act] of [['open', press('old.txt', 2)], ['open', enter], ['folder', enter]]) {
  await open({ mode, finalPick: true, start: HOME });
  if (mode === 'open') { await as('person', press('old.txt')); await new Promise((r) => setTimeout(r, 600)); }
  await as('agent', act);
  check(`${mode}: an agent never picks`, !picks.length, one());
  await new Promise((r) => setTimeout(r, 600));
  await as('person', act);
  check(`${mode}: the person does`, picks.length === 1, one());
}
process.exit(0);
