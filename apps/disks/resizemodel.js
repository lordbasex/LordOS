// resizemodel.js — Disks' resize logic with no UI (0.8.10, docs/SYSTEM.md "Disks"; node tests in
// server/tests/disks_resize_test.mjs):
//
//   layout(disk)                 the disk's partitions and its free regions where they really are, by start
//   parseSize(text, unit)        "120", "120,5 GB", "500 MiB" → bytes (units as Disks shows them: 1 GB = 1024 MB)
//   sizeText(bytes)              → the text the size field shows ("120.5" in GB, or "750 MB")
//   fitSize(bytes, probe)        the size the root side will accept: 1 MiB aligned, inside [min, max], or a reason
//   parseProbe(text)             disk-resize-probe's answer → a plain object the dialog reads
//   refusalOf(probe|error)       the refusal code to explain, or ''
//   queue: add(q, op) undo(q) clear() apply(disk, q)   the pending list and the layout it leads to
//   parseLog(line)               a LOG line of disk-resize → { kind: 'cmd'|'exit'|'write'|'backup'|'progress'|'text', ... }
//   report(entries, meta)        the command log as a text file to save in the home folder
//   firstDisk(list)              the disk Disks selects on open: a USB drive with something in it, else the first internal
//                                disk; never an empty drive (a DVD drive without a disc)
//
// Nothing here touches a disk: the root side (disk-resize-probe, disk-resize) validates every number again and decides.

export const MIB = 1048576;
const GPT_TAIL = 33 * 512;          // the backup GPT's entries and header at the end of the disk
const UNITS = { b: 1, k: 1024, kb: 1024, kib: 1024, m: MIB, mb: MIB, mib: MIB, g: MIB * 1024, gb: MIB * 1024, gib: MIB * 1024,
  t: MIB * MIB, tb: MIB * MIB, tib: MIB * MIB };

export const alignDown = (n) => Math.floor(n / MIB) * MIB;
export const alignUp = (n) => Math.ceil(n / MIB) * MIB;

// The disk as a row of pieces in disk order: { kind: 'part', part, start, size } and { kind: 'free', start, size } for
// every gap of at least 1 MiB (before the first partition, between two, after the last), not one gap at the end.
export function layout(disk) {
  if (!disk) return [];
  const total = Number(disk.size) || 0;
  const parts = (disk.partitions || []).map((p) => ({ part: p, start: Number(p.start) || 0, size: Number(p.size) || 0 }));
  // a partition without a start (old kernels, a made-up list) goes after the one before it
  let at = MIB;
  for (const p of parts) { if (!(p.start > 0)) p.start = at; at = p.start + p.size; }
  parts.sort((a, b) => a.start - b.start);
  const first = MIB;
  const end = disk.table === 'gpt' ? total - GPT_TAIL : total;
  const out = [];
  let cur = first;
  const gap = (from, to) => {
    const s = alignUp(from), e = alignDown(to);
    if (e - s >= MIB) out.push({ kind: 'free', start: s, size: e - s });
  };
  for (const p of parts) {
    gap(cur, p.start);
    out.push({ kind: 'part', part: p.part, start: p.start, size: p.size });
    cur = Math.max(cur, p.start + p.size);
  }
  if (parts.length) gap(cur, end);
  return out;
}

// The free bytes of a layout (the legend's "Unallocated" is their sum).
export const freeBytes = (pieces) => pieces.filter((x) => x.kind === 'free').reduce((a, x) => a + x.size, 0);

// The space right after a partition (where a grow takes it from and a shrink gives it to).
export function freeAfter(disk, name) {
  const pieces = layout(disk);
  const i = pieces.findIndex((x) => x.kind === 'part' && x.part.name === name);
  return i >= 0 && pieces[i + 1] && pieces[i + 1].kind === 'free' ? pieces[i + 1].size : 0;
}

// A size typed by the person. Decimal comma or point; thousands separators are dropped when both appear (the last one
// is the decimal mark). No unit: `unit` ('GB' by default). null when it is not a size.
export function parseSize(text, unit = 'GB') {
  if (text == null) return null;
  let s = String(text).trim().replace(/[\s  ]/g, '');
  if (!s) return null;
  // Arabic-Indic and Persian digits, and the Arabic decimal separator
  s = s.replace(/[٠-٩]/g, (d) => String(d.charCodeAt(0) - 0x660)).replace(/[۰-۹]/g, (d) => String(d.charCodeAt(0) - 0x6f0))
    .replace(/٫/g, '.').replace(/٬/g, '');
  const m = /^([0-9.,]+)([a-zA-Z]*)$/.exec(s);
  if (!m) return null;
  let num = m[1];
  const u = (m[2] || unit).toLowerCase();
  if (!(u in UNITS)) return null;
  const lastDot = num.lastIndexOf('.'), lastComma = num.lastIndexOf(',');
  if (lastDot >= 0 && lastComma >= 0) {
    const dec = Math.max(lastDot, lastComma);
    num = num.slice(0, dec).replace(/[.,]/g, '') + '.' + num.slice(dec + 1);
  } else num = num.replace(',', '.');
  if ((num.match(/\./g) || []).length > 1 || !/\d/.test(num)) return null;
  const v = Number(num);
  if (!Number.isFinite(v) || v < 0) return null;
  return Math.round(v * UNITS[u]);
}

