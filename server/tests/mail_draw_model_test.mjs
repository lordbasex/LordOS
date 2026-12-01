// Mail's drawing (apps/mail/drawmodel.js, the Draw tab), from server/: node tests/mail_draw_model_test.mjs
import assert from 'node:assert/strict';
import zlib from 'node:zlib';
import * as D from '../../apps/mail/drawmodel.js';

let n = 0;
const ok = (c, m) => { assert.ok(c, m); n++; };
const eq = (a, b, m) => { assert.deepEqual(a, b, m); n++; };

// a stroke through some points
const draw = (d, pts, tool = 'pen', color = '#e5484d', width = 4) => {
  let s = D.beginStroke(d, tool, color, width, pts[0][0], pts[0][1]);
  for (const [x, y] of pts.slice(1)) s = D.extendStroke(d, s, x, y);
  return D.endStroke(d, s);
};

// ---- a new drawing, its limits ----
let d = D.newDrawing(400, 200);
eq([d.w, d.h, d.strokes.length], [400, 200, 0], 'new');
ok(D.isEmpty(d) && !D.canUndo(d) && !D.canRedo(d), 'empty');
eq([D.newDrawing(5, 99999).w, D.newDrawing(5, 99999).h], [16, D.MAX_SIDE], 'size clamped');
ok(D.render(d) === null && D.drawingPng(d) === null, 'nothing to render');

// ---- strokes ----
let s = D.beginStroke(d, 'pen', 'red', 999, -5, 500);
eq([s.color, s.width, s.pts], ['#1b1b1f', 40, [0, 200]], 'bad color and width fixed, point inside');
s = D.beginStroke(d, 'pen', '#E5484D', 4, 10, 10);
eq(s.color, '#e5484d', 'color lowercased');
ok(D.extendStroke(d, s, 10.5, 10.5) === s, 'a still hand adds nothing');
s = D.extendStroke(d, s, 50, 10);
eq(s.pts, [10, 10, 50, 10], 'extended');
d = D.endStroke(d, s);
eq([d.strokes.length, d.strokes[0].id, d.seq], [1, 1, 2], 'in the drawing');
ok(D.canUndo(d) && !D.isEmpty(d), 'undo possible');
// smoothing keeps the ends and cuts the corner
const sm = D.smooth([0, 0, 10, 0, 10, 10]);
eq([sm[0], sm[1], sm[sm.length - 2], sm[sm.length - 1]], [0, 0, 10, 10], 'ends kept');
ok(!sm.some((v, i) => i % 2 === 0 && v === 10 && sm[i + 1] === 0), 'the corner is gone');
eq(D.smooth([1, 2, 3, 4]), [1, 2, 3, 4], 'two points: as they were');
d = draw(d, [[20, 50], [60, 90], [100, 50]]);
ok(d.strokes[1].pts.length > 6 && d.strokes[1].pts.every((v) => Math.round(v * 10) === v * 10), 'smoothed, tenths');
// a dot
d = draw(d, [[300, 150]]);
eq(d.strokes[2].pts, [300, 150], 'a dot is a stroke');
// one stroke never longer than its limit
let long = D.beginStroke(d, 'pen', '#000000', 2, 0, 0);
for (let i = 1; i < D.MAX_STROKE_POINTS + 50; i++) long = D.extendStroke(d, long, (i * 2) % 400, i % 2 ? 100 : 0);
eq(long.pts.length / 2, D.MAX_STROKE_POINTS, 'stroke cut at its limit');
// the drawing's limits
const full = { ...d, strokes: Array.from({ length: D.MAX_STROKES }, (_, i) => ({ id: i + 10, tool: 'pen', color: '#000000', width: 2, pts: [1, 1] })) };
ok(draw(full, [[5, 5], [9, 9]]) === full, 'no stroke past MAX_STROKES');
const heavy = { ...d, strokes: [{ id: 9, tool: 'pen', color: '#000000', width: 2, pts: new Array(D.MAX_POINTS * 2).fill(1) }] };
ok(draw(heavy, [[5, 5], [9, 9]]) === heavy, 'no point past MAX_POINTS');
eq(D.pointCount(heavy.strokes), D.MAX_POINTS, 'points counted');

