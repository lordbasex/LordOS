// node tests/installer_manual_test.mjs — the installer's manual editor (apps/installer/manualmodel.js), 0.8.10:
// every partition takes any mount point of the closed list, UEFI and Legacy BIOS (GPT), the checks the person reads
// while editing, the writes listed in order, the names to type, and the plan fields of install-run
// (/var/tmp/lordos-install/contract.md: examples B, C and D).
import {
  MOUNTS, emptyManual, mountsFor, mountsForNew, setPart, addPartition, editAdded, removeAdded, freeGaps, placeIn, rows, review,
  planFields, typedAll, parseSize, fsChoices, resizeAdded, maxMibOf,
} from '../../apps/installer/manualmodel.js';

let fails = 0, n = 0;
const ok = (name, v, info = '') => { n++; if (!v) { fails++; console.log(`FAIL ${name} ${info}`); } };
const eq = (name, a, b) => ok(name, JSON.stringify(a) === JSON.stringify(b), `\n   got  ${JSON.stringify(a)}\n   want ${JSON.stringify(b)}`);
const codes = (r) => r.errors.map((e) => e.code);

const MIB = 2048, GIB = 2097152;               // sectors of 512 bytes
// UEFI, 64 GiB: 1 EFI (100 MiB), 3 Windows (20 GiB, ntfs), 4 Linux (10 GiB, ext4), the rest free
const uefi = {
  name: 'sda', lsec: 512, first: 34, last: 64 * GIB - 34, tableTag: 'tag-1', firmware: 'uefi', fsAvail: ['ext4'],
  parts: [
    { name: 'sda1', num: 1, start: MIB, end: 101 * MIB - 1, esp: true, fs: 'vfat', loaders: ['other'] },
    { name: 'sda3', num: 3, start: 101 * MIB, end: 101 * MIB + 20 * GIB - 1, esp: false, fs: 'ntfs', win: 'windows' },
    { name: 'sda4', num: 4, start: 101 * MIB + 20 * GIB, end: 101 * MIB + 30 * GIB - 1, esp: false, fs: 'ext4' },
  ],
};
const FREE0 = 101 * MIB + 30 * GIB;

// ---- pickers ----
eq('the closed list', MOUNTS, ['/', '/home', '/boot', '/boot/efi', '/var', '/var/lib', '/var/log', '/srv', '/opt', 'swap']);
eq('UEFI: the EFI partition can only be /boot/efi', mountsFor(uefi, uefi.parts[0]), ['/boot/efi']);
ok('UEFI: a data partition takes any mount point but /boot/efi', mountsFor(uefi, uefi.parts[2]).length === 9 && !mountsFor(uefi, uefi.parts[2]).includes('/boot/efi'));
ok('UEFI: a new partition can be /boot/efi, never bios_grub', mountsForNew(uefi).includes('/boot/efi') && !mountsForNew(uefi).includes('bios_grub'));
eq('ext4 only on this ISO', fsChoices(uefi, '/'), ['ext4']);
eq('xfs/btrfs offered only when the image has them', fsChoices({ fsAvail: ['ext4', 'xfs', 'btrfs'] }, '/var'), ['ext4', 'xfs', 'btrfs']);
eq('/boot may be xfs too (approved 2026-12-05)', fsChoices({ fsAvail: ['ext4', 'xfs'] }, '/boot'), ['ext4', 'xfs']);
eq('/boot/efi and swap have no choice', [fsChoices({ fsAvail: ['ext4', 'xfs', 'btrfs'] }, '/boot/efi'), fsChoices({ fsAvail: ['ext4', 'xfs', 'btrfs'] }, 'swap')], [[], []]);
const xd = { ...uefi, fsAvail: ['ext4', 'xfs', 'btrfs'] };
const gx = freeGaps(xd, emptyManual())[0];
const mx = addPartition(xd, setPart(xd, setPart(xd, emptyManual(), 1, { act: 'use', mount: '/boot/efi', format: false }), 4, { act: 'use', mount: '/', format: true, fs: 'btrfs' }), '/home', gx.start, gx.end, 'xfs');
eq('btrfs / and xfs /home in the plan', [planFields(xd, mx, { sda4: 'sda4' }).fs, codes(review(xd, mx, 0))], ['root:btrfs,home:xfs', []]);
eq('xfs asked on an image without it falls back to ext4', addPartition(uefi, emptyManual(), '/home', gx.start, gx.end, 'xfs').adds[0].fs, 'ext4');

