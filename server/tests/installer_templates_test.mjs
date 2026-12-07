// node tests/installer_templates_test.mjs — apps/installer/templates.js (0.8.10, the installer's "Advanced"):
// the templates' sizes for disks of 20 GB … 4 TB and 2 … 64 GB of RAM, the minimums refused with a reason,
// existing partitions (an EFI partition kept, a BIOS boot partition kept, a partition replaced, the whole disk),
// and that every plan a template makes passes the manual editor's own checks and stays editable.
import { TEMPLATES, TEMPLATE_MIN, swapFor, sizeTemplate, spaces, gapOf, applyTemplate } from '../../apps/installer/templates.js';
import { review, setPart, editAdded, freeGaps, MIN, planFields } from '../../apps/installer/manualmodel.js';

let fails = 0, n = 0;
const ok = (name, v, info = '') => { n++; if (!v) { fails++; console.log(`FAIL ${name} ${info}`); } };
const eq = (name, a, b) => ok(name, JSON.stringify(a) === JSON.stringify(b), `${JSON.stringify(a)} != ${JSON.stringify(b)}`);

const MIB = 1024 * 1024, GIB = 1024 * MIB, TB = 1e12, GB = 1e9;
const S = 2048, SG = 2097152;          // sectors of 512 B in a MiB, a GiB

// ---- swap ----
eq('swap: 2 GB of RAM → 2 GiB', swapFor(2 * GIB), 2048);
eq('swap: 6 GiB → 3 GiB', swapFor(6 * GIB), 3072);
eq('swap: 16 GiB → 8 GiB', swapFor(16 * GIB), 8192);
eq('swap: 64 GiB → 8 GiB (capped)', swapFor(64 * GIB), 8192);
eq('swap: no RAM figure → 2 GiB', swapFor(undefined), 2048);

// ---- sizes over a grid of spaces and RAM ----
const SIZES = [20 * GB, 32 * GB, 50 * GIB, 64 * GB, 100 * GIB, 128 * GB, 256 * GB, 500 * GB, TB, 2 * TB, 4 * TB];
const RAMS = [2, 4, 8, 16, 32, 64].map((g) => g * GIB);
for (const id of TEMPLATES) {
  for (const D of SIZES) {
    for (const R of RAMS) {
      for (const boot of [{ esp: true }, { grub: true }, {}]) {
        const r = sizeTemplate(id, D, R, boot);
        const tag = `${id} D=${(D / GB).toFixed(0)}GB R=${R / GIB} ${JSON.stringify(boot)}`;
        if (D < TEMPLATE_MIN[id]) { ok(`${tag}: refused`, !r.ok && r.why.code === 'tpl.tooSmall' && r.why.vars.min === TEMPLATE_MIN[id]); continue; }
        ok(`${tag}: fits`, r.ok, JSON.stringify(r.why));
        if (!r.ok) continue;
        const fixed = r.parts.reduce((a, p) => a + p.mib, 0);
        const rest = Math.floor(D / MIB) - fixed;
        const last = r.parts[r.parts.length - 1];
        ok(`${tag}: one "rest" and it is last`, r.parts.filter((p) => p.mib === 0).length === 1 && last.mib === 0);
        ok(`${tag}: rest meets its minimum`, rest * MIB >= MIN[last.mount], `${rest} MiB for ${last.mount}`);
        ok(`${tag}: boot partitions first`, (boot.grub ? r.parts[0].mount === 'bios_grub' && r.parts[0].mib === 1 : true) && (boot.esp ? r.parts[0].mount === '/boot/efi' && r.parts[0].mib === 512 : true));
        const of = (mt) => r.parts.find((p) => p.mount === mt);
        const sw = Math.floor(Math.min(8 * GIB, Math.max(2 * GIB, R / 2)) / MIB);
        if (id === 'simple') {
          ok(`${tag}: / takes it all`, r.parts.filter((p) => !['bios_grub', '/boot/efi'].includes(p.mount)).length === 1 && of('/').mib === 0);
          ok(`${tag}: swap file`, r.swapFile === Math.min(sw, Math.floor(D / MIB) - fixed - 8192));
        }
        if (id === 'home') {
          eq(`${tag}: / = clamp(30 %, 25, 100 GiB)`, of('/').mib, Math.floor(Math.min(100 * GIB, Math.max(25 * GIB, 0.3 * D)) / MIB));
          eq(`${tag}: swap partition`, of('swap').mib, sw);
          ok(`${tag}: /home is the rest`, last.mount === '/home');
          eq(`${tag}: no swap file`, r.swapFile, 0);
        }
        if (id === 'server') {
          eq(`${tag}: / = clamp(15 %, 20, 50 GiB)`, of('/').mib, Math.floor(Math.min(50 * GIB, Math.max(20 * GIB, 0.15 * D)) / MIB));
          eq(`${tag}: /var/log = clamp(2 %, 2, 10 GiB)`, of('/var/log').mib, Math.floor(Math.min(10 * GIB, Math.max(2 * GIB, 0.02 * D)) / MIB));
          eq(`${tag}: /home = clamp(25 %, 10, 200 GiB)`, of('/home').mib, Math.floor(Math.min(200 * GIB, Math.max(10 * GIB, 0.25 * D)) / MIB));
          ok(`${tag}: /var/lib is the rest`, last.mount === '/var/lib');
        }
      }
    }
  }
}
// spot values
eq('home on 1 TB: / is 100 GiB', sizeTemplate('home', TB, 8 * GIB).parts[0].mib, 102400);
eq('home on 60 GiB: / is 25 GiB', sizeTemplate('home', 60 * GIB, 8 * GIB).parts[0].mib, 25600);
eq('server on 4 TB: / 50, log 10, home 200 GiB', sizeTemplate('server', 4 * TB, 8 * GIB).parts.map((p) => p.mib), [51200, 4096, 10240, 204800, 0]);
eq('simple on 9 GiB with an EFI partition to make: refused (/ would be under 8 GiB)', sizeTemplate('simple', 8.4 * GIB, 4 * GIB, { esp: true }).ok, false);
eq('simple on 10 GiB: the swap file shrinks so / keeps 8 GiB', sizeTemplate('simple', 10 * GIB, 16 * GIB, { esp: true }).swapFile, 10240 - 512 - 8192);
eq('below the minimum: refused with the sentence\'s code and numbers', sizeTemplate('home', 40 * GIB, 4 * GIB).why, { code: 'tpl.tooSmall', vars: { min: 50 * GIB, size: 40 * GIB } });
eq('unknown template', sizeTemplate('encrypted', TB, GIB).why.code, 'tpl.unknown');
eq('exactly the minimum fits', [sizeTemplate('home', 50 * GIB, 64 * GIB, { esp: true }).ok, sizeTemplate('server', 100 * GIB, 64 * GIB, { esp: true }).ok], [true, true]);

