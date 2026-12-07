// cube_model_test.mjs — the desktop cube's rules as plain data (sdk/cubemodel.js): the faces and their order (right to
// left too, transient full-screen desktops), face ids, the prism's angles and where a drag settles, which effect a
// switch uses, the CPU path's squeeze, the settings, and the engine's events. No GPU needed.
//
//   node tests/cube_model_test.mjs        (from server/; run_suites.sh runs it when node exists)
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const M = await import(path.join(here, '../../sdk/cubemodel.js'));
const { cubeFaces, faceId, desktopOfFace, openFaces, miniFrame, faceStep, cubeDir, faceAngle, nearestFace, settleFace, rotateStep,
  cubeEffect, cleanAvailable, cubeWhyKey, desktopEffect, cubePrefs, cubeConfig, cubePatch, cubeEventAction,
  CUBE_MAX_FACES, CUBE_WHY, miniFrameOn, miniPerDisplay, cubeRowsShown, CUBE_SESSION_OFF } = M;

let n = 0, bad = 0;
const eq = (name, got, want) => {
  n++;
  const a = JSON.stringify(got), b = JSON.stringify(want);
  if (a !== b) { bad++; console.log(`FAIL ${name}\n  got  ${a}\n  want ${b}`); }
};
const near = (a, b) => Math.abs(a - b) < 1e-9;

// ---- faces ----
eq('kept desktops in order', cubeFaces([1, 2, 3]), [1, 2, 3]);
eq('one desktop: one face', cubeFaces([1]), [1]);
eq('junk and repeats dropped', cubeFaces([1, 'x', 2, 2, -0, 1.5, null, 3]), [1, 2, 3]);
eq('transient desktops right after their home', cubeFaces([1, 2, 3], [{ id: -1, home: 2 }, { id: -2, home: 1 }, { id: -3, home: 2 }]), [1, -2, 2, -1, -3, 3]);
eq('an orphan transient at the end', cubeFaces([1, 2], [{ id: -4, home: 9 }]), [1, 2, -4]);
eq('a record that is not transient is ignored', cubeFaces([1, 2], [{ id: 5, home: 1 }]), [1, 2]);
const many = [1, 2, 3, 4, 5, 6, 7, 8, 9];
const strip = cubeFaces(many, [{ id: -1, home: 9 }, { id: -2, home: 9 }], 1);
eq('at most nine faces', strip.length, CUBE_MAX_FACES);
eq('the window around the active desktop: at the start', strip, [1, 2, 3, 4, 5, 6, 7, 8, 9]);
eq('the window around the active desktop: at the end', cubeFaces(many, [{ id: -1, home: 9 }, { id: -2, home: 9 }], -2), [3, 4, 5, 6, 7, 8, 9, -1, -2]);
eq('the window keeps the active one inside', cubeFaces(many, [{ id: -1, home: 5 }, { id: -2, home: 5 }], 6).includes(6), true);

// ---- face ids ----
eq('face ids', [faceId(3), faceId(-2), faceId(0), faceId('3'), faceId(1.5)], ['d3', 't2', '', '', '']);
eq('back to desktops', [desktopOfFace('d3'), desktopOfFace('t2'), desktopOfFace('d0'), desktopOfFace('x3'), desktopOfFace('d03'), desktopOfFace(7)], [3, -2, null, null, null, null]);
eq('round trip', cubeFaces([1, 2], [{ id: -1, home: 1 }]).map((d) => desktopOfFace(faceId(d))), [1, -1, 2]);
eq('ids fit the engine', [1, 9, -9].map(faceId).every((s) => /^[A-Za-z0-9._:-]{1,64}$/.test(s)), true);
eq('openFaces', openFaces([1, 2], { 2: [[0.1, 0.2, 0.5, 0.5], [2, -1, 0.5, 'x']] }), [{ id: 'd1' }, { id: 'd2', mini: { frames: [[0.1, 0.2, 0.5, 0.5], [1, 0, 0.5, 0]] } }]);
eq('openFaces caps a miniature at 32 frames', openFaces([1], { 1: Array(40).fill([0, 0, 1, 1]) })[0].mini.frames.length, 32);
eq('miniFrame', miniFrame({ x: 1920 + 192, y: 108, w: 960, h: 540 }, { x: 1920, y: 0, w: 1920, h: 1080 }), [0.1, 0.1, 0.5, 0.5]);
eq('miniFrame clamps and refuses a display with no size', [miniFrame({ x: -100, y: 0, w: 5000, h: 10 }, { x: 0, y: 0, w: 1000, h: 1000 }), miniFrame({ x: 0, y: 0, w: 1, h: 1 }, { x: 0, y: 0, w: 0, h: 0 })], [[0, 0, 1, 0.01], null]);

