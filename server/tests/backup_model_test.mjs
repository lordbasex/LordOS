// Backups' window without a screen: the exclusions from the file dialog or typed (#200), what a restore sends, and the jobs
// (docs/BACKUP-JOBS.md): what each destination says, what is saved and the marks of the tree. From server/: node tests/backup_model_test.mjs
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import * as M from '../../apps/backup/model.js';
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

// the disk itself refused to write: what to do is said (backup.card.noMore), and not for what has another reason
for (const [line, want] of [['backup.destUnwritable errno=EROFS', true], ['backup.destUnwritable errno=EIO', true], ['backup.createFailed path=/media/u/D%20x errno=EIO', true], ['backup.snapshotFailed errno=EROFS', true],
  ['backup.destUnwritable', false], ['backup.destUnwritable errno=EACCES', false], ['backup.noSpace', false], ['backup.createFailed path=errno=EIO errno=EPERM', false], ['fs.x errno=EIO', false], ['', false], [undefined, false]])
  assert.equal(M.takesNoMore(line), want, String(line));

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


// ---- jobs (docs/BACKUP-JOBS.md): what each destination says, from the fixture ----
{
  const NOW = 1798496460;
  const cases = JSON.parse(readFileSync(new URL('./fixtures/backup-status-jobs.json', import.meta.url), 'utf8'));
  const say = (k) => cases[k].config.jobs.flatMap((j) => j.dests.map((c) => M.destView(c, M.statusOf(cases[k].status, j.id, c.id), cases[k].status, NOW).key)).join();
  assert.equal(say('one'), 'ok');
  assert.equal(say('busy'), 'copying,locked,waiting,unlocking,away,full,partial,refused,ok,checking');
  for (const k of Object.keys(cases)) for (const j of cases[k].config.jobs) for (const c of j.dests) {
    const v = M.destView(c, M.statusOf(cases[k].status, j.id, c.id), cases[k].status, NOW);
    assert.ok(['ok', 'busy', 'warn', 'bad', 'off'].includes(v.tone) && v.key, `${k} ${c.path}`);
  }
  const find = (k, id) => { const j = cases[k].config.jobs.find((x) => x.dests.some((d) => d.id === id)); const c = j.dests.find((d) => d.id === id); return M.destView(c, M.statusOf(cases[k].status, j.id, id), cases[k].status, NOW); };
  assert.equal(find('busy', '3f0a91c2').pct, 37);
  assert.deepEqual([find('busy', 'c5d1f6e0').days, find('busy', 'c5d1f6e0').tone], [9, 'warn']);
  assert.equal(find('battery', '3f0a91c2').key, 'battery');
  assert.equal(find('silent', '3f0a91c2').key, 'silent');
  assert.equal(say('silent').includes('paused'), true);
  assert.equal(M.destView({ id: 'x' }, null, cases.one.status, NOW).key, 'checking');
  // asked to be encrypted, with no passphrase yet: never "up to date"
  assert.equal(M.destView({ id: 'x', encrypt: true }, { id: 'x', state: 'locked', encrypted: false, locked: true, available: true, lastOk: 5 }, null, NOW).key, 'setup');
  assert.equal(M.summary(cases.silent.config, cases.silent.status).silent.dest, '3f0a91c2');
  assert.deepEqual([M.summary(cases.busy.config, cases.busy.status).running, M.summary(cases.busy.config, cases.busy.status).jobs, M.summary(cases.new.config, cases.new.status).dests], [1, 4, 0]);
  // what isn't copying, Stop, and what was stopped: before "late" and "no backup yet", and after what is wrong with the disk
  for (const [phase, key] of [['start', 'checking'], ['count', 'counting'], ['copy', 'copying'], ['clean', 'cleaning'], ['save', 'saving']]) {
    const d = { id: 'x', state: 'running', available: true, progress: { phase, stopping: false, bytes: 1, totalBytes: 4 } };
    assert.deepEqual([M.destView({ id: 'x' }, d, null, NOW).key, M.destView({ id: 'x' }, d, null, NOW).pct], [key, phase === 'copy' ? 25 : null]);
    assert.equal(M.destView({ id: 'x' }, { ...d, stopping: true }, null, NOW).key, 'stopping');
    for (const phase of ['count', 'clean', 'save']) assert.equal(M.destView({ id: 'x' }, { ...d, state: 'paused', progress: { phase, bytes: 0, totalBytes: 4992, totalFiles: 62 } }, null, NOW).pct, null);   // paused then: no '0 %'
    assert.equal(M.destView({ id: 'x' }, { ...d, state: 'paused', progress: { phase: 'copy', bytes: 25, totalBytes: 100 } }, null, NOW).pct, 25);
    assert.equal(M.destView({ id: 'x' }, { ...d, stopping: true }, { now: [{ dest: 'x', silent: true }] }, NOW).key, 'silent');
  }
  const cut = { id: 'x', state: 'idle', available: true, lastOk: NOW - 90000, late: true, last: { ok: -1, when: NOW - 5 } };
  assert.equal(M.destView({ id: 'x' }, cut, null, NOW).key, 'stopped');
  assert.equal(M.destView({ id: 'x' }, { ...cut, lastOk: 0 }, null, NOW).key, 'stopped');
  assert.equal(M.destView({ id: 'x' }, { ...cut, lastOk: NOW }, null, NOW).key, 'late');
  assert.equal(M.destView({ id: 'x' }, { ...cut, state: 'nodest', available: false }, null, NOW).key, 'away');
  { const c = structuredClone(cases.busy), d = c.status.jobs.flatMap((j) => j.dests).find((x) => x.state === 'running'); d.stopping = true;
    assert.deepEqual([M.summary(c.config, c.status).running, M.summary(c.config, c.status).stopping], [0, 1]); }
  // one destination, none, and all on the source's disk
  assert.equal(M.jobRisk(cases.new.config.jobs[0], cases.new.status), 'none');
  assert.equal(M.jobRisk(cases.one.config.jobs[0], cases.one.status), 'one');
  assert.equal(M.jobRisk(cases.busy.config.jobs[0], cases.busy.status), null);
  assert.equal(M.jobRisk({ id: 'a', dests: [{ id: 'b' }] }, { jobs: [{ id: 'a', dests: [{ id: 'b', sameDisk: true }] }] }), 'same');

  // what is sent: over what there is, with its rev and what is being checked
  const cfg = cases.choosing.config, first = cfg.jobs[0].id;
  assert.equal(M.putJob(cfg, first, { name: 'X' }).rev, cfg.rev);
  assert.deepEqual(M.putJob(cfg, first, { name: 'X' }).jobs[1], cfg.jobs[1]);
  assert.equal(M.putJob(cfg, '', { name: 'New', sources: ['A'] }).jobs.at(-1).id, undefined);
  assert.equal(M.putDest(cfg, first, '', { path: '/m/x' }).jobs[0].dests.length, cfg.jobs[0].dests.length + 1);
  assert.equal(M.dropDest(cfg, first, cfg.jobs[0].dests[0].id).jobs[0].dests.length, cfg.jobs[0].dests.length - 1);
  assert.equal(M.dropJob(cfg, first).jobs.length, cfg.jobs.length - 1);
  assert.equal(M.sameItem({ a: 1, pending: true }, { a: 1 }), true);
  assert.equal(M.sameItem({ a: 1 }, { a: 2 }), false);
  // the answer about new places
  const ch = (o) => ({ choices: [{ job: 'j', path: '/a', source: false, pending: false, ok: true, error: '', ...o }] });
  const ask = [{ path: '/a', source: false }];
  assert.equal(M.choicesOf(ch({ pending: true }), 'j', ask), 'wait');
  assert.deepEqual(M.choicesOf(ch({}), 'j', ask), { errors: [] });
  assert.deepEqual(M.choicesOf(ch({ ok: false, error: 'backup.destCloud' }), 'j', ask), { errors: [{ path: '/a', source: false, error: 'backup.destCloud' }] });
  assert.deepEqual(M.choicesOf(ch({ job: 'other', ok: false, error: 'x' }), 'j', ask), { errors: [] });

  // the time
  assert.deepEqual(['3:5', '03:00', '21.30', '', ' '].map(M.parseAt), ['03:05', '03:00', '21:30', null, null]);
  assert.deepEqual(['24:00', '3', 'x', '12:60'].map(M.parseAt), [undefined, undefined, undefined, undefined]);
  assert.deepEqual(['a', ' ', 'x'.repeat(64), 'x'.repeat(65), 'a\nb'].map(M.validJobName), [true, false, true, false, false]);

  // sources: from the home only, the outer one of two
  assert.deepEqual(M.sourceFor('/home/u', H), { rel: '' });
  assert.deepEqual(M.sourceFor('/media/u/x/', H), { path: '/media/u/x' });       // on another disk: lord-server says whether it can be
  assert.deepEqual(M.sourceFor('/srv/../etc', H), { error: 'backup.sourceOutside' });
  // folders of other disks (17): each by its number, never by its path, and never inside the home
  const P = [{ n: 41870001, path: '/srv/a/Code' }, { n: 41870002, path: '/srv/a/Code 2' }], all = ['', ...P];
  assert.deepEqual(M.placeOfRel('.lordos-places/12/a/b'), { n: 12, rest: 'a/b' });
  assert.deepEqual(M.placeOfRel('.lordos-places/12'), { n: 12, rest: '' });
  for (const no of ['', 'a', '.lordos-places', '.lordos-places/x/a', 'a/.lordos-places/12']) assert.equal(M.placeOfRel(no), null, no);
  assert.equal(M.diskPath('.lordos-places/41870001/x', all, H), '/srv/a/Code/x');
  assert.equal(M.diskPath('.lordos-places/7/x', all, H), '', 'one that the job has no more is nowhere, not in the home');
  assert.equal(M.diskPath('Docs', all, H), `${H}/Docs`);
  assert.deepEqual(M.addPlace(P, '/srv/a/Code/'), P, 'the same one twice');
  assert.deepEqual(M.addPlace(M.addPlace(P, '/mnt/b'), '/mnt/c').slice(2), [{ n: 1, path: '/mnt/b' }, { n: 2, path: '/mnt/c' }], 'a number of the window until lord-server gives its own');
  assert.deepEqual(M.addSource([...P, 'A/b'], 'A'), [...P, 'A']);
  assert.equal(M.markOf([''], '.lordos-places/41870001'), 'none', 'the home whole has no place in it');
  assert.equal(M.markOf(['.lordos-places/41870001'], '.lordos-places/41870001/x'), 'all');
  assert.equal(M.includeOf([''], ['', '.lordos-places/41870001']) === null, false, 'the home alone is not everything');
  assert.deepEqual(M.leaveOut('/srv/a/Code/tmp', H, all), { rel: '.lordos-places/41870001/tmp' });
  assert.deepEqual(M.leaveOut('/srv/a/Code 2/tmp', H, all), { rel: '.lordos-places/41870002/tmp' });
  assert.ok(M.leaveOut('/srv/a/Code', H, all).error && M.leaveOut('/srv/a/Code/../x', H, all).error && M.leaveOut('/srv/b', H, all).error);
  assert.deepEqual(M.leaveOut('Docs/tmp', H, all), { rel: 'Docs/tmp' });
  assert.equal(M.restoreTarget('', ['.lordos-places/41870001']), '.lordos-places/41870001');
  assert.equal(M.restoreTarget('', ['.lordos-places/x']), null);
  // never up to date while something of it wasn't copied
  { const job = { id: 'j', sources: all, dests: [{ id: 'd' }] }, now = 1e9, ok = { when: now - 60, ok: 1, errors: 0, missing: [] };
    const d = (places, more) => ({ id: 'd', state: 'idle', available: true, count: 3, lastOk: now - 60, last: ok, places, ...more });
    const key = (x) => M.destView({ id: 'd', interval: 'daily', job }, x, { jobs: [] }, now).key;
    const p = (why) => [{ n: 41870001, state: why ? 'kept' : 'copied', why, copied: now - 9e5 }, { n: 41870002, state: 'copied', why: '', copied: now }];
    assert.equal(key(d(p(''))), 'ok');
    for (const why of ['away', 'lost', 'refused']) assert.equal(key(d(p(why))), 'partial', why);
    assert.equal(key(d(p('empty'))), 'asks');
    // signed in again, and nothing made since: `last` says nothing, and the disk says when the last one was made
    { const again = { made: now - 7200, last: { when: 0, ok: 1, errors: 0, missing: [] } };
      assert.equal(key(d(p('away'), again)), 'partial');
      assert.equal(key(d(p('away'), { ...again, lastOk: 0 })), 'partial');
      assert.equal(key(d(p(''), again)), 'ok');
      assert.equal(M.madeAt(d(p('away'), again)), now - 7200);
      assert.equal(M.madeAt(d(p('away'), { made: now - 7200, last: { ...ok, ok: 0 } })), 0); }
    assert.equal(key(d(p(''), { last: { ...ok, machinesStarted: ['Tests'] } })), 'partial');
    assert.equal(key(d([], { state: 'nosource' })), 'nosource');
    const st = { jobs: [{ id: 'j', dests: [d(p('empty'))] }] };
    assert.equal(M.placeTrouble(job, st).get(41870001).why, 'empty');
    assert.equal(M.placeTrouble(job, st).has(41870002), false); }
  assert.deepEqual(M.addSource(['A/b', 'C'], 'A'), ['C', 'A']);
  assert.deepEqual(M.addSource(['A'], 'A/b'), ['A']);
  assert.deepEqual(M.addSource(['A'], 'AB'), ['A', 'AB']);

  // the marks of the tree
  assert.deepEqual(['', 'D', 'D/x', 'D/x/y', 'E'].map((r) => M.markOf(['D/x'], r)), ['part', 'part', 'all', 'all', 'none']);
  const kids = (d) => ({ '': ['D', 'E', 'f'], D: ['x', 'y'] })[d] || null;
  assert.deepEqual(M.setMark(['D/x'], 'D', true, kids), ['D']);
  assert.deepEqual(M.setMark(['D'], 'D/x', true, kids), ['D']);
  assert.deepEqual(M.setMark(['D', 'E'], 'D', false, kids), ['E']);
  assert.deepEqual(M.setMark(['D/x', 'E'], 'D', false, kids), ['E']);
  assert.deepEqual(M.setMark([''], 'D/x', false, kids).sort(), ['D/y', 'E', 'f']);
  assert.equal(M.setMark(['E'], 'E/z', false, kids), null);          // what is beside it isn't known
  assert.equal(M.includeOf(['A', 'B'], ['A', 'B']), null);
  assert.deepEqual(M.includeOf(['A/x', 'B'], ['A', 'B']), ['A/x', 'B']);
  assert.deepEqual(M.keepMarks(['D/x', 'E'], ['D']), ['D/x']);
  assert.deepEqual(M.keepMarks(['D'], ['D/x', 'D/y']), ['D/x', 'D/y']);
  assert.equal(M.keepMarks(null, ['D']), null);
  const sz = new Map([['A', { size: 5, complete: true }], ['B', { size: 7, complete: false }]]);
  assert.deepEqual(M.totalOf(['A'], sz), { size: 5, more: false });
  assert.deepEqual(M.totalOf(['A', 'B'], sz), { size: 12, more: true });
  assert.equal(M.totalOf(['Z'], sz), null);

  // is that disk the one of the home? Only said when it is certain
  const disks = [{ name: 'a', system: true, partitions: [{ mountpoint: '/' }, { mountpoint: '/media/u/Data' }] }, { name: 'b', system: false, partitions: [{ mountpoint: '/media/u/USB' }] }];
  assert.equal(M.onHomeDisk(disks, '/media/u/Data', H), true);
  assert.equal(M.onHomeDisk(disks, '/media/u/USB', H), false);
  assert.equal(M.onHomeDisk(disks, '/media/u/Other', H), null);
  assert.equal(M.onHomeDisk(disks, '/media/u/Data', H, [{ path: H }]), null);
  assert.equal(M.onHomeDisk([...disks, { name: 'c', system: true, partitions: [] }], '/media/u/Data', H), null);
  assert.deepEqual([M.placeOf('/media/u/USB/x/y', [], H).name, M.placeOf('/media/u/USB/x/y', [], H).rel], ['USB', 'x/y']);
}

