// The installer's manual partitioning, as data: what each partition may become, the free space left,
// the checks the person sees while editing and the plan install-run gets. No SDK and no text here
// (tests/installer_manual_test.mjs). The root side checks everything again, from the disk itself
// (server/src/install/manual.c): this only keeps the wizard from offering what it would refuse.
//
// 0.8.10 (advanced install): every partition takes any mount point of a CLOSED list and a file system,
// on UEFI and on Legacy BIOS (GPT). The list is the safety boundary the root side enforces; a folder that
// is not in it is added after installing (Disks, fstab), never typed here.
//
// A plan:  { parts: { [num]: { act: 'keep'|'delete'|'use', mount, fs, format } },
//            adds:  [{ start, end, mount, fs }] }          sectors, inclusive, 1 MiB aligned
// 'bios_grub' is not a mount point: the 1 MiB BIOS boot partition (EF02) GRUB uses on a GPT disk in BIOS mode.

const MIB = 1024 * 1024, GIB = 1024 * MIB;

// The closed list, in the order the picker shows it.
export const MOUNTS = ['/', '/home', '/boot', '/boot/efi', '/var', '/var/lib', '/var/log', '/srv', '/opt', 'swap'];
export const BIOS_GRUB = 'bios_grub';
// The smallest size each mount point may have (the root side has the same table).
export const MIN = { '/': 8 * GIB, '/home': GIB, '/boot': 512 * MIB, '/boot/efi': 100 * MIB, '/var': 2 * GIB, '/var/lib': 2 * GIB, '/var/log': 512 * MIB,
  '/srv': 512 * MIB, '/opt': 512 * MIB, swap: 256 * MIB, [BIOS_GRUB]: MIB };
// Each mount point's role token in install-run's plan (contract §2).
export const ROLE = { '/': 'root', '/boot': 'boot', '/boot/efi': 'esp', '/home': 'home', '/var': 'var', '/var/lib': 'varlib', '/var/log': 'varlog',
  '/srv': 'srv', '/opt': 'opt', swap: 'swap', [BIOS_GRUB]: 'bios' };
export const LIMITS = { swapMax: 64 * GIB, espFormat: 64 * MIB, biosGrubMin: 512 * 1024, biosGrubMax: 8 * MIB };
// A partition whose files are kept may only be /home (or the EFI partition as /boot/efi), never a system folder.
export const KEEP_OK = ['/home'];
// File systems whose files LordOS can keep (a kept /home).
export const KEEP_FS = ['ext4', 'ext3', 'ext2', 'xfs', 'btrfs'];
// File systems the installer can make (approved 2026-12-05): ext4 (the default) everywhere, plus xfs and btrfs on every
// mount point but /boot/efi (FAT32) and swap, when the live image has their tools (install-disks' `fsAvail`).
export const FS_ALL = ['ext4', 'xfs', 'btrfs'];
export const fsChoices = (disk, mount) => (fixedFs(mount) != null ? [] : FS_ALL.filter((f) => f === 'ext4' || (Array.isArray(disk?.fsAvail) && disk.fsAvail.includes(f))));
// The file system a mount point always gets.
export const fixedFs = (mount) => (mount === 'swap' ? 'swap' : mount === '/boot/efi' ? 'vfat' : mount === BIOS_GRUB ? '' : null);

export const emptyManual = () => ({ parts: {}, adds: [] });

const bytesOf = (disk, s, e) => (e - s + 1) * disk.lsec;
const align = (disk) => MIB / disk.lsec;
const partsOf = (disk) => (disk.parts || []).filter((p) => Number.isInteger(p.num) && p.num > 0);
export const firmwareOf = (disk) => (disk?.firmware === 'bios' ? 'bios' : 'uefi');
export const isBiosGrub = (p) => !!p.biosboot;

// The choice for one existing partition, 'keep' when nothing was chosen.
export const choiceOf = (m, num) => m.parts[num] || { act: 'keep' };

// The mount points one existing partition may take on this firmware (its picker).
export function mountsFor(disk, p) {
  if (isBiosGrub(p)) return [];                              // used as it is on BIOS, or deleted
  if (p.esp) return firmwareOf(disk) === 'bios' ? [] : ['/boot/efi'];   // BIOS: the EFI partition stays untouched
  return MOUNTS.filter((x) => x !== '/boot/efi');
}

