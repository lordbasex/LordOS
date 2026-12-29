// node tests/safe_model_test.mjs — sdk/safemodel.js, the pure half of safes (docs/ENCRYPTED-DISKS.md part A): names, sizes
// and places, the states, the sidebar's list, when one closes by itself, the ways to open, the recovery key's groups and
// the closed list of errors, each with its text in every language.
import { readFileSync, readdirSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import * as M from '../../sdk/safemodel.js';

const root = fileURLToPath(new URL('../../', import.meta.url));
let pass = 0, fail = 0;
const same = (name, got, want) => { const a = JSON.stringify(got), b = JSON.stringify(want); if (a === b) pass++; else { fail++; console.log(`FAIL ${name}: got ${a}, want ${b}`); } };
const yes = (name, v) => same(name, !!v, true);
const GB = 1024 ** 3, H = '/home/alex';

// names
same('names', ['Papers.safe', 'papers.SAFE', '.safe', 'a.safe.txt', 'safe', '', null].map(M.isSafeName), [true, true, false, false, false, false, false]);
yes('an entry', M.isSafeEntry({ name: 'a.safe', dir: false }));
same('not a folder, an app, a trashed item or one in an archive', [{ dir: true }, { app: true }, { trash: true }, { arc: {} }].map((x) => M.isSafeEntry({ name: 'a.safe', ...x })), [false, false, false, false]);
same('its name', [M.safeName('/a/b/Papers.safe'), M.safeName('X.SAFE')], ['Papers', 'X']);
same('name problems', ['', '  ', 'a/b', '.hidden', 'a\nb', 'a‮b', 'é'.repeat(101), 'Papeles 2026', 'מסמכים'].map(M.nameProblem), ['empty', 'empty', 'chars', 'chars', 'chars', 'chars', 'long', null, null]);
same('the file', [M.safeFile(H, ' Papers '), M.safeFile('/', 'a'), M.safeFile(H, 'Papers.safe')], [`${H}/Papers.safe`, '/a.safe', `${H}/Papers.safe`]);
same('a free name', [M.freeSafeName('Safe', []), M.freeSafeName('Safe', ['safe.safe', 'Safe 2.safe'])], ['Safe', 'Safe 3']);

// where
const vols = [{ path: '/media/alex/STICK', fs: 'vfat' }, { path: '/media/alex/EX', fs: 'exfat' }, { path: '/media/alex/DISK', fs: 'ext4' }, { path: '/media/alex/nas on 10.0.0.2', fs: 'cifs' }, { path: `${H}/Cloud/Work`, fs: 'fuse.rclone' }];
const at = (dir, o = {}) => M.placeFor({ dir, home: H, volumes: vols, mounts: ['/media/alex/Papers'], ...o });
same('home', at(`${H}/Documents`), { ok: true, why: null, full: false, max: null });
same('FAT32: whole at once, 4 GB', at('/media/alex/STICK/x'), { ok: true, why: null, full: true, max: 4 * GB - 1 });
same('exFAT: whole at once', at('/media/alex/EX'), { ok: true, why: null, full: true, max: null });
yes('another disk', at('/media/alex/DISK/a').ok && !at('/media/alex/DISK/a').full);
same('refused', ['/media/alex/nas on 10.0.0.2/x', `${H}/Cloud/Work`, `${H}/Cloud/Other/x`, '/media/alex/Papers', '/media/alex/Papers/in', '/etc', 'x', undefined].map((d) => at(d).why), ['network', 'cloud', 'cloud', 'inside', 'inside', 'readonly', 'readonly', 'readonly']);
same('somewhere else by the mount table', at(`${H}/remote`, { remote: true }).why, 'network');
yes('a name that only begins alike is not inside', at('/media/alex/Papers2').why === 'readonly' && at(`${H}2`).why === 'readonly');

// how large
same('never more than is free', M.sizeChoices(30 * GB), [1, 2, 5, 10, 20].map((n) => n * GB));
same('nothing fits', [M.sizeChoices(GB - 1), M.usualSize(GB - 1)], [[], 0]);
same('FAT32 stops at its largest file', M.sizeChoices(100 * GB, { max: M.FAT_MAX }), [GB, 2 * GB, M.FAT_MAX]);
same('FAT32 with little room', M.sizeChoices(3 * GB, { max: M.FAT_MAX }), [GB, 2 * GB]);
same('the usual size', [187, 30, 8, 1.5].map((n) => M.usualSize(n * GB) / GB), [20, 10, 2, 1]);

// the states
const run = (...evs) => evs.reduce((s, e) => M.safeNext(s, typeof e === 'string' ? { type: e } : e), undefined);
same('open with a password', run('open', { type: 'opened', mount: '/m' }), { state: 'open', mount: '/m' });
same('open with a key', [run('open', 'touch').state, run('open', 'touch', 'work').state, run('open', 'touch', 'work', { type: 'opened', mount: '/m' }).state], ['touch', 'opening', 'open']);
same('wrong: closed, and says why', run('open', { type: 'failed', code: 'wrong' }), { state: 'error', error: 'wrong' });
same('cancelled: nothing to say', run('open', 'touch', { type: 'failed', code: 'cancelled' }), { state: 'closed' });
// what a failing disk left undone (safenative.js `left`): a word that isn't one of that change's is never taken for nothing
same('left: nothing', [undefined, null, ''].flatMap((x) => ['addWay', 'removeWay', 'newRecovery'].map((c) => M.leftOf(c, x))), Array(9).fill(''));
same('left: known', [M.leftOf('removeWay', 'data'), M.leftOf('newRecovery', 'data'), M.leftOf('newRecovery', 'old'), M.leftOf('newRecovery', 'unsure')], ['data', 'data', 'old', 'unsure']);
const KEY = '7KQ2M-XW4TB-9HRF3-C8VNZ-P5D1J-G6YSE-2TKMA-R4BXQ', SOME = [{ id: '0', kind: 'password' }];
same('answered: what each must say', [M.answered('addWay', { ways: SOME }), M.answered('removeWay', { ways: SOME }), M.answered('newRecovery', { recovery: KEY }), M.answered('create', { recovery: KEY, mount: '/m' }), M.answered('open', {}), M.answered('close', {}), M.answered('info', {})], Array(7).fill(true));
same('answered: anything else isn\'t an answer', [undefined, null, {}, { ways: [] }, { ways: {} }, { ways: [{ id: '0', kind: 'x' }] }, { recovery: KEY }].flatMap((r) => [M.answered('addWay', r), M.answered('removeWay', r)])
  .concat([undefined, {}, { recovery: '' }, { recovery: 'x' }, { recovery: KEY.slice(1) }, { recovery: 1 }, { ways: SOME }].flatMap((r) => [M.answered('newRecovery', r), M.answered('create', r)])), Array(28).fill(false));
same('left: the worst of any other', ['x', 'DATA', 0, false, {}, 7, 'old', 'unsure'].map((x) => M.leftOf('removeWay', x)).concat(M.leftOf('addWay', 'data'), M.leftOf('nothing', 'data')), Array(10).fill('unsure'));
for (const lang of readdirSync(`${root}assets/locales`)) { let d; try { d = JSON.parse(readFileSync(`${root}assets/locales/${lang}/safes.json`, 'utf8')); } catch { continue; }
  same(`${lang}: what was left undone has its text`, ['recovery.left.data', 'recovery.left.old', 'recovery.left.unsure', 'ways.left', 'ways.nothing', 'ways.recoveryLost', 'err.unsure'].filter((k) => !d[k] || (k === 'ways.left') !== d[k].includes('{way}')), []); }
same('an unknown code', run('open', { type: 'failed', code: 'EIO' }).error, 'failed');
const open = { type: 'opened', mount: '/m' }, by = [{ app: 'Writer', file: '/m/Contract.odt' }];
same('busy keeps it open', run(open, 'close', { type: 'busy', by }), { state: 'busy', mount: '/m', by: [{ app: 'Writer', file: 'Contract.odt' }] });
same('try again, then closed', run(open, 'close', { type: 'busy', by }, 'close', 'closed'), { state: 'closed' });
same('leave it open', run(open, 'close', { type: 'busy', by }, 'leave'), { state: 'open', mount: '/m' });
same('closing failed: still open', run(open, 'close', { type: 'failed', code: 'failed' }), { state: 'open', mount: '/m', error: 'failed' });
same('out of place: nothing changes', [run('close').state, run('touch').state, run(open, 'open').state, run(open, 'touch').state, run(open, { type: 'failed', code: 'wrong' }).state], ['closed', 'closed', 'open', 'open', 'open']);
same('open, busy and closing are open; opening is not', M.STATES.map((state) => M.isOpenState({ state })), [false, false, false, true, true, true, false]);
same('who uses it: cleaned, once each, 20 at most', M.usersOf([{ app: 'A‮\nB', file: '/x/y' }, { app: 'A  B' }, {}, null, { app: 'A B', file: 'y' }, ...Array.from({ length: 40 }, (_, i) => ({ app: `p${i}` }))]).length, 20);
same('a program can\'t write on the sheet', M.usersOf([{ app: 'A‮\nB', file: '/x/y' }]), [{ app: 'A B', file: 'y' }]);

// the sidebar
const P = `${H}/Papers.safe`, K = `${H}/Keys.safe`, X = `${H}/old/Papers.safe`;
same('known: added once, taken out, renamed with its folder', [M.knownWith([P], P), M.knownWith([P], K), M.knownWith([P], '/x.txt'), M.knownWithout([P, K], P), M.knownMoved([X, P], `${H}/old`, `${H}/new`), M.knownMoved([P], P, K)],
  [[P], [P, K], [P], [K], [`${H}/new/Papers.safe`, P], [K]]);
same('known: only paths of safes, no more than 32', [M.cleanKnown([1, 'x.safe', '/a.txt', P, P]), M.cleanKnown(Array.from({ length: 50 }, (_, i) => `/s${i}.safe`)).length], [[P], 32]);
same('rows', M.sidebarSafes([P, K], { [K]: { state: 'open', mount: '/media/alex/Keys' } }), [
  { path: P, name: 'Papers', state: 'closed', mount: '', open: false }, { path: K, name: 'Keys', state: 'open', mount: '/media/alex/Keys', open: true }]);
same('one whose disk isn\'t here has no row; an open one always has', M.sidebarSafes([P], { [K]: { state: 'busy', mount: '/k' } }, () => false).map((r) => r.path), [K]);
same('two of one name say where', M.sidebarSafes([P, X], {}).map((r) => r.where), ['alex', 'old']);
const map = { [P]: { state: 'open', mount: '/media/alex/Papers' } };
same('which safe a folder is in', [M.safeAt(map, '/media/alex/Papers/a'), M.safeAt(map, '/media/alex/Papers2'), M.safeAt(map, undefined)], [P, null, null]);
same('open ones among what is moved', [M.openAmong(map, [P]), M.openAmong(map, [H]), M.openAmong(map, [K])], [[P], [P], []]);

// when it closes (4.3)
same('at first', M.closingOf(null), { sleep: true, lock: false, idle: 0 });
same('only its choices', M.closingOf({ sleep: 'no', lock: true, idle: 7 }), { sleep: true, lock: true, idle: 0 });
same('signing out and turning off, always', ['signout', 'poweroff'].map((e) => M.closesOn({ sleep: false, lock: false, idle: 0 }, e)), [true, true]);
same('sleep and lock', [M.closesOn({}, 'sleep'), M.closesOn({ sleep: false }, 'sleep'), M.closesOn({}, 'lock'), M.closesOn({ lock: true }, 'lock')], [true, false, false, true]);
same('not used', [M.closesOn({ idle: 15 }, 'idle', 14), M.closesOn({ idle: 15 }, 'idle', 15), M.closesOn({ idle: 0 }, 'idle', 999), M.closesOn({}, 'other')], [false, true, false, false]);
// the security key that opened it is taken out
same('its choice, only where it is known', [M.closingOf({ key: 'close' }).key, M.closingOf({ key: true }).key, 'key' in M.closingOf({})], ['close', undefined, false]);
same('closes with nothing asked', M.KEY_OUT.map((key) => M.closesOn({ key }, 'key')), [false, true, false]);
{
  let m = M.keyOutNext({}, 'keyout', { paths: ['/a.safe', '/b.safe', 3, ''], left: 30000 }, 1000);
  same('one notice for all, with its seconds', M.keyOutNotice(m, 11000), { paths: ['/a.safe', '/b.safe'], left: 20, share: 20000 / 30000 });
  m = M.keyOutNext(m, 'closed', { paths: ['/a.safe'] }, 0);
  same('one is closed: the other goes on', M.keyOutNotice(m, 31000), { paths: ['/b.safe'], left: 0, share: 0 });
  same('its key is back', M.keyOutNotice(M.keyOutNext(m, 'keyback', { paths: ['/b.safe'] }, 0), 0), null);
  same('a time that isn\'t one', [M.keyOutNotice(M.keyOutNext({}, 'keyout', { paths: ['/a'], left: 1e9 }, 0), 0).left, M.keyOutNotice(M.keyOutNext({}, 'keyout', { paths: ['/a'], left: 'x' }, 0), 0).left, M.keyOutNotice(M.keyOutNext({}, 'keyout', { paths: '/a' }, 0), 0)], [30, 0, null]);
}
same('left open: told, and sleep says the key stays in memory', [M.leftOpenNotice('sleep', by), M.leftOpenNotice('lock', by), M.leftOpenNotice('sleep', []), M.leftOpenNotice('x', by), M.leftOpenNotice('gone', by)], ['sleep', 'plain', null, null, 'gone']);

same('its disk: the one that waits stays on the screen', ['low', 'waiting', 'goes', 'broken', 'nolimit', 'closed', 'toString'].map((w) => { const n = M.roomNotice(w); return n && [n.text, n.stays]; }), [['low', false], ['wait', true], ['goes', false], ['broken', true], ['nolimit', true], null, null]);

// ways to open
const ways = M.waysOf([{ id: 'r', kind: 'recovery' }, { id: 1, kind: 'key', label: 'YubiKey' }, { id: 'p', kind: 'password' }, { id: 'z', kind: 'tpm' }, null]);
same('in order, only the known kinds', ways.map((w) => w.id), ['p', 1, 'r']);
same('one stays besides the recovery key', [M.canRemove(ways, 'p'), M.canRemove(ways, 1), M.canRemove(ways, 'r'), M.canRemove(ways, 'nope')], [true, true, false, false]);
const alone = M.waysOf([{ id: 'p', kind: 'password' }, { id: 'r', kind: 'recovery' }]);
same('the last one is never removed', [M.canRemove(alone, 'p'), M.canRemove(alone, 'r')], [false, false]);
same('what is removed doesn\'t prove itself', M.proofWays(ways, 'p').map((w) => w.id), [1, 'r']);
same('offered first', [M.firstWay(ways), M.firstWay(M.proofWays(ways, 'p')), M.firstWay([])], ['password', 'key', 'recovery']);

// the form
const ok = { name: 'Papers', place: { ok: true }, size: GB, password: true, key: false, chars: 8, same: true };
same('the form', [ok, { ...ok, name: ' ' }, { ...ok, place: { ok: false } }, { ...ok, size: 0 }, { ...ok, password: false }, { ...ok, chars: 7 }, { ...ok, same: false }, { ...ok, password: false, key: true, chars: 0, same: false }].map(M.formProblem),
  [null, 'name-empty', 'place', 'space', 'no-way', 'short', 'mismatch', null]);

// the recovery key
const code = '7KQ2M-XW4TB-9HRF3-C8VNZ-P5D1J-G6YSE-2TKMA-R4BXQ';
same('a key and what isn\'t', [code, code.slice(6), code.replace('X', 'O'), ''].map(M.isRecoveryCode), [true, false, false, false]);
same('never the first or the last group', [0, 0.5, 0.9999, 1].map((r) => M.askedGroup(code, r)), [1, 4, 6, 6]);
same('typed back as lord-vault reads it', ['p5d1j', ' P5DIJ ', 'p5-dlj', 'P5D1', 'G6YSE', ''].map((s) => M.groupMatches(code, 4, s)), [true, true, true, false, false, false]);
same('where it is saved', [M.recoveryPlace('/media/alex/Papers/k.txt', { path: P, mount: '/media/alex/Papers' }), M.recoveryPlace(`${H}/k.txt`, { path: P, mount: '' }), M.recoveryPlace('/media/alex/STICK/k.txt', { path: P, mount: '/m' })], ['inside', 'beside', null]);

// errors: each has a text, in every language, and no text is left without a code
same('silent', M.SILENT.map(M.errorKey), [null, null]);
same('an unknown code', M.errorKey('EPERM'), 'safes.err.failed');
for (const lang of readdirSync(`${root}assets/locales`)) {
  const T = JSON.parse(readFileSync(`${root}assets/locales/${lang}/safes.json`, 'utf8'));
  same(`${lang}: every error has its text`, M.ERRORS.filter((c) => !T[M.errorKey(c).slice(6)]), []);
}
// what is inside isn't written outside (section 7): only a path that is known to be outside
{
  const there = new Set(['/home/alex', '/home/alex/y', '/home/alex/a b', '/media/alex/USB/x']), asked = [];
  const out = (p) => { asked.push(p); return there.has(p); }, U = (v, k) => M.unknownPath(v, out, k), K = (v, k) => M.onlyKnown(v, out, k);
  same('paths in a text', ['/a/b', '~/x', 'file:///a%20b/c', 'file:/home/x', 'cp /media/alex/P/x .', 'see /home/alex/link/x now', '//x', 'https://a.b/c/d', 'image/png', 'America/Argentina', 'words / more', '', null, 7].map(M.pathIn),
    ['/a/b', '~/x', '/a b/c', '/home/x', '/?', '/?', '', '', '', '', '', '', '', '']);
  same('known to be outside', ['/home/alex/y', 'file:///home/alex/a%20b', '/media/alex/USB/x', 'some words', 'https://a.b/c'].map((v) => U(v)), [false, false, false, false, false]);
  // inside, reached by a link, gone since it closed, by a link that was deleted: lord-server says no to all of them alike
  same('not known', ['/media/alex/Papers/x', '/home/alex/link/x', '/home/alex/gone', 'cp /media/alex/Papers/x /tmp', { a: [{ '/home/alex/link': 1 }] }].map((v) => U(v)), [true, true, true, true, true]);
  same('a text that can\'t be asked about isn\'t', asked.includes('/?'), false);
  const plain = { mode: 'dark', files: { recentFolders: ['/home/alex'] } };
  yes('nothing to leave out: the very same value', K(plain) === plain);
  same('settings', K({ mode: 'dark', files: { recentFolders: ['/media/alex/Papers/Taxes', '/home/alex'], folderViews: { '/media/alex/Papers': { view: 'list' }, '/home/alex': { view: 'icons' } }, favoriteFolders: [{ path: '/home/alex/link/Taxes', name: 'Taxes' }] },
    editor: { wrap: true, recent: ['/media/alex/Papers/secret.txt'] }, shots: { dir: '/media/alex/Papers', copy: true }, sessionSaved: { windows: [{ id: 'app:files', args: { path: '/home/alex' } }, { id: 'app:pdf', args: { path: '/media/alex/Papers/Passport.pdf' } }] } }),
    { mode: 'dark', files: { recentFolders: ['/home/alex'], folderViews: { '/home/alex': { view: 'icons' } }, favoriteFolders: [] }, editor: { wrap: true, recent: [] }, shots: { copy: true }, sessionSaved: { windows: [{ id: 'app:files', args: { path: '/home/alex' } }] } });
  // what the file has already stays: a favourite on a disk that isn't plugged in now
  const file = { favoriteFolders: [{ path: '/media/alex/Old disk/Photos', name: 'Photos' }], tags: { '/media/alex/Old disk/a': ['red'] } }, kept = M.pathTexts(file);
  same('its texts', [...kept], ['/media/alex/Old disk/Photos', '/media/alex/Old disk/a']);
  same('kept, and a new one left out', K({ favoriteFolders: [...file.favoriteFolders, { path: '/media/alex/Papers/T', name: 'T' }], tags: file.tags }, kept), file);
}
// a text that starts with "/", or has none, is told without looking at the three forms: the same answers
{
  const three = (s) => { const m = /^(?:[\w.-]+:)?(\/(?!\/)[\s\S]*|~\/[\s\S]*)$/.exec(s); if (m) return m[1]; if (/^file:\/\/\/?/.test(s)) { try { return decodeURIComponent(s.replace(/^file:\/\/[^/]*/, '')); } catch (e) { return '/?'; } } return /\/(?:media|mnt)\/[^\s/]/.test(s) || /\/home\/[^\s/]+\/./.test(s) ? '/?' : ''; };
  const bits = ['/', '//', '~', '~/', 'a', 'file:', 'file://', 'media', '/media/', '/mnt/', '/home/', ' ', '\n', ':', '.', '%', '%20', 'é', '-'], bad = [];
  for (let i = 0; i < 60000; i++) { let t = ''; for (let k = i % 6; k >= 0; k--) t += bits[Math.floor(Math.random() * bits.length)]; if (M.pathIn(t) !== three(t)) bad.push(t); }
  same('60,000 texts', bad.slice(0, 3), []);
}
// the settings' file (insafe.js gate.text): nothing is looked for while no safe has been open; from then on, what the file had stays, and
// what is in a safe isn't added
{
  let open = false;
  const asked = [];
  globalThis.lord = { safe: { wasOpen: () => open, outside: (p) => { asked.push(p); return p === '/home/alex/out'; } } };
  const { safeGate } = await import('../../sdk/insafe.js');
  const real = String.prototype.includes;
  let looks = 0;
  String.prototype.includes = function (...a) { looks++; return real.apply(this, a); };
  const gate = safeGate({}), v = { recent: ['/media/alex/Old disk/a'], mode: 'dark' };
  looks = 0;
  const text = gate.text(v), before = looks;
  v.recent.push('/media/alex/Papers/changed afterwards');       // not in the file, whoever changes the value later
  open = true;
  const next = JSON.parse(gate.text({ recent: ['/media/alex/Old disk/a', '/media/alex/Papers/changed afterwards', '/home/alex/out'], mode: 'dark' })), third = JSON.parse(gate.text({ recent: ['/home/alex/out', '/media/alex/Papers/x'] }));
  String.prototype.includes = real;
  same('no safe has been open: written as it is, and no text is looked at', [JSON.parse(text), before], [{ recent: ['/media/alex/Old disk/a'], mode: 'dark' }, 0]);
  same('one has: what the file had, and what is outside', next, { recent: ['/media/alex/Old disk/a', '/home/alex/out'], mode: 'dark' });
  same('and again', third, { recent: ['/home/alex/out'] });
  same('what the file had isn\'t asked about', asked.includes('/media/alex/Old disk/a'), false);
  delete globalThis.lord;
}
// how much of it is used
{
  const G = 1024 ** 3, S = M.spaceOf, r = (x) => x && { ...x, used: x.used / G, max: x.max / G, free: x.free === null ? null : x.free / G, part: x.part === null ? null : Math.round(x.part * 100) };
  same('closed: what its file takes', r(S({ size: 100 * G, disk: 7 * G, hostFree: 500 * G })), { open: false, used: 7, max: 100, free: 93, part: 7, nearly: false, below: false });
  same('its disk has less room than it may take', r(S({ size: 100 * G, disk: 7 * G, hostFree: 20 * G })), { open: false, used: 7, max: 100, free: 20, part: 7, nearly: false, below: true });
  same('closed, and all of its size from the start: nothing is said of the inside', r(S({ size: 4 * G, disk: 4 * G, hostFree: 1 * G })), { open: false, used: 4, max: 4, free: null, part: null, nearly: false, below: false });
  same('a little more than its size, by the blocks', r(S({ size: 4 * G, disk: 4 * G + 8192, hostFree: G })).used, 4);
  same('open: what is inside, not what the file takes', r(S({ open: true, size: 100 * G, disk: 30 * G, total: 98 * G, inside: 91 * G, hostFree: 500 * G })), { open: true, used: 7, max: 98, free: 91, part: 7, nearly: false, below: false });
  same('open, its disk with 5 left: those, and what the file already has', r(S({ open: true, disk: 30 * G, total: 98 * G, inside: 91 * G, hostFree: 5 * G })).free, 28);
  yes('nearly full', S({ open: true, total: 10 * G, inside: 0.9 * G }).nearly && !S({ open: true, total: 10 * G, inside: 1.1 * G }).nearly);
  yes('nearly full by its disk too', S({ open: true, total: 100 * G, inside: 90 * G, disk: 10 * G, hostFree: 2 * G }).nearly);
  yes('a closed one is never said to be nearly full', !S({ size: 10 * G, disk: 9.9 * G, hostFree: 50 * G }).nearly);
  same('nothing known, nothing said', [S(), S({ size: 5 }), S({ open: true, total: 0, inside: 0 }), S({ open: true, total: 5, inside: 6 }), S({ size: NaN, disk: 1 }), M.spaceFrom({ used: 9, max: 5 }), M.spaceFrom({ used: 'x', max: 5 })], Array(7).fill(null));
  same('the numbers alone give the same', M.spaceFrom({ open: true, used: 7 * G, max: 98 * G, free: 28 * G }), S({ open: true, disk: 30 * G, total: 98 * G, inside: 91 * G, hostFree: 5 * G }));
  const t = (n) => (n / G).toFixed(1), a = M.spaceFrom({ open: true, used: 7 * G, max: 98 * G, free: 91 * G });
  yes('told again only when its text changes', M.samePlaces(a, { ...a, used: 7.01 * G }, t) && !M.samePlaces(a, { ...a, used: 7.2 * G }, t) && !M.samePlaces(a, null, t) && M.samePlaces(null, null, t));
  // one whose file is only as long as it needs: its maximum is in its header
  const g = r(S({ size: 3 * G, disk: 2 * G, hostFree: 400 * G, grows: 100 * G }));
  same('closed, one that grows: what it takes, of its maximum', [g.used, g.max, g.free, g.part, g.below], [2, 100, 98, 2, false]);
  same('and on a disk with less room', r(S({ size: 3 * G, disk: 2 * G, hostFree: 20 * G, grows: 100 * G })).below, true);
  same('on a stick its file takes all its length, and that isn\'t full', r(S({ size: 3 * G, disk: 3 * G, hostFree: 9 * G, grows: 8 * G })).part, 38);
  same('worth a smaller copy', [M.worthSmaller(100 * G, 7 * G), M.worthSmaller(8 * G, 7 * G), M.worthSmaller(3 * G, 2.5 * G), M.worthSmaller(4 * G, 4 * G), M.worthSmaller(undefined, 1)], [true, false, false, false, false]);
  same('worth telling when it closes', [M.worthOffering(5 * G, 9 * G), M.worthOffering(0.6 * G, 6 * G), M.worthOffering(1.2 * G, 30 * G), M.worthOffering(0.9 * G, G), M.worthOffering(undefined, G)], [true, false, false, false, false]);
  const names = new Set(['/h/P (smaller).safe', '/h/P (smaller) 2.safe']);
  same('the smaller copy\'s name', [M.smallerFile('/h/P.safe', 'P (smaller)', () => false), M.smallerFile('/h/P.safe', 'P (smaller)', (f) => names.has(f)), M.smallerFile('/h/P.safe', 'P', () => true)], ['/h/P (smaller).safe', '/h/P (smaller) 3.safe', '']);
  same('its row and its order in Files', [{ name: 'a.safe', size: 100, disk: 7 }, { name: 'a.safe', size: 100 }, { name: 'a.safe', size: 100, disk: 104 }, { name: 'disk.qcow2', size: 100, disk: 7 }].map(M.shownSize), [7, 100, 100, 100]);
  same('a large one, for what is free', [[100 * G, 150 * G], [100 * G, 500 * G], [20 * G, 25 * G]].map(([s, f]) => M.isLarge(s, f)), [true, false, false]);
}
const en = JSON.parse(readFileSync(`${root}assets/locales/en/safes.json`, 'utf8'));
same('every text has its code', Object.keys(en).filter((k) => k.startsWith('err.') && !M.ERRORS.includes(k.slice(4))), []);
same('every place has its text', ['network', 'cloud', 'inside', 'readonly'].filter((w) => !en[`place.${w}`]), []);

console.log(fail ? `safe-model-test: ${fail} of ${pass + fail} FAILED` : `safe-model-test: ok (${pass} checks)`);
process.exit(fail ? 1 : 0);
