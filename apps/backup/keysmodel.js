// keysmodel.js — how encrypted backups are opened, without drawing (docs/BACKUP-KEYS.md): the key sets lord-server tells of (status.keySets), what each way
// needs to be typed or touched, and what is said. Pure: no lord.*, no React (tests: server/tests/backup_keys_model_test.mjs).
//
// A set: { id, sha (of its file), n, mode: 'password' | 'key' | 'both', made, mine, open: seconds left or 0, ways: [{ kind: 'password' | 'key' | 'both' | 'recovery', id, pin, name, added }],
// computers: [{ name, added, this }] }. mine: this computer makes backups with it; false: only opened, from a disk.
export const MODES = Object.freeze(['password', 'key', 'both']);
export const KEYS_MAX = 8;

const sets = (st) => (Array.isArray(st?.keySets) ? st.keySets : []);
export const setById = (st, id) => (id ? sets(st).find((s) => s.id === id) || null : null);
// the one new backups are made with: there is one for all the jobs of this computer
export const ownSet = (st) => sets(st).find((s) => s.mine) || null;
// a destination of the kind that has them. c: it in the settings, d: in the status
// a set on a disk that this computer doesn't know, with what it says it opens with (nobody signed it: it only tells what to ask for)
export const laterOf = (s, d) => (d?.later && typeof d.later === 'object' ? { id: s?.id || '', open: 0, computers: [], ways: [], ...d.later, replaced: !!d.replaced } : null);
// (one of another computer's is known by its disk until it is opened)
export const setOf = (st, c, d) => setById(st, c?.keys || d?.keys) || (c?.keys || d?.keys ? laterOf({ id: c?.keys || d.keys }, d) : null);
// "refused" for what opening them mends: 'join' when this computer lost its copy, 'open' when another one changed them and left it out. '': nothing of that
export const mends = (d) => (d?.why === 'backup.keysLeftOut' ? 'open' : d?.why === 'backup.keysLost' && d.later ? 'join' : '');
// What a destination's folder has that the person has to know, first what stops something → [{ key, title?, first?, body?, count?, id?, more?, deletes?, opens? }]: the texts are backup.keys.<key>.title and .body, or the ones named, and first goes before the body
export function folderNotes(d, open = true) {
  const r = [], bad = Array.isArray(d?.damaged) ? d.damaged : [];
  // Delete only beside one that is broken for everybody, or whose good part is restored here. Any other may still be somebody's, or be read again tomorrow
  const goes = bad.filter((x) => x.left === 'some' || x.left === 'none'), stays = bad.filter((x) => !goes.includes(x));
  if (goes.length) r.push({ key: 'damaged', id: goes[0].id, first: `damaged.${goes[0].left}`, body: 'damaged.body', more: goes.length - 1, deletes: true });
  // (nor does its title say damaged: another computer may restore it whole. Closed, opening them tells what it is)
  const theirs = stays[0]?.left === 'elsewhere', opens = stays.length > 0 && !theirs && !open;
  if (stays.length) r.push({ key: 'damaged', id: stays[0].id, title: theirs ? 'damaged.titleElsewhere' : 'damaged.titleUnknown', first: theirs ? 'damaged.elsewhere' : opens ? 'damaged.openFirst' : 'damaged.unknown', body: 'damaged.stays', more: stays.length - 1, ...(opens ? { opens } : {}) });
  if (d?.unread > 0) r.push({ key: 'unread', count: d.unread });    // the disk fails, or there is no permission: nobody says whose they are, nor that they are lost
  if (d?.newer > 0) r.push({ key: 'newer' });                       // made by a newer LordOS: good, and nobody is told to delete them
  if (d?.older) r.push({ key: 'older' });
  if (d?.others > 0) r.push({ key: 'unsigned', count: d.others });
  return r;
}
// "changed": where another computer's is, and how it opens, when lord-server found it on a disk → { path, folder, disk } or null
export function changedAt(op) {
  const w = String(op?.where || ''), at = w.lastIndexOf('/LordOS-Backups/');
  if (op?.code !== 'changed' || at < 1 || !op.later || typeof op.later !== 'object') return null;
  return { path: w.slice(0, at), folder: w.slice(at + 16), disk: { open: 0, computers: [], ...op.later } };
}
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
// Its security keys. `id` is what each one is called to lord-vault, a hash of its own: never its place in the file, `at`, which is only for drawing
export const keysOf = (s) => (s?.ways || []).map((w, at) => ({ ...w, at })).filter((w) => (w.kind === 'key' || w.kind === 'both') && !w.odd);
// the names of the ones that somebody changed or took off a disk's file: they aren't kept, and it is told which ('' without a name)
export const oddOf = (s) => [...(s?.ways || []).filter((w) => w.odd && (w.kind === 'key' || w.kind === 'both')).map((w) => w.name || ''), ...(s?.gone || [])];
// more than one is called that: they are told apart by their dates
export const twins = (s, name) => keysOf(s).filter((k) => k.name === name).length > 1;
// The keys that go on working after a change without being here, when there is one to leave out. (Joining leaves nobody out: that is done afterwards, with this computer's
// own copy.) removed: the id of the one that is taken off. to: the new mode
export const stayOf = (s, what, { removed, to } = {}) => (!s || what === 'make' || what === 'open' || what === 'join' || (what === 'mode' && !needsKey(to)) || keysOf(s).length < 2 ? [] : keysOf(s).filter((k) => !(what === 'remove' && k.id === removed)));
export const passwordOf = (s) => (s?.ways || []).find((w) => w.kind === 'password') || null;
export const recoveryOf = (s) => (s?.ways || []).find((w) => w.kind === 'recovery') || null;
export const oneKey = (s) => !!s && needsKey(s.mode) && keysOf(s).length === 1;
// what can be done with it here. A key goes only while another one stays
export const canAddKey = (s) => !!s && needsKey(s.mode) && keysOf(s).length < KEYS_MAX;
export const canRemoveKey = (s) => keysOf(s).length > 1;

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
  'last-way', 'no-recovery', 'always-pin', 'key-out', 'busy', 'changed', 'no-room', 'joined', 'not-ours', 'in-window', 'unsure', 'unread', 'replaced', 'mismatch', 'short', 'afar', 'failed']);
export const codeOf = (code) => (!code || code === 'cancelled' ? '' : CODES.includes(code) ? code : 'failed');
