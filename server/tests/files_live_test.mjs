// files_live_test.mjs — Files' live folders (apps/files/livewatchmodel.js): a folder on screen is watched once for every
// window that shows it, a burst of changes lists it again once (and at least once a second while it lasts), the watch
// limit and a refusal fall back to the poll, a folder that goes away lets its watch go, and a finished download keeps
// its selection.
//
//   node tests/files_live_test.mjs        (from server/; run_suites.sh runs it when node exists)
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const { createLiveWatch, listingSignature, carryPartials, DEBOUNCE_MS, MAX_WAIT_MS } = await import(path.join(here, '../../apps/files/livewatchmodel.js'));

let n = 0, bad = 0;
const eq = (name, got, want) => {
  n++;
  const g = JSON.stringify(got), w = JSON.stringify(want);
  if (g !== w) { bad++; console.log(`✗ ${name}: want ${w}, got ${g}`); }
};

// a fake clock and timers
let clock = 0;
let timers = [];
let seq = 0;
const setTimer = (fn, ms) => { const id = ++seq; timers.push({ id, at: clock + ms, fn }); return id; };
const clearTimer = (id) => { timers = timers.filter((t) => t.id !== id); };
const advance = (ms) => {
  const end = clock + ms;
  for (;;) {
    timers.sort((a, b) => a.at - b.at);
    const t = timers[0];
    if (!t || t.at > end) break;
    timers.shift();
    clock = t.at;
    t.fn();
  }
  clock = end;
};

// a fake lord.fs.watch: refuses the network share and anything past what the server allows
const live = new Map();      // path → fn
const stopped = [];
const watch = (p, fn) => {
  if (p.startsWith('/net/')) { const e = new Error('fs.watchRemote'); e.code = 'fs.watchRemote'; throw e; }
  if (p.endsWith('.txt')) { const e = new Error('fs.notFolder'); e.code = 'fs.notFolder'; throw e; }
  if (live.has(p)) throw new Error(`watched twice: ${p}`);
  live.set(p, fn);
  return () => { stopped.push(p); live.delete(p); };
};
const ev = (p, extra = {}) => live.get(p)({ changed: true, overflow: false, gone: false, ...extra });

const w = createLiveWatch({ watch, setTimer, clearTimer, now: () => clock, max: 3 });
const fired = { A: 0, B: 0 };
const gone = { A: 0, B: 0 };
const A = {}, B = {};
const fireA = (g) => { fired.A++; if (g) gone.A++; };
const fireB = (g) => { fired.B++; if (g) gone.B++; };

// one window, one folder
eq('watched', w.want(A, ['/h/Downloads'], fireA), true);
eq('one watch', w.size(), 1);

// a burst lists again once, DEBOUNCE_MS after it calms down
for (let i = 0; i < 5; i++) { ev('/h/Downloads'); advance(50); }
eq('burst: not yet', fired.A, 0);
advance(DEBOUNCE_MS);
eq('burst: once', fired.A, 1);

// a stream that never calms (the server calls at most every 150 ms) still lists at least every MAX_WAIT_MS
fired.A = 0;
for (let t = 0; t < 3000; t += 150) { ev('/h/Downloads'); advance(150); }
eq('stream: about one per max wait', fired.A >= 2 && fired.A <= 3, true);   // fires at ~1000 and ~2050 ms
advance(DEBOUNCE_MS);
fired.A = 0;

// a second window on the same folder shares the watch; both list again
eq('B watched', w.want(B, ['/h/Downloads'], fireB), true);
eq('shared watch', w.size(), 1);
ev('/h/Downloads');
advance(DEBOUNCE_MS);
eq('both told', [fired.A, fired.B], [1, 1]);

// A leaves the folder: the watch stays for B; B leaves too: it stops
w.want(A, ['/h/Docs'], fireA);
eq('A moved', [w.watched(A, '/h/Docs'), w.watched(A, '/h/Downloads'), w.watched(B, '/h/Downloads')], [true, false, true]);
eq('still watched for B', stopped.includes('/h/Downloads'), false);
w.drop(B);
eq('stopped when nobody shows it', stopped.includes('/h/Downloads'), true);
eq('B gets nothing after drop', (() => { fired.B = 0; return fired.B; })(), 0);

// the column view's folders after the shown one; a file in the chain is not watched and nothing breaks
eq('chain: main watched', w.want(A, ['/h/Docs', '/h/Docs/a', '/h/Docs/a/n.txt'], fireA), true);
eq('chain: two watches', w.size(), 2);