// ---- on real-looking disks ----
// UEFI, 500 GB: EFI 512 MiB, Windows 200 GiB (ntfs), Zorin 93 GiB (ext4), the rest free
const P1 = S, P1e = 513 * S - 1, P2 = 513 * S, P2e = P2 + 200 * SG - 1, P3 = P2e + 1, P3e = P3 + 93 * SG - 1;
const last = Math.floor(500 * GB / 512) - 34;
const uefi = {
  name: 'sda', lsec: 512, first: 34, last, tableTag: 't1', firmware: 'uefi', fsAvail: ['ext4'],
  parts: [
    { name: 'sda1', num: 1, start: P1, end: P1e, esp: true, fs: 'vfat', fstype: 'vfat', label: '' },
    { name: 'sda2', num: 2, start: P2, end: P2e, fs: 'ntfs', fstype: 'ntfs', label: 'Windows', os: 'Windows' },
    { name: 'sda3', num: 3, start: P3, end: P3e, fs: 'ext4', fstype: 'ext4', label: '', os: 'Zorin OS 17' },
  ],
};
const sp = spaces(uefi);
eq('spaces: the free region, Windows, Zorin, the whole disk (never the EFI partition)', sp.map((x) => x.key), ['part:2', 'part:3', `free:${P3e + 1}`, 'disk']);
const zor = sp.find((x) => x.key === 'part:3');
ok('a replaced partition joins the free space after it', zor.bytes > 93 * GIB && gapOf(uefi, zor).end === freeGaps(uefi, { parts: {}, adds: [] })[0].end);
for (const id of TEMPLATES) {
  for (const s of sp) {
    for (const R of [2 * GIB, 64 * GIB]) {
      const r = applyTemplate(uefi, s, id, R);
      const tag = `uefi ${id} in ${s.key} R=${R / GIB}`;
      if (s.bytes < TEMPLATE_MIN[id]) { ok(`${tag}: refused`, !r.ok && r.why.code === 'tpl.tooSmall'); continue; }
      ok(`${tag}: made`, r.ok, JSON.stringify(r.why));
      if (!r.ok) continue;
      const rv = review(uefi, r.manual, r.swapFile);
      eq(`${tag}: passes the editor's checks`, rv.errors, []);
      if (s.kind !== 'disk') {
        eq(`${tag}: keeps the EFI partition as it is`, r.manual.parts[1], { act: 'use', mount: '/boot/efi', format: false, fs: 'vfat' });
        ok(`${tag}: no new EFI partition`, !r.manual.adds.some((a) => a.mount === '/boot/efi'));
      } else {
        ok(`${tag}: whole disk: every partition deleted, a new EFI partition first`, [1, 2, 3].every((k) => r.manual.parts[k].act === 'delete') && r.manual.adds[0].mount === '/boot/efi');
      }
      if (s.kind === 'part') {
        eq(`${tag}: only that partition goes`, Object.entries(r.manual.parts).filter(([, c]) => c.act === 'delete').map(([k]) => Number(k)), [s.num]);
        ok(`${tag}: its name must be typed`, rv.typed.includes(s.part.name) && rv.typed.length === 1);
      }
      if (s.kind === 'free') eq(`${tag}: free space: nothing to type`, rv.typed, []);
      // the new partitions are inside the space, in order, aligned, the last ending at its end
      const g = gapOf(uefi, s);
      const adds = r.manual.adds;
      ok(`${tag}: inside the space and in order`, adds[0].start === g.start && adds.every((a, i) => a.end >= a.start && (i === 0 || a.start === adds[i - 1].end + 1)) && adds[adds.length - 1].end === g.end);
      ok(`${tag}: 1 MiB aligned`, adds.every((a) => a.start % S === 0 && (a.end + 1) % S === 0));
    }
  }
}
// editable afterwards: a template is only a starting point
let t = applyTemplate(uefi, sp.find((x) => x.kind === 'free'), 'home', 8 * GIB);
const homeAt = t.manual.adds.findIndex((a) => a.mount === '/home');
let m2 = editAdded(uefi, t.manual, homeAt, '/srv', 'ext4');
eq('edited: /home became /srv', m2.adds[homeAt].mount, '/srv');
eq('edited: still a valid plan', review(uefi, m2, 0).errors, []);
m2 = setPart(uefi, m2, 3, { act: 'use', mount: '/home', format: false });
eq('edited: Zorin kept as /home', m2.parts[3], { act: 'use', mount: '/home', format: false, fs: 'ext4' });
eq('edited: plan still valid, nothing to type for a kept /home', [review(uefi, m2, 0).errors, review(uefi, m2, 0).typed], [[], []]);

