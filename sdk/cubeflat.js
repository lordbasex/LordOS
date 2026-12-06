// cubeflat.js — the CPU path's desktop cube: the "squeeze" a desktop switch runs when the person chose the cube
// (Settings → Desktop & Dock, settings.desktopEffect 'cube') but lord-server can't draw the 3D one (no GPU path, a
// software renderer, the cube off). The math is in cubeflatmodel.js; sdk/desktops.js calls runSqueeze from its switch
// animation, and slides as before when it returns false.
//
// Both faces turn: the leaving desktop's windows fold away to one edge (windows.js leavingDesktop keeps them drawn,
// with no input) while the arriving desktop's unfold from the other. Each frame sets scaleX / scaleY / translateX /
// translateY / opacity on each window's frame node (lord.setStyle: no React render per frame), which lord-server
// composites from the window's cached raster. A short timer loop runs only during the switch.
//
// Too slow for this device (a Raspberry Pi at 4K, a software renderer): the first frames are timed, and when their
// median is over cubeflatmodel.js SLOW_MS the switch ends at once and every later switch this session slides.
import { displays } from '@lordos/runtime';
import { settings } from './settings.js';
import { windows, wm, fxNodes, leavingDesktop } from './windows.js';
import { visibleOn } from './desktopmodel.js';
import { runningTheme } from './runningtheme.js';
import { SQUEEZE_MS, flatFrame, placeWindow, restStyle, displayOf, frameVerdict } from './cubeflatmodel.js';

// lord.cube.available().why that leave the cube to the CPU path (the same list as cubemodel.js SQUEEZE_WHY)
const FLAT_WHY = ['cpu', 'software', 'display', 'slow', 'off'];

let slow = false;
// The squeeze turned out too slow on this device this session (Settings can say so).
export const squeezeSlow = () => slow;
// A display change (another resolution, a display plugged in) may make it fast enough again.
export function resetSqueezeSlow() { slow = false; }

// Does this switch want the 2D cube? The person chose the cube, the running theme does it ("supports": ["cube"],
// official themes only), and the 3D one can't open for a reason that is the CPU's. Reduce motion never animates.
// (sdk/cubemodel.js cubeEffect is the full rule; this is its 'squeeze' answer.)
export function squeezeWanted() {
  const s = settings.get();
  if (s.reduceMotion || s.desktopEffect !== 'cube' || slow) return false;
  const sup = runningTheme().supports;
  if (!Array.isArray(sup) || !sup.includes('cube')) return false;
  let a = null;
  try { a = typeof lord !== 'undefined' && lord.cube && typeof lord.cube.available === 'function' ? lord.cube.available() : null; } catch (e) { a = null; }
  if (a && a.ok === true) return false;            // the 3D cube does it
  return !a || FLAT_WHY.includes(a.why);
}

const set = (node, k, v) => { try { lord.setStyle(node, k, v); } catch (e) { /* closed meanwhile */ } };
const apply = (node, st) => { for (const k in st) set(node, k, st[k]); };

let timer = 0, running = null;

function finish() {
  clearTimeout(timer);
  timer = 0;
  const r = running;
  running = null;
  if (!r) return;
  const rest = restStyle();
  for (const n of r.touched) apply(n, rest);
  leavingDesktop.set(null);
  r.done?.();
}

// The windows of one face with their frame nodes and boxes (the theme's frames; full-screen and picture-in-picture
// windows aren't on a face).
function faceWindows(desktop) {
  const out = [];
  for (const w of visibleOn(windows.get(), desktop)) {
    const node = fxNodes.get(w.id);
    if (node) out.push({ node, box: wm.frame(w) });
  }
  return out;
}

// Run the squeeze from desktop `from` to `to` (step: +1 towards the end of the strip, −1 back; rtl mirrors). done():
// called once it is over (or cut short). false: not run (the caller slides).
export function runSqueeze({ from, to, step = 1, rtl = false, done } = {}) {
  if (typeof lord === 'undefined' || from == null || to == null || from === to) return false;
  stopSqueeze();
  const ds = displays();
  if (!ds || !ds.length) return false;
  const r = { touched: new Set(), done };
  running = r;
  leavingDesktop.set(from);                         // the leaving face's windows stay drawn (and mounted, Linux ones)
  const t0 = Date.now();
  let last = t0;
  const gaps = [];
  const frame = () => {
    if (running !== r) return;
    const now = Date.now();
    gaps.push(now - last);
    last = now;
    const p = Math.min(1, (now - t0) / SQUEEZE_MS);
    // gaps[0] is this synchronous first call; the next ones include the React render of the switch and each frame's
    // composite (lord-server paints between timer callbacks), and frameVerdict takes their median
    if (p >= 1 || (gaps.length > 1 && frameVerdict(gaps.slice(1)) === 'slow')) {
      // cut short as slow, or over with too few frames to tell early: either way a slow turn means the slide next time
      if (p < 1 || frameVerdict(gaps.slice(1), 3) === 'slow') slow = true;
      finish();
      return;
    }
    const f = flatFrame(p, step, rtl);
    for (const [face, ws] of [[f.leave, faceWindows(from)], [f.arrive, faceWindows(to)]]) {
      for (const { node, box } of ws) {
        apply(node, placeWindow(box, displayOf(box, ds), face, f.zoom));
        r.touched.add(node);
      }
    }
    timer = setTimeout(frame, 16);
  };
  frame();
  return true;
}

// Cut short (another switch, the overview opening): the windows go back to rest at once.
export function stopSqueeze() { if (running) finish(); }
export const squeezeRunning = () => running != null;
