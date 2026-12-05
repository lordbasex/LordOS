// catalog.mjs — the tested-hardware catalogue (0.8.7, docs/BENCHMARK.md "0.8.7 — Community hardware reports").
// From a folder of accepted reports it builds:
//   (a) the model of lordos.org/hardware (web/build.mjs renders it, en/es/pt, with renderSections below), and
//   (b) the compact snapshot System Information's Compatibility panel reads (assets/hwreport/snapshot.json,
//       shipped in the lordos package and signed on the maintainer's machine with tools/release/sign-hwsnapshot.sh;
//       lord-server verifies it in C, server/src/sysreport/hwsnap.c, before JS sees it).
//
//   node tools/hwreport/catalog.mjs [--reports <dir>] [--snapshot <out.json>] [--check] [--toolkits]
//
// --check builds the snapshot and compares it with the file instead of writing it (exit 1 if they differ).
// --toolkits adds the optional "toolkits" field (toolkitSummary below); off by default, see there why.
// Every report is validated against the schema first; one that doesn't pass stops the build. The output
// depends only on the reports (sorted keys, "generated" is the newest report's date), so the same folder
// always gives the same bytes and the same signature.
//
// The folder: one <name>.json per accepted report, and an optional index.json
//   { "reports": { "<name>.json": { "issue": 123, "fixedIn": { "<component>": "0.8.8" } } } }
// with what the maintainers add when they accept one (the issue it came from, the version that fixed a
// problem it reported). The project's own reference machines have "source": "reference" and no issue.
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { validate } from './jsonschema.mjs';
import { deviceKeys, SNAPSHOT_FORMAT, COMPONENTS } from '../../apps/sysinfo/community.js';
import { reportKind, machineLabel, gpuVendor, mainGpu } from '../../apps/sysinfo/share.js';
import { TOOLKIT_COMBOS, toolkitRows } from '../../apps/sysinfo/toolkits.js';

const REPO = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..');
export const SCHEMA_FILE = path.join(REPO, 'apps/sysinfo/hwreport.schema.json');
export const REPORTS_DIR = path.join(REPO, 'web/content/hardware/reports');
export const SNAPSHOT_FILE = path.join(REPO, 'assets/hwreport/snapshot.json');
export const loadSchema = () => JSON.parse(fs.readFileSync(SCHEMA_FILE, 'utf8'));

// A LordOS version without its suffix: three to five parts (five since 0.8.9.6.1).
const base = (v) => { const m = /^(\d+\.\d+\.\d+(?:\.\d+){0,2})/.exec(String(v || '')); return m ? m[1] : ''; };
// The version a report is filed under in the snapshot: its first four parts at most. lord-server's reader in LordOS
// 0.8.9.6.3 and older (hwsnap.c is_version) takes three or four parts and refuses the whole snapshot otherwise, and
// lordos-hwdata reaches those systems between releases; their Compatibility panel compares on four parts too
// (apps/sysinfo/community.js), so a 0.8.9.6.3 report is counted with its release, 0.8.9.6. The site's catalogue
// shows each report's full version. Five parts can be written once no supported release reads with the old check
// (the reader takes them since 0.8.9.6.4; docs/HARDWARE-REPORT.md, "Version numbers").
export const snapVersion = (v) => base(v).split('.').slice(0, 4).join('.');
const cmpVer = (a, b) => { const x = a.split('.').map(Number), y = b.split('.').map(Number); for (let i = 0; i < 5; i++) { const d = (x[i] || 0) - (y[i] || 0); if (d) return d; } return 0; };
const cpuShort = (s) => String(s || '').replace(/\(R\)|\(TM\)|\bCPU\b|\bProcessor\b/g, '').replace(/\s+/g, ' ').trim();
const VERSION_RE = /^\d+\.\d+\.\d+(\.\d+){0,2}$/;
// Report text shown as a name: control characters (C0, DEL, C1) and bidi marks/overrides/isolates dropped,
// spaces collapsed, at most `max` characters. The site escapes it as HTML on top of this.
const NAME_MAX = 64;
export const plainName = (v, max = NAME_MAX) => {
  const t = String(v || '').replace(/[\u0000-\u001f\u007f-\u009f\u061c\u200e\u200f\u202a-\u202e\u2066-\u2069]+/g, ' ').replace(/\s+/g, ' ').trim();
  return [...t].length > max ? `${[...t].slice(0, max - 1).join('').trimEnd()}…` : t;
};
// What firmware writes when the maker left a DMI field empty: not a name.
const DMI_PLACEHOLDER = /^(to be filled by o\.?e\.?m\.?|default string|not applicable|none|n\/a|o\.?e\.?m\.?|system (manufacturer|product name)|base board (manufacturer|product name)|unknown|x\.x+)$/i;
// The motherboard (SMBIOS board vendor + name) of a report: '' unless the board has a real name.
export function boardLabel(machine) {
  const m = machine || {};
  const clean = (v) => { const t = plainName(v); return DMI_PLACEHOLDER.test(t) ? '' : t; };
  const name = clean(m.boardName);
  return name ? plainName([clean(m.boardVendor), name].filter(Boolean).join(' ')) : '';
}