// ---- undo, redo, clear ----
const three = d;
d = D.undo(d);
eq(d.strokes.length, 2, 'undo');
ok(D.canRedo(d), 'redo possible');
d = D.redo(d);
eq(d.strokes, three.strokes, 'redo');
ok(D.redo(d) === d, 'nothing to redo');
d = draw(D.undo(d), [[5, 5], [30, 30]]);
ok(!D.canRedo(d), 'a new stroke forgets redo');
d = D.clear(d);
ok(D.isEmpty(d) && D.clear(d) === d, 'clear, once');
d = D.undo(d);
eq(d.strokes.length, 3, 'clear undone');
let u = D.newDrawing(100, 100);
for (let i = 0; i < D.MAX_UNDO + 20; i++) u = draw(u, [[i % 90, 5], [i % 90 + 5, 50]]);
eq(u.undo.length, D.MAX_UNDO, 'undo bounded');

// ---- geometry ----
d = D.newDrawing(400, 200);
d = draw(d, [[10, 10], [110, 10]], 'pen', '#000000', 4);          // 1: a line at the top
d = draw(d, [[200, 100], [260, 100]], 'highlighter', '#ffe629', 12); // 2
d = draw(d, [[300, 150]], 'pen', '#0a6fd8', 7);                     // 3: a dot
eq(D.strokeBounds(d.strokes[0]), { x: 8, y: 8, w: 104, h: 4 }, 'stroke bounds with its width');
eq(D.bounds(d.strokes), { x: 8, y: 8, w: 295.5, h: 145.5 }, 'bounds of all');
ok(D.bounds([]) === null, 'no bounds of nothing');
eq(D.strokeDist(d.strokes[0], 60, 13), 3, 'distance to a segment');
eq(D.strokeDist(d.strokes[2], 303, 154), 5, 'distance to a dot');
eq(D.strokeAt(d, 60, 12).id, 1, 'hit');
ok(D.strokeAt(d, 60, 40) === null, 'miss');
ok(D.inPolygon([0, 0, 10, 0, 10, 10, 0, 10], 5, 5) && !D.inPolygon([0, 0, 10, 0, 10, 10, 0, 10], 15, 5), 'point in polygon');

// ---- eraser ----
eq(D.erasedAt(d, 60, 12), [1], 'what the eraser touches');
let e = D.eraseAt(d, 60, 12);
eq(e.strokes.map((x) => x.id), [2, 3], 'erased whole');
ok(D.eraseAt(d, 60, 60) === d, 'nothing under the eraser: no undo step');
eq(D.undo(e).strokes.length, 3, 'erase undone');
eq(D.eraseStrokes(d, [1, 3, 99]).strokes.map((x) => x.id), [2], 'a drag erases several in one step');

// ---- select, lasso, move, delete, recolor ----
let q = D.selectAt(d, 60, 11);
eq(q.sel, [1], 'select');
ok(D.selectAt(q, 60, 11) === q, 'same again: nothing changes');
eq(D.selectAt(q, 230, 100, true).sel, [1, 2], 'add');
eq(D.selectAt(D.selectAt(q, 230, 100, true), 60, 11, true).sel, [2], 'add again lets go');
eq(D.selectAt(q, 380, 190).sel, [], 'a click on nothing lets go');
eq(D.lassoSelect(d, [190, 80, 320, 80, 320, 170, 190, 170]).sel, [2, 3], 'lasso takes what is inside');
eq(D.lassoSelect(d, [0, 0, 60, 0, 60, 30, 0, 30]).sel, [], 'half inside (not most of it) is not taken');
eq(D.lassoSelect(q, [1, 1, 2, 2]).sel, [], 'a loop of two points selects nothing');
eq(D.selectAll(d).sel, [1, 2, 3], 'select all');
eq(D.selected(q).map((x) => x.id), [1], 'the selected strokes');
let m = D.moveSelected(q, 20, 30);
eq(m.strokes[0].pts.slice(0, 2), [30, 40], 'moved');
eq([m.sel, m.strokes[1].pts], [[1], d.strokes[1].pts], 'still selected, the others where they were');
eq(D.undo(m).strokes[0].pts.slice(0, 2), [10, 10], 'move undone');
m = D.moveSelected(q, -500, -500);
eq(D.strokeBounds(m.strokes[0]), { x: 0, y: 0, w: 104, h: 4 }, 'kept inside the canvas');
ok(D.moveSelected(q, 0, 0) === q && D.moveSelected(d, 5, 5) === d, 'no move: no undo step');
eq(D.deleteSelected(q).strokes.map((x) => x.id), [2, 3], 'delete');
ok(D.deleteSelected(d) === d, 'nothing selected');
eq(D.recolorSelected(q, '#30A46C').strokes[0].color, '#30a46c', 'recolor');

