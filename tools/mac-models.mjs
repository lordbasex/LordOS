#!/usr/bin/env node
// mac-models.mjs — the tables of docs/MAC-SUPPORT.md and the "Chip" column of docs/MAC-INTEL.md, so that both pages say the
// same. Two sources, one fact in each: docs/mac-intel/models.json has names, processors and memory; the tables of
// docs/MAC-INTEL.md, written by hand, have the parts, the packages, the known problems and who tried it.
//
//   node tools/mac-models.mjs            writes both pages
//   node tools/mac-models.mjs --check    says what is out of date, changes nothing (server/tests/mac_models_test.mjs)
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const TECH = path.join(root, 'docs/MAC-INTEL.md');
const SUPPORT = path.join(root, 'docs/MAC-SUPPORT.md');
const DATA = path.join(root, 'docs/mac-intel/models.json');

// What LordOS asks for: processors as the system counts them (threads), and GB of memory.
export const FLOOR = { threads: 4, memory: 4 };
export const FAMILIES = ['MacBook', 'MacBook Air', 'MacBook Pro', 'Mac mini', 'iMac', 'iMac Pro', 'Mac Pro', 'Xserve'];
const PREFIX = { MacBookAir: 'MacBook Air', MacBookPro: 'MacBook Pro', MacBook: 'MacBook', Macmini: 'Mac mini', iMacPro: 'iMac Pro', iMac: 'iMac', MacPro: 'Mac Pro', Xserve: 'Xserve' };
export const familyOf = (id) => PREFIX[id.replace(/\d+,\d+$/, '')] || '';

export const readModels = () => JSON.parse(fs.readFileSync(DATA, 'utf8')).models;

// ---- the tables of MAC-INTEL.md ----

const ROW = /^\| ([^|]*)<br>`([A-Za-z]+\d+,\d+)` \|/;
export function techRows(text) {
  const out = [];
  let year = 0;
  for (const line of text.split('\n')) {
    const y = /^### (20\d\d)$/.exec(line);
    if (y) year = +y[1];
    const m = ROW.exec(line);
    if (!m) continue;
    const c = line.split('|').slice(1, -1).map((s) => s.trim());
    out.push({ id: m[2], year, chip: c[1], wifi: c[3], packages: c[8] === '—' ? [] : c[8].split(';').map((s) => s.trim()), doubt: c[9] === '—' ? '' : c[9], tried: c[10], line });
  }
  return out;
}

// ---- in words ----

const span = (xs) => { const u = [...new Set(xs)].sort((a, b) => a - b); return u.length === 1 ? `${u[0]}` : u.length === 2 ? `${u[0]} or ${u[1]}` : `${u[0]} to ${u[u.length - 1]}`; };
export const cpuText = (m) => `${span(m.processors.map((p) => p[0]))} cores, ${span(m.processors.map((p) => p[1]))} threads`;
export function memoryText(m) {
  const [base, max] = m.memory;
  const least = base < 1 ? '512 MB' : `${base}`;
  const top = `${max} GB${m.apple ? ` (Apple says ${m.apple})` : ''}`;
  if (base === max) return top;
  return `${least} / ${top}`;
}

// The floor: 'yes', or what it lacks.
export function floorOf(m) {
  const cpu = Math.max(...m.processors.map((p) => p[1])) < FLOOR.threads;
  const memory = m.memory[1] < FLOOR.memory;
  return cpu && memory ? 'both' : cpu ? 'processor' : memory ? 'memory' : 'yes';
}

