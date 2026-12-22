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
// requests answered OK on the next turn once answering is on (0: "not sent", the refusals' part of the scene)
let answer = false, nextId = 1;
// refuse: action → the code line its next answers carry (each entry used once per answer while its count lasts)
const refuse = {};
lord.admin = new Proxy({ available: () => true, request: (action, arg) => {
  asked.push(`${action} ${arg}`);
  if (!answer) return 0;
  const id = nextId++;
  const r = refuse[action];
  if (r && r.left > 0) { r.left--; setTimeout(() => globalThis.__lordAdmin(id, 'ERR', r.code), 0); }
  else setTimeout(() => globalThis.__lordAdmin(id, 'OK', ''), 0);
  return id;
} }, { get: (o, k) => (k in o ? o[k] : () => undefined) });
// the package engine's plan and the free space (0.8.10.3: the images are the lordos-android-image package)
const GB = 1024 ** 3;
let freeBytes = 100 * GB;
const planned = [];
lord.pkg = { plan: (o) => { planned.push(JSON.stringify(o)); return { ok: true, items: [], download: 1.2 * GB, installedDelta: 2.6 * GB }; } };
lord.fs = { free: (path) => ({ total: 500 * GB, free: path === '/var/lib' ? freeBytes : 0 }) };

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
check('offered by a source: the switch is shown', (shown('android.settings.turnOnHint') || shown('android.settings.turnOnHintSize')) && !shown('android.settings.soon'));
// 0.8.10.3: the hint says the plan's sizes (never a fixed "about 2 GB")
check('the hint: the plan\'s download and installed size', shown('android.settings.turnOnHintSize') && AS.androidTurnOnSize() !== null
  && AS.androidTurnOnSize().download === 1.2 * GB, JSON.stringify(AS.androidTurnOnSize()));
check('offered by a source: the Store starts its Android apps', storeState.get().available === true, JSON.stringify(storeState.get().available));

// 2b. turning it on: one pkg-install of the launcher and the image package, never the old download (X11), after a
// free-space check against the plan
answer = true;
asked.length = 0;
freeBytes = 2 * GB;
err = null;
try { await turnOnAndroid(); } catch (e) { err = e; }
check('too little space: android.noSpace, nothing asked', !!err && err.code === 'android.noSpace' && asked.length === 0,
  JSON.stringify({ code: err && err.code, params: err && err.params, asked }));
check('too little space: the need is the download, the installed size and 1 GB', !!err && err.params && String(err.params.need) === '5',
  JSON.stringify(err && err.params));
freeBytes = 100 * GB;
err = null;
try { await turnOnAndroid(); } catch (e) { err = e; }
check('turn on: no error', !err, String(err && err.message));
check('turn on: the two packages in one pkg-install, then the binder',
  JSON.stringify(asked) === JSON.stringify(['pkg-install lordos-bridge-android lordos-android-image', 'android-binder ']), JSON.stringify(asked));
check('turn on: planned both before asking', planned.some((x) => x === JSON.stringify({ install: ['lordos-bridge-android', 'lordos-android-image'] })), JSON.stringify(planned));
check('turn on: never the old image download', !asked.some((a) => a.startsWith('android-image-')), JSON.stringify(asked));
// removing completely: android-remove all (data, the others-running check), then the package engine removes both packages
asked.length = 0;
await AS.removeAndroid(true);
check('remove all: android-remove all, then pkg-remove of both packages',
  JSON.stringify(asked) === JSON.stringify(['android-remove all', 'pkg-remove lordos-bridge-android lordos-android-image']), JSON.stringify(asked));
asked.length = 0;
await AS.removeAndroid(false);
check('remove data: no package removed', JSON.stringify(asked) === JSON.stringify(['android-remove data']), JSON.stringify(asked));
// 0.8.10.3 (VM test): dpkg busy. android-remove all refuses before it touches anything: no pkg-remove follows
const noWait = () => Promise.resolve();
asked.length = 0;
refuse['android-remove'] = { code: 'android.pkgBusy', left: 1 };
err = null;
try { await AS.removeAndroid(true, { wait: noWait }); } catch (e) { err = e; }
check('remove all while dpkg is busy: android.pkgBusy, no pkg-remove', !!err && err.code === 'android.pkgBusy'
  && JSON.stringify(asked) === JSON.stringify(['android-remove all']), JSON.stringify({ code: err && err.code, asked }));
// a job that starts between the two: pkg-remove is tried again and then goes through
asked.length = 0;
refuse['pkg-remove'] = { code: 'pkg.dpkgBusy', left: 2 };
err = null;
try { await AS.removeAndroid(true, { wait: noWait }); } catch (e) { err = e; }
check('remove all: a busy pkg-remove is tried again until it works', !err && asked.filter((a) => a.startsWith('pkg-remove')).length === 3,
  JSON.stringify({ err: err && err.code, asked }));
// still busy after every try: android.removePending (the data is gone; the button finishes it later)
asked.length = 0;
refuse['pkg-remove'] = { code: 'pkg.busy', left: 99 };
err = null;
try { await AS.removeAndroid(true, { wait: noWait }); } catch (e) { err = e; }
check('remove all: still busy after the tries: android.removePending', !!err && err.code === 'android.removePending'
  && asked.filter((a) => a.startsWith('pkg-remove')).length === 5, JSON.stringify({ code: err && err.code, asked }));
// any other refusal of pkg-remove is said as it is, never retried
asked.length = 0;
refuse['pkg-remove'] = { code: 'pkg.notInstalled', left: 1 };
err = null;
try { await AS.removeAndroid(true, { wait: noWait }); } catch (e) { err = e; }
check('remove all: another pkg-remove error is not retried', !!err && err.code === 'pkg.notInstalled'
  && asked.filter((a) => a.startsWith('pkg-remove')).length === 1, JSON.stringify({ code: err && err.code, asked }));
delete refuse['pkg-remove'];
answer = false;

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
