// safe_settings_model_test.mjs — sdk/safesettingsmodel.js (docs/SAFE-SETTINGS.md): what a safe needs to be opened, and how to go from one to another.
// The one that matters: in every change, after every step, something that isn't only the recovery key still opens it. `node tests/safe_settings_model_test.mjs`
import * as S from '../../sdk/safesettingsmodel.js';
import { readFileSync } from 'node:fs';
import { fitLabel, waysOf } from '../../sdk/safemodel.js';

let pass = 0, fail = 0;
const same = (what, got, want) => { if (JSON.stringify(got) === JSON.stringify(want)) pass++; else { fail++; console.log(`FAIL ${what}: ${JSON.stringify(got)} != ${JSON.stringify(want)}`); } };
const ok = (what, x, more = '') => { if (x) pass++; else { fail++; console.log(`FAIL ${what} ${more}`); } };
let n = 0;
const way = (kind, more) => ({ id: `${kind[0]}${n++}`, kind, label: '', added: 1, ...more }), R = way('recovery');
const make = (...kinds) => [...kinds.map((k) => way(k)), R];

// ---- what it needs ----
for (const [kinds, mode, unfinished] of [[['password'], 'password', false], [['key'], 'key', false], [['key', 'key'], 'key', false], [['password', 'key'], 'either', false], [['both'], 'both', false], [['both', 'key'], 'both', true], [['both', 'password'], 'both', true]])
  same(`needs: ${kinds}`, S.modeOf(make(...kinds)), { mode, unfinished });
same('a lord-server that can\'t join them doesn\'t offer it', S.modesFor({}, 'key'), ['password', 'key', 'either']);
same('but a safe that has it says it', S.modesFor({}, 'both'), ['password', 'key', 'either', 'both']);
same('and one that can does', S.modesFor({ both: true }, 'key').length, 4);

// a way that needs both and that lord-server can't be sure of isn't counted as one
{
  const u = way('both', { unverified: true }), b = way('both'), p = way('password'), k = way('key'), is = (mode) => ({ mode, unfinished: false });
  same('not counted', [[u, p, R], [u, k, R], [u, p, k, R], [u, b, R], [u, R]].map((l) => S.modeOf(l)), [is('password'), is('key'), is('either'), is('both'), is('both')]);
  same('which', S.doubtful([u, b, p, R]).map((w) => w.id), [u.id]);
  const plan = S.planOf([u, p, R], 'both');
  same('made again with its key, and taken off at the end', [plan.add.map((a) => [a.kind, a.key?.id]), plan.remove.map((w) => w.id ?? w).sort()], [[['both', u.id]], [u.id, p.id].sort()]);
  const q = way('password', { unverified: true });
  same('another kind can\'t be brought, only named', [S.unsure([q, u, R]).map((w) => w.id), S.toAdd([q, u, R], 'both', [q.id, u.id]).filter((a) => a.key).map((a) => a.key.id)], [[q.id], [u.id]]);
  const made = way('both', { added: 2 });
  same('the one that goes doesn\'t prove its own going', S.proofsFor([u, made, R], { id: 'remove', way: u }, 'both').map((w) => w.id), [made.id]);
  same('waysOf keeps it', waysOf([{ id: 1, kind: 'both', unverified: true }, { id: 2, kind: 'key' }]).map((w) => w.unverified === true).sort(), [false, true]);
}

