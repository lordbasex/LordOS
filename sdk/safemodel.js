// safemodel.js — safes (docs/ENCRYPTED-DISKS.md part A; "Caja fuerte", "Cofre"): an encrypted file that opens as a disk
// in Files. The pure half: names, sizes and places, a safe's states, the sidebar's list, when one closes by itself, the
// recovery key's groups, the ways to open and what each error says. No lord.*, no React and no text of a password
// (tests: server/tests/safe_model_test.mjs). The native calls are safenative.js's; the sheets are safesheets.jsx.
//
// NOT IN ANY RELEASE: lord-server has no safes yet, and without them nothing of this shows (safe.js safesAvailable).

// ---- names ----

export const SAFE_EXT = 'safe';
export const isSafeName = (name) => typeof name === 'string' && /[^/]\.safe$/i.test(name);
export const isSafeEntry = (e) => !!e && !e.dir && !e.app && !e.trash && !e.arc && !e.netHost && !e.netWay && isSafeName(e.name);
const base = (path) => String(path || '').split('/').pop();
const folder = (path) => { const p = String(path || ''); const i = p.lastIndexOf('/'); return i > 0 ? p.slice(0, i) : '/'; };
// what a safe is called: its file's name without the extension
export const safeName = (path) => base(path).replace(/\.safe$/i, '');

// The name typed for a new safe: null when it can be used, else why: 'empty', 'chars' (/, control characters, a leading
// dot) or 'long' (the file's name takes at most 255 bytes, and the disk it opens as carries the same one).
export const NAME_MAX_BYTES = 200;
const bytes = (s) => { let n = 0; for (const c of s) { const k = c.codePointAt(0); n += k < 0x80 ? 1 : k < 0x800 ? 2 : k < 0x10000 ? 3 : 4; } return n; };
export function nameProblem(typed) {
  const n = String(typed ?? '').trim();
  if (!n) return 'empty';
  // eslint-disable-next-line no-control-regex
  if (n.startsWith('.') || /[/\u0000-\u001f\u007f-\u009f‎‏‪-‮⁦-⁩]/.test(n)) return 'chars';
  if (bytes(n) > NAME_MAX_BYTES) return 'long';
  return null;
}
// the file a name makes in a folder ("Papers" and "Papers.safe" make the same one)
export const safeFile = (dir, typed) => `${dir === '/' ? '' : dir}/${String(typed).trim().replace(/\.safe$/i, '')}.${SAFE_EXT}`;
// a name nothing has in the folder: "Papers", "Papers 2"… taken: the names there
export function freeSafeName(wanted, taken) {
  const have = new Set([...(taken || [])].map((n) => String(n).toLowerCase()));
  for (let i = 1; i < 1000; i++) { const n = i === 1 ? wanted : `${wanted} ${i}`; if (!have.has(`${n}.${SAFE_EXT}`.toLowerCase())) return n; }
  return wanted;
}

// ---- how large, and where ----

const GB = 1024 ** 3, TB = 1024 ** 4;
export const MIN_SIZE = GB;                 // the smallest safe
export const LOW_SPACE = GB;                // the disk under it with less than this: the safe warns (section 9)
export const FAT_MAX = 4 * GB - 1;          // the largest file FAT32 holds
const SIZES = [1 * GB, 2 * GB, 5 * GB, 10 * GB, 20 * GB, 50 * GB, 100 * GB, 200 * GB, 500 * GB, 1 * TB, 2 * TB];
const USUAL = 20 * GB;

const within = (path, dir) => path === dir || dir === '/' || path.startsWith(`${dir}/`);
const NETWORK_FS = ['cifs', 'smb3', 'nfs', 'nfs4', 'fuse.sshfs', 'fuse.curlftpfs', 'fuse.davfs', 'davfs', '9p', 'virtiofs'];
const FAT = ['vfat', 'msdos'], NO_HOLES = [...FAT, 'exfat'];

