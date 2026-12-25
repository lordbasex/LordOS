// androidcam.js — the computer's camera for Android apps (docs/ANDROID-CAMERA.md; LordOS-bridge docs/PHASES.md X19–X24).
//
// The switch in Settings → Android is the camera permission of the app "android" (lord.perms, a file apps can't write):
// off until the person turns it on, never by an AI agent's input. While it is on and Android runs, lord-server writes the
// person's "LordOS Android" device (server/src/media/mdroidcam.c) and this file asks root to lend it to their Android
// (android-camera lend), or to take it back when the switch goes off. Android then lists one camera; the computer's real
// one is opened by lord-server only while an Android app streams from it, and the capture indicator says so.
//
//   androidCamera             store: androidcammodel.js androidCameraOf, plus lendFailed
//   setAndroidCamera(on)      the person's switch; a promise, rejected for an agent's input
//   chooseAndroidCamera(name) which camera ('' the first one), saved in settings.android.camera
//   androidCameraEvent(data)  hw event "android-camera" (hardware.jsx)
//   startAndroidCam()         once, at the desktop's start
import { createStore } from './store.js';
import { admin } from './admin.js';
import { settings } from './settings.js';
import { perms, brokerDevices } from './privacy.js';
import { t } from './i18n.js';
import { codeError } from './errors.js';
import { refuseAgentInput } from './handsdeny.js';
import { notify } from './notify.js';
import { androidSys, agentInput, androidPrefs, setAndroidPrefs } from './androidsys.js';
import { androidCameraOf, cameraName, lendAct, cameraTrouble, LEND_RETRY_MS } from './androidcammodel.js';

export const ANDROID_CAMERA_APP = 'android';
const native = () => (typeof lord !== 'undefined' && lord.android && typeof lord.android.camera === 'function' ? lord.android : null);

export const androidCamera = createStore({ ...androidCameraOf(null), lendFailed: false });

let asking = false, wait = null, told = '';

function take(data, supported) {
  const cur = androidCamera.get();
  const next = { ...androidCameraOf(data, supported), lendFailed: cur.lendFailed };
  if (next.lent || next.why === 'off') next.lendFailed = false;
  if (JSON.stringify(next) !== JSON.stringify(cur)) androidCamera.set(next);
  // the capture indicator: Android's own row, for exactly as long as lord-server's helper has the camera open
  const shown = brokerDevices.get().some((d) => d.app === ANDROID_CAMERA_APP && d.kind === 'camera');
  if (next.on !== shown) {
    brokerDevices.set((l) => [...l.filter((d) => !(d.app === ANDROID_CAMERA_APP && d.kind === 'camera')),
      ...(next.on ? [{ app: ANDROID_CAMERA_APP, kind: 'camera', name: t('android.settings.title') }] : [])]);
  }
  // an app waits for a picture and won't get one: said once for that reader
  const trouble = cameraTrouble(next);
  if (trouble && trouble !== told) { told = trouble; notify({ app: 'settings', title: t('android.settings.title'), body: t(trouble) }); }
  if (next.why !== 'reading' && !trouble) told = '';      // nobody reads: the next app hears it again
  follow();
}

export function refreshAndroidCamera() {
  const n = native();
  let s = null;
  try { s = n ? n.camera() : null; } catch (e) { s = null; }
  if (s) take(s, s.supported === true);
  return androidCamera.get();
}

export function androidCameraEvent(data) { take(data, androidCamera.get().supported || !!native()?.camera()?.supported); }

// Android's microphone (mdroidcam.c android_records): said, or a voice message would go out silent with nobody knowing
export function androidMicAgent() { notify({ app: 'settings', title: t('android.settings.title'), body: t('android.mic.agent') }); }

function follow() {
  const act = asking ? '' : lendAct(androidCamera.get(), androidSys.get(), wait, Date.now());
  if (!act) return;
  asking = true;
  admin.run('android-camera', act, null, { quiet: true }).then(() => {
    wait = null;
    try { native()?.cameraLent(act === 'lend'); } catch (e) { /* an older lord-server */ }
  }, (e) => {
    wait = { until: Date.now() + LEND_RETRY_MS };
    // refused because an AI agent's input was the last: asked again, not a failure
    if (act === 'lend' && e?.code !== 'hands.refused' && e?.code !== 'android.notRunning') androidCamera.set((s) => ({ ...s, lendFailed: true }));
  }).finally(() => { asking = false; refreshAndroidCamera(); });
}

export function setAndroidCamera(on) {
  if (on && agentInput()) return Promise.reject(codeError(refuseAgentInput('person-only')));
  wait = null;
  let ok = false;
  try { ok = perms.set(ANDROID_CAMERA_APP, 'camera', on ? 'allow' : 'deny'); } catch (e) { return Promise.reject(e); }
  refreshAndroidCamera();
  return ok ? Promise.resolve(true) : Promise.reject(codeError('android.cameraFailed'));
}

export function chooseAndroidCamera(name) {
  const n = cameraName(name);
  try { native()?.cameraChoose(n); } catch (e) { return Promise.reject(e); }     // refused to an agent's input
  setAndroidPrefs({ camera: n });
  return Promise.resolve(true);
}

export function startAndroidCam() {
  if (!native()) return;
  const say = () => { try { native().cameraChoose(androidPrefs().camera); } catch (e) { /* an agent's input: the next change */ } };
  say();
  let last = androidPrefs().camera;
  settings.subscribe(() => { const c = androidPrefs().camera; if (c !== last) { last = c; say(); } });
  // Android came up, thawed or stopped: androidsys.js's tick keeps this store
  let seen = '';
  androidSys.subscribe(() => {
    const s = androidSys.get(), k = `${s.installed}${s.running}${s.ready}${s.frozen}`;
    if (k !== seen) { seen = k; refreshAndroidCamera(); } else if (wait && Date.now() >= wait.until) follow();
  });
  refreshAndroidCamera();
}
