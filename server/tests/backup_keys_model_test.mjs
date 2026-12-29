// backup_keys_model_test.mjs — how encrypted backups open (apps/backup/keysmodel.js), what is only restored from (apps/backup/model.js) and their texts.
import assert from 'node:assert/strict';
import { readFileSync, readdirSync } from 'node:fs';
import * as K from '../../apps/backup/keysmodel.js';
import * as M from '../../apps/backup/model.js';

const ID = '0123456789abcdef0123456789abcdef';
let ids = 0;
const way = (kind, pin = false) => ({ kind, id: kind === 'key' || kind === 'both' ? `id${ids++}` : '', pin, name: '', added: 1 });
const set = (mode, ways, more) => ({ id: ID, n: 2, mode, mine: true, open: 0, ways, computers: [], ...more });
const pass = set('password', [way('password'), way('recovery')]), both = set('both', [way('both', true), way('recovery')]), two = set('key', [way('key'), way('key', true), way('recovery')]);
let n = 0;
const eq = (a, b, m) => { assert.deepEqual(a, b, m); n++; };

// which set: this computer's own; one that a disk tells of and nobody opened yet; none
eq(K.ownSet({ keySets: [{ ...both, mine: false }, pass] }), pass);
eq(K.ownSet({}), null);
eq(K.setOf({ keySets: [both] }, { keys: ID }, null), both);
eq(K.setOf({ keySets: [] }, { keys: ID }, { later: { n: 5, mode: 'key', ways: [way('key')] } }).mode, 'key');
eq(K.setOf({ keySets: [] }, { keys: ID }, { later: null }), null);
{ const own = { id: ID, mode: 'both' }, less = (mode, o = own) => K.asksLess(o, K.laterOf(o || { id: ID }, { later: { n: 5, mode, ways: [] } }));
  eq([less('password'), less('key'), less('both'), less(''), less('password', { id: ID, mode: 'key' }), less('password', null), K.asksLess(own, own), K.asksLess(own, { id: 'x', mode: 'key' })], [true, true, false, false, false, false, false, false]); }
eq(K.setOf({ keySets: [both] }, { encrypt: true }, { encrypted: true }), null, 'the ones of before have none');

// what opens it is asked for, and nothing else
eq(K.proofsOf(both), ['both', 'recovery']);
eq(K.proofsOf(set('password', [way('password')])), ['password']);
eq([K.needsPassword('both'), K.needsKey('both'), K.needsPassword('key'), K.needsKey('password')], [true, true, false, false]);
// the place among all the ways is only for drawing, and the last one never goes
eq(K.keysOf(two).map((w) => w.at), [0, 1]);
eq(K.keysOf(set('key', [way('recovery'), way('key')])).map((w) => w.at), [1]);
eq([K.canRemoveKey(two), K.canRemoveKey(both), K.canAddKey(pass), K.canAddKey(both)], [true, false, false, true]);
eq(K.canAddKey(set('key', Array(8).fill(way('key')))), false);
eq([K.usesOf('make', { to: 'both' }), K.usesOf('add', { proof: 'both' }), K.usesOf('recovery', { proof: 'recovery' }), K.usesOf('mode', { proof: 'password', to: 'key', withKey: true })], [['make'], ['open', 'make'], [], ['make']]);
eq([K.modeWants(pass, 'both'), K.modeWants(two, 'both'), K.modeWants(both, 'password')], [{ key: true, password: false }, { key: false, password: true }, { key: false, password: false }]);
eq(['make', 'mode', 'recovery', 'add', 'password', 'open'].map(K.newRecovery), [true, true, true, false, false, false]);

// after a change every key goes on, and one can be left out when there is another. By an id of its own, and one that somebody changed on a disk isn't one of them
{
  const three = set('both', [way('both', true), way('recovery'), way('both'), way('both', true)]), at = (v) => v.map((k) => k.at);
  eq([at(K.stayOf(three, 'password')), at(K.stayOf(three, 'recovery')), at(K.stayOf(three, 'add')), at(K.stayOf(three, 'mode', { to: 'key' }))], Array(4).fill([0, 2, 3]));
  eq(at(K.stayOf(three, 'remove', { removed: three.ways[0].id })), [2, 3]);
  eq(at(K.stayOf({ ...three, ways: [...three.ways].reverse() }, 'remove', { removed: three.ways[0].id })), [0, 1], 'whatever its place is by now');
  eq([K.twins(three, ''), K.twins({ ...three, ways: three.ways.map((w, i) => ({ ...w, name: i ? 'b' : 'a' })) }, 'a')], [true, false]);
  eq([K.stayOf(three, 'open'), K.stayOf(three, 'join'), K.stayOf(three, 'mode', { to: 'password' }), K.stayOf(both, 'recovery'), K.stayOf(pass, 'password'), K.stayOf(null, 'make')], [[], [], [], [], [], []]);
  const bad = { ...three, ways: three.ways.map((w, i) => (i === 2 ? { ...w, name: 'Verde', odd: true } : w)), gone: ['Azul'] };
  eq([at(K.keysOf(bad)), K.oddOf(bad), K.oddOf(three), K.oddOf(null)], [[0, 3], ['Verde', 'Azul'], [], []]);
  eq(K.oneKey({ ...bad, ways: bad.ways.slice(0, 3) }), true);
}

