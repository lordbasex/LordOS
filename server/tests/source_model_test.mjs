// source_model_test.mjs — sdk/sourcemodel.js: which microphone or camera an app uses, and one level meter for every window.
// Also settings migration 14 (the Camera's /dev/videoN) and LordOS Studio's camera (sdk/studiomodel.js).
//   node tests/source_model_test.mjs        (from server/)
import assert from 'node:assert/strict';
import * as M from '../../sdk/sourcemodel.js';
import { deviceFor, chosenCamera, normalizeStudio, serverConfig } from '../../sdk/studiomodel.js';

let n = 0;
const t = (name, fn) => { try { fn(); n++; } catch (e) { console.log(`FAIL ${name}\n${e.message}`); process.exitCode = 1; } };

const MIC = [
  { index: 1, name: 'alsa_input.pci', description: 'Built-in', monitorOf: -1 },
  { index: 2, name: M.VOICE_SOURCE, description: 'LordOS Noise Reduction', monitorOf: -1 },
  { index: 3, name: 'alsa_input.usb', description: 'USB Mic', monitorOf: -1 },
  { index: 9, name: 'out.monitor', description: 'Monitor', monitorOf: 31 },
];
const sound = (def, gone = [], more = {}) => ({ connected: true, sources: MIC.filter((m) => !gone.includes(m.name)).map((m) => ({ ...m, default: m.name === def })), outputs: [], ...more });
const pick = (r) => ({ now: r.now?.id ?? null, auto: r.auto?.id ?? null, missing: r.missing, name: r.name });

t('microphones: the real ones, by their whole names', () => {
  const r = M.micChoice(sound('alsa_input.usb'), '', '', 'Reducción de ruido');
  assert.deepEqual(r.list.map((x) => x.label), ['Built-in', 'Reducción de ruido', 'USB Mic']);
  assert.deepEqual(pick(r), { now: 'alsa_input.usb', auto: 'alsa_input.usb', missing: false, name: '' });
});
t('a chosen one that is unplugged is missing, with its saved name, and the system\'s is used', () => {
  const r = M.micChoice(sound('alsa_input.pci', ['alsa_input.usb']), 'alsa_input.usb', 'USB Mic');
  assert.deepEqual(pick(r), { now: 'alsa_input.pci', auto: 'alsa_input.pci', missing: true, name: 'USB Mic' });
  assert.deepEqual(M.micToUse(sound('alsa_input.pci', ['alsa_input.usb']), 'alsa_input.usb'), { source: '', missing: true });
  assert.deepEqual(pick(M.micChoice(sound('alsa_input.pci'), 'alsa_input.usb', 'USB Mic')), { now: 'alsa_input.usb', auto: 'alsa_input.pci', missing: false, name: 'USB Mic' });
});
t('nothing is said to be missing before the sound server answers', () => {
  assert.deepEqual(pick(M.micChoice({ connected: false, sources: [] }, 'alsa_input.usb', 'USB Mic')), { now: null, auto: null, missing: false, name: 'USB Mic' });
});
t('no microphone at all', () => {
  const r = M.micChoice(sound('', MIC.map((m) => m.name)), 'alsa_input.usb', 'USB Mic');
  assert.deepEqual([r.list, pick(r)], [[], { now: null, auto: null, missing: true, name: 'USB Mic' }]);
});

