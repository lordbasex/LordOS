// android_net_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself): Android without a network says so
// (sdk/androidsys.js, lord.android.state().net): one notice per run, never while it starts or is paused, while the
// computer is offline or while the person's firewall blocks Android, and Settings → Android's "Network" row with what to
// do. Texts are their keys (no catalogs). Prints "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import { AppWindowContext } from '../../sdk/components.jsx';
import * as AS from '../../sdk/androidsys.js';
import { notifications } from '../../sdk/notify.js';
import { AndroidSettings } from '../../apps/settings/Android.jsx';

const { texts, parents, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 20)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const shown = (s) => [...texts].some(([id, v]) => v === s && inTree(id));

const st = { installed: true, images: true, data: true, running: false, frozen: false, ready: false, memoryMiB: 900, tasks: 300, shared: 'on', net: '' };
let routes = [{ family: 4, dst: 'default', gateway: '192.0.2.1', dev: 'eth0' }];
let rule = null;
const flags = new Set(), asked = [];
lord.system = { info: () => ({ user: 'test', arch: 'x86_64', admin: true, memTotalKB: 8000000, memAvailableKB: 4000000, cores: 4 }), cpuTimes: () => [100, 50] };
lord.android = { state: () => ({ ...st }), store: new Proxy({ available: () => true }, { get: (o, k) => (k in o ? o[k] : () => undefined) }) };
lord.net = { routes: () => routes, interfaces: () => [], dns: () => ({ servers: [] }) };
lord.fw = new Proxy({ appRule: (app) => { asked.push(app); return rule; }, blocks: (app, f) => flags.has(f), status: () => null, poll: () => ({ counts: {}, events: [] }) },
  { get: (o, k) => (k in o ? o[k] : () => undefined) });
const said = () => notifications.get().filter((n) => n.title === 'android.net.title').length;
const look = () => { AS.refreshAndroidSys(); return said(); };

check('stopped: nothing', look() === 0 && AS.androidNetRow() === '');
Object.assign(st, { running: true, net: 'starting' });
check('starting: nothing', look() === 0 && AS.androidNetRow() === 'starting', AS.androidNetRow());
st.net = 'off';
check('off while Android still starts: waits', look() === 0);
st.ready = true;
check('off: said once', look() === 1 && look() === 1, String(said()));
const n = notifications.get().find((x) => x.title === 'android.net.title');
check('off: with what to do', !!n && n.body === 'android.net.off', JSON.stringify(n));

rt.render(h(rt.View, { style: { width: 900, height: 700 } },
  h(AppWindowContext.Provider, { value: { id: 'settings-1', args: {} } }, h(AndroidSettings))));
await flush();
check('Settings: the row and what to do', shown('shell.cc.network') && shown('android.net.state.off') && shown('android.net.off'));
st.net = 'on';
look(); await flush();
check('Settings: on', shown('network.status.connected') && !shown('android.net.off'));
st.net = '';
look(); await flush();
check('Settings: an older launcher, no row', !shown('shell.cc.network'));

const again = () => { Object.assign(st, { running: false, ready: false, net: '' }); look(); Object.assign(st, { running: true, ready: true, net: 'off' }); };
again(); routes = [{ family: 4, dst: '10.0.0.0/8' }];
check('the computer is offline: not said', look() === 1 && AS.androidNetRow() === 'offline', AS.androidNetRow());
routes = [{ family: 4, dst: 'default' }];
check('back online: said', look() === 2);
again(); rule = 'deny';
check('blocked in the firewall: not said', look() === 2 && AS.androidNetRow() === 'blocked' && asked.every((a) => a === 'lordos:android'), JSON.stringify([said(), asked]));
await flush();
check('Settings: says where it is blocked', shown('android.net.state.blocked') && !shown('android.net.off'));
rule = null; flags.add('no-internet');
check('no internet for Android in the firewall: not said', look() === 2);
flags.clear();
for (const junk of ['OFF', 'off ', 'offline', 5, null, { off: 1 }]) { again(); st.net = junk; look(); }
check('anything else: nothing', said() === 2 && AS.androidNetRow() === '', String(said()));
process.exit(0);
