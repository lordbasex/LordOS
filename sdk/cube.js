// cube.js — the desktop cube's runtime in the SDK (the rules are in cubemodel.js; the cube itself is lord-server's GPU
// scene, lord.cube.*, server/src/cube/; AGENTS.md "The desktop cube"). It switches desktops on the cube when the running
// theme lists "cube" in its theme.json "supports" (an official theme or, since 2026-12-06, a community one) and the person
// chose Settings → Desktop & Dock → Switch effect → Cube; otherwise nothing here calls lord.cube at all, so every theme
// without it (Flow, Classic, Luna, Workspaces, every community theme that doesn't list it) is exactly as before.
// Whoever calls it, lord-server opens the cube only right after the person's own key, click or gesture (gate.c, in C):
// an open from a timer, an effect or an agent's input is refused and the switch slides as usual.
//
//   cubeOn()                        the cube is this session's switch effect (a theme listing cube + the setting)
//   cubeSupported()                 the running theme lists "cube" (Settings shows the cube's rows)
//   cubeAvailable()                 lord.cube.available(), cleaned: { ok, why } (why: cubemodel.js CUBE_WHY)
//   cubeSwitch(from, to)            sdk/desktops.js: turn the cube to `to`; true when it took the switch over
//   cubeLeaving(id)                 sdk/desktops.js: the desktop being left, right before the screen changes
//   openCube() / closeCube()        free rotation (the theme's key or button: the person's own, never an agent's)
//   cubeState                       a store: { open, mode, face } while the cube shows
//   takeCubeSwitched()              sdk/desktops.js: the switch the cube already showed (no slide after it)
//
// No call here takes pixels, shaders, meshes or paths: the faces are desktop ids, and a face never seen this session
// gets the Overview-style miniature (its windows' frames only, never their content).
import { createElement as h, useEffect, useState } from 'react';
import { MediaView } from '@lordos/runtime';
import { createStore, useStore } from './store.js';
import { squeezeSlow } from './cubeflat.js';
import { settings } from './settings.js';
import { direction } from './i18n.js';
import { windows, activeDesktop, desktopList, setActiveDesktop, overviewShowing, transientDesktops } from './windows.js';
import { runningTheme } from './runningtheme.js';
import { displays as screenDisplays } from '@lordos/runtime';
import { cubeFaces, openFaces, miniPerDisplay, cubeDir, cubeEffect, cleanAvailable, cubeConfig, desktopEffect, cubeEventAction, faceId, CUBE_MIN_FACES, CUBE_MAX_FACES } from './cubemodel.js';

const api = () => (typeof lord !== 'undefined' && lord.cube && typeof lord.cube.available === 'function' ? lord.cube : null);
const call = (fn, fallback) => { try { return fn(); } catch (e) { return fallback; } };

export const cubeSupported = () => runningTheme().cube === true;
export const cubeOn = () => cubeSupported() && desktopEffect(settings.get()) === 'cube' && !!api();
export function cubeAvailable() {
  const c = api();
  return c ? cleanAvailable(call(() => c.available(), null)) : { ok: false, why: 'off' };
}

export const cubeState = createStore({ open: false, mode: '', face: -1 });

// The transient full-screen desktops (sdk/windows.js, "full screen in its own desktop"): records [{ id, win, home }]
const transientRecords = () => transientDesktops.get();

// The desktops a snapshot was kept for this session (lord.cube.snapshot said true): the others get a miniature, each
// display its own (the windows it shows, keyed by connector: cubemodel.js miniPerDisplay).
const seen = new Set();
function minisFor(faces) {
  const out = {};
  for (const id of faces) {
    if (seen.has(id) || id === activeDesktop.get()) continue;
    out[id] = miniPerDisplay(windows.get().filter((w) => w.desktop === id && !w.minimized && !w.pip), screenDisplays());
  }
  return out;
}

