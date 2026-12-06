// monitor_tracker_test.mjs — (0.8.10) the Monitor's process list kept from one list to the next gives what it gave
// when everything was worked out again each second: apps/monitor/procgroupmodel.js groupTracker against the previous
// buildGroups and groupKeys (kept here as the reference), topProcs and holdTop against sortProcs and holdOrder cut to
// the rows shown, holdGroups with closed groups, the packed statistics (procstatsmodel.js) against the previous store,
// and sightmodel.js. Run: node tests/monitor_tracker_test.mjs (from server/).
import {
  groupTracker, buildGroups, groupKeys, sortProcs, topProcs, holdOrder, holdTop, holdGroups, procKey,
} from '../../apps/monitor/procgroupmodel.js';
import { statsStore, SECS, MINS } from '../../apps/monitor/procstatsmodel.js';
import { memOf } from '../../apps/monitor/memtop.js';
import { inSight, SIGHT_MARGIN } from '../../apps/monitor/sightmodel.js';

let pass = 0, fail = 0;
const eq = (name, got, want) => {
  const g = JSON.stringify(got), w = JSON.stringify(want);
  if (g === w) pass++; else { fail++; console.log(`FAIL ${name}\n  got  ${g.slice(0, 400)}\n  want ${w.slice(0, 400)}`); }
};

// ---- the reference: buildGroups and groupKeys as they were (0.8.9.6.3 to 0.8.10's first fix) ----
const WRAPPERS = new Set(['bwrap']);
const MANAGERS = new Set(['systemd', '(sd-pam)', 'init']);
const baseName = (s) => String(s || '').split('/').pop().replace(/ \(deleted\)$/, '');
const programOf = (p) => baseName(p.exe) || p.name || String(p.pid);
const isLordOS = (p) => p.app === 'lordos' || (!p.app && (/^lord-/.test(p.name || '') || /^lord-/.test(baseName(p.exe))));
function groupKeysRef(list) {
  const byPid = new Map();
  for (const p of list || []) byPid.set(p.pid, p);
  const out = new Map();
  const boundary = (q, p) => !q || q.pid <= 1 || q.prot === 'kernel' || !!q.app || isLordOS(q) || q.uid !== p.uid || MANAGERS.has(q.name) || MANAGERS.has(programOf(q));
  for (const p of list || []) {
    let key, kind;
    if (p.prot === 'kernel') { kind = 'kernel'; key = 'kernel'; }
    else if (p.app && p.app !== 'lordos') { kind = 'app'; key = `app:${p.uid}:${p.app}`; }
    else if (isLordOS(p)) { kind = 'lordos'; key = `lordos:${p.uid}`; }
    else {
      let top = p;
      for (let i = 0; i < 64; i++) {
        const up = byPid.get(top.ppid);
        if (boundary(up, p) || up === top) break;
        top = up;
      }
      out.set(p.pid, { key: `tree:${p.uid}:${programOf(top)}`, kind: 'tree', top });
      continue;
    }
    out.set(p.pid, { key, kind, top: null });
  }
  return out;
}
function buildGroupsRef(list) {
  const keys = groupKeysRef(list);
  const groups = new Map();
  for (const p of list || []) {
    const k = keys.get(p.pid);
    let g = groups.get(k.key);
    if (!g) groups.set(k.key, (g = { key: k.key, kind: k.kind, uid: p.uid, user: p.user, procs: [], item: null, lead: null, cpu: 0, mem: 0, threads: 0, count: 0, tops: [] }));
    g.procs.push(p);
    g.cpu += p.cpu || 0;
    g.mem += memOf(p);
    g.threads += p.threads || 0;
    g.count++;
    if (k.top === p) g.tops.push(p);
  }
  for (const g of groups.values()) {
    const real = g.procs.filter((p) => !WRAPPERS.has(p.name));
    const pool = real.length ? real : g.procs;
    const oldest = (arr) => arr.reduce((a, b) => ((b.start ?? b.st) < (a.start ?? a.st) || ((b.start ?? b.st) === (a.start ?? a.st) && b.pid < a.pid) ? b : a));
    g.lead = g.tops.length ? oldest(g.tops) : oldest(pool);
    g.item = (g.kind === 'app' && pool.find((p) => p.appName)) || g.lead;
    g.stoppable = g.kind === 'app' || g.kind === 'tree';
    delete g.tops;
  }
  return [...groups.values()];
}
// a group as plain values (processes by PID), the same for both
const flat = (g) => ({ key: g.key, kind: g.kind, uid: g.uid, user: g.user, procs: g.procs.map((p) => p.pid), item: g.item?.pid, lead: g.lead?.pid,
  cpu: g.cpu, mem: g.mem, threads: g.threads, count: g.count, stoppable: g.stoppable });
