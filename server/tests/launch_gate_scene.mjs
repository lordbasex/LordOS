// launch_gate_scene.mjs — the scene of `node tests/focus_scene_test.mjs launch_gate_scene.mjs` (QA Round 7 review, M2):
// an app open_app refuses an AI agent (a person-only app) doesn't open from the agent's input elsewhere either
// (sdk/windows.js agentLaunchRefused, asked by wm.open and apps.js launchApp). While the agent's input is delivered: a
// new window refused, a new instance of an open one refused, the open window given arguments (a deep link elsewhere)
// refused, the exact open window raised without arguments; the person's own opens never asked. The refusal reaches the
// agent's call with its reason (lord.hands.refuseInput). Prints one line per check: "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import { registerBuiltinApp, wm, windows, setAgentLaunchGate } from '../../sdk/windows.js';

const h = React.createElement;
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
let agent = false;
const said = [];
lord.hands = { injecting: () => agent, refuseInput: (w) => { said.push(w); } };
// the test hands.jsx registers (appClosed by the level): here, 'vault' is person-only
setAgentLaunchGate((id) => {
  if (!lord.hands.injecting() || id !== 'vault') return false;
  lord.hands.refuseInput('person-only');
  return true;
});
registerBuiltinApp({ id: 'vault', Component: () => h('View', null) });
registerBuiltinApp({ id: 'notes', Component: () => h('View', null) });
const count = (app) => windows.get().filter((w) => w.app === app).length;

agent = true;
check('agent: a person-only app does not open', wm.open('vault') === null && count('vault') === 0);
check('agent: the refusal gives its reason to the call', said.join() === 'person-only', said.join());
check('agent: another app opens', !!wm.open('notes') && count('notes') === 1);
agent = false;
check('person: the person-only app opens', wm.open('vault') === 'vault' && count('vault') === 1);
agent = true;
said.length = 0;
check('agent: the exact open window is raised without arguments', wm.open('vault') === 'vault' && count('vault') === 1 && said.length === 0);
check('agent: a new instance of it is refused', wm.open('vault', { new: true }) === null && count('vault') === 1);
check('agent: a named instance is refused', wm.open('vault', { instance: 'two' }) === null && count('vault') === 1);
check('agent: the open window given arguments (a deep link) is refused', wm.open('vault', { args: { page: 'export' } }) === null);
check('agent: each refusal said why', said.length === 3 && said.every((w) => w === 'person-only'), said.join());
// (QA round 8, HL-3) a minimized person-only window: the agent's Dock click (wm.focus), wm.raise or wm.open doesn't bring
// it back; one that shows is raised as before; the person's own click restores it
said.length = 0;
const vmin = () => windows.get().find((w) => w.id === 'vault')?.minimized;
windows.set((ws) => ws.map((w) => (w.id === 'vault' ? { ...w, minimized: true } : w)));
wm.focus('vault');
wm.raise('vault');
check('agent: a minimized person-only window is not restored (focus, raise)', vmin() === true);
check('agent: nor by opening it again', wm.open('vault') === null && vmin() === true);
check('agent: each said person-only', said.length === 3 && said.every((w) => w === 'person-only'), said.join());
windows.set((ws) => ws.map((w) => (w.id === 'notes' ? { ...w, minimized: true } : w)));
wm.focus('notes');
check('agent: another app\'s minimized window is restored', windows.get().find((w) => w.id === 'notes')?.minimized === false);
agent = false;
wm.focus('vault');
check('person: the person-only window is restored', vmin() === false);
agent = true;
said.length = 0;
wm.focus('vault');
check('agent: once it shows, it is raised as before (no refusal)', vmin() === false && said.length === 0);
// (review) an isolated app's window (linux#N, its app in args.own) and a modal dialog of a person-only window; a snap and
// full screen of a minimized one
said.length = 0;
windows.set((ws) => [...ws, { id: 'linux#7', app: 'linux', title: 'Passwords', args: { surface: 7, own: 'vault' }, minimized: true, x: 0, y: 0, w: 400, h: 300 }]);
wm.focus('linux#7');
check('agent: an isolated person-only app\'s minimized window is not restored (its app is args.own)', windows.get().find((w) => w.id === 'linux#7')?.minimized === true && said.join() === 'person-only', said.join());
windows.set((ws) => ws.map((w) => (w.id === 'vault' ? { ...w, minimized: true } : w)));
windows.set((ws) => [...ws, { id: 'notes#dlg', app: 'notes', title: 'Export', args: { parent: 'vault', modal: true }, minimized: true, x: 0, y: 0, w: 200, h: 100 }]);
wm.focus('notes#dlg');
check('agent: a dialog whose minimized parent is person-only is not restored', windows.get().find((w) => w.id === 'notes#dlg')?.minimized === true);
// two levels: a dialog of a dialog of the minimized person-only window
windows.set((ws) => [...ws, { id: 'notes#dlg2', app: 'notes', title: 'Confirm', args: { parent: 'notes#dlg', modal: true }, minimized: true, x: 0, y: 0, w: 200, h: 100 }]);
said.length = 0;
wm.focus('notes#dlg2');
check('agent: a dialog of a dialog of the minimized person-only window is not restored', windows.get().find((w) => w.id === 'notes#dlg2')?.minimized === true && said.join() === 'person-only', said.join());
// the other way: a person-only dialog of an ordinary minimized window is not brought back with its parent
windows.set((ws) => [...ws, { id: 'notes#3', app: 'notes', title: 'N', minimized: true, x: 0, y: 0, w: 200, h: 100 },
  { id: 'vault#dlg', app: 'vault', title: 'Unlock', args: { parent: 'notes#3', modal: true }, minimized: true, x: 0, y: 0, w: 200, h: 100 }]);
wm.focus('notes#3');
check('agent: an ordinary window whose minimized dialog is person-only is not restored', windows.get().find((w) => w.id === 'notes#3')?.minimized === true);
// a cycle in args.parent (never made by LordOS): refused for the agent
windows.set((ws) => [...ws, { id: 'notes#c1', app: 'notes', args: { parent: 'notes#c2' }, minimized: true, x: 0, y: 0, w: 10, h: 10 },
  { id: 'notes#c2', app: 'notes', args: { parent: 'notes#c1' }, minimized: true, x: 0, y: 0, w: 10, h: 10 }]);
wm.focus('notes#c1');
check('agent: a parent cycle fails closed', windows.get().find((w) => w.id === 'notes#c1')?.minimized === true);
wm.snap('vault', 'max');
wm.setFullscreen('vault', true);
check('agent: nor a snap (Maximize) or full screen of the minimized person-only window', vmin() === true);
agent = false;
wm.focus('linux#7');
check('person: the isolated window is restored', windows.get().find((w) => w.id === 'linux#7')?.minimized === false);
agent = true;
// a test that throws refuses
setAgentLaunchGate(() => { throw new Error('x'); });
check('a gate that throws refuses', wm.open('notes', { new: true }) === null);
setAgentLaunchGate(null);
agent = false;
{ const n = count('vault'); check('person: a new instance opens', !!wm.open('vault', { new: true }) && count('vault') === n + 1); }
