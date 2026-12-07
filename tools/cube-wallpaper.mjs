#!/usr/bin/env node
// cube-wallpaper.mjs — renders the Cube theme's still aquarium wallpapers from our own procedural reef scene: no image,
// model or texture goes in, only the numbers and shapes below, so the art is LordOS's own (no art licence question).
// It is the still the CPU path shows where the GPU draws the living aquarium (docs: the desktop cube study, section 3).
//
// Usage: node tools/cube-wallpaper.mjs OUT_DIR [dusk|lagoon ...]
//   writes OUT_DIR/reef-<variant>-3840x2160.ppm and OUT_DIR/reef-<variant>-1920x1080.ppm (the 1080p one is the 4K
//   picture averaged 2×2, so both are the same art) and, when cjpeg is on the PATH, a .jpg of each (quality 92, 4:4:4)
//   and a 320×180 thumbnail. Plain Node.js, no packages; deterministic (a fixed seed per variant).
//   CUBE_WP_SIZE=1280x720 renders a small preview instead (one size, no 2×2).
//
// The scene, back to front: water (a gradient lit from the surface), the surface's shimmer, light shafts, distant
// ridges and a school of small fish in the fog, kelp, the sand floor with caustics, rocks, coral, sea grass, the reef
// fish (five original kinds: a banded orange, a blue with a dark sweep and a yellow tail, a yellow disc, a tall silver
// angel with long fins, slim neon fish in a school), bubbles from a vent, marine snow, then fog by depth, a vignette and
// a fine grain. The middle of the picture is kept calm for windows and desktop icons.
import fs from 'node:fs';
import path from 'node:path';
import { execFileSync } from 'node:child_process';

const out = process.argv[2];
if (!out) { console.error('usage: node tools/cube-wallpaper.mjs OUT_DIR [dusk|lagoon ...]'); process.exit(2); }
const variants = process.argv.slice(3).length ? process.argv.slice(3) : ['dusk', 'lagoon'];
fs.mkdirSync(out, { recursive: true });

