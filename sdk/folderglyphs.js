// folderglyphs.js — the glyphs of the special folders (GitHub #303; sdk/folderkinds.js) as RGBA pixels for
// <Image pixels>: a house, a screen, a page, an arrow into a tray, notes, a picture, a film, a layout, two people, a
// cloud, a cube and a notepad; and for the sidebar's other Favorites a clock, four tiles and a plain folder. LordOS's own drawings, line glyphs in a 24-unit box like Cloud's (sdk/cloudglyphs.js,
// whose distance functions they use), antialiased and cached by what they draw. One colour each: the sidebar draws
// them in the accent colour, the folder icons in a darker shade of the folder. Small sizes get a heavier line so
// they stay readable. Pure: node-tested by server/tests/folder_kinds_test.mjs.
import { shapes } from './cloudglyphs.js';

const { rgb, segD, polyD, circD, cloudD, stroke, fill } = shapes;
const cache = new Map();
const MAX_CACHE = 300;

// a convex polygon's (points clockwise on the screen) distance, negative inside (good enough for antialiasing a small fill)
function convexD(px, py, pts) {
  let d = -Infinity;
  for (let i = 0; i < pts.length; i++) {
    const [ax, ay] = pts[i], [bx, by] = pts[(i + 1) % pts.length];
    const nx = by - ay, ny = ax - bx, l = Math.hypot(nx, ny) || 1;
    d = Math.max(d, ((px - ax) * nx + (py - ay) * ny) / l);
  }
  return d;
}
// a rounded rectangle's outline distance
function rectD(px, py, x0, y0, x1, y1, r) {
  const cx = (x0 + x1) / 2, cy = (y0 + y1) / 2, hx = (x1 - x0) / 2 - r, hy = (y1 - y0) / 2 - r;
  const qx = Math.abs(px - cx) - hx, qy = Math.abs(py - cy) - hy;
  return Math.hypot(Math.max(qx, 0), Math.max(qy, 0)) + Math.min(Math.max(qx, qy), 0) - r;
}
const max = Math.max;