// What the size field shows for a number of bytes: GB with up to two decimals, or MB under 1 GB. `dec` the decimal mark.
export function sizeText(bytes, dec = '.') {
  if (!(bytes >= 0)) return '';
  if (bytes < 1024 * MIB) return `${Math.round(bytes / MIB)} MB`;
  const g = Math.round((bytes / (1024 * MIB)) * 100) / 100;
  return String(g).replace('.', dec);
}

// The bytes the size field stands for. The field shows a rounded number (126.66 for a 126.664 GiB partition): while it
// still shows exactly what sizeText() wrote for one of `exact` (the current size, a queued size), that size is meant,
// not the rounded number, so the dialog opens on "the size it already has" and never on a 1 MiB change nobody asked for.
export function fieldBytes(text, exact = [], dec = '.') {
  for (const b of exact) if (b > 0 && String(text).trim() === sizeText(b, dec)) return b;
  return parseSize(text, 'GB');
}

// The size the root side will take (docs: /var/tmp api.md §2): the partition's END on the probe's alignment (1 MiB)
// unless it is the maximum, inside [min, max]. { bytes, why } where why is '' or 'tooSmall' / 'tooLarge' / 'same' /
// 'noShrink' / 'noGrow' / 'bad' (and bytes the nearest allowed size, for the field to offer).
export function fitSize(bytes, probe) {
  if (!probe || !(probe.max > 0)) return { bytes: 0, why: 'bad' };
  if (bytes == null || !Number.isFinite(bytes)) return { bytes: probe.size, why: 'bad' };
  const al = probe.align > 0 ? probe.align : MIB, start = probe.start || 0;
  let a = bytes >= probe.max ? bytes : Math.floor((start + bytes) / al) * al - start;
  if (a < probe.min) return { bytes: probe.min, why: 'tooSmall' };
  if (a > probe.max) return { bytes: probe.max, why: 'tooLarge' };
  if (Math.abs(a - probe.size) < al) return { bytes: probe.size, why: 'same' };
  if (a < probe.size && probe.canShrink === false) return { bytes: probe.size, why: 'noShrink' };
  if (a > probe.size && probe.canGrow === false) return { bytes: probe.size, why: 'noGrow' };
  return { bytes: a, why: '' };
}

const num = (v) => (v == null || v === '' ? null : Number.isFinite(Number(v)) ? Number(v) : null);

// disk-resize-probe's OK text (JSON). The root side computed every number; the app only shows them.
export function parseProbe(text) {
  let j;
  try { j = typeof text === 'string' ? JSON.parse(text) : text; } catch (e) { return null; }
  if (!j || typeof j !== 'object') return null;
  const p = {
    part: String(j.part || ''), disk: String(j.disk || ''), fs: String(j.fs || ''), table: String(j.table || ''),
    start: num(j.start) || 0, size: num(j.size) || 0, used: num(j.used) != null && num(j.used) >= 0 ? num(j.used) : null,
    min: num(j.min) || 0, max: num(j.max) || 0, align: num(j.align) > 0 ? num(j.align) : MIB,
    canShrink: j.canShrink !== false, canGrow: j.canGrow !== false, tag: String(j.tag || ''),
    refuse: String(j.refuse || ''), refuseParams: j.refuseParams && typeof j.refuseParams === 'object' ? j.refuseParams : {},
    warn: Array.isArray(j.warn) ? j.warn.map(String) : [],
    power: j.power && typeof j.power === 'object' ? { battery: !!j.power.battery, pct: num(j.power.pct) ?? -1 } : { battery: false, pct: -1 },
    program: String(j.program || ''),
  };
  // a range that can't be right is a refusal, never a slider from 0 to something
  // (a probe that can neither shrink nor grow has min = max = size: its refusal, if any, says why)
  if (!p.refuse && !(p.max >= p.min && p.max > 0 && p.min > 0)) p.refuse = BAD_PROBE;
  return p;
}

// A probe answer Disks can't read: its own sentence (disks.json), never a slider from 0 to something.
export const BAD_PROBE = 'disks.resize.badProbe';

