// power_updating_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself): Restart… while dpkg is installing
// (0.8.10.3). The dialog says so, promises no countdown, and the clock never restarts the computer: only the person
// does. Without an update it counts down and restarts as before. Prints "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import { PowerDialog, powerAsk, askPower } from '../../sdk/power.jsx';

const { parents, texts, removed } = globalThis.__lordTest;
const wait = (ms) => new Promise((res) => setTimeout(res, ms));
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const shown = (k) => [...texts].some(([id, s]) => String(s).includes(k) && inTree(id));

// the dialog's own log line isn't a result of this scene
const log = console.log;
console.log = (...a) => { if (!String(a[0]).startsWith('power: ')) log(...a); };

const sent = [];
globalThis.lord.session = { ...(globalThis.lord.session || {}), managed: () => true, onMonitor: () => true, power: (a) => { sent.push(a); return true; } };
let busy = true;
globalThis.lord.pkg = { ...(globalThis.lord.pkg || {}), installing: () => busy };
rt.render(React.createElement(PowerDialog));
await wait(20);

askPower('reboot');
await wait(60);
check('it says updates are being installed', shown('power.updating'));
check('and promises no restart by itself', !shown('power.restartCountdown'));
powerAsk.set((p) => ({ ...p, until: Date.now() - 1 }));
await wait(400);
check('the clock ran out: cancelled, nothing sent', powerAsk.get() === null && sent.length === 0, JSON.stringify([powerAsk.get(), sent]));

busy = false;
askPower('reboot');
await wait(60);
check('no update: the countdown, no warning', shown('power.restartCountdown') && !shown('power.updating'));
busy = true;                                    // an update starts while the dialog is open
powerAsk.set((p) => ({ ...p, until: Date.now() - 1 }));
await wait(400);
check('an update that started meanwhile: cancelled too', powerAsk.get() === null && sent.length === 0, JSON.stringify(sent));

busy = false;
askPower('poweroff');
await wait(60);
powerAsk.set((p) => ({ ...p, until: Date.now() - 1 }));
await wait(400);
check('no update: it shuts down', sent.join() === 'poweroff', JSON.stringify(sent));
process.exit(0);
