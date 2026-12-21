// android_mic_hands_scene.mjs — the scene of `node tests/focus_scene_test.mjs android_mic_hands_scene.mjs` (Claude
// Security F1, 2026-12-21): Settings → Android's microphone switch is the person's at every Hands level, `full`
// included. The real page (apps/settings/Android.jsx) over a stub Android that runs and a stub admin helper that records
// what it is asked. The switch carries handsDeny 'never' (lord-server's gate refuses it at `full`, which reaches a
// person-only page); and an AI agent's click or set_value that still reached it saves nothing and asks root nothing
// (settings.android.mic is what android-start passes to root as mic=on, so a saved-then-refused switch would reach
// Android at its next start). The person's own click still turns it on. Prints "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import { settings } from '../../sdk/settings.js';
import { t } from '../../sdk/i18n.js';
import { refreshAndroidSys } from '../../sdk/androidsys.js';
import { AndroidSettings } from '../../apps/settings/Android.jsx';

const { texts, removed, parents } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 10)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);

// an AI agent at `full`: lord-server's lord.hands.injecting() while it injects the agent's input, agentOpen() at `full`
let agent = false;
const refusals = [];
lord.hands = { injecting: () => agent, agentOpen: () => true, refuseInput: (w) => { refusals.push(w); } };
lord.android = { state: () => ({ installed: true, images: true, running: true, frozen: false, ready: true, memoryMiB: 900, tasks: 1, microg: false, microgSupported: false }) };
const asked = [];
let adminId = 0;
lord.admin = {
  available: () => true,
  request: (action, arg) => { const id = ++adminId; asked.push(`${action} ${arg}`.trim()); setTimeout(() => globalThis.__lordAdmin(id, 'OK', ''), 0); return id; },
};
refreshAndroidSys();

let root = null;
rt.render(h(rt.View, { ref: (n) => { root = n; } }, h(AndroidSettings)));
await flush();

// the switch right after the microphone row's label (depth first: the label's text, then the row's controls)
const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const micSwitch = () => {
  const label = t('android.settings.mic');
  let seen = false, found = null;
  (function walk(n, d) {
    if (!n || d > 300 || found) return;
    if (n.type === 'raw' && n.text === label && inTree(n.id)) seen = true;
    if (seen && n.props && n.props.accessibilityRole === 'switch') { found = n; return; }
    for (let c = n.first; c; c = c.next) walk(c, d + 1);
  })(root, 0);
  return found;
};
const mic = () => settings.get()?.android?.mic === true;
const click = async (n) => { __lordEvent('down', n.id, 1, 1, 0); __lordEvent('up', n.id, 1, 1, 0); await flush(); };

const sw = micSwitch();
check('the microphone switch is on the page', !!sw, [...texts.values()].filter((s) => /micro/i.test(s)).join(' | '));
if (sw) {
  check('it is never an agent\'s (handsDeny \'never\': lord-server refuses it at every level, full included)', sw.props.handsDeny === 'never', String(sw.props.handsDeny));
  check('off to begin with', !mic() && sw.props.accessibilityState?.checked === false);

  // the agent's click: nothing saved, nothing asked of root, the refusal said in the person-only word
  agent = true;
  await click(sw);
  agent = false;
  await flush();
  check('an agent\'s click saves nothing (android.mic stays off)', !mic(), JSON.stringify(settings.get()?.android));
  check('and asks root nothing (no android-mic)', !asked.some((a) => a.startsWith('android-mic')), JSON.stringify(asked));
  check('refused as person-only', refusals.includes('person-only'), JSON.stringify(refusals));

  // the agent's set_value (the switch's handsSetValue flips it)
  agent = true;
  try { micSwitch().props.handsSetValue('on'); } catch (e) { /* refused */ }
  await flush();
  agent = false;
  await flush();
  check('an agent\'s set_value saves nothing either', !mic(), JSON.stringify(settings.get()?.android));
  check('and asks root nothing', !asked.some((a) => a.startsWith('android-mic')), JSON.stringify(asked));

  // the person's own click turns it on, live (Android runs: android-mic on)
  await click(micSwitch());
  await flush();
  check('the person\'s own click turns it on', mic(), JSON.stringify(settings.get()?.android));
  check('and applies it to the running Android (android-mic on)', asked.includes('android-mic on'), JSON.stringify(asked));
}
rt.render(null);
await flush();
process.exit(0);
