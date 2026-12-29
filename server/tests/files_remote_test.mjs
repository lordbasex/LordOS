// files_remote_test.mjs — Files' listings of slow folders (apps/files/remotedirs.js, 0.8.8.7): a folder on a Cloud
// account or a network share is listed off the interface's thread, so asking for it never waits; going back shows the
// last listing at once; a delete hides its items until a new listing says whether they are gone.
//
//   node tests/files_remote_test.mjs        (from server/; run_suites.sh runs it when node exists)
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const { createRemoteDirs, reachOf, cappedNotice, LIST_CAP, SEARCH_CAP } = await import(path.join(here, '../../apps/files/remotedirs.js'));

let n = 0, bad = 0;
const eq = (name, got, want) => {
  n++;
  const g = JSON.stringify(got), w = JSON.stringify(want);
  if (g !== w) { bad++; console.log(`✗ ${name}: want ${w}, got ${g}`); }
};
const flush = () => new Promise((r) => setTimeout(r, 0));

// a slow file system: every listing waits until the test answers it
const disk = { '/c': ['a', 'b', 'c'], '/c/sub': ['x'], '/': ['c'] };
const calls = [];
const list = (dir) => new Promise((resolve, reject) => calls.push({ dir, answer: () => (disk[dir] ? resolve(disk[dir].map((name) => ({ name, dir: false }))) : reject(new Error('gone'))) }));
const answerAll = async () => { while (calls.length) { calls.shift().answer(); await flush(); } };
let changes = 0;
const R = createRemoteDirs({ list, onChange: () => { changes++; } });
const names = (v) => (v.entries ? v.entries.map((e) => e.name) : null);

// ---- the first visit: nothing waits, the listing comes later ----
let v = R.get('/c');
eq('first get answers at once, busy', [names(v), v.busy], [null, true]);
eq('one listing asked', calls.length, 1);
R.get('/c'); R.get('/c');
eq('asking again while it runs lists once', calls.length, 1);
await answerAll();
v = R.get('/c');
eq('the listing arrived', [names(v), v.busy, v.error], [['a', 'b', 'c'], false, null]);
eq('onChange told Files', changes > 0, true);
eq('a known folder is not listed again by get', calls.length, 0);

// ---- going into a subfolder and back: the parent's last listing shows at once ----
R.get('/c/sub');
await answerAll();
eq('subfolder', names(R.get('/c/sub')), ['x']);
R.refresh('/c');                                   // Files revalidates the folder it comes back to
v = R.get('/c');
eq('back: last listing shown while the new one runs', [names(v), v.busy], [['a', 'b', 'c'], true]);
await answerAll();

// ---- refresh while busy: one more listing after the running one, never two at once ----
R.refresh('/c');
R.refresh('/c');
R.refresh('/c');
eq('one at a time', calls.length, 1);
disk['/c'] = ['a', 'b', 'c', 'd'];
calls.shift().answer(); await flush();
eq('the asked-again listing follows', calls.length, 1);
await answerAll();
eq('new file seen', names(R.get('/c')), ['a', 'b', 'c', 'd']);

// ---- delete: hidden at once, gone after the new listing; a failed one comes back ----
R.hide(['/c/b', '/c/d']);
eq('hidden at once (optimistic)', names(R.get('/c')), ['a', 'c']);
eq('hiding lists nothing', calls.length, 0);
R.refresh('/c');                                   // an unrelated refresh while the delete runs
disk['/c'] = ['a', 'b', 'c', 'd'];                 // the provider hasn't finished yet
await answerAll();
eq('still hidden while the delete runs', names(R.get('/c')), ['a', 'c']);
disk['/c'] = ['a', 'c', 'd'];                      // b deleted; d failed
R.settle(['/c/b', '/c/d']);
eq('settle lists the folder again', calls.length, 1);
eq('hidden until that listing answers', names(R.get('/c')), ['a', 'c']);
await answerAll();
eq('the failed one comes back, the deleted one stays gone', names(R.get('/c')), ['a', 'c', 'd']);
eq('nothing hidden any more', [R.hidden('/c/b'), R.hidden('/c/d')], [false, false]);

// settle while a listing is already running: that one (asked before the end) doesn't decide
R.hide(['/c/a']);
R.refresh('/c');
eq('running', calls.length, 1);
disk['/c'] = ['c', 'd'];
R.settle(['/c/a']);
calls.shift().answer(); await flush();             // the listing asked before the delete ended
eq('still hidden after the older listing', [R.hidden('/c/a'), names(R.get('/c'))], [true, ['c', 'd']]);
await answerAll();
eq('gone after the listing asked after it', [names(R.get('/c')), R.hidden('/c/a')], [['c', 'd'], false]);

