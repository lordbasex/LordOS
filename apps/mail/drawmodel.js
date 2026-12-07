// drawmodel.js — the drawing of Mail's Draw tab (apps/mail/DrawCanvas.jsx): strokes, the tools that change them (pen,
// highlighter, eraser, select, lasso), undo and redo, and the drawing as pixels (RGBA) and as a PNG file. Pure: no UI,
// no lord.*. A drawing is immutable; every change returns a new one, so undo is the previous one.
//
//   stroke  { id, tool: 'pen' | 'highlighter', color: '#rrggbb', width, pts: [x0, y0, x1, y1, …] }   canvas points
//   drawing { w, h, strokes: [stroke], sel: [id], undo: [[stroke]], redo: [[stroke]], seq }

export const MAX_STROKES = 2000;          // a drawing never holds more strokes,
export const MAX_POINTS = 200000;         // nor more points in all,
export const MAX_STROKE_POINTS = 4000;    // nor a single stroke more than this (a longer one is cut)
export const MAX_SIDE = 2000;             // the widest or tallest picture a drawing becomes
export const MAX_UNDO = 100;
export const HIGHLIGHT_ALPHA = 0.4;
export const PEN_COLORS = ['#1b1b1f', '#e5484d', '#0a6fd8', '#30a46c', '#f76b15', '#8e4ec6'];
export const HIGHLIGHT_COLORS = ['#ffe629', '#7ce2fe', '#ff8dcc', '#b4f47c'];
export const WIDTHS = [2, 4, 7, 12];