// ---- direction: right to left mirrors ----
eq('arrows', [faceStep('right'), faceStep('left'), faceStep('up')], [1, -1, 0]);
eq('arrows right to left', [faceStep('right', true), faceStep('left', true)], [-1, 1]);
eq('dir', [cubeDir(false), cubeDir(true)], ['ltr', 'rtl']);

// ---- angles ----
for (const nf of [2, 3, 4, 5, 6, 9]) {
  for (const rtl of [false, true]) {
    const ok = Array.from({ length: nf }, (_, i) => nearestFace(faceAngle(i, nf, rtl), nf, rtl) === i).every(Boolean);
    eq(`face ↔ angle, ${nf} faces${rtl ? ' rtl' : ''}`, ok, true);
  }
}
eq('rtl turns the other way', [near(faceAngle(1, 4, false), (3 * Math.PI) / 2), near(faceAngle(1, 4, true), Math.PI / 2)], [true, true]);
eq('nearest with a little turn', [nearestFace(-0.3, 4), nearestFace(-(Math.PI / 2) + 0.2, 4), nearestFace(Math.PI / 2 - 0.2, 4, true)], [0, 1, 1]);
eq('a bad yaw or count', [nearestFace(NaN, 4), nearestFace(1, 0), faceAngle(2, 0)], [0, 0, 0]);

// ---- settling ----
const step4 = Math.PI / 2;
eq('released still: the nearest face', settleFace(-0.4 * step4, 0, 4), 0);
eq('released past half: the next', settleFace(-0.6 * step4, 0, 4), 1);
eq('a flick forward turns one face', settleFace(-0.1 * step4, -6, 4), 1);
eq('a huge flick still turns one face', settleFace(-0.1 * step4, -400, 4), 1);
eq('a flick back', settleFace(-0.1 * step4, 6, 4), 3);
eq('a flick in rtl', settleFace(0.1 * step4, 6, 4, true), 1);
eq('a slow drift stays', settleFace(-0.2 * step4, -0.5, 4), 0);
eq('wraps round', settleFace(faceAngle(3, 4), -6, 4), 0);
eq('NaN velocity is still', settleFace(-0.4 * step4, NaN, 4), 0);
eq('switch turns with the strip', [rotateStep(0, 3), rotateStep(3, 0), rotateStep(2, 2)], [1, -1, 0]);

