// diskmodel.js — reading install-disks' answer (server/src/install/install.c): one LOG line of JSON per disk.
// Pure logic (node tests/installer_disk_model_test.mjs).
//
// Before #280 a line that didn't parse was skipped as "plain text", so a healthy disk whose description the helper
// had cut (a GPT disk with seven partitions didn't fit its 1200-byte lines) vanished and the installer said there
// was no disk at all. Now a line that looks like a disk (it starts with "{") and doesn't parse, or parses into
// something that isn't a disk, is counted, and the Disk step says some disk couldn't be read.

const isNum = (v) => typeof v === 'number' && Number.isFinite(v) && v >= 0;
const isStr = (v) => typeof v === 'string';

// The fields the Disk step reads, with the shape it expects; anything else makes the line unreadable.
export function validDisk(d) {
  if (!d || typeof d !== 'object' || Array.isArray(d)) return false;
  if (!isStr(d.name) || !d.name || !isStr(d.path) || !isNum(d.size)) return false;
  if (!isStr(d.model) || !isStr(d.vendor) || !isStr(d.transport)) return false;
  if (typeof d.usable !== 'boolean' || typeof d.removable !== 'boolean' || !Array.isArray(d.parts)) return false;
  return d.parts.every((p) => p && typeof p === 'object' && isStr(p.name) && isStr(p.fstype) && isStr(p.label) && isNum(p.size));
}

// A collector for admin.run's onLog: add(line) for every line, then result() → { disks, unreadable }.
export function diskCollector() {
  const disks = [];
  let unreadable = 0;
  return {
    add(line) {
      const s = String(line);
      if (!s.trimStart().startsWith('{')) return;           // not a disk's line
      let d;
      try { d = JSON.parse(s); } catch (e) { unreadable++; return; }
      if (validDisk(d)) disks.push(d); else unreadable++;
    },
    result: () => ({ disks, unreadable }),
  };
}

// install-run's dry run (0.8.10, contract §5): one "write {json}" LOG line per write, in the order it would
// happen. A collector for admin.run's onLog: add(line), then result() → { writes: [{ op, … }], unreadable }.
// Only known ops with string/number fields, each with the fields its sentence needs (dryMessage), are kept;
// anything else counts as unreadable, so the preview never hides a write it couldn't read. Every op and table
// layout install.c's dry_run() can say must be here: tests/installer_disk_model_test.mjs reads install.c and
// fails on one that isn't (before, "wipe" and the erase plan's layout line turned Install off on every erase).
export const DRY_OPS = ['wipe', 'table', 'format', 'copy', 'fstab', 'bootcode', 'biosgrub', 'efi', 'nvram', 'swapfile'];
// the erase plan's new table, one sentence per layout (INSTALL_BIOS: x86-64 adds the BIOS boot partition)
export const DRY_LAYOUTS = { 'efi+root': 'installer.dry.layoutEfi', 'biosboot+efi+root': 'installer.dry.layoutBios' };

