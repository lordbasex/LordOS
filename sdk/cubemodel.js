// cubemodel.js — the desktop cube as plain data, with no runtime or React (tested by server/tests/cube_model_test.mjs).
// The cube is lord-server's (server/src/gpu/cube.c, lord.cube.*: /var/tmp contract "Cube engine API", docs/CUBE.md);
// sdk/cube.js is the runtime that talks to it and sdk/desktops.js switches desktops with it. Everything that decides
// which faces the cube has, in which order, where it settles and which effect a desktop switch uses is here, so the
// rules have one definition and can be tested without a GPU.
//
//   cubeFaces(list, records, active)  the desktops as faces: kept desktops in order, each followed by its transient
//                                     full-screen desktops (negative ids), at most CUBE_MAX_FACES around `active`
//   faceId(desktop) / desktopOfFace(id)  a desktop's face id for lord.cube ('d3', 't2') and back
//   faceStep(dir, rtl)                ← / → as a step along the faces (mirrored right to left)
//   faceAngle(i, n, rtl) / nearestFace(yaw, n, rtl)   face ↔ the prism's rotation
//   settleFace(yaw, velocity, n, rtl) where a released drag or swipe comes to rest (one face at most past the nearest)
//   cubeEffect(state)                 'cube' | 'squeeze' | 'slide' | 'none' for one desktop switch
//   cubeConfig(settings)              the lord.cube.config values from the settings, clamped
//
// The cube is for any theme that lists it (theme.json "supports": ["cube"], AGENTS.md "The desktop cube"), community
// themes too since 2026-12-06: the SDK asks themeSupports(theme, 'cube'); lord-server decides when it may open (gate.c).

export const CUBE_MIN_FACES = 2;
export const CUBE_MAX_FACES = 9;
// lord.cube.available().why: why the 3D cube can't open now (the engine's closed list)
export const CUBE_WHY = Object.freeze(['off', 'cpu', 'software', 'capture', 'slow', 'display', 'prompt', 'locked', 'agent', 'cooldown']);
// the switch effects Settings → Desktop & Dock offers (settings.desktopEffect)
export const DESKTOP_EFFECTS = Object.freeze(['slide', 'cube']);
export const CUBE_QUALITY = Object.freeze(['auto', 'low', 'medium', 'high']);
export const CUBE_DEFAULTS = Object.freeze({ quality: 'auto', glass: 0.85, fish: 34 });

const isTransient = (id) => Number.isInteger(id) && id < 0;
const isKept = (id) => Number.isInteger(id) && id > 0;

// The order on screen: kept desktops (list), each followed by its transient full-screen desktops in the order they were
// made (records: [{ id, home }], sdk/desktopmodel.js once full screen in its own desktop lands). Anything that isn't a
// desktop id is left out, each id once. With more than CUBE_MAX_FACES, the window of faces around `active` (the cube
// shows at most nine walls; the rest are reached by switching on).
export function cubeFaces(list, records = [], active = null) {
  const kept = [...new Set((Array.isArray(list) ? list : []).filter(isKept))];
  const rs = (Array.isArray(records) ? records : []).filter((r) => r && isTransient(r.id));
  const out = [];
  for (const id of kept) {
    out.push(id);
    for (const r of rs) if (r.home === id && !out.includes(r.id)) out.push(r.id);
  }
  for (const r of rs) if (!out.includes(r.id)) out.push(r.id);
  if (out.length <= CUBE_MAX_FACES) return out;
  const at = Math.max(0, out.indexOf(active));
  const start = Math.min(Math.max(0, at - Math.floor(CUBE_MAX_FACES / 2)), out.length - CUBE_MAX_FACES);
  return out.slice(start, start + CUBE_MAX_FACES);
}

