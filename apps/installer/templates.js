// The installer's layout templates (0.8.9.6.4, "Advanced"): pure functions that PRE-FILL the manual editor
// (manualmodel.js). A template is never sent as such: it becomes an ordinary manual plan the person can
// change in every detail, and the root side checks it like any other (server/src/install/manual.c).
// No SDK and no text here (server/tests/installer_templates_test.mjs).
//
//   Simple          /  (all of it) + a swap file
//   Separate /home  /  = clamp(30 % of the space, 25, 100 GiB), swap, /home = the rest      (at least 50 GiB)
//   Server          /  = clamp(15 %, 20, 50 GiB), swap, /var/log = clamp(2 %, 2, 10 GiB),
//                   /home = clamp(25 %, 10, 200 GiB), /var/lib = the rest                    (at least 100 GiB)
//   Swap            clamp(RAM / 2, 2, 8 GiB) (LordOS doesn't hibernate, so it never needs to match the RAM)
// The space is the one chosen: a free region, a partition (deleted, with the free space next to it), or the
// whole disk. A new EFI partition (512 MiB, UEFI) or BIOS boot partition (1 MiB, BIOS) comes first when the
// disk doesn't keep one. Sizes are whole MiB; the last partition takes the rest.

import { emptyManual, setPart, addPartition, freeGaps, placeIn, firmwareOf, MIN } from './manualmodel.js';

const MIB = 1024 * 1024, GIB = 1024 * MIB;
export const TEMPLATES = ['simple', 'home', 'server'];
export const TEMPLATE_MIN = { simple: 8 * GIB, home: 50 * GIB, server: 100 * GIB };
export const ESP_NEW = 512 * MIB, BIOS_GRUB_NEW = MIB;

const clamp = (v, lo, hi) => Math.min(hi, Math.max(lo, v));
const mibOf = (bytes) => Math.floor(bytes / MIB);

// Swap for this much RAM, in MiB.
export const swapFor = (ramBytes) => mibOf(clamp((Number(ramBytes) || 0) / 2, 2 * GIB, 8 * GIB));

// The sizes of one template in a space of `spaceBytes`. boot: { esp, grub } — the boot partitions it must make.
// → { ok, why: { code, vars } | null, parts: [{ mount, fs, mib }] (mib 0 = the rest), swapFile (MiB) }
export function sizeTemplate(id, spaceBytes, ramBytes, boot = {}) {
  if (!TEMPLATES.includes(id)) return { ok: false, why: { code: 'tpl.unknown', vars: {} }, parts: [], swapFile: 0 };
  const D = Math.max(0, Number(spaceBytes) || 0);
  if (D < TEMPLATE_MIN[id]) return { ok: false, why: { code: 'tpl.tooSmall', vars: { min: TEMPLATE_MIN[id], size: D } }, parts: [], swapFile: 0 };
  const head = [...(boot.grub ? [{ mount: 'bios_grub', fs: '', mib: mibOf(BIOS_GRUB_NEW) }] : []), ...(boot.esp ? [{ mount: '/boot/efi', fs: 'vfat', mib: mibOf(ESP_NEW) }] : [])];
  const headMib = head.reduce((a, p) => a + p.mib, 0);
  const restMib = mibOf(D) - headMib;
  const swap = swapFor(ramBytes);
  let parts, swapFile = 0;
  if (id === 'simple') {
    // the swap file never leaves / below its minimum
    swapFile = Math.max(0, Math.min(swap, restMib - mibOf(MIN['/'])));
    parts = [{ mount: '/', fs: 'ext4', mib: 0 }];
    if (restMib < mibOf(MIN['/'])) return { ok: false, why: { code: 'tpl.tooSmall', vars: { min: TEMPLATE_MIN[id] + headMib * MIB, size: D } }, parts: [], swapFile: 0 };
  } else if (id === 'home') {
    const root = mibOf(clamp(0.3 * D, 25 * GIB, 100 * GIB));
    parts = [{ mount: '/', fs: 'ext4', mib: root }, { mount: 'swap', fs: 'swap', mib: swap }, { mount: '/home', fs: 'ext4', mib: 0 }];
  } else {
    const root = mibOf(clamp(0.15 * D, 20 * GIB, 50 * GIB));
    const log = mibOf(clamp(0.02 * D, 2 * GIB, 10 * GIB));
    const home = mibOf(clamp(0.25 * D, 10 * GIB, 200 * GIB));
    parts = [{ mount: '/', fs: 'ext4', mib: root }, { mount: 'swap', fs: 'swap', mib: swap }, { mount: '/var/log', fs: 'ext4', mib: log },
      { mount: '/home', fs: 'ext4', mib: home }, { mount: '/var/lib', fs: 'ext4', mib: 0 }];
  }
  // the last one takes the rest: it must still meet its own minimum
  const fixed = parts.reduce((a, p) => a + p.mib, 0);
  const last = parts[parts.length - 1];
  if (restMib - fixed < mibOf(MIN[last.mount])) return { ok: false, why: { code: 'tpl.tooSmall', vars: { min: TEMPLATE_MIN[id], size: D } }, parts: [], swapFile: 0 };
  return { ok: true, why: null, parts: [...head, ...parts], swapFile };
}