// ---- every change, from every safe, step by step ----
// guided: the keys of before that the new kind needs have to be brought once, as lord-vault says in `bring`; nothing to do is nothing to begin
const steps0 = (ways, plan, to, guided) => {
  if (!guided) return S.stepsOf(plan);
  if (!plan.add.length && !plan.remove.length) return [];
  return S.guidedSteps(S.toAdd(ways, to, plan.add.filter((a) => a.key).map((a) => a.key.id)), plan.remove.length > 0);
};
const FROM = [['password'], ['password', 'password'], ['key'], ['key', 'key'], ['password', 'key'], ['password', 'key', 'key'], ['both'], ['both', 'both'], ['both', 'key'], ['both', 'password', 'key']];
for (const from of FROM) for (const to of S.MODES) for (const guided of [false, true]) {
  const start = make(...from), plan = S.planOf(start, to), steps = steps0(start, plan, to, guided), name = `${from} → ${to}${guided ? ', guided' : ''}`;
  let ways = start, i = 0;
  ok(`${name}: the recovery key isn't in it`, !plan.remove.some((w) => w.kind === 'recovery'));
  if (!steps.length) { same(`${name}: nothing to do only when it is so`, S.modeOf(start), { mode: to, unfinished: false }); continue; }
  for (const [at, s] of steps.entries()) {
    if (s.id === 'add' || s.id === 'remove') {
      const proofs = S.proofsFor(ways, s, to);
      ok(`${name}: step ${at} can be confirmed`, proofs.length > 0);
      ok(`${name}: step ${at} isn't confirmed with what goes`, s.id !== 'remove' || !proofs.some((w) => w.id === s.way.id));
      ok(`${name}: step ${at} tries what stays, not the recovery key`, s.id !== 'remove' || proofs.every((w) => w.kind !== 'recovery' && !plan.remove.includes(w)));
    }
    if (s.id === 'finish') ok(`${name}: the end is confirmed with what opens it afterwards`, S.finishProofs(ways, plan.remove.map((w) => w.id), []).every((w) => w.kind !== 'recovery' && !plan.remove.includes(w)) && S.finishProofs(ways, plan.remove.map((w) => w.id), []).length > 0);
    ways = s.id === 'finish' ? ways.filter((w) => !plan.remove.includes(w)) : S.after(ways, s, `new${i++}`);
    ok(`${name}: after step ${at} (${s.id}) it opens`, ways.some((w) => w.kind !== 'recovery') && ways.some((w) => w.kind === 'recovery'), JSON.stringify(ways));
    ok(`${name}: step ${at} says what a power cut leaves`, ['before', 'more', 'also', 'one'].includes(S.cutIn(steps, at)));
  }
  same(`${name}: it ends there`, S.modeOf(ways), { mode: to, unfinished: false });
  const firstOff = steps.findIndex((s) => s.id === 'remove' || (s.id === 'finish' && s.goes)), lastOn = steps.map((s) => s.id).lastIndexOf('add');
  ok(`${name}: everything is added before anything goes`, firstOff < 0 || lastOn < firstOff);
  same(`${name}: and nothing goes without the recovery key at hand`, firstOff >= 0, steps.some((s) => s.id === 'recovery'));
}
same('a key to a password: one is added, the keys go', S.stepsOf(S.planOf(make('key', 'key'), 'password')).map((s) => s.id), ['recovery', 'add', 'remove', 'remove']);
same('a key to either: only added', S.stepsOf(S.planOf(make('key'), 'either')).map((s) => s.id), ['add']);
same('two keys to both: each one is joined', S.planOf(make('key', 'key'), 'both').add.length, 2);
same('both to either: each key again, alone, and the password', S.planOf(make('both', 'both'), 'either').add.map((a) => a.kind), ['password', 'key', 'key']);
same('weaker, said once', [['both', 'either'], ['both', 'key'], ['key', 'either'], ['key', 'password'], ['either', 'key'], ['key', 'both']].map(([a, b]) => S.planOf(make(...(a === 'either' ? ['password', 'key'] : [a])), b).weaker), [true, true, true, false, false, false]);
same('nowhere', S.planOf(make('key'), 'x'), { add: [], remove: [], weaker: false });
{
  const w = make('key'), steps = S.guidedSteps(S.toAdd(w, 'both', [w[0].id]), true);
  same('the four of it, one less than drawn: trying it is what finishes it', steps.map((s) => s.id), ['prove', 'recovery', 'add', 'finish']);
  same('and what a cut leaves in each', steps.map((_, i) => S.cutIn(steps, i)), ['before', 'before', 'more', 'one']);
  const only = S.guidedSteps(S.toAdd(w, 'either', []), false);
  same('nothing goes: the recovery key isn\'t asked for, and the end is only the test', [only.map((s) => s.id), S.cutIn(only, 2)], [['prove', 'add', 'finish'], 'also']);
}