// A desktop's id for lord.cube ([A-Za-z0-9._:-]{1,64}): 'd<n>' for a kept desktop, 't<n>' for a transient one (−n).
export const faceId = (desktop) => (isKept(desktop) ? `d${desktop}` : isTransient(desktop) ? `t${-desktop}` : '');
export function desktopOfFace(id) {
  const m = typeof id === 'string' ? /^([dt])([1-9][0-9]{0,5})$/.exec(id) : null;
  if (!m) return null;
  const n = Number(m[2]);
  return m[1] === 'd' ? n : -n;
}
// The faces as lord.cube.open takes them ({ id }; mini: the Overview-style miniature of a face never seen this session:
// its windows' frames as fractions of the screen, at most 32). minis[d] is either the frames (every display draws them)
// or { frames, displays: { <connector>: frames } }: each display its own windows (miniFramesOn), the frames for any
// display not listed. At most CUBE_MINI_DISPLAYS displays.
export const CUBE_MINI_DISPLAYS = 4;
const CONNECTOR = /^[A-Za-z0-9._-]{1,31}$/;
const cleanFrames = (m) => m.slice(0, 32).map((r) => r.map((v) => Math.min(1, Math.max(0, +v || 0))));
export function openFaces(faces, minis = {}) {
  return faces.map((d) => {
    const f = { id: faceId(d) };
    const m = minis && minis[d];
    if (Array.isArray(m) && m.length) f.mini = { frames: cleanFrames(m) };
    else if (m && typeof m === 'object' && !Array.isArray(m)) {
      const frames = Array.isArray(m.frames) ? cleanFrames(m.frames) : [];
      const displays = Object.entries(m.displays && typeof m.displays === 'object' ? m.displays : {})
        .filter(([c, fr]) => CONNECTOR.test(c) && Array.isArray(fr)).slice(0, CUBE_MINI_DISPLAYS)
        .map(([connector, fr]) => ({ connector, frames: cleanFrames(fr) }));
      if (frames.length || displays.some((x) => x.frames.length)) f.mini = displays.length ? { frames, displays } : { frames };
    }
    return f;
  });
}
// A window frame as a fraction of its display, for a miniature (x, y, w, h in 0..1).
export function miniFrame(w, d) {
  if (!w || !d || !(d.w > 0) || !(d.h > 0)) return null;
  const c = (v) => Math.round(Math.min(1, Math.max(0, v)) * 1000) / 1000;
  return [c((w.x - d.x) / d.w), c((w.y - d.y) / d.h), c(w.w / d.w), c(w.h / d.h)];
}
// The part of a window that display d shows, as a fraction of d; null when the window is on another display (cube VM
// QA, 2026-12-06: every display drew the main display's windows, also those it doesn't show).
export function miniFrameOn(w, d) {
  if (!w || !d || !(d.w > 0) || !(d.h > 0) || ![w.x, w.y, w.w, w.h].every(Number.isFinite)) return null;
  const x0 = Math.max(w.x, d.x), y0 = Math.max(w.y, d.y);
  const x1 = Math.min(w.x + w.w, d.x + d.w), y1 = Math.min(w.y + w.h, d.y + d.h);
  if (!(x1 - x0 >= 1 && y1 - y0 >= 1)) return null;
  return miniFrame({ x: x0, y: y0, w: x1 - x0, h: y1 - y0 }, d);
}
// A desktop's miniature for every display, keyed by connector (the SDK's per-display rule): { frames, displays }.
// frames: the main display's (what a display without its own entry draws). wins: that desktop's windows, shown ones.
export function miniPerDisplay(wins, displays) {
  const list = (Array.isArray(displays) ? displays : []).filter((d) => d && d.w > 0 && d.h > 0);
  const main = list.find((d) => d.main) || list[0];
  const on = (d) => (Array.isArray(wins) ? wins : []).map((w) => miniFrameOn(w, d)).filter(Boolean);
  const out = { frames: main ? on(main) : [], displays: {} };
  for (const d of list.slice(0, CUBE_MINI_DISPLAYS)) if (typeof d.connector === 'string' && CONNECTOR.test(d.connector)) out.displays[d.connector] = on(d);
  return out;
}

// ← and → as a step along the faces: → is the next desktop, ← the one before; right to left the strip is mirrored, so
// ← brings the next one in (the same rule as sdk/desktopmodel.js arrowStep).
export const faceStep = (dir, rtl = false) => (dir === 'right' ? 1 : dir === 'left' ? -1 : 0) * (rtl ? -1 : 1);
// lord.cube.open's dir
export const cubeDir = (rtl) => (rtl ? 'rtl' : 'ltr');

const TAU = Math.PI * 2;
const wrap = (a) => ((a % TAU) + TAU) % TAU;
// The prism's yaw that puts face i in front (n faces; right to left the faces go the other way round).
export function faceAngle(i, n, rtl = false) {
  if (!(n >= 1)) return 0;
  return wrap((rtl ? 1 : -1) * i * (TAU / n));
}
// The face nearest the front at yaw.
export function nearestFace(yaw, n, rtl = false) {
  if (!(n >= 1) || !Number.isFinite(yaw)) return 0;
  const k = Math.round(wrap((rtl ? 1 : -1) * yaw) / (TAU / n));
  return ((k % n) + n) % n;
}
// Where a drag or a swipe comes to rest: the yaw thrown ahead by its velocity (radians per second, over SETTLE_S), to
// the nearest face, but never more than one face past the face nearest when it was released (a strong flick turns one
// wall, not three). Faces wrap around: a prism has no ends.
export const SETTLE_S = 0.18;
export function settleFace(yaw, velocity, n, rtl = false) {
  if (!(n >= 1) || !Number.isFinite(yaw)) return 0;
  const sign = rtl ? 1 : -1, step = TAU / n;
  const pos = wrap(sign * yaw) / step;                         // where the prism is, in faces
  const v = Number.isFinite(velocity) ? velocity : 0;
  const here = Math.round(pos);
  const k = Math.max(here - 1, Math.min(here + 1, Math.round(pos + (sign * v * SETTLE_S) / step)));
  return ((k % n) + n) % n;
}
// Which way the cube turns to go from face `from` to face `to` in switch mode: towards the strip's direction (the next
// desktop turns the cube as → does), never the shortest way round, so the cube agrees with the desktops' order.
export const rotateStep = (from, to) => (to > from ? 1 : to < from ? -1 : 0);

