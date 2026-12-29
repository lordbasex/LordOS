// sysinfo_answers_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself): System Information → Report → Share on
// GitHub's questions (apps/sysinfo/answers.js). Every one starts at "Didn't try"; Skip leaves the answers out and Back finds
// them; the preview shows them before anything is saved or opened; an AI agent's click or set_value answers nothing, at
// `full` too. The stub lord has no catalogs: texts are keys.
import React from 'react';
import * as rt from '@lordos/runtime';
import { AppWindowContext } from '../../sdk/components.jsx';
import App from '../../apps/sysinfo/index.jsx';

const { texts, removed, parents } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 10)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
let agent = false;
const refusals = [], opened = [], written = [];
lord.hands = { injecting: () => agent, agentOpen: () => true, refuseInput: (w) => { refusals.push(w); } };
lord.apps = new Proxy({ launchWith: (...a) => { opened.push(a); return true; } }, { get: (o, k) => (k in o ? o[k] : () => undefined) });
lord.fs = new Proxy({ home: () => '/home/test', list: () => [], read: () => { throw new Error('ENOENT'); }, stat: () => { throw new Error('ENOENT'); }, volumes: () => [], mounts: () => [],
  write: (...a) => { written.push(a); return true; } }, { get: (o, k) => (k in o ? o[k] : () => undefined) });
const REPORT = { schema: 1, date: '2026-12-29', machine: { vendor: 'Demo', product: 'Laptop', chassis: 'laptop', firmware: 'uefi' }, cpu: { model: 'Demo CPU' }, memory: {}, gpus: [], displays: [], storage: [],
  network: [], audio: ['HDA'], usb: [], pci: [], power: [], thermal: [], software: { lordos: '0.8.10.6-beta' }, session: {}, parts: { cameras: 1, touchpad: true, keyboardLight: false, touchBar: true, wakes: 2, packages: [] } };
lord.sysinfo = new Proxy({ report: () => REPORT, markdown: () => '# demo' }, { get: (o, k) => (k in o ? o[k] : () => undefined) });
lord.getLayout = () => [0, 0, 1000, 650];

let top = null;
rt.render(h(rt.View, { ref: (n) => { top = n; } }, h(AppWindowContext.Provider, { value: { id: 'sysinfo-1', args: {} } }, h(App))));
await flush();
const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const nodes = (test) => { const out = []; (function walk(n, d) { if (!n || d > 400) return; if (n.props && test(n)) out.push(n); for (let c = n.first; c; c = c.next) walk(c, d + 1); })(top, 0); return out; };
const textOf = (n) => { let s = ''; (function walk(x) { if (!x) return; if (x.type === 'raw') s += x.text; for (let c = x.first; c; c = c.next) walk(c); })(n); return s; };
const shown = (s) => [...texts].some(([id, x]) => x === s && inTree(id));
const has = (s) => [...texts].some(([id, x]) => String(x).includes(s) && inTree(id));
const click = async (n, asAgent = false) => { agent = asAgent; try { __lordEvent('down', n.id, 1, 1, 0); __lordEvent('up', n.id, 1, 1, 0); } finally { agent = false; } await flush(); };
const button = (label) => nodes((n) => n.props.accessibilityRole === 'button' && textOf(n) === label)[0];
const group = (id) => nodes((n) => n.props.accessibilityRole === 'group' && n.props.accessibilityLabel === `sysinfo.seen.q.${id}`)[0];
const under = (g, test) => { const out = []; (function walk(n) { if (!n) return; if (n.props && test(n)) out.push(n); for (let c = n.first; c; c = c.next) walk(c); })(g); return out; };
const tab = (id, label) => under(group(id), (n) => n.props.accessibilityRole === 'tab').find((n) => textOf(n) === `sysinfo.seen.${label}`);
const chosen = (id) => under(group(id), (n) => n.props.accessibilityRole === 'tab' && n.props.accessibilityState?.selected).map(textOf).join();
const Q = ['speakers', 'headphones', 'microphone', 'camera', 'keyboardLight', 'touchBar', 'wake'];

await click(nodes((n) => n.props.accessibilityRole === 'tab' && textOf(n) === 'sysinfo.tab.report')[0]);
await click(button('sysinfo.share.button'));
check('the questions come first', shown('sysinfo.seen.title') && !shown('sysinfo.share.title'), [...texts.values()].slice(-30).join(' | '));
check('all seven for this laptop', Q.every((q) => !!group(q)));
check('nothing is chosen: every one says "Didn\'t try"', Q.every((q) => chosen(q) === 'sysinfo.seen.untried'), Q.map(chosen).join());
check('Back, Skip and Continue', !!button('sysinfo.share.back') && !!button('sysinfo.seen.skip') && !!button('sysinfo.seen.continue'));
const denied = (n) => { for (let x = n; x; x = x.parent) if (x.props?.handsDeny === 'never') return true; return false; };
check('the questions are out of an agent\'s reach at every level', Q.every((q) => denied(group(q))));
check('Skip and Continue are not', !denied(button('sysinfo.seen.skip')) && !denied(button('sysinfo.seen.continue')));

await click(tab('speakers', 'yes'), true);
check('an agent\'s click answers nothing', chosen('speakers') === 'sysinfo.seen.untried' && refusals.join() === 'person-only', refusals.join());
agent = true;
try { under(group('camera'), (n) => typeof n.props.handsSetValue === 'function')[0].props.handsSetValue('yes'); } finally { agent = false; }
await flush();
check('nor its set_value', chosen('camera') === 'sysinfo.seen.untried' && refusals.length === 2, String(refusals.length));

await click(tab('speakers', 'yes'));
await click(tab('camera', 'no'));
check('the person\'s own click does', chosen('speakers') === 'sysinfo.seen.yes' && chosen('camera') === 'sysinfo.seen.no');
await click(button('sysinfo.seen.continue'));
check('the preview shows them apart', shown('sysinfo.seen.head') && shown('sysinfo.seen.q.speakers') && shown('sysinfo.seen.q.camera') && !shown('sysinfo.seen.q.wake'));
check('and the exact file', has('seenByPerson'));
check('nothing saved or opened yet', !written.length && !opened.length);

await click(button('sysinfo.share.back'));
check('Back finds the answers', chosen('speakers') === 'sysinfo.seen.yes' && chosen('camera') === 'sysinfo.seen.no');
await click(button('sysinfo.seen.skip'));
check('Skip leaves them all out', shown('sysinfo.share.title') && !shown('sysinfo.seen.head') && !has('seenByPerson'));
await click(button('sysinfo.share.back'));
await click(tab('speakers', 'untried'));
await click(tab('camera', 'untried'));
await click(button('sysinfo.seen.continue'));
check('back to "Didn\'t try": the same as Skip', !shown('sysinfo.seen.head') && !has('seenByPerson'));
await click(button('sysinfo.share.back'));
await click(button('sysinfo.share.back'));
check('Back from the questions goes to the report', !!button('sysinfo.share.button') && !shown('sysinfo.seen.title'));
process.exit(0);