// ---- one confirmation for a whole change ----
{
  const [k1, k2, p, r] = make('key', 'key', 'password'), all = [k1, k2, p, r];
  const list = S.toAdd(all, 'both', [k1.id, k2.id]);
  same('each key is joined', list.map((a) => [a.kind, a.key?.id]), [['both', k1.id], ['both', k2.id]]);
  same('any of them may come first', S.leftToAdd(list, [k1.id], [], 0).map((a) => a.key.id), [k1.id]);
  same('one isn\'t here', [S.leftToAdd(list, [k1.id, k2.id], [k2.id], 0).length, S.leftToAdd(list, [k2.id], [k2.id], 0).length], [1, 0]);
  const b = way('both');
  same('a key may be left out only when another opens it', [S.maySkip(list, list[0], all, 'both'), S.maySkip([list[0]], list[0], all, 'both'), S.maySkip([list[0]], list[0], [...all, b], 'both'), S.maySkip(list, null, all, 'both'), S.maySkip([{ kind: 'both', key: null }], { kind: 'both', key: null }, all, 'both')], [true, false, true, false, false]);
  same('the end is confirmed with what was made', S.finishProofs([...all, b], [k1.id, k2.id, p.id], [b.id]).map((w) => w.id), [b.id]);
  same('or with what stays, never with the recovery key', S.finishProofs(all, [k1.id, k2.id], []).map((w) => w.id), [p.id]);
  same('a new password and then the keys, in that order', S.toAdd([b, r], 'either', [b.id]).map((a) => a.kind), ['password', 'key']);
  const two = [{ kind: 'password', key: null }, { kind: 'key', key: null }];
  same('without a key of before, by how many are done', [0, 1, 2].map((n) => S.leftToAdd(two, [], [], n).length), [2, 1, 0]);
  same('one key more where both are needed', S.toAdd([b, r], 'both', [], { kind: 'both' }), [{ kind: 'both', key: null }]);
  same('a cut one: the key that isn\'t joined yet', S.toAdd([b, k2, r], 'both', [k2.id]).map((a) => a.key.id), [k2.id]);
  same('where both are needed, a change begins with both', S.beginProofs([b, r], 'pin').map((w) => w.kind), ['both']);
  same('and else with anything', S.beginProofs([k1, r], 'pin').map((w) => w.kind), ['key', 'recovery']);
  same('its last minute', [S.nearlyOver(100000, 30000), S.nearlyOver(100000, 50000), S.nearlyOver(0, 1)], [false, true, false]);
  const old = { ...k1, pin: false, hasPin: true };
  same('a key with a PIN that isn\'t asked for is said once', [S.pinNotice('/a', [k1, r], []), S.pinNotice('/a', [old, r], [])?.id, S.pinNotice('/a', [old, r], [S.leaveKey('/a', old)]), S.pinNotice('/b', [old, r], [S.leaveKey('/a', old)])?.id, S.pinNotice('/a', [{ ...old, pin: true }], [])], [null, k1.id, null, k1.id, null]);
}

// ---- one way ----
{
  const [p, k, r] = make('password', 'key'), one = [k, r];
  same('why it stays', [S.whyStays([p, k, r], p.id), S.whyStays(one, k.id), S.whyStays(one, r.id), S.whyStays(one, 'x')], ['', 'last', 'recovery', 'last']);
  same('one key and nothing else', [S.oneKeyOnly(one), S.oneKeyOnly([p, k, r]), S.oneKeyOnly([p, r]), S.oneKeyOnly([k, way('key'), r])], [true, false, false, false]);
  same('its PIN is asked for with something that isn\'t a key', S.pinProofs([p, k, r]).map((w) => w.kind), ['password', 'recovery']);
  same('what was added, by id and not by place', S.added([k, r], [p, k, r]).map((w) => w.id), [p.id]);
}

