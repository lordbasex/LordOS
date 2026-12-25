// draw.js — dibujo en píxeles RGBA (prop `pixels` de <Image>) para los gráficos y el ícono del
// Monitor (el mapa lo dibuja lord-server: server/src/monitor/map.c). Todo con Uint32Array (un
// píxel por escritura) y solo cuando cambian los datos.

const cache = new Map();

// '#rgb' | '#rrggbb' | '#rrggbbaa' | 'rgb(…)' | 'rgba(…)' → [r, g, b, a(0..1)]
export function parseColor(c) {
  if (cache.has(c)) return cache.get(c);
  let out = [10, 132, 255, 1];
  const s = String(c || '').trim();
  let m;
  if ((m = /^#([0-9a-f]{3,8})$/i.exec(s))) {
    const h = m[1];
    if (h.length === 3) out = [...h].map((x) => parseInt(x + x, 16)).concat(1);
    else if (h.length >= 6) out = [parseInt(h.slice(0, 2), 16), parseInt(h.slice(2, 4), 16), parseInt(h.slice(4, 6), 16), h.length === 8 ? parseInt(h.slice(6, 8), 16) / 255 : 1];
  } else if ((m = /^rgba?\(([^)]+)\)$/i.exec(s))) {
    const p = m[1].split(/[ ,/]+/).filter(Boolean).map(Number);
    out = [p[0] | 0, p[1] | 0, p[2] | 0, p.length > 3 ? p[3] : 1];
  }
  cache.set(c, out);
  return out;
}

// RGBA (little-endian) empaquetado para Uint32Array
export const pack = (r, g, b, a) => ((Math.round(a * 255) << 24) | (b << 16) | (g << 8) | r) >>> 0;

export function canvas(w, h) {
  w = Math.max(1, Math.min(4096, Math.round(w)));
  h = Math.max(1, Math.min(4096, Math.round(h)));
  const data = new Uint8Array(w * h * 4);
  return { width: w, height: h, data, px: new Uint32Array(data.buffer) };
}

// Mezcla "over" de un color con alfa sobre el píxel i.
export function blend(cv, i, r, g, b, a) {
  if (a <= 0) return;
  const d = cv.data, o = i * 4, da = d[o + 3] / 255;
  const oa = a + da * (1 - a);
  if (oa <= 0) return;
  d[o] = (r * a + d[o] * da * (1 - a)) / oa;
  d[o + 1] = (g * a + d[o + 1] * da * (1 - a)) / oa;
  d[o + 2] = (b * a + d[o + 2] * da * (1 - a)) / oa;
  d[o + 3] = oa * 255;
}

// A series' colours for a chart `h` px high, worked out once: the fill's gradient per row, the line and its soft edges
// (over an empty pixel, and per row over the fill: 0 until a row needs it). Kept per colour and height (a few).
const toneCache = new Map();
function tones(color, h) {
  const key = `${color}|${h}`;
  let t = toneCache.get(key);
  if (t) return t;
  if (toneCache.size > 64) toneCache.clear();
  const [r, g, b] = parseColor(color);
  const grad = new Uint32Array(h);
  for (let y = 0; y < h; y++) grad[y] = pack(r, g, b, 0.32 - 0.3 * (y / h));
  const one = canvas(1, 1);
  const over = (a) => { one.px[0] = 0; blend(one, 0, r, g, b, a); return one.px[0]; };
  t = { grad, solid: pack(r, g, b, 1), above0: over(0.45), below0: over(0.3), aboveG: new Uint32Array(h), belowG: new Uint32Array(h) };
  toneCache.set(key, t);
  return t;
}