const ident = (x) => String(x);
const cmdOf = (argv) => argv.map((x) => String(x).replace(/^\/usr\/s?bin\//, '')).join(' ');
const has = (w, ...ks) => ks.every((k) => (isStr(w[k]) && w[k] !== '') || isNum(w[k]));
const hasArgv = (w) => Array.isArray(w.argv) && w.argv.length > 1;

// One write in words: { key, vars } for t(), or null when the write lacks what its sentence needs. fmt formats
// for the screen: fs (a file system's name), mount (a mount point or "swap"), role (a plan role), bytes.
export function dryMessage(w, fmt = {}) {
  const fs = fmt.fs || ident, mount = fmt.mount || ident, role = fmt.role || ident, bytes = fmt.bytes || ident;
  if (!w || typeof w !== 'object') return null;
  switch (w.op) {
    case 'wipe':
      return hasArgv(w) ? { key: 'installer.dry.wipe', vars: { dev: String(w.argv[w.argv.length - 1]), cmd: cmdOf(w.argv) } } : null;
    case 'table':
      if (hasArgv(w)) return { key: 'installer.dry.table', vars: { cmd: cmdOf(w.argv) } };
      return has(w, 'layout', 'dev') && Object.prototype.hasOwnProperty.call(DRY_LAYOUTS, w.layout)
        ? { key: DRY_LAYOUTS[w.layout], vars: { dev: w.dev } } : null;
    case 'format':
      if (!has(w, 'dev', 'fs', 'role')) return null;
      return w.erases ? { key: 'installer.dry.formatErases', vars: { dev: w.dev, fs: fs(w.fs), mount: role(w.role), erases: String(w.erases) } }
        : { key: 'installer.dry.format', vars: { dev: w.dev, fs: fs(w.fs), mount: role(w.role) } };
    case 'copy': return has(w, 'dev') ? { key: 'installer.dry.copy', vars: { dev: w.dev } } : null;
    case 'fstab': return has(w, 'dev', 'mount') && isStr(w.fs) ? { key: 'installer.dry.fstab', vars: { dev: w.dev, mount: mount(w.mount), fs: fs(w.fs) } } : null;
    case 'bootcode': return has(w, 'dev', 'length') ? { key: 'installer.dry.bootcode', vars: { dev: w.dev, length: String(w.length) } } : null;
    case 'biosgrub': return has(w, 'dev', 'bytes') ? { key: 'installer.dry.biosgrub', vars: { dev: w.dev, size: bytes(Number(w.bytes)) } } : null;
    case 'efi': return has(w, 'dev', 'folder') ? { key: 'installer.dry.efi', vars: { dev: w.dev, folder: w.folder } } : null;
    case 'nvram': return has(w, 'entry') ? { key: 'installer.dry.nvram', vars: { entry: w.entry } } : null;
    case 'swapfile': return has(w, 'mib') ? { key: 'installer.dry.swapfile', vars: { size: bytes(Number(w.mib) * 1024 * 1024) } } : null;
    default: return null;
  }
}

// What install-run says that the person has to know, beside its steps: status codes (assets/locales/*/status.json). On a
// computer with a 32-bit EFI only: LordOS's boot loader isn't, or won't be, where that firmware looks. The first is said by
// the dry run too, before anything is written; both when the install is done.
const NOTICES = ['install.efi32BootTaken', 'install.efi32CopyFailed'];
export const noticeOf = (line) => NOTICES.find((c) => String(line).trim() === c) || null;

export function dryCollector() {
  const writes = [], notices = [];
  let unreadable = 0;
  return {
    add(line) {
      const n = noticeOf(line);
      if (n && !notices.includes(n)) notices.push(n);
      const m = /^\s*write\s+(\{.*\})\s*$/.exec(String(line));
      if (!m) return;
      let w;
      try { w = JSON.parse(m[1]); } catch (e) { unreadable++; return; }
      const flat = w && typeof w === 'object' && !Array.isArray(w)
        && Object.entries(w).every(([k, v]) => (k === 'argv' ? Array.isArray(v) && v.every(isStr) : isStr(v) || isNum(v)));
      if (flat && DRY_OPS.includes(w.op) && dryMessage(w)) writes.push(w); else unreadable++;
    },
    result: () => ({ writes, unreadable, notices }),
  };
}

// install-disks names what holds a busy disk (#333): busy = { part, how: 'mount'|'swap'|'holder', at }. For the free
// and manual reasons "install.free.busy"/"install.manual.busy", the key and variables of a sentence that names the
// partition and the holder; null for any other reason, or a busy field of an unknown shape (the generic text stays).
const BUSY_KEYS = { mount: 'installer.disk.busyMount', swap: 'installer.disk.busySwap', holder: 'installer.disk.busyHolder' };
export function busyReason(d, why) {
  if (why !== 'install.free.busy' && why !== 'install.manual.busy') return null;
  const b = d && d.busy;
  if (!b || typeof b !== 'object' || !isStr(b.part) || !b.part || !isStr(b.how) || !isStr(b.at)) return null;
  const key = Object.prototype.hasOwnProperty.call(BUSY_KEYS, b.how) ? BUSY_KEYS[b.how] : null;
  return key ? { key, vars: { part: b.part, at: b.at } } : null;
}