// ---- which effect ----
const base = { effect: 'cube', supports: true, available: { ok: true, why: '' }, faces: 3, reduceMotion: false, batterySaver: false, overview: false };
eq('the cube', cubeEffect(base), 'cube');
eq('Reduce motion: none', cubeEffect({ ...base, reduceMotion: true }), 'none');
eq('the slide chosen', cubeEffect({ ...base, effect: 'slide' }), 'slide');
eq('a theme without "cube" (every community theme)', cubeEffect({ ...base, supports: false }), 'slide');
eq('one face', cubeEffect({ ...base, faces: 1 }), 'slide');
eq('the Overview', cubeEffect({ ...base, overview: true }), 'slide');
eq('battery saver', cubeEffect({ ...base, batterySaver: true }), 'slide');
for (const why of ['cpu', 'software', 'display', 'slow', 'cooldown', 'off']) eq(`why ${why}: the 2D squeeze`, cubeEffect({ ...base, available: { ok: false, why } }), 'squeeze');
for (const why of ['capture', 'prompt', 'locked', 'agent']) eq(`why ${why}: the slide`, cubeEffect({ ...base, available: { ok: false, why } }), 'slide');
eq('no answer: squeeze (as off)', cubeEffect({ ...base, available: null }), 'squeeze');
eq('no state at all', cubeEffect(), 'slide');
eq('cleanAvailable', [cleanAvailable({ ok: true, why: 'x' }), cleanAvailable({ ok: false, why: 'capture' }), cleanAvailable({ ok: false, why: 'evil' }), cleanAvailable(undefined), cleanAvailable({ ok: 1 })],
  [{ ok: true, why: '' }, { ok: false, why: 'capture' }, { ok: false, why: 'off' }, { ok: false, why: 'off' }, { ok: false, why: 'off' }]);
eq('why keys', [cubeWhyKey('cpu'), cubeWhyKey('../x')], ['settings.dock.cube.why.cpu', 'settings.dock.cube.why.off']);
eq('every why has a key', CUBE_WHY.map(cubeWhyKey).every((k) => /^settings\.dock\.cube\.why\.[a-z]+$/.test(k)), true);

// ---- the CPU squeeze: too slow on this device, the slide (the squeeze's geometry: cube_flat_model_test.mjs) ----
eq('squeeze too slow here: the slide', cubeEffect({ ...base, available: { ok: false, why: 'cpu' }, flatSlow: true }), 'slide');
eq('...the 3D cube is not affected', cubeEffect({ ...base, flatSlow: true }), 'cube');
eq('no squeeze geometry left in cubemodel.js', ['squeezeAt', 'windowSqueeze', 'SQUEEZE_MS', 'SQUEEZE_MIN'].filter((k) => k in M), []);

// ---- settings ----
eq('effect: slide unless cube', [desktopEffect({}), desktopEffect({ desktopEffect: 'cube' }), desktopEffect({ desktopEffect: 'wobbly' }), desktopEffect(null)], ['slide', 'cube', 'slide', 'slide']);
eq('cube prefs: defaults', cubePrefs({}), { quality: 'auto', glass: 0.85, fish: 34 });
eq('cube prefs: clamped', cubePrefs({ cube: { quality: 'ultra', glass: 0.1, fish: 500 } }), { quality: 'auto', glass: 0.5, fish: 60 });
eq('cube prefs: kept', cubePrefs({ cube: { quality: 'low', glass: 1, fish: 0 } }), { quality: 'low', glass: 1, fish: 0 });
eq('cube prefs: junk', cubePrefs({ cube: [1] }), { quality: 'auto', glass: 0.85, fish: 34 });
eq('fish must be whole', cubePrefs({ cube: { fish: 3.5 } }).fish, 34);
eq('config carries Reduce motion', cubeConfig({ reduceMotion: true, cube: { quality: 'high' } }), { quality: 'high', glass: 0.85, fish: 34, reduceMotion: true });
eq('patch keeps the others', cubePatch({ cube: { quality: 'low', glass: 0.7, fish: 10 } }, 'fish', 20), { cube: { quality: 'low', glass: 0.7, fish: 20 } });

// ---- events ----
eq('select switches', cubeEventAction('closed', { why: 'select', id: 'd2' }), { switchTo: 2 });
eq('select a transient face', cubeEventAction('closed', { why: 'select', id: 't1' }), { switchTo: -1 });
for (const why of ['esc', 'api', 'agent', 'prompt', 'lock', 'capture', 'slow', 'gpu', 'display', 'watchdog', 'off']) {
  eq(`closed by ${why}: no switch`, cubeEventAction('closed', { why, id: 'd2' }), { switchTo: null });
}
eq('other events do nothing', [cubeEventAction('open', {}), cubeEventAction('face', { id: 'd2' }), cubeEventAction('closed', null)], [null, null, null]);
eq('a select with a bad id goes nowhere', cubeEventAction('closed', { why: 'select', id: '../x' }), { switchTo: null });