// Area chart: series [{ values, color }] of up to `capacity` samples, aligned to the right (the newest at the edge).
// A gradient fill (0.32 → 0.02, as in TangoOS) and a line.
//
// (0.8.10) Written for QuickJS, where every JavaScript operation is interpreted (a pixel write is about 100 ns): the
// Monitor draws every chart again on every tick, 21 of them on the CPU tab of a 20-thread machine, and the per-pixel
// version (drawAreaRef below, kept for the test that checks both draw the same pixels) held the main thread
// 50–75 ms a tick (the stall detector's "window monitor" lines). The same picture with far fewer operations:
// - between two samples the curve is straight, so its y changes by a constant per column (no division, floor or
//   Math call per pixel; a segment that leaves 0..top is still clamped pixel by pixel);
// - the fill goes by whole rows with TypedArray.fill (native) from a cut row down: for the first series the median
//   of its samples (above the cut a column is filled down to it, under it the pixels above the curve are cleared
//   again), for a series drawn over another its lowest point (what is under it must stay; a column found lower after
//   all draws the chart again with the reference);
// - the colours (gradient, line, soft edges) are worked out once per colour and height (tones), and a soft edge is
//   looked up when the pixel under it is empty or the series' own fill, blended only otherwise;
// - a chart with one series draws its line in the same pass as its fill.
export function drawArea(cv, series, top, capacity) {
  const { width: w, height: h, px } = cv;
  px.fill(0);
  if (!(top > 0) || h < 3) return drawAreaRef(cv, series, top, capacity);
  const step = (w - 1) / (capacity - 1);
  const span = h - 3, base = h - 1, k = span / top;
  const drawn = series.filter((s) => s.values.length >= 2 && Math.ceil((capacity - s.values.length) * step) < w);
  const single = drawn.length === 1;
  const one = canvas(1, 1), later = [];
  let redo = false;
  drawn.forEach((s, si) => {
    if (redo) return;
    const vs = s.values, n = vs.length, off = capacity - n;
    const [r, g, b] = parseColor(s.color);
    const tone = tones(s.color, h), { grad, solid, above0, below0, aboveG, belowG } = tone;
    const over = (bg, a) => { one.px[0] = bg; blend(one, 0, r, g, b, a); return one.px[0]; };
    const col = new Float32Array(w), start = new Int32Array(w);
    const x0 = Math.ceil(off * step);
    // the cut row, from the samples sorted natively
    const sorted = Float64Array.from(vs).sort();
    let cv0 = si === 0 ? sorted[n >> 1] : sorted[0];
    cv0 = cv0 < top ? (cv0 > 0 ? cv0 : 0) : top;
    let cut = Math.ceil(base - cv0 * k + (si === 0 ? 0 : 0.001));
    cut = cut < 0 ? 0 : cut > h ? h : cut;
    for (let y = cut; y < h; y++) px.fill(grad[y], y * w + x0, y * w + w);
    // the curve: col[x] (float32, as the reference keeps it) and start[x], its first filled row (its ceil), each
    // column's fill above or below the cut and, for a single series, its line
    let pc = -1, pf = -1;                       // the column before's ceil and floor (none yet)
    for (let x = x0; x < w;) {
      const fi = x / step - off;
      let i = Math.floor(fi);
      if (i < 0) i = 0;                         // float rounding at the first column
      let va, vb, xe;
      if (i + 1 >= n) {                         // past the last sample (rounding at the right edge): flat
        va = vb = vs[n - 1];
        xe = w;
      } else {
        va = vs[i]; vb = vs[i + 1];
        xe = Math.ceil((i + 1 + off) * step);   // the segment's columns: up to the first whose fi reaches i + 1
        if (xe <= x) xe = x + 1;
        if (xe > w) xe = w;
      }
      const straight = va >= 0 && va <= top && vb >= 0 && vb <= top;
      const dy = -((vb - va) * k) / step;
      let yv = base - (va + (vb - va) * ((x / step - off) - i)) * k;
      for (; x < xe; x++) {
        if (straight) { col[x] = yv; yv += dy; } else {
          const f = (x / step - off) - i;
          let v = va * (1 - f) + vb * f;
          v = v < top ? (v > 0 ? v : 0) : top;
          col[x] = base - v * k;
        }
        const fy = col[x];
        let c = fy | 0;
        if (c < fy) c++;
        start[x] = c;
        if (c < cut) for (let y = c, j = c * w + x; y < cut; y++, j += w) px[j] = grad[y];
        else if (c > cut) { if (si) redo = true; for (let j = cut * w + x, e = c * w + x; j < e; j += w) px[j] = 0; }
        if (!single) continue;
        // the line, 1.6 px: a vertical run from the column before's y to this one's, a soft edge above and below
        const f = c > fy ? c - 1 : c;
        if (pc < 0) { pc = c; pf = f; }
        let lo = f < pf ? f : pf, hi = c > pc ? c : pc;
        pc = c; pf = f;
        if (lo < 0) lo = 0;
        if (hi > base) hi = base;
        for (let j = lo * w + x, e = hi * w + x; j <= e; j += w) px[j] = solid;
        if (lo > 0) {
          const y = lo - 1, j = y * w + x, q = px[j];
          if (q === 0) px[j] = above0;
          else if (q === grad[y]) px[j] = aboveG[y] || (aboveG[y] = over(q, 0.45));
          else blend(cv, j, r, g, b, 0.45);
        }
        if (hi < base) {
          const y = hi + 1, j = y * w + x, q = px[j];
          if (q === 0) px[j] = below0;
          else if (q === grad[y]) px[j] = belowG[y] || (belowG[y] = over(q, 0.3));
          else blend(cv, j, r, g, b, 0.3);
        }
      }
    }
    later.push({ col, start, tone, over, r, g, b, x0 });
  });
  if (redo) return drawAreaRef(cv, series, top, capacity);
  if (single) return cv;
  // more than one series: the lines after every fill, as the reference draws them
  for (const { col, start, tone, over, r, g, b, x0 } of later) {
    const { solid, grad, above0, below0, aboveG, belowG } = tone;
    let pc = start[x0], pf = pc > col[x0] ? pc - 1 : pc;
    for (let x = x0; x < w; x++) {
      const c = start[x], f = c > col[x] ? c - 1 : c;
      let lo = f < pf ? f : pf, hi = c > pc ? c : pc;
      pc = c; pf = f;
      if (lo < 0) lo = 0;
      if (hi > base) hi = base;
      for (let j = lo * w + x, e = hi * w + x; j <= e; j += w) px[j] = solid;
      if (lo > 0) {
        const y = lo - 1, j = y * w + x, q = px[j];
        if (q === 0) px[j] = above0;
        else if (q === grad[y]) px[j] = aboveG[y] || (aboveG[y] = over(q, 0.45));
        else blend(cv, j, r, g, b, 0.45);
      }
      if (hi < base) {
        const y = hi + 1, j = y * w + x, q = px[j];
        if (q === 0) px[j] = below0;
        else if (q === grad[y]) px[j] = belowG[y] || (belowG[y] = over(q, 0.3));
        else blend(cv, j, r, g, b, 0.3);
      }
    }
  }
  return cv;
}

