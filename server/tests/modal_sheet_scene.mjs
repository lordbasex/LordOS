// modal_sheet_scene.mjs — a scene of tests/focus_scene_test.mjs (not run by itself): a sheet drawn in a window keeps
// the keyboard (QA Round 15 ED-1: Tab went from the Text Editor's save sheet to the "…" button behind it, and Space
// opened a folder as a project, which took the sheet away and abandoned the close). A <WindowSheet> and an app's own
// sheet (a View with the modal prop, as the Editor's) keep Tab inside; a control behind them that had the focus before
// the sheet opened takes no Space or Enter; with the sheet gone the window's controls work again.
// Prints one line per check: "ok <name>" or "FAIL <name> <detail>".
import React, { useState } from 'react';
import * as rt from '@lordos/runtime';
import { AppHost, Button } from '../../sdk/components.jsx';
import { WindowSheet } from '../../sdk/layers.js';
import { registerBuiltinApp, wm } from '../../sdk/windows.js';

const { styles, parents, texts, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);

const presses = {};
const press = (k) => () => { presses[k] = (presses[k] || 0) + 1; };
let show = null;          // 'window' (a WindowSheet), 'own' (a View with the modal prop) or null
let rerender = null;
function Demo() {
  const [, set] = useState(0);
  rerender = () => set((n) => n + 1);
  const buttons = (p) => [h(Button, { key: 'a', label: `${p} Save`, onClick: press(`${p}-save`) }), h(Button, { key: 'b', label: `${p} Cancel`, onClick: press(`${p}-cancel`) })];
  return h(rt.View, null,
    h(Button, { label: 'Behind', onClick: press('behind') }),
    h(Button, { label: 'Behind 2', onClick: press('behind2') }),
    show === 'window' ? h(WindowSheet, null, h(rt.View, null, ...buttons('ws'))) : null,
    show === 'own' ? h(rt.View, { modal: true, style: { position: 'absolute', left: 0, top: 0, right: 0, bottom: 0 } }, ...buttons('own')) : null);
}
registerBuiltinApp({ id: 'demo', Component: Demo });
wm.open('demo');
rt.render(h(AppHost, { id: 'demo', focused: true }));
await flush();

const key = async (name, chr = '', flags = 0) => { __lordKey(0, 1, name, chr, (chr || name).toLowerCase(), flags); __lordKey(0, 0, name, '', '', flags); await flush(); };
const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const rings = () => [...styles].filter(([id, s]) => s.borderWidth === 2 && s.pointerEvents === 'none' && s.position === 'absolute' && inTree(id) && parents.has(id));
const ringOn = () => { const r = rings(); return r.length === 1 ? parents.get(r[0][0]) : r.length ? 'many' : null; };
const textNode = (label) => [...texts].find(([id, s]) => s === label && inTree(id))?.[0];
const ringAround = (label) => { const r = ringOn(); for (let n = textNode(label); n; n = parents.get(n)) if (n === r) return true; return false; };
const setShow = async (v) => { show = v; rerender(); await flush(); };

for (const kind of ['window', 'own']) {
  const p = kind === 'window' ? 'ws' : 'own';
  await setShow(null);
  // the keyboard on "Behind" before the sheet opens (as the "…" button was)
  await key('Tab');
  check(`${kind}: the focus starts behind`, ringAround('Behind'));
  await setShow(kind);
  const before = presses.behind || 0;
  await key(' ', ' ');
  await key('Enter');
  check(`${kind}: Space and Enter don't press the control behind the sheet`, (presses.behind || 0) === before, JSON.stringify(presses));
  const seen = new Set();
  for (let i = 0; i < 6; i++) {
    await key('Tab');
    for (const l of ['Behind', 'Behind 2', `${p} Save`, `${p} Cancel`]) if (ringAround(l)) seen.add(l);
  }
  check(`${kind}: Tab goes round the sheet's buttons only`, seen.has(`${p} Save`) && seen.has(`${p} Cancel`) && !seen.has('Behind') && !seen.has('Behind 2'), JSON.stringify([...seen]));
  for (let i = 0; i < 6; i++) { await key('Tab', '', 1); if (ringAround('Behind') || ringAround('Behind 2')) seen.add('back-behind'); }
  check(`${kind}: Shift+Tab too`, !seen.has('back-behind'));
  // Space presses the sheet's focused button
  const was = (presses[`${p}-save`] || 0) + (presses[`${p}-cancel`] || 0);
  await key(' ', ' ');
  check(`${kind}: Space presses the sheet's own button`, (presses[`${p}-save`] || 0) + (presses[`${p}-cancel`] || 0) === was + 1, JSON.stringify(presses));
}
// the sheet gone: Tab reaches the window's controls and Space presses them again
await setShow(null);
let reached = false;
for (let i = 0; i < 3 && !reached; i++) { await key('Tab'); reached = ringAround('Behind') || ringAround('Behind 2'); }
const b0 = (presses.behind || 0) + (presses.behind2 || 0);
await key(' ', ' ');
check('no sheet: Tab and Space work in the window again', reached && (presses.behind || 0) + (presses.behind2 || 0) === b0 + 1, JSON.stringify(presses));
process.exit(0);