// ---- per-display miniatures (cube VM QA, 2026-12-06: every display drew the main one's windows) ----
const dA = { connector: 'DP-1', x: 0, y: 0, w: 1920, h: 1080, main: true };
const dB = { connector: 'HDMI-A-1', x: 1920, y: 0, w: 1280, h: 1024, main: false };
eq('a window on its display', miniFrameOn({ x: 192, y: 108, w: 960, h: 540 }, dA), [0.1, 0.1, 0.5, 0.5]);
eq('a window on another display: none', miniFrameOn({ x: 2000, y: 100, w: 500, h: 400 }, dA), null);
eq('a window across both: each its part', [miniFrameOn({ x: 1440, y: 0, w: 960, h: 540 }, dA), miniFrameOn({ x: 1440, y: 0, w: 960, h: 540 }, dB)],
  [[0.75, 0, 0.25, 0.5], [0, 0, 0.375, 0.527]]);
eq('a broken window: none', [miniFrameOn({ x: NaN, y: 0, w: 1, h: 1 }, dA), miniFrameOn(null, dA), miniFrameOn({ x: 0, y: 0, w: 10, h: 10 }, { w: 0, h: 0 })], [null, null, null]);
const per = miniPerDisplay([{ x: 100, y: 100, w: 400, h: 300 }, { x: 2100, y: 50, w: 600, h: 500 }], [dA, dB]);
eq('per display: each its own windows, the main one shared', per,
  { frames: [[0.052, 0.093, 0.208, 0.278]], displays: { 'DP-1': [[0.052, 0.093, 0.208, 0.278]], 'HDMI-A-1': [[0.141, 0.049, 0.469, 0.488]] } });
eq('per display: bad connectors and displays dropped', miniPerDisplay([], [{ connector: '../x', x: 0, y: 0, w: 10, h: 10 }, { connector: 'DP-2', w: 0, h: 0 }]),
  { frames: [], displays: {} });
const of = openFaces([1, 2, 3], { 2: per, 3: { frames: [], displays: { 'DP-1': [], 'bad name': [[0, 0, 1, 1]] } } });
eq('openFaces sends each display its frames', of[1], { id: 'd2', mini: { frames: [[0.052, 0.093, 0.208, 0.278]],
  displays: [{ connector: 'DP-1', frames: [[0.052, 0.093, 0.208, 0.278]] }, { connector: 'HDMI-A-1', frames: [[0.141, 0.049, 0.469, 0.488]] }] } });
eq('openFaces: a desktop with no window anywhere has no mini; bad connector dropped', [of[0], of[2]], [{ id: 'd1' }, { id: 'd3' }]);
eq('openFaces: at most 4 displays', openFaces([1], { 1: { frames: [[0, 0, 1, 1]], displays: Object.fromEntries(['A', 'B', 'C', 'D', 'E'].map((c) => [c, [[0, 0, 1, 1]]])) } })[0].mini.displays.length, 4);
eq('openFaces: the old array form still works', openFaces([1], { 1: [[0.1, 0.1, 2, -1]] })[0], { id: 'd1', mini: { frames: [[0.1, 0.1, 1, 0]] } });

// ---- Settings: the 3D rows only when the cube can open in this session ----
eq('rows hidden for the session-long reasons', CUBE_SESSION_OFF.map((why) => cubeRowsShown({ ok: false, why })), [false, false, false, false]);
eq('rows kept for passing reasons and when it can open',
  [cubeRowsShown({ ok: true, why: '' }), ...['capture', 'prompt', 'locked', 'agent', 'cooldown', 'display'].map((why) => cubeRowsShown({ ok: false, why }))],
  [true, true, true, true, true, true, true]);

console.log(`cube_model_test: ${n - bad}/${n} passed`);
process.exit(bad ? 1 : 0);
