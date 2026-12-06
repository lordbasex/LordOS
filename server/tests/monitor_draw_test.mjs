// monitor_draw_test.mjs — (0.8.10) Monitor charts (apps/monitor/draw.js): drawArea, the version written for QuickJS
// (native row fills, looked-up soft edges), draws the same pixels as drawAreaRef, the per-pixel version it replaced,
// for full, partly filled, flat, noisy, clipped and two-series charts at the sizes the Monitor uses. Run by
// tests/run_suites.sh (needs node).
import { canvas, drawArea, drawAreaRef } from '../../apps/monitor/draw.js';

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

console.log(`monitor_draw_test: ${n - bad}/${n} checks`);
process.exit(bad ? 1 : 0);
