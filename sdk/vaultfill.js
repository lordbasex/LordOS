// vaultfill.js — the Terminal's password bars, <AutofillButton> and <SaveLoginOffer> over every vault that is open
// (docs/PASSWORDS-VAULTS.md 6, V6), the pure part. server/tests/vault_fill_model_test.mjs.
//
// What lord.vault.fillList() answers (server/src/vault/vfill.c), when the person has several vaults:
//   { save, vaults: [{ no, name, open }], entries: [{ vault, id, cat, title, sub, url, host }], late: [no] }
//   only the open ones, in the list's order; no secret. save: the vault the last sign-in was saved in from outside
//   Passwords. late: open, and it didn't answer in time. open: which opening of that vault this is; what is asked of it says it back
// The same item may be in two vaults under the same id (an item that another program copied), with another password in each: an
// item is its vault AND its id, everywhere here.
//
//   readFill(answer, first)     that answer as it may be used, or null: anything about a vault it didn't list is dropped. first: what a
//                               vault without a name is called. Two with the same name are told apart by a number ("Work", "Work 2")
//   several(open)               the person has several vaults, and one or more are open: each is named, also when only one is open
//   calledOf(open, no)          a vault's name; '' when it isn't open
//   openingOf(open, no)         which opening of it this is; 0 when it isn't open
//   onlyFirst(open)             the same with only the principal, where a password JavaScript has goes and comes from
//   saveOrder(open)             the vaults to choose from when saving: the last one used first, then the list's order
//   itemKey(e)                  what tells an item from every other
//   saveVault(open, chosen)     where a sign-in is saved: the chosen one while it is open, else the last one used, else the principal, else the
//                               first that is open; null when none is
//   lateNames(open)             the names of those that didn't answer
//   saveStep(state, event)      where a sign-in is saved, from what the person does and what lord-server says (below)
//   saveNotes(state)            what has to be said about it: [[what, name]]

const num = (n) => Number.isInteger(n) && n >= 0;
const text = (s) => (typeof s === 'string' ? s : '');

export function readFill(answer, first = '') {
  if (!answer || typeof answer !== 'object' || !Array.isArray(answer.vaults)) return null;
  const vaults = [];
  for (const v of answer.vaults) if (v && num(v.no) && !vaults.some((x) => x.no === v.no)) vaults.push({ no: v.no, name: text(v.name) || first, open: num(v.open) ? v.open : 0 });
  const own = new Set(vaults.map((v) => v.name.toLowerCase())), used = new Set();
  for (const v of vaults) {
    let name = v.name;
    // the second one of the same name, and never a number that makes it another vault's name
    for (let i = 2; used.has(name.toLowerCase()) || (name !== v.name && own.has(name.toLowerCase())); i++) name = `${v.name} ${i}`;
    used.add(name.toLowerCase());
    v.name = name;
  }
  const listed = (no) => vaults.some((v) => v.no === no);
  const entries = (Array.isArray(answer.entries) ? answer.entries : []).filter((e) => e && num(e.vault) && listed(e.vault) && typeof e.id === 'string' && e.id)
    .map((e) => ({ vault: e.vault, id: e.id, cat: text(e.cat), title: text(e.title), sub: text(e.sub), url: text(e.url), host: text(e.host) }));
  return { save: num(answer.save) ? answer.save : 0, vaults, entries, late: (Array.isArray(answer.late) ? answer.late : []).filter(listed) };
}

// none that can be asked: all locked; somebody else sees the screen by now; or lord-server couldn't look. What a form that already had
// several goes on with, so it never turns into the one-vault form, which would save in the first
export const NONE_OPEN = Object.freeze({ save: 0, vaults: [], entries: [], late: [] });
export const WATCHED = Object.freeze({ ...NONE_OPEN, watched: true });
export const NOT_LOOKED = Object.freeze({ ...NONE_OPEN, failed: true });
export const several = (open) => !!open && open.vaults.length > 0;
export const openingOf = (open, no) => (open && open.vaults.find((v) => v.no === no)?.open) || 0;
export const onlyFirst = (open) => (open ? { ...open, save: 0, vaults: open.vaults.filter((v) => v.no === 0), entries: open.entries.filter((e) => e.vault === 0), late: open.late.filter((no) => no === 0) } : open);
export const calledOf = (open, no) => (open && open.vaults.find((v) => v.no === no)?.name) || '';
export const saveOrder = (open) => { const first = saveVault(open); return open ? [...open.vaults.filter((v) => v.no === first), ...open.vaults.filter((v) => v.no !== first)] : []; };
export const itemKey = (e) => `${e.vault || 0}:${e.id}`;

