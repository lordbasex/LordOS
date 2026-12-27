// disks_resize_test.mjs — apps/disks/resizemodel.js (0.8.10, Disks' resize): free space where it really is, the size
// field's parser, the size the root side will take, the probe's answer, the queue (add, replace, undo, clear) and the
// layout after it, the LOG lines, the report. Plain node: node server/tests/disks_resize_test.mjs
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import * as M from '../../apps/disks/resizemodel.js';

const root = fileURLToPath(new URL('../../', import.meta.url));
let pass = 0, fail = 0;
const yes = (name, v, extra) => { if (v) pass++; else { fail++; console.log(`FAIL ${name}${extra !== undefined ? ` (${JSON.stringify(extra)})` : ''}`); } };
const eq = (name, a, b) => yes(name, JSON.stringify(a) === JSON.stringify(b), { got: a, want: b });
const { MIB } = M;
const GIB = 1024 * MIB;

// ---- layout: gaps where they are ----
const win = { name: 'nvme0n1', size: 512 * GIB, table: 'gpt', partitions: [
  { name: 'nvme0n1p1', number: 1, start: MIB, size: 300 * MIB, fstype: 'vfat' },
  { name: 'nvme0n1p2', number: 2, start: 301 * MIB, size: 16 * MIB },
  { name: 'nvme0n1p3', number: 3, start: 317 * MIB, size: 200 * GIB, fstype: 'ntfs' },
  // 50 GiB hole between C: and recovery (a shrink made it)
  { name: 'nvme0n1p4', number: 4, start: 317 * MIB + 250 * GIB, size: 700 * MIB, fstype: 'ntfs' },
] };
const L = M.layout(win);
eq('layout: pieces in disk order', L.map((x) => (x.kind === 'part' ? x.part.name : 'free')), ['nvme0n1p1', 'nvme0n1p2', 'nvme0n1p3', 'free', 'nvme0n1p4', 'free']);
eq('layout: the hole between C: and recovery is 50 GiB, in place', L[3].size, 50 * GIB);
yes('layout: the hole starts where C: ends', L[3].start === 317 * MIB + 200 * GIB);
const tail = L[5];
yes('layout: the end gap leaves the backup GPT out', tail.start === 317 * MIB + 250 * GIB + 700 * MIB && tail.size < 512 * GIB - tail.start && tail.size % MIB === 0);
eq('layout: free total', M.freeBytes(L), 50 * GIB + tail.size);
eq('layout: free after C:', M.freeAfter(win, 'nvme0n1p3'), 50 * GIB);
eq('layout: nothing free after the ESP', M.freeAfter(win, 'nvme0n1p1'), 0);
// a gap at the front (a partition deleted at the start), sub-MiB alignment slop ignored
const front = { name: 'sdb', size: 64 * GIB, table: 'gpt', partitions: [{ name: 'sdb2', start: 10 * GIB, size: 20 * GIB }, { name: 'sdb3', start: 30 * GIB + 512 * 1024, size: 34 * GIB - 2 * MIB }] };
const F = M.layout(front);
eq('layout: a gap before the first partition', F.map((x) => x.kind), ['free', 'part', 'part']);
eq('layout: the front gap from 1 MiB', [F[0].start, F[0].size], [MIB, 10 * GIB - MIB]);
eq('layout: a 512 KiB slop is not free space', M.freeBytes(F), 10 * GIB - MIB);
// MBR: no backup table at the end
const dos = { name: 'sdc', size: 8 * GIB, table: 'dos', partitions: [{ name: 'sdc1', start: MIB, size: 4 * GIB }] };
eq('layout: MBR end gap to the last byte', M.layout(dos)[1].size, 8 * GIB - MIB - 4 * GIB);
// partitions listed out of order and without a start
eq('layout: sorted by start', M.layout({ size: 10 * GIB, table: 'gpt', partitions: [{ name: 'b', start: 5 * GIB, size: GIB }, { name: 'a', start: MIB, size: GIB }] }).filter((x) => x.kind === 'part').map((x) => x.part.name), ['a', 'b']);
yes('layout: no start → after the previous one', M.layout({ size: 10 * GIB, partitions: [{ name: 'a', size: GIB }, { name: 'b', size: GIB }] })[1].start === MIB + GIB);
eq('layout: an empty disk has no pieces', M.layout({ size: GIB, partitions: [] }), []);
eq('layout: nothing given', M.layout(null), []);
// fuzz: pieces never overlap, stay inside the disk, and part + free covers at most the disk
for (let k = 0; k < 2000; k++) {
  const size = (1 + Math.floor(Math.random() * 2000)) * GIB;
  let at = MIB * (1 + Math.floor(Math.random() * 4)), parts = [];
  for (let i = 0; i < 1 + Math.floor(Math.random() * 8) && at < size - GIB; i++) {
    const s = Math.min(size - at - MIB, MIB * (1 + Math.floor(Math.random() * 300000)));
    if (s <= 0) break;
    parts.push({ name: `p${i}`, start: at, size: s });
    at += s + (Math.random() < 0.5 ? 0 : MIB * Math.floor(Math.random() * 100000));
  }
  const pieces = M.layout({ size, table: 'gpt', partitions: parts.sort(() => Math.random() - 0.5) });
  let ok = true, cur = 0;
  for (const x of pieces) { if (x.start < cur || x.size <= 0) ok = false; cur = x.start + x.size; }
  if (cur > size) ok = false;
  if (pieces.filter((x) => x.kind === 'free').some((x) => x.size < MIB || x.start % MIB || x.size % MIB)) ok = false;
  if (!ok) { yes('layout fuzz', false, parts); break; }
  if (k === 1999) yes('layout fuzz: 2000 random disks, ordered, inside, aligned free', true);
}

