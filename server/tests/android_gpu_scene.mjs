// android_gpu_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself): Android started on the graphics card
// and, when it doesn't finish starting, once without it (sdk/androidsys.js, docs/ANDROID-GPU.md): the words root is
// asked for, that the second start happens once, what is remembered and said, the person's Stop in the middle, an AI
// agent's input, and Settings → Android → Graphics. The clock is the scene's own. Texts are their keys (no catalogs).
// Prints "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import { AppWindowContext } from '../../sdk/components.jsx';
import * as AS from '../../sdk/androidsys.js';
import { settings } from '../../sdk/settings.js';
import { notifications } from '../../sdk/notify.js';
import { AndroidSettings } from '../../apps/settings/Android.jsx';

// the console line of each second start is counted, not printed (the harness takes any other line for a failure)
let lines = 0;
const print = console.log;
console.log = (...a) => { if (String(a[0]).startsWith('android: it didn')) lines++; else print(...a); };

const { texts, parents, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 20)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const shown = (s) => [...texts].some(([id, v]) => v === s && inTree(id));

// the scene's clock: every 1 s interval set by the start runs once a second of it
let clock = 1800000000000;
Date.now = () => clock;
const ticks = new Map();
let tid = 1000000;
const realInterval = globalThis.setInterval, realClear = globalThis.clearInterval;
let lifeTick = () => {};
globalThis.setInterval = (fn, ms, ...a) => { if (ms === 5000) { lifeTick = fn; return ++tid; } if (ms !== 1000) return realInterval(fn, ms, ...a); ticks.set(++tid, fn); return tid; };
globalThis.clearInterval = (id) => { if (!ticks.delete(id)) realClear(id); };
const seconds = async (n) => { for (let i = 0; i < n; i++) { clock += 1000; for (const fn of [...ticks.values()]) fn(); await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 1)); } };

const CARD = { render: 'renderD129', card: 'amdgpu:1002:67df', name: 'AMD Radeon RX 580 Series', why: '' };
const IMAGE = '2299658240-1797989820-349642752-1797989820';
const st = { installed: true, images: true, data: true, running: false, frozen: false, ready: false, memoryMiB: 0, tasks: 0, shared: '', render: '', systemUi: 0, refused: 0, gpu: CARD, imageId: IMAGE };
lord.system = { info: () => ({ user: 'test', arch: 'x86_64', admin: true, memTotalKB: 8000000, memAvailableKB: 4000000, cores: 4 }), cpuTimes: () => [100, 50] };
lord.android = { state: () => ({ ...st }), store: new Proxy({ available: () => true }, { get: (o, k) => (k in o ? o[k] : () => undefined) }) };
const asked = [];
let nextId = 1, onStart = () => {}, refuse = 0;
lord.admin = new Proxy({ available: () => true, request: (action, arg) => {
  asked.push(`${action} ${arg}`.trim());
  const id = nextId++;
  if (refuse > 0 && action === 'android-stop') { refuse--; setTimeout(() => globalThis.__lordAdmin(id, 'ERR', 'hands.refused'), 0); return id; }
  if (action === 'android-start') { st.running = true; st.ready = false; st.render = (/gpu=(\S+)/.exec(arg) || ['', ''])[1]; onStart(); }
  if (action === 'android-stop') { st.running = false; st.ready = false; st.render = ''; }
  setTimeout(() => globalThis.__lordAdmin(id, 'OK', ''), 0);
  return id;
} }, { get: (o, k) => (k in o ? o[k] : () => undefined) });
const words = (a) => a.split(' ').filter((w) => !w.startsWith('locale=') && !w.startsWith('tz=')).join(' ');
const starts = () => asked.filter((a) => a.startsWith('android-start')).map(words);
const saved = () => settings.get().android || {};
const reset = async (android = {}) => { await AS.stopAndroid(); settings.set((s) => ({ ...s, android })); asked.length = 0; notifications.set([]); st.systemUi = 0; onStart = () => {}; };
const said = () => notifications.get().filter((n) => n.title === 'android.gpu.fellBackTitle').length;

