// diskicon_test.mjs — what a disk's icon on the desktop says (sdk/diskicon.js, GitHub #410): its kind, and the system on
// it only when lord.disks.list() (partition types and labels) says so. Also that every drawing sdk/placeicons.jsx names
// is there, as its source (assets/brand/desktop) and its picture (assets/icons/desktop), and brings no picture from
// elsewhere.
import assert from 'node:assert';
import fs from 'node:fs';
import { diskIconOf } from '../../sdk/diskicon.js';

const G = 1e9, M = '/media/ana/';
const ESP = 'c12a7328-f81f-11d2-ba4b-00a0c93ec93b', BASIC = 'ebd0a0a2-b9e5-4433-87c0-68b6b72699c7', RECOVERY = 'de94bba4-06d1-4d40-a16a-bfd50179d6ac', LINUX = '0fc63daf-8483-4772-8e79-3d69d8477de4';
let at = 0;
const part = (fstype, size, o = {}) => ({ name: `p${++at}`, fstype, size, start: at * 1000, label: '', partlabel: '', parttype: '', mountpoint: '', reserved: false, ...o });
const disk = (partitions, o = {}) => ({ name: 'd', transport: 'nvme', removable: false, size: 500 * G, partitions, ...o });
const of = (d, name) => { const r = diskIconOf([null, d], M + name); return [r.kind, r.internal, r.system, r.name]; };
const plain = (kind) => [kind, kind === 'internal', null, ''];
let n = 0;
const eq = (what, got, want) => { assert.deepEqual(got, want, what); n++; };

// kinds
const one = (o, p = {}) => disk([part('exfat', 10 * G, { mountpoint: `${M}x`, ...p })], o);
eq('nvme', of(one({}), 'x'), plain('internal'));
eq('a small USB disk is a stick', of(one({ transport: 'usb', removable: true, size: 64 * G }), 'x'), plain('stick'));
eq('a large one a disk', of(one({ transport: 'usb', removable: true, size: 2000 * G }), 'x'), plain('external'));
eq('memory card', of(one({ transport: 'mmc', removable: true, size: 64 * G }), 'x'), plain('card'));
eq('disc without a table', of({ name: 'sr0', transport: 'optical', removable: true, size: G, fstype: 'udf', label: 'FILM', mountpoint: `${M}x`, partitions: [] }, 'x'), plain('optical'));
eq('image', of(one({ transport: 'loop' }), 'x'), plain('image'));
eq('a volume lord.disks does not list', diskIconOf([], `${M}x`, 'ext4'), { kind: 'external', internal: false, system: null, name: '' });
eq('an unlisted disc', diskIconOf(undefined, `${M}x`, 'iso9660').kind, 'optical');

// Windows: its Recovery partition, and only on C:
const win = disk([part('vfat', 1e8, { parttype: ESP }), part('', 16e6, { reserved: true }), part('ntfs', 200 * G, { parttype: BASIC, mountpoint: `${M}c` }),
  part('ntfs', 6e8, { parttype: RECOVERY, reserved: true }), part('ntfs', 200 * G, { parttype: BASIC, mountpoint: `${M}games` }), part('ext4', 90 * G, { parttype: LINUX, mountpoint: `${M}lin` })]);
eq('C:', of(win, 'c'), ['internal', true, 'windows', 'Windows']);
eq('D: has no mark', of(win, 'games'), plain('internal'));
eq('Linux beside it', of(win, 'lin'), ['internal', true, 'linux', 'Linux']);
eq('NTFS alone is not Windows', of(one({ transport: 'usb', removable: true, size: 64 * G }, { fstype: 'ntfs', label: 'Windows' }), 'x'), plain('stick'));
eq('MBR Recovery', of(disk([part('ntfs', 90 * G, { parttype: '0x7', mountpoint: `${M}c` }), part('ntfs', 5e8, { parttype: '0x27' })]), 'c')[2], 'windows');

// Linux
const lin = disk([part('vfat', 5e8, { parttype: ESP }), part('ext4', 1e9, { mountpoint: `${M}boot` }), part('btrfs', 90 * G, { mountpoint: `${M}root` }), part('ext4', 300 * G, { mountpoint: `${M}data` })]);
eq('/boot has no mark', of(lin, 'boot'), plain('internal'));
eq('the first with room', of(lin, 'root'), ['internal', true, 'linux', 'Linux']);
eq('data after it has none', of(lin, 'data'), plain('internal'));
eq('a data disk has none', of(one({}, { fstype: 'ext4' }), 'x'), plain('internal'));
eq('root by its partition type', of(one({}, { fstype: 'ext4', parttype: '4F68BCE3-E8CD-4DB1-96E7-FBCAF984B709' }), 'x')[2], 'linux');
const live = (label) => of(one({ transport: 'usb', removable: true, size: 16 * G }, { fstype: 'iso9660', label }), 'x').slice(2);
eq('live images', [live('Debian 13.1.0 amd64 n'), live('Fedora-WS-Live-42'), live('LORDOS'), live('Architecture'), live('FILM')],
  [['linux', 'Debian'], ['linux', 'Fedora'], ['lordos', 'LordOS'], [null, ''], [null, '']]);
eq('a FAT stick named so is a stick', of(one({ transport: 'usb', removable: true, size: 16 * G }, { fstype: 'vfat', label: 'ubuntu' }), 'x'), plain('stick'));

// macOS: the generic mark and its name
eq('macOS', of(disk([part('hfsplus', 90 * G, { mountpoint: `${M}mac` }), part('hfsplus', 6e8, { parttype: '426f6f74-0000-11aa-aa11-00306543ecac' })]), 'mac'), ['internal', true, 'other', 'macOS']);
eq('an APFS disk alone', of(one({}, { fstype: 'apfs' }), 'x'), plain('internal'));

// the drawings
const dir = new URL('../../assets/brand/desktop/', import.meta.url);
const png = new URL('../../assets/icons/desktop/', import.meta.url);
const want = ['home', ...['internal', 'external', 'stick', 'card', 'optical', 'image', 'network'].map((k) => `disk-${k}`), ...['windows', 'linux', 'lordos', 'other'].map((k) => `system-${k}`)].map((k) => `${k}.svg`).sort();
eq('every drawing, and no other', fs.readdirSync(dir).sort(), want);
eq('and its picture', fs.readdirSync(png).sort(), want.map((f) => f.replace('.svg', '.png')));
for (const f of want) {
  const s = fs.readFileSync(new URL(f, dir), 'utf8');
  eq(`${f}: square`, /viewBox="0 0 64 64"/.test(s), true);
  eq(`${f}: only plain shapes`, [...new Set([...s.matchAll(/<([a-zA-Z]+)/g)].map((m) => m[1]))].filter((t) => !['svg', 'defs', 'linearGradient', 'stop', 'rect', 'circle', 'path', 'g'].includes(t)), []);
  const b = fs.readFileSync(new URL(f.replace('.svg', '.png'), png));
  eq(`${f}: 256 px`, [b.readUInt32BE(16), b.readUInt32BE(20)], [256, 256]);
}
console.log(`diskicon-test: ${n} checks passed, 0 failed`);
