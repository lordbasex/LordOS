// safesettingsmodel.js — a safe's settings (docs/SAFE-SETTINGS.md, apps/safe-settings): what is needed to open it, read from the ways in its
// file and never stored, and how to go from one to another. Pure: no lord.*, no React, no text (tests: server/tests/safe_settings_model_test.mjs).
//
// A way here is safemodel.js's: { id, kind, label, added } and, where lord-server says so, pin and used. The kind 'both' is one slot that
// needs the password and a security key together.
import { canRemove } from './safemodel.js';

export const SECTIONS = Object.freeze(['ways', 'closing', 'file', 'care']);
export const sectionOf = (s) => (SECTIONS.includes(s) ? s : 'ways');

const of = (ways, kind) => (ways || []).filter((w) => w.kind === kind);
export const keysOf = (ways) => (ways || []).filter((w) => w.kind === 'key' || w.kind === 'both');

// ---- what is needed to open it ----
export const MODES = Object.freeze(['password', 'key', 'either', 'both']);
// 'both' next to one that opens it alone is a change that didn't finish: that one still opens it
export function modeOf(ways) {
  const p = of(ways, 'password').length > 0, k = of(ways, 'key').length > 0, b = of(ways, 'both').length > 0;
  return { mode: b ? 'both' : p && k ? 'either' : k ? 'key' : 'password', unfinished: b && (p || k) };
}
// the choices this lord-server can make; one that it can't isn't shown, unless the safe has it already
export const modesFor = ({ both = false } = {}, now = '') => MODES.filter((m) => m !== 'both' || both || now === 'both');

// What a choice adds and what it takes off: { add: [{ kind, key }], remove: [ways], weaker }. key: the way of the key that has to be there for
// it, or null for any. The recovery key is in none of them. weaker: less is needed than before
export function planOf(ways, to) {
  const P = of(ways, 'password'), K = of(ways, 'key'), B = of(ways, 'both'), now = modeOf(ways);
  const add = [], remove = [];
  if (!MODES.includes(to)) return { add, remove, weaker: false };
  const wantP = to === 'password' || to === 'either', wantK = to === 'key' || to === 'either';
  if (wantP && !P.length) add.push({ kind: 'password', key: null });
  if (wantK && !K.length) add.push(...(B.length ? B.map((w) => ({ kind: 'key', key: w })) : [{ kind: 'key', key: null }]));
  if (to === 'both') {
    if (!B.length) add.push(...(K.length ? K.map((w) => ({ kind: 'both', key: w })) : [{ kind: 'both', key: null }]));
    remove.push(...P, ...K);
  } else {
    remove.push(...B);
    if (!wantP) remove.push(...P);
    if (!wantK) remove.push(...K);
  }
  const rank = { both: 2, password: 1, key: 1, either: 0 };
  return { add, remove, weaker: to !== now.mode && rank[to] < rank[now.mode] };
}

// The steps of that change. guided: lord-vault keeps one confirmation for all of them, and tries a way without changing anything (W3, W4).
// Without it each request is confirmed by itself: what is added first, and what is taken off last, each with one that stays.
//   'recovery'   have the recovery key at hand            'prove'   one that opens it today
//   'add'        { add }                                  'try'     the new one, nothing written
//   'remove'     { way }: one that no longer opens it      'finish'  guided: all of them in one write
export function stepsOf(plan, { guided = false } = {}) {
  if (!plan.add.length && !plan.remove.length) return [];
  if (!guided) return [...(plan.remove.length ? [{ id: 'recovery' }] : []), ...plan.add.map((add) => ({ id: 'add', add })), ...plan.remove.map((way) => ({ id: 'remove', way }))];
  return [{ id: 'prove' }, ...(plan.remove.length ? [{ id: 'recovery' }] : []), ...plan.add.map((add) => ({ id: 'add', add })), { id: 'try' }, ...(plan.remove.length ? [{ id: 'finish' }] : [])];
}
// what opens the safe if the power goes in a step: 'before' as until now; 'more' as until now, and maybe with the new one too; 'also' in both ways;
// 'one' in one of the two, the old or the new. Never in none
export function cutIn(steps, i) {
  const s = steps[i], added = steps.slice(0, i).some((x) => x.id === 'add');
  return !s ? 'before' : s.id === 'add' ? 'more' : s.id === 'remove' || s.id === 'finish' ? 'one' : added ? 'also' : 'before';
}
// the ways after one step went well (the tests go through every change with it)
export function after(ways, step, id = 'new') {
  if (step.id === 'add') return [...ways, { id, kind: step.add.kind, label: '', added: 0 }];
  if (step.id === 'remove') return ways.filter((w) => w.id !== step.way.id);
  return ways;
}
// With what a step is confirmed. Adding: any way there is. Taking off: one of the kind that stays, so that it is also the test that it works; never the
// recovery key, which opens it whatever happened to the others
export function proofsFor(ways, step, to) {
  if (step.id !== 'remove') return ways;
  const kinds = to === 'either' ? ['password', 'key'] : to === 'password' ? ['password'] : to === 'key' ? ['key'] : ['both'];
  return ways.filter((w) => w.id !== step.way.id && kinds.includes(w.kind));
}
// the ways there are now and weren't: what a request added, by id
export const added = (before, now) => (now || []).filter((w) => !(before || []).some((x) => x.id === w.id));

// why a way can't be taken off: '' it can; 'recovery' it is only replaced; 'last' nothing else but the recovery key would be left
export const whyStays = (ways, id) => { const w = (ways || []).find((x) => x.id === id); return !w ? 'last' : w.kind === 'recovery' ? 'recovery' : canRemove(ways, id) ? '' : 'last'; };
// one security key, and without it only the recovery key: a second one is worth having
export const oneKeyOnly = (ways) => keysOf(ways).length === 1 && of(ways, 'password').length === 0;
// To ask for the PIN of a key that was added without it, the same key is added again, with its PIN: confirmed with something that isn't a key, because
// lord-vault doesn't take the one that has just confirmed for the new one
export const pinProofs = (ways) => (ways || []).filter((w) => w.kind === 'password' || w.kind === 'recovery');

// ---- when it closes ----
export const sameClosing = (a, b) => ['sleep', 'lock', 'idle', 'key'].every((k) => (a?.[k] ?? false) === (b?.[k] ?? false));

// ---- its file ----
// Can its file go to that name, or that folder? null, or why: a code of nameProblem or of placeFor, 'same', or 'taken'
export function moveProblem({ from, to, place = { ok: true }, name = null, taken = false }) {
  if (name) return name;
  if (to === from) return 'same';
  if (!place.ok) return place.why;
  return taken ? 'taken' : null;
}
// The newest backup that has it, from what each one lists of its folder: { time } of it, null none has it, undefined still being read.
// snaps: newest first, [{ id, time }]; listed(id): the names in its folder there, or null while they are read
export function lastCopy(snaps, name, listed, max = 3) {
  for (const s of (snaps || []).slice(0, max)) {
    const l = listed(s.id);
    if (l === null) return undefined;
    if ((l || []).some((e) => e.name === name && !e.dir)) return { time: s.time, newest: s === snaps[0] };
  }
  return null;
}
