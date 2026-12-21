// android_mic_hands_scene.mjs — the scene of `node tests/focus_scene_test.mjs android_mic_hands_scene.mjs` (Claude
// Security F1, 2026-12-21): Settings → Android's microphone switch is the person's at every Hands level, `full`
// included. The real page (apps/settings/Android.jsx) over a stub Android and a stub admin helper that records what it
// is asked and keeps the microphone choice as root does (android-mic, X28: lord.android.state().mic). The switch carries
// handsDeny 'never' (lord-server's gate refuses it at `full`, which reaches a person-only page); an AI agent's click or
// set_value that still reached it asks root nothing and saves nothing in the settings. The person's own click turns it
// on, with Android stopped too (root keeps the choice for the next start). And migration 12's carry: an older version's
// saved choice (micCarry) is handed to root once (android-mic on), never for an agent's input.
// Prints "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import { settings } from '../../sdk/settings.js';
import { t } from '../../sdk/i18n.js';
import { refreshAndroidSys, carryMicChoice } from '../../sdk/androidsys.js';
import { AndroidSettings } from '../../apps/settings/Android.jsx';

const { texts, removed, parents } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 10)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);

// an AI agent at `full`: lord-server's lord.hands.injecting() while it injects the agent's input, agentOpen() at `full`
let agent = false;
const refusals = [];
lord.hands = { injecting: () => agent, agentOpen: () => true, refuseInput: (w) => { refusals.push(w); } };
const root = { mic: false, running: false };
lord.android = { state: () => ({ installed: true, images: true, running: root.running, frozen: false, ready: root.running, memoryMiB: 900, tasks: 1,
  microg: false, microgSupported: false, mic: root.mic }) };
const asked = [];
let adminId = 0;
lord.admin = {
  available: () => true,
  request: (action, arg) => {
    const id = ++adminId;
    asked.push(`${action} ${arg}`.trim());
    if (action === 'android-mic') root.mic = arg === 'on';
    setTimeout(() => globalThis.__lordAdmin(id, 'OK', ''), 0);
    return id;
  },
};
refreshAndroidSys();

let top = null;
rt.render(h(rt.View, { ref: (n) => { top = n; } }, h(AndroidSettings)));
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
  })(top, 0);
  return found;
};
// what an agent must never change: root's choice, and nothing of it in the settings (android-start used to read those)
const mic = () => root.mic || settings.get()?.android?.mic === true;
// injecting() is true only while lord-server delivers the agent's event: the agent's flag ends right after the
// synchronous dispatch, before anything awaited (a guard that ran later would not see it)
const click = async (n, asAgent = false) => {
  agent = asAgent;
  try { __lordEvent('down', n.id, 1, 1, 0); __lordEvent('up', n.id, 1, 1, 0); } finally { agent = false; }
  await flush();
};

const sw = micSwitch();
check('the microphone switch is on the page', !!sw, [...texts.values()].filter((s) => /micro/i.test(s)).join(' | '));
if (sw) {
  check('it is never an agent\'s (handsDeny \'never\': lord-server refuses it at every level, full included)', sw.props.handsDeny === 'never', String(sw.props.handsDeny));
  check('off to begin with', !mic() && sw.props.accessibilityState?.checked === false);

  // the agent's click: nothing saved, nothing asked of root, the refusal said in the person-only word
  await click(sw, true);
  check('an agent\'s click saves nothing (android.mic stays off)', !mic(), JSON.stringify(settings.get()?.android));
  check('and asks root nothing (no android-mic)', !asked.some((a) => a.startsWith('android-mic')), JSON.stringify(asked));
  check('refused as person-only', refusals.includes('person-only'), JSON.stringify(refusals));

  // the agent's set_value (the switch's handsSetValue flips it)
  agent = true;
  try { micSwitch().props.handsSetValue('on'); } catch (e) { /* refused */ } finally { agent = false; }
  await flush();
  check('an agent\'s set_value saves nothing either', !mic(), JSON.stringify(settings.get()?.android));
  check('and asks root nothing', !asked.some((a) => a.startsWith('android-mic')), JSON.stringify(asked));

  // the person's own click turns it on, Android stopped: root keeps the choice (android-mic on), nothing in the settings
  await click(micSwitch());
  await flush();
  await new Promise((res) => setTimeout(res, 50));
  await flush();
  check('the person\'s own click turns it on, Android stopped (root keeps it)', root.mic && asked.includes('android-mic on'), JSON.stringify(asked));
  check('nothing of it in the settings', !('mic' in (settings.get()?.android || {})), JSON.stringify(settings.get()?.android));
  check('the switch shows root\'s choice', micSwitch()?.props.accessibilityState?.checked === true);
}

// migration 12's carry: an older version's choice (remembered for this session only), handed to root once; never for
// an agent's input, and the memory is not taken by the agent's try
root.mic = false;
asked.length = 0;
let carried = true;
const take = () => { const v = carried; carried = false; return v; };
agent = true;
check('carry: never for an agent\'s input', (await carryMicChoice(take)) === false && !asked.length && carried, JSON.stringify(asked));
agent = false;
check('carry: handed to root (android-mic on)', (await carryMicChoice(take)) === true && asked.join() === 'android-mic on' && root.mic, JSON.stringify(asked));
check('carry: once (a second call asks nothing)', (await carryMicChoice(take)) === false && asked.length === 1, JSON.stringify(asked));
check('carry: nothing of it in the settings', !('mic' in (settings.get()?.android || {})) && !('micCarry' in (settings.get()?.android || {})), JSON.stringify(settings.get()?.android));
rt.render(null);
await flush();
process.exit(0);