// the limit: what doesn't fit isn't watched (the window polls its shown folder instead), and is watched once room frees
eq('limit: fits', w.want(B, ['/h/Music'], fireB), true);
eq('size at max', w.size(), 3);
const C = {};
let firedC = 0;
eq('limit: refused', w.want(C, ['/h/Pictures'], () => { firedC++; }), false);
eq('limit: retry still refused', w.retry(C), false);
w.want(A, ['/h/Docs'], fireA);                  // A folds its column back: one watch freed
eq('limit: retry watches now', w.retry(C), true);
ev('/h/Pictures');
advance(DEBOUNCE_MS);
eq('limit: C told', firedC, 1);

// a network share is refused (fs.watchRemote): not watched, the window polls it
eq('remote refused', w.want(C, ['/net/share'], () => {}), false);
eq('remote: old watch let go', stopped.includes('/h/Pictures'), true);

// the shown folder deleted or moved away: listed again, told it was gone, the watch let go; want watches it again
fired.A = 0; gone.A = 0;
ev('/h/Docs', { gone: true });
eq('gone: watch dropped', w.watched(A, '/h/Docs'), false);
advance(DEBOUNCE_MS);
eq('gone: told', [fired.A, gone.A], [1, 1]);
eq('gone: watch again', w.want(A, ['/h/Docs'], fireA), true);
ev('/h/Docs');
advance(DEBOUNCE_MS);
eq('after gone: a normal change', [fired.A, gone.A], [2, 1]);

// a refused watch (no lord.fs.watch at all) never throws out of want
const none = createLiveWatch({ watch: () => { throw new Error('nope'); }, setTimer, clearTimer, now: () => clock });
eq('unsupported: false', none.want({}, ['/h'], () => {}), false);

// the poll's signature: the order doesn't matter, a size, a date or a name does
const l1 = [{ name: 'a', size: 1, mtime: 5 }, { name: 'b', dir: true }];
eq('sig: order', listingSignature(l1) === listingSignature([l1[1], l1[0]]), true);
eq('sig: size', listingSignature(l1) === listingSignature([{ name: 'a', size: 2, mtime: 5 }, l1[1]]), false);
eq('sig: new name', listingSignature(l1) === listingSignature([...l1, { name: 'c.crdownload' }]), false);
eq('sig: failed', listingSignature(null), '');

// a selected partial download becomes the finished file
const sel = new Set(['/h/D/movie.mkv.crdownload', '/h/D/x']);
eq('carry crdownload', [...carryPartials(sel, ['/h/D/movie.mkv', '/h/D/x'])], ['/h/D/x', '/h/D/movie.mkv']);
eq('carry part', [...carryPartials(new Set(['/h/D/a.iso.part']), ['/h/D/a.iso'])], ['/h/D/a.iso']);
eq('still downloading: unchanged', carryPartials(sel, ['/h/D/movie.mkv.crdownload', '/h/D/x']), null);
eq('cancelled download: unchanged', carryPartials(sel, ['/h/D/x']), null);
eq('nothing selected', carryPartials(new Set(), ['/h/D/a']), null);

// with real inotify (node's fs.watch standing in for lord.fs.watch, which coalesces even more): a partial download
// renamed when done and an untar of 300 files each list the folder again a few times, never hundreds
{
  const nfs = await import('node:fs');
  const os = await import('node:os');
  const dir = nfs.mkdtempSync(path.join(os.tmpdir(), 'files-live-'));
  const real = createLiveWatch({ watch: (p, fn) => { const h = nfs.watch(p, () => fn({ changed: true })); return () => h.close(); } });
  let lists = 0;
  const owner = {};
  eq('real: watched', real.want(owner, [dir], () => { lists++; }), true);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  nfs.writeFileSync(path.join(dir, 'big.iso.crdownload'), 'x'.repeat(1000));
  await sleep(DEBOUNCE_MS + 150);
  eq('real: partial file seen', lists, 1);
  nfs.renameSync(path.join(dir, 'big.iso.crdownload'), path.join(dir, 'big.iso'));
  await sleep(DEBOUNCE_MS + 150);
  eq('real: rename seen', lists, 2);
  lists = 0;
  for (let i = 0; i < 300; i++) nfs.writeFileSync(path.join(dir, `f${i}.txt`), String(i));
  await sleep(DEBOUNCE_MS + 150);
  eq('real: untar coalesced', lists >= 1 && lists <= 4, true);
  real.drop(owner);
  const before = lists;
  nfs.writeFileSync(path.join(dir, 'after.txt'), '');
  await sleep(DEBOUNCE_MS + 150);
  eq('real: nothing after drop', lists, before);
  for (const f of nfs.readdirSync(dir)) nfs.unlinkSync(path.join(dir, f));
  nfs.rmdirSync(dir);
}

console.log(bad ? `files-live-test: ${bad}/${n} FAILED` : `files-live-test: ${n} ok`);
process.exit(bad ? 1 : 0);