const partsOf = (disk) => (disk.parts || []).filter((p) => Number.isInteger(p.num) && p.num > 0);
const isBiosGrub = (p) => !!(p.biosboot || p.bios || p.biosGrub);

// The spaces a template can fill: each free region, each partition that isn't a boot partition, the whole disk.
export function spaces(disk) {
  const out = freeGaps(disk, emptyManual()).filter((g) => g.bytes >= GIB).map((g) => ({ kind: 'free', key: `free:${g.start}`, start: g.start, bytes: g.bytes }));
  for (const p of partsOf(disk)) {
    if (p.esp || isBiosGrub(p)) continue;
    const g = gapOf(disk, { kind: 'part', num: p.num });
    if (g) out.push({ kind: 'part', key: `part:${p.num}`, num: p.num, part: p, start: p.start, bytes: g.bytes });
  }
  if (partsOf(disk).length) out.push({ kind: 'disk', key: 'disk', start: disk.first, bytes: (disk.last - disk.first + 1) * disk.lsec });
  return out.sort((a, b) => (a.kind === 'disk') - (b.kind === 'disk') || a.start - b.start);
}

// The deletions a space needs, as a plan.
function cleared(disk, space) {
  let m = emptyManual();
  if (space.kind === 'part') m = setPart(disk, m, space.num, { act: 'delete' });
  if (space.kind === 'disk') for (const p of partsOf(disk)) m = setPart(disk, m, p.num, { act: 'delete' });
  return m;
}

// The free region a space becomes once cleared (a deleted partition joins the free space next to it).
export function gapOf(disk, space) {
  const gaps = freeGaps(disk, cleared(disk, space));
  if (space.kind === 'free') return gaps.find((g) => g.start === space.start) || null;
  if (space.kind === 'disk') return gaps[0] || null;
  const p = partsOf(disk).find((x) => x.num === space.num);
  return p ? gaps.find((g) => g.start <= p.end && g.end >= p.start) || null : null;
}

// Fill the editor from a template: → { ok, why, manual, swapFile, sizes }. The plan is an ordinary manual plan.
export function applyTemplate(disk, space, id, ramBytes) {
  const bios = firmwareOf(disk) === 'bios';
  const gap = gapOf(disk, space);
  if (!gap) return { ok: false, why: { code: 'tpl.noSpace', vars: {} }, manual: null, swapFile: 0 };
  let m = cleared(disk, space);
  const kept = partsOf(disk).filter((p) => !m.parts[p.num]);
  // boot partitions the disk keeps are used as they are; otherwise the template makes them
  const esp = !bios && kept.find((p) => p.esp);
  const grub = bios && kept.find(isBiosGrub);
  if (esp) m = setPart(disk, m, esp.num, { act: 'use', mount: '/boot/efi', format: false });
  const size = sizeTemplate(id, gap.bytes, ramBytes, { esp: !bios && !esp, grub: bios && !grub });
  if (!size.ok) return { ok: false, why: size.why, manual: null, swapFile: 0 };
  let cur = { ...gap };
  size.parts.forEach((p, i) => {
    const last = i === size.parts.length - 1;
    const at = placeIn(disk, cur, last ? 0 : p.mib);
    m = addPartition(disk, m, p.mount, at.start, at.end, p.fs);
    cur = { ...cur, start: at.end + 1 };
  });
  return { ok: true, why: null, manual: m, swapFile: size.swapFile, sizes: size.parts };
}