// ---- parseSize ----
eq('parse: plain number is GB', M.parseSize('120'), 120 * GIB);
eq('parse: decimal comma', M.parseSize('120,5'), 120.5 * GIB);
eq('parse: decimal point with unit', M.parseSize('0.5 TB'), 512 * GIB);
eq('parse: MB', M.parseSize('750 MB'), 750 * MIB);
eq('parse: MiB', M.parseSize('750MiB'), 750 * MIB);
eq('parse: g shorthand', M.parseSize('2g'), 2 * GIB);
eq('parse: thousands and decimal', M.parseSize('1.024,5 MB'), Math.round(1024.5 * MIB));
eq('parse: thousands the other way', M.parseSize('1,024.5 MB'), Math.round(1024.5 * MIB));
eq('parse: Arabic-Indic digits', M.parseSize('١٢٠٫٥'), 120.5 * GIB);
eq('parse: Persian digits', M.parseSize('۱۲۰'), 120 * GIB);
eq('parse: no unit, MB default', M.parseSize('300', 'MB'), 300 * MIB);
for (const bad of ['', ' ', 'abc', '12 parsecs', '1.2.3', '-5', '5 GB GB', null, '٫']) yes(`parse: "${bad}" is not a size`, M.parseSize(bad) === null);

// ---- sizeText ----
eq('text: GB', M.sizeText(120.5 * GIB), '120.5');
eq('text: GB with comma', M.sizeText(120.5 * GIB, ','), '120,5');
eq('text: MB under 1 GB', M.sizeText(750 * MIB), '750 MB');
yes('text round-trips through the parser (±1 MiB×10)', [3 * GIB + 7 * MIB, 77 * GIB, 900 * MIB].every((b) => Math.abs(M.parseSize(M.sizeText(b)) - b) <= 10 * MIB));

// ---- fitSize ----
const probe = { start: MIB, size: 200 * GIB, min: 80 * GIB, max: 250 * GIB, align: MIB, canShrink: true, canGrow: true };
eq('fit: inside', M.fitSize(150 * GIB, probe), { bytes: 150 * GIB, why: '' });
{
  // the dialog opens on the exact current size (seen on Windows 11: 126.664 GiB showed "126.66" and a 1 MiB shrink)
  const win = { ...probe, start: 317 * 1024 * 1024, size: 129700 * 1024 * 1024, min: 13 * GIB, max: 129700 * 1024 * 1024, canGrow: false };
  const shown = M.sizeText(win.size);
  eq('field: the untouched default is the exact size', M.fieldBytes(shown, [win.size]), win.size);
  eq('field: so it fits as "same", never a 1 MiB change', M.fitSize(M.fieldBytes(shown, [win.size]), win).why, 'same');
  eq('field: a queued size shown untouched is that size', M.fieldBytes(M.sizeText(60 * GIB + 3 * 1024 * 1024), [win.size, 60 * GIB + 3 * 1024 * 1024]), 60 * GIB + 3 * 1024 * 1024);
  eq('field: anything typed is read as typed', M.fieldBytes('60', [win.size]), 60 * GIB);
  eq('field: a decimal comma for the shown text', M.fieldBytes(M.sizeText(win.size, ','), [win.size], ','), win.size);
}

