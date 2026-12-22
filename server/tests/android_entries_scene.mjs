// android_entries_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself): the lists of Android apps follow
// Android's own (QA 0.8.10.3 R5). After Android was removed, turned on again and started, an open Settings → Android kept
// the old one's apps, which didn't open, until the page was left. Here the real Settings page, the launcher's list, a
// Dock with one of them pinned, Store → Installed and the Store's Android page stay on screen while Android is removed,
// started again and lord-droid-wm sweeps the old entries: each follows, with no timer of its own. Texts are their keys.
// Prints "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import { AppWindowContext } from '../../sdk/components.jsx';
import { useLauncherApps } from '../../sdk/apps.js';
import { useDockEntries } from '../../sdk/dock.js';
import { settings } from '../../sdk/settings.js';
import { refreshAndroidSys } from '../../sdk/androidsys.js';
import { startAndroidStore, load, state as storeState } from '../../sdk/androidstore.js';
import { startAndroidWatch } from '../../sdk/androidwatch.js';
import { AndroidSettings } from '../../apps/settings/Android.jsx';
import { AndroidInstalled } from '../../apps/store/androidpages.js';

const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 20)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const same = (a, b) => JSON.stringify(a) === JSON.stringify(b);

const { texts, parents, removed } = globalThis.__lordTest;
const inTree = (id, root) => { for (let n = id; n; n = parents.get(n)) { if (removed.has(n)) return false; if (n === root) return true; } return false; };
const idOf = (ref) => (ref.current && typeof ref.current === 'object' ? ref.current.id : ref.current);
const shownIn = (ref, s) => [...texts].some(([id, v]) => v === s && inTree(id, idOf(ref)));

const st = { installed: true, images: true, data: true, running: true, frozen: false, ready: true, memoryMiB: 900, tasks: 5, shared: '' };
let files = ['com.android.settings', 'net.markor', 'org.fossify.notes'];
let record = { 'net.markor': { versionCode: 5, repo: 'fdroid', at: 1 } };
const NAMES = { 'com.android.settings': 'Android settings', 'net.markor': 'Markor', 'org.fossify.notes': 'Fossify Notes', 'org.example.fresh': 'Fresh' };
lord.system = { info: () => ({ user: 'test', arch: 'x86_64', admin: true, memTotalKB: 8000000, memAvailableKB: 4000000, cores: 4 }), cpuTimes: () => [100, 50] };
lord.apps = { linux: () => files.map((p) => ({ id: `waydroid.${p}`, name: NAMES[p], comment: '', categories: 'X-LordOS-Android;', icon: '', androidVersion: 1 })), flatpak: () => [], lastError: () => '' };
lord.android = {
  state: () => ({ ...st }),
  sync: () => ({ req: 1 }),
  store: new Proxy({ available: () => true, repos: () => [], catalog: () => [], categories: () => ({}), device: () => ({ arch: 'x86_64', sdk: 36 }),
    installed: () => record, take: () => [] }, { get: (o, k) => (k in o ? o[k] : () => undefined) }),
};
// lord.fs.watch: one watch per folder; changed() is the kernel's event
const watches = new Map();
let watchId = 0, refuse = false;
lord.fs = { home: () => '/home/test', free: () => ({ total: 1e12, free: 1e12 }), list: () => [], stat: () => { throw new Error('fs.notFound'); },
  watch: (path, fn) => { if (refuse) throw new Error('fs.watchRemote'); watches.set(++watchId, { path, fn }); return watchId; }, unwatch: (id) => watches.delete(id) };
const APPS_DIR = '/home/test/.local/share/applications';
const watching = () => [...watches.values()].filter((w) => w.path === APPS_DIR).length;
const changed = async (ev = {}) => { for (const w of [...watches.values()]) if (w.path === APPS_DIR) w.fn({ changed: true, overflow: false, gone: false, ...ev }); await flush(); };

settings.set({ dockPinned: ['desktop:waydroid.net.markor'], loginApps: [] });
let launcher = [], dockIds = [];
const Launcher = () => { launcher = useLauncherApps({ grid: true }).filter((a) => a.android).map((a) => a.android.pkg).sort(); return null; };
const Dock = () => { dockIds = useDockEntries([]).map((e) => e.id).filter((x) => /waydroid/.test(x)); return null; };
let installedPage = [];
const Installed = () => { installedPage = useLauncherApps({ all: true }).filter((a) => a.android).map((a) => a.android.pkg).sort(); return null; };     // Store → Installed's list
const page = React.createRef(), store = React.createRef();

