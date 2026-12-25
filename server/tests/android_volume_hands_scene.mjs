// android_volume_hands_scene.mjs — the scene of `node tests/menubar_test.mjs android_volume_hands_scene.mjs` (security
// review, 2026-12-25): Settings → Android's "Save in ~/Android" switch is the person's at every Hands level, `full`
// included, and the choice is root's record (android-volume), as the microphone's: an agent's click or set_value asks root
// nothing; nothing of it is in the settings; and neither an edited settings file nor android-start's argument turns it back
// on. Off, the page says where the files are. Prints "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import { settings } from '../../sdk/settings.js';
import { t } from '../../sdk/i18n.js';
import { refreshAndroidSys, restartAndroid } from '../../sdk/androidsys.js';
import { AndroidSettings } from '../../apps/settings/Android.jsx';

const { texts, removed, parents } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 10)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);

// an AI agent at `full`: lord-server's lord.hands.injecting() while it injects the agent's input, agentOpen() at `full`
let agent = false;
const refusals = [];
lord.hands = { injecting: () => agent, agentOpen: () => true, refuseInput: (w) => { refusals.push(w); } };
const root = { wanted: true, running: false };
lord.android = { state: () => ({ installed: true, images: true, running: root.running, frozen: false, ready: root.running, memoryMiB: 900, tasks: 1,
  microg: false, microgSupported: false, mic: false, volume: root.running ? 'on' : '', volumeSupported: true, volumeWanted: root.wanted }) };
const asked = [];
let adminId = 0;
lord.admin = {
  available: () => true,
  request: (action, arg) => {
    const id = ++adminId;
    asked.push(`${action} ${arg}`.trim());
    if (action === 'android-volume') root.wanted = arg === 'on';
    setTimeout(() => globalThis.__lordAdmin(id, 'OK', ''), 0);
    return id;
  },
};
refreshAndroidSys();

let top = null;
rt.render(h(rt.View, { ref: (n) => { top = n; } }, h(AndroidSettings)));
await flush();

// the switch right after the row's label (depth first: the label's text, then the row's controls)
const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const volSwitch = () => {
  const label = t('android.volume.use');
  let seen = false, found = null;
  (function walk(n, d) {
    if (!n || d > 300 || found) return;
    if (n.type === 'raw' && n.text === label && inTree(n.id)) seen = true;
    if (seen && n.props && n.props.accessibilityRole === 'switch') { found = n; return; }
    for (let c = n.first; c; c = c.next) walk(c, d + 1);
  })(top, 0);
  return found;
};
// injecting() is true only while lord-server delivers the agent's event: the agent's flag ends right after the
// synchronous dispatch, before anything awaited (a guard that ran later would not see it)
const click = async (n, asAgent = false) => {
  agent = asAgent;
  try { __lordEvent('down', n.id, 1, 1, 0); __lordEvent('up', n.id, 1, 1, 0); } finally { agent = false; }
  await flush();
};

const asksVolume = () => asked.filter((a) => a.startsWith('android-volume'));
const says = (key) => [...texts.values()].some((s) => s === t(key));
const sw = volSwitch();
check('the switch is on the page', !!sw);
if (sw) {
  check('it is never an agent\'s (handsDeny \'never\')', sw.props.handsDeny === 'never', String(sw.props.handsDeny));
  check('on to begin with (root keeps no "off")', sw.props.accessibilityState?.checked === true);
  await click(sw);
  check('the person\'s click turns it off: root keeps it', !root.wanted && asksVolume().join() === 'android-volume off', JSON.stringify(asked));
  check('nothing of it in the settings', !('volume' in (settings.get()?.android || {})), JSON.stringify(settings.get()?.android));
  check('the switch shows root\'s choice', volSwitch()?.props.accessibilityState?.checked === false);
  check('off, the page says where the files are', says('android.volume.stays'));

  asked.length = 0;
  await click(volSwitch(), true);
  agent = true;
  try { volSwitch().props.handsSetValue('on'); } catch (e) { /* refused */ } finally { agent = false; }
  await flush();
  check('an agent\'s click and set_value ask root nothing', !root.wanted && !asksVolume().length, JSON.stringify(asked));
  check('refused as person-only', refusals.includes('person-only'), JSON.stringify(refusals));

  // a settings file edited or lost: the switch stays root's, and the start's argument carries nothing of it
  settings.set((s) => ({ ...s, android: { ...(s.android || {}), volume: true } }));
  await flush();
  check('an edited settings file does not turn it on', volSwitch()?.props.accessibilityState?.checked === false);
  restartAndroid().catch(() => {});
  await flush();
  const starts = asked.filter((a) => a.startsWith('android-start'));
  check('android-start is asked with no word of it', starts.length === 1 && !/volume/.test(starts[0]), JSON.stringify(asked));
}
rt.render(null);
await flush();
process.exit(0);
