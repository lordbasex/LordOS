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
export const isLarge = (size, free) => size > USUAL && size > (Number(free) || 0) / 2;       // more than half of what its disk has left: said in New Safe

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

// ---- how much of it is used (section 9.1) ----

// One shape for every bar and text, whoever has the numbers (Files looks at the disk, Passwords is given them):
//   { open, used, max, free, part, nearly, below }     bytes; null: there is nothing to say
// open: used is what is inside, max what fits, both of its own file system. Closed: used is what the FILE takes on its disk, which is not how full it is.
// free: how much more can be put in it now: never more than the disk that holds its file has room for (one of 100 GB on a disk with 20 left takes 20).
// part: 0 to 1 for the bar, or null when it would be invented: a closed one whose file takes its whole size from the start (FAT32, exFAT) says nothing of the inside.
// nearly: open, and under a tenth of it is left. below: that disk is what stops it.
const num = (v) => (Number.isFinite(v) && v >= 0 ? v : null);
// grows: how large its header lets it get, when it is known: one whose file is only as long as it needs. Without it a file with holes is one of a fixed size
export function spaceOf({ open = false, size, disk, total, inside, hostFree, grows } = {}) {
  const file = num(size), takes = num(disk), host = num(hostFree);
  if (open) {
    const max = num(total), left = num(inside);
    if (!max || left === null || left > max) return null;
    const used = max - left;
    // what the file already has on its disk and isn't used inside needs no room there
    const room = host === null ? left : Math.min(left, host + Math.max(0, (takes || 0) - used));
    return spaceFrom({ open: true, used, max, free: room });
  }
  if (!file || takes === null) return null;
  const used = Math.min(file, takes), max = Math.max(num(grows) || 0, file);
  return spaceFrom({ open: false, used, max, free: host === null ? null : Math.min(max - used, host) });
}
// the same from the numbers alone, as Passwords gets them (a list of rows)
export function spaceFrom({ open = false, used, max, free } = {}) {
  const u = num(used), m = num(max), f = num(free);
  if (u === null || !m || u > m) return null;
  const whole = !open && u >= m;
  return { open: !!open, used: u, max: m, free: whole ? null : f, part: whole ? null : u / m, nearly: !!open && f !== null && f < m / 10,
    below: !whole && f !== null && f < (m - u) * 0.98 };
}
export const samePlaces = (a, b, text) => (!a || !b ? a === b : a.open === b.open && a.nearly === b.nearly && a.below === b.below && ['used', 'max', 'free'].every((k) => (a[k] === null || b[k] === null ? a[k] === b[k] : text(a[k]) === text(b[k]))));
// what a file's row and its order by size go by: for a safe, what it takes
export const shownSize = (e) => (isSafeEntry(e) && num(e.disk) !== null && e.disk < e.size ? e.disk : e?.size);

