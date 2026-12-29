// settings_quiet_scene.mjs — the scene of tests/menubar_test.mjs settings_quiet_scene.mjs (not run by itself): what LordOS
// notes down by itself while windows open, move and close (session restore's list, each window's last place) never draws
// the desktop again. Opening a window wrote both about 0.75 s later, and each time every bar item, the menu bar and the
// theme's root (useDockEntries) rendered: two runs of the main thread for the whole desktop, found by wltiming as a frame
// 53 ms late. Nor is anything that listens to the settings (the menus, the cube, the keyboard…: some 90 in Lord Flow) told of
// it: counted here, not timed. They are saved all the same. Any other setting still renders who shows it, and nobody loses a change that comes with one of those.
// Prints one line per check: "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import { readFileSync, readdirSync } from 'node:fs';
import * as rt from '@lordos/runtime';
import { settings, useSettings, useTrackedSettings, useDockEntries } from '../../sdk/index.js';

const h = React.createElement;
const flush = async () => { for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);

const n = { all: 0, one: 0, spread: 0, dock: 0 }, last = {};
const All = () => { const [s] = useSettings(); n.all++; last.all = s.accent; return null; };
const One = () => { const [s] = useTrackedSettings(); n.one++; last.one = s.accent; return null; };
const Spread = () => { const [s] = useTrackedSettings(); n.spread++; last.spread = { ...s }.accent; return null; };
const Dock = () => { useDockEntries(['files']); n.dock++; return null; };
rt.render(h(rt.View, null, h(All), h(One), h(Spread), h(Dock)));
await flush();
const during = async (patch) => { const b = { ...n }; settings.set(patch); await flush(); return Object.keys(n).filter((k) => n[k] !== b[k]).join(' '); };

let r = await during({ sessionSaved: { clean: false, windows: [{ id: 'app:files', f: [1, 2, 3, 4] }], active: 0 } });
check('the session saved for its restore draws nothing', r === '', r);
r = await during({ windowPlaces: { 'app:files': { x: 1, y: 2, w: 300, h: 200 } } });
check('a window\'s place remembered draws nothing', r === '', r);
r = await during({ packagedSeen: ['test.app'] });
check('the packaged apps seen draw nothing', r === '', r);
check('both are in the settings', settings.get().sessionSaved.windows.length === 1 && settings.get().windowPlaces['app:files'].w === 300);
r = await during({ accent: 'test-a' });
check('another setting draws who shows it', r === 'all one spread dock' && last.all === 'test-a' && last.one === 'test-a' && last.spread === 'test-a', `${r} ${JSON.stringify(last)}`);
r = await during({ accent: 'test-b', sessionSaved: null });
check('one that comes with a saved session too', r === 'all one spread dock' && last.all === 'test-b' && last.one === 'test-b' && last.spread === 'test-b', `${r} ${JSON.stringify(last)}`);
r = await during({ storeSidebar: 123 });
check('a setting nobody reads by name: only who takes them all', r === 'all spread dock', r);

// those who listen: counted
let calls = 0;
const saves = [], off = Array.from({ length: 50 }, () => settings.subscribe(() => { calls++; })), save = lord.settings.save;
lord.settings.save = (t) => { saves.push(t); return true; };
settings.set({ windowPlaces: { 'app:files': { x: 9, y: 9, w: 300, h: 200 } } });
settings.set({ sessionSaved: { clean: false, windows: [], active: 7 } });
settings.set({ packagedSeen: ['other.app'] });
check('nobody who listens to the settings is told of the three', calls === 0, calls);
for (let i = 0; i < 100 && !saves.length; i++) await new Promise((res) => setTimeout(res, 20));
const file = JSON.parse(saves[0] || '{}');
check('and the three are saved, once', saves.length === 1 && file.windowPlaces?.['app:files']?.x === 9 && file.sessionSaved?.active === 7 && file.packagedSeen?.[0] === 'other.app', `${saves.length} ${String(saves[0]).slice(0, 80)}`);
settings.set({ accent: 'test-c', windowPlaces: null });
check('each is told once of another setting that comes with one', calls === 50 && settings.get().windowPlaces === null, calls);
off.forEach((f) => f());
settings.set({ accent: 'test-d' });
check('and no more once it stops listening', calls === 50, calls);
lord.settings.save = save;

// the whole store with no selector goes around all this: the SDK's shell parts use the hooks
const dir = new URL('../sdk/', `file://${process.cwd()}/`).pathname;
const direct = readdirSync(dir).filter((f) => /\.jsx?$/.test(f) && f !== 'studio.jsx' && /useStore\(settings\)/.test(readFileSync(dir + f, 'utf8')));
check('no part of the shell subscribes to the bare store', direct.length === 0, direct.join(' '));
process.exit(0);