// Can a safe be kept in dir? { ok, why, full, max }. why: 'network' (a share), 'cloud' (a Cloud account), 'inside'
// (another safe), 'readonly' (not the person's). full: that disk takes the whole size at once (no sparse files); max:
// the largest file it holds, or null. volumes: lord.fs.volumes(); mounts: the folders of the open safes; remote: the
// mount table says dir is somewhere else (fs.isRemote). The native decides again.
export function placeFor({ dir, home, volumes = [], mounts = [], remote = false } = {}) {
  const no = (why) => ({ ok: false, why, full: false, max: null });
  if (typeof dir !== 'string' || !dir.startsWith('/')) return no('readonly');
  if (mounts.some((m) => m && within(dir, m))) return no('inside');
  const vol = volumes.filter((v) => v && within(dir, v.path)).sort((a, b) => b.path.length - a.path.length)[0] || null;
  if (dir.startsWith(`${home}/Cloud/`) || vol?.fs === 'fuse.rclone') return no('cloud');
  if (remote || (vol && NETWORK_FS.includes(vol.fs))) return no('network');
  if (!vol && !within(dir, home)) return no('readonly');
  const f = String(vol?.fs || '');
  return { ok: true, why: null, full: NO_HOLES.includes(f), max: FAT.includes(f) ? FAT_MAX : null };
}

// The sizes "Up to" offers for the space free there, smallest first: never more than what is free, and never more than
// the disk's largest file. Empty: not even the smallest fits.
export function sizeChoices(free, place = {}) {
  const top = Math.min(Number(free) || 0, place.max || Infinity);
  const out = SIZES.filter((s) => s <= top);
  // FAT32 on a disk with room: 4 GB is a size of its own there (one byte less than it)
  if (place.max && place.max <= (Number(free) || 0) && !out.includes(place.max)) out.push(place.max);
  return out;
}
// the one chosen at first: 20 GB, or the largest that leaves half of the disk free
export function usualSize(free, place = {}) {
  const c = sizeChoices(free, place);
  if (!c.length) return 0;
  const half = c.filter((s) => s <= Math.min(USUAL, (Number(free) || 0) / 2));
  return half.length ? half[half.length - 1] : c[0];
}

// ---- a safe's states ----
//
//   closed → opening → (touch) → open → closing → closed
//                 ↘ error            ↘ busy → closing…
//
// opening: the password is being tried, or the disk inside checked; touch: the security key waits for a finger; busy:
// it didn't close because a program is using it (by: who and what); error: the last try failed (code), still closed.
export const STATES = Object.freeze(['closed', 'opening', 'touch', 'open', 'busy', 'closing', 'error']);
export const CLOSED = Object.freeze({ state: 'closed' });
export const isOpenState = (s) => !!s && (s.state === 'open' || s.state === 'busy' || s.state === 'closing');
export const isWorking = (s) => !!s && (s.state === 'opening' || s.state === 'touch' || s.state === 'closing');

// what one event makes of a state; an event that doesn't belong to it changes nothing
export function safeNext(s, ev) {
  const at = s && STATES.includes(s.state) ? s.state : 'closed';
  const cur = s || CLOSED;
  switch (ev?.type) {
    case 'open': return at === 'closed' || at === 'error' ? { state: 'opening' } : cur;
    case 'touch': return at === 'opening' || at === 'touch' ? { state: 'touch' } : cur;
    case 'work': return at === 'touch' ? { state: 'opening' } : cur;           // touched: the rest goes on
    // (what lord-server says is open is open, whatever was thought here: another window opened it)
    case 'opened': return { state: 'open', mount: ev.mount || cur.mount || '' };
    case 'failed':
      if (at === 'closing') return { state: 'open', mount: cur.mount, error: errorCode(ev.code) };
      if (at !== 'opening' && at !== 'touch') return cur;
      return SILENT.includes(ev.code) ? { state: 'closed' } : { state: 'error', error: errorCode(ev.code) };
    case 'close': return at === 'open' || at === 'busy' ? { state: 'closing', mount: cur.mount } : cur;
    case 'busy': return at === 'closing' || at === 'open' || at === 'busy' ? { state: 'busy', mount: cur.mount, by: usersOf(ev.by) } : cur;
    case 'leave': return at === 'busy' ? { state: 'open', mount: cur.mount } : cur;
    case 'closed': return { state: 'closed' };
    default: return cur;
  }
}