// The mount points a new partition may take.
export function mountsForNew(disk) {
  const bios = firmwareOf(disk) === 'bios';
  return [...MOUNTS.filter((x) => !(bios && x === '/boot/efi')), ...(bios ? [BIOS_GRUB] : [])];
}

// Can a partition with this file system keep its files on that mount point?
export const canKeep = (p, mount) => (mount === '/boot/efi' ? !!p.esp : KEEP_OK.includes(mount) && KEEP_FS.includes(p.fs || p.fstype));

// Change one existing partition. ch: { act } or { act: 'use', mount, format, fs }.
export function setPart(disk, m, num, ch) {
  const p = partsOf(disk).find((x) => x.num === Number(num));
  if (!p || !ch || !['keep', 'delete', 'use'].includes(ch.act)) return m;
  const parts = { ...m.parts };
  if (ch.act === 'keep') delete parts[num];
  else if (ch.act === 'delete') parts[num] = { act: 'delete' };
  else {
    if (!mountsFor(disk, p).includes(ch.mount)) return m;
    const fixed = fixedFs(ch.mount);
    const keepable = canKeep(p, ch.mount);
    const format = keepable ? ch.format !== false : true;
    const fs = fixed != null ? fixed : format ? (fsChoices(disk, ch.mount).includes(ch.fs) ? ch.fs : 'ext4') : (p.fs || p.fstype);
    parts[num] = { act: 'use', mount: ch.mount, format, fs };
  }
  return { parts, adds: m.adds };
}

// A new partition in free space.
export function addPartition(disk, m, mount, start, end, fs) {
  if (!mountsForNew(disk).includes(mount)) return m;
  const fixed = fixedFs(mount);
  const f = fixed != null ? fixed : fsChoices(disk, mount).includes(fs) ? fs : 'ext4';
  return { parts: m.parts, adds: [...m.adds, { start, end, mount, fs: f }].sort((a, b) => a.start - b.start) };
}

// Change a new partition's mount point or file system (its place stays).
export function editAdded(disk, m, i, mount, fs) {
  const a = m.adds[i];
  if (!a) return m;
  const next = addPartition(disk, { parts: m.parts, adds: [] }, mount, a.start, a.end, fs);
  if (!next.adds.length) return m;
  return { parts: m.parts, adds: m.adds.map((x, k) => (k === i ? next.adds[0] : x)) };
}

// Change a new partition's size in place (0.8.10): it keeps its start and grows into the free space right after
// it, or shrinks and leaves free space there; never past its next neighbour. `mib` whole MiB; anything else, or a
// size it can't take, leaves the plan as it was.
export function maxMibOf(disk, m, i) {
  const a = m.adds[i];
  if (!a) return 0;
  const al = align(disk);
  const after = freeGaps(disk, m).find((g) => g.start === a.end + 1);
  return Math.floor(((after ? after.end : a.end) - a.start + 1) / al);
}
export function resizeAdded(disk, m, i, mib) {
  const a = m.adds[i];
  const n = Math.round(Number(mib));
  if (!a || !Number.isFinite(n) || n < 1 || n > maxMibOf(disk, m, i)) return m;
  const end = a.start + n * align(disk) - 1;
  return { parts: m.parts, adds: m.adds.map((x, k) => (k === i ? { ...x, end } : x)) };
}

export const removeAdded = (m, i) => ({ parts: m.parts, adds: m.adds.filter((_, k) => k !== i) });

// Unpartitioned space once the deletions and the new partitions are counted: aligned to 1 MiB,
// at least 1 MiB, in disk order.
export function freeGaps(disk, m) {
  const al = align(disk);
  const used = [
    ...partsOf(disk).filter((p) => choiceOf(m, p.num).act !== 'delete').map((p) => [p.start, p.end]),
    ...m.adds.map((a) => [a.start, a.end]),
  ].sort((a, b) => a[0] - b[0]);
  const gaps = [];
  let cur = disk.first;
  const consider = (from, to) => {
    const s = Math.ceil(from / al) * al, e = Math.floor((to + 1) / al) * al - 1;
    if (e >= s) gaps.push({ start: s, end: e, bytes: bytesOf(disk, s, e) });
  };
  for (const [s, e] of used) { if (s > cur) consider(cur, s - 1); cur = Math.max(cur, e + 1); }
  if (cur <= disk.last) consider(cur, disk.last);
  return gaps;
}