// ---- errors keep what was shown, and say why ----
delete disk['/c/sub'];
R.refresh('/c/sub');
await answerAll();
v = R.get('/c/sub');
eq('error kept with the last listing', [names(v), v.error], [['x'], 'gone']);
v = R.get('/nope');
await answerAll();
v = R.get('/nope');
eq('a folder that fails the first time: empty and the error', [names(v), v.error], [[], 'gone']);

// ---- a list function that throws at once (the request was refused: fs.busy) ----
const R2 = createRemoteDirs({ list: () => { throw new Error('busy'); } });
R2.get('/x');
await flush(); await flush();
eq('refused at once: an error, not an exception', R2.get('/x').error, 'busy');

// ---- the cache is bounded ----
const R3 = createRemoteDirs({ list: async () => [], max: 4 });
for (let i = 0; i < 10; i++) { R3.get(`/d${i}`); await flush(); await flush(); }
let kept = 0;
for (let i = 0; i < 10; i++) if (R3.has(`/d${i}`)) kept++;
eq('at most max folders kept', kept <= 4, true);
eq('the last one is kept', R3.has('/d9'), true);

// ---- every folder, whole (0.8.10.x): a cut listing says so, a change marks local listings old, memory is bounded ----
{
  const big = { '/l': 3, '/l/a': 2, '/l/b': 2, '/r': 1 };
  const asked = [];
  let cut = false;
  const list2 = (dir) => { asked.push(dir); const out = Array.from({ length: big[dir] || 0 }, (_, i) => ({ name: `f${i}` })); if (cut && dir === '/l') out.truncated = true; return Promise.resolve(out); };
  R.dispose();                                    // (the bound counts every window's folders)
  let clock = 0;
  const now = () => clock;
  const D = createRemoteDirs({ list: list2, maxEntries: 6, now });
  D.get('/l'); await flush(); await flush();
  eq('a whole listing is not truncated', D.get('/l').truncated, false);
  cut = true; D.refresh('/l'); await flush(); await flush();
  eq('a listing the server cut says truncated', [D.get('/l').truncated, D.get('/l').entries.length], [true, 3]);
  cut = false;
  D.get('/l/a'); D.get('/r'); await flush(); await flush();
  asked.length = 0;
  D.invalidate((d) => d !== '/r');               // a change made here: local listings are old, the slow one isn't
  eq('invalidate lists nothing by itself', asked, []);
  D.get('/l'); D.get('/r'); D.get('/l');
  eq('the next get lists an old folder once, a fresh one not at all', asked, ['/l']);
  eq('busy while it lists', D.busy('/l'), true);
  await flush(); await flush();
  eq('…and shows the new listing', [D.busy('/l'), D.get('/l').truncated], [false, false]);
  // 3 + 2 + 1 kept; one more folder of 2 passes maxEntries (6): the folder unused longest goes, never the new one
  clock += 10000; D.get('/l'); D.get('/r');
  D.get('/l/b'); await flush(); await flush();
  eq('past maxEntries the folder unused longest is forgotten', [D.has('/l/a'), D.has('/l'), D.has('/r'), D.has('/l/b')], [false, true, true, true]);
  // a second window: the bound is over both, and its new folder pushes out the first window's oldest
  const E = createRemoteDirs({ list: list2, maxEntries: 6, now });
  clock += 10000; D.get('/r'); D.get('/l/b');
  E.get('/l/a'); await flush(); await flush();
  eq('the bound counts every window', [D.has('/l'), D.has('/r'), D.has('/l/b'), E.has('/l/a')], [false, true, true, true]);
  E.dispose();
  D.dispose();
  // folders on screen together past the bound (columns of three big folders) are kept: forgetting one would list it
  // again at the next draw, which would forget another, for ever
  const F = createRemoteDirs({ list: list2, maxEntries: 4, now });
  asked.length = 0;
  for (let draw = 0; draw < 12; draw++) { clock += 100; F.get('/l'); F.get('/l/a'); F.get('/l/b'); await flush(); await flush(); }
  eq('folders on screen past the bound are listed once each, not again and again', asked.slice().sort(), ['/l', '/l/a', '/l/b']);
  // once off screen for a while, the next listing brings the total back under the bound
  clock += 10000; F.get('/r'); await flush(); await flush();
  eq('…and are forgotten once off screen', [F.has('/l'), F.has('/l/a'), F.has('/l/b'), F.has('/r')].filter(Boolean).length <= 2, true);
  F.dispose();
}