// What a switch from `from` to `to` uses now (cubemodel.js cubeEffect).
export function cubeSwitchEffect(faceCount) {
  const s = settings.get();
  return cubeEffect({ effect: desktopEffect(s), supports: cubeSupported(), available: cubeOn() ? cubeAvailable() : null, faces: faceCount,
    reduceMotion: !!s.reduceMotion, batterySaver: false, overview: overviewShowing.get(), flatSlow: squeezeSlow() });
}

let pending = null;           // switch mode: { to } until the cube closes
let switched = false;         // the next activeDesktop change was shown by the cube
export const takeCubeSwitched = () => { const v = switched; switched = false; return v; };

export function cubeSwitch(from, to) {
  if (from === to || !cubeOn() || cubeState.get().open) return false;
  const faces = cubeFaces(desktopList.get(), transientRecords(), from);
  if (faces.length < CUBE_MIN_FACES || !faces.includes(to) || !faces.includes(from)) return false;
  if (cubeSwitchEffect(faces.length) !== 'cube') return false;
  // The desktop being left is kept as its face NOW, before the cube opens: the person's press is fresh and the screen
  // still shows it. After the turn (sdk/desktops.js cubeLeaving on the switch) it is too late: the press can be older
  // than lord-server's window for it (guard.h CUBE_PRESS_MS, 1.5 s; the session's first open also loads the fish and
  // compiles the shaders), and the screen shows the cube, of which lord-server keeps no picture (cube/snap.h
  // cube_frame). Seen on the live ISO (cube VM QA, 2026-12-06): faces stayed miniatures, or showed the cube itself.
  cubeLeaving(from);
  pushConfig();
  const r = call(() => api().open({ mode: 'switch', faces: openFaces(faces, minisFor(faces)), current: faces.indexOf(from), to: faces.indexOf(to),
    dir: cubeDir(direction() === 'rtl') }), 'bad-args');
  if (r !== '') return false;                 // busy, unavailable, refused: the usual switch
  pending = { to };
  return true;
}

// Free rotation: the person turns the cube and picks a desktop (Enter, a click on the front face, 1–9) or goes back
// with Esc. lord-server refuses it to an agent's input ('refused') and to any call that doesn't follow the person's own
// key, click or gesture within a second ('refused'), whatever theme asks.
export function openCube() {
  if (!cubeOn() || cubeState.get().open) return false;
  const from = activeDesktop.get();
  const faces = cubeFaces(desktopList.get(), transientRecords(), from);
  if (faces.length < CUBE_MIN_FACES || cubeSwitchEffect(faces.length) !== 'cube') return false;
  // as in cubeSwitch: the desktop it opens from is kept now (after the cube closes the screen still shows the cube
  // until the next desktop frame, and lord-server keeps no picture of the cube: cube/snap.h cube_frame)
  cubeLeaving(from);
  pushConfig();
  return call(() => api().open({ mode: 'rotate', faces: openFaces(faces, minisFor(faces)), current: faces.indexOf(from),
    dir: cubeDir(direction() === 'rtl') }), 'bad-args') === '';
}
export const closeCube = () => !!(api() && call(() => api().close(), false));
// The theme's key table entry (sdk/shortcuts.js): ❖⇧↑ opens the free cube, only while it is the switch effect. The
// person's own: lord-server refuses lord.cube.open while an agent's input is being delivered, and without a press of the
// person's just before it.
export const cubeKeys = [
  { id: 'cube', keys: ['Meta+Shift+ArrowUp'], show: ['❖⇧↑'], run: () => { openCube(); }, when: cubeOn, listed: cubeOn, label: 'shell.shortcuts.cube', group: 'desktops' },
];

// sdk/desktops.js calls it for every switch, right before the screen shows the new desktop: lord-server keeps what it
// shows now as that desktop's face (protected boxes already filled; never readable). Only while the cube is the effect.
export function cubeLeaving(id) {
  if (!cubeOn() || id == null || !faceId(id)) return;
  if (call(() => api().snapshot(faceId(id)), false) === true) seen.add(id);
}

