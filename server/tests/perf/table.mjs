// table.mjs — perf_headless.sh's PERF lines (stdin, one JSON object per line) as a table per scenario.
import fs from 'node:fs';
const lines = fs.readFileSync(0, 'utf8').split('\n').filter(Boolean).map((l) => { try { return JSON.parse(l); } catch { return null; } }).filter(Boolean);
// perf_headless.sh's PERF_CPU file (tests/perf/cpu.mjs): "<ms> <main thread ticks> <process ticks>" lines
const cpu = process.env.PERF_CPU && fs.existsSync(process.env.PERF_CPU) ? fs.readFileSync(process.env.PERF_CPU, 'utf8').split('\n').filter(Boolean).map((l) => l.split(' ').map(Number)) : [];
const cpuAt = (t) => cpu.reduce((a, c) => (!a || Math.abs(c[0] - t) < Math.abs(a[0] - t) ? c : a), null);
function quietLine(o) {
  const a = cpuAt(o.t0), b = cpuAt(o.t1), s = a && b ? (b[0] - a[0]) / 1000 : 0;
  const pc = (i) => (s > 0 ? ((b[i] - a[i]) / s).toFixed(1) : '-');       // 100 ticks a second: ticks per second is % of a core
  return [o.quiet, pc(1), pc(2), o.js, o.layout, o.paint, o.runs, o.p50, o.p95, o.max, o.changed, o.styles, o.texts, o.props, o.nodes];
}
const quiet = lines.filter((o) => o.quiet).map(quietLine);
if (quiet.length) {
  const all = [['scene', 'main %', 'all %', 'js ms/s', 'layout', 'paint', 'runs/s', 'p50 ms', 'p95', 'max', 'changed/s', 'styles', 'texts', 'props', 'nodes'], ...quiet];
  const wide = all[0].map((_, i) => Math.max(...all.map((r) => String(r[i]).length)));
  for (const r of all) console.log(r.map((v, i) => (i ? String(v).padStart(wide[i]) : String(v).padEnd(wide[i]))).join('  '));
}
let cur = null;
const rows = [];
for (const o of lines) {
  if (o.begin) { cur = { name: o.begin, heap0: o.heap, steps: [] }; continue; }
  if (o.end && cur) { cur.heap1 = o.heap; rows.push(cur); cur = null; continue; }
  if (o.step && cur) cur.steps.push(o);
  if (o.done) console.log(`stalls past the limit: ${o.stalls}, worst ${o.worst?.toFixed?.(1)} ms`);
  if (o.error) console.log('error:', o.step, o.error);
  if (o.native) console.log(`native ${o.native}: ${o.ms} ms`);
}
const f = (n) => (n == null ? '-' : n.toFixed(1));
for (const r of rows) {
  const n = r.steps.length || 1;
  const sum = (k) => r.steps.reduce((a, s) => a + (s[k] || 0), 0);
  const max = Math.max(0, ...r.steps.map((s) => s.max || 0));
  const worst = r.steps.reduce((a, s) => (!a || s.max > a.max ? s : a), null);
  const dh = r.heap1 && r.heap0 ? r.heap1.usedKB - r.heap0.usedKB : null;
  console.log(`${r.name}: ${r.steps.length} steps; per step js ${f(sum('js') / n)} layout ${f(sum('layout') / n)} paint ${f(sum('paint') / n)} ms; ` +
    `longest run ${f(max)} ms${worst ? ` (${worst.step})` : ''}; heap ${r.heap0?.usedKB} → ${r.heap1?.usedKB} KB (${dh >= 0 ? '+' : ''}${dh}), objects ${r.heap0?.objects} → ${r.heap1?.objects}, nodes ${r.heap1?.nodes}`);
  if (process.env.PERF_STEPS) for (const s of r.steps) console.log(`    ${s.step}: updates ${s.updates} js ${s.js} layout ${s.layout} paint ${s.paint} max ${s.max}${s.ok === false ? ' (not found)' : ''}`);
}