// The columns [xa, w) of the same chart, with its newest sample `phase` pixels (0 ≤ phase < 1) past the last column:
// what a new sample brings (AreaPlot). A column is drawn whole (what was there goes) and needs only the curve at the
// column before it, for the line.
export function drawColumns(cv, series, top, capacity, phase, xa) {
  const { width: w, height: h, px } = cv;
  const step = (w - 1) / (capacity - 1), base = h - 1, k = (h - 3) / top;
  for (let x = xa; x < w; x++) for (let j = x, e = h * w; j < e; j += w) px[j] = 0;
  const drawn = series.filter((s) => s.values.length >= 2);
  // the row of the curve at column x (float32, as drawArea keeps it), -1 before the first sample
  const at = (vs, x) => {
    const fi = (x - phase) / step - (capacity - vs.length);
    if (fi < 0) return -1;
    const i = Math.floor(fi), f = fi - i;
    let v = i + 1 < vs.length ? vs[i] * (1 - f) + vs[i + 1] * f : vs[vs.length - 1];
    v = v < top ? (v > 0 ? v : 0) : top;
    return Math.fround(base - v * k);
  };
  const cols = drawn.map((s) => {
    const { grad } = tones(s.color, h), ys = [at(s.values, xa - 1)];
    for (let x = xa; x < w; x++) {
      const y = at(s.values, x);
      ys.push(y);
      if (y >= 0) for (let r = Math.ceil(y), j = r * w + x; r < h; r++, j += w) px[j] = grad[r];
    }
    return ys;
  });
  drawn.forEach((s, si) => {
    const { solid } = tones(s.color, h), [r, g, b] = parseColor(s.color), ys = cols[si];
    for (let x = xa; x < w; x++) {
      const y = ys[x - xa + 1], p = ys[x - xa];
      if (y < 0) continue;
      const a = p < 0 || x === 0 ? y : p;
      const lo = Math.max(0, Math.floor(a < y ? a : y)), hi = Math.min(base, Math.ceil(a > y ? a : y));
      for (let j = lo * w + x, e = hi * w + x; j <= e; j += w) px[j] = solid;
      if (lo > 0) blend(cv, (lo - 1) * w + x, r, g, b, 0.45);
      if (hi < base) blend(cv, (hi + 1) * w + x, r, g, b, 0.3);
    }
  });
  return cv;
}