// ---- pixels ----
const px = (cv, x, y) => Array.from(cv.data.slice((y * cv.width + x) * 4, (y * cv.width + x) * 4 + 4));
let cv = D.canvas(40, 20);
eq(px(cv, 0, 0), [255, 255, 255, 255], 'white canvas');
eq(px(D.canvas(4, 4, [0, 0, 0, 0]), 1, 1), [0, 0, 0, 0], 'clear canvas');
D.paintStroke(cv, { tool: 'pen', color: '#e5484d', width: 6, pts: [5, 10.3, 35, 10.3] });
eq(px(cv, 20, 10), [229, 72, 77, 255], 'ink at the middle');
eq(px(cv, 20, 2), [255, 255, 255, 255], 'paper away from it');
const edge = px(cv, 20, 7);
ok(edge[1] > 72 && edge[1] < 255, 'antialiased edge');
const copy = D.copyCanvas(cv);
D.paintStroke(copy, { tool: 'pen', color: '#000000', width: 4, pts: [20, 0, 20, 19] });
eq([px(copy, 20, 15), px(cv, 20, 15)], [[0, 0, 0, 255], [255, 255, 255, 255]], 'a copy is its own');
// a highlighter lets what is under show, and does not darken where it crosses itself
cv = D.canvas(40, 40);
D.paintStroke(cv, { tool: 'highlighter', color: '#ffe629', width: 10, pts: [5, 20, 35, 20, 20, 20, 20, 5, 20, 35] });
const once = px(cv, 8, 20), cross = px(cv, 20, 20);
eq(cross, once, 'no darker at the crossing');
ok(once[2] > 41 && once[2] < 255 && once[0] === 255, 'see-through yellow over white');
// outside the canvas: nothing breaks
D.paintStroke(cv, { tool: 'pen', color: '#000000', width: 4, pts: [-50, -50, -10, -10] });
D.paintStroke(cv, { tool: 'pen', color: '#000000', width: 4, pts: [38, 38, 90, 90] });
eq(px(cv, 39, 39).slice(0, 3), [0, 0, 0], 'clipped at the border');
// scale and origin
cv = D.canvas(20, 20);
D.paintStroke(cv, { tool: 'pen', color: '#000000', width: 2, pts: [105, 105] }, 2, 100, 100);
eq(px(cv, 10, 10), [0, 0, 0, 255], 'scaled and moved');
// the picture of a drawing: only where the ink is
const r = D.render(d, { scale: 2, margin: 10 });
eq([r.pointW, r.pointH, r.width, r.height], [314, 164, 628, 328], 'cropped to the ink plus the margin, 2 px per point');
eq(px(r, 2, 2), [255, 255, 255, 255], 'white paper');
ok(px(r, 120, 20)[0] === 0, 'the first line is there');
const big = D.render(draw(D.newDrawing(2000, 2000), [[0, 0], [2000, 2000]]), { scale: 4 });
ok(big.width <= D.MAX_SIDE && big.height <= D.MAX_SIDE, 'never larger than MAX_SIDE');