const flatKeys = (m) => [...m].map(([pid, k]) => [pid, k.key, k.kind, k.top ? k.top.pid : null]);

// ---- random process lists, changing from one to the next ----
let seed = 7;
const rnd = () => { seed = (seed * 1103515245 + 12345) >>> 0; return seed / 4294967296; };
const pick = (a) => a[Math.floor(rnd() * a.length)];
const NAMES = ['bash', 'sleep', 'make', 'cc1', 'node', 'python3', 'bwrap', 'systemd', 'lord-media', 'chromium', 'sh', 'init', '(sd-pam)', 'vim'];
const APPS = [null, null, null, null, 'desktop:chromium', 'flatpak:org.gimp.GIMP', 'lpk:notes', 'lordos'];
let nextPid = 2;
function mkProc(ppid) {
  const name = pick(NAMES);
  const pid = nextPid++;
  const p = {
    pid, ppid, uid: rnd() < 0.85 ? 1000 : pick([0, 1001]), user: 'u', name, cmd: name, exe: rnd() < 0.1 ? '' : `/usr/bin/${name}${rnd() < 0.05 ? ' (deleted)' : ''}`,
    state: 'S', threads: 1 + Math.floor(rnd() * 8), cpu: rnd() < 0.5 ? 0 : Math.round(rnd() * 100) / 100, rss: Math.floor(rnd() * 1e8),
    start: rnd() < 0.1 ? undefined : Math.floor(rnd() * 50), st: Math.floor(rnd() * 50) + pid, self: false, prot: rnd() < 0.08 ? 'kernel' : null,
    ...(rnd() < 0.3 ? { pss: Math.floor(rnd() * 5e7) } : {}),
  };
  const app = pick(APPS);
  if (app) p.app = app;
  if (app && rnd() < 0.5) p.appName = 'App';
  return p;
}
function forest(n) {
  const list = [mkProc(0)];
  list[0].pid = 1; list[0].name = 'systemd'; list[0].exe = '/usr/lib/systemd/systemd'; list[0].uid = 0; delete list[0].app; list[0].prot = null;
  while (list.length < n) list.push(mkProc(rnd() < 0.15 ? 1 : pick(list).pid));
  return list;
}
// the next second: new objects (as lord-server sends), values changed, some processes gone, some new, some changed
function mutate(list) {
  let out = list.filter(() => rnd() > 0.05).map((p) => ({ ...p, cpu: rnd() < 0.5 ? 0 : Math.round(rnd() * 100) / 100, rss: p.rss + Math.floor(rnd() * 1e6) }));
  for (const p of out) {
    const r = rnd();
    if (r < 0.03) { p.name = pick(NAMES); p.exe = `/usr/bin/${p.name}`; }                        // exec
    else if (r < 0.05 && out.length) p.ppid = rnd() < 0.5 ? 1 : pick(out).pid;                    // reparented
    else if (r < 0.06) p.uid = p.uid === 1000 ? 1001 : 1000;                                       // setuid
    else if (r < 0.07) { if (p.app) delete p.app; else p.app = 'desktop:chromium'; }               // moved to a scope
  }
  // a PID used again by another process (another start time)
  if (out.length > 3 && rnd() < 0.5) { const i = 1 + Math.floor(rnd() * (out.length - 1)); out[i] = { ...mkProc(pick(out).pid), pid: out[i].pid }; nextPid--; }
  const add = Math.floor(rnd() * 12);
  for (let i = 0; i < add; i++) out.push(mkProc(rnd() < 0.2 ? 1 : pick(out).pid));
  return out.sort((a, b) => a.pid - b.pid);
}