// A new partition of `mib` MiB at the start of a gap (all of it when mib is 0 or more than it has).
export function placeIn(disk, gap, mib) {
  const al = align(disk);
  const want = Math.round(mib) > 0 ? Math.round(mib) * al : Infinity;
  const end = Math.min(gap.end, gap.start + want - 1);
  return { start: gap.start, end: Math.floor((end + 1) / al) * al - 1 };
}

// "20", "20 GB", "512 MiB", "1.5 TB" → MiB (GB = GiB, as the rest of LordOS shows sizes); NaN when it isn't a size.
export function parseSize(text, unit = 'GB') {
  const m = /^\s*(\d+(?:[.,]\d+)?)\s*(m|mb|mib|g|gb|gib|t|tb|tib)?\s*$/i.exec(String(text));
  if (!m) return NaN;
  const n = Number(m[1].replace(',', '.'));
  const u = (m[2] || unit).toLowerCase()[0];
  return Math.floor(n * (u === 'm' ? 1 : u === 't' ? 1024 * 1024 : 1024));
}

// Partitions, new partitions and free space, in disk order, for the screen.
export function rows(disk, m) {
  const out = [
    ...partsOf(disk).map((p) => ({ kind: 'part', start: p.start, p, ch: choiceOf(m, p.num), bytes: bytesOf(disk, p.start, p.end) })),
    ...m.adds.map((a, i) => ({ kind: 'new', start: a.start, a, index: i, bytes: bytesOf(disk, a.start, a.end) })),
    ...freeGaps(disk, m).map((g) => ({ kind: 'free', start: g.start, gap: g, bytes: g.bytes })),
  ];
  return out.sort((x, y) => x.start - y.start || (x.kind === 'part' ? -1 : 1));
}