// ---- small maths ----
const clamp = (v, a = 0, b = 1) => (v < a ? a : v > b ? b : v);
const mix = (a, b, t) => a + (b - a) * t;
const smooth = (a, b, v) => { const t = clamp((v - a) / (b - a)); return t * t * (3 - 2 * t); };
const hex = (s) => [1, 3, 5].map((i) => parseInt(s.slice(i, i + 2), 16) / 255).map((c) => c ** 2.2);   // linear light
function rng(seed) {
  let a = seed >>> 0;
  return () => { a = (a + 0x6d2b79f5) >>> 0; let t = a; t = Math.imul(t ^ (t >>> 15), t | 1); t ^= t + Math.imul(t ^ (t >>> 7), t | 61); return ((t ^ (t >>> 14)) >>> 0) / 4294967296; };
}
function hash2(x, y) { let h = Math.imul(x, 374761393) + Math.imul(y, 668265263); h = Math.imul(h ^ (h >>> 13), 1274126177); return ((h ^ (h >>> 16)) >>> 0) / 4294967296; }
function vnoise(x, y) {
  const xi = Math.floor(x), yi = Math.floor(y), xf = x - xi, yf = y - yi;
  const u = xf * xf * (3 - 2 * xf), v = yf * yf * (3 - 2 * yf);
  return mix(mix(hash2(xi, yi), hash2(xi + 1, yi), u), mix(hash2(xi, yi + 1), hash2(xi + 1, yi + 1), u), v);
}
function fbm(x, y, oct = 4) { let s = 0, a = 0.5, f = 1; for (let i = 0; i < oct; i++) { s += a * vnoise(x * f, y * f); f *= 2.03; a *= 0.5; } return s / (1 - 0.5 ** oct); }
// caustics: warped sines folded into bright lines (a web of light as the surface focuses it)
function caustic(x, y) {
  let px = x, py = y, v = 0;
  for (let i = 0; i < 3; i++) {
    const nx = px + 0.55 * Math.sin(py * 1.3 + i * 1.7), ny = py + 0.55 * Math.cos(px * 1.1 - i * 2.1);
    px = nx; py = ny;
    v += Math.sin(px) + Math.cos(py);
  }
  return (1 - Math.abs(Math.sin(v * 0.9))) ** 9;
}
// signed distances (negative inside)
const sdEllipse = (x, y, rx, ry) => (Math.hypot(x / rx, y / ry) - 1) * Math.min(rx, ry);
function sdSegment(px, py, ax, ay, bx, by) {
  const dx = bx - ax, dy = by - ay, h = clamp(((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy || 1));
  return [Math.hypot(px - ax - dx * h, py - ay - dy * h), h];
}
function sdTriangle(px, py, a, b, c) {
  const e0 = [b[0] - a[0], b[1] - a[1]], e1 = [c[0] - b[0], c[1] - b[1]], e2 = [a[0] - c[0], a[1] - c[1]];
  const v0 = [px - a[0], py - a[1]], v1 = [px - b[0], py - b[1]], v2 = [px - c[0], py - c[1]];
  const pq = (v, e) => { const h = clamp((v[0] * e[0] + v[1] * e[1]) / (e[0] * e[0] + e[1] * e[1])); return [v[0] - e[0] * h, v[1] - e[1] * h]; };
  const q0 = pq(v0, e0), q1 = pq(v1, e1), q2 = pq(v2, e2);
  const s = Math.sign(e0[0] * e2[1] - e0[1] * e2[0]);
  const d0 = [q0[0] * q0[0] + q0[1] * q0[1], s * (v0[0] * e0[1] - v0[1] * e0[0])];
  const d1 = [q1[0] * q1[0] + q1[1] * q1[1], s * (v1[0] * e1[1] - v1[1] * e1[0])];
  const d2 = [q2[0] * q2[0] + q2[1] * q2[1], s * (v2[0] * e2[1] - v2[1] * e2[0])];
  const d = Math.min(d0[0], d1[0], d2[0]), sg = Math.min(d0[1], d1[1], d2[1]);
  return -Math.sqrt(d) * Math.sign(sg);
}

// ---- palettes (sRGB hex, made linear) ----
const PALETTES = {
  dusk: {
    top: '#2a7590', mid: '#0a3550', deep: '#020c18', ray: '#f3c98f', rayK: 0.14, fog: 0.9,
    sand: '#6f6a58', sandDark: '#2d3036', rock: '#3a4650', rockLit: '#6f8a94', kelp: '#3f6b3a', kelpLit: '#8db35a',
    grass: '#2f6a4a', coral: ['#e0674e', '#d9498a', '#f0a05a', '#9b6bd6'], caus: 0.4, snow: 0.5, light: 0.8,
  },
  lagoon: {
    top: '#a9eef2', mid: '#38b8cc', deep: '#0e5f80', ray: '#ffffff', rayK: 0.2, fog: 0.75,
    sand: '#e9d9a6', sandDark: '#a99a74', rock: '#7d8f8a', rockLit: '#d8e4dc', kelp: '#5d8f45', kelpLit: '#b9d870',
    grass: '#4f9a62', coral: ['#ff7a59', '#ff5c9a', '#ffb347', '#b58cff'], caus: 0.55, snow: 0.35, light: 1.0,
  },
};

function render(variant, W, H) {
  const P = PALETTES[variant];
  if (!P) throw new Error(`unknown variant ${variant}`);
  const R = rng(variant === 'dusk' ? 0xc0be01 : 0x1a600e);
  const S = H / 2160;                               // the art is laid out on a 3840×2160 canvas
  const buf = new Float32Array(W * H * 3);
  const C = (s) => hex(s);
  const top = C(P.top), mid = C(P.mid), deep = C(P.deep);
  const waterRow = new Float32Array(H * 3);
  for (let y = 0; y < H; y++) {
    const t = y / H;
    for (let k = 0; k < 3; k++) waterRow[y * 3 + k] = t < 0.45 ? mix(top[k], mid[k], smooth(0, 0.45, t)) : mix(mid[k], deep[k], smooth(0.45, 1, t));
  }
  const water = (y, k) => waterRow[clamp(Math.round(y), 0, H - 1) * 3 + k];
  // paint a shape: fn(x, y) → [coverage 0..1, r, g, b] or null, in a box; fog: 0..1 towards the water's colour
  const paint = (x0, y0, x1, y1, fn, fog = 0) => {
    const ax = Math.max(0, Math.floor(x0)), ay = Math.max(0, Math.floor(y0)), bx = Math.min(W, Math.ceil(x1)), by = Math.min(H, Math.ceil(y1));
    for (let y = ay; y < by; y++) for (let x = ax; x < bx; x++) {
      const r = fn(x + 0.5, y + 0.5);
      if (!r || r[0] <= 0) continue;
      const a = clamp(r[0]), i = (y * W + x) * 3;
      for (let k = 0; k < 3; k++) buf[i + k] = mix(buf[i + k], mix(r[k + 1], water(y, k), fog), a);
    }
  };
  const add = (x0, y0, x1, y1, fn) => {
    const ax = Math.max(0, Math.floor(x0)), ay = Math.max(0, Math.floor(y0)), bx = Math.min(W, Math.ceil(x1)), by = Math.min(H, Math.ceil(y1));
    for (let y = ay; y < by; y++) for (let x = ax; x < bx; x++) {
      const r = fn(x + 0.5, y + 0.5);
      if (!r) continue;
      const i = (y * W + x) * 3;
      buf[i] += r[0]; buf[i + 1] += r[1]; buf[i + 2] += r[2];
    }
  };
  const cov = (d) => clamp(0.5 - d / Math.max(0.75, 1.1 * S * 2));   // antialiased edge, ~1 px at 4K

  // 1 water, with a soft glow where the light comes down (upper left third)
  const sunX = W * 0.34;
  for (let y = 0; y < H; y++) for (let x = 0; x < W; x++) {
    const i = (y * W + x) * 3;
    const g = Math.exp(-(((x - sunX) / (W * 0.45)) ** 2) - ((y / (H * 0.55)) ** 2)) * 0.35 * P.light;
    for (let k = 0; k < 3; k++) buf[i + k] = water(y, k) + g * top[k];
  }
  // 2 the surface seen from below: a bright rippled band at the very top
  {
    const ray = C(P.ray);
    add(0, 0, W, H * 0.12, (x, y) => {
      const u = x / (260 * S), v = y / (60 * S);
      const n = fbm(u, v * 0.6 + fbm(u * 0.5, v) * 1.5, 4);
      const k = (smooth(0.5, 0.75, n) * 0.3 + 0.06) * (1 - smooth(0, H * 0.1, y)) ** 2 * P.light;
      return [ray[0] * k, ray[1] * k, ray[2] * k];
    });
  }
  // 3 light shafts from above the surface, fanning out, fading with depth
  {
    const ray = C(P.ray), ox = W * 0.32, oy = -H * 0.9;
    add(0, 0, W, H, (x, y) => {
      const ang = Math.atan2(x - ox, y - oy);
      const n = fbm(ang * 26 + 3.1, 0.5, 3);
      const band = smooth(0.52, 0.78, n) * 0.9 + smooth(0.66, 0.9, fbm(ang * 61, 4.2, 2)) * 0.6;
      const k = band * P.rayK * (1 - smooth(0.05, 0.85, y / H)) * P.light;
      return k > 0.001 ? [ray[0] * k, ray[1] * k, ray[2] * k] : null;
    });
  }
  // 4 distant ridges in the fog (two layers)
  const ridge = (base, amp, freq, seed, fog, col) => {
    const c = C(col);
    paint(0, H * (base - amp * 1.2), W, H, (x, y) => {
      const h = H * (base - amp * fbm(x / (W * freq) + seed, seed, 4));
      const d = h - y;
      if (d > 2) return null;
      return [cov(d), c[0], c[1], c[2]];
    }, fog);
  };
  ridge(0.70, 0.16, 0.22, 11, 0.86 * P.fog, P.rock);
  ridge(0.76, 0.12, 0.15, 23, 0.7 * P.fog, P.rock);

  // fish drawing (used for the distant school and the reef fish)
  // kind: 'band' | 'tang' | 'disc' | 'angel' | 'neon'; at (cx, cy), length L, facing dir (+1 right), tilt (rad)
  const FISH = {
    band: { rx: 0.5, ry: 0.27, body: '#ff7a2a', fin: '#ff8f3a', tail: 0.26 },
    tang: { rx: 0.5, ry: 0.3, body: '#2b6fe0', fin: '#1d3f9a', tail: 0.24 },
    disc: { rx: 0.42, ry: 0.42, body: '#ffd23a', fin: '#ffc21a', tail: 0.18 },
    angel: { rx: 0.4, ry: 0.36, body: '#d9dde2', fin: '#c8ced6', tail: 0.2 },
    neon: { rx: 0.5, ry: 0.15, body: '#9fb6c8', fin: '#8aa0b0', tail: 0.18 },
  };
  const fish = (kind, cx, cy, L, dir, tilt, fog) => {
    const F = FISH[kind];
    const body = C(F.body), fin = C(F.fin);
    const white = C('#f4f1ea'), black = C('#121417'), yellow = C('#ffd43b'), blue = C('#28c6ff'), red = C('#ff3b4a');
    const co = Math.cos(tilt), si = Math.sin(tilt);
    const ext = L * 1.1;
    paint(cx - ext, cy - ext, cx + ext, cy + ext, (X, Y) => {
      // to fish space: u along the body (head at +u), v down, in body lengths
      let dx = (X - cx) / L, dy = (Y - cy) / L;
      let u = dx * co + dy * si, v = -dx * si + dy * co;
      u *= dir;
      // body: an egg, fuller at the head
      const ry = F.ry * (1 - 0.18 * u / F.rx);
      const dBody = sdEllipse(u, v, F.rx, ry);
      // tail: two lobes behind the body
      const tx = -F.rx + 0.04, tl = F.tail;
      const dTail = sdTriangle(u, v, [tx + 0.02, 0], [tx - tl, -tl * 0.85], [tx - tl, tl * 0.85]) + (kind === 'neon' ? 0 : -0.004);
      // fins: dorsal on top, anal below (long ones for the angel)
      let dFin = 1;
      if (kind === 'angel') {
        dFin = Math.min(sdTriangle(u, v, [0.18, -ry * 0.8], [-0.3, -0.95], [-0.32, -ry * 0.6]), sdTriangle(u, v, [0.12, ry * 0.8], [-0.34, 0.98], [-0.32, ry * 0.6]));
      } else {
        dFin = Math.min(sdTriangle(u, v, [0.22, -ry * 0.85], [-0.28, -ry * 1.45], [-0.36, -ry * 0.6]), sdTriangle(u, v, [0.02, ry * 0.85], [-0.26, ry * 1.4], [-0.34, ry * 0.55]));
      }
      const px = 1 / L;                              // a pixel in fish units
      const aa = (d) => clamp(0.5 - d / (1.2 * px));
      const cb = aa(dBody), ct = aa(dTail), cf = aa(dFin);
      if (cb <= 0 && ct <= 0 && cf <= 0) return null;
      // light from above: lit back, darker belly; a sheen near the top edge
      const lit = 0.72 + 0.5 * clamp(-v / ry * 0.5 + 0.5) ** 1.4;
      let col = body;
      if (kind === 'band') {
        const b = (c) => Math.abs(u - c);
        const w = 0.055;
        for (const c of [0.24, -0.06, -0.34]) {
          if (b(c) < w) col = white;
          else if (b(c) < w + 0.018) col = black;
        }
      } else if (kind === 'tang') {
        const sweep = sdEllipse(u + 0.06, v - 0.02 - 0.12 * Math.sin(u * 3), 0.36, 0.09);
        if (sweep < 0) col = black;
        else if (u < -0.42) col = yellow;
      } else if (kind === 'disc') {
        if (Math.abs(u + 0.05 * Math.sin(v * 9)) % 0.16 < 0.02) col = C('#f0b21a');
      } else if (kind === 'angel') {
        for (const c of [0.2, -0.02, -0.24]) if (Math.abs(u - c + v * 0.15) < 0.035) col = C('#2a2e35');
      } else if (kind === 'neon') {
        if (Math.abs(v + 0.01) < 0.03 && u > -0.4) col = blue;
        else if (v > 0.02 && u < 0.12) col = red;
      }
      let r, g, b2, a;
      if (cb > 0) {
        r = col[0] * lit; g = col[1] * lit; b2 = col[2] * lit; a = cb;
        // eye
        const de = Math.hypot(u - F.rx * 0.62, v + ry * 0.12) - 0.045;
        if (de < 0) { const e = clamp(-de / 0.02); r = mix(r, 0.01, e); g = mix(g, 0.01, e); b2 = mix(b2, 0.01, e); }
        const dl = Math.hypot(u - F.rx * 0.62 - 0.012, v + ry * 0.12 - 0.014) - 0.012;
        if (dl < 0) { r = g = b2 = 0.9; }
        // gill line
        const dg = Math.abs(Math.hypot((u - F.rx * 0.35) * 1.4, v * 0.9) - ry * 0.9);
        if (dg < 0.008 && Math.abs(v) < ry * 0.75 && u < F.rx * 0.35) { r *= 0.7; g *= 0.7; b2 *= 0.7; }
        // dapples of light on the back
        const cs = caustic(X / (70 * S), Y / (70 * S)) * clamp(-v / ry + 0.3) * 0.35 * P.caus;
        r += cs; g += cs; b2 += cs;
      } else {
        const fc = kind === 'tang' && ct > 0 ? yellow : kind === 'band' ? fin : fin;
        // fins: translucent, with rays
        const rays = 0.85 + 0.15 * Math.sin((Math.atan2(v, u + 0.1)) * 40);
        r = fc[0] * rays * 0.95; g = fc[1] * rays * 0.95; b2 = fc[2] * rays * 0.95;
        a = Math.max(ct, cf) * (kind === 'neon' ? 0.6 : 0.82);
        if (kind === 'band') { const edge = Math.max(-dTail, -dFin); if (edge < 0.015) { r = g = b2 = 0.015; } }
      }
      return [a, r, g, b2];
    }, fog);
  };

  // 5 a far school of slim fish in the fog, arcing across the upper right
  {
    for (let i = 0; i < 46; i++) {
      const t = i / 46;
      const cx = W * (0.56 + 0.36 * t + 0.03 * (R() - 0.5)), cy = H * (0.2 + 0.1 * Math.sin(t * 3.4) + 0.05 * (R() - 0.5));
      fish('neon', cx, cy, 52 * S * (0.75 + 0.5 * R()), -1, (R() - 0.5) * 0.2 - 0.12, 0.62 * P.fog);
    }
  }
  // 6 kelp in the middle distance: tall swaying ribbons
  const kelpLit = C(P.kelpLit), kelpCol = C(P.kelp);
  const ribbon = (bx, by, height, width, sway, phase, fog, colA, colB) => {
    const n = 28, pts = [];
    for (let i = 0; i <= n; i++) {
      const t = i / n;
      pts.push([bx + Math.sin(t * 2.6 + phase) * sway * t + sway * 0.4 * t * t, by - height * t]);
    }
    // one pass over the whole ribbon (the nearest segment decides), so the joints don't show
    const ws = [];
    for (let i = 0; i < n; i++) ws.push(width * (1 - 0.65 * (i / n)) * (0.92 + 0.08 * Math.sin((i / n) * 9 + phase)));
    let x0 = Infinity, y0 = Infinity, x1 = -Infinity, y1 = -Infinity;
    for (const [x, y] of pts) { x0 = Math.min(x0, x); y0 = Math.min(y0, y); x1 = Math.max(x1, x); y1 = Math.max(y1, y); }
    const pad = width + 3;
    paint(x0 - pad, y0 - pad, x1 + pad, y1 + pad, (x, y) => {
      let best = Infinity, bt = 0, bw = 1, bd = 0;
      for (let i = 0; i < n; i++) {
        const [ax, ay] = pts[i], [cx2, cy2] = pts[i + 1];
        if (x < Math.min(ax, cx2) - pad || x > Math.max(ax, cx2) + pad || y < Math.min(ay, cy2) - pad || y > Math.max(ay, cy2) + pad) continue;
        const [d, h] = sdSegment(x, y, ax, ay, cx2, cy2);
        const w = ws[i];
        if (d - w < best) { best = d - w; bt = (i + h) / n; bw = w; bd = d; }
      }
      const c2 = cov(best);
      if (c2 <= 0) return null;
      const k = 0.55 + 0.45 * clamp(1 - bd / bw);
      return [c2, mix(colA[0], colB[0], bt) * k, mix(colA[1], colB[1], bt) * k, mix(colA[2], colB[2], bt) * k];
    }, fog);
  };
  for (const [fx, h, ph] of [[0.06, 0.62, 0.3], [0.1, 0.5, 1.9], [0.15, 0.56, 4.1], [0.84, 0.58, 2.6], [0.9, 0.66, 0.9], [0.95, 0.5, 3.3]]) {
    ribbon(W * fx, H * 0.86, H * h, 26 * S, 90 * S, ph, 0.42 * P.fog, kelpCol, kelpLit);
  }

  // 7 the sand floor: a low dune line, lit from above, with caustics
  const sand = C(P.sand), sandDark = C(P.sandDark);
  const floorY = (x) => H * (0.83 - 0.05 * fbm(x / (W * 0.35) + 7, 1.3, 4) + 0.035 * Math.sin(x / W * 5.2));
  paint(0, H * 0.7, W, H, (x, y) => {
    const fy = floorY(x), d = fy - y;
    if (d > 2) return null;
    const depthT = clamp((y - fy) / (H - fy + 1));
    const ripple = 0.5 + 0.5 * Math.sin((x * 0.9 + y * 2.8) / (22 * S) + fbm(x / (300 * S), y / (120 * S)) * 6);
    let r = mix(sand[0], sandDark[0], depthT * 0.8), g = mix(sand[1], sandDark[1], depthT * 0.8), b = mix(sand[2], sandDark[2], depthT * 0.8);
    const k = (0.8 + 0.12 * ripple + 0.15 * (fbm(x / (40 * S), y / (40 * S), 3) - 0.5)) * (1 - 0.45 * depthT);
    const wx = x / (52 * S) + fbm(x / (400 * S), y / (400 * S), 3) * 3, wy = y / (34 * S) + fbm(x / (400 * S) + 5, y / (300 * S), 3) * 3;
    const cs = caustic(wx, wy) * P.caus * (1 - depthT * 0.8) * (0.6 + 0.6 * fbm(x / (700 * S), y / (500 * S), 2));
    return [cov(d), r * k + cs * 0.9, g * k + cs * 0.95, b * k + cs * 0.85];
  }, 0.12 * P.fog);

  // 8 rocks (lumpy, lit from above, with caustics) — at the sides, clear of the middle
  const rockCol = C(P.rock), rockLit = C(P.rockLit);
  const rock = (cx, rx, ry, seed, fog) => {
    const cy = floorY(cx) + ry * 0.25;
    paint(cx - rx * 1.3, cy - ry * 1.4, cx + rx * 1.3, cy + ry * 0.5, (x, y) => {
      const dx = (x - cx) / rx, dy = (y - cy) / ry;
      const ang = Math.atan2(dy, dx);
      const rr = 1 + 0.18 * (fbm(Math.cos(ang) * 1.7 + seed, Math.sin(ang) * 1.7 + seed, 4) - 0.5) * 2;
      const d = (Math.hypot(dx, dy) - rr) * Math.min(rx, ry);
      if (y > floorY(x) + ry * 0.3 && d < 0) return null;
      const c2 = cov(d);
      if (c2 <= 0) return null;
      const up = clamp(-dy / rr * 0.9 + 0.2), tex = fbm(x / (30 * S) + seed, y / (30 * S), 4);
      const k = (0.55 + 0.6 * up) * (0.8 + 0.35 * tex);
      const cs = caustic(x / (80 * S), y / (80 * S)) * up * P.caus * 0.8;
      // a little moss on top
      const moss = smooth(0.55, 0.75, up) * smooth(0.45, 0.6, fbm(x / (60 * S), y / (60 * S) + seed, 3)) * 0.6;
      const r = mix(mix(rockCol[0], rockLit[0], up), kelpCol[0], moss) * k + cs, g = mix(mix(rockCol[1], rockLit[1], up), kelpCol[1], moss) * k + cs, b = mix(mix(rockCol[2], rockLit[2], up), kelpCol[2], moss) * k + cs;
      return [c2, r, g, b];
    }, fog);
  };
  rock(W * 0.13, 330 * S, 250 * S, 3, 0.1 * P.fog);
  rock(W * 0.26, 210 * S, 150 * S, 9, 0.16 * P.fog);
  rock(W * 0.8, 380 * S, 290 * S, 5, 0.08 * P.fog);
  rock(W * 0.93, 240 * S, 200 * S, 13, 0.12 * P.fog);
  rock(W * 0.58, 120 * S, 70 * S, 17, 0.2 * P.fog);

  // 9 coral: branching coral (recursive capsules) and round fans
  const branch = (x, y, ang, len, w, depth, col, fog) => {
    if (depth <= 0 || len < 6 * S) {
      paint(x - w * 2, y - w * 2, x + w * 2, y + w * 2, (px, py) => { const d = Math.hypot(px - x, py - y) - w * 1.25; const c2 = cov(d); return c2 > 0 ? [c2, Math.min(1.4, col[0] * 1.35), col[1] * 1.3, col[2] * 1.3] : null; }, fog);
      return;
    }
    const ex = x + Math.sin(ang) * len, ey = y - Math.cos(ang) * len;
    paint(Math.min(x, ex) - w - 2, Math.min(y, ey) - w - 2, Math.max(x, ex) + w + 2, Math.max(y, ey) + w + 2, (px, py) => {
      const [d] = sdSegment(px, py, x, y, ex, ey);
      const c2 = cov(d - w);
      if (c2 <= 0) return null;
      const side = clamp(1 - d / w), k = 0.6 + 0.5 * side;
      return [c2, col[0] * k, col[1] * k, col[2] * k];
    }, fog);
    const n = depth > 3 ? 2 : 2 + (R() < 0.4 ? 1 : 0);
    for (let i = 0; i < n; i++) {
      const a2 = ang + (i - (n - 1) / 2) * (0.5 + R() * 0.3) + (R() - 0.5) * 0.2;
      branch(ex, ey, a2, len * (0.66 + R() * 0.12), w * 0.72, depth - 1, col, fog);
    }
  };
  const fan = (cx, cy, r, col, fog) => {
    paint(cx - r * 1.1, cy - r * 1.1, cx + r * 1.1, cy + 4, (x, y) => {
      const dx = x - cx, dy = y - cy;
      if (dy > 0) return null;
      const d = Math.hypot(dx, dy * 1.15) - r * (0.92 + 0.08 * Math.sin(Math.atan2(dy, dx) * 13));
      const c2 = cov(d);
      if (c2 <= 0) return null;
      const ang = Math.atan2(dy, dx), rad = Math.hypot(dx, dy) / r;
      const mesh = Math.max(smooth(0.82, 0.98, Math.abs(Math.sin(ang * 22 + rad * 2))) * smooth(0.12, 0.3, rad), smooth(0.8, 0.98, Math.abs(Math.sin(rad * 30))));
      const a = c2 * (0.35 + 0.65 * mesh);
      return [a, col[0] * (0.7 + 0.4 * mesh), col[1] * (0.7 + 0.4 * mesh), col[2] * (0.7 + 0.4 * mesh)];
    }, fog);
  };
  const corals = P.coral.map(C);
  fan(W * 0.2, floorY(W * 0.2) - 140 * S, 230 * S, corals[3], 0.12 * P.fog);
  fan(W * 0.86, floorY(W * 0.86) - 200 * S, 260 * S, corals[1], 0.1 * P.fog);
  for (const [fx, col, len, ang] of [[0.07, 0, 130, -0.15], [0.17, 2, 100, 0.2], [0.3, 1, 85, 0.05], [0.71, 0, 120, -0.1], [0.76, 2, 95, 0.25], [0.98, 1, 110, -0.3], [0.45, 2, 60, 0.1], [0.63, 0, 70, -0.05]]) {
    branch(W * fx, floorY(W * fx) + 10 * S, ang, len * S, 15 * S, 5, corals[col], 0.05 * P.fog);
  }
  // 10 sea grass: thin blades in tufts along the floor
  const grass = C(P.grass);
  for (let i = 0; i < 26; i++) {
    const fx = R(), x = W * fx;
    if (fx > 0.36 && fx < 0.55) continue;            // the middle stays open
    const blades = 5 + Math.floor(R() * 5);
    for (let b = 0; b < blades; b++) {
      ribbon(x + (R() - 0.5) * 70 * S, floorY(x) + 18 * S, (120 + R() * 220) * S, (4 + R() * 3) * S, (R() - 0.3) * 60 * S, R() * 6, 0.04 * P.fog, grass, kelpLit);
    }
  }
  // 11 the reef fish (mid and front), clear of the centre band where windows go
  const school = [
    ['band', 0.24, 0.6, 210, 1, 0.08], ['band', 0.3, 0.66, 150, 1, -0.05],
    ['tang', 0.72, 0.42, 260, -1, 0.06], ['tang', 0.8, 0.5, 180, -1, -0.08],
    ['disc', 0.12, 0.38, 170, 1, 0.1], ['disc', 0.88, 0.7, 130, -1, 0.05],
    ['angel', 0.66, 0.66, 240, -1, -0.04], ['angel', 0.18, 0.22, 190, 1, 0.12],
  ];
  for (const [kind, fx, fy, len, dir, tilt] of school) fish(kind, W * fx, H * fy, len * S, dir, tilt, 0.08 * P.fog + (fy < 0.3 ? 0.15 : 0));
  for (let i = 0; i < 18; i++) {                    // a small neon school in front, lower right
    fish('neon', W * (0.6 + 0.12 * R()), H * (0.74 + 0.06 * R()), (70 + 30 * R()) * S, -1, (R() - 0.5) * 0.3, 0.06 * P.fog);
  }
  // 12 bubbles rising from a vent by the right rock
  {
    const vx = W * 0.58;
    for (let i = 0; i < 34; i++) {
      const t = i / 34, y = floorY(vx) - 220 * S - t * H * 0.7, x = vx + Math.sin(t * 9 + i) * 26 * S + t * 60 * S;
      const r = (5 + 14 * R() * (0.4 + t)) * S;
      paint(x - r - 3, y - r - 3, x + r + 3, y + r + 3, (px, py) => {
        const d = Math.hypot(px - x, py - y) - r;
        const ring = cov(Math.abs(d + 1.2 * S) - 1.4 * S);
        const inner = cov(d) * 0.12;
        const hl = Math.hypot(px - x + r * 0.35, py - y + r * 0.35) < r * 0.28 ? 0.7 : 0;
        const a = Math.max(ring * 0.7, inner, hl * cov(d));
        return a > 0 ? [a, 0.85, 0.95, 1] : null;
      }, 0.15 * P.fog * (1 - t));
    }
  }
  // 13 marine snow, a few light motes
  for (let i = 0; i < 900; i++) {
    const x = R() * W, y = R() * H, r = (0.8 + R() * 2.2) * S, k = (0.1 + 0.3 * R()) * P.snow;
    add(x - r - 2, y - r - 2, x + r + 2, y + r + 2, (px, py) => { const a = cov(Math.hypot(px - x, py - y) - r) * k; return a > 0 ? [a, a, a] : null; });
  }
  // 14 vignette and grain, then back to sRGB
  const px8 = new Uint8Array(W * H * 3);
  const G = rng(7);
  for (let y = 0; y < H; y++) for (let x = 0; x < W; x++) {
    const i = (y * W + x) * 3;
    const vx = (x / W - 0.5) * 1.6, vy = (y / H - 0.45) * 1.4;
    const vig = 1 - 0.35 * smooth(0.35, 1.3, Math.hypot(vx, vy));
    const grain = (G() - 0.5) * 0.012;
    for (let k = 0; k < 3; k++) {
      let c = buf[i + k] * vig;
      c = c / (1 + c * 0.18);                       // a soft shoulder for the bright shafts
      px8[i + k] = Math.round(clamp(c ** (1 / 2.2) + grain) * 255);
    }
  }
  return px8;
}

function half(src, W, H) {
  const w = W >> 1, h = H >> 1, out8 = new Uint8Array(w * h * 3);
  for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) for (let k = 0; k < 3; k++) {
    const a = (i, j) => (src[((2 * y + j) * W + 2 * x + i) * 3 + k] / 255) ** 2.2;
    out8[(y * w + x) * 3 + k] = Math.round(((a(0, 0) + a(1, 0) + a(0, 1) + a(1, 1)) / 4) ** (1 / 2.2) * 255);
  }
  return out8;
}
const writePPM = (file, px, W, H) => fs.writeFileSync(file, Buffer.concat([Buffer.from(`P6\n${W} ${H}\n255\n`), Buffer.from(px.buffer, px.byteOffset, px.length)]));
let cjpeg = true;
try { execFileSync('cjpeg', ['-version'], { stdio: 'ignore' }); } catch (e) { cjpeg = false; }
const jpeg = (ppm, jpg, q = 92) => { if (cjpeg) fs.writeFileSync(jpg, execFileSync('cjpeg', ['-quality', String(q), '-sample', '1x1', '-optimize', ppm], { maxBuffer: 1 << 28 })); };

