// cubeflatmodel.js — the CPU path's desktop cube ("squeeze") as plain data, with no runtime or React (tested by
// server/tests/cube_flat_model_test.mjs). The runtime is sdk/cubeflat.js; sdk/desktops.js runs it for a desktop switch
// when the person chose the cube but lord-server composes on the CPU (no GPU path, a software renderer, the cube off).
//
// The 3D cube (lord.cube.*, the GPU path) has perspective; this one has none on purpose. A prism turning about its
// vertical axis, seen straight on (orthographic), maps every face to a horizontal scale plus a shift, which is exactly a
// 2D affine transform: lord-server's `scaleX`/`translateX` on each window's cached raster (server/src/ui/transform.c,
// paint.c "transformed subtrees"), so a frame costs a composite of cached rasters and no layout or repaint of the apps.
//
//   flatFrame(p, step, rtl)        both faces at progress p (0..1): each face's horizontal scale and shift, the zoom
//                                  that keeps the two faces inside the display, and each face's shade
//   placeWindow(box, display, face, zoom)   one window's translateX / translateY / scaleX / scaleY / opacity
//   restStyle()                    the style that puts a window back (every property the squeeze set, cleared)
//   frameVerdict(intervals)        'wait' | 'ok' | 'slow' from the first frames' intervals (ms)
//
// Geometry. A display of width W is a face of a prism whose faces are W wide; s is a point's distance from the display's
// centre. The face leaving turns away by a = 0..90°, the face arriving turns in from 90°..0. Orthographically:
//     leaving   x = s·cos a − σ·(W/2)·sin a        arriving   x = s·sin a + σ·(W/2)·cos a
// (σ = +1 when the arriving desktop comes from the right). Together the two faces are W·(sin a + cos a) wide, up to
// W·√2 at 45°, so the whole picture is zoomed by 1 / (sin a + cos a) about the display's centre (vertically too): the
// prism pulls back a little while it turns and never spills onto the next display.

export const SQUEEZE_MS = 260;
// a face seen edge-on is never scaled to 0 (a scale of 0 paints nothing and would drop the window's cached raster)
export const SQUEEZE_MIN = 0.02;
// the shade of a face turned fully away (its windows' opacity): the face in front is 1
export const SHADE_MIN = 0.35;

// Frame pacing: the squeeze must keep at least ~40 fps, or it is worse than the plain slide (a cube that stutters reads
// as a bug). The first frames tell: when the median interval of FRAMES_PROBE frames is over SLOW_MS, the switch ends
// at once and the session uses the slide from then on (sdk/cubeflat.js).
export const FRAMES_PROBE = 4;
export const SLOW_MS = 25;

const clamp01 = (v) => (Number.isFinite(v) ? Math.min(1, Math.max(0, v)) : 1);
// ease in and out: a turning solid speeds up and settles (the slide's ease-out would start with a jump)
const easeInOut = (p) => (p < 0.5 ? 4 * p * p * p : 1 - ((-2 * p + 2) ** 3) / 2);

// Which side the arriving desktop comes from: the next desktop from the right, the one before from the left, mirrored
// right to left (the same rule as the slide and as desktopmodel.js arrowStep).
export const arrivesFromRight = (step, rtl = false) => (step >= 0) !== !!rtl;

// Both faces at progress p. Each face: { m, t, shade }; a point s from the display's centre goes to
// zoom · (m·s + t·W/2).
export function flatFrame(p, step = 1, rtl = false) {
  const q = easeInOut(clamp01(p));
  const a = q * Math.PI / 2, c = Math.cos(a), s = Math.sin(a);
  const sigma = arrivesFromRight(step, rtl) ? 1 : -1;
  const zoom = 1 / (s + c);
  const shade = (f) => SHADE_MIN + (1 - SHADE_MIN) * f;
  return {
    progress: q,
    zoom,
    leave: { m: c, t: -sigma * s, shade: shade(c) },
    arrive: { m: s, t: sigma * c, shade: shade(s) },
  };
}

const r1 = (v) => Math.round(v * 10) / 10;
const r4 = (v) => Math.round(v * 10000) / 10000;

// One window's style for a face of flatFrame. box: the window's frame { x, y, w, h } (global logical px); display:
// its display { x, y, w, h }. lord-server scales a node about its own centre (transform-origin's default) after the
// translate, so the translate moves the centre to where the face puts it and the scale does the rest.
export function placeWindow(box, display, face, zoom) {
  if (!box || !display || !face || !(display.w > 0) || !(display.h > 0)) return restStyle();
  const z = Number.isFinite(zoom) && zoom > 0 ? zoom : 1;
  const cx = display.x + display.w / 2, cy = display.y + display.h / 2;
  const bx = box.x + box.w / 2, by = box.y + box.h / 2;
  const nx = cx + z * (face.m * (bx - cx) + face.t * display.w / 2);
  const ny = cy + z * (by - cy);
  return {
    translateX: r1(nx - bx),
    translateY: r1(ny - by),
    scaleX: r4(Math.max(SQUEEZE_MIN, z * face.m)),
    scaleY: r4(Math.max(SQUEEZE_MIN, z)),
    opacity: r4(clamp01(face.shade)),
  };
}

// Every property the squeeze sets, back to the window's own (undefined: lord.setStyle removes it).
export const restStyle = () => ({ translateX: undefined, translateY: undefined, scaleX: undefined, scaleY: undefined, opacity: undefined });

// The display a window belongs to for the effect: the one holding its centre, else the first (displays: runtime's list).
export function displayOf(box, displays) {
  const list = Array.isArray(displays) ? displays.filter((d) => d && d.w > 0 && d.h > 0) : [];
  if (!list.length) return null;
  if (!box) return list[0];
  const x = box.x + box.w / 2, y = box.y + box.h / 2;
  return list.find((d) => x >= d.x && x < d.x + d.w && y >= d.y && y < d.y + d.h) || list.find((d) => d.main) || list[0];
}

// From the intervals between the first frames (ms): 'wait' until `need` (FRAMES_PROBE) are in, then 'ok' or 'slow' by
// the median of the first FRAMES_PROBE (one late frame, a GC or the first raster of a window, doesn't decide). When the
// turn is over before the probe is full (a slow device draws few frames in SQUEEZE_MS), the runtime asks again with
// need = 3 so a slow run still sends the next switch to the slide (a median of three: the first interval, which holds
// the React render of the switch, can't decide alone).
export function frameVerdict(intervals, need = FRAMES_PROBE) {
  const v = (Array.isArray(intervals) ? intervals : []).filter((x) => Number.isFinite(x) && x >= 0);
  if (v.length < Math.max(1, Math.min(FRAMES_PROBE, need))) return 'wait';
  const s = v.slice(0, FRAMES_PROBE).sort((x, y) => x - y);
  const mid = s.length % 2 ? s[(s.length - 1) / 2] : (s[s.length / 2 - 1] + s[s.length / 2]) / 2;
  return mid > SLOW_MS ? 'slow' : 'ok';
}