eq('fit: aligned down to MiB', M.fitSize(150 * GIB + 12345, probe), { bytes: 150 * GIB, why: '' });
{
  // a start that is not on 1 MiB (an old Windows XP-style 63-sector start): the END is aligned, not the size
  const odd = { ...probe, start: 63 * 512 };
  const f = M.fitSize(150 * GIB, odd);
  yes('fit: the end lands on 1 MiB', f.why === '' && (odd.start + f.bytes) % MIB === 0 && f.bytes <= 150 * GIB && 150 * GIB - f.bytes < MIB, f);
  eq('fit: over the maximum is refused', M.fitSize(251 * GIB, { ...odd, max: 250 * GIB + 4096 }).why, 'tooLarge');
  eq('fit: max exactly', M.fitSize(250 * GIB + 4096, { ...odd, max: 250 * GIB + 4096 }), { bytes: 250 * GIB + 4096, why: '' });
}
eq('fit: under the minimum', M.fitSize(10 * GIB, probe), { bytes: 80 * GIB, why: 'tooSmall' });
eq('fit: over the maximum', M.fitSize(300 * GIB, probe), { bytes: 250 * GIB, why: 'tooLarge' });
eq('fit: the same size', M.fitSize(200 * GIB + 5, probe).why, 'same');
eq('fit: xfs can\'t shrink', M.fitSize(150 * GIB, { ...probe, canShrink: false }).why, 'noShrink');
eq('fit: a size that is not one', M.fitSize(null, probe).why, 'bad');
eq('fit: no probe', M.fitSize(5, null).why, 'bad');

// ---- parseProbe ----
const pj = { part: 'sda3', disk: 'sda', num: 3, fs: 'ntfs', table: 'gpt', lsec: 512, start: MIB, size: 100 * GIB, used: 30 * GIB, min: 36 * GIB, max: 120 * GIB, align: MIB,
  tag: 'abc-1a2b', refuse: '', refuseParams: {}, warn: ['disk.resize.plugIn'], power: { battery: true, pct: 72 }, program: '/usr/sbin/ntfsresize' };
const pp = M.parseProbe(JSON.stringify(pj));
yes('probe: read', pp && pp.part === 'sda3' && pp.min === 36 * GIB && pp.max === 120 * GIB && pp.tag === 'abc-1a2b' && pp.warn[0] === 'disk.resize.plugIn' && pp.canShrink && pp.align === MIB && pp.power.pct === 72 && pp.program === '/usr/sbin/ntfsresize');
eq('probe: used -1 is unknown', M.parseProbe({ ...pj, used: -1 }).used, null);
eq('probe: refuseParams pass through', M.parseProbe({ ...pj, refuse: 'disk.resize.fsUnsupported', refuseParams: { fs: 'exfat' } }).refuseParams, { fs: 'exfat' });
eq('probe: used null stays null', M.parseProbe({ ...pj, used: null }).used, null);
eq('probe: a refusal passes through', M.parseProbe({ ...pj, refuse: 'disk.resize.bitlocker' }).refuse, 'disk.resize.bitlocker');
eq('probe: a range that can\'t be right is a refusal', M.parseProbe({ ...pj, min: 0 }).refuse, M.BAD_PROBE);
eq('probe: max under min is a refusal', M.parseProbe({ ...pj, max: GIB }).refuse, M.BAD_PROBE);
eq('probe: not JSON', M.parseProbe('nope'), null);
eq('probe: xfs', M.parseProbe({ ...pj, canShrink: false }).canShrink, false);

// ---- refusals and their help ----
for (const [c, h] of [['disk.resize.bitlocker', 'bitlocker'], ['disk.resize.hibernated', 'hibernated'], ['disk.resize.ntfsDirty', 'dirty'], ['disk.resize.notGpt', 'mbr'],
  ['disk.resize.battery', 'battery'], ['disk.systemDisk', 'system'], ['disk.resize.diskChanged', 'changed'], ['disk.resize.restoreFailed', 'restoreFailed']]) eq(`help for ${c}`, M.helpKey(c), `disks.resize.help.${h}`);