// who is using it, as the busy sheet lists them: { app, file }, cleaned (the names come from other programs), the same
// one once, at most 20
export function usersOf(by) {
  const out = [], seen = new Set();
  // eslint-disable-next-line no-control-regex
  const clean = (v) => String(v ?? '').replace(/[\u0000-\u001f\u007f-\u009f‎‏‪-‮⁦-⁩]+/g, ' ').trim().slice(0, 120);
  for (const u of Array.isArray(by) ? by : []) {
    const x = { app: clean(u?.app), file: clean(base(u?.file)) };
    const k = `${x.app}\n${x.file}`;
    if ((!x.app && !x.file) || seen.has(k)) continue;
    seen.add(k);
    out.push(x);
    if (out.length >= 20) break;
  }
  return out;
}

// ---- the sidebar's safes ----
// The known ones: only paths, of the safes opened from this computer, the newest last. Files keeps them in its settings.
export const KNOWN_MAX = 32;
export const cleanKnown = (list) => (Array.isArray(list) ? list : []).filter((p, i, a) => typeof p === 'string' && p.startsWith('/') && p.length < 4096 && isSafeName(p) && a.indexOf(p) === i).slice(-KNOWN_MAX);
export const knownWith = (list, path) => { const l = cleanKnown(list); return l.includes(path) || !isSafeName(path) ? l : cleanKnown([...l, path]); };
export const knownWithout = (list, path) => cleanKnown(list).filter((p) => p !== path);
// the file, or a folder it is in, was renamed or moved in Files
export const knownMoved = (list, from, to) => cleanKnown(cleanKnown(list).map((p) => (p === from ? to : p.startsWith(`${from}/`) ? to + p.slice(from.length) : p)));

// The rows, in the order the safes were first opened: { path, name, state, mount, open }. safes: path → state (safe.js);
// exists(path): is the file there now (one on a disk that isn't plugged in has no row, and comes back with it).
// Two safes of the same name say which folder each is in (where).
export function sidebarSafes(known, safes, exists = () => true) {
  const map = safes || {};
  const paths = cleanKnown(known);
  for (const p of Object.keys(map)) if (isOpenState(map[p]) && !paths.includes(p)) paths.push(p);
  const rows = paths.filter((p) => isOpenState(map[p]) || exists(p)).map((p) => {
    const s = map[p] || CLOSED;
    return { path: p, name: safeName(p), state: s.state, mount: isOpenState(s) ? s.mount || '' : '', open: isOpenState(s) };
  });
  for (const r of rows) if (rows.some((x) => x !== r && x.name === r.name)) r.where = base(folder(r.path)) || '/';
  return rows;
}
// the open safe a folder is in, or null; and the open ones among some paths (their files are not moved or trashed)
export const safeAt = (safes, dir) => Object.keys(safes || {}).find((p) => isOpenState(safes[p]) && safes[p].mount && within(String(dir || ''), safes[p].mount)) || null;
export const openAmong = (safes, paths) => Object.keys(safes || {}).filter((p) => isOpenState(safes[p]) && (paths || []).some((x) => within(p, x)));

