// Backups' exclusions from the file dialog or typed (#200), from server/: node tests/backup_model_test.mjs
import assert from 'node:assert/strict';
import { exclusionFor, addExclusion, restoreTarget, baseName, MAX_RESTORE, within, destPlace, openSafes, lastDays } from '../../apps/backup/model.js';
import { refuseCloud } from '../../sdk/filepickermodel.js';

const H = '/home/u';
// the dialog gives absolute paths: inside the home folder they become relative to it
assert.deepEqual(exclusionFor('/home/u/Videos/Large', H), { rel: 'Videos/Large' });
assert.deepEqual(exclusionFor('/home/u/Videos/', `${H}/`), { rel: 'Videos' });
// typed: "~/…" or relative, extra slashes dropped
assert.deepEqual(exclusionFor('~/Music', H), { rel: 'Music' });
assert.deepEqual(exclusionFor('  Videos//Large/ ', H), { rel: 'Videos/Large' });
assert.deepEqual(exclusionFor('.cache/x', H), { rel: '.cache/x' });
// nothing typed
assert.equal(exclusionFor('', H), null);
assert.equal(exclusionFor('   ', H), null);
assert.equal(exclusionFor(undefined, H), null);
// outside the backed-up folder: another user's home, a disk, a look-alike prefix, "." or ".."
for (const p of ['/home/u2/Videos', '/media/u/Disk/x', '/', '/etc', '../u2', 'a/../../b', './Videos', '~/../x', '/home/u/../u2'])
  assert.deepEqual(exclusionFor(p, H), { error: 'backup.excludeOutside' }, p);
assert.deepEqual(exclusionFor('/x', ''), { error: 'backup.excludeOutside' });
// the home folder itself
for (const p of ['/home/u', '/home/u/', '~', '~/'])
  assert.deepEqual(exclusionFor(p, H), { error: 'backup.excludeHome' }, p);

// adding: once, in order; garbage in the saved list dropped
assert.deepEqual(addExclusion(['A'], 'B'), ['A', 'B']);
assert.deepEqual(addExclusion(['A', 'B'], 'A'), ['A', 'B']);
assert.deepEqual(addExclusion(undefined, 'A'), ['A']);
assert.deepEqual(addExclusion(['A', 3, ''], ''), ['A']);

// the destination dialog (cloud={false}): a Cloud account's folder, or one in it, is never chosen (#208)
assert.equal(refuseCloud({ pick: '/home/u/Cloud/Drive' }, H), null);
assert.equal(refuseCloud({ pick: '/home/u/Cloud/Drive/Backups' }, H), null);
assert.deepEqual(refuseCloud({ pick: '/home/u/Cloud' }, H), { pick: '/home/u/Cloud' });
assert.deepEqual(refuseCloud({ pick: '/media/u/Disk' }, H), { pick: '/media/u/Disk' });
assert.deepEqual(refuseCloud({ go: '/home/u/Cloud/Drive' }, H), { go: '/home/u/Cloud/Drive' });
assert.equal(refuseCloud(null, H), null);

// Restore with several rows picked (#231): one → its path (a string, as before), several → their paths, none → the folder
assert.equal(restoreTarget('', ['a.txt']), 'a.txt');
assert.equal(restoreTarget('Docs', ['a.txt']), 'Docs/a.txt');
assert.deepEqual(restoreTarget('Docs', ['a.txt', 'Sub', 'a.txt']), ['Docs/a.txt', 'Docs/Sub']);
assert.equal(restoreTarget('Docs', []), 'Docs');
assert.equal(restoreTarget('', []), null);
assert.equal(restoreTarget('', undefined), null);
// names that can't be one element of a path are dropped (lord-server refuses them anyway)
assert.deepEqual(restoreTarget('', ['..', '.', '', 'x/y', 'ok', 7, 'fine']), ['ok', 'fine']);
assert.equal(restoreTarget('D', ['..', 'ok']), 'D/ok');
assert.equal(restoreTarget('D', ['..']), 'D');
// at most what lord.backup.restore takes in one call
assert.equal(restoreTarget('', Array.from({ length: 100 }, (_, i) => `f${i}`)).length, MAX_RESTORE);
assert.equal(baseName('Docs/Sub/a.txt'), 'a.txt');
assert.equal(baseName(''), '');


// the Destination box: a disk's ✓ for its root and any folder inside it, and where the destination sits
{
  const D = '/media/u/HD08TB';
  assert.equal(within(D, D), true);
  assert.equal(within(`${D}/`, D), true);
  assert.equal(within(`${D}/backups`, D), true);
  assert.equal(within(`${D}/backups/a/`, `${D}/`), true);
  assert.equal(within('/media/u/HD08TB2', D), false);
  assert.equal(within('/media/u', D), false);
  assert.equal(within('', D), false);
  assert.equal(within(D, ''), false);
  const vols = [{ path: '/media/u/HD08TB', name: 'HD08TB' }, { path: '/media/u/HD08TB/inner', name: 'Inner' }, { path: '/media/u/USB', name: 'USB' }, null, { name: 'x' }];
  assert.equal(destPlace('', vols), null);
  assert.equal(destPlace(undefined, vols), null);
  assert.deepEqual(destPlace(`${D}/backups`, vols), { vol: vols[0], rel: 'backups' });
  assert.deepEqual(destPlace(`${D}/backups/x/`, vols), { vol: vols[0], rel: 'backups/x' });
  assert.deepEqual(destPlace(D, vols), { vol: vols[0], rel: '' });
  assert.deepEqual(destPlace(`${D}/inner/b`, vols), { vol: vols[1], rel: 'b' });
  assert.deepEqual(destPlace('/media/u/USB2/b', vols), { vol: null, rel: '' });
  assert.deepEqual(destPlace('/srv/b', undefined), { vol: null, rel: '' });
}

// the safes that were open, so not copied (docs/ENCRYPTED-DISKS.md section 9)
{
  const last = { ok: 1, safesOpen: [{ name: 'Papers', copied: 1790000000 }, { name: 'New', copied: 0 }] };
  assert.deepEqual(openSafes(last), [{ key: 'backup.safeOpen', name: 'Papers', copied: 1790000000 }, { key: 'backup.safeOpenNever', name: 'New', copied: 0 }]);
  assert.deepEqual(openSafes({ ...last, ok: -1 }).length, 2);         // stopped half way: still true
  assert.deepEqual(openSafes({ ...last, ok: 0 }), []);                // it failed: that is what is said
  for (const l of [null, undefined, {}, { ok: 1 }, { ok: 1, safesOpen: 'x' }, { ok: 1, safesOpen: [null, {}, { name: '' }] }]) assert.deepEqual(openSafes(l), []);
  // the weekday says a date of the last six days; today and older ones have their own words
  const at = (y, m, d, h) => new Date(y, m, d, h).getTime() / 1000, now = at(2026, 11, 23, 9);
  assert.equal(lastDays(at(2026, 11, 23, 1), now), false);
  assert.equal(lastDays(at(2026, 11, 22, 23), now), true);
  assert.equal(lastDays(at(2026, 11, 17, 0), now), true);
  assert.equal(lastDays(at(2026, 11, 16, 23), now), false);
  assert.equal(lastDays(at(2026, 11, 24, 1), now), false);
}

console.log('backup-model-test: ok');