// The refusals and failures the dialog explains with a paragraph of what to do (disks.json resize.help.<name>), besides
// the root side's own sentence (errors.json, agent R's codes in api.md).
export const HELP = Object.freeze({
  'disk.resize.bitlocker': 'bitlocker', 'disk.resize.hibernated': 'hibernated', 'disk.resize.ntfsDirty': 'dirty',
  'disk.resize.ntfsUnchecked': 'uncheckable', 'disk.resize.notGpt': 'mbr', 'disk.resize.hybridMbr': 'hybrid',
  'disk.resize.battery': 'battery', 'disk.systemDisk': 'system', 'disk.alreadyMounted': 'mounted', 'disk.partInUse': 'inUse',
  'disk.resize.reservedEntry': 'reserved', 'disk.resize.fsUnsupported': 'fsUnsupported', 'disk.resize.multiDevice': 'multiDevice',
  'disk.resize.extNeedsFsck': 'fsckNeeded', 'disk.resize.diskChanged': 'changed', 'disk.resize.tableDamaged': 'tableDamaged',
  'disk.resize.restoreFailed': 'restoreFailed', 'disk.resize.tableWriteFailed': 'tableRestored', 'disk.resize.kernelFailed': 'tableRestored',
  'disk.resize.fsFailed': 'fsFailed', 'disk.resize.fsNotShrunk': 'fsFailed', 'disk.resize.minUnknown': 'minUnknown',
});
export const EXPLAINED = [...new Set(Object.values(HELP))];
export function refusalOf(x) {
  if (!x) return '';
  if (typeof x === 'string') return x;
  if (x.refuse) return x.refuse;
  if (x.code) return x.code;
  return '';
}
export const helpKey = (code) => (HELP[code] ? `disks.resize.help.${HELP[code]}` : '');

// What Disks can tell before asking root, from the list alone (the dialog then explains instead of probing): the
// running system's disk, a mounted or held partition, a reserved one, an MBR disk, BitLocker by udev. Root decides
// anyway. { code, params } or null.
export function localRefusal(disk, part) {
  if (!disk || !part) return { code: BAD_PROBE, params: {} };
  if (disk.system) return { code: 'disk.systemDisk', params: { name: disk.name } };
  if (disk.table && disk.table !== 'gpt') return { code: 'disk.resize.notGpt', params: {} };
  if (part.mountpoint) return { code: 'disk.alreadyMounted', params: { name: part.name } };
  if (part.inuse) return { code: 'disk.partInUse', params: { name: part.name } };
  if (part.reserved) return { code: 'disk.resize.reservedEntry', params: {} };
  if (/^bitlocker$/i.test(part.fstype || '')) return { code: 'disk.resize.bitlocker', params: { win: 'Windows' } };   // the catalogs name the system through {win} (api.md)
  return null;
}

// ---- the queue: { ops: [{ part, disk, from, to, fs, tag, probe }] } ----
// A second resize of the same partition replaces the first (one change per partition in a run), so Undo goes back to
// what the list showed before that step.
export function add(q, op) {
  const ops = (q && q.ops) || [];
  const i = ops.findIndex((o) => o.part === op.part);
  if (i >= 0) {
    const first = ops[i];
    const merged = { ...op, from: first.from, replaced: first };
    if (merged.to === merged.from) return { ops: ops.filter((_, k) => k !== i) };
    return { ops: [...ops.slice(0, i), ...ops.slice(i + 1), merged] };
  }
  if (op.to === op.from) return { ops };
  return { ops: [...ops, op] };
}
export function undo(q) {
  const ops = (q && q.ops) || [];
  if (!ops.length) return { ops };
  const last = ops[ops.length - 1];
  const rest = ops.slice(0, -1);
  return { ops: last.replaced ? [...rest, last.replaced] : rest };
}
export const clear = () => ({ ops: [] });
export const pending = (q, name) => ((q && q.ops) || []).find((o) => o.part === name) || null;
export const kindOf = (op) => (op.to < op.from ? 'shrink' : 'grow');

// The disk as it will be after the queue: each resized partition keeps its start and takes its new size.
export function apply(disk, q) {
  if (!disk) return disk;
  const ops = (q && q.ops) || [];
  return { ...disk, partitions: (disk.partitions || []).map((p) => {
    const o = ops.find((x) => x.part === p.name && x.disk === disk.name);
    return o ? { ...p, size: o.to, pending: kindOf(o), used: null, avail: null, fssize: null } : p;
  }) };
}

// Ops of other disks wait: a run is one disk at a time (one job file per disk on the root side).
export const opsFor = (q, diskName) => ((q && q.ops) || []).filter((o) => o.disk === diskName);

// The argument of disk-resize: part, new size in bytes, the probe's table tag, and "dry" for a dry run.
export const resizeArg = (op, dry) => [op.part, String(op.to), op.tag, dry ? 'dry' : 'apply'].join('\n');

