// node tests/installer_disk_model_test.mjs — apps/installer/diskmodel.js, GitHub #280: install-disks' lines. A disk
// line that doesn't parse (the helper used to cut a seven-partition disk's JSON at 1200 bytes) is counted as
// unreadable instead of vanishing silently, so the Disk step can say so instead of "No disk to install on was found".
import assert from 'node:assert/strict';
import { readFileSync, readdirSync } from 'node:fs';
import { diskCollector, validDisk, busyReason, dryCollector, dryMessage, noticeOf, DRY_OPS, DRY_LAYOUTS } from '../../apps/installer/diskmodel.js';

const part = (i) => ({ name: `sda${i}`, fstype: 'ext4', label: '', size: 1e9, num: i, start: 2048, end: 4096, esp: false, fs: 'ext4' });
const disk = (parts) => ({ name: 'sda', path: '/dev/sda', size: 256060514304, model: 'SanDisk', vendor: 'ATA', transport: 'sata',
  removable: false, usable: true, ptable: 'gpt', freeOk: false, manualOk: true, parts });

{
  const c = diskCollector();
  const whole = JSON.stringify(disk([1, 2, 3, 4, 5, 6, 7].map(part)));
  c.add(whole);
  c.add('a progress line, not a disk');
  c.add(whole.slice(0, 1000));                                    // #280: cut by the helper
  c.add(JSON.stringify({ name: 'sdb' }));                          // parses, but isn't a disk
  c.add('{"name":"sdc","path":"/dev/sdc","size":-1,"model":"","vendor":"","transport":"","removable":false,"usable":true,"parts":[]}');
  const { disks, unreadable } = c.result();
  assert.equal(disks.length, 1);
  assert.equal(disks[0].parts.length, 7);
  assert.equal(unreadable, 3);
}

// the helper's stand-in for a disk with more partitions than a line holds: listed, unusable, with its reason
{
  const c = diskCollector();
  c.add('{"name":"sda","path":"/dev/sda","size":100,"model":"m","vendor":"v","transport":"sata","removable":false,"usable":false,'
    + '"freeOk":false,"manualOk":false,"parts":[],"listWhy":"install.diskTooManyParts"}');
  const { disks, unreadable } = c.result();
  assert.equal(unreadable, 0);
  assert.equal(disks[0].listWhy, 'install.diskTooManyParts');
}

assert.equal(validDisk(null), false);
assert.equal(validDisk([]), false);
assert.equal(validDisk({ ...disk([part(1)]), parts: [{ name: 'sda1' }] }), false);
// #333 (two disks, booted from Ventoy): "in use" names the partition and what holds it
{
  const d = { ...disk([part(1)]), busy: { part: 'sdb1', how: 'mount', at: '/media/lord/PrimeOS' } };
  assert.deepEqual(busyReason(d, 'install.manual.busy'), { key: 'installer.disk.busyMount', vars: { part: 'sdb1', at: '/media/lord/PrimeOS' } });
  assert.deepEqual(busyReason(d, 'install.free.busy'), { key: 'installer.disk.busyMount', vars: { part: 'sdb1', at: '/media/lord/PrimeOS' } });
  assert.equal(busyReason(d, 'install.free.noRoom'), null);                       // other reasons keep their own text
  assert.equal(busyReason(disk([]), 'install.manual.busy'), null);                 // an older helper: the generic text
  assert.equal(busyReason({ ...d, busy: { part: 'sdb1', how: 'lock', at: 'x' } }, 'install.manual.busy'), null);
  assert.equal(busyReason({ ...d, busy: { part: 'sdb1', how: 'toString', at: 'x' } }, 'install.manual.busy'), null);
  assert.equal(busyReason({ ...d, busy: 'sdb1' }, 'install.manual.busy'), null);
  assert.equal(busyReason({ ...d, busy: { part: 'sdc1', how: 'holder', at: 'ventoy' } }, 'install.manual.busy').key, 'installer.disk.busyHolder');
  assert.equal(busyReason({ ...d, busy: { part: 'sdb5', how: 'swap', at: '' } }, 'install.free.busy').key, 'installer.disk.busySwap');
}

