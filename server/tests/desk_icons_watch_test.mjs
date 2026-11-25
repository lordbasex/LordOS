// desk_icons_watch_test.mjs — sdk/deskicons.js follows the Desktop folder with lord.fs.watch (server/src/fswatch.c),
// against a stubbed lord.fs: the folder, the folder that holds it and ~/.config are watched while a desktop is shown and
// unwatched after; a change lists the folder again; the folder made from outside is found through the watch on the
// home; no timer runs then; only a share that lord.fs.watch refuses with fs.watchRemote is listed on a timer.
import assert from 'node:assert/strict';

const HOME = '/home/u';
const files = new Map();                                   // path → { dir, entries? }
let remote = false;
const watches = new Map();
let nextId = 1, lists = 0;
const intervals = new Set();
const realSet = globalThis.setInterval, realClear = globalThis.clearInterval;
globalThis.setInterval = (fn, ms) => { const h = realSet(fn, ms); intervals.add(h); return h; };
globalThis.clearInterval = (h) => { intervals.delete(h); realClear(h); };

globalThis.lord = {
  fs: {
    home: () => HOME,
    read(p) { const e = files.get(`${HOME}/${p}`); if (!e || e.dir) { const x = new Error('fs.notFound'); x.code = 'fs.notFound'; throw x; } return e.text; },
    stat(p) { const e = files.get(p); return e ? { dir: !!e.dir, link: false, size: 0, mtime: 1, path: e.real || p } : null; },
    list(p) { lists++; const e = files.get(p); if (!e || !e.dir) { const x = new Error('fs.notFound'); x.code = 'fs.notFound'; throw x; } return (e.entries || []).map((name) => ({ name, dir: false, size: 1, mtime: 1 })); },
    mkdir(p) { files.set(p, { dir: true, entries: [] }); return true; },
    watch(path, fn) {
      if (remote && path === `${HOME}/Desktop`) { const e = new Error('fs.watchRemote'); e.code = 'fs.watchRemote'; throw e; }
      const id = nextId++;
      watches.set(id, { path, fn });
      return id;
    },
    unwatch(id) { return watches.delete(id); },
  },
  locale: { get: () => 'en', catalog: () => null, subscribe: () => () => {} },
  settings: { load: () => '{}', save() {} },
};

const tick = () => new Promise((r) => setTimeout(r, 20));
const watched = () => [...watches.values()].map((w) => w.path).sort();
const fire = (path, ev = { changed: true, overflow: false, gone: false }) => {
  for (const w of [...watches.values()]) if (w.path === path) w.fn(ev);   // (a callback may watch again)
};

files.set(HOME, { dir: true });
files.set(`${HOME}/.config`, { dir: true });
const dk = await import('../../sdk/deskicons.js');

// 1. no Desktop folder yet: the home and ~/.config are watched, no timer
let release = dk.holdDeskFolder();
await tick();
assert.equal(dk.deskFolder.get().state, 'missing');
assert.equal(dk.deskFolder.get().want, `${HOME}/Desktop`);
assert.deepEqual(watched(), [HOME, `${HOME}/.config`]);
assert.equal(intervals.size, 0, 'no polling timer while lord.fs.watch works');

// 2. the folder made from outside (a terminal): the home's watch finds it, and it is watched itself
files.set(`${HOME}/Desktop`, { dir: true, entries: ['a.txt'] });
fire(HOME);
await tick();
assert.equal(dk.deskFolder.get().dir, `${HOME}/Desktop`);
assert.deepEqual(dk.deskFolder.get().entries.map((e) => e.name), ['a.txt']);
assert.deepEqual(watched(), [HOME, `${HOME}/.config`, `${HOME}/Desktop`]);
assert.equal(intervals.size, 0);

// 3. a change inside: listed again
files.get(`${HOME}/Desktop`).entries.push('b.txt');
fire(`${HOME}/Desktop`);
await tick();
assert.deepEqual(dk.deskFolder.get().entries.map((e) => e.name), ['a.txt', 'b.txt']);

// 4. the folder removed: gone → resolved again, missing, only the home and ~/.config watched
files.delete(`${HOME}/Desktop`);
fire(`${HOME}/Desktop`, { changed: true, overflow: true, gone: true });
await tick();
assert.equal(dk.deskFolder.get().state, 'missing');
assert.deepEqual(watched(), [HOME, `${HOME}/.config`]);

