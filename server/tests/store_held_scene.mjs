// store_held_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself): the Store's Updates page when an update
// can't be installed yet (#674: lordos-themes was published for every computer before the LordOS it needs was for ARM).
// It isn't counted, nor offered by "Update all"; one line says so, with the package engine's reason. Prints "ok <name>"
// or "FAIL …".
import React from 'react';
import * as rt from '@lordos/runtime';
import { AppWindowContext } from '../../sdk/components.jsx';
import { registerAppSkins, availableUpgrades } from '../../sdk/index.js';
import Store from '../../apps/store/index.jsx';

const { parents, texts, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 20)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const shownLike = (re) => [...texts].some(([id, s]) => re.test(String(s)) && inTree(id));
const shown = () => JSON.stringify([...texts].filter(([id]) => inTree(id)).map(([, s]) => s).slice(0, 60));
globalThis.lord.getLayout = () => [0, 0, 1000, 650];
globalThis.lord.admin = { available: () => true, request: () => 1 };

const HELD = { name: 'lordos-themes', from: '0.8.10.1', to: '0.8.10.4', size: 1, summary: 'themes', section: 'x11', held: JSON.stringify({ err: 'pkg.dependencyUninstallable', args: { name: 'lordos-themes', dep: 'lordos (= 0.8.10.4)' } }) };
const FREE = { name: 'curl', from: '1', to: '2', size: 1, summary: 'curl', section: 'web', held: null };
let list = [HELD, FREE];
globalThis.lord.pkg = new Proxy({ available: () => true, upgrades: () => list, unfinished: () => false, lastUpdate: () => 0, rebootRequired: () => null, releaseNotes: () => '' },
  { get: (o, k) => (k in o ? o[k] : () => []) });

// the Store keeps the list it read for a few seconds (apps/store/debian.js UPGRADES_MS)
const now = Date.now;
let later = 0;
Date.now = () => now() + later;

let model = null;
function Side({ model: m }) { model = m; return h(rt.View, { style: { height: 10 } }, h(rt.Text, null, 'stub-sidebar')); }
registerAppSkins({ store: { sidebar: Side } });
rt.render(h(rt.View, { style: { width: 1000, height: 650 } }, h(AppWindowContext.Provider, { value: { id: 'store-1', args: {} } }, h(Store))));
await flush();
model.actions.go('updates');
await flush();
check('what can be updated now', availableUpgrades().map((u) => u.name).join() === 'curl', JSON.stringify(availableUpgrades()));
check('one update can be installed: offered', shownLike(/store\.updates\.all/) && shownLike(/curl/), shown());
check('… and the other one said in a line', shownLike(/store\.updates\.held/), shown());

list = [HELD];
later += 10000;
model.actions.go('installed');
await flush();
model.actions.go('updates');
await flush();
check('only the held one: no "Update all"', !shownLike(/store\.updates\.all/), shown());
check('… not "Everything is up to date" either', !shownLike(/store\.updates\.none/), shown());
check('… the line stays', shownLike(/store\.updates\.held/), shown());
check('… and nothing is counted', availableUpgrades().length === 0);

list = [];
later += 10000;
model.actions.go('installed');
await flush();
model.actions.go('updates');
await flush();
check('nothing waiting: up to date, no line', shownLike(/store\.updates\.none/) && !shownLike(/store\.updates\.held/), shown());
