// display_off_scene.mjs — a scene of tests/textfield_menu_test.mjs (GitHub #406; not run by itself): Settings → Displays'
// "Use this display" (apps/settings/Displays.jsx over sdk/hardware.jsx). A display is turned off, asked about for 15
// seconds, and comes back unless it is kept; one that is off has its switch in a list of its own; the last one on can't be
// turned off. Prints one line per check: "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import '@lordos/sdk';
import { card, tell } from './display_off_scene_stubs.js';
import { displayConfirm, setDisplayOn, applyDisplay, keepDisplay, revertDisplay, DisplayConfirm } from '../../sdk/hardware.jsx';
import { DisplaysSettings } from '../../apps/settings/Displays.jsx';
import prefsEn from '../../assets/locales/en/prefs.json';

const { texts, parents, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); };
const check = (name, got, want) => {
  const g = JSON.stringify(got), w = JSON.stringify(want);
  console.log(g === w ? `ok ${name}` : `FAIL ${name} got ${g}, want ${w}`);
};
const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return parents.has(id); };
const shown = (s) => [...texts].filter(([id, x]) => x === s && inTree(id)).length;
const on = () => card.outs.filter((o) => o.active).map((o) => o.id);
const now = async () => { tell(); await flush(); };
// the clock of the 15 seconds
let ahead = 0;
const realNow = Date.now;
Date.now = () => realNow() + ahead;
const pass = async (ms) => { ahead += ms; await new Promise((res) => setTimeout(res, 300)); await flush(); };

rt.render(h(rt.View, null, h(DisplaysSettings), h(DisplayConfirm)));
await now();
check('the switch is there, with what it does', [shown('Use this display'), shown(prefsEn['display.useHint'])], [1, 1]);

check('turned off: accepted', setDisplayOn(2, false), true);
await now();
check('it is off and asked about', [on(), !!displayConfirm.get(), shown('Keep these display settings?')], [[1, 3], true, 1]);
check('nothing saved yet', card.saved, 0);
check('it has its own switch in the list of the ones off', shown('HDMI-A-1: turned off by you'), 1);
await pass(14000);
check('after 14 seconds, still asked', [on(), !!displayConfirm.get()], [[1, 3], true]);
await pass(1500);
await now();
check('after 15 it comes back by itself', [on(), displayConfirm.get(), card.saved], [[1, 2, 3], null, 0]);
check('and its row is gone', shown('HDMI-A-1: turned off by you'), 0);

setDisplayOn(2, false);
keepDisplay();
await now();
await pass(20000);
check('kept: saved, and it stays off', [on(), card.saved, displayConfirm.get()], [[1, 3], 1, null]);
check('the other one can go too', setDisplayOn(3, false), true);
await now();
check('but never the last one', [setDisplayOn(1, false), on()], [false, [1]]);
check('and the page says why', shown(prefsEn['display.useOnly']), 1);
revertDisplay();
await now();
check('reverted: only the one not kept', on(), [1, 3]);
check('on again: at once, nothing asked', [setDisplayOn(2, true), displayConfirm.get(), on()], [true, null, [1, 2, 3]]);
await now();

// a mode changed and a display turned off within the same 15 seconds: both are undone
card.calls.length = 0;
applyDisplay(card.outs[0], { w: 1280, h: 720, conn: 1 });
setDisplayOn(3, false);
await now();
revertDisplay();
check('both changes are undone', card.calls.slice(-2), [['on', 3], ['mode', 1, 1920, 1080]]);
setDisplayOn(3, false);
await now();
setDisplayOn(3, true);
check('turned on by hand while asked: the question goes', displayConfirm.get(), null);
process.exit(0);