// ---- PNG ----
const readPng = (bytes) => {
  eq(Array.from(bytes.slice(0, 8)), [137, 80, 78, 71, 13, 10, 26, 10], 'signature');
  const dv = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  let pos = 8;
  const chunks = [];
  while (pos < bytes.length) {
    const len = dv.getUint32(pos), type = String.fromCharCode(...bytes.slice(pos + 4, pos + 8)), data = bytes.slice(pos + 8, pos + 8 + len);
    eq(dv.getUint32(pos + 8 + len), zlib.crc32 ? zlib.crc32(Buffer.from(bytes.slice(pos + 4, pos + 8 + len))) : dv.getUint32(pos + 8 + len), `crc of ${type}`);
    chunks.push({ type, data });
    pos += 12 + len;
  }
  eq(chunks.map((c) => c.type), ['IHDR', 'IDAT', 'IEND'], 'chunks');
  const h = new DataView(chunks[0].data.buffer);
  const w = h.getUint32(0), hh = h.getUint32(4), ct = chunks[0].data[9], bpp = ct === 6 ? 4 : 3;
  eq([chunks[0].data[8], chunks[0].data[10], chunks[0].data[11], chunks[0].data[12]], [8, 0, 0, 0], '8 bits, no interlace');
  const raw = zlib.inflateSync(Buffer.from(chunks[1].data));          // checks the stream and its Adler-32
  eq(raw.length, (w * bpp + 1) * hh, 'rows');
  const out = new Uint8Array(w * hh * 4), stride = w * bpp;
  const prev = new Uint8Array(stride), cur = new Uint8Array(stride);
  for (let y = 0; y < hh; y++) {
    const f = raw[y * (stride + 1)];
    ok(f === 1 || f === 2, 'Sub or Up');
    for (let i = 0; i < stride; i++) {
      const v = raw[y * (stride + 1) + 1 + i];
      cur[i] = (v + (f === 1 ? (i >= bpp ? cur[i - bpp] : 0) : prev[i])) & 255;
    }
    for (let x = 0; x < w; x++) { out.set(cur.slice(x * bpp, x * bpp + 3), (y * w + x) * 4); out[(y * w + x) * 4 + 3] = bpp === 4 ? cur[x * bpp + 3] : 255; }
    prev.set(cur);
  }
  return { w, h: hh, ct, data: out };
};
let png = D.encodePng(r);
let back = readPng(png);
eq([back.w, back.h, back.ct], [r.width, r.height, 2], 'RGB when everything is opaque');
ok(Buffer.compare(Buffer.from(back.data), Buffer.from(r.data)) === 0, 'the same pixels come back');
ok(png.length < r.width * r.height * 3 / 10, `a drawing compresses (${png.length} bytes for ${r.width}x${r.height})`);
// with transparency
const tr = D.canvas(31, 17, [0, 0, 0, 0]);
D.paintStroke(tr, { tool: 'highlighter', color: '#7ce2fe', width: 8, pts: [3, 8, 28, 8] });
back = readPng(D.encodePng(tr));
eq(back.ct, 6, 'RGBA when a pixel is not opaque');
ok(Buffer.compare(Buffer.from(back.data), Buffer.from(tr.data)) === 0, 'alpha comes back');
// noise (no runs), long runs, one pixel
const noise = { width: 64, height: 64, data: new Uint8Array(64 * 64 * 4) };
let seed = 12345;
for (let i = 0; i < noise.data.length; i++) { seed = (seed * 1103515245 + 12345) & 0x7fffffff; noise.data[i] = i % 4 === 3 ? 255 : seed >> 16 & 255; }
ok(Buffer.compare(Buffer.from(readPng(D.encodePng(noise)).data), Buffer.from(noise.data)) === 0, 'noise comes back');
const flat = D.canvas(1000, 3, [10, 20, 30, 255]);
ok(Buffer.compare(Buffer.from(readPng(D.encodePng(flat)).data), Buffer.from(flat.data)) === 0, 'runs longer than 258 come back');
ok(D.encodePng(flat).length < 200, 'flat color is tiny');
eq(Array.from(readPng(D.encodePng({ width: 1, height: 1, data: new Uint8Array([1, 2, 3, 255]) })).data), [1, 2, 3, 255], 'one pixel');
for (const len of [0, 1, 2, 3, 4, 5, 258, 259, 260, 261, 262, 600]) {
  const raw = new Uint8Array(len).fill(7);
  ok(Buffer.compare(zlib.inflateSync(Buffer.from(D.deflateFixed(raw))), Buffer.from(raw)) === 0, `deflate of a run of ${len}`);
}
assert.throws(() => D.encodePng({ width: 2, height: 2, data: new Uint8Array(3) }), /bad picture/); n++;
assert.throws(() => D.encodePng({ width: 0, height: 2, data: new Uint8Array(0) }), /bad picture/); n++;
const file = D.drawingPng(d);
ok(file.bytes.length > 100 && file.width === 632 && file.pointW === 316, 'the drawing as a file');

console.log(`mail-draw-model-test: ${n} checks ok`);