// each kind: (x, y, u, w) → coverage 0..1; w is the line's width in units
const DRAW = {
  home: (x, y, u, w) => max(
    stroke(polyD(x, y, [[3.5, 11.5], [12, 4], [20.5, 11.5]]), w, u),
    stroke(polyD(x, y, [[6, 9.5], [6, 20], [18, 20], [18, 9.5]]), w, u),
    stroke(polyD(x, y, [[10, 20], [10, 15], [14, 15], [14, 20]]), w, u)),
  desktop: (x, y, u, w) => max(
    stroke(rectD(x, y, 3, 4, 21, 16, 2), w, u),
    stroke(segD(x, y, 12, 16, 12, 19.5), w, u),
    stroke(segD(x, y, 8, 20, 16, 20), w, u)),
  documents: (x, y, u, w) => max(
    stroke(polyD(x, y, [[13.5, 3], [6, 3], [6, 21], [18, 21], [18, 7.5], [13.5, 3]]), w, u),
    stroke(polyD(x, y, [[13.5, 3], [13.5, 7.5], [18, 7.5]]), w, u),
    stroke(segD(x, y, 9, 12.5, 15, 12.5), w, u),
    stroke(segD(x, y, 9, 16.5, 15, 16.5), w, u)),
  downloads: (x, y, u, w) => max(
    stroke(segD(x, y, 12, 3.5, 12, 14.5), w, u),
    stroke(polyD(x, y, [[7.5, 10.5], [12, 15], [16.5, 10.5]]), w, u),
    stroke(polyD(x, y, [[4, 15], [4, 20], [20, 20], [20, 15]]), w, u)),
  music: (x, y, u, w) => max(
    stroke(segD(x, y, 9, 17, 9, 5.5), w, u),
    stroke(segD(x, y, 19, 15, 19, 3.5), w, u),
    stroke(segD(x, y, 9, 5.5, 19, 3.5), w * 1.35, u),
    fill(circD(x, y, 6.6, 17.2, 2.6), u),
    fill(circD(x, y, 16.6, 15.2, 2.6), u)),
  pictures: (x, y, u, w) => max(
    stroke(rectD(x, y, 3, 4.5, 21, 19.5, 2), w, u),
    stroke(polyD(x, y, [[4, 18], [9.5, 11.5], [13.5, 15.5], [16, 13], [20, 17]]), w, u),
    fill(circD(x, y, 15.8, 8.8, 1.8), u)),
  videos: (x, y, u, w) => max(
    stroke(rectD(x, y, 3, 5, 21, 19, 2.5), w, u),
    fill(convexD(x, y, [[10, 8.8], [15.5, 12], [10, 15.2]]), u)),
  templates: (x, y, u, w) => max(
    stroke(rectD(x, y, 3.5, 3.5, 20.5, 20.5, 2), w, u),
    stroke(segD(x, y, 3.5, 9.5, 20.5, 9.5), w, u),
    stroke(segD(x, y, 10.5, 9.5, 10.5, 20.5), w, u)),
  public: (x, y, u, w) => max(
    stroke(circD(x, y, 9, 8.5, 3.2), w, u),
    y < 20.5 ? stroke(circD(x, y, 9, 21, 6.2), w, u) : 0,
    stroke(circD(x, y, 17, 9.5, 2.5), w, u),
    y < 19 && x > 15.2 ? stroke(circD(x, y, 17.5, 19.5, 4.6), w, u) : 0),
  cloud: (x, y, u, w) => stroke(cloudD(x, y), w, u),
  machines: (x, y, u, w) => max(
    stroke(polyD(x, y, [[12, 3], [20, 7.5], [20, 16.5], [12, 21], [4, 16.5], [4, 7.5], [12, 3]]), w, u),
    stroke(polyD(x, y, [[4, 7.5], [12, 12], [20, 7.5]]), w, u),
    stroke(segD(x, y, 12, 12, 12, 21), w, u)),
  notes: (x, y, u, w) => max(
    stroke(rectD(x, y, 5, 4.5, 19, 21, 2), w, u),
    stroke(segD(x, y, 9, 2.5, 9, 6.5), w, u),
    stroke(segD(x, y, 15, 2.5, 15, 6.5), w, u),
    stroke(segD(x, y, 8.5, 11, 15.5, 11), w, u),
    stroke(segD(x, y, 8.5, 14.5, 15.5, 14.5), w, u),
    stroke(segD(x, y, 8.5, 18, 12.5, 18), w, u)),
  // the sidebar's other Favorites: Recents (a clock), Applications (four tiles), a folder of the person's (a folder)
  recent: (x, y, u, w) => max(
    stroke(circD(x, y, 12, 12, 8.5), w, u),
    stroke(polyD(x, y, [[12, 7], [12, 12], [15.5, 14]]), w, u)),
  apps: (x, y, u, w) => max(
    stroke(rectD(x, y, 4, 4, 10.5, 10.5, 1.8), w, u), stroke(rectD(x, y, 13.5, 4, 20, 10.5, 1.8), w, u),
    stroke(rectD(x, y, 4, 13.5, 10.5, 20, 1.8), w, u), stroke(rectD(x, y, 13.5, 13.5, 20, 20, 1.8), w, u)),
  folder: (x, y, u, w) => stroke(polyD(x, y, [[3.5, 7], [3.5, 19], [20.5, 19], [20.5, 8.5], [11.5, 8.5], [9.5, 5.5], [3.5, 5.5], [3.5, 7]]), w, u),
};
export const GLYPH_FOLDER_KINDS = Object.keys(DRAW);

// the line's width for a glyph drawn at size px: heavier when small
export const lineWidth = (size) => (size <= 9 ? 2.9 : size <= 13 ? 2.4 : size <= 20 ? 2 : 1.8);

// RGBA pixels of a kind's glyph at size px in colour (#rrggbb or rgba()), drawn at twice the size up to 64 px.
export function folderGlyphPixels(kind, size, color) {
  const f = DRAW[kind];
  if (!f || !(size > 0)) return null;
  const s = Math.round(size);
  const key = `${kind}|${s}|${color}`;
  let v = cache.get(key);
  if (v) return v;
  const col = rgb(color);
  const scale = s <= 64 ? 2 : 1;
  const n = s * scale, u = 24 / n, w = lineWidth(s);
  const data = new Uint8Array(n * n * 4);
  for (let y = 0; y < n; y++) {
    for (let x = 0; x < n; x++) {
      const c = f((x + 0.5) * u, (y + 0.5) * u, u, w);
      if (c <= 0) continue;
      const o = (y * n + x) * 4;
      data[o] = col[0]; data[o + 1] = col[1]; data[o + 2] = col[2]; data[o + 3] = Math.round(col[3] * Math.min(1, c));
    }
  }
  v = { width: n, height: n, data };
  if (cache.size >= MAX_CACHE) cache.delete(cache.keys().next().value);
  cache.set(key, v);
  return v;
}
export const folderGlyphCacheSize = () => cache.size;