refreshAndroidSys();
startAndroidWatch();
startAndroidStore();
load();
rt.render(h(rt.View, { style: { width: 1600, height: 900 } },
  h(rt.View, { ref: page }, h(AppWindowContext.Provider, { value: { id: 'settings-1', args: {} } }, h(AndroidSettings))),
  h(rt.View, { ref: store }, h(AndroidInstalled, { onOpen: () => {} })),
  h(Launcher), h(Dock), h(Installed)));
await flush();
const all = ['com.android.settings', 'net.markor', 'org.fossify.notes'];
check('before: Settings lists them', shownIn(page, 'Markor') && shownIn(page, 'Fossify Notes'));
check('before: the launcher, the Dock and the Store too', same(launcher, all) && same(dockIds, ['desktop:waydroid.net.markor']) && same(installedPage, all)
  && shownIn(store, 'Markor'), JSON.stringify({ launcher, dockIds, installedPage }));
check('the entries\' folder is watched once while Android runs', watching() === 1, `${watching()}`);

// removed: its data and its packages go; the entries stay in the home (that folder is protected)
Object.assign(st, { installed: false, images: false, data: false, running: false, ready: false });
record = {};
refreshAndroidSys();
await flush();
check('removed: no list has them', !shownIn(page, 'Markor') && !launcher.length && !dockIds.length && !installedPage.length, JSON.stringify({ launcher, dockIds, installedPage }));
check('removed: the Store\'s Android page neither, its record forgotten', !shownIn(store, 'Markor') && !Object.keys(storeState.get().record).length, JSON.stringify(storeState.get().record));
check('removed: nothing is watched', watching() === 0, `${watching()}`);

// turned on again and started: the old entries are still there until lord-droid-wm's first sync
Object.assign(st, { installed: true, images: true });
refreshAndroidSys();
await flush();
check('on, not started: nothing yet', !launcher.length && !shownIn(page, 'Markor'));
Object.assign(st, { data: true, running: true, ready: true });
refreshAndroidSys();
await flush();
check('started: watched again', watching() === 1, `${watching()}`);
files = ['com.android.settings'];
await changed();
check('swept: Settings', !shownIn(page, 'Markor') && !shownIn(page, 'Fossify Notes'));
check('swept: the launcher', same(launcher, ['com.android.settings']), JSON.stringify(launcher));
check('swept: the Dock\'s pinned one', !dockIds.length, JSON.stringify(dockIds));
check('swept: Store → Installed', same(installedPage, ['com.android.settings']), JSON.stringify(installedPage));
check('swept: the Store\'s Android page', !shownIn(store, 'Markor') && same(storeState.get().launcher.map((e) => e.pkg), ['com.android.settings']), JSON.stringify(storeState.get().launcher));

// an app installed inside Android (another store's): it comes by itself, everywhere
files = ['com.android.settings', 'org.example.fresh'];
await changed();
check('an app installed inside Android shows', shownIn(page, 'Fresh') && launcher.includes('org.example.fresh') && storeState.get().launcher.some((e) => e.pkg === 'org.example.fresh'));

// the folder replaced: resolved again at Android's next change of state
await changed({ gone: true });
check('the folder is gone: not watched', watching() === 0, `${watching()}`);
st.memoryMiB = 901;
refreshAndroidSys();
await flush();
check('and watched again at the next reading', watching() === 1, `${watching()}`);

// a folder that can't be watched (a home on the network): each change of state reads the list
st.running = false; refreshAndroidSys(); await flush();
check('stopped: not watched, still listed', watching() === 0 && launcher.includes('org.example.fresh'), `${watching()}`);
refuse = true;
st.running = true; refreshAndroidSys(); await flush();
files = ['com.android.settings'];
st.memoryMiB = 950; refreshAndroidSys(); await flush();
check('not watchable: read at a change of state', watching() === 0 && same(launcher, ['com.android.settings']), JSON.stringify(launcher));
rt.render(null);
await flush();
process.exit(0);
