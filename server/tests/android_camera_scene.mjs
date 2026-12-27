// android_camera_scene.mjs — the scene of `node tests/menubar_test.mjs android_camera_scene.mjs` (LordOS-bridge X23 and
// X24, docs/ANDROID-CAMERA.md): the real Settings → Android page and sdk/androidcam.js over a stub Android, a stub
// permission file and a stub admin helper. The camera's switch carries handsDeny 'never'; an AI agent's click or
// set_value that still reached it changes no permission and asks root nothing. The person's click allows it, root is
// asked to lend once Android is ready and once only, the capture indicator's row lives exactly as long as lord-server
// says the camera is open, and switching off takes the device back.
// Prints "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import { t } from '../../sdk/i18n.js';
import { refreshAndroidSys } from '../../sdk/androidsys.js';
import { startAndroidCam, androidCameraEvent, androidCamera, refreshAndroidCamera } from '../../sdk/androidcam.js';
import { brokerDevices } from '../../sdk/privacy.js';
import { AndroidSettings } from '../../apps/settings/Android.jsx';

const { texts, removed, parents } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 10)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);

let agent = false;
const refusals = [];
lord.hands = { injecting: () => agent, agentOpen: () => true, refuseInput: (w) => { refusals.push(w); } };
const w = { perm: 'ask', lent: false, on: false, trouble: '' };
const state = () => {
  const allowed = w.perm === 'allow';
  return { supported: true, on: w.on, lend: allowed, lent: w.lent, writer: allowed || w.lent, device: true, missing: '', camera: w.on ? 'Webcam' : '', chosen: '', trouble: w.trouble,
    why: !allowed ? 'off' : !w.lent ? 'waiting' : w.on || w.trouble ? 'reading' : 'ready' };
};
const perms = [];
lord.perms = { ...lord.perms, get: (app, k) => (app === 'android' && k === 'camera' ? w.perm : 'ask'), list: () => ({}),
  set: (app, k, v) => { perms.push(`${app} ${k} ${v}`); if (app === 'android' && k === 'camera') w.perm = v; return true; } };
lord.android = { state: () => ({ installed: true, images: true, running: true, frozen: false, ready: true, memoryMiB: 900, tasks: 1, microg: false, microgSupported: false, mic: false }),
  camera: state, cameraLent: (on) => { w.lent = !!on; }, cameraChoose: () => {} };
const asked = [];
let adminId = 0, refuse = '';
lord.admin = {
  available: () => true,
  request: (action, arg) => {
    const id = ++adminId;
    asked.push(`${action} ${arg}`.trim());
    setTimeout(() => globalThis.__lordAdmin(id, refuse ? 'ERR' : 'OK', refuse), 0);
    return id;
  },
};
const cameraAsks = () => asked.filter((a) => a.startsWith('android-camera'));
refreshAndroidSys();
startAndroidCam();

let top = null;
rt.render(h(rt.View, { ref: (n) => { top = n; } }, h(AndroidSettings)));
await flush();
const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const shows = (text) => { let hit = false; (function walk(n, d) { if (!n || d > 300 || hit) return; if (n.type === 'raw' && n.text === text && inTree(n.id)) { hit = true; return; } for (let c = n.first; c; c = c.next) walk(c, d + 1); })(top, 0); return hit; };
const camSwitch = () => {
  const label = t('android.camera.label');
  let seen = false, found = null;
  (function walk(n, d) {
    if (!n || d > 300 || found) return;
    if (n.type === 'raw' && n.text === label && inTree(n.id)) seen = true;
    if (seen && n.props && n.props.accessibilityRole === 'switch') { found = n; return; }
    for (let c = n.first; c; c = c.next) walk(c, d + 1);
  })(top, 0);
  return found;
};
const click = async (n, asAgent = false) => {
  agent = asAgent;
  try { __lordEvent('down', n.id, 1, 1, 0); __lordEvent('up', n.id, 1, 1, 0); } finally { agent = false; }
  await flush();
};
const row = () => brokerDevices.get().filter((d) => d.app === 'android' && d.kind === 'camera');

const sw = camSwitch();
check('the camera switch is on the page', !!sw, [...texts.values()].slice(0, 40).join(' | '));
if (sw) {
  check('it is never an agent\'s (handsDeny \'never\')', sw.props.handsDeny === 'never', String(sw.props.handsDeny));
  check('off to begin with, nothing asked of root', sw.props.accessibilityState?.checked === false && !cameraAsks().length, JSON.stringify(asked));
  await click(sw, true);
  check('an agent\'s click allows nothing and asks nothing', w.perm === 'ask' && !perms.length && !cameraAsks().length, JSON.stringify([perms, asked]));
  check('refused as person-only', refusals.includes('person-only'), JSON.stringify(refusals));
  agent = true;
  try { camSwitch().props.handsSetValue('on'); } catch (e) { /* refused */ } finally { agent = false; }
  await flush();
  check('an agent\'s set_value neither', w.perm === 'ask' && !cameraAsks().length, JSON.stringify([perms, asked]));

  await click(camSwitch());
  await flush();
  check('the person\'s click allows the camera for Android', w.perm === 'allow' && perms.join() === 'android camera allow', JSON.stringify(perms));
  check('and root is asked to lend, once', cameraAsks().join() === 'android-camera lend' && w.lent, JSON.stringify(asked));
  check('the switch is on and says it is ready', camSwitch()?.props.accessibilityState?.checked === true && shows(t('android.camera.ready')), JSON.stringify(androidCamera.get()));
  check('no indicator while nobody uses it', !row().length);
  // Settings' own store and lord-server's event say the same
  w.on = true; androidCameraEvent(state()); await flush();
  check('open: one row in the capture indicator, with a name', row().length === 1 && row()[0].name === t('android.settings.title'), JSON.stringify(row()));
  androidCameraEvent(state()); await flush();
  check('still one', row().length === 1);
  w.on = false; w.trouble = 'busy'; androidCameraEvent(state()); await flush();
  check('closed (busy): the row is gone at once and Settings says why', !row().length && shows(t('android.camera.busy')), JSON.stringify(androidCamera.get()));
  w.trouble = ''; w.on = true; androidCameraEvent(state()); await flush();
  await click(camSwitch());
  await flush();
  w.on = false; refreshAndroidCamera(); await flush();
  check('switched off while in use: taken back from Android, no row', w.perm === 'deny' && cameraAsks().join() === 'android-camera lend,android-camera return' && !w.lent && !row().length, JSON.stringify([w, asked, row()]));

  // root can't: said, and not asked again and again
  refuse = 'android.cameraFailed';
  await click(camSwitch());
  for (let i = 0; i < 5; i++) { refreshAndroidCamera(); await flush(); }
  check('a lend that fails is said and not repeated at once', shows(t('android.camera.failed')) && cameraAsks().length === 3, JSON.stringify(asked));
}
rt.render(null);
await flush();
process.exit(0);