// 1. a card that works: one start with it, nothing remembered
await AS.ensureAndroid();
check('the start gives the desktop\'s card', starts().join('|') === 'android-start gpu=renderD129', asked.join('|'));
check('the try is counted before it', saved().gpuTry && saved().gpuTry.n === 1 && saved().gpuTry.card === CARD.card, JSON.stringify(saved()));
await seconds(20);
st.ready = true; st.systemUi = 700;
await seconds(35);
check('it works: nothing remembered, watched no more', !saved().gpuTry && !saved().gpuFailed && ticks.size === 0 && starts().length === 1 && said() === 0, JSON.stringify([saved(), ticks.size]));

// 2. Android gone at once: once more without the card, remembered, said once, and the next start goes without it
await reset();
onStart = () => { if (st.render) st.running = false; };
await AS.ensureAndroid();
let verdict = '';
AS.whenAndroidReady(5).then((v) => { verdict = v; });
await seconds(4);
check('gone: started once without the card', starts().join('|') === 'android-start gpu=renderD129|android-start', asked.join('|'));
check('nothing is said before that start works', said() === 0 && !saved().gpuFailed, JSON.stringify(saved()));
st.ready = true;
await seconds(2);
await flush();
check('gone: the card is remembered with the images', saved().gpuFailed && saved().gpuFailed.card === CARD.card && saved().gpuFailed.image === IMAGE && !saved().gpuTry, JSON.stringify(saved()));
check('gone: said once', said() === 1, String(said()));
check('the app being opened waited for the second start', verdict === 'ready', verdict);
await seconds(200);
check('the log says it once', lines === 1, String(lines));
check('no loop', starts().length === 2 && ticks.size === 0, asked.join('|'));
await AS.stopAndroid();
await AS.ensureAndroid();
check('the next start goes without the card', starts()[2] === 'android-start', asked.join('|'));

// 3. Settings says it, and trying again gives the card at the next start
rt.render(h(rt.View, { style: { width: 900, height: 700 } },
  h(AppWindowContext.Provider, { value: { id: 'settings-1', args: {} } }, h(AndroidSettings))));
await flush();
check('Settings: the section, what is in use and why', shown('android.gpu.title') && shown('android.gpu.inUse') && shown('android.gpu.failed') && shown('android.gpu.retry'));
onStart = () => {};
AS.retryAndroidGpu();
await flush();
check('Settings: tried again at the next start', !shown('android.gpu.failed') && shown('android.gpu.next') && !saved().gpuFailed, JSON.stringify(saved()));
await AS.restartAndroid();
check('tried again: the card', starts().pop() === 'android-start gpu=renderD129', asked.join('|'));
st.ready = true; st.systemUi = 5;
await flush();
AS.refreshAndroidSys();
await flush();
check('Settings: the card\'s name while it is in use', shown(CARD.name));
// the other choice
AS.setAndroidGpu('cpu');
await flush();
check('Settings: the processor chosen, for the next start', shown('android.gpu.next') && saved().gpu === 'cpu', JSON.stringify(saved()));
await AS.restartAndroid();
check('the processor chosen: no card', starts().pop() === 'android-start', asked.join('|'));
// a setting changed elsewhere on the page keeps these
AS.setAndroidPrefs({ idleMinutes: 30 });
check('another Android setting keeps the choice', saved().gpu === 'cpu' && saved().idleMinutes === 30, JSON.stringify(saved()));
rt.render(null);
await flush();

// 4. its launcher up but System UI dying over and over
await reset();
onStart = () => { if (!st.render) { st.ready = true; st.systemUi = 0; } };
await AS.ensureAndroid();
st.ready = true;
for (let i = 1; i <= 4; i++) { st.systemUi = 1000 + i; await seconds(5); }
await seconds(3);
check('System UI dying: stopped, then once without the card', asked.map(words).slice(-3).join('|') === 'android-start gpu=renderD129|android-stop|android-start', asked.join('|'));
check('System UI dying: remembered', !!saved().gpuFailed, JSON.stringify(saved()));

