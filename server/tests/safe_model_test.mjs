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
same('left open: told, and sleep says the key stays in memory', [M.leftOpenNotice('sleep', by), M.leftOpenNotice('lock', by), M.leftOpenNotice('sleep', []), M.leftOpenNotice('x', by)], ['sleep', 'plain', null, null]);

same('its disk: the one that waits stays on the screen', ['low', 'waiting', 'goes', 'closed', 'toString'].map((w) => { const n = M.roomNotice(w); return n && [n.text, n.stays]; }), [['low', false], ['wait', true], ['goes', false], null, null]);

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
const en = JSON.parse(readFileSync(`${root}assets/locales/en/safes.json`, 'utf8'));
same('every text has its code', Object.keys(en).filter((k) => k.startsWith('err.') && !M.ERRORS.includes(k.slice(4))), []);
same('every place has its text', ['network', 'cloud', 'inside', 'readonly'].filter((w) => !en[`place.${w}`]), []);

console.log(fail ? `safe-model-test: ${fail} of ${pass + fail} FAILED` : `safe-model-test: ok (${pass} checks)`);
process.exit(fail ? 1 : 0);
