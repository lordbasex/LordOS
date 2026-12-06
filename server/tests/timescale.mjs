// timescale.mjs: the JavaScript side of tests/timescale.h, one factor for the wall-clock bounds of the node tests.
//
// A bound like "redrawn in under 60 ms" was set on the development machine (an i9-10900). On the Proxmox runners'
// slower CPUs, or under load, the same work takes longer and the bound fails although nothing is wrong.
// testTimeScale() says how much slower this machine is right now, never less than 1, so the bounds stay as strict
// as before on the machine they were set on:
//
//   - LORD_TEST_TIME_SCALE=<x> (1 to 100) sets it by hand (the same variable as the C tests);
//   - otherwise a short calibration (pointer chasing over 1 MB plus integer work, the median of 5 runs, after a
//     warm-up so the JIT has compiled it) is compared with what it takes on the development machine.
//
// Use it only for upper bounds ("within a frame's work"), never for lower bounds, and call it before a measured
// interval, never inside one.

// the calibration's median on the development machine (i9-10900, idle), in milliseconds
const REF_MS = 11.4;

let scale = 0;

function run(ring) {
  const t0 = performance.now();
  let i = 0, h = 2166136261 | 0;
  for (let k = 0; k < 1000000; k++) { i = ring[i]; h = Math.imul(h ^ i, 16777619); }
  for (let k = 0; k < 2000000; k++) h = (Math.imul(h ^ (k >>> 3), 16777619) + (h >>> 7)) | 0;
  run.sink = h + i;
  return performance.now() - t0;
}

export function calibrationMs() {
  const n = 1 << 18;                                        // 1 MB of uint32
  const ring = new Uint32Array(n);
  for (let k = 0; k < n; k++) ring[k] = k;
  // one random cycle through every slot (Sattolo), from a fixed seed
  let s = 0x9e3779b9 | 0;
  for (let k = n - 1; k > 0; k--) {
    s ^= s << 13; s ^= s >>> 17; s ^= s << 5;
    const j = (s >>> 0) % k, t = ring[k];
    ring[k] = ring[j]; ring[j] = t;
  }
  run(ring); run(ring);                                     // warm-up: compiled before it is measured
  const r = [0, 1, 2, 3, 4].map(() => run(ring)).sort((a, b) => a - b);
  return r[2];
}

export function testTimeScale() {
  if (scale > 0) return scale;
  const e = typeof process !== 'undefined' ? process.env.LORD_TEST_TIME_SCALE : '';
  if (e) {
    const v = Number(e);
    scale = v >= 1 && v <= 100 ? v : 1;
    if (scale > 1) console.error(`time scale ${scale.toFixed(2)} (LORD_TEST_TIME_SCALE)`);
    return scale;
  }
  const ms = calibrationMs();
  const v = ms / REF_MS;
  scale = v > 1 ? Math.min(v, 100) : 1;
  if (scale >= 1.05) console.error(`time scale ${scale.toFixed(2)} (calibration ${ms.toFixed(1)} ms, ${REF_MS.toFixed(1)} ms on the development machine)`);
  return scale;
}