const clampN = (v, lo, hi) => Math.max(lo, Math.min(hi, v));
const okColor = (c) => (/^#[0-9a-f]{6}$/i.test(String(c)) ? String(c).toLowerCase() : '#1b1b1f');

export function newDrawing(w = 720, h = 360) {
  return { w: clampN(Math.round(w), 16, MAX_SIDE), h: clampN(Math.round(h), 16, MAX_SIDE), strokes: [], sel: [], undo: [], redo: [], seq: 1 };
}

export const pointCount = (strokes) => strokes.reduce((n, s) => n + s.pts.length / 2, 0);
export const isEmpty = (d) => d.strokes.length === 0;
export const canUndo = (d) => d.undo.length > 0;
export const canRedo = (d) => d.redo.length > 0;

// a change of the strokes: the old ones go to undo, redo is forgotten
function commit(d, strokes, sel = []) {
  if (strokes === d.strokes) return sel === d.sel ? d : { ...d, sel };
  return { ...d, strokes, sel, undo: [...d.undo.slice(-(MAX_UNDO - 1)), d.strokes], redo: [] };
}

export function undo(d) {
  if (!d.undo.length) return d;
  return { ...d, strokes: d.undo[d.undo.length - 1], undo: d.undo.slice(0, -1), redo: [...d.redo, d.strokes], sel: [] };
}
export function redo(d) {
  if (!d.redo.length) return d;
  return { ...d, strokes: d.redo[d.redo.length - 1], redo: d.redo.slice(0, -1), undo: [...d.undo, d.strokes], sel: [] };
}
export const clear = (d) => (d.strokes.length ? commit(d, []) : d);

// ---- a stroke being drawn (not yet in the drawing) ----

export function beginStroke(d, tool, color, width, x, y) {
  return { id: 0, tool: tool === 'highlighter' ? 'highlighter' : 'pen', color: okColor(color), width: clampN(+width || 2, 1, 40),
    pts: [clampN(x, 0, d.w), clampN(y, 0, d.h)] };
}
// the next point of the stroke; one closer than 1.5 points to the last is not kept (a still hand adds nothing)
export function extendStroke(d, s, x, y) {
  const n = s.pts.length;
  if (n / 2 >= MAX_STROKE_POINTS) return s;
  const px = clampN(x, 0, d.w), py = clampN(y, 0, d.h);
  if (Math.hypot(px - s.pts[n - 2], py - s.pts[n - 1]) < 1.5) return s;
  return { ...s, pts: [...s.pts, px, py] };
}
// Chaikin's corner cutting, once: the hand's corners become curves; the ends stay where they were
export function smooth(pts) {
  const n = pts.length / 2;
  if (n < 3) return pts.slice();
  const out = [pts[0], pts[1]];
  for (let i = 0; i < n - 1; i++) {
    const x0 = pts[2 * i], y0 = pts[2 * i + 1], x1 = pts[2 * i + 2], y1 = pts[2 * i + 3];
    out.push(0.75 * x0 + 0.25 * x1, 0.75 * y0 + 0.25 * y1, 0.25 * x0 + 0.75 * x1, 0.25 * y0 + 0.75 * y1);
  }
  out.push(pts[2 * n - 2], pts[2 * n - 1]);
  return out;
}
// the stroke enters the drawing (smoothed, rounded to tenths); refused (the drawing as it was) past the limits
export function endStroke(d, s) {
  if (!s || d.strokes.length >= MAX_STROKES) return d;
  let pts = s.pts.length >= 6 && s.pts.length / 2 <= MAX_STROKE_POINTS / 2 ? smooth(s.pts) : s.pts.slice();
  pts = pts.map((v) => Math.round(v * 10) / 10);
  if (pointCount(d.strokes) + pts.length / 2 > MAX_POINTS) return d;
  return { ...commit(d, [...d.strokes, { ...s, id: d.seq, pts }]), seq: d.seq + 1 };
}

// ---- geometry ----

export function strokeBounds(s) {
  let x0 = Infinity, y0 = Infinity, x1 = -Infinity, y1 = -Infinity;
  for (let i = 0; i < s.pts.length; i += 2) {
    if (s.pts[i] < x0) x0 = s.pts[i];
    if (s.pts[i] > x1) x1 = s.pts[i];
    if (s.pts[i + 1] < y0) y0 = s.pts[i + 1];
    if (s.pts[i + 1] > y1) y1 = s.pts[i + 1];
  }
  const r = s.width / 2;
  return { x: x0 - r, y: y0 - r, w: x1 - x0 + 2 * r, h: y1 - y0 + 2 * r };
}
// the box around some strokes (all of them by default); null when there are none
export function bounds(strokes) {
  if (!strokes.length) return null;
  let x0 = Infinity, y0 = Infinity, x1 = -Infinity, y1 = -Infinity;
  for (const s of strokes) {
    const b = strokeBounds(s);
    x0 = Math.min(x0, b.x); y0 = Math.min(y0, b.y); x1 = Math.max(x1, b.x + b.w); y1 = Math.max(y1, b.y + b.h);
  }
  return { x: x0, y: y0, w: x1 - x0, h: y1 - y0 };
}
function segDist(px, py, x0, y0, x1, y1) {
  const dx = x1 - x0, dy = y1 - y0, l2 = dx * dx + dy * dy;
  const k = l2 ? clampN(((px - x0) * dx + (py - y0) * dy) / l2, 0, 1) : 0;
  return Math.hypot(px - (x0 + k * dx), py - (y0 + k * dy));
}
// how far a point is from a stroke's line (its width not counted)
export function strokeDist(s, x, y) {
  const p = s.pts;
  if (p.length === 2) return Math.hypot(x - p[0], y - p[1]);
  let best = Infinity;
  for (let i = 0; i + 3 < p.length; i += 2) best = Math.min(best, segDist(x, y, p[i], p[i + 1], p[i + 2], p[i + 3]));
  return best;
}
// the topmost stroke under a point (within `slack` of its ink), or null
export function strokeAt(d, x, y, slack = 4) {
  for (let i = d.strokes.length - 1; i >= 0; i--) {
    const s = d.strokes[i];
    if (strokeDist(s, x, y) <= s.width / 2 + slack) return s;
  }
  return null;
}
export function inPolygon(poly, x, y) {
  let inside = false;
  const n = poly.length / 2;
  for (let i = 0, j = n - 1; i < n; j = i++) {
    const xi = poly[2 * i], yi = poly[2 * i + 1], xj = poly[2 * j], yj = poly[2 * j + 1];
    if ((yi > y) !== (yj > y) && x < ((xj - xi) * (y - yi)) / (yj - yi) + xi) inside = !inside;
  }
  return inside;
}

// ---- tools over the drawing ----

// the eraser takes whole strokes: every one the point (radius r) touches. One undo step per call that removed something;
// eraseStrokes(d, ids) is the same for a drag (the canvas collects the ids and removes them once).
export function erasedAt(d, x, y, r = 8) {
  return d.strokes.filter((s) => strokeDist(s, x, y) <= s.width / 2 + r).map((s) => s.id);
}
export function eraseStrokes(d, ids) {
  const gone = new Set(ids);
  const left = d.strokes.filter((s) => !gone.has(s.id));
  return left.length === d.strokes.length ? d : commit(d, left);
}
export const eraseAt = (d, x, y, r = 8) => eraseStrokes(d, erasedAt(d, x, y, r));

// Select: a click takes the stroke under it (add: with the ones already taken), on nothing it lets go
export function selectAt(d, x, y, add = false) {
  const s = strokeAt(d, x, y);
  if (!s) return add || !d.sel.length ? d : { ...d, sel: [] };
  if (add) return { ...d, sel: d.sel.includes(s.id) ? d.sel.filter((i) => i !== s.id) : [...d.sel, s.id] };
  return d.sel.length === 1 && d.sel[0] === s.id ? d : { ...d, sel: [s.id] };
}
// Lasso: the strokes with most of their points inside the loop
export function lassoSelect(d, poly) {
  if (poly.length < 6) return d.sel.length ? { ...d, sel: [] } : d;
  const sel = [];
  for (const s of d.strokes) {
    let inside = 0;
    const n = s.pts.length / 2;
    for (let i = 0; i < n; i++) if (inPolygon(poly, s.pts[2 * i], s.pts[2 * i + 1])) inside++;
    if (inside * 2 > n) sel.push(s.id);
  }
  return { ...d, sel };
}
export const selectAll = (d) => ({ ...d, sel: d.strokes.map((s) => s.id) });
export const selected = (d) => d.strokes.filter((s) => d.sel.includes(s.id));

// the selection moved by (dx, dy), kept inside the canvas; one undo step
export function moveSelected(d, dx, dy) {
  const b = bounds(selected(d));
  if (!b || (!dx && !dy)) return d;
  const mx = clampN(dx, -b.x, Math.max(-b.x, d.w - (b.x + b.w))), my = clampN(dy, -b.y, Math.max(-b.y, d.h - (b.y + b.h)));
  if (!mx && !my) return d;
  const strokes = d.strokes.map((s) => (d.sel.includes(s.id)
    ? { ...s, pts: s.pts.map((v, i) => Math.round((v + (i % 2 ? my : mx)) * 10) / 10) } : s));
  return commit(d, strokes, d.sel);
}
export function deleteSelected(d) {
  if (!d.sel.length) return d;
  return commit(d, d.strokes.filter((s) => !d.sel.includes(s.id)));
}
export function recolorSelected(d, color) {
  if (!d.sel.length) return d;
  const c = okColor(color);
  return commit(d, d.strokes.map((s) => (d.sel.includes(s.id) && s.color !== c ? { ...s, color: c } : s)), d.sel);
}

// ---- pixels ----

const rgb = (c) => [parseInt(c.slice(1, 3), 16), parseInt(c.slice(3, 5), 16), parseInt(c.slice(5, 7), 16)];

// an RGBA canvas for <Image pixels>; bg: [r, g, b, a] (0..255)
export function canvas(w, h, bg = [255, 255, 255, 255]) {
  const data = new Uint8Array(w * h * 4);
  if (bg[3]) {
    const px = new Uint32Array(data.buffer);
    px.fill(((bg[3] << 24) | (bg[2] << 16) | (bg[1] << 8) | bg[0]) >>> 0);
  }
  return { width: w, height: h, data };
}
export const copyCanvas = (cv) => ({ width: cv.width, height: cv.height, data: new Uint8Array(cv.data) });

// One stroke over a canvas, antialiased. Its coverage is found first (the most any of its segments covers a pixel), then
// blended once: a highlighter that crosses itself does not get darker there. scale: canvas points → pixels; (ox, oy):
// the canvas point at the picture's corner.
export function paintStroke(cv, s, scale = 1, ox = 0, oy = 0) {
  const W = cv.width, H = cv.height, r = Math.max(0.5, (s.width * scale) / 2);
  const b = strokeBounds(s);
  const x0 = Math.max(0, Math.floor((b.x - ox) * scale - 1)), y0 = Math.max(0, Math.floor((b.y - oy) * scale - 1));
  const x1 = Math.min(W - 1, Math.ceil((b.x + b.w - ox) * scale + 1)), y1 = Math.min(H - 1, Math.ceil((b.y + b.h - oy) * scale + 1));
  if (x1 < x0 || y1 < y0) return cv;
  const bw = x1 - x0 + 1, bh = y1 - y0 + 1;
  const cov = new Float32Array(bw * bh);
  const p = s.pts, n = p.length / 2;
  for (let i = 0; i < Math.max(1, n - 1); i++) {
    const ax = (p[2 * i] - ox) * scale, ay = (p[2 * i + 1] - oy) * scale;
    const j = n > 1 ? i + 1 : i;
    const bx = (p[2 * j] - ox) * scale, by = (p[2 * j + 1] - oy) * scale;
    const sx0 = Math.max(x0, Math.floor(Math.min(ax, bx) - r - 1)), sx1 = Math.min(x1, Math.ceil(Math.max(ax, bx) + r + 1));
    const sy0 = Math.max(y0, Math.floor(Math.min(ay, by) - r - 1)), sy1 = Math.min(y1, Math.ceil(Math.max(ay, by) + r + 1));
    const dx = bx - ax, dy = by - ay, l2 = dx * dx + dy * dy;
    for (let y = sy0; y <= sy1; y++) {
      const cy = y + 0.5;
      for (let x = sx0; x <= sx1; x++) {
        const cx = x + 0.5;
        const k = l2 ? Math.max(0, Math.min(1, ((cx - ax) * dx + (cy - ay) * dy) / l2)) : 0;
        const ex = cx - (ax + k * dx), ey = cy - (ay + k * dy);
        const c = r + 0.5 - Math.sqrt(ex * ex + ey * ey);
        if (c > 0) { const o = (y - y0) * bw + (x - x0); if (c > cov[o]) cov[o] = c > 1 ? 1 : c; }
      }
    }
  }
  const [cr, cg, cb] = rgb(s.color), alpha = s.tool === 'highlighter' ? HIGHLIGHT_ALPHA : 1, d = cv.data;
  for (let y = 0; y < bh; y++) {
    for (let x = 0; x < bw; x++) {
      const a = cov[y * bw + x] * alpha;
      if (a <= 0) continue;
      const o = ((y + y0) * W + (x + x0)) * 4, da = d[o + 3] / 255, oa = a + da * (1 - a);
      d[o] = (cr * a + d[o] * da * (1 - a)) / oa;
      d[o + 1] = (cg * a + d[o + 1] * da * (1 - a)) / oa;
      d[o + 2] = (cb * a + d[o + 2] * da * (1 - a)) / oa;
      d[o + 3] = oa * 255;
    }
  }
  return cv;
}

// every stroke over a canvas, in order (highlighters where they were drawn: over what was there, under what came later)
export function paint(cv, strokes, scale = 1, ox = 0, oy = 0) {
  for (const s of strokes) paintStroke(cv, s, scale, ox, oy);
  return cv;
}

// The picture a drawing becomes: only the part that has ink (plus a margin), on white, at `scale` pixels per point, never
// larger than MAX_SIDE. null for an empty drawing.
export function render(d, { scale = 2, margin = 12, bg = [255, 255, 255, 255] } = {}) {
  const b = bounds(d.strokes);
  if (!b) return null;
  const x = Math.max(0, Math.floor(b.x - margin)), y = Math.max(0, Math.floor(b.y - margin));
  const w = Math.min(d.w, Math.ceil(b.x + b.w + margin)) - x, h = Math.min(d.h, Math.ceil(b.y + b.h + margin)) - y;
  const k = Math.min(scale, MAX_SIDE / Math.max(w, h, 1));
  const cv = canvas(Math.max(1, Math.round(w * k)), Math.max(1, Math.round(h * k)), bg);
  paint(cv, d.strokes, k, x, y);
  return { ...cv, pointW: w, pointH: h };
}

// ---- PNG ----
// Our own writer: 8-bit RGB (or RGBA when a pixel is not opaque), each row filtered with Sub or Up (whichever leaves
// more zeros), then deflate with the fixed Huffman codes and run-length matches (distance 1). A drawing is mostly flat
// color, so that is small; nothing here reads a PNG.

let crcTable = null;
function crc32(buf, crc = 0xffffffff) {
  if (!crcTable) {
    crcTable = new Uint32Array(256);
    for (let n = 0; n < 256; n++) { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; crcTable[n] = c >>> 0; }
  }
  for (let i = 0; i < buf.length; i++) crc = crcTable[(crc ^ buf[i]) & 255] ^ (crc >>> 8);
  return crc >>> 0;
}
function adler32(buf) {
  let a = 1, b = 0;
  for (let i = 0; i < buf.length;) {
    const end = Math.min(buf.length, i + 3800);
    for (; i < end; i++) { a += buf[i]; b += a; }
    a %= 65521; b %= 65521;
  }
  return ((b << 16) | a) >>> 0;
}

const LEN_BASE = [3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258];
const LEN_EXTRA = [0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0];

// zlib stream of `raw`: one fixed-Huffman block; a byte repeated 4 times or more becomes a match at distance 1
export function deflateFixed(raw) {
  const out = new Uint8Array(Math.ceil(raw.length * 9 / 8) + 16);
  let pos = 0, acc = 0, nb = 0;
  const bits = (v, n) => {                         // n bits of v, least significant first
    acc |= v << nb; nb += n;
    while (nb >= 8) { out[pos++] = acc & 255; acc >>>= 8; nb -= 8; }
  };
  const code = (v, n) => {                         // a Huffman code: most significant bit first
    let r = 0;
    for (let i = 0; i < n; i++) r |= ((v >> (n - 1 - i)) & 1) << i;
    bits(r, n);
  };
  const sym = (s) => {                             // the fixed literal/length code (RFC 1951, 3.2.6)
    if (s < 144) code(0x30 + s, 8);
    else if (s < 256) code(0x190 + (s - 144), 9);
    else if (s < 280) code(s - 256, 7);
    else code(0xc0 + (s - 280), 8);
  };
  out[pos++] = 0x78; out[pos++] = 0x01;
  bits(1, 1); bits(1, 2);                          // the last block, fixed codes
  let i = 0;
  const n = raw.length;
  while (i < n) {
    const v = raw[i];
    let run = 1;
    while (i + run < n && raw[i + run] === v && run < 259) run++;
    sym(v);
    i++; run--;
    if (run >= 3) {
      let k = LEN_BASE.length - 1;
      while (LEN_BASE[k] > run) k--;
      sym(257 + k);
      if (LEN_EXTRA[k]) bits(run - LEN_BASE[k], LEN_EXTRA[k]);
      code(0, 5);                                  // distance 1
      i += run;
    }
  }
  sym(256);
  if (nb) { out[pos++] = acc & 255; acc = 0; nb = 0; }
  const ad = adler32(raw);
  out[pos++] = ad >>> 24; out[pos++] = (ad >>> 16) & 255; out[pos++] = (ad >>> 8) & 255; out[pos++] = ad & 255;
  return out.subarray(0, pos);
}

function chunk(type, data) {
  const out = new Uint8Array(12 + data.length);
  const dv = new DataView(out.buffer);
  dv.setUint32(0, data.length);
  for (let i = 0; i < 4; i++) out[4 + i] = type.charCodeAt(i);
  out.set(data, 8);
  dv.setUint32(8 + data.length, crc32(out.subarray(4, 8 + data.length)) ^ 0xffffffff);
  return out;
}

// { width, height, data: RGBA } → the PNG file's bytes (Uint8Array)
export function encodePng(cv) {
  const { width: w, height: h, data } = cv;
  if (!(w > 0 && h > 0) || w > MAX_SIDE * 2 || h > MAX_SIDE * 2 || data.length !== w * h * 4) throw new Error('bad picture');
  let alpha = false;
  for (let i = 3; i < data.length; i += 4) if (data[i] !== 255) { alpha = true; break; }
  const bpp = alpha ? 4 : 3, stride = w * bpp;
  const raw = new Uint8Array((stride + 1) * h);
  const cur = new Uint8Array(stride), prev = new Uint8Array(stride), sub = new Uint8Array(stride), up = new Uint8Array(stride);
  for (let y = 0; y < h; y++) {
    for (let x = 0, o = y * w * 4; x < w; x++, o += 4) {
      cur[x * bpp] = data[o]; cur[x * bpp + 1] = data[o + 1]; cur[x * bpp + 2] = data[o + 2];
      if (alpha) cur[x * bpp + 3] = data[o + 3];
    }
    let zs = 0, zu = 0;
    for (let i = 0; i < stride; i++) {
      sub[i] = (cur[i] - (i >= bpp ? cur[i - bpp] : 0)) & 255;
      up[i] = (cur[i] - prev[i]) & 255;
      if (!sub[i]) zs++;
      if (!up[i]) zu++;
    }
    const o = y * (stride + 1);
    if (zu > zs) { raw[o] = 2; raw.set(up, o + 1); } else { raw[o] = 1; raw.set(sub, o + 1); }
    prev.set(cur);
  }
  const ihdr = new Uint8Array(13);
  const dv = new DataView(ihdr.buffer);
  dv.setUint32(0, w); dv.setUint32(4, h);
  ihdr[8] = 8; ihdr[9] = alpha ? 6 : 2;
  const parts = [new Uint8Array([137, 80, 78, 71, 13, 10, 26, 10]), chunk('IHDR', ihdr), chunk('IDAT', deflateFixed(raw)), chunk('IEND', new Uint8Array(0))];
  const out = new Uint8Array(parts.reduce((n, p) => n + p.length, 0));
  let pos = 0;
  for (const p of parts) { out.set(p, pos); pos += p.length; }
  return out;
}

// the drawing as a PNG file: { bytes, width, height, pointW, pointH } or null when it is empty
export function drawingPng(d, opts) {
  const cv = render(d, opts);
  if (!cv) return null;
  return { bytes: encodePng(cv), width: cv.width, height: cv.height, pointW: cv.pointW, pointH: cv.pointH };
}
