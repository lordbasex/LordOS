// diskicon.js — what a mounted disk is and which system is installed on it, for its icon on the desktop (GitHub #410;
// drawn by sdk/placeicons.jsx). Pure logic over lord.disks.list(), which Files and Disks already read: nothing on the
// disk is opened for this, so a system is named only when the partition table or a volume's label says so, and a disk
// that merely uses a system's format (an NTFS or exFAT stick) gets no mark. Tests: server/tests/diskicon_test.mjs.
//
//   diskIconOf(list, path, fs) → { kind, internal, system, name }
//     kind       'internal' | 'external' | 'stick' | 'card' | 'optical' | 'image'
//     internal   true for a disk inside the computer (Settings → Desktop icons → Internal disks)
//     system     the mark: 'windows' | 'linux' | 'lordos' | 'other' | null
//     name       the system's own name ("Debian", "macOS"), '' without one: names, the same in every language

// A USB disk is drawn as a stick up to this size: the kernel says neither which it is (many sticks report themselves as
// rotational, and a USB SSD as removable).
export const STICK_MAX = 300e9;
const ROOT_MIN = 4e9;                     // smaller: a /boot, never a whole system

const LINUX_FS = ['ext2', 'ext3', 'ext4', 'btrfs', 'xfs', 'f2fs'];
const DISC_FS = ['iso9660', 'udf'];
// Partition types (GPT GUIDs, MBR codes) as udev writes them (ID_PART_ENTRY_TYPE)
const ESP = ['c12a7328-f81f-11d2-ba4b-00a0c93ec93b', '0xef'];
const BIOS_BOOT = '21686148-6449-6e6f-744e-656564454649';
const WIN_RECOVERY = ['de94bba4-06d1-4d40-a16a-bfd50179d6ac', '0x27'];
const LINUX_ROOT = ['4f68bce3-e8cd-4db1-96e7-fbcaf984b709', 'b921b045-1df0-41c3-af44-4c6f280d3fae', '44479540-f297-41b2-9af7-d131d5f0458a',
  '69dad710-2ce4-4e3c-b16c-21a1d49abed3'];   // the Discoverable Partitions Specification's root: x86-64, arm64, x86, arm
const MAC_BOOT = ['426f6f74-0000-11aa-aa11-00306543ecac', '69646961-6700-11aa-aa11-00306543ecac', '52637672-7900-11aa-aa11-00306543ecac'];

// Names a system's installer or live image writes as the label, at its start: "Debian 13.1.0 amd64 n", "Fedora-WS-Live"
const NAMES = [['lordos', 'LordOS'], ['debian', 'Debian'], ['ubuntu', 'Ubuntu'], ['kubuntu', 'Kubuntu'], ['xubuntu', 'Xubuntu'], ['fedora', 'Fedora'],
  ['arch', 'Arch Linux'], ['opensuse', 'openSUSE'], ['linux mint', 'Linux Mint'], ['linuxmint', 'Linux Mint'], ['kali', 'Kali Linux'], ['manjaro', 'Manjaro'],
  ['endeavouros', 'EndeavourOS'], ['rocky', 'Rocky Linux'], ['almalinux', 'AlmaLinux'], ['centos', 'CentOS'], ['alpine', 'Alpine Linux'], ['nixos', 'NixOS'],
  ['pop_os', 'Pop!_OS'], ['zorin', 'Zorin OS']];
const nameIn = (label) => {
  const s = String(label || '').trim().toLowerCase();
  const hit = NAMES.find(([k]) => s.startsWith(k) && !/[a-z]/.test(s.slice(k.length, k.length + 1)));
  return hit ? hit[1] : '';
};

const type = (p) => String(p?.parttype || '').toLowerCase();
const fsOf = (p) => String(p?.fstype || '').toLowerCase();
const partsOf = (d) => (Array.isArray(d.partitions) && d.partitions.length ? d.partitions : [d]);
const linux = (name) => ({ system: name === 'LordOS' ? 'lordos' : 'linux', name: name || 'Linux' });
const NONE = { system: null, name: '' };

export function systemOf(disk, part) {
  const parts = [...partsOf(disk)].sort((a, b) => (a.start || 0) - (b.start || 0));
  const has = (types) => parts.some((p) => types.includes(type(p)));
  const fs = fsOf(part);
  if (LINUX_FS.includes(fs) || DISC_FS.includes(fs)) {
    const named = nameIn(part.label) || (LINUX_FS.includes(fs) ? nameIn(part.partlabel) : '');
    if (named) return linux(named);
  }
  if (LINUX_FS.includes(fs)) {
    if (LINUX_ROOT.includes(type(part))) return linux('');
    // a disk a computer starts from: its first Linux partition with room for a system
    const first = parts.find((p) => LINUX_FS.includes(fsOf(p)) && (p.size || 0) >= ROOT_MIN);
    return first === part && has([...ESP, BIOS_BOOT]) ? linux('') : NONE;
  }
  // Windows' own Recovery partition is there only where Windows was installed: C: is the first NTFS one that isn't it
  if (fs === 'ntfs') {
    const c = parts.find((p) => fsOf(p) === 'ntfs' && !p.reserved && !WIN_RECOVERY.includes(type(p)) && (p.size || 0) >= ROOT_MIN);
    return c === part && has(WIN_RECOVERY) ? { system: 'windows', name: 'Windows' } : NONE;
  }
  if ((fs === 'apfs' || fs === 'hfsplus') && has(MAC_BOOT) && !MAC_BOOT.includes(type(part))) return { system: 'other', name: 'macOS' };
  return NONE;
}

function kindOf(disk) {
  if (disk.transport === 'optical') return 'optical';
  if (disk.transport === 'loop') return 'image';
  if (disk.transport === 'mmc') return 'card';
  if (disk.transport === 'usb' || disk.removable) return (disk.size || 0) > STICK_MAX ? 'external' : 'stick';
  return 'internal';
}

export function diskIconOf(list, path, fs = '') {
  for (const d of list || []) {
    if (!d) continue;
    const p = partsOf(d).find((x) => x && x.mountpoint === path);
    if (!p) continue;
    const kind = kindOf(d);
    return { kind, internal: kind === 'internal', ...systemOf(d, p) };
  }
  // not a disk lord.disks lists (an encrypted volume, for one): shown as before, with the plain disk
  return { kind: DISC_FS.includes(fs) ? 'optical' : 'external', internal: false, ...NONE };
}