// ---- closing, its file, its copies ----
same('the same choices', [S.sameClosing({ sleep: true, lock: false, idle: 0 }, { sleep: true, lock: false, idle: 0 }), S.sameClosing({ sleep: true, lock: false, idle: 5 }, { sleep: true, lock: false, idle: 0 }), S.sameClosing({ key: true }, {})], [true, false, false]);
const go = (x) => S.moveProblem({ from: '/a/P.safe', to: '/b/P.safe', ...x });
same('where its file can go', [go({}), go({ to: '/a/P.safe' }), go({ taken: true }), go({ place: { ok: false, why: 'cloud' } }), go({ name: 'chars', to: '/a/P.safe' })], [null, 'same', 'taken', 'cloud', 'chars']);
{
  const snaps = [{ id: 3, time: 30 }, { id: 2, time: 20 }, { id: 1, time: 10 }], has = (...l) => (id) => (l.includes(id) ? [{ name: 'P.safe' }] : []);
  same('its last copy', [S.lastCopy(snaps, 'P.safe', has(3, 2)), S.lastCopy(snaps, 'P.safe', has(1)), S.lastCopy(snaps, 'P.safe', has()), S.lastCopy([], 'P.safe', has())], [{ time: 30, newest: true }, { time: 10, newest: false }, null, null]);
  same('still being read', [S.lastCopy(snaps, 'P.safe', () => null) === undefined, S.lastCopy(snaps, 'P.safe', (id) => (id === 3 ? [{ name: 'P.safe', dir: true }] : null)) === undefined], [true, true]);
}
// a change left in the middle: what opens it now and what doesn't any more
{
  const [p, k, r] = make('password', 'key'), n1 = way('both'), ids = (x) => [x.now.map((w) => w.id), x.gone.map((w) => w.id)];
  same('it had only added', ids(S.sinceThen([p, k, r], [p, k, n1, r])), [[p.id, k.id, n1.id, r.id], []]);
  same('it had taken one off', ids(S.sinceThen([p, k, r], [k, n1, r])), [[k.id, n1.id, r.id], [p.id]]);
  same('the same number, added later, is another way', S.sinceThen([p, r], [{ ...p, added: 9 }, r]).gone, [p]);
  same('nothing to compare', S.sinceThen(null, null), { now: [], gone: [] });
}
// Backups, with several places: "it isn't there" only when every one of them was read
{
  const err = (code) => Object.assign(new Error(code), { code }), D = (id, more) => ({ id, include: null, ...more }), ok1 = { available: true };
  const copies = (x) => S.copiesOf({ rel: 'Documents/P.safe', jobs: [{ id: 'j', sources: [''], exclude: [], dests: [D('a'), D('b')] }], now: (j, d) => ({ ...ok1, ...x[d.id].is }), sets: [{ id: 's1', open: 0 }, { id: 's2', open: 1 }],
    list: (at) => { if (x[at.dest].bad) throw err('backup.readFailed'); return x[at.dest].snaps ?? [{ id: 2, time: 20 }, { id: 1, time: 10 }]; },
    ls: (id, dir, at) => { const f = x[at.dest].ls; const l = typeof f === 'function' ? f(id) : f; if (typeof l === 'string') throw err(l); return l; }, ...x.more });
  const no = { ls: [] }, yes = { ls: [{ name: 'P.safe' }] };
  same('in neither', copies({ a: no, b: no }), { state: 'never' });
  same('in the second one, from before the change', copies({ a: no, b: yes, more: { changed: 15000 } }), { state: 'copied', time: 20, before: true });
  same('and not from before', copies({ a: yes, b: no, more: { changed: 5000 } }), { state: 'copied', time: 20, before: false });
  same('keys that aren\'t open: they aren\'t even asked', copies({ a: no, b: { is: { keys: 's1' }, ls: 'backup.noSuchBackup' } }), { state: 'unknown', why: 'locked' });
  same('open ones are', copies({ a: no, b: { ...no, is: { keys: 's2' } } }), { state: 'never' });
  same('locked, told by Backups', copies({ a: no, b: { ls: 'backup.openFirst' } }), { state: 'unknown', why: 'locked' });
  same('found in one, though another is locked', copies({ a: yes, b: { ls: 'backup.openFirst' } }).state, 'copied');
  same('it wasn\'t in that backup', copies({ a: no, b: { ls: 'backup.badPath' } }), { state: 'never' });
  for (const [what, b] of [['can\'t be read', { ls: 'backup.readFailed' }], ['can\'t be listed', { ...no, bad: true }], ['others that aren\'t of this one', { ...no, is: { others: 1 } }], ['a damaged one', { ...no, is: { damaged: [{}] } }], ['its keys are lost', { ...no, is: { why: 'backup.keysLost' } }], ['by a newer LordOS', { ...no, is: { newer: 1 } }]])
    same(`not known: ${what}`, copies({ a: no, b }), { state: 'unknown', why: '' });
  same('a name that Backups can\'t be asked for', S.copiesOf({ rel: 'a\tb/P.safe', jobs: [{ id: 'j', sources: [''], exclude: [], dests: [D('a')] }], now: () => ok1, list: () => [{ id: 1, time: 1 }], ls: () => [] }), { state: 'unknown', why: '' });
  same('a folder too long to be listed whole', copies({ a: no, b: { ls: Array.from({ length: 20000 }, () => ({ name: 'x' })) } }), { state: 'unknown', why: '' });
  same('its disk isn\'t here', copies({ a: no, b: { ...no, is: { available: false } } }), { state: 'away' });
  same('not looked at yet', [copies({ a: no, b: { ...no, is: { available: null } } }), copies({ a: no, b: { ls: null } })], [{ state: 'reading' }, { state: 'reading' }]);
  // over every status that Backups' own tests have, with their settings
  const all = JSON.parse(readFileSync(new URL('./fixtures/backup-status-jobs.json', import.meta.url), 'utf8'));
  const real = (x, ls, edit) => { const { config, status } = JSON.parse(JSON.stringify(x)); edit?.(status); return S.copiesOf({ rel: 'Documents/Clients/P.safe', jobs: config.jobs, sets: status.keySets, partial: ['damaged', 'newer'].includes(status.settings), list: () => [{ id: '1', time: 5 }], ls,
    now: (j, d) => status.jobs.find((y) => y.id === j.id)?.dests.find((y) => y.id === d.id) || { available: null } }); };
  const cases = Object.entries(all).filter(([, x]) => x?.config?.jobs && Array.isArray(x.status?.jobs)), has = () => [{ name: 'P.safe' }], none = () => [];
  same('found, in each of them that has a place', cases.filter(([, x]) => real(x, has).state !== 'copied').map(([k, x]) => `${k} ${real(x, has).state}`), ['new none', 'left outside']);
  same('never "it isn\'t there" while a place is away or wasn\'t looked at', [real(all.several, none).state, real(all.one, none).state], ['reading', 'never']);
  same('Backups\' own settings can\'t be read whole: there may be more', [real(all.damaged, none), real(all.newer, none)], [{ state: 'unknown', why: '' }, { state: 'unknown', why: '' }]);
  same('and with keys', [0, 1].map((open) => real(all.one, none, (s) => { s.jobs[0].dests[0].keys = 'k'; s.keySets = [{ id: 'k', open }]; })), [{ state: 'unknown', why: 'locked' }, { state: 'never' }]);
  const only = (rel, job) => S.copiesOf({ rel, jobs: [{ id: 'j', sources: ['Documents'], exclude: ['Documents/tmp'], dests: [D('a', { include: ['Documents/work'] })], ...job }], now: () => ok1, list: () => [], ls: () => [] }).state;
  same('what is copied', [only('Documents/work/P.safe'), only('Documents/P.safe'), only('Documents/tmp/P.safe'), only('Documents2/P.safe'), only(''), only('Documents/work/P.safe', { dests: [] })], ['never', 'outside', 'outside', 'outside', 'outside', 'none']);
}
{
  const at = (id, kind, label, added = 0) => ({ id, kind, label, added }), name = (w) => w.label || w.kind, shown = (l) => S.named(l, name, (ms) => `d${Math.floor(ms / 100)}`, (ms, s) => (s ? `t${ms}` : `m${Math.floor(ms / 10)}`)).map((w) => w.shown);
  const k = at('a', 'key', 'Y', 100), b = at('b', 'both', 'Y', 900), k2 = at('c', 'key', 'Y', 300), r = at('r', 'recovery', '', 5);
  same('one key in two ways is one', [S.keyRows([k, b, r]).map((x) => [x.way.id, x.alone?.id]), shown([k, b, r])], [[['b', 'a']], ['Y', 'Y', 'recovery']]);
  same('with a third of that name, which is which isn\'t known', [S.keyRows([k, k2, b]).length, shown([k, k2, b])], [3, ['Y (d1)', 'Y (d3)', 'Y (d9)']]);
  same('with no name nothing is taken for the same', S.keyRows([at('a', 'key', ''), at('b', 'both', '')]).length, 2);
  same('the same day: the time too; the same minute: its seconds', [shown([k, at('c', 'key', 'Y', 150)]), shown([k, at('c', 'key', 'Y', 101)])], [['Y (d1 m10)', 'Y (d1 m15)'], ['Y (d1 t100)', 'Y (d1 t101)']]);
  same('no date: a number', shown([at('a', 'key', 'Y'), at('c', 'key', 'Y'), k]), ['Y (1)', 'Y (2)', 'Y (d1)']);
  same('what is gone', [S.goneFor([b], [k]), S.goneFor([k2, b], [k]).length, S.goneFor([r], [k]).length], [[], 1, 1]);
}
same('a section', ['ways', 'closing', 'file', 'care', 'x', undefined].map(S.sectionOf), ['ways', 'closing', 'file', 'care', 'ways', 'ways']);
same('a name of 60 bytes at most, whole letters', [fitLabel('Llave de casa'), fitLabel('ñ'.repeat(40)).length, fitLabel('🔑'.repeat(20)), fitLabel(null)], ['Llave de casa', 30, '🔑'.repeat(15), '']);
same('and it comes back whole', waysOf([{ id: 'k0', kind: 'key', label: fitLabel('é'.repeat(99)) }])[0].label.length, 30);

console.log(`safe-settings-model-test: ${pass} passed, ${fail} failed`);
process.exit(fail ? 1 : 0);