const NUMBER = ['', 'one', 'two', 'three', 'four'];
export const isT2 = (t) => /\*\*T2\*\*/.test(t.chip);
// 'planned' | 'hand' | 'package' | 'ready': the one that asks for the most.
export const statusOf = (t) => (isT2(t) ? 'planned' : /\*\*by hand\*\*/.test(t.wifi) ? 'hand' : t.packages.length ? 'package' : 'ready');
const packageNames = (t) => t.packages.map((p) => p.replace(/, and Apple's file$/, '').replace('Broadcom Wi-Fi', 'Wi-Fi').replace('sound, 12-inch', 'sound'));
export function statusText(t) {
  const s = statusOf(t), n = t.packages.length;
  if (s === 'planned') return '**Planned (T2).** Not usable yet';
  const pk = n ? `Needs ${NUMBER[n]} extra package${n > 1 ? 's' : ''}: ${packageNames(t).join(', ')}` : '';
  if (s === 'hand') return `Needs steps by hand: Wi-Fi${pk ? `. ${pk}` : ''}`;
  return pk || 'Ready to try';
}

// Who tried it, each issue with its link ('' when nobody).
const ISSUE = 'https://github.com/lordbasex/LordOS/issues/';
export const triedText = (t) => (/^Reported/.test(t.tried) ? `**${/works/.test(t.tried) ? 'Reported working' : 'Reported not to start'}** (${[...t.tried.matchAll(/#(\d+)/g)].map((m) => `[#${m[1]}](${ISSUE}${m[1]})`).join(', ')})` : '');

// The known problems, as MAC-INTEL.md has them and in whole sentences.
const PLAIN = {
  '`nouveau` left errors in public logs': 'its graphics driver left errors in logs published with other systems',
  'full picture, but not at 5K or 4K': 'the picture is complete, but not at 5K or 4K',
  'speakers stay off': 'the speakers stay off on purpose: use headphones',
  'some units get no sound': 'some owners report no sound, with other systems',
  '5 GHz Wi-Fi: not possible for us': 'Wi-Fi at 2.4 GHz only',
  Bluetooth: 'Bluetooth doesn\'t work',
  'Touch ID': 'Touch ID doesn\'t work',
};
const upper = (s) => (/^[a-z]/.test(s) ? s[0].toUpperCase() + s.slice(1) : s);
export function notes(m, t) {
  const out = [];
  if (triedText(t)) out.push(triedText(t));
  const slow = m.processors.filter((p) => p[1] < FLOOR.threads);
  if (slow.length && floorOf(m) === 'yes') out.push(`Only the ones with ${FLOOR.threads} threads or more reach the minimum`);
  if (m.memory[0] < FLOOR.memory && m.memory[1] >= FLOOR.memory) out.push(m.soldered ? 'Only the ones sold with 4 GB reach the minimum: the memory can\'t be changed' : 'Some came with less than 4 GB: add memory');
  if (/32-bit EFI/.test(t.chip)) out.push('[32-bit EFI](#2006-to-2008-32-bit-efi)');
  if (/\*\*T1\*\*/.test(t.chip)) out.push('[T1 chip](#2016-and-2017-with-a-touch-bar-t1-chip): don\'t erase the whole disk');
  if (!isT2(t)) for (const d of t.doubt.split(';').map((s) => s.trim()).filter(Boolean)) {
    if (/^Wi-Fi needs files|^Wi-Fi: LordOS offers no driver$/.test(d)) continue;      // the status says it
    out.push(upper(PLAIN[d] || d));
  }
  return out.join('. ').replace(/\.\. /g, '. ') || '—';
}

// ---- the blocks of MAC-SUPPORT.md ----

const newest = (tech) => (a, b) => { const [x, y] = [tech.get(a.id), tech.get(b.id)]; const v = (id) => id.match(/(\d+),(\d+)$/).slice(1).map(Number); const [p, q] = [v(a.id), v(b.id)]; return y.year - x.year || q[0] - p[0] || p[1] - q[1]; };
export function counts(models, tech) {
  const c = { all: models.length, floor: 0, now: 0, ready: 0, package: 0, hand: 0, planned: 0, processor: 0, memory: 0, both: 0, below: 0, works: 0, fails: 0, untried: 0 };
  for (const m of models) {
    const t = tech.get(m.id), f = floorOf(m);
    if (f === 'yes') { c.floor++; c[statusOf(t)]++; if (statusOf(t) !== 'planned') c.now++; } else { c.below++; c[f]++; }
    if (t.tried === 'No') c.untried++; else if (/works/.test(t.tried)) c.works++; else c.fails++;
  }
  return c;
}

export function blocks(models, tech) {
  const c = counts(models, tech), out = {};
  out.numbers = [`| Of the ${c.all} Intel Macs with a 64-bit processor | |`, '|---|---|', '| Tried by us on a real one | **0** |',
    `| Reported working by users | **${c.works}** |`, `| Reported not to start | **${c.fails}** |`, `| Not tried by anybody that we know | **${c.untried}** |`].join('\n');
  out.floor = ['| | Models |', '|---|---|', `| Reach the minimum, and can be tried with the next version | **${c.now}** |`, `| Reach the minimum, but have a T2 chip: planned, not usable yet | **${c.planned}** |`,
    `| [Below the minimum](#below-the-minimum) | **${c.below}** |`, `| All | **${c.all}** |`].join('\n');
  for (const f of FAMILIES) {
    const own = models.filter((m) => familyOf(m.id) === f && floorOf(m) === 'yes').sort(newest(tech));
    out[f] = ['| Mac | Identifier | Cores and threads | Memory: came with / takes | Status | Good to know |', '|---|---|---|---|---|---|',
      ...own.map((m) => { const t = tech.get(m.id); return `| ${m.name} | \`${m.id}\` | ${cpuText(m)} | ${memoryText(m)} | ${statusText(t)} | ${notes(m, t)} |`; })].join('\n');
  }
  const why = { processor: 'Processor', both: 'Processor and memory', memory: 'Memory' };
  const low = models.filter((m) => floorOf(m) !== 'yes').sort((a, b) => FAMILIES.indexOf(familyOf(a.id)) - FAMILIES.indexOf(familyOf(b.id)) || newest(tech)(a, b));
  out.below = ['| Mac | Identifier | Cores and threads | Memory: came with / takes | What is short |', '|---|---|---|---|---|',
    ...low.map((m) => `| ${m.name} | \`${m.id}\` | ${cpuText(m)} | ${memoryText(m)} | ${why[floorOf(m)]}${triedText(tech.get(m.id)) && `. ${triedText(tech.get(m.id))}`} |`)].join('\n');
  return out;
}

export function fill(text, bs) {
  for (const [k, v] of Object.entries(bs)) {
    const a = `<!-- ${k}: written by tools/mac-models.mjs -->`, z = `<!-- end of ${k} -->`;
    const i = text.indexOf(a), j = text.indexOf(z);
    if (i < 0 || j < i) throw new Error(`docs/MAC-SUPPORT.md has no block "${k}"`);
    text = `${text.slice(0, i + a.length)}\n${v}\n${text.slice(j)}`;
  }
  return text;
}

// The "Chip" cell: what is written by hand, then the cores and threads, then the marks in bold.
export function fillTech(text, models) {
  const by = new Map(models.map((m) => [m.id, m]));
  return text.split('\n').map((line) => {
    const r = ROW.exec(line);
    if (!r || !by.has(r[2])) return line;
    const m = by.get(r[2]), cells = line.split('|');
    const parts = cells[2].trim().split('; ').filter((p) => !/^\d.* threads$/.test(p) && p !== '**below the minimum**');
    const at = parts.findIndex((p) => p.startsWith('**'));
    parts.splice(at < 0 ? parts.length : at, 0, cpuText(m), ...(floorOf(m) === 'yes' ? [] : ['**below the minimum**']));
    cells[2] = ` ${parts.join('; ')} `;
    return cells.join('|');
  }).join('\n');
}

export function build() {
  const models = readModels();
  const old = { tech: fs.readFileSync(TECH, 'utf8'), support: fs.readFileSync(SUPPORT, 'utf8') };
  const techText = fillTech(old.tech, models);
  const rows = techRows(techText);
  const tech = new Map(rows.map((t) => [t.id, t]));
  const lost = models.filter((m) => !tech.has(m.id)).map((m) => m.id);
  if (lost.length) throw new Error(`in models.json and not in MAC-INTEL.md: ${lost.join(' ')}`);
  return { models, rows, tech, old, techText, supportText: fill(old.support, blocks(models, tech)), counts: counts(models, tech) };
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const b = build();
  const stale = [[TECH, b.old.tech, b.techText], [SUPPORT, b.old.support, b.supportText]].filter(([, a, z]) => a !== z);
  if (process.argv.includes('--check')) {
    for (const [f] of stale) console.log(`${path.relative(root, f)} is out of date: run node tools/mac-models.mjs`);
    process.exit(stale.length ? 1 : 0);
  }
  for (const [f, , z] of stale) { fs.writeFileSync(f, z); console.log(`wrote ${path.relative(root, f)}`); }
  console.log(JSON.stringify(b.counts));
}
