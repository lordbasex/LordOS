// capture_fspill_scene.mjs — a scene of tests/textfield_menu_test.mjs (not run by itself): the capture pill over a Linux
// app's own full screen (sdk/capturestatus.jsx CaptureCorner, sdk/capturemodel.js; maintainer's decision 2026-12-06).
// A Linux window full screen (Chromium's F11, a game) is shown straight from its buffer (direct scanout) while nothing is
// drawn over it, so the pill is not kept there: it shows for FS_PILL_MS when a capture starts during the full screen or
// the full screen begins with one running, comes back while the pointer rests at the display's top edge, and is gone
// otherwise (no node: lord-server's safety band draws nothing, paint_safety_box, and scanout resumes). A LordOS window
// in full screen keeps the steady pill. Prints "ok <name>" or "FAIL <name> <detail>".
import './capture_studio_scene_stubs.js';
import React from 'react';
import * as rt from '@lordos/runtime';
import { CaptureCorner, setBarInView } from '../../sdk/capturestatus.jsx';
import { enableShellLayers } from '../../sdk/layers.js';
import { linuxCapture } from '../../sdk/privacy.js';
import { windows } from '../../sdk/windows.js';
import { FS_PILL_MS } from '../../sdk/capturemodel.js';

const { parents, removed, styles } = globalThis.__lordTest;
// the bar's slide (sdk/barreveal.js) runs on animation frames, which the stub has not
globalThis.requestAnimationFrame ??= (fn) => setTimeout(() => fn(performance.now()), 16);
globalThis.cancelAnimationFrame ??= (id) => clearTimeout(id);
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); };
const wait = (ms) => new Promise((res) => setTimeout(res, ms));
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return parents.has(id); };
const W = rt.screen.width;
// the corner pill's box: 34 px from the display's right edge, 4 px from its top
const pill = () => [...styles].some(([id, s]) => s.left === W - 34 && s.top === 4 && inTree(id) && !(s.opacity <= 0));

enableShellLayers();
rt.render(h(rt.View, null, h(CaptureCorner)));
await flush();
const F11 = { id: 'linux#7', title: 'Chromium', args: { surface: 7, fullscreenRect: { x: 0, y: 0, w: W, h: rt.screen.height } } };
const mic = [{ app: 'desktop:chromium', name: 'Chromium', sys: '', exe: '/usr/bin/chromium', mic: true, camera: false, screen: false }];

windows.set(() => [F11]);
await flush();
check('F11 with nothing captured: no pill', !pill());

// pw-record starts while Chromium is full screen
linuxCapture.set(mic);
await flush();
check('a capture starts during the full screen: the pill shows', pill());
await wait(FS_PILL_MS - 600);
await flush();
check('still there before 3 s', pill());
await wait(1400);
await flush();
check('gone after 3 s (nothing drawn over the window: direct scanout again)', !pill());

// the person rests the pointer at the top edge
__lordEvent('move', 0, W / 2, 0, 0);
await wait(600);
await flush();
check('the top edge brings it back', pill());
__lordEvent('move', 0, W / 2, 400, 0);
await wait(1100);
await flush();
check('and it goes when the pointer leaves the top', !pill());

// (0.8.9.6.4, maintainer's decision) the bar brought back over the full screen shows its own indicator (it says so:
// setBarInView): the corner pill steps aside while it is wholly in view, and the rule applies again once it goes
const D0 = String(rt.screen.displays?.[0]?.id ?? 0);
__lordEvent('move', 0, W / 2, 0, 0);
await wait(600);
await flush();
check('(bar) the top edge brings the pill before the bar says it is in view', pill());
setBarInView(D0, true);
await flush();
check('(bar) the bar wholly in view with its own indicator: the corner pill steps aside', !pill());
setBarInView(D0, false);
await flush();
check('(bar) the bar going: the top-edge pill is back at once (never both hidden)', pill());
__lordEvent('move', 0, W / 2, 400, 0);
await wait(1100);
await flush();
check('(bar) and gone when the pointer leaves the top', !pill());

// a second kind of capture starts: another flash
linuxCapture.set([{ ...mic[0], camera: true }]);
await flush();
check('the camera joins: the pill flashes again', pill());
await wait(FS_PILL_MS + 800);
await flush();
check('gone again after 3 s', !pill());

// leaving the full screen: the bar shows its own pill; entering again with the capture on: 3 s at entry
windows.set(() => [{ ...F11, args: { surface: 7, fullscreenRect: null } }]);
await flush();
check('out of full screen: no corner pill (the bar has it)', !pill());
windows.set(() => [F11]);
await flush();
check('full screen again with the capture running: the pill at entry', pill());
await wait(FS_PILL_MS + 800);
await flush();
check('and gone after 3 s', !pill());

// a second app starts the microphone while Chromium has it (the summary is the same: still a new capture)
linuxCapture.set([{ ...mic[0], camera: true }, { app: 'flatpak:us.zoom.Zoom', name: 'Zoom', sys: '', exe: '', mic: true, camera: false, screen: false }]);
await flush();
check('a second app starts the microphone: the pill flashes', pill());
await wait(FS_PILL_MS + 800);
await flush();
check('gone after 3 s', !pill());
linuxCapture.set([{ ...mic[0], camera: true }, { app: 'flatpak:us.zoom.Zoom', name: 'Zoom', sys: '', exe: '', mic: true, camera: false, screen: false }]);
await flush();
check('the same apps reporting again: no flash', !pill());

// a LordOS window in full screen keeps the steady pill
windows.set(() => [{ id: 'notes', fullscreen: true, args: {} }]);
await flush();
await wait(FS_PILL_MS + 500);
await flush();
check('a LordOS window full screen: the pill stays', pill());
linuxCapture.set([]);
await flush();
check('nothing captured: no pill', !pill());
process.exit(0);
