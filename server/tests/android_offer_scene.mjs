// android_offer_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself): Android is offered only where it
// really is (QA RC1-01, 0.8.10.2-beta RC1). A release without Android offered the Store's 6090 Android apps and Settings'
// "Turn on" switch on any x86-64 computer, and turning it on could only fail (the images' 404, then "no package named
// lordos-bridge-android"). Now: on x86-64 with lordos-bridge-android neither installed nor carried by a source
// (lord.android.store.available() false), Settings → Android says "Soon" with no switch, the switch's code downloads
// nothing, and the Store keeps its "Soon" row; once a source carries the package (or it is installed) the switch and
// the Store's Android apps come back without a new session. Texts are their keys (no catalogs).
// Prints "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import { AppWindowContext } from '../../sdk/components.jsx';
import * as AS from '../../sdk/androidsys.js';
import { startAndroidStore, state as storeState } from '../../sdk/androidstore.js';
import { AndroidSettings } from '../../apps/settings/Android.jsx';

const { texts, parents, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 20)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const shown = (s) => [...texts].some(([id, v]) => v === s && inTree(id));

const { refreshAndroidSys, turnOnAndroid, androidSys } = AS;
// read through the namespace so the scene builds (and fails its checks) on code without androidOfferNow
const androidOfferNow = () => (typeof AS['androidOfferNow'] === 'function' ? AS['androidOfferNow']() : 'missing');

const st = { installed: false, images: false, running: false, frozen: false, ready: false, memoryMiB: 0, tasks: 0, shared: '' };
let offeredBySource = false;
const asked = [];
lord.system = { info: () => ({ user: 'test', arch: 'x86_64', admin: true, memTotalKB: 8000000, memAvailableKB: 4000000, cores: 4 }), cpuTimes: () => [100, 50] };
lord.android = {
  state: () => ({ ...st }),
  // js_androidstore.c f_available: x86-64, the helpers, and lord-droid installed or the package in the index
  store: new Proxy({ available: () => st.installed || offeredBySource, repos: () => [], catalog: () => [], categories: () => ({}),
    device: () => ({ arch: 'x86_64', sdk: 36 }), installed: () => ({}), take: () => [] }, { get: (o, k) => (k in o ? o[k] : () => undefined) }),
};
lord.admin = new Proxy({ available: () => true, request: (action, arg) => { asked.push(`${action} ${arg}`); return 0; } },
  { get: (o, k) => (k in o ? o[k] : () => undefined) });

// 1. x86-64, nothing installed, no source carries the bridge: in development here
refreshAndroidSys();
check('not offered: androidSys.offered false', androidSys.get().offered === false, JSON.stringify(androidSys.get()));
check('not offered: Settings mode soon', androidOfferNow() === 'soon', androidOfferNow());
rt.render(h(rt.View, { style: { width: 900, height: 700 } },
  h(AppWindowContext.Provider, { value: { id: 'settings-1', args: {} } }, h(AndroidSettings))));
await flush();
check('Settings → Android: the coming-soon note', shown('android.settings.soon'));
check('Settings → Android: no switch (its hint is gone)', !shown('android.settings.turnOnHint'));
check('Settings → Android: says Soon', shown('store.soon'));
let err = null;
try { await turnOnAndroid(); } catch (e) { err = e; }
check('turnOnAndroid refuses and downloads nothing', !!err && asked.length === 0, JSON.stringify({ err: err && err.message, asked }));
startAndroidStore();
await flush();
check('Store: no Android source (its "Soon" row stays)', storeState.get().available === false, JSON.stringify(storeState.get().available));

// 2. a source carries lordos-bridge-android now (the later Android release): the switch and the Store come back
offeredBySource = true;
refreshAndroidSys();
await flush();
check('offered by a source: Settings mode off (the switch)', androidOfferNow() === 'off', androidOfferNow());
check('offered by a source: the switch is shown', shown('android.settings.turnOnHint') && !shown('android.settings.soon'));
check('offered by a source: the Store starts its Android apps', storeState.get().available === true, JSON.stringify(storeState.get().available));

// 3. installed (the maintainer's PC), no source carries it: still offered
offeredBySource = false;
st.installed = true;
refreshAndroidSys();
await flush();
check('installed, no source: still offered', androidSys.get().offered === true && androidOfferNow() === 'off', androidOfferNow());
st.images = true;
refreshAndroidSys();
await flush();
check('installed with its images: on', androidOfferNow() === 'on', androidOfferNow());

// 4. arm64: why, never "Soon"
lord.system.info = () => ({ user: 'test', arch: 'aarch64', admin: true });
st.installed = false; st.images = false;
refreshAndroidSys();
check('arm64: needsPc', androidOfferNow() === 'needsPc', androidOfferNow());
rt.render(null);
await flush();
process.exit(0);