// ---- nothing chosen ----
let m = emptyManual();
let r = review(uefi, m, 0);
eq('nothing chosen: / and the EFI partition missing', codes(r), ['install.manual.noRoot', 'install.manual.noEsp']);
eq('nothing chosen: only the EFI boot entry would be written', r.changes.map((c) => c.kind), ['efi']);
eq('nothing chosen: not destructive', r.destructive, false);
// #361: the FAT partition cfdisk left as "Linux filesystem" can't be /boot/efi, and the check says why
const ul = { ...uefi, parts: [{ ...uefi.parts[0], esp: false }, ...uefi.parts.slice(1)] };
eq('a FAT partition not typed EFI: not offered as /boot/efi', mountsFor(ul, ul.parts[0]).includes('/boot/efi'), false);
eq('a FAT partition not typed EFI: named in the check', review(ul, setPart(ul, emptyManual(), 4, { act: 'use', mount: '/', format: true }), 0).errors,
  [{ code: 'check.fatNotEsp', vars: { part: 'sda1' } }]);
eq('a FAT partition not typed EFI but deleted: the plain reason', codes(review(ul, setPart(ul, setPart(ul, emptyManual(), 1, { act: 'delete' }), 4, { act: 'use', mount: '/', format: true }), 0)),
  ['install.manual.noEsp']);
const gaps = freeGaps(uefi, m);
ok('the free space at the end, aligned', gaps.length === 1 && gaps[0].start === FREE0 && (gaps[0].end + 1) % MIB === 0);

// ---- a reinstall in place (sda4 as /), the EFI partition kept ----
m = setPart(uefi, setPart(uefi, m, 4, { act: 'use', mount: '/' }), 1, { act: 'use', mount: '/boot/efi', format: false });
r = review(uefi, m, 2048);
eq('reinstall: valid', codes(r), []);
eq('reinstall: sda4 must be typed', r.typed, ['sda4']);
eq('reinstall: plan fields', planFields(uefi, m, { sda4: 'sda4' }),
  { mode: 'manual', tableTag: 'tag-1', boot: 'uefi', delete: '', create: '', espPart: 1, espFormat: false, rootPart: 4, fs: 'root:ext4', typed: { sda4: 'sda4' } });
eq('reinstall: typed check', [typedAll(uefi, m, {}), typedAll(uefi, m, { sda4: 'sda' }), typedAll(uefi, m, { sda4: 'sda4' })], [false, false, true]);

// ---- every check, in plain sentences ----
const g0 = freeGaps(uefi, m)[0];
const a1 = placeIn(uefi, g0, 20 * 1024);
let t = addPartition(uefi, m, '/', a1.start, a1.end);
eq('two partitions on /', codes(review(uefi, t, 0)), ['check.twice']);
eq('… names the mount point', review(uefi, t, 0).errors[0].vars, { mount: '/' });
t = setPart(uefi, m, 3, { act: 'use', mount: '/var', format: true });
eq('Windows formatted as /var is allowed, but typed', [codes(review(uefi, t, 0)), review(uefi, t, 0).typed], [[], ['sda3', 'sda4']]);
t = setPart(uefi, m, 3, { act: 'use', mount: '/var', format: false });
eq('a kept partition can\'t be a system folder: setPart formats it', t.parts[3].format, true);
eq('a kept ext4 /home is fine', setPart(uefi, setPart(uefi, emptyManual(), 4, { act: 'use', mount: '/home', format: false }), 1, { act: 'use', mount: '/boot/efi', format: false }).parts[4],
  { act: 'use', mount: '/home', format: false, fs: 'ext4' });