export function saveVault(open, chosen) {
  const has = (no) => !!open && open.vaults.some((v) => v.no === no);
  if (chosen !== undefined && chosen !== null && has(chosen)) return chosen;
  if (!open || !open.vaults.length) return null;
  return has(open.save) ? open.save : has(0) ? 0 : open.vaults[0].no;
}

export const lateNames = (open) => (open ? open.late.map((no) => open.vaults.find((v) => v.no === no).name) : []);

// ---- saving a sign-in: <SaveLoginOffer> and the Terminal's bar ----
//
// lord-server doesn't wait for lord-vault: its word comes later, and by then the vault may have been locked, somebody may be watching, or the
// person may have been told that there is no answer and have chosen another one. Nothing is chosen for the person after something went wrong.
//   { vaults, to, had, busy, lost, hang, bad, locked, done }
//   vaults: openVaults(), null as with one vault. to: the one chosen, or null. had: the one that was, when somebody came to look: chosen again when
//   they leave. busy, lost: { no, name }, the one it is on its way to, the one that was locked. hang: [{ no, name }], the ones that haven't answered
//   yet (it may be saved in each). bad: it couldn't be saved. locked: as with one vault, and it is
// events: one { locked } | look { vaults } | choose { no } | send | said { no, word } | watched
export const ONE_VAULT = -1;
export const SAVE_START = Object.freeze({ vaults: null, to: null, had: null, busy: null, lost: null, hang: Object.freeze([]), bad: false, locked: false, done: false });

export function saveStep(s, e) {
  const has = (v, no) => v.vaults.some((x) => x.no === no);
  if (e.t === 'one') return { ...s, locked: !!e.locked };
  if (e.t === 'look') {
    const v = e.vaults;
    if (v.failed && several(s.vaults)) return s;
    const to = s.to !== null && has(v, s.to) ? s.to : s.lost ? (has(v, s.lost.no) ? s.lost.no : null) : s.had !== null ? (has(v, s.had) ? s.had : null) : saveVault(v);
    return { ...s, vaults: v, to, had: to === null ? s.had : null };
  }
  if (e.t === 'choose') return s.busy || !s.vaults || !has(s.vaults, e.no) ? s : { ...s, to: e.no, had: null, bad: false };
  if (e.t === 'send') {
    if (s.busy || (s.vaults && s.to === null)) return s;
    return { ...s, busy: s.vaults ? { no: s.to, name: calledOf(s.vaults, s.to) } : { no: ONE_VAULT, name: '' }, lost: null, bad: false, locked: false };
  }
  if (e.t === 'watched') return s.vaults ? { ...s, vaults: WATCHED, to: null, had: s.to ?? s.had } : s;
  if (e.t !== 'said') return s;
  if (e.word === 'ok') return { ...s, busy: null, hang: [], done: true };
  const mine = !!s.busy && s.busy.no === e.no, was = s.hang.find((x) => x.no === e.no);
  if (!mine && !was) return s;
  const who = mine ? s.busy : was, others = s.hang.filter((x) => x.no !== e.no), n = { ...s, busy: mine ? null : s.busy, hang: e.word === 'late' ? [...others, who] : others };
  if (e.word === 'late' || n.busy) return n;
  if (e.word === 'watched') return { ...n, vaults: WATCHED, to: null, had: s.to ?? s.had };
  if (e.word === 'locked') return s.vaults ? { ...n, lost: who, to: null } : { ...n, locked: true };
  return { ...n, bad: true };
}

// [['locked'] | ['notSaved', name] | ['watched'] | ['notLooked'] | ['failed'] | ['waiting'] | ['mayBeSaved', name] | ['both', name]]
export function saveNotes(s) {
  const out = [], v = s.vaults;
  if (v && v.watched) out.push(['watched']);
  else if (v && v.failed) out.push(['notLooked']);
  else if (s.lost) out.push(['notSaved', s.lost.name]);
  else if (s.locked || (v && !v.vaults.length)) out.push(['locked']);
  if (s.bad) out.push(['failed']);
  for (const x of s.hang) out.push(x.no === ONE_VAULT ? ['waiting'] : s.to === null || s.to === x.no ? ['mayBeSaved', x.name] : ['both', x.name]);
  return out;
}
