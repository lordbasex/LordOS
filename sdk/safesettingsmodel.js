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
// A way that needs both and that LordOS didn't make as it is now: it isn't counted as one, because it may open the safe with less. What is made of it is a new one
// (one of another kind may be marked too: it can't be brought, only taken off)
export const unsure = (ways) => (ways || []).filter((w) => w.unverified && w.kind !== 'recovery' && w.kind !== 'both');
export const doubtful = (ways) => of(ways, 'both').filter((w) => w.unverified);
const sure = (ways) => of(ways, 'both').filter((w) => !w.unverified);
// 'both' next to one that opens it alone is a change that didn't finish: that one still opens it
export function modeOf(ways) {
  const p = of(ways, 'password').length > 0, k = of(ways, 'key').length > 0, b = sure(ways).length > 0 || (!p && !k && doubtful(ways).length > 0);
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
    const U = doubtful(ways), keys = [...(sure(ways).length ? [] : K), ...U];
    add.push(...keys.map((w) => ({ kind: 'both', key: w })));
    if (!add.length && !sure(ways).length) add.push({ kind: 'both', key: null });
    remove.push(...P, ...K, ...U);
  } else {
    remove.push(...B);
    if (!wantP) remove.push(...P);
    if (!wantK) remove.push(...K);
  }
  const rank = { both: 2, password: 1, key: 1, either: 0 };
  return { add, remove, weaker: to !== now.mode && rank[to] < rank[now.mode] };
}

// The steps of that change with one confirmation for each: what is added first, what is taken off last, each confirmed with one that stays.
//   'recovery'   have the recovery key at hand        'add'   { add }        'remove'   { way }: one that no longer opens it
export function stepsOf(plan) {
  if (!plan.add.length && !plan.remove.length) return [];
  return [...(plan.remove.length ? [{ id: 'recovery' }] : []), ...plan.add.map((add) => ({ id: 'add', add })), ...plan.remove.map((way) => ({ id: 'remove', way }))];
}

// ---- where lord-vault keeps one confirmation for a whole change (safenative.js begin, step, finish, undo) ----
// What is to be added, once it was begun: the plan's, and for each key the safe says has to be there (bring), its new way. A key the plan doesn't name is one
// that a change that was cut left behind. more: { kind }, one more besides, for a new key where both are needed
export function toAdd(ways, goal, bring, more = null) {
  const kind = goal === 'both' ? 'both' : 'key', plan = planOf(ways, goal);
  const keys = (bring || []).map((id) => (ways || []).find((w) => w.id === id)).filter((w) => w && (w.kind === 'key' || w.kind === 'both'));
  return [...plan.add.filter((a) => !a.key), ...keys.map((key) => ({ kind, key })), ...(more ? [{ ...more, key: null }] : [])];
}
// what is left of that: bring as the last answer said; skipped, the keys the person doesn't have here; made: how many without a key of before are done
export const leftToAdd = (list, bring, skipped, made) => { let n = made; return list.filter((a) => (a.key ? bring.includes(a.key.id) && !skipped.includes(a.key.id) : n-- <= 0)); };
// May this key be left out? Not when nothing of its kind would open the safe then
export const maySkip = (left, add, ways, kind) => !!add?.key && (left.filter((a) => a.kind === kind).length > 1 || (ways || []).some((w) => w.kind === kind));
// The steps as they are shown: 'prove' one that opens it today, 'recovery' only when something goes, 'add' each, 'finish' confirmed with what is new, and then the rest goes
export const guidedSteps = (list, goes) => [{ id: 'prove' }, ...(goes ? [{ id: 'recovery' }] : []), ...list.map((add) => ({ id: 'add', add })), { id: 'finish', goes: !!goes }];
// With what the last step is confirmed: what was made now, or what stays when nothing was. Never the recovery key, nor what goes
export function finishProofs(ways, goes, made) {
  const stay = (ways || []).filter((w) => w.kind !== 'recovery' && !(goes || []).includes(w.id)), fresh = stay.filter((w) => (made || []).includes(w.id));
  return fresh.length ? fresh : stay;
}
// With what it is begun. another password, or the PIN, of a safe that needs both: with both, so that the password it goes on with is known
export const beginProofs = (ways, goal) => (goal === 'pin' || goal === 'more' ? (of(ways, 'both').length ? of(ways, 'both') : ways) : ways) || [];
// does what was typed to begin serve as the password of what is joined?
export const typedPassword = (proof) => proof === 'password' || proof === 'both';
// how long is left of it is said only in its last minute
export const nearlyOver = (until, now) => until > 0 && until - now < 60000;
// A key that has its PIN now, for a safe that doesn't ask for it, and the person hasn't said that it is fine: the notice's. leave: `leaveKey` of each
export const leaveKey = (path, w) => `${path}|${w.id}|${w.added}`;
export const pinNotice = (path, ways, leave) => keysOf(ways).find((w) => w.hasPin && w.pin === false && !(leave || []).includes(leaveKey(path, w))) || null;