// ---- what is inside isn't written outside (section 7; insafe.js) ----
// Does a text have the path of one of the folders in it, as a path or in a file: address? "/media/ana/Papers 2" isn't in
// "/media/ana/Papers".
const inText = (s, f) => {
  for (const p of [f, encodeURI(f)]) for (let i = s.indexOf(p); i >= 0; i = s.indexOf(p, i + 1)) { const c = s[i + p.length]; if (c === undefined || '/"\'\n\r\t\0#?<>|'.includes(c)) return true; }
  return false;
};
// a text that is a path as a whole ("~/x", a file: address too), else ''
const pathOf = (s) => { if (s.length > 4096 || !/^(\/|~\/|file:\/\/\/)/.test(s) || /[\n\0]/.test(s)) return ''; if (!s.startsWith('file:')) return s; try { return decodeURIComponent(s.slice(7)); } catch (e) { return ''; } };
// folders: the paths. v: anything JSON has; deep, keys included. leads (optional): does this path lead into one by another way,
// a link? (lord-server's answer: the text alone can't tell)
export function namesAny(folders, v, leads) {
  if (typeof v === 'string') { if (folders.some((f) => f && inText(v, f))) return true; const p = leads && folders.length ? pathOf(v) : ''; return !!p && leads(p); }
  if (Array.isArray(v)) return v.some((x) => namesAny(folders, x, leads));
  if (v && typeof v === 'object') return Object.entries(v).some(([k, x]) => namesAny(folders, k, leads) || namesAny(folders, x, leads));
  return false;
}
// The same value without it: a list loses the whole item that names one (its other members say what it was called), an
// object the member or the key that does. The very same value when there is nothing to leave out.
export function withoutNames(folders, v, leads) {
  if (!namesAny(folders, v, leads)) return v;
  if (typeof v === 'string') return '';
  if (Array.isArray(v)) return v.filter((x) => !namesAny(folders, x, leads));
  const out = {};
  for (const [k, x] of Object.entries(v)) {
    if (namesAny(folders, k, leads) || (typeof x === 'string' && namesAny(folders, x, leads))) continue;
    out[k] = withoutNames(folders, x, leads);
  }
  return out;
}

// ---- when it closes by itself (section 4.3) ----
// signout and turning off always; sleep on at first; the screen's lock and a time without use, a choice per safe.
export const IDLE_CHOICES = Object.freeze([0, 5, 15, 60]);      // minutes; 0: never
export const CLOSING_DEFAULT = Object.freeze({ sleep: true, lock: false, idle: 0 });
export function closingOf(o) {
  return {
    sleep: typeof o?.sleep === 'boolean' ? o.sleep : CLOSING_DEFAULT.sleep,
    lock: typeof o?.lock === 'boolean' ? o.lock : CLOSING_DEFAULT.lock,
    idle: IDLE_CHOICES.includes(o?.idle) ? o.idle : CLOSING_DEFAULT.idle,
  };
}
export const CLOSE_EVENTS = Object.freeze(['signout', 'poweroff', 'sleep', 'lock', 'idle']);
// does this event close a safe with these choices? minutes: how long it hasn't been used ('idle')
export function closesOn(options, event, minutes = 0) {
  const o = closingOf(options);
  if (event === 'signout' || event === 'poweroff') return true;
  if (event === 'sleep') return o.sleep;
  if (event === 'lock') return o.lock;
  if (event === 'idle') return o.idle > 0 && minutes >= o.idle;
  return false;
}
// A file open at that moment: the safe stays open and the person is told, once per reason. Which notice: 'sleep' says
// the key stays in memory meanwhile. null: nothing to tell (it closed, or it wasn't going to).
export const leftOpenNotice = (event, by) => (!CLOSE_EVENTS.includes(event) || !usersOf(by).length ? null : event === 'sleep' ? 'sleep' : 'plain');

