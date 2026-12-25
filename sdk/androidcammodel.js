// androidcammodel.js — the computer's camera for Android apps: plain logic (sdk/androidcam.js, docs/ANDROID-CAMERA.md;
// server/tests/android_camera_model_test.mjs).
//
//   androidCameraOf(data)   the state from lord.android.camera() or the hw event "android-camera" (server/src/media/
//                           mdroidcam.h), every field checked: { on, lend, lent, writer, device, missing, why, camera,
//                           chosen, trouble, supported }
//   lendAct(cam, sys, wait) 'lend' | 'return' | '': what root is asked for now. wait: { until } after a refusal
//   cameraNote(cam, sys)    what Settings → Android says under the switch: null (nothing to say) or { key, params?, tone:
//                           'ok' | 'info' | 'bad', get? } (get: the Store's item is offered)
//   cameraTrouble(cam)      the key of what stops the picture an app is waiting for, '' when nothing does (told once)
//   cameraChoices(cams, chosen)  [{ value, label? }] for the picker: '' (the first one), the real cameras' names, and
//                           the one chosen when it isn't plugged in
const WHY = ['gate', 'off', 'restricted', 'device', 'stopped', 'failed', 'waiting', 'ready', 'paused', 'shared', 'agent', 'reading'];
const MISSING = ['driver', 'restart', 'account'];
const TROUBLE = ['none', 'busy', 'gone', 'format'];
const text = (v, n) => (typeof v === 'string' ? v.replace(/[\u0000-\u001f\u007f]/g, ' ').slice(0, n) : '');
const oneOf = (v, l, def) => (l.includes(v) ? v : def);

export function androidCameraOf(data, supported = null) {
  const d = data && typeof data === 'object' ? data : {};
  return { on: d.on === true, lend: d.lend === true, lent: d.lent === true, writer: d.writer === true, device: d.device === true,
    missing: oneOf(d.missing, MISSING, ''), why: oneOf(d.why, WHY, 'off'), camera: text(d.camera, 64), chosen: cameraName(d.chosen),
    trouble: oneOf(d.trouble, TROUBLE, ''), supported: supported === null ? d.supported === true : supported === true };
}

// a camera's name as V4L2 gives it (its card, at most 31 bytes): what settings keep and lord-server matches
export function cameraName(v) {
  if (typeof v !== 'string' || !v || /[\u0000-\u001f\u007f"\\]/.test(v)) return '';
  let out = '', bytes = 0;
  for (const c of v) {
    const p = c.codePointAt(0);
    bytes += p < 0x80 ? 1 : p < 0x800 ? 2 : p < 0x10000 ? 3 : 4;
    if (bytes > 31) break;
    out += c;
  }
  return out;
}

export const LEND_RETRY_MS = 15000;
export function lendAct(cam, sys, wait = null, now = 0) {
  if (!cam || !cam.supported || !sys || !sys.running) return '';
  if (wait && now < wait.until) return '';
  // ready: Android's launcher is up, so its camera service is there to see the device come
  if (cam.lend && !cam.lent) return sys.ready && !sys.frozen ? 'lend' : '';
  if (cam.lent && ['gate', 'off', 'restricted', 'failed'].includes(cam.why)) return 'return';
  return '';
}

export function cameraNote(cam, sys = {}) {
  if (!cam || cam.why === 'off') return null;
  const k = (key, tone, more) => ({ key: `android.camera.${key}`, tone, ...more });
  if (!cam.supported) return k('old', 'bad');
  if (cam.why === 'restricted') return k('restricted', 'bad');
  if (cam.why === 'device') return cam.missing === 'restart' ? k('restart', 'info') : cam.missing === 'account' ? k('account', 'bad') : k('driver', 'info', { get: true });
  if (cam.why === 'failed' || cam.why === 'gate' || sys.lendFailed) return k('failed', 'bad');
  if (cam.on) return cam.camera ? k('on', 'ok', { params: { camera: cam.camera } }) : null;
  const trouble = cameraTrouble(cam);
  if (trouble) return { key: trouble, tone: 'bad' };
  return cam.why === 'ready' || cam.why === 'paused' ? k('ready', 'info') : null;
}

export function cameraTrouble(cam) {
  if (!cam) return '';
  if (cam.why === 'shared') return 'android.camera.shared';
  if (cam.why === 'agent') return 'android.camera.agent';
  if (cam.why !== 'reading' || cam.on || !cam.trouble) return '';
  return `android.camera.${cam.trouble === 'gone' ? 'none' : cam.trouble}`;
}

export function cameraChoices(cams, chosen = '') {
  const names = [];
  for (const c of Array.isArray(cams) ? cams : []) {
    const n = c && !c.studio ? cameraName(c.name) : '';
    if (n && !names.includes(n)) names.push(n);
  }
  if (chosen && !names.includes(chosen)) names.push(chosen);
  return [{ value: '' }, ...names.map((n) => ({ value: n, label: n }))];
}