// ---- grouping: one tracker over a run of lists, and a fresh one ----
for (let run = 0; run < 12; run++) {
  const track = groupTracker();
  let list = forest(40 + Math.floor(rnd() * 400));
  for (let step = 0; step < 40; step++) {
    const got = track(list);
    eq(`run ${run} step ${step}: the groups`, got.groups.map(flat), buildGroupsRef(list).map(flat));
    const keys = new Map(list.map((p) => [p.pid, got.keyOf(p.pid)]));
    eq(`run ${run} step ${step}: the keys`, flatKeys(keys), flatKeys(groupKeysRef(list)));
    eq(`run ${run} step ${step}: each process's key`, got.pkeys, list.map(procKey));
    eq(`run ${run} step ${step}: the same list again: the same answer`, track(list) === got, true);
    list = mutate(list);
  }
}
eq('buildGroups and groupKeys (a tracker of their own) still answer alone', [buildGroups([]).length, groupKeys([]).size], [0, 0]);
{
  const track = groupTracker();
  const a = forest(50), b = mutate(a);
  const ra = track(a);
  track(b);
  eq('an older list\'s keyOf answers nothing once a newer list is in', ra.keyOf(a[1].pid), null);
  eq('byPid: every process by PID', [...track(b).byPid.keys()], b.map((p) => p.pid));
}
// chains deeper than the walk's 64 steps, and a loop: as the reference
{
  const deep = [{ pid: 1, ppid: 0, uid: 0, name: 'systemd', exe: '/usr/lib/systemd/systemd', st: 1 }];
  for (let i = 2; i < 200; i++) deep.push({ pid: i, ppid: i - 1, uid: 1000, name: i % 7 ? 'sh' : 'make', exe: '', st: i, cpu: 0, rss: 1 });
  const loop = [{ pid: 10, ppid: 11, uid: 1000, name: 'a', st: 1 }, { pid: 11, ppid: 10, uid: 1000, name: 'b', st: 2 }, { pid: 12, ppid: 12, uid: 1000, name: 'c', st: 3 }];
  for (const [name, l] of [['a chain of 200', deep], ['the chain backwards', [...deep].reverse()], ['a loop and a process its own parent', loop]]) {
    const t = groupTracker();
    eq(`${name}: the groups`, t(l).groups.map(flat), buildGroupsRef(l).map(flat));
    eq(`${name}: the keys`, flatKeys(new Map(l.map((p) => [p.pid, t(l).keyOf(p.pid)]))), flatKeys(groupKeysRef(l)));
  }
}

// ---- the flat table's first rows ----
const label = (p) => p.name;
for (let run = 0; run < 30; run++) {
  const list = forest(20 + Math.floor(rnd() * 600));
  for (const key of ['cpu', 'rss', 'threads', 'pid', 'name', 'user']) {
    for (const dir of [1, -1]) {
      const n = pick([1, 10, 150, 1000]);
      const want = sortProcs(list, { key, dir }, label).slice(0, n).map((p) => p.pid);
      eq(`topProcs ${key} ${dir} n=${n}`, topProcs(list, { key, dir }, label, n).map((p) => p.pid), want);
      eq(`topProcs ${key} ${dir} n=${n}, the list in another order`, topProcs([...list].reverse(), { key, dir }, label, n).map((p) => p.pid), want);
    }
  }
}
// held: the rows shown, as holdOrder over the whole lists cut to n
for (let run = 0; run < 20; run++) {
  const n = pick([5, 30, 150]);
  const sort = { key: pick(['cpu', 'rss', 'name']), dir: pick([1, -1]) };
  let list = forest(30 + Math.floor(rnd() * 300));
  let fullPrev = null, topPrev = null;
  for (let step = 0; step < 25; step++) {
    const paused = rnd() < 0.7;
    const fresh = sortProcs(list, sort, label);
    const full = holdOrder(fullPrev, fresh, procKey, paused);
    const top = holdTop(topPrev, topProcs(list, sort, label, n), list, procKey, paused, n);
    eq(`holdTop run ${run} step ${step} (${paused ? 'held' : 'released'})`, top.map((r) => `${procKey(r)}${r.gone ? '-' : ''}${r.cpu}`),
      full.slice(0, n).map((r) => `${procKey(r)}${r.gone ? '-' : ''}${r.cpu}`));
    fullPrev = full; topPrev = top;
    list = mutate(list);
  }
}

// ---- grouped: a closed group holds no order ----
{
  const A = { pid: 5, st: 1, name: 'a', cpu: 0.1 }, B = { pid: 6, st: 1, name: 'b', cpu: 0.9 }, C = { pid: 7, st: 1, name: 'c', cpu: 0.5 };
  const closed = [{ key: 'g', cpu: 1, shown: [A, B, C], sorted: false }];
  const h1 = holdGroups(null, closed, false);
  eq('closed: its rows as they came', h1[0].rows.map((p) => p.pid), [5, 6, 7]);
  const opened = [{ key: 'g', cpu: 1, shown: [B, C, A] }];
  eq('opened while held: its rows start sorted', holdGroups(h1, opened, true)[0].rows.map((p) => p.pid), [6, 7, 5]);
  const h2 = holdGroups(null, opened, false);
  eq('open and held: the order stays', holdGroups(h2, [{ key: 'g', cpu: 1, shown: [A, B, C] }], true)[0].rows.map((p) => p.pid), [6, 7, 5]);
}