// Reads and validates every report of a folder: [{ file, report, issue, fixedIn }], sorted by file name.
export function readReports(dir, schema = loadSchema()) {
  const index = fs.existsSync(path.join(dir, 'index.json')) ? JSON.parse(fs.readFileSync(path.join(dir, 'index.json'), 'utf8')) : {};
  const meta = (index && index.reports) || {};
  const out = [];
  for (const file of fs.readdirSync(dir).filter((f) => f.endsWith('.json') && f !== 'index.json').sort()) {
    const report = JSON.parse(fs.readFileSync(path.join(dir, file), 'utf8'));
    const errors = validate(schema, report);
    if (errors.length) throw new Error(`${file}: not a valid report: ${errors.slice(0, 5).map((e) => `${e.path} ${e.message}`).join('; ')}`);
    const m = meta[file] || {};
    const issue = Number.isInteger(m.issue) && m.issue > 0 ? m.issue : null;
    if (report.source === 'community' && !issue) throw new Error(`${file}: a community report needs its issue number in index.json`);
    const fixedIn = {};
    for (const [c, v] of Object.entries(m.fixedIn || {})) if (COMPONENTS.includes(c) && VERSION_RE.test(v)) fixedIn[c] = v;
    out.push({ file, report, issue, fixedIn });
  }
  return out;
}

// (b) the snapshot: one entry per device key, component and LordOS version, with the states reported.
export function buildSnapshot(entries, { toolkits = false } = {}) {
  const map = new Map();
  let generated = '';
  for (const { report } of entries) {
    if (report.createdAt > generated) generated = report.createdAt;
    const v = snapVersion(report.lordos);
    if (!v) continue;
    const states = Object.fromEntries((report.compatibility || []).map((c) => [c.id, c.state]));
    for (const d of deviceKeys(report.system)) {
      const st = states[d.component];
      if (!['works', 'limits', 'no'].includes(st)) continue;
      const id = `${d.key}\u0000${d.component}\u0000${v}`;
      let e = map.get(id);
      if (!e) map.set(id, (e = { key: d.key, component: d.component, name: d.name, lordos: v, works: 0, limits: 0, no: 0, reports: 0, references: 0 }));
      e[st]++;
      e.reports++;
      if (report.source === 'reference') e.references++;
    }
  }
  const devices = [...map.values()].sort((a, b) => (a.key < b.key ? -1 : a.key > b.key ? 1 : a.component < b.component ? -1 : a.component > b.component ? 1 : cmpVer(a.lordos, b.lordos)));
  const snap = { format: SNAPSHOT_FORMAT, version: 1, generated, reports: entries.length, devices };
  if (toolkits) snap.toolkits = toolkitSummary(entries);
  return snap;
}

