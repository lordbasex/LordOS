// monitor_draw_test.mjs — (0.8.10) Monitor charts (apps/monitor/draw.js): drawArea, the version written for QuickJS
// (native row fills, looked-up soft edges), draws the same pixels as drawAreaRef, the per-pixel version it replaced,
// for full, partly filled, flat, noisy, clipped and two-series charts at the sizes the Monitor uses. Run by
// tests/run_suites.sh (needs node).
import { canvas, drawArea, drawAreaRef, drawColumns, AreaPlot, drawMirror, drawMirrorRef } from '../../apps/monitor/draw.js';

let n = 0, bad = 0;
const ok = (what, cond, detail = '') => { n++; if (!cond) { bad++; console.log(`✗ ${what} ${detail}`); } };

// a small seeded generator, so a failure is the same on every run
let seed = 12345;
const rnd = () => { seed = (seed * 1103515245 + 12345) >>> 0; return seed / 4294967296; };
const noisy = (len, mid, amp) => Array.from({ length: len }, () => Math.max(0, mid + (rnd() - 0.5) * 2 * amp));

function same(what, w, h, series, top, capacity) {
  const a = drawArea(canvas(w, h), series, top, capacity), b = drawAreaRef(canvas(w, h), series, top, capacity);
  let diff = 0, first = -1;
  for (let i = 0; i < a.px.length; i++) if (a.px[i] !== b.px[i]) { diff++; if (first < 0) first = i; }
  ok(`${what} (${w}×${h})`, diff === 0, diff ? `${diff} pixels differ, first at x ${first % w} y ${Math.floor(first / w)}: ${a.px[first].toString(16)} vs ${b.px[first].toString(16)}` : '');
}

const C1 = '#0a84ff', C2 = 'rgba(48,209,88,1)';
for (const [w, h] of [[560, 86], [1100, 160], [262, 54], [1100, 170], [97, 40], [2, 3]]) {
  same('a full history, noisy CPU', w, h, [{ values: noisy(240, 0.2, 0.15), color: C1 }], 1, 240);
  same('a few samples (the chart fills in from the right)', w, h, [{ values: noisy(7, 0.5, 0.3), color: C1 }], 1, 240);
  same('flat memory, two series (cache behind used)', w, h,
    [{ values: Array(240).fill(9e9), color: C2 }, { values: Array(240).fill(5e9), color: C1 }], 16e9, 240);
  same('values over the top and under zero are clipped', w, h, [{ values: noisy(240, 1, 1.5).map((v, i) => (i % 9 ? v : -3)), color: C1 }], 1, 240);
  same('two crossing series (network)', w, h, [{ values: noisy(240, 3e5, 3e5), color: C1 }, { values: noisy(240, 2e5, 2e5), color: '#ff9f0a' }], 1e6, 240);
  same('the GPU history (another capacity)', w, h, [{ values: noisy(60, 40, 40), color: '#bf5af2' }], 100, 60);
}
same('one sample draws nothing', 300, 60, [{ values: [0.5], color: C1 }], 1, 240);
same('no samples draws nothing', 300, 60, [{ values: [], color: C1 }], 1, 240);
same('all zero', 300, 60, [{ values: Array(240).fill(0), color: C1 }], 1, 240);
same('all at the top', 300, 60, [{ values: Array(240).fill(1), color: C1 }], 1, 240);

// (0.8.10.5) drawColumns draws a whole chart as the reference does, and an AreaPlot fed sample by sample shows the same
// pixels as its chart drawn whole at the same place (but for the first column, whose line has no column before it, and
// what is left of it for less than a pixel)
for (const [w, h] of [[560, 86], [1100, 160], [262, 54], [97, 40]]) {
  for (const [what, series, top] of [['one series', [{ values: noisy(240, 0.4, 0.6), color: C1 }], 1],
    ['two', [{ values: noisy(240, 3e5, 3e5), color: C1 }, { values: noisy(240, 2e5, 2e5), color: '#ff9f0a' }], 1e6],
    ['a few samples', [{ values: noisy(9, 0.4, 0.2), color: C1 }], 1]]) {
    const a = drawColumns(canvas(w, h), series, top, 240, 0, 0), b = drawAreaRef(canvas(w, h), series, top, 240);
    let diff = 0;
    for (let i = 0; i < a.px.length; i++) if (a.px[i] !== b.px[i]) diff++;
    ok(`drawColumns, ${what} (${w}×${h})`, diff === 0, `${diff} pixels differ`);
  }
  for (const [what, start, per, two] of [['from two samples', 2, 1, false], ['a full history, two series', 240, 1, true], ['four samples at a time', 200, 4, true], ['one or three', 230, 0, false]]) {
    const vals = [noisy(start, 0.4, 0.5), noisy(start, 0.2, 0.3)].slice(0, two ? 2 : 1), colors = [C1, '#ff9f0a'];
    const plot = new AreaPlot(240);
    const series = () => vals.map((values, i) => ({ values, color: colors[i] }));
    plot.draw(series(), w, h, 1, -1);
    const first = plot.cv;
    let bad1 = '', moved = 0;
    for (let t = 0; t < 300 && !bad1; t++) {
      const k = per || (t % 2 ? 3 : 1);
      for (const v of vals) { v.push(...noisy(k, 0.4, 0.6)); while (v.length > 240) v.shift(); }
      if (plot.draw(series(), w, h, 1, k)) moved++;
      const want = drawColumns(canvas(w, h), series(), 1, 240, plot.phase, 0);
      const x0 = Math.max(0, Math.ceil(w - 1 + plot.phase - (vals[0].length - 1) * ((w - 1) / 239)));
      let diff = 0, at = -1;
      for (let i = 0; i < want.px.length; i++) if (want.px[i] !== plot.cv.px[i] && i % w > x0) { diff++; if (at < 0) at = i; }
      if (diff) bad1 = `sample ${t}: ${diff} pixels differ, first at x ${at % w} y ${Math.floor(at / w)}, first column ${x0}`;
      if (plot.phase < 0 || plot.phase >= 1) bad1 = `phase ${plot.phase}`;
    }
    ok(`AreaPlot, ${what} (${w}×${h})`, !bad1, bad1);
    ok(`AreaPlot keeps its canvas (${w}×${h})`, plot.cv === first && moved > 0);
    plot.draw(series(), w, h, 2, 0);
    const b = drawAreaRef(canvas(w, h), series(), 2, 240);
    ok(`AreaPlot, another scale: drawn whole (${w}×${h})`, b.px.every((p, i) => p === plot.cv.px[i]));
  }
}

// (0.8.10.5) the traffic strip by rows draws the same pixels as the per-pixel version
for (const [w, h] of [[336, 52], [246, 40], [1200, 52], [70, 9]]) for (const shift of [0, 0.25, 0.5, 0.99, 1]) for (const quiet of [false, true]) {
  const pairs = Array.from({ length: 61 }, () => (quiet ? [0, 0] : [rnd() * 2e6 * (rnd() > 0.5), rnd() * 3e5 * (rnd() > 0.3)]));
  const o = { top: 1e6, rx: C1, tx: '#ff9f0a', track: 'rgba(255,255,255,0.05)', shift };
  const a = drawMirror(canvas(w, h), pairs, o), b = drawMirrorRef(canvas(w, h), pairs, o);
  ok(`drawMirror ${w}×${h}, shift ${shift}${quiet ? ', quiet' : ''}`, a.px.every((p, i) => p === b.px[i]));
}

console.log(`monitor_draw_test: ${n - bad}/${n} checks`);
process.exit(bad ? 1 : 0);
