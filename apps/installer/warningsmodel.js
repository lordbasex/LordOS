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