// The optional "toolkits" field of the snapshot (format 1 kept): per combination and LordOS version, how many
// reports ran it, how many failed (toolkits.js FAIL_BELOW) and their mean score, one decimal rounded down.
// lord-server's reader (hwsnap.c) and community.js accept a snapshot with or without it, but the readers of
// LordOS 0.8.9.6.1 and older refuse any field they don't know, and lordos-hwdata reaches them between releases:
// so buildSnapshot writes it only when asked (--toolkits), not by default, until no supported release reads the
// snapshot with the old strict check (docs/HARDWARE-REPORT.md, "Toolkits").
export function toolkitSummary(entries) {
  const map = new Map();
  for (const { report } of entries) {
    const v = snapVersion(report.lordos);
    if (!v) continue;
    for (const r of toolkitRows(report.toolkits)) {
      if (r.score == null) continue;
      const id = `${r.id}\u0000${v}`;
      let e = map.get(id);
      if (!e) map.set(id, (e = { id: r.id, lordos: v, reports: 0, fail: 0, sum: 0 }));
      e.reports++;
      e.sum += r.score;
      if (r.failed) e.fail++;
    }
  }
  return [...map.values()]
    .sort((a, b) => TOOLKIT_COMBOS.indexOf(a.id) - TOOLKIT_COMBOS.indexOf(b.id) || cmpVer(a.lordos, b.lordos))
    .map((e) => ({ id: e.id, lordos: e.lordos, reports: e.reports, fail: e.fail, score: Math.floor(e.sum / e.reports * 10) / 10 }));
}
export const snapshotText = (snap) => `${JSON.stringify(snap)}\n`;

// (a) the page's model.
const PERF = [['cpu', 'cpu.matmul.n', 'GFLOP/s'], ['memory', 'mem.copy', 'GB/s'], ['gpu', 'gpu.scene', 'fps'], ['storage', 'disk.seqread', 'MB/s']];
export function buildModel(entries) {
  const machines = [], gpus = new Map(), problems = [];
  for (const { file, report, issue, fixedIn } of entries) {
    const s = report.system;
    const g = mainGpu(s);
    const compat = Object.fromEntries((report.compatibility || []).map((c) => [c.id, { state: c.state, note: c.note || null }]));
    const res = (report.bench && report.bench.results) || {};
    const desk = (report.desktop && report.desktop.results) || {};
    const perf = PERF.filter(([, id]) => res[id]).map(([cat, id, unit]) => ({ cat, id, unit, value: res[id].value }));
    if (desk['desk.fps']) perf.push({ cat: 'desktop', id: 'desk.fps', unit: 'fps', value: desk['desk.fps'].value });
    const m = {
      id: file.replace(/\.json$/, ''), source: report.source, issue, lordos: report.lordos, live: report.live,
      name: plainName(machineLabel(report)), board: boardLabel(s.machine), kind: reportKind(report), arch: (s.cpu && s.cpu.arch) || '',
      cpu: cpuShort(s.cpu && s.cpu.model), threads: (s.cpu && s.cpu.threads) || 0,
      memGB: s.memory && s.memory.totalKB ? Math.round(s.memory.totalKB / 1048576) : null,
      gpu: g ? [g.vendor, g.device].filter(Boolean).join(' ') || g.driver : '', driver: g ? g.driver : '',
      wifi: (s.network || []).filter((n) => n.kind === 'wifi').map((n) => n.driver).filter(Boolean).join(', '),
      battery: (s.power || []).some((p) => p.kind === 'battery'),
      compat, perf, fixedIn,
      toolkits: report.toolkits ? { at: report.toolkits.at, score: report.toolkits.score ?? null, rows: toolkitRows(report.toolkits) } : null,
    };
    machines.push(m);
    if (g) {
      const key = g.vendorId && g.deviceId ? `pci:${g.vendorId}:${g.deviceId}` : `gpu:${g.driver}`;
      const e = gpus.get(key) || { key, name: m.gpu, driver: g.driver, vendor: gpuVendor(report), works: 0, limits: 0, no: 0, versions: [] };
      const st = compat.gpu && compat.gpu.state;
      if (e[st] != null) e[st]++;
      if (!e.versions.includes(report.lordos)) e.versions.push(report.lordos);
      gpus.set(key, e);
    }
    for (const [id, c] of Object.entries(compat)) {
      if (c.state === 'limits' || c.state === 'no') problems.push({ machine: m.name, board: m.board, kind: m.kind, id, state: c.state, note: c.note, lordos: report.lordos, fixedIn: fixedIn[id] || null, source: report.source, issue });
    }
  }
  const order = { reference: 0, community: 1 };
  // a machine whose firmware gives no vendor or product (name '') is sorted by its motherboard, after the
  // named ones of its source; one with neither goes last
  const rank = (m) => (m.name ? 0 : m.board ? 1 : 2);
  machines.sort((a, b) => order[a.source] - order[b.source] || rank(a) - rank(b) || (a.name || a.board).localeCompare(b.name || b.board));
  return { machines, gpus: [...gpus.values()].sort((a, b) => a.name.localeCompare(b.name)), problems };
}

