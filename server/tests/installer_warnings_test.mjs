// node tests/installer_warnings_test.mjs — apps/installer/warningsmodel.js: the Windows warnings W1–W4 (study §c2).
// Only what install-disks sent is shown; Continue stays disabled until every warning has its own tick; a re-scan
// with another table tag or other warnings asks again; the plan's acks are exactly the disk's warnings.
import assert from 'node:assert/strict';
import { WARNINGS, warningsFor, hasWarnings, ackKey, ackState, syncAcks, toggleAck, isAcked, allAcked, acksForPlan } from '../../apps/installer/warningsmodel.js';

const disk = {
  name: 'sda', tableTag: 'tag-1', warnings: ['W1', 'W2', 'W3', 'W4'],
  parts: [
    { name: 'sda1', fstype: 'vfat', esp: true },
    { name: 'sda3', fstype: 'BitLocker', win: 'encrypted', enc: 'bitlocker', hib: null, dirty: null },
    { name: 'sda4', fstype: 'ntfs', win: 'recovery', enc: '', hib: 0, dirty: 0 },
    { name: 'sda5', fstype: 'ntfs', win: 'data', enc: '', hib: 1, dirty: null },
    { name: 'sda6', fstype: 'ntfs', win: 'unknown', enc: '', hib: null, dirty: 1 },
    { name: 'sda7', fstype: 'ext4' },
  ],
};

assert.deepEqual(WARNINGS.map((w) => w.id), ['W1', 'W2', 'W3', 'W4']);

// what each warning is about
{
  const w = warningsFor(disk);
  assert.deepEqual(w.map((x) => x.id), ['W1', 'W2', 'W3', 'W4']);
  assert.deepEqual(w.map((x) => x.key), ['bitlocker', 'autoEncrypt', 'hibernated', 'dirty']);
  assert.deepEqual(w[0].parts, ['sda3']);                 // BitLocker: its state couldn't be read, W1 covers it
  assert.deepEqual(w[1].parts, []);
  assert.deepEqual(w[2].parts, ['sda5', 'sda6']);          // hibernated, and one that couldn't be checked
  assert.equal(w[2].unknown, true);
  assert.deepEqual(w[3].parts, ['sda5', 'sda6']);
  assert.equal(w[3].unknown, true);
  assert.ok(hasWarnings(disk));
}

// only the root side's list: the UI never adds a warning, and ignores ids it doesn't know
{
  assert.deepEqual(warningsFor({ ...disk, warnings: ['W3'] }).map((x) => x.id), ['W3']);
  assert.deepEqual(warningsFor({ ...disk, warnings: ['W9', 'bitlocker', 'W2'] }).map((x) => x.id), ['W2']);
  assert.deepEqual(warningsFor({ ...disk, warnings: undefined }), []);
  assert.deepEqual(warningsFor(null), []);
  assert.deepEqual(warningsFor({ name: 'sdb', warnings: 'W1' }), []);
  assert.ok(!hasWarnings({ name: 'sdb', warnings: [], parts: [] }));
  // a plain hibernated part, nothing unknown
  const w = warningsFor({ name: 'sdc', warnings: ['W3'], parts: [{ name: 'sdc1', win: 'windows', enc: '', hib: 1, dirty: 0 }] });
  assert.deepEqual(w[0].parts, ['sdc1']);
  assert.equal(w[0].unknown, false);
}

// Continue stays disabled until every warning is ticked, one by one
{
  let s = ackState(disk);
  assert.equal(allAcked(disk, s), false);
  assert.equal(acksForPlan(disk, s), null);
  for (const id of ['W4', 'W1', 'W3']) {
    s = toggleAck(s, disk, id, true);
    assert.equal(allAcked(disk, s), false, `still missing one after ${id}`);
  }
  s = toggleAck(s, disk, 'W2', true);
  assert.equal(allAcked(disk, s), true);
  assert.deepEqual(acksForPlan(disk, s), ['W1', 'W2', 'W3', 'W4']);   // the disk's order, whatever the tick order
  // unticking one disables it again
  s = toggleAck(s, disk, 'W3', false);
  assert.equal(allAcked(disk, s), false);
  assert.equal(isAcked(s, disk, 'W3'), false);
  assert.equal(isAcked(s, disk, 'W1'), true);
  s = toggleAck(s, disk, 'W3', true);
  s = toggleAck(s, disk, 'W3', true);                                // twice: still once
  assert.deepEqual(s.ids.filter((x) => x === 'W3'), ['W3']);
  // a warning the disk doesn't have can't be ticked
  const t = toggleAck(ackState({ ...disk, warnings: ['W1'] }), { ...disk, warnings: ['W1'] }, 'W4', true);
  assert.deepEqual(t.ids, []);

  // a new tableTag (re-scan, changed disk) resets everything
  const rescanned = { ...disk, tableTag: 'tag-2' };
  assert.notEqual(ackKey(rescanned), ackKey(disk));
  assert.equal(allAcked(rescanned, s), false);
  assert.equal(acksForPlan(rescanned, s), null);
  assert.deepEqual(syncAcks(s, rescanned).ids, []);
  assert.equal(syncAcks(s, disk), s);                                // same reading: kept
  // the same tag but a new warning (Windows hibernated since): asks again
  assert.equal(allAcked({ ...disk, warnings: ['W1', 'W2', 'W3'] }, s), false);
  // another disk
  assert.equal(allAcked({ ...disk, name: 'sdb' }, s), false);
  // toggling on a stale state starts from scratch
  const fresh = toggleAck(s, rescanned, 'W1', true);
  assert.deepEqual(fresh.ids, ['W1']);
}

// a disk without warnings: nothing to tick, Continue allowed, acks empty
{
  const clean = { name: 'sdd', tableTag: 'x', warnings: [], parts: [{ name: 'sdd1', win: 'data', enc: '', hib: 0, dirty: 0 }] };
  assert.equal(allAcked(clean, null), true);
  assert.deepEqual(acksForPlan(clean, null), []);
  assert.equal(allAcked(disk, null), false);
  assert.equal(isAcked(null, disk, 'W1'), false);
}

console.log('installer-warnings-test: ok');