const keptWrong = { parts: { ...m.parts, 3: { act: 'use', mount: '/opt', format: false, fs: 'ntfs' } }, adds: [] };
eq('a forged kept /opt: refused with a sentence', review(uefi, keptWrong, 0).errors, [{ code: 'check.keptSystem', vars: { part: 'sda3', mount: '/opt' } }]);
const keptNtfs = { parts: { ...m.parts, 3: { act: 'use', mount: '/home', format: false, fs: 'ntfs' } }, adds: [] };
eq('a kept NTFS /home: refused', codes(review(uefi, keptNtfs, 0)), ['check.keptFs']);
const small = placeIn(uefi, g0, 300);
eq('/var under 2 GiB', review(uefi, addPartition(uefi, m, '/var', small.start, small.end), 0).errors, [{ code: 'check.tooSmall', vars: { mount: '/var', min: 2 * 1024 ** 3 } }]);
eq('a 100 MiB swap', codes(review(uefi, addPartition(uefi, m, 'swap', small.start, small.start + 100 * MIB - 1), 0)), ['install.manual.swapSize']);
const big = { ...uefi, last: 200 * GIB - 34 };
const gBig = freeGaps(big, m)[0];
eq('swap over 64 GiB', codes(review(big, addPartition(big, m, 'swap', gBig.start, gBig.start + 65 * GIB - 1), 0)), ['install.manual.swapSize']);
const sw = placeIn(uefi, g0, 2048);
eq('swap partition and swap file', codes(review(uefi, addPartition(uefi, m, 'swap', sw.start, sw.end), 2048)), ['install.manual.twoSwaps']);
eq('a new 50 MiB EFI partition', codes(review(uefi, addPartition(uefi, setPart(uefi, m, 1, { act: 'keep' }), '/boot/efi', g0.start, g0.start + 50 * MIB - 1), 0)), ['install.manual.espTooSmall']);
eq('a data partition can\'t be /boot/efi', setPart(uefi, m, 4, { act: 'use', mount: '/boot/efi' }), m);
eq('unknown actions are ignored', setPart(uefi, m, 4, { act: 'format-everything' }), m);
eq('a mount point outside the list is ignored', setPart(uefi, m, 4, { act: 'use', mount: '/usr' }), m);
eq('… for new partitions too', addPartition(uefi, m, '/etc', g0.start, g0.end), m);

// ---- exact sizes ----
eq('size: 20 → 20 GiB in MiB', parseSize('20'), 20480);
eq('size: 512 MiB', parseSize('512 MiB'), 512);
eq('size: 1,5 GB', parseSize('1,5 GB'), 1536);
eq('size: 2 TB', parseSize('2TB'), 2 * 1024 * 1024);
eq('size: 300 in MiB units', parseSize('300', 'MiB'), 300);
ok('size: junk', Number.isNaN(parseSize('-3')) && Number.isNaN(parseSize('lots')) && Number.isNaN(parseSize('')));
eq('placeIn: all of a gap with 0 or too much', [placeIn(uefi, g0, 0).end, placeIn(uefi, g0, 1e9).end], [g0.end, g0.end]);

// ---- example C: UEFI "Server" in free space, the EFI partition kept ----
let c = setPart(uefi, emptyManual(), 1, { act: 'use', mount: '/boot/efi', format: false });
let cur = freeGaps(uefi, c)[0];
for (const [mount, mib] of [['/', 10240], ['/var/log', 2048], ['/home', 10240], ['swap', 2048], ['/var/lib', 0]]) {
  const at = placeIn(uefi, cur, mib);
  c = addPartition(uefi, c, mount, at.start, at.end, 'ext4');
  cur = { ...cur, start: at.end + 1 };
}
r = review(uefi, c, 0);
eq('C: valid, nothing to type', [codes(r), r.typed], [[], []]);
const fc = planFields(uefi, c);
eq('C: create in disk order with role tokens', fc.create.split(',').map((x) => x.split(':')[0]), ['root', 'varlog', 'home', 'swap', 'varlib']);
eq('C: fs names the formatted roles only (no swap, no kept EFI)', fc.fs, 'root:ext4,varlog:ext4,home:ext4,varlib:ext4');
eq('C: EFI kept', [fc.espPart, fc.espFormat, fc.boot], [1, false, 'uefi']);
eq('C: writes listed in order', r.changes.map((x) => x.kind), ['create', 'create', 'create', 'create', 'create', 'reuse', 'efi']);