// Is a smaller copy worth offering? Its file is much longer than what it takes, or, on a disk that can't tell, than half of what it could be
export const worthSmaller = (size, disk) => num(size) !== null && num(disk) !== null && size - disk > 2 * GB && size > disk * 1.5;
// And when one closes, is what stays free in its file worth telling? A gigabyte, and a fifth of what it takes with it: less is what every safe keeps ahead
export const worthOffering = (spare, size) => num(spare) !== null && num(size) !== null && spare >= GB && spare >= size / 5;
// the name of the smaller copy: like the safe's, said to be smaller, and with a number while somebody has it
export function smallerFile(path, named, taken) {
  for (let n = 1; n < 100; n++) {
    const file = safeFile(folder(path), `${named}${n > 1 ? ` ${n}` : ''}`);
    if (!taken(file)) return file;
  }
  return '';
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
// The rule has no list of names: once a safe has been open in the session, a path is written only if it is known to be outside.
// `outside(path)` is lord-server's answer (lord.safe.outside): it is there now, and not in a safe. What isn't there, a link that
// leads nowhere any more, or a disk that can't be asked, isn't known, so it isn't written.

// The path in a text that is one: "/…", "~/…", "file:///…", or after a word and a colon ("file:/home/…"). '' when it isn't
export function pathIn(s) {
  if (typeof s !== 'string' || !s.includes('/')) return '';     // (nearly every text of the settings, which are looked at whole each time they are saved)
  if (s[0] === '/' && s[1] !== '/') return s;
  const m = /^(?:[\w.-]+:)?(\/(?!\/)[\s\S]*|~\/[\s\S]*)$/.exec(s);
  if (m) return m[1];
  if (/^file:\/\/\/?/.test(s)) { try { return decodeURIComponent(s.replace(/^file:\/\/[^/]*/, '')); } catch (e) { return '/?'; } }
  // words with the path of a disk in them ("cp /media/…"): where it ends can't be told
  return /\/(?:media|mnt)\/[^\s/]/.test(s) || /\/home\/[^\s/]+\/./.test(s) ? '/?' : '';
}
// every path in a value, keys included: fn(path, text)
function eachPath(v, fn) {
  if (typeof v === 'string') { const p = pathIn(v); return p ? fn(p, v) : false; }
  if (Array.isArray(v)) return v.some((x) => eachPath(x, fn));
  if (v && typeof v === 'object') return Object.entries(v).some(([k, x]) => eachPath(k, fn) || eachPath(x, fn));
  return false;
}
// Does a value have a path that isn't known to be outside? kept: the texts that are in the file already (a Set), which say
// nothing new
export const unknownPath = (v, outside, kept) => eachPath(v, (p, text) => !(kept && kept.has(text)) && !(p !== '/?' && outside(p)));
// The same value without those: a list loses the whole item (its other members say what it was called), an object the member
// or the key. The very same value when there is nothing to leave out.
export function onlyKnown(v, outside, kept) {
  if (!unknownPath(v, outside, kept)) return v;
  if (typeof v === 'string') return '';
  if (Array.isArray(v)) return v.filter((x) => !unknownPath(x, outside, kept));
  const out = {};
  for (const [k, x] of Object.entries(v)) {
    if (unknownPath(k, outside, kept) || (typeof x === 'string' && unknownPath(x, outside, kept))) continue;
    out[k] = onlyKnown(x, outside, kept);
  }
  return out;
}
// the texts with a path in a value, for `kept`
export function pathTexts(v) { const s = new Set(); eachPath(v, (p, text) => { s.add(text); return false; }); return s; }

// ---- when it closes by itself (section 4.3) ----
// signout and turning off always; sleep on at first; the screen's lock and a time without use, a choice per safe.
export const IDLE_CHOICES = Object.freeze([0, 5, 15, 60]);      // minutes; 0: never
// when the security key that opened it is taken out: the person is asked, it closes, or nothing
export const KEY_OUT = Object.freeze(['ask', 'close', 'stay']);
export const KEY_ASK_MS = 30000;
export const CLOSING_DEFAULT = Object.freeze({ sleep: true, lock: false, idle: 0 });
export function closingOf(o) {
  return {
    sleep: typeof o?.sleep === 'boolean' ? o.sleep : CLOSING_DEFAULT.sleep,
    lock: typeof o?.lock === 'boolean' ? o.lock : CLOSING_DEFAULT.lock,
    idle: IDLE_CHOICES.includes(o?.idle) ? o.idle : CLOSING_DEFAULT.idle,
    ...(KEY_OUT.includes(o?.key) ? { key: o.key } : null),       // only where lord-server knows that the key was taken out
  };
}
export const CLOSE_EVENTS = Object.freeze(['signout', 'poweroff', 'sleep', 'lock', 'idle', 'gone', 'key']);       // gone: its disk was pulled out; key: the key that opened it was
// does this event close a safe with these choices? minutes: how long it hasn't been used ('idle')
export function closesOn(options, event, minutes = 0) {
  const o = closingOf(options);
  if (event === 'signout' || event === 'poweroff' || event === 'gone') return true;
  if (event === 'sleep') return o.sleep;
  if (event === 'lock') return o.lock;
  if (event === 'key') return o.key === 'close';
  if (event === 'idle') return o.idle > 0 && minutes >= o.idle;
  return false;
}
// A file open at that moment: the safe stays open and the person is told, once per reason. Which notice: 'sleep' says
// the key stays in memory meanwhile, 'gone' that nothing more is saved in it. null: nothing to tell (it closed, or it wasn't going to).
export const leftOpenNotice = (event, by) => (!CLOSE_EVENTS.includes(event) || !usersOf(by).length ? null : event === 'sleep' || event === 'gone' ? event : 'plain');

// Taken out, and the person is asked. lord-server counts the time and closes them; this is what is on the screen. m: path → until (ms)
export function keyOutNext(m, what, { paths = [], left = 0 } = {}, now = 0) {
  const list = (Array.isArray(paths) ? paths : []).filter((p) => typeof p === 'string' && p), out = { ...m };
  for (const p of list) if (what === 'keyout') out[p] = now + Math.min(KEY_ASK_MS, Math.max(0, Number(left) || 0)); else delete out[p];
  return out;
}
// one notice for all of them: { paths, left: seconds, share: of the whole time }, or null
export function keyOutNotice(m, now) {
  const paths = Object.keys(m);
  if (!paths.length) return null;
  const ms = Math.max(0, Math.min(...paths.map((p) => m[p])) - now);
  return { paths, left: Math.ceil(ms / 1000), share: Math.min(1, ms / KEY_ASK_MS) };
}

// a safe that grows: after how long the person is told that who writes in it waits, and how long after the last wait that goes away
export const GROWING_MS = 1500, GROWN_MS = 4000;
// what is said of an open safe's disk, and whether it stays on the screen. null: nothing
const ROOM = Object.freeze({ low: { text: 'low', stays: false }, waiting: { text: 'wait', stays: true }, goes: { text: 'goes', stays: false }, broken: { text: 'broken', stays: true }, nolimit: { text: 'nolimit', stays: true } });
export const roomNotice = (what) => (Object.hasOwn(ROOM, what) ? ROOM[what] : null);

// ---- ways to open ----
export const WAY_KINDS = Object.freeze(['password', 'key', 'both', 'recovery']);       // both: one way that needs the password and the key together
// what a way may be called: 60 bytes, which is what lord-server keeps (safe/safeconf.h), cut between letters
export function fitLabel(s) { let out = ''; for (const c of String(s ?? '')) { if (bytes(out + c) > 60) break; out += c; } return out; }
export function waysOf(list) {
  const out = [];
  for (const w of Array.isArray(list) ? list : []) {
    if (!w || !WAY_KINDS.includes(w.kind) || (typeof w.id !== 'string' && typeof w.id !== 'number')) continue;
    out.push({ id: w.id, kind: w.kind, label: typeof w.label === 'string' ? w.label.slice(0, 60) : '', added: Number(w.added) || 0,
      ...(Number(w.used) > 0 ? { used: Number(w.used) } : null), ...(typeof w.pin === 'boolean' ? { pin: w.pin } : null), ...(w.hasPin === true ? { hasPin: true } : null), ...(w.back === true ? { back: true } : null), ...(w.unverified === true ? { unverified: true } : null) });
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
export const firstWay = (ways) => (hasWay(ways, 'both') ? 'both' : hasWay(ways, 'password') ? 'password' : hasWay(ways, 'key') ? 'key' : 'recovery');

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

// Where the files of a damaged safe go: a new folder in dir. null: a good place; else why not; or 'cloud' (they aren't encrypted there) and
// 'unknown' (whether it is shared can't be known): only when the person says yes. shared: the folders shared on the network, or null when that can't be known, as for who isn't an administrator
export function rescuePlace({ dir, mounts = [], remote = false, shared = [] }) {
  if (mounts.some((m) => m && within(dir, m))) return 'inside';
  if ((shared || []).some((p) => p && within(dir, p))) return 'shared';
  return remote ? 'cloud' : shared ? null : 'unknown';
}
export const rescueFolder = (dir, words, taken) => { for (let i = 1; ; i++) { const f = `${dir === '/' ? '' : dir}/${words}${i > 1 ? ` ${i}` : ''}`; if (!taken(f)) return f; } };

// ---- errors: a closed list ----
// Every code safenative.js's calls may answer with, and only these; each has its text (errorKey). An unknown one is
// 'failed'. SILENT: the person's own Cancel, and an agent's refused input (docs/HANDS.md): nothing to say.
export const ERRORS = Object.freeze(['unsure', 'wrong', 'other-key', 'pin', 'pin-needed', 'pin-unset', 'pin-locked', 'no-key', 'no-touch', 'key-unsupported', 'vault-locked', 'not-kept', 'busy',
  'not-safe', 'settings', 'exists', 'space', 'place', 'too-many', 'in-use', 'check', 'norescue', 'cloud', 'shared', 'share-unknown', 'last-way', 'mismatch', 'short', 'missing', 'unreadable', 'differs', 'afar',
  'other-answer', 'always-pin', 'no-pin-set', 'bring-key', 'full', 'change-gone', 'pin-replug', 'pin-short', 'same-key', 'other-way', 'no-recovery', 'unnoted', 'not-ready', 'failed']);
// afar: how it opens and when it closes are changed only at this computer (safe.js CHANGES), never from a remote desktop
export const SILENT = Object.freeze(['cancelled', 'refused']);
// keyErase's own, about the key and not a safe: Settings → Security Keys says them (apps/settings/keyspagemodel.js eraseEnd)
export const ERASE_ERRORS = Object.freeze(['late', 'not-locked', 'two-keys', 'erase-unsupported', 'taken']);
// open, shrink, renew and rescue without `anyway`: not an error to read, but the notice before anything is typed (sdk/askless.jsx)
export const ASKS_LESS = 'asks-less';
// info's `less`: 'both', it needed the password and the key together; 'another', this computer never saw this one, and knew one there; 'added', it has a way that was never seen here. One we don't
// know is still something to say
export const LESS = Object.freeze(['both', 'another', 'added']);
export const lessOf = (x) => (x == null || x === '' ? '' : LESS.includes(x) ? x : 'another');
export const errorCode = (code) => (ERRORS.includes(code) || ERASE_ERRORS.includes(code) || code === ASKS_LESS ? code : 'failed');
// what a disk that fails left undone in a change that was answered as made (safenative.js `left`): 'data', 'old', 'unsure', or '' nothing.
// Any other word is the worst one: it is never taken for a change that went well
const LEFT = Object.freeze({ addWay: [], removeWay: ['data'], newRecovery: ['data', 'old'], finish: ['data', 'old'], undo: ['data'] });
// the answer of a change that doesn't say what it must (the ways there are now, the new recovery key) isn't one: what was done isn't known, and it
// is never taken for a change that went well
export const answered = (call, r) => (['addWay', 'removeWay', 'begin', 'step', 'finish', 'undo'].includes(call) ? waysOf(r?.ways).length > 0 && (call !== 'begin' || !!r.change) : call === 'create' || call === 'newRecovery' || call === 'renew' ? isRecoveryCode(r?.recovery) : true);
export const leftOf = (call, left) => (left == null || left === '' ? '' : LEFT[call]?.includes(left) ? left : 'unsure');
export const errorKey = (code) => (!code || SILENT.includes(code) ? null : code === 'last-way' ? 'safes.ways.last' : `safes.err.${code === ASKS_LESS ? 'failed' : errorCode(code)}`);
