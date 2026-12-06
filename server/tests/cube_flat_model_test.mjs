// cube_flat_model_test.mjs — the CPU path's desktop cube (sdk/cubeflatmodel.js): both faces at every progress, the
// zoom that keeps them on the display, right to left, one window's style, and the frame-time verdict that sends a slow
// device back to the slide.
//
//   node tests/cube_flat_model_test.mjs        (from server/; run_suites.sh runs it when node exists)
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const M = await import(path.join(here, '../../sdk/cubeflatmodel.js'));
const D = await import(path.join(here, '../../sdk/desktopmodel.js'));
const { flatFrame, placeWindow, restStyle, displayOf, frameVerdict, arrivesFromRight, SQUEEZE_MIN, SHADE_MIN, FRAMES_PROBE, SLOW_MS } = M;

let n = 0, bad = 0;
const ok = (name, cond, extra = '') => { n++; if (!cond) { bad++; console.error(`FAIL ${name}${extra ? `: ${extra}` : ''}`); } };
const near = (a, b, e = 1e-3) => Math.abs(a - b) <= e;

const W = 1920, H = 1080, disp = { x: 0, y: 0, w: W, h: H, main: true };
// a face's x for a point s from the centre
const fx = (f, face, s) => W / 2 + f.zoom * (face.m * s + face.t * W / 2);

// the ends: at 0 the leaving face is the screen and the arriving one an edge; at 1 the reverse
{
  const a = flatFrame(0, 1, false), b = flatFrame(1, 1, false);
  ok('start: zoom 1', near(a.zoom, 1));
  ok('start: leaving face whole', near(a.leave.m, 1) && near(a.leave.t, 0) && near(a.leave.shade, 1));
  ok('start: arriving face edge-on at the right', near(a.arrive.m, 0) && near(fx(a, a.arrive, -W / 2), W) && near(fx(a, a.arrive, W / 2), W));
  ok('start: arriving face shaded', near(a.arrive.shade, SHADE_MIN));
  ok('end: zoom 1', near(b.zoom, 1));
  ok('end: arriving face whole', near(b.arrive.m, 1) && near(b.arrive.t, 0, 1e-6) && near(b.arrive.shade, 1));
  ok('end: leaving face edge-on at the left', near(fx(b, b.leave, -W / 2), 0) && near(fx(b, b.leave, W / 2), 0));
}

// in between: the two faces meet at the shared edge, cover [0, W] exactly (the zoom fits them), never spill out,
// and the zoom is smallest at 45° (1/√2)
{
  let minZoom = 1, monotone = true, prevEdge = W + 1;
  for (let i = 0; i <= 100; i++) {
    const p = i / 100, f = flatFrame(p, 1, false);
    const leftL = fx(f, f.leave, -W / 2), rightL = fx(f, f.leave, W / 2);
    const leftA = fx(f, f.arrive, -W / 2), rightA = fx(f, f.arrive, W / 2);
    ok(`p=${p}: edges meet`, near(rightL, leftA, 1e-6), `${rightL} ${leftA}`);
    ok(`p=${p}: fits the display`, leftL >= -1e-6 && rightA <= W + 1e-6 && near(leftL, 0, 1e-6) && near(rightA, W, 1e-6), `${leftL} ${rightA}`);
    if (rightL > prevEdge + 1e-6) monotone = false;
    prevEdge = rightL;
    minZoom = Math.min(minZoom, f.zoom);
    ok(`p=${p}: shades in range`, f.leave.shade >= SHADE_MIN - 1e-9 && f.leave.shade <= 1 && f.arrive.shade >= SHADE_MIN - 1e-9 && f.arrive.shade <= 1);
  }
  ok('the shared edge moves one way (right to left)', monotone);
  ok('zoom pulls back to 1/√2 at most', near(minZoom, Math.SQRT1_2, 1e-3), String(minZoom));
  ok('bad progress is the end', near(flatFrame(NaN, 1).arrive.m, 1) && near(flatFrame(-3, 1).arrive.m, 0) && near(flatFrame(9, 1).arrive.m, 1));
}

// direction: back (step −1) comes from the left; right to left is mirrored
{
  ok('next from the right', arrivesFromRight(1, false) === true);
  ok('previous from the left', arrivesFromRight(-1, false) === false);
  ok('rtl next from the left', arrivesFromRight(1, true) === false);
  ok('rtl previous from the right', arrivesFromRight(-1, true) === true);
  const f = flatFrame(0, -1, false);
  ok('previous: arriving edge at the left', near(fx(f, f.arrive, 0), 0));
  const g = flatFrame(0, 1, true);
  ok('rtl next: arriving edge at the left', near(fx(g, g.arrive, 0), 0));
  const h = flatFrame(0.5, -1, true), k = flatFrame(0.5, 1, false);
  ok('rtl previous = ltr next', JSON.stringify(h) === JSON.stringify(k));
}