// ---- a new partition's size, in place ----
const hi = c.adds.findIndex((a) => a.mount === '/home');
const homeMib = (c.adds[hi].end - c.adds[hi].start + 1) / MIB;
eq('in place: no free space after /home, so it can only shrink', maxMibOf(uefi, c, hi), homeMib);
let rz = resizeAdded(uefi, c, hi, 4096);
eq('shrink /home to 4 GiB: same start, new end', [rz.adds[hi].start, rz.adds[hi].end], [c.adds[hi].start, c.adds[hi].start + 4 * GIB - 1]);
const after = freeGaps(uefi, rz).find((g) => g.start === rz.adds[hi].end + 1);
eq('the freed space shows right after it', after && after.bytes, (homeMib - 4096) * 1024 * 1024);
eq('and it can grow back into it, not further', maxMibOf(uefi, rz, hi), homeMib);
eq('grow back', resizeAdded(uefi, rz, hi, homeMib).adds[hi].end, c.adds[hi].end);
eq('past the next partition: refused, plan unchanged', resizeAdded(uefi, rz, hi, homeMib + 1), rz);
eq('0, negative or junk: unchanged', [resizeAdded(uefi, rz, hi, 0), resizeAdded(uefi, rz, hi, -5), resizeAdded(uefi, rz, hi, 'x')], [rz, rz, rz]);
eq('the same checks apply: a 500 MiB /home is too small', codes(review(uefi, resizeAdded(uefi, c, hi, 500), 0)), ['check.tooSmall']);
eq('a resized plan still sends 1 MiB-aligned ranges', resizeAdded(uefi, c, hi, 4096).adds.every((a) => a.start % MIB === 0 && (a.end + 1) % MIB === 0), true);

// ---- rows and removing ----
const kinds = rows(uefi, c).map((x) => x.kind + (x.p ? x.p.num : ''));
eq('rows in disk order', kinds, ['part1', 'part3', 'part4', 'new', 'new', 'new', 'new', 'new']);
eq('remove a new partition: its space is free again', freeGaps(uefi, removeAdded(c, 4)).length, 1);
eq('edit a new partition\'s mount point', editAdded(uefi, c, 2, '/srv', 'ext4').adds[2].mount, '/srv');
eq('… never to one outside the list', editAdded(uefi, c, 2, '/usr', 'ext4'), c);