// ---- what a save made, by the ids, and taking only that back ----
{
  const D = (id, path) => ({ id, path }), before = { jobs: [{ id: 'j1', dests: [D('d1', '/a')] }] };
  const added = { jobs: [{ id: 'j1', dests: [D('d1', '/a'), D('d2', '/b')] }] };
  assert.deepEqual(M.madeBy(before, added, 'j1'), { job: 'j1', dest: 'd2', newJob: false });
  assert.deepEqual(M.madeBy(before, before, 'j1'), { job: 'j1', dest: '', newJob: false });
  // the same path as another's: still the new id
  assert.equal(M.madeBy(before, { jobs: [{ id: 'j1', dests: [D('d3', '/a'), D('d1', '/a')] }] }, 'j1').dest, 'd3');
  const made = M.madeBy(before, { jobs: [...before.jobs, { id: 'j2', dests: [D('d9', '/a')] }] });
  assert.deepEqual(made, { job: 'j2', dest: 'd9', newJob: true });
  assert.deepEqual(M.takeBack({ jobs: [...before.jobs, { id: 'j2', dests: [D('d9', '/a')] }] }, made), before);
  assert.deepEqual(M.takeBack({ jobs: [{ id: 'j2', dests: [D('d9', '/a'), D('d8', '/c')] }] }, made), { jobs: [{ id: 'j2', dests: [D('d8', '/c')] }] });
  assert.deepEqual(M.takeBack(added, { job: 'j1', dest: 'd2', newJob: false }), before);
  for (const no of [null, { job: 'j1', dest: '', newJob: false }, { job: 'j1', dest: 'gone', newJob: false }, { job: 'gone', dest: 'd1', newJob: true }]) assert.equal(M.takeBack(added, no), null);
}