const CAM = [
  { device: '/dev/video0', name: 'Webcam C930e', bus: 'usb-14.0-3' },
  { device: '/dev/video2', name: 'HP Camera', bus: 'usb-14.0-7' },
  { device: 'studio', name: 'LordOS Studio', bus: 'studio', studio: true },
];
t('a camera is its port and its name, not its /dev/videoN', () => {
  const again = [{ ...CAM[1], device: '/dev/video0' }, { ...CAM[0], device: '/dev/video4' }];   // renumbered after a restart
  assert.equal(M.matchCamera(again, 'usb-14.0-3', 'Webcam C930e').device, '/dev/video4');
  assert.equal(M.matchCamera(again, 'usb-14.0-3', '').device, '/dev/video4');
});
t('moved to another port it is found by its name, when only one has it', () => {
  const moved = [{ ...CAM[0], bus: 'usb-14.0-9' }, CAM[1]];
  assert.equal(M.matchCamera(moved, 'usb-14.0-3', 'Webcam C930e').bus, 'usb-14.0-9');
  assert.equal(M.matchCamera([...moved, { device: '/dev/video6', name: 'Webcam C930e', bus: 'usb-14.0-1' }], 'usb-14.0-3', 'Webcam C930e'), null);
});
t('another camera in its port is another camera', () => {
  const r = M.cameraChoice([{ device: '/dev/video0', name: 'Capture Card', bus: 'usb-14.0-3' }], 'usb-14.0-3', 'Webcam C930e');
  assert.deepEqual(pick(r), { now: 'usb-14.0-3', auto: 'usb-14.0-3', missing: true, name: 'Webcam C930e' });
});
t('two cameras in one keep one entry each, and each its own choice', () => {
  const two = [{ device: '/dev/video0', name: 'Integrated Camera', bus: 'usb-1' }, { device: '/dev/video2', name: 'Integrated IR Camera', bus: 'usb-1' }, { device: '/dev/video4', name: 'Integrated IR Camera', bus: 'usb-1' }];
  const ids = M.camerasOf(two).map((c) => c.id);
  assert.equal(new Set(ids).size, 3);
  assert.deepEqual(ids.map((id, i) => M.matchCamera(two, id, two[i].name).device), two.map((c) => c.device));
});
t('no camera listed yet: nothing is used or said to be missing; none connected: it is said', () => {
  assert.deepEqual(pick(M.cameraChoice(null, 'usb-14.0-3', 'Webcam C930e')), { now: null, auto: null, missing: false, name: 'Webcam C930e' });
  assert.deepEqual(pick(M.cameraChoice([], 'usb-14.0-3', 'Webcam C930e')), { now: null, auto: null, missing: true, name: 'Webcam C930e' });
  assert.deepEqual(pick(M.cameraChoice(CAM, '', '')), { now: 'usb-14.0-3', auto: 'usb-14.0-3', missing: false, name: '' });
});
t('an older LordOS\'s /dev/videoN: that camera, automatic when nobody has the number, asked again without cameras', () => {
  assert.deepEqual(M.legacyCamera(CAM, '/dev/video2'), { key: 'usb-14.0-7', keyName: 'HP Camera' });
  assert.deepEqual(M.legacyCamera(CAM, '/dev/video5'), { key: '', keyName: '' });
  assert.equal(M.legacyCamera([], '/dev/video2'), null);
  assert.equal(M.legacyCamera(null, '/dev/video2'), null);
});
t('LordOS Studio follows the same rule', () => {
  assert.equal(deviceFor('usb-14.0-3', CAM, 'Webcam C930e'), '/dev/video0');
  assert.equal(deviceFor('usb-14.0-3', [{ ...CAM[1], bus: 'usb-14.0-3' }], 'Webcam C930e'), '');
  assert.equal(chosenCamera('usb-14.0-3', [CAM[1]], 'Webcam C930e').name, 'HP Camera');
  assert.equal(normalizeStudio({ camera: 'usb-1', cameraName: 7 }).cameraName, '');
  assert.equal(serverConfig({ camera: 'usb-14.0-1', cameraName: 'HP Camera' }, CAM).camera, '/dev/video2');
});

