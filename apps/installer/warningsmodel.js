// The Windows warnings of the installer (study §c2, "always say it"): which of W1–W4 apply to a disk and the person's
// "I have read this" for each. Pure logic, no text (warnings.jsx draws them with t()); node
// server/tests/installer_warnings_test.mjs.
//
// The root side (server/src/install/winprobe.c) decides the warnings: install-disks sends per disk
// `warnings: ["W1",…]` and per partition `win`, `enc`, `hib`, `dirty` (null = couldn't check). The UI never adds or
// drops one; it only shows them and collects acknowledgements. install-run checks the plan's `acks` against its own
// fresh detection, so a forged or stale list is refused there anyway.

// W1 BitLocker, W2 Windows may encrypt by itself, W3 hibernated / Fast Startup, W4 needs a disk check
export const WARNINGS = [
  { id: 'W1', key: 'bitlocker' },
  { id: 'W2', key: 'autoEncrypt' },
  { id: 'W3', key: 'hibernated' },
  { id: 'W4', key: 'dirty' },
];

const winPart = (p) => p && typeof p.win === 'string' && p.win !== '';
const encrypted = (p) => winPart(p) && p.enc === 'bitlocker';

// The partitions a warning is about, and whether one of them couldn't be checked (null from the root side).
function partsOf(disk, id) {
  const parts = Array.isArray(disk?.parts) ? disk.parts : [];
  if (id === 'W1') return { parts: parts.filter(encrypted).map((p) => p.name), unknown: false };
  if (id === 'W3' || id === 'W4') {
    const field = id === 'W3' ? 'hib' : 'dirty';
    const hit = parts.filter((p) => winPart(p) && !encrypted(p) && p[field] !== 0);
    return { parts: hit.map((p) => p.name), unknown: hit.some((p) => p[field] !== 1) };
  }
  return { parts: [], unknown: false };
}

// The warnings to show for a disk, in order: [{ id, key, parts: ['sda3'], unknown }]. Only what the root side sent.
export function warningsFor(disk) {
  const sent = Array.isArray(disk?.warnings) ? disk.warnings : [];
  return WARNINGS.filter((w) => sent.includes(w.id)).map((w) => ({ ...w, ...partsOf(disk, w.id) }));
}

export const hasWarnings = (disk) => warningsFor(disk).length > 0;

// Acknowledgements belong to one reading of one disk: its name, its table tag and the warnings it had. A re-scan that
// changes any of them asks again.
export const ackKey = (disk) => `${disk?.name || ''}|${disk?.tableTag || ''}|${warningsFor(disk).map((w) => w.id).join(',')}`;

export const ackState = (disk) => ({ key: ackKey(disk), ids: [] });

// The state for this disk: the same one while the key holds, a fresh one otherwise.
export const syncAcks = (state, disk) => (state && state.key === ackKey(disk) ? state : ackState(disk));

export function toggleAck(state, disk, id, on) {
  const s = syncAcks(state, disk);
  if (!warningsFor(disk).some((w) => w.id === id)) return s;
  const ids = s.ids.filter((x) => x !== id);
  return { key: s.key, ids: on ? [...ids, id] : ids };
}

export const isAcked = (state, disk, id) => !!state && state.key === ackKey(disk) && state.ids.includes(id);

// Continue (and Install) stay disabled until every warning shown has its own tick.
export const allAcked = (disk, state) => warningsFor(disk).every((w) => isAcked(state, disk, w.id));

// The plan's `acks`: exactly the disk's warnings, in order, once all are ticked; null while one isn't.
export const acksForPlan = (disk, state) => (allAcked(disk, state) ? warningsFor(disk).map((w) => w.id) : null);

// ---- a MacBook Pro with a T1 chip (server/src/install/t1mac.h) ----
// install-disks sends `appleEfi: true` on those computers only. Their Touch Bar, camera and light sensor start from files
// on the EFI partition, so a plan that erases one (the whole disk, or that partition deleted or formatted in the
// Advanced editor) has a warning and a tick of its own; install-run refuses it without `eraseAppleEfi`.
// `erased`: the names of the partitions the manual plan erases (manualmodel.js review().typed).

// The EFI partitions the choice erases, or null when nothing has to be asked. [] = the whole disk.
export function efiErased(disk, mode, erased = []) {
  if (disk?.appleEfi !== true) return null;
  if (mode === 'erase') return [];
  if (mode !== 'manual') return null;
  const hit = (disk.parts || []).filter((p) => p.esp && erased.includes(p.name)).map((p) => p.name);
  return hit.length ? hit : null;
}

const fsOf = (p) => p.fs || p.fstype || '';

// Those files are on the computer's own disk. Is this one not expected to hold them: a USB disk, or a table that could be
// read (tableTag) without an EFI partition, nor a FAT one that could be it with another type? The tick is asked all the
// same; what the text may say changes. When it can't be told, false: the disk may be that one. The unattended install
// decides it alike (server/src/install/autoinstall.c t1_why).
export function efiElsewhere(disk) {
  if (disk?.transport === 'usb') return true;
  return !!disk?.tableTag && disk.esp === false && !(disk.parts || []).some((p) => p.esp || fsOf(p) === 'vfat');
}

// Is making room beside that computer's own system what to explain: its disk, no room, and a partition of its system there,
// which only that system can shrink?
export const macRoom = (disk) => disk?.appleEfi === true && !efiElsewhere(disk) && disk.freeWhy === 'install.free.noRoom'
  && (disk.parts || []).some((p) => ['apfs', 'hfsplus'].includes(fsOf(p)));

// What a tick answers to: this disk as it was read, this mode and these partitions. Any other choice asks again.
export function efiKey(disk, mode, erased) {
  const hit = efiErased(disk, mode, erased);
  return hit ? `${disk.name}|${disk.tableTag || ''}|${mode}|${hit.join(',')}` : '';
}

export const efiAcked = (disk, mode, erased, ack) => { const k = efiKey(disk, mode, erased); return !k || ack === k; };

// The plan's field: absent when nothing is asked, so the plan of any other computer is what it always was.
export const efiField = (disk, mode, erased, ack) => (efiKey(disk, mode, erased) && efiAcked(disk, mode, erased, ack) ? { eraseAppleEfi: true } : {});