// what the first one costs: only said to fit when it is known to
eq(K.firstCost(null, 1e12).room, '');
eq(K.firstCost({ size: 2e11, more: false }, 1e12).room, 'yes');
eq(K.firstCost({ size: 2e11, more: true }, 1e12).room, '', 'there are folders still being measured');
eq(K.firstCost({ size: 2e11, more: true }, 9e10).room, 'no');
eq(K.firstCost({ size: 2e11 }, 0).room, '');

// how a question goes: another question's answer isn't this one's, and a word that isn't known isn't an end
eq([K.opStep(null, 3), K.opStep({ id: 2, st: 'done' }, 3), K.opStep({ id: 3, st: 'touch' }, 3), K.opStep({ id: 3, st: 'later-word' }, 3)], ['none', 'none', 'touch', 'work']);
eq([K.codeOf('cancelled'), K.codeOf('wrong'), K.codeOf('something-new'), K.codeOf('')], ['', 'wrong', 'failed', '']);
eq([K.minutesLeft({ open: 0 }), K.minutesLeft({ open: 1 }), K.minutesLeft({ open: 600 })], [0, 1, 10]);

// the new kind beside the one there was, which is by hand from then on and keeps all it had
{
  const cfg = { rev: 4, jobs: [{ id: 'j', dests: [{ id: 'a', path: '/m/x', include: ['Docs'], interval: 'daily', at: '03:00', encrypt: true, folder: 'pc-ana~1' }] }] };
  const [d, was] = M.moveDest(cfg, 'j', 'a', ID).jobs[0].dests;
  eq(d, { path: '/m/x', include: ['Docs'], interval: 'daily', at: '03:00', encrypt: true, keys: ID });
  eq(was, { ...cfg.jobs[0].dests[0], interval: 'manual', at: null });
  eq([M.isBefore({ dests: [d, was] }, was), M.isBefore({ dests: [d, was] }, d)], [true, false]);
}

// what is only restored from: a job of it isn't one that copies, and doesn't count as a copy of what is here
{
  const only = { id: 'o', path: '/m/x', restoreOnly: true, interval: 'manual', encrypt: true }, own = { id: 'd', path: '/m/y', interval: 'daily' };
  const cfg = { jobs: [{ id: 'j', dests: [own] }, { id: 'r', dests: [only] }] };
  const st = { jobs: [{ id: 'j', dests: [{ id: 'd', state: 'idle', next: 50 }] }, { id: 'r', dests: [{ id: 'o', state: 'restoring', next: 0 }] }] };
  eq([M.onlyRestores(cfg.jobs[0]), M.onlyRestores(cfg.jobs[1]), M.onlyRestores({ dests: [] }), M.onlyRestores({ dests: [own, only] })], [false, true, false, false]);
  const s = M.summary(cfg, st);
  eq([s.jobs, s.dests, s.restoring, s.next], [1, 1, 1, 50]);
  eq(M.summary({ jobs: [{ id: 'r', dests: [only] }] }, st).dests, 0, 'Back up everything has nothing to do');
  eq([M.jobRisk({ id: 'j', dests: [only] }, st), M.jobRisk({ id: 'j', dests: [own, only] }, st)], ['none', 'one']);
  eq(M.destView(only, { id: 'o', state: 'idle', available: true, lastOk: 5, encrypted: false, count: 3 }, st, 10).key, 'only');
  eq([M.needsSetup(only, { encrypted: false }), M.asksPlain(only, { encrypted: false, count: 2 })], [false, false], 'nothing is set up there');
}