// ---- what Files says of a cut list, in every kind of place (remotedirs.js cappedNotice) ----
{
  const t = (k, p) => (p ? `${k}:${p.count}` : k);
  const cutList = (n, at) => { const a = Array.from({ length: n }); a.capped = true; if (at) a.capAt = at; return a; };
  eq('a whole list says nothing', cappedNotice([], 'dir', t), '');
  eq('a folder: the number listed', cappedNotice(cutList(3, 200000), 'dir', t), 'files.status.listCapped:200000');
  eq('the Trash: its 5000 a trash', cappedNotice(cutList(7000), 'trash', t), `files.status.listCapped:${LIST_CAP}`);
  eq('a search: its 300 results', cappedNotice(cutList(300), 'search', t), `files.status.searchCapped:${SEARCH_CAP}`);
  eq('an archive listed in part', cappedNotice(cutList(10), 'archive', t), 'files.status.archiveCapped');
  const fsrc = (await import('node:fs')).readFileSync(path.join(here, '../../apps/files/index.jsx'), 'utf8');
  eq('Files lists every folder whole, off the thread', [/fs\.listAsync\(dir, \{ all: true, lean: !fs\.isRemote\(dir\) \}\)/.test(fsrc), /const listOf = \(dir\) => rdirs\.get\(dir\)\.entries \|\| \[\];/.test(fsrc), /lord\.fs\.list\(/.test(fsrc)], [true, true, false]);
}

// ---- which folders are slow: the mount table (sdk/mountmodel.js) ----
const { remoteOf } = await import(path.join(here, '../../sdk/mountmodel.js'));
const table = [{ path: '/', remote: false }, { path: '/home', remote: false }, { path: '/home/ana/Cloud/iCloud', remote: true },
  { path: '/media/ana/NAS', remote: true }, { path: '/media/ana/NAS/usb', remote: false }];
eq('a Cloud account folder', remoteOf('/home/ana/Cloud/iCloud/Photos/a.jpg', table), true);
eq('the account itself', remoteOf('/home/ana/Cloud/iCloud', table), true);
eq('its parent is local', remoteOf('/home/ana/Cloud', table), false);
eq('a name that only starts the same', remoteOf('/home/ana/Cloud/iCloud2', table), false);
eq('a share', remoteOf('/media/ana/NAS/docs', table), true);
eq('a local disk inside a share: the longest mount decides', remoteOf('/media/ana/NAS/usb/x', table), false);
eq('no table', remoteOf('/x', []), false);

// ---- the other computer doesn't answer (GitHub #698) ----
{
  const { awayError } = await import(path.join(here, '../../sdk/mountmodel.js'));
  eq('no answer in time', awayError({ code: 'share.notResponding' }), true);
  for (const errno of ['EHOSTDOWN', 'ETIMEDOUT', 'ENOTCONN', 'EIO']) eq(`${errno}`, awayError({ code: 'sys.errno', params: { errno } }), true);
  for (const errno of ['ENOENT', 'EACCES', 'ENOTDIR']) eq(`${errno} is an answer`, awayError({ code: 'sys.errno', params: { errno } }), false);
  eq('no error', awayError(null), false);
  const wait = [];
  const D = createRemoteDirs({ list: () => new Promise((ok, no) => wait.push({ ok, no })), away: awayError });
  const asleep = Object.assign(new Error('asleep'), { code: 'share.notResponding' });
  D.get('/s'); wait.shift().ok([{ name: 'a' }]); await flush();
  eq('it answers', [D.get('/s').entries.length, D.get('/s').away, reachOf(D.reach('/s'))], [1, false, null]);
  D.refresh('/s');
  eq('a blink says nothing', reachOf(D.reach('/s')), null);
  eq('longer: trying', reachOf(D.reach('/s'), { late: true }), 'trying');
  wait.shift().no(asleep); await flush();
  eq('no answer: gone, the last listing kept', [D.get('/s').away, D.get('/s').entries.length, reachOf(D.reach('/s'))], [true, 1, 'gone']);
  D.refresh('/s');
  eq('asked again by itself: still gone, no flicker', reachOf(D.reach('/s'), { late: true }), 'gone');
  eq('Try Again: trying', reachOf(D.reach('/s'), { again: true }), 'trying');
  wait.shift().ok([{ name: 'a' }, { name: 'b' }]); await flush();
  eq('back', [D.get('/s').away, D.get('/s').entries.length, reachOf(D.reach('/s'))], [false, 2, null]);
  D.get('/n'); wait.shift().no(asleep); await flush();
  eq('never listed: not an empty folder', [D.get('/n').entries, D.get('/n').away], [null, true]);
  D.get('/m');
  eq('Cancel with nowhere to go back to', reachOf(D.reach('/m'), { stopped: true }), 'gone');
  wait.shift().no(Object.assign(new Error('x'), { code: 'sys.errno', params: { errno: 'EACCES' } })); await flush();
  eq('any other error is an answer', [D.get('/m').entries, D.get('/m').away, D.get('/m').error], [[], false, 'x']);
}

console.log(`files-remote-test: ${n - bad}/${n} passed`);
if (bad) process.exit(1);