// What the plan does, the problems left and what the person must type.
//   errors: [{ code, vars }] — codes starting with "install." are the root side's own (errors.json), the
//           others are the installer's sentences (installer.json, "check.*").
//   changes: every write, in the order it happens.
//   typed:   the partitions whose name must be typed (every existing one that is deleted or formatted).
// `swapFile` is the swap file's MiB.
export function review(disk, m, swapFile) {
  const bios = firmwareOf(disk) === 'bios';
  const parts = partsOf(disk);
  const errors = [];
  const err = (code, vars) => { if (!errors.some((e) => e.code === code && JSON.stringify(e.vars) === JSON.stringify(vars))) errors.push({ code, vars: vars || {} }); };
  // who goes where
  const at = {};
  const place = (mount, entry) => { (at[mount] = at[mount] || []).push(entry); };
  for (const p of parts) {
    const c = choiceOf(m, p.num);
    if (c.act === 'use') place(c.mount, { part: p, ch: c, bytes: bytesOf(disk, p.start, p.end) });
  }
  m.adds.forEach((a, i) => place(a.mount, { add: a, index: i, bytes: bytesOf(disk, a.start, a.end) }));
  const keptGrub = bios ? parts.filter((p) => isBiosGrub(p) && choiceOf(m, p.num).act !== 'delete') : [];

  if (!at['/']) err('install.manual.noRoot');
  for (const [mount, list] of Object.entries(at)) {
    if (list.length > 1 && mount !== BIOS_GRUB) err('check.twice', { mount: mount === 'swap' ? 'swap' : mount });
    for (const e of list) {
      const name = e.part ? e.part.name : '';
      if (mount === BIOS_GRUB) {
        if (e.bytes < LIMITS.biosGrubMin || e.bytes > LIMITS.biosGrubMax) err('check.biosGrubSize');
        continue;
      }
      if (mount === 'swap') { if (e.bytes < MIN.swap || e.bytes > LIMITS.swapMax) err('install.manual.swapSize'); continue; }
      if (mount === '/boot/efi') {
        if (bios) err('check.espOnBios');
        if (e.part && !e.part.esp) err('install.manual.notEsp');
        if (e.add && e.bytes < MIN['/boot/efi']) err('install.manual.espTooSmall');
        if (e.part && e.ch.format && e.bytes < LIMITS.espFormat) err('install.manual.espTooSmall');
        continue;
      }
      if (e.part && e.part.esp) { err('install.manual.espForData'); continue; }
      if (e.part && isBiosGrub(e.part)) { err('install.manual.biosForData'); continue; }
      if (e.part && !e.ch.format) {
        if (!KEEP_OK.includes(mount)) err('check.keptSystem', { part: name, mount });
        else if (!KEEP_FS.includes(e.part.fs || e.part.fstype)) err('check.keptFs', { part: name, mount });
        continue;
      }
      if (e.bytes < MIN[mount]) err('check.tooSmall', { mount, min: MIN[mount] });
    }
  }
  if (bios) {
    const grubs = keptGrub.length + (at[BIOS_GRUB] || []).length;
    if (grubs === 0) err('check.noBiosGrub');
    else if (grubs > 1) err('check.manyBiosGrub');
  } else if (!at['/boot/efi']) {
    // a FAT partition whose type was left as something else (cfdisk's default "Linux filesystem", #361) can't be it: say so
    const fat = parts.find((p) => !p.esp && (p.fs || p.fstype) === 'vfat' && choiceOf(m, p.num).act !== 'delete');
    if (fat) err('check.fatNotEsp', { part: fat.name });
    else err('install.manual.noEsp');
  }
  if (at.swap && swapFile > 0) err('install.manual.twoSwaps');

  // every write, in the order it happens
  const deleted = parts.filter((p) => choiceOf(m, p.num).act === 'delete');
  const used = parts.filter((p) => choiceOf(m, p.num).act === 'use');
  // a blank disk (install-disks: manualOk with ptable "none"): the partitions go into a new GPT, written first
  const changes = [
    ...(disk.ptable === 'none' ? [{ kind: 'newTable', disk: disk.path }] : []),
    ...deleted.map((p) => ({ kind: 'delete', part: p, bytes: bytesOf(disk, p.start, p.end) })),
    ...m.adds.map((a) => ({ kind: 'create', mount: a.mount, fs: a.fs, bytes: bytesOf(disk, a.start, a.end), start: a.start, end: a.end })),
    ...used.filter((p) => m.parts[p.num].format).map((p) => ({ kind: 'format', part: p, mount: m.parts[p.num].mount, fs: m.parts[p.num].fs })),
    ...used.filter((p) => !m.parts[p.num].format).map((p) => ({ kind: 'reuse', part: p, mount: m.parts[p.num].mount })),
    ...(bios ? [{ kind: 'bootcode', disk: disk.name }] : [{ kind: 'efi' }]),
  ];
  const destructive = changes.some((c) => c.kind === 'delete' || c.kind === 'format');
  // the person types the name of every existing partition that is erased (deleted, formatted, made swap)
  const typed = changes.filter((c) => c.kind === 'delete' || c.kind === 'format').map((c) => c.part.name);
  return { errors, changes, destructive, typed, at, bios };
}

// The plan's partition fields for install-run (/var/tmp/lordos-install/contract.md §1–2; manual.c parses them).
// `typed` is what the person typed for each erased partition (review().typed), by kernel name.
export function planFields(disk, m, typedNames = {}) {
  const parts = partsOf(disk);
  const used = parts.filter((p) => choiceOf(m, p.num).act === 'use');
  const f = {
    mode: 'manual', tableTag: disk.tableTag, boot: firmwareOf(disk),
    delete: parts.filter((p) => choiceOf(m, p.num).act === 'delete').map((p) => p.num).join(','),
    create: m.adds.map((a) => `${ROLE[a.mount]}:${a.start}:${a.end}`).join(','),
  };
  const fs = [];
  for (const p of used) {
    const c = m.parts[p.num], role = ROLE[c.mount];
    f[`${role}Part`] = p.num;
    if (role === 'home') f.homeFormat = !!c.format;
    if (role === 'esp') f.espFormat = !!c.format;
    if (c.format && ['ext4', 'xfs', 'btrfs'].includes(c.fs)) fs.push(`${role}:${c.fs}`);
  }
  for (const a of m.adds) if (['ext4', 'xfs', 'btrfs'].includes(a.fs)) fs.push(`${ROLE[a.mount]}:${a.fs}`);
  f.fs = fs.join(',');
  f.typed = {};
  for (const name of review(disk, m, 0).typed) f.typed[name] = String(typedNames[name] || '');
  return f;
}

// Has the person typed every erased partition's name?
export const typedAll = (disk, m, typedNames = {}) => review(disk, m, 0).typed.every((n) => typedNames[n] === n);