// 5. the last desktop gone: every watch stopped
release();
assert.deepEqual(watched(), []);
assert.equal(intervals.size, 0);

// 6. a Desktop folder on a share (fs.watchRemote): listed on a timer, which stops with the last desktop
remote = true;
files.set(`${HOME}/Desktop`, { dir: true, entries: ['c.txt'] });
release = dk.holdDeskFolder();
await tick();
assert.equal(dk.deskFolder.get().dir, `${HOME}/Desktop`);
assert.equal(intervals.size, 1, 'a refused share is listed on a timer');
assert.ok(!watched().includes(`${HOME}/Desktop`));
const before = lists;
assert.equal(dk.POLL_MS, 2000);
release();
assert.equal(intervals.size, 0);
assert.deepEqual(watched(), []);
assert.ok(lists >= before);

// 7. a folder on the way is a link: judged where it really is (lord.fs.stat's `path`), not by its spelling
remote = false;
files.set(`${HOME}/.config/user-dirs.dirs`, { text: 'XDG_DESKTOP_DIR="$HOME/x/Desktop"\n' });
files.set(`${HOME}/x/Desktop`, { dir: true, entries: ['autostart-entry.desktop'], real: `${HOME}/.config/autostart` });
release = dk.holdDeskFolder();
await tick();
assert.equal(dk.deskFolder.get().state, 'protected', '~/x a link to ~/.config: shown nothing');
assert.equal(dk.deskFolder.get().dir, null);
assert.deepEqual(dk.deskFolder.get().entries, []);
release();
files.set(`${HOME}/x/Desktop`, { dir: true, entries: ['passwd'], real: '/etc' });
release = dk.holdDeskFolder();
await tick();
assert.equal(dk.deskFolder.get().state, 'outside', '~/x a link to /: shown nothing');
release();
files.set(`${HOME}/x/Desktop`, { dir: true, entries: ['n.txt'], real: `${HOME}/Documents/Desktop` });
release = dk.holdDeskFolder();
await tick();
assert.equal(dk.deskFolder.get().dir, `${HOME}/Documents/Desktop`, 'a link inside the home: shown where it really is');
release();
files.delete(`${HOME}/.config/user-dirs.dirs`);

// 8. statAsync answering out of order: the latest resolve wins (the folder removed then made again ends shown)
const pending = [];
let nextReq = 1;
lord.fs.statAsync = (p) => { const req = nextReq++; pending.push({ req, stat: lord.fs.stat(p) }); return req; };
const answer = (i) => { const [x] = pending.splice(i, 1); globalThis.__lordFsReply(x.req, { stat: x.stat }); };
files.set(`${HOME}/Desktop`, { dir: true, entries: ['d.txt'] });
release = dk.holdDeskFolder();
while (pending.length) { answer(0); await tick(); }
assert.equal(dk.deskFolder.get().dir, `${HOME}/Desktop`);
files.delete(`${HOME}/Desktop`);
fire(HOME);                                                // resolve A: sees no folder
files.set(`${HOME}/Desktop`, { dir: true, entries: ['e.txt'] });
fire(HOME);                                                // resolve B: sees it again
assert.equal(pending.length, 2);
answer(1); await tick();                                   // B first
answer(0); await tick();                                   // then the stale A
assert.equal(dk.deskFolder.get().state, 'ok', 'a stale resolve never wins');
assert.equal(dk.deskFolder.get().dir, `${HOME}/Desktop`);
assert.ok(watched().includes(`${HOME}/Desktop`));
release();
delete lord.fs.statAsync;

// 9. ~/.config replaced: watched again, the dead watch let go
files.set(`${HOME}/Desktop`, { dir: true, entries: [] });
release = dk.holdDeskFolder();
await tick();
const confIds = () => [...watches.entries()].filter(([, w]) => w.path === `${HOME}/.config`).map(([id]) => id);
const before9 = confIds();
assert.equal(before9.length, 1);
fire(`${HOME}/.config`, { changed: true, overflow: true, gone: true });
await tick();
assert.equal(confIds().length, 1);
assert.notEqual(confIds()[0], before9[0]);
release();
assert.deepEqual(watched(), []);

console.log('desk-icons-watch-test: ok');