// what a destination's folder has that is told, and what of it can be deleted
eq(K.folderNotes(null), []);
eq(K.folderNotes({ damaged: [{ id: '2026-12-02-100000', left: 'none' }] }), [{ key: 'damaged', id: '2026-12-02-100000', first: 'damaged.none', body: 'damaged.body', more: 0, deletes: true }]);
eq(K.folderNotes({ damaged: [], others: 0, newer: 0, unread: 0, older: false }), []);
eq(K.folderNotes({ damaged: [{ id: '2026-12-01-100000', left: 'some' }, { id: '2026-12-02-100000', left: 'none' }], others: 3, newer: 2, older: true }), [{ key: 'damaged', id: '2026-12-01-100000', first: 'damaged.some', body: 'damaged.body', more: 1, deletes: true }, { key: 'newer' }, { key: 'older' }, { key: 'unsigned', count: 3 }]);
// what another computer can restore, or what can't be told now, is never said to be lost nor offered to be deleted, whatever is beside it; an answer that isn't known counts as not told
for (const [left, first] of [['elsewhere', 'damaged.elsewhere'], ['unknown', 'damaged.unknown'], ['something new', 'damaged.unknown'], [undefined, 'damaged.unknown']])
  eq(K.folderNotes({ damaged: [{ id: 'a', left }, { id: 'b', left: 'none' }, { id: 'c', left }] }),
    [{ key: 'damaged', id: 'b', first: 'damaged.none', body: 'damaged.body', more: 0, deletes: true }, { key: 'damaged', id: 'a', title: left === 'elsewhere' ? 'damaged.titleElsewhere' : 'damaged.titleUnknown', first, body: 'damaged.stays', more: 1 }], String(left));
// shut, one that can't be told asks for opening them; another computer's doesn't, for that wouldn't tell more
eq(['unknown', 'elsewhere', 'none'].map((left) => !!K.folderNotes({ damaged: [{ id: 'a', left }] }, false)[0].opens), [true, false, false]);
eq(K.folderNotes({ damaged: [{ id: 'a', left: 'unknown' }] }, true)[0].opens, undefined);
eq([false, true].map((open) => K.folderNotes({ damaged: [{ id: 'a', left: 'unknown' }] }, open)[0].first), ['damaged.openFirst', 'damaged.unknown'], 'what to do is only said when it helps');
eq(K.folderNotes({ unread: 2, others: 1 }), [{ key: 'unread', count: 2 }, { key: 'unsigned', count: 1 }]);
eq(K.folderNotes({ newer: 1 }).some((x) => x.id), false, 'one of a newer LordOS is never offered to be deleted');
eq([K.mends({ why: 'backup.keysLeftOut' }), K.mends({ why: 'backup.keysLost', later: {} }), K.mends({ why: 'backup.keysLost', later: null }), K.mends({ why: 'backup.keysUnread' }), K.mends(null)], ['open', 'join', '', '', '']);
eq(K.laterOf({ id: ID }, { later: { n: 5, mode: 'key', ways: [] }, replaced: true }).replaced, true);
eq(K.changedAt({ code: 'changed', where: '/media/ana/Backup/LordOS-Backups/pc-ana~1.v2', later: { id: ID, n: 5, mode: 'both', ways: [] } }), { path: '/media/ana/Backup', folder: 'pc-ana~1.v2', disk: { open: 0, computers: [], id: ID, n: 5, mode: 'both', ways: [] } });
eq([K.changedAt({ code: 'changed', where: '', later: null }), K.changedAt({ code: 'wrong', where: '/a/LordOS-Backups/b', later: {} }), K.changedAt(null)], [null, null, null]);

// every code and every word has its text
const L = new URL('../../assets/locales/', import.meta.url);
for (const l of readdirSync(L)) {
  let t;
  try { t = JSON.parse(readFileSync(new URL(`${l}/backup.json`, L), 'utf8')); } catch (e) { continue; }
  if (!t['keys.err.wrong']) continue;       // (i18n-check says which languages are missing)
  const e = JSON.parse(readFileSync(new URL(`${l}/errors.json`, L), 'utf8')), own = { unread: e['backup.keysUnread'], replaced: t['keys.replaced.body'] };
  for (const c of K.CODES) assert.ok(own[c] || t[`keys.err.${c}`], `${l}: keys.err.${c}`), n++;
  for (const k of ['damaged', 'newer', 'older', 'unsigned']) assert.ok(t[`keys.${k}.title`] && t[`keys.${k}.body`], `${l}: keys.${k}`), n++;
  assert.ok(t['keys.damaged.some'] && t['keys.damaged.none'], `${l}: what can still be read`);
  for (const m of K.MODES) assert.ok(t[`keys.mode.${m}`] && t[`keys.mode.${m}.what`], `${l}: keys.mode.${m}`), n++;
}
console.log(`backup-keys-model-test: ${n} checks, ok`);