// ---- the meter: who listens ----
function table() {
  const calls = [], no = new Set();
  const d = M.meterDesk((i, app) => { calls.push(app ? [i, app] : [i]); return i === -1 || !(no.has('all') || no.has(app)); });
  d.state(sound('alsa_input.pci', [], { meter: -1 }));
  return { d, no, took: () => calls.splice(0) };
}
t('meter: one listens; closing it stops it', () => {
  const { d, took } = table();
  const w = d.add('alsa_input.usb', 'recorder');
  assert.deepEqual([took(), w.state], [[[3, 'recorder']], 'on']);
  d.remove(w);
  assert.deepEqual(took(), [[-1]]);
});
t('meter: the last to ask is heard, the other waits and gets its turn back', () => {
  const { d, took } = table();
  const a = d.add('alsa_input.pci'), b = d.add('alsa_input.usb', 'recorder');
  assert.deepEqual([took(), a.state, b.state], [[[1], [3, 'recorder']], 'waiting', 'on']);
  d.raise(a);
  assert.deepEqual([took(), a.state, b.state], [[[1]], 'on', 'waiting']);
  d.remove(a);
  assert.deepEqual([took(), b.state], [[[3, 'recorder']], 'on']);
  d.remove(b);
  assert.deepEqual(took(), [[-1]]);
});
t('meter: two windows on one microphone share it', () => {
  const { d, took } = table();
  const a = d.add('alsa_input.usb'), b = d.add('alsa_input.usb', 'camera');
  assert.deepEqual([a.state, b.state], ['on', 'on']);
  took();
  d.remove(b);
  assert.deepEqual([took(), a.state], [[], 'on']);
});
t('meter: a refused one listens to nothing, takes nobody\'s turn, and nothing that happens later asks again', () => {
  const { d, no, took } = table();
  const a = d.add('alsa_input.pci');
  took();
  no.add('camera');
  const b = d.add('alsa_input.usb', 'camera');
  assert.deepEqual([took(), a.state, b.state, d.listening()], [[[3, 'camera']], 'on', 'refused', 1]);
  no.clear();
  d.state(sound('alsa_input.usb', [], { meter: 1 }));
  d.point(b, 'alsa_input.pci');
  d.remove(a);
  assert.deepEqual([took(), b.state], [[[-1]], 'refused']);
  d.retry(b);
  assert.deepEqual([took(), b.state], [[[1, 'camera']], 'on']);
});
t('meter: refused after it listened to another one: the first is let go', () => {
  const { d, no, took } = table();
  const a = d.add('alsa_input.pci', 'camera');
  no.add('all');
  took();
  d.point(a, 'alsa_input.usb');
  assert.deepEqual([took(), a.state], [[[3, 'camera'], [-1]], 'refused']);
});
t('meter: unplugged, it stops; back, or the sound server started again, it listens once more', () => {
  const { d, took } = table();
  const a = d.add('alsa_input.usb', 'camera');
  took();
  d.state(sound('alsa_input.pci', ['alsa_input.usb'], { meter: 3 }));
  assert.deepEqual([took(), a.state], [[[-1]], 'off']);
  d.state(sound('alsa_input.pci', [], { meter: -1 }));
  assert.deepEqual([took(), a.state], [[[3, 'camera']], 'on']);
  d.state(sound('alsa_input.pci', [], { meter: 3 }));
  assert.deepEqual(took(), []);
  d.state({ connected: false, sources: [], meter: -1 });
  assert.deepEqual([a.state, d.listening()], ['off', -1]);
  took();
  d.state(sound('alsa_input.pci', [], { meter: -1 }));
  assert.deepEqual([took(), a.state], [[[3, 'camera']], 'on']);
});
t('meter: a monitor or an unknown name is never asked for', () => {
  const { d, took } = table();
  const a = d.add('out.monitor'), b = d.add('gone', 'x'), c = d.add('');
  assert.deepEqual([took(), a.state, b.state, c.state], [[], 'off', 'off', 'off']);
});

// ---- the migration ----
globalThis.lord = { settings: { load: () => null, save: () => true } };
const { migrateSettings, SETTINGS_SCHEMA } = await import('../../sdk/settings.js');
t('migration 14: the Camera\'s /dev/videoN waits for the first list; the rest stays', () => {
  const at = (camera) => migrateSettings({ schema: 13, camera }).camera;
  assert.ok(SETTINGS_SCHEMA >= 14);
  assert.deepEqual(at({ device: '/dev/video2', mirror: false }), { mirror: false, was: '/dev/video2' });
  assert.deepEqual(at({ device: 'studio' }), { key: 'studio' });
  assert.deepEqual(at({ device: null, mirror: true }), { mirror: true });
  assert.deepEqual(at({ mirror: true }), { mirror: true });
  assert.equal(at(null), null);
  assert.deepEqual(migrateSettings({ schema: SETTINGS_SCHEMA, camera: { key: 'usb-1', keyName: 'x' } }).camera, { key: 'usb-1', keyName: 'x' });
});
console.log(process.exitCode ? 'source-model-test: failed' : `source-model-test: OK (${n} tests)`);
