// monitor_refresh_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself): (0.8.10.5) what one refresh of
// Monitor changes. The whole CPU tab of a 20-thread computer was drawn again four times a second (250 nodes and 21 charts
// from nothing, 50 ms of the main thread), the process list and the network once a second. Through runtime/index.js over
// the stub lord, with a made-up lord.monitor: per refresh, the nodes React changed (__lordReactOps, texts apart) and the
// styles, texts and pictures lord-server got. A refresh with the same numbers changes nothing but the charts; one with new
// numbers only their texts; out of sight, nothing at all; and what is shown is still the latest sample.
// Prints one line per check: "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import { settings, windows, createStore, useStore } from '../../sdk/index.js';
import { enableShellLayers } from '../../sdk/layers.js';
import { AppWindowContext } from '../../sdk/components.jsx';
import Monitor from '../../apps/monitor/index.jsx';
import { procSight } from '../../apps/monitor/Processes.jsx';
import monitorEn from '../../assets/locales/en/monitor.json';

const { parents, texts, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); };
const sleep = (ms) => new Promise((res) => setTimeout(res, ms));
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return parents.has(id); };
const says = (re) => [...texts].some(([id, x]) => re.test(String(x)) && inTree(id));
const shows = (s) => [...texts].some(([id, x]) => String(x) === s && inTree(id));

const CORES = 20, MB = 1048576, ME = 1000;
let load = 0.1, vary = false, given = 0;
const sample = () => {
  given++;
  if (vary) load = (10 + ((given * 3) % 50)) / 100;      // another number in every place, each time
  return { t: Date.now(), dt: 250, cpu: load, cores: Array.from({ length: CORES }, (_, i) => Math.min(1, load + i / 100)), temp: 50, fan: null, load: [1, 2, 3], uptime: 100,
    mem: { total: 32768 * MB, used: 8192 * MB, cache: 4096 * MB, apps: 6144 * MB, system: 2048 * MB, swapTotal: 0, swapUsed: 0 },
    net: { rx: 1000, tx: 500, rxTotal: 9e9, txTotal: 1e9 }, tasks: { total: 900, running: 2 },
    disk: { read: 100, write: 200, disks: [{ name: 'sda', model: 'Disk', size: 1e12, rota: 1, sensor: 'drivetemp', temp: 35, tempT: 1, tempMax: 60, tempCrit: null, tempIdle: false, awake: true,
      read: 100, write: 200, readTotal: given * 1000, writeTotal: given * 2000 }] } };
};
// 400 processes, sorted by CPU; busy: how many of them have another number each time
let busy = 0;
const base = Array.from({ length: 400 }, (_, i) => ({ pid: 1000 + i, ppid: 1, name: `prog${i}`, uid: ME, user: 'alex', cmd: `prog${i}`, exe: `/usr/bin/prog${i}`, cpu: (400 - i) / 1000,
  rss: (50 + i) * MB, threads: 1, st: 100 + i, start: 1 + i, prot: null, self: i === 0 }));
let plist = 0;
let only = null, plists = 0;
const processes = () => (++plist % 4 ? null : only ? (plists++, { t: Date.now(), total: only.length, hz: 100, list: only.map((p) => ({ ...p })) }) : { t: Date.now(), total: base.length, hz: 100, list: base.map((p, i) => ({ ...p, cpu: i > 0 && i <= busy ? p.cpu + (plist % 3) / 500 : p.cpu })) });
let conns = 0;
const connections = () => (++conns % 4 ? null : { t: Date.now(), ok: true, others: 3, list: base.slice(0, 40).map((p, i) => ({ id: i + 1, proto: 'tcp', fam: 4, state: 'established', dir: 'out', local: '10.0.0.2',
  lport: 40000 + i, remote: `93.184.${i}.34`, rport: 443, scope: 'internet', cc: ['US', 'DE', 'BR', 'JP'][i % 4], pid: p.pid, self: false, name: p.name, exe: p.exe, sent: 1000 + i, recv: 5000 + i,
  app: `desktop:app${i % 12}`, cgApp: `desktop:app${i % 12}`, appName: `App ${i % 12}` })) });

lord.locale.catalog = (lang, ns) => (lang === 'en' && ns === 'monitor' ? JSON.stringify(monitorEn) : null);
lord.monitor = new Proxy({ sample, processes, connections, info: () => ({ cpuModel: 'Test CPU', cores: CORES, geo: true, home: { lat: 0, lon: 0, cc: 'US' } }),
  exeOwners: (paths) => Object.fromEntries(paths.map((p) => [p, 'coreutils'])) }, { get: (o, k) => (k in o ? o[k] : () => null) });
lord.pkg = new Proxy({ info: (name) => ({ name, origin: 'Debian' }) }, { get: (o, k) => (k in o ? o[k] : () => null) });
lord.getLayout = () => [0, 0, 400, 100];
const sent = { setStyle: 0, setText: 0, setProp: 0 };
for (const k of Object.keys(sent)) { const real = lord[k]; lord[k] = (...a) => { sent[k]++; return real(...a); }; }

enableShellLayers();
const asked = createStore({ tab: 'cpu', nonce: 0 });
function Win() {
  const args = useStore(asked);
  const value = React.useMemo(() => ({ id: 'monitor', focused: true, args }), [args]);
  return h(AppWindowContext.Provider, { value }, h(rt.View, { style: { width: 1280, height: 800 } }, h(Monitor)));
}
rt.render(h(Win));
windows.set([{ id: 'monitor', x: 0, y: 0, width: 1280, height: 800 }]);