// ---- BIOS (GPT): #333's layout ----
const b = {
  name: 'sda', lsec: 512, first: 34, last: 128 * GIB - 34, tableTag: 'tag-b', firmware: 'bios', fsAvail: ['ext4'], biosPart: 1,
  parts: [
    { name: 'sda1', num: 1, start: MIB, end: 2 * MIB - 1, biosboot: true, fs: '' },
    { name: 'sda2', num: 2, start: 2 * MIB, end: 515 * MIB - 1, esp: true, fs: 'vfat' },
    { name: 'sda3', num: 3, start: 515 * MIB, end: 515 * MIB + 93 * GIB - 1, fs: 'ext4', os: 'Zorin OS 17' },
    { name: 'sda4', num: 4, start: 515 * MIB + 93 * GIB, end: 515 * MIB + 103 * GIB - 1, fs: 'swap' },
    { name: 'sda5', num: 5, start: 515 * MIB + 103 * GIB, end: 515 * MIB + 113 * GIB - 1, fs: 'ext4', label: 'data' },
  ],
};
eq('BIOS: the EFI partition takes no mount point (kept untouched)', mountsFor(b, b.parts[1]), []);
eq('BIOS: the bios_grub partition takes none either', mountsFor(b, b.parts[0]), []);
ok('BIOS: new partitions may be bios_grub, never /boot/efi', mountsForNew(b).includes('bios_grub') && !mountsForNew(b).includes('/boot/efi'));
// example B: sda3 as / in place
let bm = setPart(b, emptyManual(), 3, { act: 'use', mount: '/' });
r = review(b, bm, 4096);
eq('B: valid without any EFI partition', codes(r), []);
eq('B: the boot code is the last write', r.changes.map((x) => x.kind), ['format', 'bootcode']);
eq('B: fields', planFields(b, bm, { sda3: 'sda3' }), { mode: 'manual', tableTag: 'tag-b', boot: 'bios', delete: '', create: '', rootPart: 3, fs: 'root:ext4', typed: { sda3: 'sda3' } });
eq('BIOS: deleting the only bios_grub', codes(review(b, setPart(b, bm, 1, { act: 'delete' }), 0)), ['check.noBiosGrub']);
const g1 = freeGaps(b, bm)[0];
eq('BIOS: a second bios_grub', codes(review(b, addPartition(b, bm, 'bios_grub', g1.start, g1.start + MIB - 1), 0)), ['check.manyBiosGrub']);
let bm2 = setPart(b, bm, 1, { act: 'delete' });
const gb = freeGaps(b, bm2)[0];
bm2 = addPartition(b, bm2, 'bios_grub', gb.start, gb.start + MIB - 1);
eq('BIOS: a new 1 MiB one replaces it', codes(review(b, bm2, 0)), []);
eq('BIOS: a 4 MiB new one is refused', codes(review(b, addPartition(b, setPart(b, bm, 1, { act: 'delete' }), 'bios_grub', gb.start, gb.start + 16 * MIB - 1), 0)), ['check.biosGrubSize']);
eq('BIOS: a forged /boot/efi', codes(review(b, { parts: { ...bm.parts, 2: { act: 'use', mount: '/boot/efi', format: false, fs: 'vfat' } }, adds: [] }, 0)), ['check.espOnBios']);
eq('BIOS: a forged data role on the bios_grub', codes(review(b, { parts: { ...bm.parts, 1: { act: 'use', mount: '/srv', format: true, fs: 'ext4' } }, adds: [] }, 0)), ['install.manual.biosForData']);
// example D: delete 3, create / /boot /var, reuse 4 as swap, keep 5 as /home
let d = setPart(b, emptyManual(), 3, { act: 'delete' });
cur = freeGaps(b, d)[0];
for (const [mount, mib] of [['/', 20480], ['/boot', 512], ['/var', 4096]]) {
  const at = placeIn(b, cur, mib);
  d = addPartition(b, d, mount, at.start, at.end);
  cur = { ...cur, start: at.end + 1 };
}
d = setPart(b, d, 4, { act: 'use', mount: 'swap' });
d = setPart(b, d, 5, { act: 'use', mount: '/home', format: false });
r = review(b, d, 0);
eq('D: valid', codes(r), []);
eq('D: typed = the deleted and the reused swap', r.typed, ['sda3', 'sda4']);
eq('D: writes in order', r.changes.map((x) => x.kind), ['delete', 'create', 'create', 'create', 'format', 'reuse', 'bootcode']);
const fd = planFields(b, d, { sda3: 'sda3', sda4: 'sda4' });
eq('D: fields', [fd.delete, fd.create.split(',').map((x) => x.split(':')[0]), fd.swapPart, fd.homePart, fd.homeFormat, fd.fs, fd.typed],
  ['3', ['root', 'boot', 'var'], 4, 5, false, 'root:ext4,boot:ext4,var:ext4', { sda3: 'sda3', sda4: 'sda4' }]);
ok('D: the EFI partition and the bios_grub are never named', !('espPart' in fd) && !('biosPart' in fd) && !fd.create.includes('bios'));

console.log(fails ? `installer-manual-test: ${fails} of ${n} FAILED` : `installer-manual-test: ok (${n} checks)`);
process.exit(fails ? 1 : 0);