// The effect of one desktop switch.
//   effect      settings.desktopEffect ('slide' | 'cube')
//   supports    the running theme lists "cube"
//   available   lord.cube.available(): { ok, why }
//   faces       how many faces the switch has
//   reduceMotion, batterySaver, overview (the Overview is showing: it switches by itself)
// 'none': Reduce motion (the switch is immediate, as everywhere). 'cube': the 3D cube. 'squeeze': the CPU path's 2D
// "orthographic cube" (no GPU, a software renderer, a display the cube doesn't do, or turned off as too slow or by the
// kill switch). 'slide': the usual slide (the cube not chosen, a theme without it, one face, a capture, a prompt, the
// lock screen, an agent at work, battery saver).
// 'cooldown': closed a moment ago because its frames were slow even at the lowest quality; offered again after a while.
export const SQUEEZE_WHY = Object.freeze(['cpu', 'software', 'display', 'slow', 'cooldown', 'off']);
// flatSlow: the 2D squeeze turned out too slow on this device this session (sdk/cubeflat.js squeezeSlow): the slide instead
export function cubeEffect({ effect, supports, available, faces, reduceMotion, batterySaver, overview, flatSlow } = {}) {
  if (reduceMotion) return 'none';
  if (effect !== 'cube' || !supports || overview || !(faces >= CUBE_MIN_FACES)) return 'slide';
  const a = available && typeof available === 'object' ? available : { ok: false, why: 'off' };
  if (a.ok === true && !batterySaver) return 'cube';
  if (batterySaver) return 'slide';
  return SQUEEZE_WHY.includes(a.why) && !flatSlow ? 'squeeze' : 'slide';
}
// lord.cube.available() as the SDK reads it: a known why, else 'off' (an older lord-server without the cube says
// nothing: the cube is simply not there).
export function cleanAvailable(v) {
  if (v && typeof v === 'object' && v.ok === true) return { ok: true, why: '' };
  const why = v && typeof v === 'object' && CUBE_WHY.includes(v.why) ? v.why : 'off';
  return { ok: false, why };
}
// The text Settings shows under the cube's rows when it can't open now: a key of the settings catalog.
export const cubeWhyKey = (why) => `settings.dock.cube.why.${CUBE_WHY.includes(why) ? why : 'off'}`;

// The 3D cube can't open for the rest of this session (no graphics acceleration, a software renderer, the kill switch,
// or turned off as too slow): Settings hides its glass, fish, quality and "Open the cube" rows, which would change
// nothing, and the footer says why (cubeWhyKey). A passing reason (a capture, a prompt, the lock, an agent at work, the
// cooldown) keeps them.
export const CUBE_SESSION_OFF = Object.freeze(['off', 'cpu', 'software', 'slow']);
export const cubeRowsShown = (available) => !(available && available.ok !== true && CUBE_SESSION_OFF.includes(available.why));

// The CPU path's 2D squeeze itself (both faces turning, the timing probe) is sdk/cubeflatmodel.js and sdk/cubeflat.js.

// ---- settings ----
// settings.desktopEffect and settings.cube ({ quality, glass, fish }) as lord.cube.config takes them, clamped (the
// engine clamps again).
export const desktopEffect = (s) => (s && DESKTOP_EFFECTS.includes(s.desktopEffect) ? s.desktopEffect : 'slide');
export function cubePrefs(s) {
  const c = s && s.cube && typeof s.cube === 'object' && !Array.isArray(s.cube) ? s.cube : {};
  const quality = CUBE_QUALITY.includes(c.quality) ? c.quality : CUBE_DEFAULTS.quality;
  const glass = Number.isFinite(c.glass) ? Math.min(1, Math.max(0.5, c.glass)) : CUBE_DEFAULTS.glass;
  const fish = Number.isInteger(c.fish) ? Math.min(60, Math.max(0, c.fish)) : CUBE_DEFAULTS.fish;
  return { quality, glass, fish };
}
export function cubeConfig(s) {
  return { ...cubePrefs(s), reduceMotion: !!(s && s.reduceMotion) };
}
// The settings patch for one of the cube's values (the others stay).
export const cubePatch = (s, key, value) => ({ cube: { ...cubePrefs(s), [key]: value } });

// The event lord-server sends (globalThis.__lordCube(type, data)): what the SDK does with it. Only a 'closed' with
// why 'select' switches desktops, to the face's desktop; everything else leaves the desktop as it was.
export function cubeEventAction(type, data) {
  if (type !== 'closed' || !data || typeof data !== 'object') return null;
  if (data.why !== 'select') return { switchTo: null };
  return { switchTo: desktopOfFace(data.id) };
}