// ---- final for an agent (Hands): what saves, copies, pauses, stops, removes, locks or restores; the rest says that it isn't ----
{
  const src = Object.fromEntries(['index', 'jobs', 'jobsheet', 'destsheet', 'protect', 'foundsheet', 'restore', 'settings', 'keys', 'rescue'].map((f) => [f, readFileSync(new URL(`../../apps/backup/${f}.jsx`, import.meta.url), 'utf8')]));
  const buttons = Object.entries(src).flatMap(([f, s]) => [...s.matchAll(/<(?:Button|BigButton|Toggle) [^\n]*?(?=\/>)/g)].map((m) => [f, m[0]]));
  assert.ok(buttons.length > 35, String(buttons.length));
  const ACTS = /backup\.(?:runNow|pause|cancel|lock|unlock|configure|remove|restore)\(|onClick=\{(?:unlock|turnOn)\}|restore\(target\)/;
  for (const [f, b] of buttons) {
    assert.match(b, / final(?:[ =]|$)/, `${f}: ${b}`);
    if (ACTS.test(b)) assert.doesNotMatch(b, / final=\{false\}/, `${f}: ${b}`);
  }
  // it isn't the final one only when what comes next is the sheet that asks for the keys, which is never an agent's (keys.jsx)
  assert.match(src.destsheet, /<BigButton key="s" primary final=\{!secret \|\| !!mine \|\| !keyed\} label/);
  assert.match(src.keys, /<DenyView handsDeny="never"/);
  assert.match(src.rescue, /<BigButton key="s" primary final=\{!chosen\?\.keys\} label/);
  assert.match(src.jobsheet, /<BigButton key="s" primary final label/);
  assert.match(src.foundsheet, /<BigButton key="s" primary final label/);
  // the passphrase is the person's: not in a lent window either
  assert.match(src.protect, /<DenyView handsDeny="never"/);
  assert.match(src.destsheet, /<DenyView key="p" handsDeny="never"/);
}

// the backups on a disk that no job here makes (16.3), and encryption asked for where there are backups without it
{
  const f = (dest, folder) => ({ dest, folder, name: '', count: 1, last: 5, encrypted: false }), now = 1e6;
  const st = { found: [f('a', 'pc-ana'), f('b', 'x-y'), f('a', 'pc-ana~11111111')] }, d = (o) => ({ id: 'a', count: 3, oldest: now - 90000, checking: false, encrypted: false, ...o });
  assert.deepEqual(M.foundAt(st, 'a').map((x) => x.folder), ['pc-ana', 'pc-ana~11111111']);
  assert.deepEqual(M.foundAt({}, 'a'), []); assert.deepEqual(M.foundAt(null, 'a'), []);
  assert.equal(M.folderOwner('pc-ana~11111111'), 'pc-ana'); assert.equal(M.folderOwner('pc-ana'), 'pc-ana');
  assert.equal(M.foundFirst({}, d(), st, now), false);                               // it has had its own for days
  assert.equal(M.foundFirst({}, d({ count: 0, oldest: 0 }), st, now), true);
  assert.equal(M.foundFirst({}, d({ oldest: now - 60 }), st, now), true);             // it began a moment ago, by itself
  assert.equal(M.foundFirst({}, d(), { ...st, settings: 'damaged' }, now), false);   // the first job goes on as it was
  assert.equal(M.foundFirst({ folder: 'pc-ana' }, d({ count: 0 }), st, now), false);  // chosen already
  assert.equal(M.foundFirst({}, d({ count: 0, checking: true }), st, now), false);
  assert.equal(M.foundFirst({}, d({ count: 0 }), {}, now), false);
  const c = { rev: 1, jobs: [{ id: 'j', dests: [{ id: 'a', path: '/m/x', folder: 'pc-ana' }] }] }, one = (p) => M.putDest(c, 'j', 'a', p).jobs[0].dests[0];
  assert.deepEqual(one({ interval: 'daily' }), { id: 'a', path: '/m/x', folder: 'pc-ana', interval: 'daily' });
  assert.deepEqual(one({ path: '/m/x' }), { id: 'a', path: '/m/x', folder: 'pc-ana' });
  assert.deepEqual(one({ path: '/m/y' }), { id: 'a', path: '/m/y' });                 // another disk doesn't have those
  assert.deepEqual(one({ folder: '' }), { id: 'a', path: '/m/x' });
  assert.deepEqual(one({ folder: 'x-y' }), { id: 'a', path: '/m/x', folder: 'x-y' });
  assert.equal(M.asksPlain({ encrypt: true }, d()), true);
  assert.equal(M.asksPlain({ encrypt: true }, d({ encrypted: true })), false);
  assert.equal(M.asksPlain({ encrypt: true }, d({ count: 0 })), false);
  assert.equal(M.asksPlain({ encrypt: false }, d()), false);
  assert.equal(M.asksPlain({ encrypt: true }, d({ unreadable: true })), false);
}

console.log('backup-model-test: ok');