// A machine's toolkit audit (when its report has one): each combination that ran, its score, and a mark on the
// ones that failed. Combination ids and numbers only (they passed the schema); the words are the site's.
const TK_NAME = { gtk3: 'GTK 3', gtk4: 'GTK 4', qt5: 'Qt 5', qt6: 'Qt 6', x11: 'X11' };
export function toolkitsHtml(tk, t, esc) {
  if (!tk || !tk.rows || !tk.rows.length) return '';
  const tt = t.toolkits || {};
  const name = (id) => { const [k, b] = id.split('-'); return `${TK_NAME[k] || k} · ${b === 'xcb' ? 'X11' : b === 'xwayland' ? 'Xwayland' : b === 'x11' ? 'X11' : 'Wayland'}`; };
  const cells = tk.rows.map((r) => `<li class="${r.failed ? 'hw-tk-fail' : 'hw-tk-ok'}">${esc(name(r.id))} <b>${r.fatal ? esc((tt.fatal && tt.fatal[r.fatal]) || r.fatal) : r.score == null ? '—' : `${esc(String(r.score))} %`}</b></li>`).join('');
  return `<p class="hw-tk-head">${esc(tt.title || 'Linux toolkits')}${typeof tk.score === 'number' ? ` · <b>${esc(String(tk.score))} %</b>` : ''}</p><ul class="hw-tk">${cells}</ul>`;
}