eq('no help for an unexplained code', M.helpKey('disk.resize.tooSmall'), '');
eq('no help for another namespace', M.helpKey('net.bitlocker'), '');
const disk = { name: 'sda', table: 'gpt', partitions: [] };
eq('local: the system disk', M.localRefusal({ ...disk, system: true }, { name: 'sda2' }), { code: 'disk.systemDisk', params: { name: 'sda' } });
eq('local: MBR', M.localRefusal({ ...disk, table: 'dos' }, { name: 'sda1' }).code, 'disk.resize.notGpt');
eq('local: mounted', M.localRefusal(disk, { name: 'sda1', mountpoint: '/media/x' }), { code: 'disk.alreadyMounted', params: { name: 'sda1' } });
eq('local: held', M.localRefusal(disk, { name: 'sda1', inuse: true }).code, 'disk.partInUse');
eq('local: reserved', M.localRefusal(disk, { name: 'sda1', reserved: true }).code, 'disk.resize.reservedEntry');
eq('local: BitLocker by udev', M.localRefusal(disk, { name: 'sda1', fstype: 'BitLocker' }).code, 'disk.resize.bitlocker');
eq('local: BitLocker names the system through {win}', M.localRefusal(disk, { name: 'sda1', fstype: 'BitLocker' }).params.win, 'Windows');
eq('local: a free data partition asks root', M.localRefusal(disk, { name: 'sda1', fstype: 'ntfs' }), null);
eq('local: GPT unknown table type is not MBR', M.localRefusal({ ...disk, table: '' }, { name: 'sda1' }), null);

// ---- the queue ----
const op = (part, from, to, extra) => ({ part, disk: part.replace(/p?\d+$/, ''), from, to, fs: 'ntfs', tag: `t-${part}`, ...extra });
let q = { ops: [] };
q = M.add(q, op('sda3', 100, 60));
q = M.add(q, op('sda5', 50, 70, { fs: 'ext4' }));
eq('queue: two', q.ops.map((o) => o.part), ['sda3', 'sda5']);
q = M.add(q, op('sda3', 100, 40));
eq('queue: a second resize of sda3 replaces the first and goes last', q.ops.map((o) => `${o.part}:${o.from}->${o.to}`), ['sda5:50->70', 'sda3:100->40']);
eq('queue: undo brings the first one back', M.undo(q).ops.map((o) => `${o.part}:${o.to}`), ['sda5:70', 'sda3:60']);
eq('queue: back to the same size drops it', M.add(q, op('sda3', 100, 100)).ops.map((o) => o.part), ['sda5']);
eq('queue: a no-op is never added', M.add({ ops: [] }, op('sdb1', 5, 5)).ops, []);
eq('queue: undo twice', M.undo(M.undo(q)).ops.map((o) => o.part), ['sda5']);
eq('queue: undo of empty', M.undo({ ops: [] }).ops, []);
eq('queue: clear', M.clear().ops, []);
eq('queue: kind', [M.kindOf(op('a1', 10, 5)), M.kindOf(op('a1', 5, 10))], ['shrink', 'grow']);
eq('queue: per disk', M.opsFor({ ops: [op('sda1', 2, 1), op('sdb1', 2, 1)] }, 'sdb').map((o) => o.part), ['sdb1']);
const after = M.apply(win, { ops: [{ part: 'nvme0n1p3', disk: 'nvme0n1', from: 200 * GIB, to: 120 * GIB, fs: 'ntfs' }] });
eq('apply: the new size, the start kept', [after.partitions[2].size, after.partitions[2].start, after.partitions[2].pending], [120 * GIB, 317 * MIB, 'shrink']);
eq('apply: the freed space shows right after C:', M.freeAfter(after, 'nvme0n1p3'), 130 * GIB);
yes('apply: the original disk untouched', win.partitions[2].size === 200 * GIB);
eq('apply: another disk\'s op changes nothing', M.apply(win, { ops: [{ part: 'nvme0n1p3', disk: 'sda', to: 1 }] }).partitions[2].size, 200 * GIB);
eq('arg: real', M.resizeArg(op('sda3', 100, 60), false), 'sda3\n60\nt-sda3\napply');
eq('arg: dry', M.resizeArg(op('sda3', 100, 60), true), 'sda3\n60\nt-sda3\ndry');