// what opens the safe if the power goes in a step: 'before' as until now; 'more' as until now, and maybe with the new one too; 'also' in both ways;
// 'one' in one of the two, the old or the new. Never in none
export function cutIn(steps, i) {
  const s = steps[i], added = steps.slice(0, i).some((x) => x.id === 'add');
  return !s ? 'before' : s.id === 'add' ? 'more' : s.id === 'remove' || (s.id === 'finish' && s.goes) ? 'one' : added ? 'also' : 'before';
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

// A change that was left in the middle, from the ways there were when it began: { now: what opens it, gone: what no longer does }. The same number with another
// date is another way
export function sinceThen(was, ways) {
  const now = ways || [];
  return { now, gone: (was || []).filter((w) => !now.some((x) => x.id === w.id && x.added === w.added)) };
}

// One security key in its old way and in its new one, while a change to "both together" isn't finished: { both, alone }, or null. The new way takes the name of the
// old one, and two keys never get the same name when they are added; where there are more than these two of that name, which goes with which isn't known
export function sameKey(ways, w) {
  if (!w?.label || (w.kind !== 'key' && w.kind !== 'both')) return null;
  const l = keysOf(ways).filter((x) => x.label === w.label), both = l.find((x) => x.kind === 'both'), alone = l.find((x) => x.kind === 'key');
  return l.length === 2 && both && alone ? { both, alone } : null;
}
// the keys as things, one row for each: [{ way, alone: the way of the same key that still opens it by itself, or null }]
export const keyRows = (ways) => keysOf(ways).filter((w) => sameKey(ways, w)?.alone !== w).map((w) => ({ way: w, alone: sameKey(ways, w)?.alone || null }));

// The ways, each with `shown`: what it is called, and when others are called the same, when it was added too: the day, or the time also when the day is the same,
// or a number where it isn't known. name(w): what it is called; date(ms), time(ms, seconds): as the person reads them
export function named(ways, name, date, time) {
  const all = ways || [];
  const at = (w, l) => {
    if (!w.added) return String(l.filter((x) => !x.added).indexOf(w) + 1);
    const day = date(w.added), same = l.filter((x) => x !== w && x.added && date(x.added) === day);
    return !same.length ? day : `${day} ${time(w.added, same.some((x) => time(x.added, false) === time(w.added, false)))}`;
  };
  return all.map((w) => { const n = name(w), l = all.filter((x) => name(x) === n); return { ...w, shown: l.length < 2 || sameKey(all, w) ? n : `${n} (${at(w, l)})` }; });
}
// what no longer opens the safe and has to be said: not a key that is still there in its other way
export const goneFor = (now, gone) => gone.filter((w) => !sameKey([...now, w], w));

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
// What Backups knows of the file rel (from the home folder; '' it isn't in it): { state, why, time, before }
//   'none' nothing makes backups   'outside' it is in none of them   'copied' the newest one that has it: time   'never' every one that was looked at was read, and it isn't in it
//   'reading'   'away' its disk isn't here   'unknown' it can't be known: why 'locked' (encrypted, and not open now) or ''
// jobs: [{ id, sources, exclude, dests: [{ id, include }] }], backup.config({ jobs: true })'s. now(job, dest): that destination's status; sets: status.keySets
// partial: there are more jobs than these, that can't be read (status.settings)
// list(at) and ls(id, dir, at): backup's. changed: ms, when the newest thing that opens the safe was added; before: a copy from before it was found
export function copiesOf({ rel, jobs, now, sets = [], list, ls, changed = 0, partial = false }) {
  const under = (x, p) => x === p || x === '' || p.startsWith(`${x}/`);
  const all = (jobs || []).flatMap((j) => (j.dests || []).map((d) => ({ j, d })));
  const more = { state: 'unknown', why: '' };
  if (!all.length) return partial ? more : { state: 'none' };
  const its = all.filter(({ j, d }) => rel && j.sources.some((x) => under(x, rel)) && !(j.exclude || []).some((x) => under(x, rel)) && (!d.include || d.include.some((x) => under(x, rel))));
  if (!its.length) return partial && rel ? more : { state: 'outside' };
  if (/[\0-\x1f\x7f]/.test(rel)) return more;                 // Backups can't be asked for such a name
  const cut = rel.lastIndexOf('/'), dir = cut < 0 ? '' : rel.slice(0, cut), name = rel.slice(cut + 1);
  let time = 0, before = false;
  const found = new Set();
  for (const { j, d } of its) {
    const s = now(j, d) || {}, at = { job: j.id, dest: d.id };
    if (s.checking || s.available === null) { found.add('reading'); continue; }
    if (s.available === false) { found.add('away'); continue; }
    // the names are encrypted too, and what opens them isn't there now
    if (s.keys && !(sets.find((x) => x.id === s.keys)?.open > 0)) { found.add('locked'); continue; }
    let why = '';
    const names = (id) => {
      try {
        const l = ls(id, dir, at);
        if (l?.length >= LS_MAX) why = why || 'unknown';       // there may be more in it
        return l;
      } catch (e) {
        if (e?.code === 'backup.openFirst') why = 'locked'; else if (e?.code !== 'backup.badPath') why = why || 'unknown';      // (badPath: that folder isn't in that one, and nothing else: server/src/backup/backup.c ls_read)
        return [];
      }
    };
    let snaps = [];
    try { snaps = [...(list(at) || [])].sort((a, b) => b.time - a.time); } catch (e) { why = 'unknown'; }
    const last = lastCopy(snaps, name, names);
    if (last === undefined) found.add('reading');
    else if (last) {
      time = Math.max(time, last.time);
      if (changed && lastCopy(snaps.filter((x) => x.time * 1000 < changed), name, names)) before = true;
    // there may be others that this computer can't list: made by another one, damaged, by a newer LordOS, or with keys it doesn't have
    } else if (why || s.unreadable || s.later || s.others > 0 || s.newer > 0 || s.unread > 0 || s.damaged?.length || UNREAD.includes(s.why)) found.add(why || 'unknown');
  }
  if (time) return { state: 'copied', time, before };
  for (const x of ['reading', 'locked', 'unknown', 'away']) if (found.has(x)) return x === 'locked' || x === 'unknown' ? { state: 'unknown', why: x === 'locked' ? x : '' } : { state: x };
  return partial ? more : { state: 'never' };
}
const LS_MAX = 20000;                                 // what Backups lists of a folder
const UNREAD = ['backup.keysLost', 'backup.keysLeftOut', 'backup.keysUnread', 'backup.keysOther', 'backup.keysGone', 'backup.readFailed'];