// The page's sections as HTML, with the site's escaping and strings (web/i18n/pages.json "hardware").
// `t`: those strings; `esc`: the site's HTML escape; `issueUrl(n)`: a link to issue n.
export function renderSections(model, t, esc, issueUrl) {
  const st = (s) => `<span class="hw-st hw-${esc(s)}">${esc((t.state && t.state[s]) || s)}</span>`;
  const comp = (id) => esc((t.component && t.component[id]) || id);
  const src = (m) => (m.source === 'reference'
    ? `<span class="hw-ref">${esc(t.reference)}</span>`
    : m.issue ? `<a href="${esc(issueUrl(m.issue))}" rel="noopener">#${m.issue}</a>` : '');
  // a machine with no vendor or product in its firmware: its motherboard, "ASUS X570 (motherboard)", or else
  // "Unnamed laptop" and the like, by its kind
  const label = (name, kind, board) => name
    || (board && t.motherboard && t.motherboard.includes('{board}') ? t.motherboard.replace('{board}', () => board) : '')
    || (t.unnamed && (t.unnamed[kind] || t.unnamed.computer)) || kind;
  const fmt = (v) => (v >= 100 ? Math.round(v).toLocaleString('en-US') : String(Math.round(v * 10) / 10));
  const machines = model.machines.map((m) => `<article class="hw-card">
<h3>${esc(label(m.name, m.kind, m.board))}</h3>
<p class="hw-meta">${esc((t.kind && t.kind[m.kind]) || m.kind)} · ${esc(m.arch)} · LordOS ${esc(m.lordos)}${m.live ? ` · ${esc(t.live)}` : ''} · ${src(m)}</p>
<dl class="hw-dl">
<dt>${esc(t.cpu)}</dt><dd>${esc(m.cpu)}${m.threads ? ` (${m.threads} ${esc(t.threads)})` : ''}</dd>
<dt>${esc(t.gpu)}</dt><dd>${esc(m.gpu)}${m.driver ? ` <code>${esc(m.driver)}</code>` : ''}</dd>
${m.memGB != null ? `<dt>${esc(t.memory)}</dt><dd>${m.memGB} GB</dd>` : ''}
${m.wifi ? `<dt>${esc(t.wifi)}</dt><dd><code>${esc(m.wifi)}</code></dd>` : ''}
</dl>
<ul class="hw-compat">${Object.entries(m.compat).filter(([, c]) => c.state !== 'absent').map(([id, c]) => `<li>${comp(id)} ${st(c.state)}</li>`).join('')}</ul>
${m.perf.length ? `<p class="hw-perf">${m.perf.map((p) => `<span>${esc((t.perf && t.perf[p.cat]) || p.cat)} <b>${fmt(p.value)}</b> ${esc(p.unit)}</span>`).join(' · ')}</p>` : ''}
${toolkitsHtml(m.toolkits, t, esc)}
</article>`).join('\n');
  const gpuRows = model.gpus.map((g) => `<tr><td>${esc(g.name)}</td><td><code>${esc(g.driver)}</code></td><td>${g.works ? st('works') : g.limits ? st('limits') : st('no')}</td><td>${esc(g.versions.join(', '))}</td></tr>`).join('\n');
  // the reports say cpu.<why> with the server's word (cpu.no-context); the strings are camelCase (cpu.noContext)
  const note = (k) => {
    const s = k && t.notes && (t.notes[k] || t.notes[k.replace(/-(\w)/g, (_, c) => c.toUpperCase())]);
    return s ? ` ${esc(s)}` : '';
  };
  const probRows = model.problems.map((p) => `<tr><td>${esc(label(p.machine, p.kind, p.board))}</td><td>${comp(p.id)}</td><td>${st(p.state)}${note(p.note)}</td><td>${esc(p.lordos)}</td><td>${p.fixedIn ? esc(p.fixedIn) : '—'}</td></tr>`).join('\n');
  return {
    machines,
    gpus: `<div class="hw-table"><table><thead><tr><th>${esc(t.gpu)}</th><th>${esc(t.driver)}</th><th>${esc(t.stateHead)}</th><th>${esc(t.versions)}</th></tr></thead><tbody>${gpuRows}</tbody></table></div>`,
    problems: probRows
      ? `<div class="hw-table"><table><thead><tr><th>${esc(t.machine)}</th><th>${esc(t.componentHead)}</th><th>${esc(t.stateHead)}</th><th>${esc(t.reportedIn)}</th><th>${esc(t.fixedIn)}</th></tr></thead><tbody>${probRows}</tbody></table></div>`
      : `<p class="hw-none">${esc(t.noProblems)}</p>`,
  };
}

// ---- command line ----
if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const arg = (name, def) => { const i = process.argv.indexOf(name); return i > 0 && process.argv[i + 1] ? path.resolve(process.argv[i + 1]) : def; };
  const dir = arg('--reports', REPORTS_DIR), out = arg('--snapshot', SNAPSHOT_FILE);
  try {
    const entries = readReports(dir);
    const text = snapshotText(buildSnapshot(entries, { toolkits: process.argv.includes('--toolkits') }));
    if (process.argv.includes('--check')) {
      const have = fs.existsSync(out) ? fs.readFileSync(out, 'utf8') : '';
      if (have !== text) { console.error(`${path.relative(REPO, out)} is not the snapshot of ${path.relative(REPO, dir)}: run node tools/hwreport/catalog.mjs`); process.exit(1); }
      console.log(`snapshot up to date (${entries.length} reports)`);
    } else if (fs.existsSync(out) && fs.readFileSync(out, 'utf8') === text) {
      console.log(`${path.relative(REPO, out)} unchanged (${entries.length} reports)`);
    } else {
      fs.mkdirSync(path.dirname(out), { recursive: true });
      fs.writeFileSync(out, text);
      const sig = `${out}.sig`;
      if (fs.existsSync(sig)) { fs.unlinkSync(sig); console.log(`removed the old ${path.basename(sig)}: sign again with tools/release/sign-hwsnapshot.sh`); }
      console.log(`wrote ${path.relative(REPO, out)}: ${entries.length} reports, ${JSON.parse(text).devices.length} device entries`);
    }
  } catch (e) { console.error(String(e.message || e)); process.exit(1); }
}
