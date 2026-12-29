// keysmodel.js — how encrypted backups are opened, without drawing (docs/BACKUP-KEYS.md): the key sets lord-server tells of (status.keySets), what each way
// needs to be typed or touched, and what is said. Pure: no lord.*, no React (tests: server/tests/backup_keys_model_test.mjs).
//
// A set: { id, n, mode: 'password' | 'key' | 'both', made, mine, open: seconds left or 0, ways: [{ kind: 'password' | 'key' | 'both' | 'recovery', pin, name, added }],
// computers: [{ name, added, this }] }. mine: this computer makes backups with it; false: only opened, from a disk.
export const MODES = Object.freeze(['password', 'key', 'both']);
export const KEYS_MAX = 8;

const sets = (st) => (Array.isArray(st?.keySets) ? st.keySets : []);
export const setById = (st, id) => (id ? sets(st).find((s) => s.id === id) || null : null);
// the one new backups are made with: there is one for all the jobs of this computer
export const ownSet = (st) => sets(st).find((s) => s.mine) || null;
// a destination of the kind that has them. c: it in the settings, d: in the status
// a set on a disk that this computer doesn't know, with what it says it opens with (nobody signed it: it only tells what to ask for)
export const laterOf = (s, d) => (d?.later && typeof d.later === 'object' ? { id: s?.id || '', open: 0, computers: [], ways: [], ...d.later } : null);
// (one of another computer's is known by its disk until it is opened)
export const setOf = (st, c, d) => setById(st, c?.keys || d?.keys) || (c?.keys || d?.keys ? laterOf({ id: c?.keys || d.keys }, d) : null);
export const hasKeys = (c, d) => !!(c?.keys || d?.keys);
export const isOpen = (s) => !!s && s.open > 0;
export const minutesLeft = (s) => (isOpen(s) ? Math.max(1, Math.ceil(s.open / 60)) : 0);

// a disk's set that asks for less than the one this computer has under that name: both together before, and now one of them. It is said before anything is typed: whoever knows the
// password can write such a set, and lord-vault refuses it only after it was opened (docs/BACKUP-KEYS.md 9)
export const asksLess = (own, s) => !!own && !!s && own !== s && own.id === s.id && own.mode === 'both' && (s.mode === 'password' || s.mode === 'key');
export const needsPassword = (mode) => mode === 'password' || mode === 'both';
export const needsKey = (mode) => mode === 'key' || mode === 'both';
// what a way of opening it is called in the native's words: its own mode, or the recovery key
export const proofsOf = (s) => (s ? [s.mode, ...(s.ways.some((w) => w.kind === 'recovery') ? ['recovery'] : [])] : []);
// its security keys, with the number lord-vault takes them away by (the place among all its ways)
export const keysOf = (s) => (s?.ways || []).map((w, at) => ({ ...w, at })).filter((w) => w.kind === 'key' || w.kind === 'both');
export const passwordOf = (s) => (s?.ways || []).find((w) => w.kind === 'password') || null;
export const recoveryOf = (s) => (s?.ways || []).find((w) => w.kind === 'recovery') || null;
export const oneKey = (s) => !!s && needsKey(s.mode) && keysOf(s).length === 1;
// what can be done with it here. A key goes only while another one stays
export const canAddKey = (s) => !!s && needsKey(s.mode) && keysOf(s).length < KEYS_MAX;
export const canRemoveKey = (s) => keysOf(s).length > 1;

// Every change makes a new file of the set, and a security key only goes on in it if it is touched: the ones that stay, besides the one that shows who asks
// (hand: its `at`; undefined with the recovery key). removed: the `at` of the one that is taken off. to: the new mode
export const othersOf = (s, what, { hand, removed, to } = {}) => (!s || what === 'make' || what === 'open' || (what === 'mode' && !needsKey(to)) ? []
  : keysOf(s).filter((k) => k.at !== hand && !(what === 'remove' && k.at === removed)));
// the one it is supposed that is plugged in: the first that isn't being taken off
export const handOf = (s, what, removed) => { const k = keysOf(s); return (k.find((w) => !(what === 'remove' && w.at === removed)) || k[0])?.at; };
// what lord-vault is told: a letter for each way (vault/bkways.h). out: the `at` of the ones that are left out. The one at hand has one too: if another of them
// confirms instead, that one is asked for by its name and nothing has to begin again
export const othersWord = (s, others, out, hand) => (others.length ? (s.ways || []).map((w, at) => (at === hand ? 'k' : others.some((k) => k.at === at) ? (out.includes(at) ? 'l' : 'k') : '-')).join('') : '');

// The security keys that this change will have touched: 'open' one that the set has, 'make' a new one, or both of them, one after the other
//   what: 'make' | 'open' | 'join' | 'add' | 'remove' | 'password' | 'mode' | 'recovery'; proof: how it is shown who asks; to: the new mode
export function usesOf(what, { proof, to, withKey } = {}) {
  const r = [];
  if (what !== 'make' && needsKey(proof)) r.push('open');
  if ((what === 'make' && needsKey(to)) || what === 'add' || (what === 'mode' && withKey)) r.push('make');
  return r;
}
// a change of mode asks for a security key when it had none, and for a password when it had none
export const modeWants = (s, to) => ({ key: needsKey(to) && !keysOf(s).length, password: needsPassword(to) && !needsPassword(s?.mode) });

// Which recovery key goes with this: every new one is shown once, and nothing is saved until it was typed back
export const newRecovery = (what) => what === 'make' || what === 'mode' || what === 'recovery';

// The first backup of the new kind copies everything once more → { size, more, room: 'yes' | 'no' | '' not known yet }
export function firstCost(total, free) {
  if (!total) return { size: 0, more: false, room: '' };
  return { size: total.size, more: !!total.more, room: !(free > 0) ? '' : total.size > free ? 'no' : total.more ? '' : 'yes' };
}

// What lord-server says of the question → what is drawn: 'none', 'insert', 'touch', 'work', 'recovery', 'saving', 'done', 'error'
export const opStep = (op, id) => (!op || (id && op.id !== id) ? 'none' : ['insert', 'touch', 'work', 'recovery', 'saving', 'done', 'error'].includes(op.st) ? op.st : 'work');
export const opBusy = (step) => ['insert', 'touch', 'work', 'saving'].includes(step);
// The codes of a question (bkopen.h), each with its text: backup.keys.err.<code>. The person's own Cancel says nothing
export const CODES = Object.freeze(['wrong', 'other-key', 'other-way', 'pin', 'pin-needed', 'pin-unset', 'pin-locked', 'no-key', 'no-touch', 'key-unsupported', 'key-needed', 'password-needed', 'not-set', 'newer', 'full',
  'last-way', 'no-recovery', 'always-pin', 'keys-away', 'busy', 'changed', 'no-room', 'joined', 'not-ours', 'mismatch', 'short', 'afar', 'failed']);
export const codeOf = (code) => (!code || code === 'cancelled' ? '' : CODES.includes(code) ? code : 'failed');