// ---- ways to open ----
export const WAY_KINDS = Object.freeze(['password', 'key', 'recovery']);
export function waysOf(list) {
  const out = [];
  for (const w of Array.isArray(list) ? list : []) {
    if (!w || !WAY_KINDS.includes(w.kind) || (typeof w.id !== 'string' && typeof w.id !== 'number')) continue;
    out.push({ id: w.id, kind: w.kind, label: typeof w.label === 'string' ? w.label.slice(0, 60) : '', added: Number(w.added) || 0 });
  }
  const at = (w) => WAY_KINDS.indexOf(w.kind);
  return out.sort((a, b) => at(a) - at(b));
}
export const hasWay = (ways, kind) => (ways || []).some((w) => w.kind === kind);
// The recovery key is replaced, never removed; a password or a security key only while another of them stays, so the
// recovery key is never the one way left.
export function canRemove(ways, id) {
  const w = (ways || []).find((x) => x.id === id);
  if (!w || w.kind === 'recovery') return false;
  return (ways || []).some((x) => x.id !== id && x.kind !== 'recovery');
}
// The ways that may prove it is the person's safe before one of them changes: any that stays afterwards
export const proofWays = (ways, removing) => (ways || []).filter((w) => w.id !== removing);
// which one a sheet offers first
export const firstWay = (ways) => (hasWay(ways, 'password') ? 'password' : hasWay(ways, 'key') ? 'key' : 'recovery');

// ---- a new safe's form ----
export const PASSWORD_MIN = 8;
// null: Create can go on; else the error's code. chars: characters in the password field; same: lord-server's answer
// about the two fields. Nothing here ever sees the text.
export function formProblem({ name, place, size, password, key, chars = 0, same = false }) {
  if (nameProblem(name)) return `name-${nameProblem(name)}`;
  if (!place?.ok) return 'place';
  if (!(size >= MIN_SIZE)) return 'space';
  if (!password && !key) return 'no-way';
  if (password && chars < PASSWORD_MIN) return 'short';
  if (password && !same) return 'mismatch';
  return null;
}

// ---- the recovery key ----
// lord-vault's (server/src/vault/vfile.c): eight groups of five letters and digits, no I, L, O or U.
export const recoveryGroups = (code) => String(code || '').split('-').map((x) => x.trim()).filter(Boolean);
export const isRecoveryCode = (code) => { const g = recoveryGroups(code); return g.length === 8 && g.every((x) => /^[0-9A-HJKMNP-TV-Z]{5}$/.test(x)); };
// one group to type back, from 0; rnd: 0…1. Never the first or the last, the two a glance remembers.
export const askedGroup = (code, rnd = Math.random()) => { const n = recoveryGroups(code).length; return n > 2 ? 1 + Math.min(n - 3, Math.floor(Math.max(0, rnd) * (n - 2))) : 0; };
// read as lord-vault reads it: any case, O as 0, I and L as 1, spaces and dashes aside
const plain = (s) => String(s || '').toUpperCase().replace(/[\s-]/g, '').replace(/O/g, '0').replace(/[IL]/g, '1');
export const groupMatches = (code, index, typed) => { const g = recoveryGroups(code)[index]; return !!g && plain(typed) === plain(g); };
// Where the key may be saved: not inside the safe it opens ('inside'), nor in the safe's own folder ('beside': allowed,
// said). null: a good place.
export const recoveryPlace = (file, { path, mount }) => (mount && within(String(file), mount) ? 'inside' : folder(file) === folder(path) ? 'beside' : null);

// ---- errors: a closed list ----
// Every code safenative.js's calls may answer with, and only these; each has its text (errorKey). An unknown one is
// 'failed'. SILENT: the person's own Cancel, and an agent's refused input (docs/HANDS.md): nothing to say.
export const ERRORS = Object.freeze(['wrong', 'other-key', 'pin', 'pin-needed', 'pin-locked', 'no-key', 'no-touch', 'key-unsupported', 'vault-locked', 'not-kept', 'busy',
  'not-safe', 'settings', 'exists', 'space', 'place', 'too-many', 'in-use', 'check', 'last-way', 'mismatch', 'short', 'missing', 'failed']);
export const SILENT = Object.freeze(['cancelled', 'refused']);
export const errorCode = (code) => (ERRORS.includes(code) ? code : 'failed');
export const errorKey = (code) => (!code || SILENT.includes(code) ? null : code === 'last-way' ? 'safes.ways.last' : `safes.err.${errorCode(code)}`);
