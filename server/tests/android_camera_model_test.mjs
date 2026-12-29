// android_camera_model_test.mjs — the camera for Android apps: when root is asked to lend or take back, what Settings
// says, the picker's list (sdk/androidcammodel.js, docs/ANDROID-CAMERA.md). Pure: node tests/android_camera_model_test.mjs
import { readFileSync } from 'node:fs';
import * as C from '../../sdk/androidcammodel.js';

let n = 0, bad = 0;
const eq = (name, a, b) => { n++; if (JSON.stringify(a) !== JSON.stringify(b)) { bad++; console.log(`FAIL ${name}: ${JSON.stringify(a)} != ${JSON.stringify(b)}`); } };
const cam = (o) => ({ ...C.androidCameraOf({ supported: true }), ...o });
const up = { running: true, ready: true, frozen: false };

// the native side's words, checked field by field
eq('nothing said is off', C.androidCameraOf(null), { on: false, lend: false, lent: false, writer: false, device: false, missing: '', why: 'off', camera: '', chosen: '', trouble: '', supported: false });
eq('unknown words and types', C.androidCameraOf({ on: 1, why: '<b>', missing: 'x', trouble: {}, camera: 'a\nb', chosen: 'a"b', supported: 'yes' }),
  { on: false, lend: false, lent: false, writer: false, device: false, missing: '', why: 'off', camera: 'a b', chosen: '', trouble: '', supported: false });
eq('a camera\'s name: V4L2\'s 31 bytes, never half a character', [C.cameraName('Logitech Webcam C930e'), C.cameraName('á'.repeat(20)), C.cameraName('a\\b'), C.cameraName(7), C.cameraName(null)],
  ['Logitech Webcam C930e', 'á'.repeat(15), '', '', '']);

// lend and return
eq('lent once the writer is ready', C.lendAct(cam({ why: 'waiting', lend: true }), up), 'lend');
for (const [name, c, s] of [['already lent', { why: 'ready', lend: true, lent: true }, up], ['Android not ready', { why: 'waiting', lend: true }, { ...up, ready: false }],
  ['paused', { why: 'waiting', lend: true }, { ...up, frozen: true }], ['stopped', { why: 'stopped' }, { running: false }], ['no writer yet', { why: 'waiting' }, up],
  ['an old lord-droid', { why: 'waiting', lend: true, supported: false }, up], ['lent and paused stays lent', { why: 'paused', lend: true, lent: true }, { ...up, frozen: true }],
  ['another reader stays lent (the camera is closed)', { why: 'shared', lend: true, lent: true }, up]]) eq(`nothing asked: ${name}`, C.lendAct(cam(c), s), '');
for (const why of ['off', 'restricted', 'failed', 'gate']) eq(`taken back: ${why}`, C.lendAct(cam({ why, lent: true }), up), 'return');
eq('taken back from a paused Android too', C.lendAct(cam({ why: 'off', lent: true }), { ...up, frozen: true }), 'return');
eq('after a refusal: not at once', [C.lendAct(cam({ why: 'waiting', lend: true }), up, { until: 100 }, 99), C.lendAct(cam({ why: 'waiting', lend: true }), up, { until: 100 }, 100)], ['', 'lend']);

// what Settings says: every state the switch can be in while on has a reason, and every reason has a text
const en = JSON.parse(readFileSync(new URL('../../assets/locales/en/android.json', import.meta.url), 'utf8'));
const note = (o, s) => C.cameraNote(cam(o), s);
eq('off says nothing', note({ why: 'off' }), null);
eq('on: which camera', note({ why: 'reading', on: true, camera: 'Logitech' }), { key: 'android.camera.on', tone: 'ok', params: { camera: 'Logitech' } });
eq('no driver: the Store', note({ why: 'device', missing: 'driver' }), { key: 'android.camera.driver', tone: 'info', get: true });
for (const [o, s, key] of [[{ why: 'device', missing: 'restart' }, {}, 'restart'], [{ why: 'device', missing: 'account' }, {}, 'account'], [{ why: 'restricted' }, {}, 'restricted'], [{ why: 'failed' }, {}, 'failed'],
  [{ why: 'gate' }, {}, 'failed'], [{ why: 'waiting' }, { lendFailed: true }, 'failed'], [{ why: 'waiting', supported: false }, {}, 'old'], [{ why: 'ready' }, {}, 'ready'], [{ why: 'paused' }, {}, 'ready'],
  [{ why: 'reading', trouble: 'none' }, {}, 'none'], [{ why: 'reading', trouble: 'gone' }, {}, 'none'], [{ why: 'reading', trouble: 'busy' }, {}, 'busy'], [{ why: 'reading', trouble: 'format' }, {}, 'format'],
  [{ why: 'shared' }, {}, 'shared'], [{ why: 'agent' }, {}, 'agent']]) {
  const r = note(o, s);
  eq(`${JSON.stringify(o)} says ${key}`, r && r.key, `android.camera.${key}`);
  eq(`the text of ${key} exists`, typeof en[`camera.${key}`], 'string');
}
eq('no trouble while it is on, or with nobody reading', [C.cameraTrouble(cam({ why: 'reading', on: true, trouble: 'busy' })), C.cameraTrouble(cam({ why: 'ready', trouble: 'busy' })), C.cameraTrouble(null)], ['', '', '']);

// the picker
eq('cameras: the first one, each name once, LordOS Studio\'s device never', C.cameraChoices([{ name: 'A' }, { name: 'A' }, { name: 'LordOS Studio', studio: true }, { name: 'B' }, null]).map((c) => c.value), ['', 'A', 'B']);
eq('the chosen one stays when unplugged', C.cameraChoices([{ name: 'A' }], 'C930e').map((c) => c.value), ['', 'A', 'C930e']);
eq('no list', C.cameraChoices(null), [{ value: '' }]);

console.log(`android-camera-model-test: ${n} checks, ${bad} failed`);
process.exit(bad ? 1 : 0);