for (const v of variants) {
  const t0 = Date.now();
  const preview = /^(\d+)x(\d+)$/.exec(process.env.CUBE_WP_SIZE || '');
  if (preview) {
    const W = +preview[1], H = +preview[2], px = render(v, W, H), f = path.join(out, `reef-${v}-${W}x${H}.ppm`);
    writePPM(f, px, W, H); jpeg(f, f.replace(/\.ppm$/, '.jpg'));
    console.log(`${v} ${W}x${H} in ${Date.now() - t0} ms`);
    continue;
  }
  const W = 3840, H = 2160, big = render(v, W, H);
  const f4 = path.join(out, `reef-${v}-3840x2160.ppm`);
  writePPM(f4, big, W, H); jpeg(f4, f4.replace(/\.ppm$/, '.jpg'));
  let small = half(big, W, H);
  const f2 = path.join(out, `reef-${v}-1920x1080.ppm`);
  writePPM(f2, small, 1920, 1080); jpeg(f2, f2.replace(/\.ppm$/, '.jpg'));
  for (let s = 0; s < 2; s++) small = half(small, 1920 >> s, 1080 >> s);   // 480×270
  // 320×180 thumbnail: ffmpeg would be nicer; a 480×270 box-filtered picture cropped by cjpeg's caller is enough here
  const ft = path.join(out, `reef-${v}-480x270.ppm`);
  writePPM(ft, small, 480, 270); jpeg(ft, ft.replace(/\.ppm$/, '.jpg'), 85);
  console.log(`${v} 3840x2160 + 1920x1080 in ${Date.now() - t0} ms`);
}