// BIOS, GPT, #333's layout on 128 GB: bios_grub 1 MiB, ESP 513 MiB (Zorin's, unused on BIOS), Zorin 93 GB, two data partitions
const B = (k) => k * S;
const b333 = {
  name: 'sda', lsec: 512, first: 34, last: Math.floor(128 * GB / 512) - 34, tableTag: 't2', firmware: 'bios', fsAvail: ['ext4'],
  parts: [
    { name: 'sda1', num: 1, start: B(1), end: B(2) - 1, biosboot: true, fs: '', fstype: '', label: '' },
    { name: 'sda2', num: 2, start: B(2), end: B(515) - 1, esp: true, fs: 'vfat', fstype: 'vfat', label: '' },
    { name: 'sda3', num: 3, start: B(515), end: B(515) + 93 * SG - 1, fs: 'ext4', fstype: 'ext4', label: '', os: 'Zorin OS 17' },
    { name: 'sda4', num: 4, start: B(515) + 93 * SG, end: B(515) + 103 * SG - 1, fs: 'ext4', fstype: 'ext4', label: 'data' },
    { name: 'sda5', num: 5, start: B(515) + 103 * SG, end: B(515) + 113 * SG - 1, fs: 'ext4', fstype: 'ext4', label: 'media' },
  ],
};
const bsp = spaces(b333);
eq('BIOS spaces: never the bios_grub or EFI partition', bsp.filter((x) => x.kind === 'part').map((x) => x.num), [3, 4, 5]);
t = applyTemplate(b333, bsp.find((x) => x.key === 'part:3'), 'home', 4 * GIB);
ok('BIOS: Separate /home in Zorin\'s 93 GiB', t.ok, JSON.stringify(t.why));
let rv = review(b333, t.manual, t.swapFile);
eq('BIOS: valid plan', rv.errors, []);
ok('BIOS: the bios_grub and EFI partitions are left alone', !t.manual.parts[1] && !t.manual.parts[2]);
ok('BIOS: no new bios_grub or EFI partition', !t.manual.adds.some((a) => a.mount === 'bios_grub' || a.mount === '/boot/efi'));
eq('BIOS: only sda3 is typed', rv.typed, ['sda3']);
ok('BIOS: the boot code write is listed', rv.changes.some((c) => c.kind === 'bootcode'));
eq('BIOS: data partitions untouched', [t.manual.parts[4], t.manual.parts[5]], [undefined, undefined]);
// whole disk on BIOS: a new 1 MiB bios_grub first
t = applyTemplate(b333, bsp.find((x) => x.kind === 'disk'), 'server', 16 * GIB);
ok('BIOS whole disk: server', t.ok && t.manual.adds[0].mount === 'bios_grub' && t.manual.adds[0].end - t.manual.adds[0].start + 1 === S);
eq('BIOS whole disk: valid', review(b333, t.manual, t.swapFile).errors, []);
eq('BIOS whole disk: every erased partition\'s name is typed, the empty bios_grub too', review(b333, t.manual, t.swapFile).typed, ['sda1', 'sda2', 'sda3', 'sda4', 'sda5']);
// a small free space
const tiny = { ...b333, last: B(515) + 113 * SG + 30 * SG };
const free30 = spaces(tiny).find((x) => x.kind === 'free');
eq('30 GiB free: Separate /home refused', applyTemplate(tiny, free30, 'home', 4 * GIB).why.code, 'tpl.tooSmall');
eq('30 GiB free: Simple fits and is valid', review(tiny, applyTemplate(tiny, free30, 'simple', 4 * GIB).manual, 2048).errors, []);