// (0.8.10.5) A chart that keeps its pixels between samples: a new one moves the picture left (one native copy) and draws
// only the columns it brings, two or three instead of a thousand. The curve advances by whole pixels: the rest of a step
// is kept (phase), so the newest sample is at the right edge or up to a pixel past it, never short of it. It is drawn
// whole (drawArea) at first and when its size, its scale, its colours or most of its samples change.
export class AreaPlot {
  constructor(capacity) { this.capacity = capacity; this.cv = null; this.key = ''; this.phase = 0; }

  // series: [{ values, color }] (values: every sample, the newest last); added: how many of them are new since the last
  // call (-1: not known). Returns whether a pixel may have changed; cv has the picture.
  draw(series, w, h, top, added) {
    const cap = this.capacity, key = `${w}|${h}|${top}|${series.map((s) => s.color).join('|')}`;
    const step = (w - 1) / (cap - 1), n = series[0] ? series[0].values.length : 0;
    const go = this.phase + added * step, shift = Math.floor(go);
    if (key !== this.key || added < 0 || n - added < 2 || shift * 2 > w || h < 3) {
      if (!this.cv || this.cv.width !== w || this.cv.height !== h) this.cv = canvas(w, h);
      this.key = key;
      this.phase = 0;
      drawArea(this.cv, series, top, cap);
      return true;
    }
    this.phase = go - shift;
    if (!shift) return false;
    const { px } = this.cv;
    px.copyWithin(0, shift);
    // the oldest sample has left: its last piece, before the one that is now first
    if (n >= cap && this.phase > 0) for (let j = 0; j < px.length; j += w) px[j] = 0;
    drawColumns(this.cv, series, top, cap, this.phase, w - shift);
    return true;
  }
}

// The per-pixel version drawArea replaced (0.8.10): the reference the model test compares it with.
export function drawAreaRef(cv, series, top, capacity) {
  const { width: w, height: h, px } = cv;
  px.fill(0);
  const step = (w - 1) / (capacity - 1);
  const ys = series.map((s) => {
    const vs = s.values, n = vs.length, off = capacity - n;
    const col = new Float32Array(w).fill(-1);
    if (n < 2) return col;
    const x0 = Math.ceil(off * step);
    for (let x = x0; x < w; x++) {
      const fi = x / step - off, i = Math.floor(fi), f = fi - i;
      const v = i + 1 < n ? vs[i] * (1 - f) + vs[i + 1] * f : vs[n - 1];
      col[x] = h - 1 - (Math.max(0, Math.min(v, top)) / top) * (h - 3);
    }
    return col;
  });
  series.forEach((s, k) => {
    const [r, g, b] = parseColor(s.color), col = ys[k];
    const grad = new Uint32Array(h);
    for (let y = 0; y < h; y++) grad[y] = pack(r, g, b, 0.32 - 0.3 * (y / h));
    for (let x = 0; x < w; x++) {
      const y0 = col[x];
      if (y0 < 0) continue;
      for (let y = Math.ceil(y0); y < h; y++) px[y * w + x] = grad[y];
    }
  });
  series.forEach((s, k) => {
    const [r, g, b] = parseColor(s.color), col = ys[k], solid = pack(r, g, b, 1);
    let prev = -1;
    for (let x = 0; x < w; x++) {
      const y = col[x];
      if (y < 0) { prev = -1; continue; }
      const a = prev < 0 ? y : prev, lo = Math.max(0, Math.floor(Math.min(a, y))), hi = Math.min(h - 1, Math.ceil(Math.max(a, y)));
      for (let yy = lo; yy <= hi; yy++) px[yy * w + x] = solid;
      if (lo > 0) blend(cv, (lo - 1) * w + x, r, g, b, 0.45);
      if (hi + 1 < h) blend(cv, (hi + 1) * w + x, r, g, b, 0.3);
      prev = y;
    }
  });
  return cv;
}

