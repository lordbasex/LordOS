// procstatsmodel.js — Monitor → Processes' rolling statistics (docs/MONITOR.md, "Rolling statistics"): for each process
// (by identity: PID and start time, so a restart that gets the same PID starts over) and each group, the average and
// the peak of its CPU and memory over the last 1, 5 and 15 minutes, the 95th percentile of its CPU over the last minute,
// and the last minute as a sparkline. Fed from the process list lord-server builds once a second. Pure logic, tested by
// server/tests/monitor_procgroup_test.mjs.
//
// Cheap and bounded: a feed is O(1) per series (a ring of the last SECS samples with running sums, and a ring of MINS
// one-minute buckets with their sums and maximums); a series not fed for MINS minutes is dropped by sweep. Reading
// one walks at most SECS samples (only for the rows on screen).
export const SECS = 60;
export const MINS = 15;
export const WINDOWS = [1, 5, 15];

// (0.8.10) A series is one Float64Array (D numbers) and its ring positions: with a few thousand processes, seven typed
// arrays each (two objects apiece for QuickJS's collector to walk on every pass) were some 30,000 objects kept alive.
// Its parts, at these offsets: the last SECS CPU samples (stored as 32-bit floats were), the last SECS memory samples,
// then per one-minute bucket its minute number (-1: none), CPU sum, memory sum, CPU peak, memory peak and sample count.
const CPU = 0, MEM = SECS, B0 = 2 * SECS, BC = B0 + MINS, BM = BC + MINS, BXC = BM + MINS, BXM = BXC + MINS, BN = BXM + MINS, D = BN + MINS;
function series() {
  const d = new Float64Array(D);
  d.fill(-1, B0, B0 + MINS);
  return { seen: 0, head: 0, count: 0, d };
}

export function statsStore() {
  const map = new Map();
  // one sample of a series: t in ms, cpu as a fraction of one core (0.5 = 50 %), mem in bytes
  function feed(key, t, cpu, mem) {
    let s = map.get(key);
    if (!s) map.set(key, (s = series()));
    const d = s.d;
    s.seen = t;
    d[CPU + s.head] = Math.fround(cpu);
    d[MEM + s.head] = mem;
    s.head = s.head + 1 === SECS ? 0 : s.head + 1;
    if (s.count < SECS) s.count++;
    const mi = Math.floor(t / 60000), b = mi % MINS;
    if (d[B0 + b] !== mi) { d[B0 + b] = mi; d[BC + b] = 0; d[BM + b] = 0; d[BXC + b] = 0; d[BXM + b] = 0; d[BN + b] = 0; }
    d[BC + b] += cpu; d[BM + b] += mem; d[BN + b]++;
    if (cpu > d[BXC + b]) d[BXC + b] = cpu;
    if (mem > d[BXM + b]) d[BXM + b] = mem;
  }
  // drops the series not fed for MINS minutes (an exited process, a group that is gone)
  function sweep(t) {
    for (const [k, s] of map) if (t - s.seen > MINS * 60000) map.delete(k);
  }
  // the last SECS samples, oldest first
  function last(s, at) {
    const out = new Array(s.count);
    for (let i = 0; i < s.count; i++) out[i] = s.d[at + ((s.head - s.count + i + SECS) % SECS)];
    return out;
  }
  // { cpu: { 1: { avg, peak, p95 }, 5: { avg, peak }, 15: { avg, peak } }, mem: { …same without p95 }, spark: { cpu: [], mem: [] }, samples }
  // at time t (null when the series is unknown). The 1-minute window is the last SECS samples; 5 and 15 minutes are the
  // one-minute buckets of that many minutes, the current one included.
  function get(key, t = Date.now()) {
    const s = map.get(key);
    if (!s || !s.count) return null;
    const cpu = last(s, CPU), mem = last(s, MEM), d = s.d;
    const sum = (a) => a.reduce((x, y) => x + y, 0);
    const sorted = [...cpu].sort((a, b) => a - b);
    const p95 = sorted[Math.min(sorted.length - 1, Math.ceil(0.95 * sorted.length) - 1)];
    const out = {
      samples: s.count,
      cpu: { 1: { avg: sum(cpu) / cpu.length, peak: Math.max(...cpu), p95 } },
      mem: { 1: { avg: sum(mem) / mem.length, peak: Math.max(...mem) } },
      spark: { cpu, mem },
    };
    const mi = Math.floor(t / 60000);
    for (const w of [5, 15]) {
      let c = 0, m = 0, n = 0, xc = 0, xm = 0;
      for (let b = 0; b < MINS; b++) {
        const b0 = d[B0 + b];
        if (b0 < 0 || b0 <= mi - w || b0 > mi) continue;
        c += d[BC + b]; m += d[BM + b]; n += d[BN + b];
        if (d[BXC + b] > xc) xc = d[BXC + b];
        if (d[BXM + b] > xm) xm = d[BXM + b];
      }
      out.cpu[w] = n ? { avg: c / n, peak: xc } : out.cpu[1];
      out.mem[w] = n ? { avg: m / n, peak: xm } : out.mem[1];
    }
    return out;
  }
  return { feed, sweep, get, size: () => map.size };
}