// lord-server prepares the cube's programs and models between frames once a style that supports it asks
// (lord.cube.available, js_cube.c): a while after the shell starts, so the first open draws at once.
setTimeout(() => { if (cubeOn()) cubeAvailable(); }, 3000);

// ---- the live background (docs/CUBE.md "The live background"; maintainer 2026-12-06: Cube has no wallpaper) ----
// A style whose theme.json says "background": "aquarium" (with "cube" in supports, official or community) draws
// <CubeBackground display={d} /> over its still picture of the tank, on each display: lord-server draws the cube's
// own tank there, live, behind the windows (media/cubebg.c), at its own pace (paused when covered, on the lock
// screen, while the cube shows; slower on battery and when idle; still with Reduce motion). Without a GPU composition
// (or the kill switch) lord.cube.background gives nothing and the still picture stays.
export const liveBackgroundOn = () => runningTheme().background === 'aquarium' && !!api() && typeof api().background === 'function';
export function CubeBackground({ display }) {
  const d = display || {};
  const faces = useStore(desktopList).length;
  const [id, setId] = useState(0);
  useEffect(() => {
    if (!liveBackgroundOn() || typeof d.connector !== 'string' || !d.connector) { setId(0); return undefined; }
    const n = call(() => api().background({ connector: d.connector, faces: Math.min(CUBE_MAX_FACES, Math.max(1, faces)) }), 0);
    setId(Number.isInteger(n) && n > 0 ? n : 0);
    return undefined;
  }, [d.connector, d.w, d.h, faces]);
  // pointerEvents none: the still picture under it takes the desktop's clicks (its menu, a drop), as a moving wallpaper's
  return id ? h(MediaView, { media: id, style: { position: 'absolute', left: d.x, top: d.y, width: d.w, height: d.h, pointerEvents: 'none' } }) : null;
}

// A removed desktop's snapshot goes with it.
let known = desktopList.get();
desktopList.subscribe(() => {
  const now = desktopList.get();
  const gone = known.filter((id) => !now.includes(id));
  known = now;
  for (const id of gone) {
    if (!seen.delete(id)) continue;
    if (api()) call(() => api().forget(faceId(id)), undefined);
  }
});

function pushConfig() {
  if (!cubeOn()) return;
  call(() => api().config(cubeConfig(settings.get())), '');
}
let lastConfig = '';
settings.subscribe(() => {
  if (!cubeOn()) return;
  const c = JSON.stringify(cubeConfig(settings.get()));
  if (c !== lastConfig) { lastConfig = c; pushConfig(); }
});

// lord-server's events (js_cube.c): the SDK switches desktops only on a 'closed' with why 'select', so desktopmodel stays
// the one authority over which desktop shows. A switch the person asked for with a key, closed by a prompt or a capture
// before it got there, still happens (without the cube); Esc or an agent's input leaves the desktop as it was.
globalThis.__lordCube = (type, data) => {
  const d = data && typeof data === 'object' ? data : {};
  if (type === 'open') { cubeState.set({ open: true, mode: d.mode === 'switch' ? 'switch' : 'rotate', face: Number.isInteger(d.face) ? d.face : -1 }); return; }
  if (type === 'face') { const st = cubeState.get(); if (st.open && Number.isInteger(d.face)) cubeState.set({ ...st, face: d.face }); return; }
  const act = cubeEventAction(type, d);
  if (!act) return;
  const asked = pending;
  pending = null;
  cubeState.set({ open: false, mode: '', face: -1 });
  const to = act.switchTo != null ? act.switchTo : (asked && d.why !== 'esc' && d.why !== 'agent' ? asked.to : null);
  if (to == null || to === activeDesktop.get() || !cubeFaces(desktopList.get(), transientRecords(), to).includes(to)) return;
  switched = act.switchTo != null;            // the cube showed it: no slide after it
  setActiveDesktop(to);
};