// ---- the dry run (0.8.10.2): every op and table layout install.c's dry_run() can say is readable and has its sentence.
// Before, "wipe" and the erase plan's layout line weren't known, so every erase install had Install turned off; the
// C test's golden lists and this file's fixtures had never covered the erase plan.
{
  const here = new URL('.', import.meta.url);
  const csrc = readFileSync(new URL('../src/install/install.c', here), 'utf8');
  // from dry_n (dry_line, dry_argv, dry_format) to the end of dry_run()
  const a = csrc.indexOf('static int dry_n;'), b = csrc.indexOf('static void dry_run(const Plan *pl)');
  const body = csrc.slice(a, csrc.indexOf('\n}\n', b));
  assert.ok(a > 0 && b > a && body.length > 1000, 'dry_run() found in install.c');
  const ops = new Set([...body.matchAll(/dry_argv\("([a-z]+)"/g)].map((m) => m[1]));
  for (const m of body.matchAll(/\\"op\\":\\"([a-z]+)\\"/g)) ops.add(m[1]);
  assert.ok(ops.size >= 10, `install.c's ops were scanned (${[...ops]})`);
  for (const op of ops) assert.ok(DRY_OPS.includes(op), `install.c says op "${op}" but diskmodel.js doesn't read it`);
  // both INSTALL_BIOS branches, whichever architecture runs this test
  const lay = /\\"layout\\":[^\n]*INSTALL_BIOS \? "([^"]+)" : "([^"]+)"/.exec(body);
  assert.ok(lay, 'the erase layout line found');
  for (const l of [lay[1], lay[2]]) assert.ok(Object.prototype.hasOwnProperty.call(DRY_LAYOUTS, l), `layout "${l}" has its sentence`);

  // the exact lines of tests/install_plan_test.c's golden lists: erase on x86-64 and on arm64, manual on BIOS, free, UEFI
  const erase = (bios) => [
    { op: 'wipe', argv: ['/usr/sbin/wipefs', '-a', '/dev/sda'] },
    { op: 'table', argv: ['/usr/sbin/sgdisk', '--zap-all', '/dev/sda'] },
    { op: 'table', layout: bios ? lay[1] : lay[2], dev: '/dev/sda' },
    { op: 'format', dev: bios ? '/dev/sda2' : '/dev/sda1', fs: 'vfat', role: 'esp', erases: '' },
    { op: 'format', dev: bios ? '/dev/sda3' : '/dev/sda2', fs: 'ext4', role: 'root', erases: '' },
    { op: 'copy', dev: bios ? '/dev/sda3' : '/dev/sda2' },
    { op: 'swapfile', mib: 2048 },
    { op: 'efi', dev: bios ? '/dev/sda2' : '/dev/sda1', folder: 'EFI/BOOT' },
    ...(bios ? [{ op: 'bootcode', dev: '/dev/sda', offset: 0, length: 440 }] : []),
  ];
  const others = [
    { op: 'table', argv: ['/usr/sbin/sgdisk', '-d', '3', '-n', '3:1054720:42997759', '-t', '3:8304', '-c', '3:LordOS', '/dev/sda'] },
    { op: 'format', dev: '/dev/sda4', fs: 'swap', role: 'swap', erases: 'sda4' },
    { op: 'fstab', mount: '/home', dev: '/dev/sda5', fs: 'ext4' },
    { op: 'fstab', mount: '/boot/efi', dev: '/dev/sda1', fs: 'vfat' },
    { op: 'biosgrub', dev: '/dev/sda1', bytes: 1048576 },
    { op: 'efi', dev: '/dev/sda1', folder: 'EFI/LordOS' },
    { op: 'efi', dev: '/dev/sda1', folder: 'EFI/BOOT' },          // LordOS's copy where EFI/BOOT didn't exist (2026-12-21)
    { op: 'nvram', entry: 'LordOS' },
  ];
  const locales = new URL('../../assets/locales/', here);
  const strings = Object.fromEntries(readdirSync(locales).map((l) => [l, JSON.parse(readFileSync(new URL(`${l}/installer.json`, locales), 'utf8'))]));
  for (const list of [erase(true), erase(false), others]) {
    const c = dryCollector();
    for (const w of list) c.add(`write ${JSON.stringify(w)}`);
    const r = c.result();
    assert.equal(r.unreadable, 0, JSON.stringify(list));
    assert.equal(r.writes.length, list.length);
    for (const w of r.writes) {
      const m = dryMessage(w);
      assert.ok(m, `${w.op} has a sentence`);
      for (const [lang, s] of Object.entries(strings)) {
        const text = s[m.key.replace(/^installer\./, '')];
        assert.ok(typeof text === 'string' && text, `${lang}: ${m.key}`);
        for (const [, v] of text.matchAll(/\{(\w+)\}/g)) assert.ok(typeof m.vars[v] === 'string' && m.vars[v] !== '', `${lang}: ${m.key} {${v}} for ${JSON.stringify(w)}`);
      }
    }
  }
  assert.equal(dryMessage({ op: 'wipe', argv: ['/usr/sbin/wipefs', '-a', '/dev/sda'] }).vars.dev, '/dev/sda');
  assert.equal(dryMessage({ op: 'table', argv: ['/usr/sbin/sgdisk', '--zap-all', '/dev/sda'] }).vars.cmd, 'sgdisk --zap-all /dev/sda');

  // what the preview can't put in words is unreadable, never a blank line
  const c = dryCollector();
  c.add('write {"op":"table","dev":"/dev/sda"}');                          // neither a command nor a layout
  c.add('write {"op":"table","layout":"mbr+root","dev":"/dev/sda"}');      // a layout without its sentence
  c.add('write {"op":"wipe","dev":"/dev/sda"}');                           // no command
  c.add('write {"op":"copy"}');
  c.add('write {"op":"erase","dev":"/dev/sda"}');                          // an op the wizard doesn't know
  c.add('write {"op":"format","dev":"/dev/sda1","fs":"ext4","role":"root","erases":""}');
  assert.deepEqual([c.result().writes.length, c.result().unreadable], [1, 5]);
}
{
  // a computer with a 32-bit EFI: what install-run says the person has to know, in every language; no write, and nothing
  // unreadable, so Install stays available
  const c = dryCollector();
  c.add('write {"op":"nvram","entry":"LordOS"}');
  c.add('install.efi32BootTaken');
  c.add('install.efi32BootTaken');
  c.add('install.grubMetaWarning package=grub-efi-ia32');
  c.add('install.efi32BootTaken more');
  const r = c.result();
  assert.deepEqual([r.writes.length, r.unreadable, r.notices], [1, 0, ['install.efi32BootTaken']]);
  assert.equal(noticeOf('install.efi32CopyFailed'), 'install.efi32CopyFailed');
  assert.equal(noticeOf('progress bootloader 1 3'), null);
  assert.deepEqual(dryCollector().result().notices, []);
  const locales = new URL('../../assets/locales/', import.meta.url);
  for (const l of readdirSync(locales)) {
    const st = JSON.parse(readFileSync(new URL(`${l}/status.json`, locales), 'utf8')), er = JSON.parse(readFileSync(new URL(`${l}/errors.json`, locales), 'utf8'));
    for (const k of ['install.efi32BootTaken', 'install.efi32CopyFailed']) assert.ok(st[k] && st[k].includes('EFI/BOOT') && st[k].includes('LordOS'), `${l}: ${k}`);
    assert.ok(er['install.efi32Missing'], `${l}: install.efi32Missing`);
  }
}
console.log('installer-disk-model-test: ok');