// ---- a blank disk (0.8.10.1): no table, install-disks gives the new GPT's usable area (first 34, last total-34) ----
const blankDisk = (bytes, firmware) => {
  const total = Math.floor(bytes / 512);
  return { name: 'vdb', path: '/dev/vdb', size: bytes, lsec: 512, first: 34, last: total - 34, ptable: 'none', manualOk: true,
    tableTag: `blank-512-${total}-00000000`, firmware, fsAvail: ['ext4'], parts: [] };
};
for (const fw of ['uefi', 'bios']) {
  const d40 = blankDisk(40 * GIB, fw);
  const sp = spaces(d40);
  eq(`blank 40 GiB ${fw}: one space, the whole disk as free space`, sp.map((x) => [x.kind, x.start]), [['free', S]]);
  const simple = applyTemplate(d40, sp[0], 'simple', 4 * GIB);
  ok(`blank 40 GiB ${fw}: Simple fits`, simple.ok, JSON.stringify(simple.why));
  eq(`blank 40 GiB ${fw}: Simple makes its boot partition first`, simple.manual.adds.map((a) => a.mount), fw === 'uefi' ? ['/boot/efi', '/'] : ['bios_grub', '/']);
  const rs = review(d40, simple.manual, simple.swapFile);
  eq(`blank 40 GiB ${fw}: Simple is valid`, rs.errors, []);
  eq(`blank 40 GiB ${fw}: the new table is the first write, nothing to type`, [rs.changes[0].kind, rs.typed], ['newTable', []]);
  eq(`blank 40 GiB ${fw}: Separate /home needs 50 GiB`, applyTemplate(d40, sp[0], 'home', 4 * GIB).why.code, 'tpl.tooSmall');
  const d160 = blankDisk(160 * GIB, fw);
  for (const id of ['home', 'server']) {
    const t = applyTemplate(d160, spaces(d160)[0], id, 4 * GIB);
    ok(`blank 160 GiB ${fw}: ${id} fits`, t.ok, JSON.stringify(t.why));
    eq(`blank 160 GiB ${fw}: ${id} is valid`, review(d160, t.manual, t.swapFile).errors, []);
    const f = planFields(d160, t.manual, {});
    eq(`blank 160 GiB ${fw}: ${id} plan = new partitions only, the blank tag`, [f.tableTag, f.delete, f.typed, Object.keys(f).filter((k) => k.endsWith('Part'))],
      [d160.tableTag, '', {}, []]);
    ok(`blank 160 GiB ${fw}: ${id} starts at 1 MiB and ends inside the usable area`, t.manual.adds[0].start === S && t.manual.adds.at(-1).end <= d160.last);
  }
}

console.log(fails ? `installer-templates-test: ${fails} of ${n} FAILED` : `installer-templates-test: ok (${n} checks)`);
process.exit(fails ? 1 : 0);