// One LOG line of disk-resize.
export function parseLog(line) {
  const s = String(line || '');
  let m;
  if ((m = /^cmd (.+)$/.exec(s))) return { kind: 'cmd', text: m[1] };
  if ((m = /^out ?(.*)$/.exec(s))) return { kind: 'out', text: m[1] };
  if ((m = /^exit (-?\d+)$/.exec(s))) return { kind: 'exit', code: Number(m[1]) };
  // the table backup: a suggested file name (gpt-<disk>-<date>.backup, nothing else accepted) and its bytes in base64
  if ((m = /^backup (\S+) ([A-Za-z0-9+/=]+)$/.exec(s))) return /^gpt-[a-z0-9]{1,31}-[0-9-]{8,20}\.backup$/.test(m[1]) ? { kind: 'backup', name: m[1], b64: m[2] } : { kind: 'text', text: s };
  if (/^disk\.[A-Za-z.]+( |$)/.test(s)) return { kind: 'status', text: s };
  if ((m = /^write (\{.*\})$/.exec(s))) { try { return { kind: 'write', w: JSON.parse(m[1]) }; } catch (e) { return { kind: 'text', text: s }; } }
  if (s.startsWith('progress ')) {
    const o = { kind: 'progress' };
    for (const kv of s.slice(9).split(' ')) { const [k, v] = kv.split('='); if (k && v != null) o[k] = k === 'phase' ? v : Number(v); }
    return o;
  }
  return { kind: 'text', text: s };
}

// disk-resize's OK text: JSON, or anything else kept as text.
export function parseDone(text) {
  try { const j = JSON.parse(text); if (j && typeof j === 'object') return { ...j }; } catch (e) { /* plain text */ }
  return { text: String(text || '') };
}

// After this run, should the person be told Windows may check the disk at its next start? (any NTFS changed)
export const windowsWillCheck = (ops, results) => ops.some((o, i) => o.fs === 'ntfs' && results[i] && results[i].ok);

// The log as a text file: a header (date, LordOS version, each operation), then every line as it came, with the
// time it came. `entries`: [{ at: ms, op: index, line }]; `meta`: { when, version, ops: [{ part, from, to, fs }], dry,
// status }. `fmt(n)` formats bytes.
export function report(entries, meta, fmt = (n) => `${n} B`) {
  const iso = (ms) => new Date(ms).toISOString().replace('T', ' ').replace(/\.\d+Z$/, ' UTC');
  const lines = [
    'LordOS Disks: resize report',
    `Date: ${iso(meta.when || Date.now())}`,
    meta.version ? `LordOS: ${meta.version}` : null,
    `Mode: ${meta.dry ? 'dry run (nothing written)' : 'apply'}`,
    `Result: ${meta.status || 'unknown'}`,
    '',
    'Operations:',
    ...(meta.ops || []).map((o, i) => `  ${i + 1}. ${o.part} (${o.fs || '?'}): ${fmt(o.from)} -> ${fmt(o.to)} [${o.from} -> ${o.to} bytes]`),
    '',
    'Log:',
    ...entries.map((e) => `[${iso(e.at)}] #${(e.op ?? 0) + 1} ${e.line}`),
    '',
  ];
  return lines.filter((l) => l !== null).join('\n');
}

// The report's file name in the home folder: disks-resize-YYYYMMDD-HHMMSS.txt (local time).
export function reportName(ms) {
  const d = new Date(ms);
  const p = (n) => String(n).padStart(2, '0');
  return `disks-resize-${d.getFullYear()}${p(d.getMonth() + 1)}${p(d.getDate())}-${p(d.getHours())}${p(d.getMinutes())}${p(d.getSeconds())}.txt`;
}

// base64 → bytes (the table backup in a LOG line), null when it isn't base64.
export function fromBase64(b64) {
  const A = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/';
  const s = String(b64 || '').replace(/=+$/, '');
  if (/[^A-Za-z0-9+/]/.test(s) || s.length % 4 === 1) return null;
  const out = new Uint8Array(Math.floor((s.length * 3) / 4));
  let bits = 0, acc = 0, j = 0;
  for (const ch of s) { acc = (acc << 6) | A.indexOf(ch); bits += 6; if (bits >= 8) { bits -= 8; out[j++] = (acc >> bits) & 255; } }
  return out;
}

// The disk selected when Disks opens (rc1 dual-boot test: an empty DVD drive was selected, size 0, before the hard disk).
// A removable drive with media first (a USB stick to write an image to), then the first internal disk that isn't an
// image file or an optical drive, then anything with a size, then the first in the list.
export function firstDisk(list) {
  const ds = Array.isArray(list) ? list : [];
  const real = (d) => d && Number(d.size) > 0 && d.transport !== 'optical';
  return ds.find((d) => real(d) && d.removable) || ds.find((d) => real(d) && d.transport !== 'loop') ||
    ds.find((d) => d && Number(d.size) > 0) || ds[0];
}