// ---- LOG lines ----
eq('log: cmd', M.parseLog("cmd /usr/sbin/ntfsresize --no-action -s 64424509440 /proc/self/fd/3"), { kind: 'cmd', text: '/usr/sbin/ntfsresize --no-action -s 64424509440 /proc/self/fd/3' });
eq('log: exit', M.parseLog('exit 1'), { kind: 'exit', code: 1 });
eq('log: backup', M.parseLog('backup gpt-sda-20261206-010203.backup RUZJIFBBUlQ='), { kind: 'backup', name: 'gpt-sda-20261206-010203.backup', b64: 'RUZJIFBBUlQ=' });
eq('log: a backup with a path for a name is only text', M.parseLog('backup ../../.bashrc RUZJIFBBUlQ=').kind, 'text');
eq('log: a backup to another folder is only text', M.parseLog('backup .config/autostart/x.desktop RUZJ').kind, 'text');
eq('log: out', M.parseLog('out Checking filesystem consistency ...'), { kind: 'out', text: 'Checking filesystem consistency ...' });
eq('log: a status code line', M.parseLog('disk.resize.shrinkingFs').kind, 'status');
eq('log: progress with the phase only', M.parseLog('progress phase=table'), { kind: 'progress', phase: 'table' });
eq('base64', [...M.fromBase64('RUZJIFBBUlQ=')].map((c) => String.fromCharCode(c)).join(''), 'EFI PART');
eq('base64: 2 bytes', [...M.fromBase64('AAE=')], [0, 1]);
eq('base64: not base64', M.fromBase64('ab$c'), null);
eq('log: write', M.parseLog('write {"op":"gpt","entry":3,"copy":"primary","field":"endLBA","from":10,"to":5}').w.entry, 3);
eq('log: a broken write is text', M.parseLog('write {nope}').kind, 'text');
eq('log: the table write a dry run lists (root side rz_table_writes)', M.parseLog('write {"op":"gpt","entry":3,"copy":"backup","from":265289727,"to":126163967,"entriesLba":268435423,"headerLba":268435455}').w, { op: 'gpt', entry: 3, copy: 'backup', from: 265289727, to: 126163967, entriesLba: 268435423, headerLba: 268435455 });
eq('log: progress', M.parseLog('progress phase=fs done=5 total=10'), { kind: 'progress', phase: 'fs', done: 5, total: 10 });
eq('log: anything else', M.parseLog('ntfsresize v2022.10.3'), { kind: 'text', text: 'ntfsresize v2022.10.3' });
eq('done: JSON', M.parseDone('{"part":"sda3","size":5,"dry":false}'), { part: 'sda3', size: 5, dry: false });
eq('done: text', M.parseDone('ok').text, 'ok');
yes('windows check after an NTFS op that worked', M.windowsWillCheck([op('sda3', 2, 1)], [{ ok: true }]) && !M.windowsWillCheck([op('sda3', 2, 1)], [{ ok: false }]) && !M.windowsWillCheck([op('sda5', 2, 1, { fs: 'ext4' })], [{ ok: true }]));

// ---- report ----
const rep = M.report([{ at: Date.UTC(2026, 11, 6, 1, 2, 3), op: 0, line: 'cmd /usr/sbin/ntfsresize -s 1 /proc/self/fd/3' }, { at: Date.UTC(2026, 11, 6, 1, 2, 4), op: 0, line: 'exit 0' }],
  { when: Date.UTC(2026, 11, 6, 1, 2, 0), version: '0.8.10', dry: false, status: 'ok', ops: [op('sda3', 200 * GIB, 120 * GIB)] }, (n) => `${n / GIB} G`);
yes('report: header', rep.startsWith('LordOS Disks: resize report\nDate: 2026-12-06 01:02:00 UTC\nLordOS: 0.8.10\nMode: apply\nResult: ok'));
yes('report: the operation with exact bytes', rep.includes(`1. sda3 (ntfs): 200 G -> 120 G [${200 * GIB} -> ${120 * GIB} bytes]`));
yes('report: every line with its time', rep.includes('[2026-12-06 01:02:03 UTC] #1 cmd /usr/sbin/ntfsresize') && rep.includes('[2026-12-06 01:02:04 UTC] #1 exit 0'));
yes('report: dry run says nothing was written', M.report([], { dry: true, ops: [] }).includes('dry run (nothing written)'));
yes('report name', /^disks-resize-\d{8}-\d{6}\.txt$/.test(M.reportName(Date.now())));