// Barras de subida (arriba) y bajada (abajo) por segundo: pares [rx, tx].
export function drawBars(cv, pairs, colors) {
  const { width: w, height: h, px } = cv;
  px.fill(0);
  const n = pairs.length;
  if (!n) return cv;
  const top = Math.max(1, ...pairs.map(([a, b]) => Math.max(a, b)));
  const mid = Math.floor(h / 2), bw = w / n;
  const [cr, cg, cb] = parseColor(colors[0]), [tr, tg, tb] = parseColor(colors[1]);
  const down = pack(cr, cg, cb, 0.9), up = pack(tr, tg, tb, 0.9);
  for (let i = 0; i < n; i++) {
    const x0 = Math.floor(i * bw), x1 = Math.max(x0 + 1, Math.floor((i + 1) * bw) - 1);
    const hu = Math.round((pairs[i][1] / top) * (mid - 1)), hd = Math.round((pairs[i][0] / top) * (mid - 1));
    for (let x = x0; x < x1 && x < w; x++) {
      for (let y = mid - hu; y < mid; y++) px[y * w + x] = up;
      for (let y = mid + 1; y <= mid + hd && y < h; y++) px[y * w + x] = down;
    }
  }
  return cv;
}

// Mirrored traffic chart: one bar per time bucket, sent (tx) above the baseline and received (rx)
// below, every bar on a faint full-height track so the chart reads as one continuous strip even
// when idle. pairs: [rx, tx] per bucket, oldest first; the newest bar ends at the right edge.
// shift (0..1): how far the newest bucket has filled (it grows in from the right edge while the
// others slide left), so the strip scrolls smoothly instead of jumping one bar at a time. top: the
// value that fills half the height.
// (0.8.10.5) The track is one row of pixels copied down (native), and only the bars that rise over it are drawn, by rows:
// the strip slides four times a second and nearly all of it is the track. drawMirrorRef, below, is the per-pixel version
// it replaced, for the test that checks both draw the same.
export function drawMirror(cv, pairs, { top, rx, tx, track, shift = 0, gap = 1 }) {
  const { width: w, height: h, px } = cv;
  px.fill(0);
  const n = pairs.length;
  if (!n) return cv;
  const half = Math.floor((h - 1) / 2), mid = half;            // row `mid` is the baseline
  const bw = w / (n - 1);                                      // one bucket hangs off the left edge while scrolling
  const [rr, rg, rb] = parseColor(rx), [tr, tg, tb] = parseColor(tx), [kr, kg, kb, ka] = parseColor(track);
  const trackPx = pack(kr, kg, kb, ka), down = pack(rr, rg, rb, 0.95), up = pack(tr, tg, tb, 0.95);
  const downTop = pack(rr, rg, rb, 1), upTop = pack(tr, tg, tb, 1);
  const base = pack(kr, kg, kb, Math.min(1, ka * 3));
  const scale = (v) => (v > 0 ? Math.max(1, Math.round((Math.min(v, top) / top) * half)) : 0);   // anything moving shows at least 1 px
  const row = new Uint32Array(w), mids = new Uint32Array(w), bars = [];
  for (let i = 0; i < n; i++) {
    // the newest bucket (still filling) grows in from the right edge; the others slide left with it
    const right = i === n - 1 ? w : w - shift * bw - (n - 2 - i) * bw;
    const left = i === n - 1 ? w - shift * bw : right - bw;
    const x0 = Math.max(0, Math.round(left)), x1 = Math.min(w, Math.round(right) - gap);
    if (x1 <= x0) continue;
    row.fill(trackPx, x0, x1);
    mids.fill(base, x0, x1);
    const hu = scale(pairs[i][1]), hd = scale(pairs[i][0]);
    if (hu || hd) bars.push(x0, x1, hu, hd);
  }
  for (let j = 0; j < px.length; j += w) px.set(row, j);
  px.set(mids, mid * w);
  for (let i = 0; i < bars.length; i += 4) {
    const x0 = bars[i], x1 = bars[i + 1], hu = bars[i + 2], hd = bars[i + 3];
    for (let y = mid - hu; y < mid; y++) px.fill(y === mid - hu ? upTop : up, y * w + x0, y * w + x1);
    for (let y = mid + 1; y <= mid + hd && y < h; y++) px.fill(y === mid + hd ? downTop : down, y * w + x0, y * w + x1);
  }
  return cv;
}