// ---- the packed statistics against the previous store ----
function statsRef() {
  const map = new Map();
  const series = () => ({ seen: 0, cpu: new Float32Array(SECS), mem: new Float64Array(SECS), head: 0, count: 0,
    b0: new Float64Array(MINS).fill(-1), bc: new Float64Array(MINS), bm: new Float64Array(MINS), bxc: new Float64Array(MINS), bxm: new Float64Array(MINS), bn: new Uint32Array(MINS) });
  function feed(key, t, cpu, mem) {
    let s = map.get(key);
    if (!s) map.set(key, (s = series()));
    s.seen = t; s.cpu[s.head] = cpu; s.mem[s.head] = mem; s.head = (s.head + 1) % SECS;
    if (s.count < SECS) s.count++;
    const mi = Math.floor(t / 60000), b = mi % MINS;
    if (s.b0[b] !== mi) { s.b0[b] = mi; s.bc[b] = 0; s.bm[b] = 0; s.bxc[b] = 0; s.bxm[b] = 0; s.bn[b] = 0; }
    s.bc[b] += cpu; s.bm[b] += mem; s.bn[b]++;
    if (cpu > s.bxc[b]) s.bxc[b] = cpu;
    if (mem > s.bxm[b]) s.bxm[b] = mem;
  }
  function sweep(t) { for (const [k, s] of map) if (t - s.seen > MINS * 60000) map.delete(k); }
  const last = (s, arr) => { const out = new Array(s.count); for (let i = 0; i < s.count; i++) out[i] = arr[(s.head - s.count + i + SECS) % SECS]; return out; };
  function get(key, t = Date.now()) {
    const s = map.get(key);
    if (!s || !s.count) return null;
    const cpu = last(s, s.cpu), mem = last(s, s.mem);
    const sum = (a) => a.reduce((x, y) => x + y, 0);
    const sorted = [...cpu].sort((a, b) => a - b);
    const p95 = sorted[Math.min(sorted.length - 1, Math.ceil(0.95 * sorted.length) - 1)];
    const out = { samples: s.count, cpu: { 1: { avg: sum(cpu) / cpu.length, peak: Math.max(...cpu), p95 } }, mem: { 1: { avg: sum(mem) / mem.length, peak: Math.max(...mem) } }, spark: { cpu, mem } };
    const mi = Math.floor(t / 60000);
    for (const w of [5, 15]) {
      let c = 0, m = 0, n = 0, xc = 0, xm = 0;
      for (let b = 0; b < MINS; b++) {
        if (s.b0[b] < 0 || s.b0[b] <= mi - w || s.b0[b] > mi) continue;
        c += s.bc[b]; m += s.bm[b]; n += s.bn[b];
        if (s.bxc[b] > xc) xc = s.bxc[b];
        if (s.bxm[b] > xm) xm = s.bxm[b];
      }
      out.cpu[w] = n ? { avg: c / n, peak: xc } : out.cpu[1];
      out.mem[w] = n ? { avg: m / n, peak: xm } : out.mem[1];
    }
    return out;
  }
  return { feed, sweep, get, size: () => map.size };
}
{
  const A = statsStore(), R = statsRef();
  let t = 1.7e12;
  const keys = ['a', 'b', 'c', 'd', 'e'];
  for (let i = 0; i < 2500; i++) {
    t += rnd() < 0.02 ? 300000 : 1000;
    for (const k of keys) if (rnd() < 0.8) { const cpu = rnd() * 1.3, mem = Math.floor(rnd() * 1e9); A.feed(k, t, cpu, mem); R.feed(k, t, cpu, mem); }
    if (i % 97 === 0) {
      for (const k of [...keys, 'none']) eq(`statistics of ${k} at sample ${i}`, A.get(k, t), R.get(k, t));
      A.sweep(t); R.sweep(t);
      eq(`swept at sample ${i}`, A.size(), R.size());
    }
  }
}

// ---- sightmodel.js ----
const view = { y: 400, h: 600 };
eq('in sight: a box inside the view', inSight(500, 54, view), true);
eq('in sight: a box just above, within the margin', inSight(400 - SIGHT_MARGIN - 50, 54, view), true);
eq('in sight: a box far above', inSight(100, 54, view), false);
eq('in sight: a box just below, within the margin', inSight(1000 + SIGHT_MARGIN - 1, 54, view), true);
eq('in sight: a box far below', inSight(1000 + SIGHT_MARGIN, 54, view), false);
eq('in sight: no view measured yet', [inSight(5000, 54, null), inSight(5000, 54, { y: 0, h: 0 })], [true, true]);

console.log(`monitor_tracker_test: ${pass}/${pass + fail} checks`);
if (fail) process.exit(1);