// 5. it doesn't start without the card either: nothing concluded about the card, the failure said, no loop
await reset();
onStart = () => { st.running = false; };
await AS.ensureAndroid();
await seconds(10);
check('neither starts: two starts, no more', starts().length === 2 && ticks.size === 0, asked.join('|'));
check('neither starts: the card isn\'t blamed', !saved().gpuFailed && !saved().gpuTry && said() === 0, JSON.stringify(saved()));
check('neither starts: said', (AS.androidSys.get().error || {}).code === 'android.startFailed', JSON.stringify(AS.androidSys.get().error));

// 6. the person's Stop while it starts: no second start, no count left
await reset();
await AS.ensureAndroid();
await seconds(3);
await AS.stopAndroid();
await seconds(10);
check('stopped by the person: not a failure', starts().length === 1 && !saved().gpuFailed && !saved().gpuTry, JSON.stringify([asked, saved()]));

// 7. the stop refused while an AI agent's input is the last: asked again, still one second start
await reset();
onStart = () => { if (!st.render) st.ready = true; };
await AS.ensureAndroid();
refuse = 2;
await seconds(190);
check('refused twice, then done', asked.filter((a) => a === 'android-stop').length === 3 && starts().length === 2 && !!saved().gpuFailed, asked.join('|'));

// 8. two starts that never got an answer (the computer hung): the processor
await reset({ gpuTry: { card: CARD.card, image: IMAGE, n: 2 } });
settings.set((s) => ({ ...s, android: { gpuTry: { card: CARD.card, image: IMAGE, n: 2 } } }));
await AS.ensureAndroid();
check('after two hangs: no card', starts().join('|') === 'android-start', asked.join('|'));

// 9. no card to offer
await reset();
st.gpu = { render: '', card: '', name: '', why: 'driver' };
await AS.ensureAndroid();
check('no driver for the card: the processor, nothing watched', starts().join('|') === 'android-start' && ticks.size === 0 && !saved().gpuTry, asked.join('|'));

// 10. what runs is another start's (Android already up without the card): the count goes, nothing else happens
await reset();
st.gpu = CARD;
onStart = () => { st.render = ''; st.ready = true; };
await AS.ensureAndroid();
await seconds(3);
check('another start\'s Android: no count left, not a failure', starts().length === 1 && !saved().gpuTry && !saved().gpuFailed && ticks.size === 0, JSON.stringify([asked, saved()]));

// 11. a theme switch before the start was judged (its launcher already up): the new context judges it
await reset();
settings.set((s) => ({ ...s, android: { gpuTry: { card: CARD.card, image: IMAGE, n: 1 } } }));
Object.assign(st, { running: true, ready: true, render: 'renderD129', systemUi: 9 });
AS.startAndroidSys();
await seconds(35);
check('a theme switch: judged by the new context', !saved().gpuTry && !saved().gpuFailed && ticks.size === 0 && starts().length === 0, JSON.stringify([asked, saved()]));

// 12. it worked, and much later its first window's buffers are refused: the lifecycle's own tick sees it
await reset();
onStart = () => { st.ready = true; };
st.refused = 5;
await AS.ensureAndroid();
await seconds(35);
check('works, whatever was refused before it', starts().length === 1 && !saved().gpuTry && ticks.size === 0, JSON.stringify([asked, saved()]));
await seconds(300);
st.refused = 7;
clock += 6000;
lifeTick();
await seconds(3);
await flush();
check('refused later: once without the card, remembered', starts().join('|') === 'android-start gpu=renderD129|android-start' && !!saved().gpuFailed && said() === 1, JSON.stringify([asked, saved()]));
process.exit(0);
