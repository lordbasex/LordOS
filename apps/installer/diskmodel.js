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

// install-run's dry run (0.8.9.6.4, contract §5): one "write {json}" LOG line per write, in the order it would
// happen. A collector for admin.run's onLog: add(line), then result() → { writes: [{ op, … }], unreadable }.
// Only known ops with string/number fields are kept as they are; anything else counts as unreadable, so the
// preview never hides a write it couldn't read.
const DRY_OPS = ['table', 'format', 'copy', 'fstab', 'bootcode', 'biosgrub', 'efi', 'nvram', 'swapfile'];
export function dryCollector() {
  const writes = [];
  let unreadable = 0;
  return {
    add(line) {
      const m = /^\s*write\s+(\{.*\})\s*$/.exec(String(line));
      if (!m) return;
      let w;
      try { w = JSON.parse(m[1]); } catch (e) { unreadable++; return; }
      const flat = w && typeof w === 'object' && !Array.isArray(w)
        && Object.entries(w).every(([k, v]) => (k === 'argv' ? Array.isArray(v) && v.every(isStr) : isStr(v) || isNum(v)));
      if (flat && DRY_OPS.includes(w.op)) writes.push(w); else unreadable++;
    },
    result: () => ({ writes, unreadable }),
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