// (by what lord-server was asked for, never by the clock: a loaded computer only takes longer)
async function samples(n) { const g0 = given; while (given < g0 + n) await sleep(20); await sleep(30); await flush(); }
// n refreshes (each one a sample lord-server gave): what each changed, on average
async function refreshes(n) {
  await flush();
  const g0 = given, o0 = __lordReactOps(), s0 = { ...sent };
  while (given < g0 + n) await sleep(20);
  await flush();
  const k = given - g0;
  return { nodes: (__lordReactOps() - o0) / k, styles: (sent.setStyle - s0.setStyle) / k, texts: (sent.setText - s0.setText) / k, pictures: (sent.setProp - s0.setProp) / k };
}
const lists = async (n) => { const p0 = plists; while (plists < p0 + n) await sleep(20); await sleep(30); await flush(); };
const said = (r) => JSON.stringify(Object.fromEntries(Object.entries(r).map(([k, v]) => [k, +v.toFixed(1)])));
let nonce = 1;
const goTo = async (tab) => { asked.set({ tab, nonce: nonce++ }); await flush(); await samples(4); };

for (const [tab, texts0] of [['cpu', CORES + 1], ['overview', 1], ['memory', 0], ['disks', 0]]) {
  load = 0.1;
  await goTo(tab);
  if (tab === 'memory') await samples(8);            // its list of apps (once a second) has come
  let r = await refreshes(8);
  check(`${tab}: a sample with the same numbers changes no node`, r.nodes <= (tab === 'memory' ? 3 : 1) && r.styles <= 1 && r.texts <= 1, said(r));
  check(`${tab}: its charts go on`, tab === 'memory' ? true : r.pictures > 0.5, said(r));
  // every number of the tab changes at every sample
  vary = true;
  r = await refreshes(6);
  vary = false;
  check(`${tab}: new numbers change their texts only (${texts0} here; the whole tab, some 250 nodes, before)`, r.nodes <= texts0 * 1.5 + 4 && r.texts <= texts0 + 3 && r.texts >= texts0 * 0.7 && r.styles <= 2, said(r));
}
load = 0.42;
await goTo('cpu');
await refreshes(3);
check('cpu: what is shown is the latest sample', shows('42%'), [...texts.values()].filter((x) => /%$/.test(String(x))).slice(0, 5).join(' '));

settings.set({ monitor: { ...(settings.get().monitor || {}), procGrouped: false, procSort: { key: 'cpu', dir: -1 } } });
procSight.set({ y: 0, h: 600 });
await goTo('processes');
await samples(8);
let r = await refreshes(8);
check('processes: the same list changes next to nothing (8 samples, 2 lists)', r.nodes * 4 <= 30 && r.styles <= 2, said(r));
busy = 5;
r = await refreshes(12);
check('processes: five processes with another number change those rows only', r.nodes * 4 <= 70, said(r));
busy = 0;

await goTo('network');
await samples(9);
r = await refreshes(8);
check('network: the same connections change no row, no map (the frame of the page, once a second)', r.nodes * 4 <= 200, said(r));

// a row reused for another one acts on that one: two people's groups that look the same, one gone and the other in its place
{
  const twin = (uid, pid) => ({ ...base[0], pid, st: pid, self: false, name: 'twin', cmd: 'twin', exe: '/usr/bin/twin', uid, user: 'alex', cpu: 0.9 });
  settings.set({ monitor: { ...(settings.get().monitor || {}), procGrouped: true } });
  await goTo('processes');
  const me = { ...base[0] };
  only = [me, twin(ME, 7001)];
  await lists(2);
  only = [me, { ...twin(ME, 7002), app: 'desktop:twin', appName: 'twin' }];
  await lists(2);
  const raw = [...texts].filter(([id, x]) => x === 'twin' && inTree(id)).map(([id]) => id).pop();
  let row = raw;
  for (let i = 0; i < 3 && row != null; i++) row = parents.get(row);       // the text, its Text, its cell, the row
  __lordEvent('down', row, 5, 5, 0); __lordEvent('up', row, 5, 5, 0);
  await flush();
  __lordKey(0, 1, 'Delete', '', 'delete', 0); __lordKey(0, 0, 'Delete', '', '', 0);
  await flush();
  check('processes: a reused row acts on the group it shows (its Quit All lists that process)', says(/7002/) && !says(/7001/), [...texts].filter(([id, x]) => /700[12]/.test(String(x)) && inTree(id)).map(([, x]) => x).join(','));
  __lordKey(0, 1, 'Escape', '', 'escape', 0); __lordKey(0, 0, 'Escape', '', '', 0);
  only = null;
  await flush();
}

// out of sight: minimized
await goTo('cpu');
windows.set([{ id: 'monitor', x: 0, y: 0, width: 1280, height: 800, minimized: true }]);
await flush();
const before = given;
r = await refreshes(6);
check('minimized: nothing is drawn, and the samples go on', r.nodes <= 0.5 && r.pictures === 0 && given > before, said(r));
windows.set([{ id: 'monitor', x: 0, y: 0, width: 1280, height: 800 }]);
await goTo('network');
await samples(9);
windows.set([{ id: 'monitor', x: 0, y: 0, width: 1280, height: 800, minimized: true }]);
await samples(2);
r = await refreshes(8);
check('network, minimized: nothing is drawn', r.nodes <= 0.5 && r.pictures === 0, said(r));
process.exit(0);