export function drawMirrorRef(cv, pairs, { top, rx, tx, track, shift = 0, gap = 1 }) {
  const { width: w, height: h, px } = cv;
  px.fill(0);
  const n = pairs.length;
  if (!n) return cv;
  const half = Math.floor((h - 1) / 2), mid = half;            // row `mid` is the baseline
  const bw = w / (n - 1);                                      // one bucket hangs off the left edge while scrolling
  const [rr, rg, rb] = parseColor(rx), [tr, tg, tb] = parseColor(tx), [kr, kg, kb, ka] = parseColor(track);
  const trackPx = pack(kr, kg, kb, ka), down = pack(rr, rg, rb, 0.95), up = pack(tr, tg, tb, 0.95);
  const downTop = pack(rr, rg, rb, 1), upTop = pack(tr, tg, tb, 1);
  const base = pack(kr, kg, kb, Math.min(1, ka * 3));
  const scale = (v) => (v > 0 ? Math.max(1, Math.round((Math.min(v, top) / top) * half)) : 0);   // anything moving shows at least 1 px
  for (let i = 0; i < n; i++) {
    // the newest bucket (still filling) grows in from the right edge; the others slide left with it
    const right = i === n - 1 ? w : w - shift * bw - (n - 2 - i) * bw;
    const left = i === n - 1 ? w - shift * bw : right - bw;
    const x0 = Math.max(0, Math.round(left)), x1 = Math.min(w, Math.round(right) - gap);
    if (x1 <= x0) continue;
    const hu = scale(pairs[i][1]), hd = scale(pairs[i][0]);
    for (let x = x0; x < x1; x++) {
      for (let y = 0; y < h; y++) px[y * w + x] = trackPx;
      for (let y = mid - hu; y < mid; y++) px[y * w + x] = y === mid - hu ? upTop : up;
      for (let y = mid + 1; y <= mid + hd && y < h; y++) px[y * w + x] = y === mid + hd ? downTop : down;
      px[mid * w + x] = base;
    }
  }
  return cv;
}

// Punto con borde suave (radio en px, centro en x, y).
export function dot(cv, cx, cy, rad, color, alpha = 1) {
  const [r, g, b] = parseColor(color);
  const { width: w, height: h } = cv;
  for (let y = Math.max(0, Math.floor(cy - rad - 1)); y <= Math.min(h - 1, Math.ceil(cy + rad + 1)); y++) {
    for (let x = Math.max(0, Math.floor(cx - rad - 1)); x <= Math.min(w - 1, Math.ceil(cx + rad + 1)); x++) {
      const d = Math.hypot(x + 0.5 - cx, y + 0.5 - cy);
      const a = Math.max(0, Math.min(1, rad + 0.5 - d));
      if (a > 0) blend(cv, y * w + x, r, g, b, a * alpha);
    }
  }
}

// Escala "linda" para el eje Y: 1, 2, 2.5, 5 × 10^n.
export function niceMax(v) {
  if (!(v > 0)) return 1;
  const p = Math.pow(10, Math.floor(Math.log10(v)));
  for (const m of [1, 2, 2.5, 5, 10]) if (m * p >= v) return m * p;
  return 10 * p;
}
