// safe_settings_model_test.mjs — sdk/safesettingsmodel.js (docs/SAFE-SETTINGS.md): what a safe needs to be opened, and how to go from one to another.
// The one that matters: in every change, after every step, something that isn't only the recovery key still opens it. `node tests/safe_settings_model_test.mjs`
import * as S from '../../sdk/safesettingsmodel.js';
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

// ---- every change, from every safe, step by step ----
const FROM = [['password'], ['password', 'password'], ['key'], ['key', 'key'], ['password', 'key'], ['password', 'key', 'key'], ['both'], ['both', 'both'], ['both', 'key'], ['both', 'password', 'key']];
for (const from of FROM) for (const to of S.MODES) for (const guided of [false, true]) {
  const start = make(...from), plan = S.planOf(start, to), steps = S.stepsOf(plan, { guided }), name = `${from} → ${to}${guided ? ', guided' : ''}`;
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
    ways = s.id === 'finish' ? ways.filter((w) => !plan.remove.includes(w)) : S.after(ways, s, `new${i++}`);
    ok(`${name}: after step ${at} (${s.id}) it opens`, ways.some((w) => w.kind !== 'recovery') && ways.some((w) => w.kind === 'recovery'), JSON.stringify(ways));
    ok(`${name}: step ${at} says what a power cut leaves`, ['before', 'more', 'also', 'one'].includes(S.cutIn(steps, at)));
  }
  same(`${name}: it ends there`, S.modeOf(ways), { mode: to, unfinished: false });
  const firstOff = steps.findIndex((s) => s.id === 'remove' || s.id === 'finish'), lastOn = steps.map((s) => s.id).lastIndexOf('add');
  ok(`${name}: everything is added before anything goes`, firstOff < 0 || lastOn < firstOff);
  same(`${name}: and nothing goes without the recovery key at hand`, firstOff >= 0, steps.some((s) => s.id === 'recovery'));
}
same('a key to a password: one is added, the keys go', S.stepsOf(S.planOf(make('key', 'key'), 'password')).map((s) => s.id), ['recovery', 'add', 'remove', 'remove']);
same('a key to either: only added', S.stepsOf(S.planOf(make('key'), 'either')).map((s) => s.id), ['add']);
same('two keys to both: each one is joined', S.planOf(make('key', 'key'), 'both').add.length, 2);
same('both to either: each key again, alone, and the password', S.planOf(make('both', 'both'), 'either').add.map((a) => a.kind), ['password', 'key', 'key']);
same('weaker, said once', [['both', 'either'], ['both', 'key'], ['key', 'either'], ['key', 'password'], ['either', 'key'], ['key', 'both']].map(([a, b]) => S.planOf(make(...(a === 'either' ? ['password', 'key'] : [a])), b).weaker), [true, true, true, false, false, false]);
same('nowhere', S.planOf(make('key'), 'x'), { add: [], remove: [], weaker: false });
{ const steps = S.stepsOf(S.planOf(make('key'), 'both'), { guided: true }); same('the five of the drawings', steps.map((s) => s.id), ['prove', 'recovery', 'add', 'try', 'finish']); same('and what a cut leaves in each', steps.map((_, i) => S.cutIn(steps, i)), ['before', 'before', 'more', 'also', 'one']); }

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
same('a section', ['ways', 'closing', 'file', 'care', 'x', undefined].map(S.sectionOf), ['ways', 'closing', 'file', 'care', 'ways', 'ways']);
same('a name of 60 bytes at most, whole letters', [fitLabel('Llave de casa'), fitLabel('ñ'.repeat(40)).length, fitLabel('🔑'.repeat(20)), fitLabel(null)], ['Llave de casa', 30, '🔑'.repeat(15), '']);
same('and it comes back whole', waysOf([{ id: 'k0', kind: 'key', label: fitLabel('é'.repeat(99)) }])[0].label.length, 30);

console.log(`safe-settings-model-test: ${pass} passed, ${fail} failed`);
process.exit(fail ? 1 : 0);