// ---- the app uses it, and Hands can't press Apply ----
const rz = readFileSync(`${root}apps/disks/resize.jsx`, 'utf8'), ix = readFileSync(`${root}apps/disks/index.jsx`, 'utf8');
yes('app: Apply in the pending list is final', /<Button small primary final label=\{tr\('disks\.queue\.apply'\)\}/.test(rz));
yes('app: Apply after the dry run is final', /<Button primary final destructive label=\{tr\('disks\.apply\.go'\)\}/.test(rz));
yes('app: the confirmation is destructive, person-only and final', /<ConfirmDialog destructive handsDeny final /.test(rz));
yes('app: the real run only after the confirmation', /onOk=\{run\}/.test(rz) && (rz.match(/resizeArg\(op, false\)/g) || []).length === 1);
yes('app: the dry run first', /resizeArg\(ops\[i\], true\)/.test(rz));
yes('app: the bar draws layout()', /const pieces = layout\(disk\)/.test(ix));
yes('app: the backup is saved under its checked name in the home folder', /await write\(`\$\{fs\.home\(\)\}\/\$\{b\.name\}`/.test(rz));
// every disks.resize / disks.queue / disks.apply key the app uses is in en
const en = JSON.parse(readFileSync(`${root}assets/locales/en/disks.json`, 'utf8'));
const errs = JSON.parse(readFileSync(`${root}assets/locales/en/errors.json`, 'utf8'));
const used = new Set([...(rz + ix).matchAll(/tr\('disks\.([a-zA-Z.]+)'/g)].map((m) => m[1]));
for (const k of used) yes(`en has disks.${k}`, k in en);
for (const why of ['tooSmall', 'tooLarge', 'same', 'noShrink', 'noGrow', 'bad']) yes(`en has disks.resize.why.${why}`, `resize.why.${why}` in en);
for (const ph of ['fs', 'table', 'kernel', 'check', 'backup', 'other']) yes(`en has disks.apply.phase.${ph}`, `apply.phase.${ph}` in en);
for (const name of M.EXPLAINED) yes(`en has the help for ${name}`, `resize.help.${name}` in en);
yes('en has the badProbe sentence', 'resize.badProbe' in en);
// every language has every disks.resize/queue/apply/log key (tools/i18n-check.mjs checks the rest)
const { readdirSync } = await import('node:fs');
const mine = Object.keys(en).filter((k) => /^(resize|queue|apply|log)\./.test(k) || k === 'pendingSize');
for (const lang of readdirSync(`${root}assets/locales`)) {
  let j = {};
  try { j = JSON.parse(readFileSync(`${root}assets/locales/${lang}/disks.json`, 'utf8')); } catch (e) { /* missing */ }
  const miss = mine.filter((k) => !(k in j) || !String(j[k]).trim());
  yes(`${lang}: every resize text`, !miss.length, miss.slice(0, 5));
  const ph = (v) => [...String(v).matchAll(/\{(\w+)\}/g)].map((m) => m[1]).sort().join();
  const badPh = mine.filter((k) => k in j && ph(j[k]) !== ph(en[k]));
  yes(`${lang}: the same {placeholders}`, !badPh.length, badPh.slice(0, 5));
}

// the disk selected on open (rc1 dual-boot test: an empty DVD drive came first)
{
  const dvd = { name: 'sr0', size: 0, removable: true, transport: 'optical' };
  const dvd2 = { name: 'sr1', size: 0, removable: true, transport: 'optical' };
  const sda = { name: 'sda', size: 137438953472, removable: false, transport: 'sata' };
  const usb = { name: 'sdb', size: 16e9, removable: true, transport: 'usb' };
  const emptyCard = { name: 'mmcblk0', size: 0, removable: true, transport: 'mmc' };
  const loop = { name: 'loop0', size: 1e9, removable: false, transport: 'loop' };
  const disc = { name: 'sr0', size: 1.4e9, removable: true, transport: 'optical' };
  eq('first disk: the hard disk, not the empty DVD drives', M.firstDisk([dvd, dvd2, sda]).name, 'sda');
  eq('first disk: a USB stick with media still comes first', M.firstDisk([dvd, sda, usb]).name, 'sdb');
  eq('first disk: an empty card reader is skipped', M.firstDisk([emptyCard, sda]).name, 'sda');
  eq('first disk: an internal disk before an image file', M.firstDisk([loop, sda]).name, 'sda');
  eq('first disk: a disc in the drive is not picked over a disk', M.firstDisk([disc, sda]).name, 'sda');
  eq('first disk: only an image file', M.firstDisk([dvd, loop]).name, 'loop0');
  eq('first disk: only empty drives: the first', M.firstDisk([dvd, dvd2]).name, 'sr0');
  eq('first disk: nothing', M.firstDisk([]), undefined);
}

console.log(`disks-resize-test: ${pass} passed, ${fail} failed`);
process.exit(fail ? 1 : 0);