// one window: the style puts its centre where the face says and scales it about that centre
{
  const box = { x: 1200, y: 200, w: 400, h: 300 };
  const f = flatFrame(0.5, 1, false);
  const st = placeWindow(box, disp, f.arrive, f.zoom);
  const cx = box.x + box.w / 2 + st.translateX, cy = box.y + box.h / 2 + st.translateY;
  ok('window centre on the face', near(cx, fx(f, f.arrive, box.x + box.w / 2 - W / 2), 0.1), `${cx}`);
  ok('window centre zoomed vertically', near(cy, H / 2 + f.zoom * (box.y + box.h / 2 - H / 2), 0.1));
  ok('window scale', near(st.scaleX, f.zoom * f.arrive.m, 1e-3) && near(st.scaleY, f.zoom, 1e-3));
  ok('window shade', near(st.opacity, f.arrive.shade, 1e-3));
  const edge = placeWindow(box, disp, flatFrame(0).arrive, 1);
  ok('edge-on never scale 0', edge.scaleX === SQUEEZE_MIN);
  const rest = placeWindow(box, disp, flatFrame(1).arrive, 1);
  ok('at rest the window stays', near(rest.translateX, 0, 0.1) && near(rest.translateY, 0, 0.1) && rest.scaleX === 1 && rest.scaleY === 1 && rest.opacity === 1);
  ok('no display: rest style', JSON.stringify(placeWindow(box, null, f.arrive, 1)) === JSON.stringify(restStyle()));
  ok('rest clears every property', Object.values(restStyle()).every((v) => v === undefined) && Object.keys(restStyle()).length === 5);
  // a second display to the right: the window turns about its own display's centre
  const d2 = { x: 1920, y: 0, w: 1280, h: 1024 };
  const b2 = { x: 2000, y: 100, w: 300, h: 200 };
  ok('display of a window', displayOf(b2, [disp, d2]) === d2 && displayOf(box, [disp, d2]) === disp);
  ok('display of a window off every display: the main', displayOf({ x: -900, y: 0, w: 10, h: 10 }, [d2, disp]) === disp);
  ok('no displays', displayOf(box, []) === null);
  const s2 = placeWindow(b2, d2, flatFrame(1, 1).leave, 1);
  ok('leaving on display 2 ends at its left edge', near(b2.x + b2.w / 2 + s2.translateX, d2.x, 0.1));
}

// frame pacing
{
  ok('wait for the probe', frameVerdict([16, 17]) === 'wait' && frameVerdict(null) === 'wait');
  ok('60 fps is fine', frameVerdict([16, 17, 16, 17]) === 'ok');
  ok('one late frame does not decide', frameVerdict([60, 16, 17, 16]) === 'ok');
  ok('30 fps is slow', frameVerdict([33, 34, 33, 35]) === 'slow');
  ok('the boundary', frameVerdict(Array(FRAMES_PROBE).fill(SLOW_MS)) === 'ok' && frameVerdict(Array(FRAMES_PROBE).fill(SLOW_MS + 1)) === 'slow');
  ok('a short run asks with need = 3', frameVerdict([40, 41, 45], 3) === 'slow' && frameVerdict([16, 17, 16], 3) === 'ok' && frameVerdict([40, 40], 3) === 'wait');
  ok('a long React render alone is not slow', frameVerdict([120, 16, 17], 3) === 'ok');
  ok('garbage ignored', frameVerdict([NaN, -1, 'x', 16, 16, 16, 16]) === 'ok');
}

// the leaving desktop's Linux windows stay mounted for the effect, parked as before
{
  const L = (sid, desktop, extra) => ({ id: `linux#${sid}`, desktop, args: { surface: sid }, ...extra });
  const list = [{ id: 'a', desktop: 1 }, L(5, 1), L(6, 2), L(7, 1, { minimized: true }), L(8, 3)];
  const ids = (l) => l.map((w) => w.id);
  ok('without a leaving desktop', JSON.stringify(ids(D.mountedOn(list, 2))) === JSON.stringify(['a', 'linux#6']));
  ok('leaving desktop 1: its shown Linux windows too', JSON.stringify(ids(D.mountedOn(list, 2, false, 1))) === JSON.stringify(['a', 'linux#5', 'linux#6']));
  ok('the overview ignores it', JSON.stringify(ids(D.mountedOn(list, 2, true, 1))) === JSON.stringify(['a', 'linux#6']));
  ok('leaving = active changes nothing', JSON.stringify(ids(D.mountedOn(list, 2, false, 2))) === JSON.stringify(['a', 'linux#6']));
  const st = D.surfaceState(list[1], 2);
  ok('still parked while it folds away', st.parked === true);
}

console.log(`cube-flat-model-test: ${n - bad}/${n} passed`);
if (bad) process.exit(1);
