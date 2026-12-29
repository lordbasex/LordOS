// files_search_test.mjs — Files' search on this computer as the hits come: sdk/fs.js searchStream (lord.fs.searchAsync /
// searchNext / searchCancel, server/src/fssearch.c) against a stubbed lord.fs, and apps/files/localsearch.js: slices
// add up, the end says why it stopped, cancel reaches lord-server once and nothing is called after it, a slice that
// answers after cancel is ignored, an error ends it, isolated apps (no searchAsync) fall back to search(); the model
// cancels on a new text and on stop, keeps the hits it had, and says "Searching…" / "more not shown" / "stopped after".
import assert from 'node:assert/strict';

const calls = [];
let nextReq = 1;
let slices = [];                // what each searchNext answers, in order
const pending = [];             // [req, answer]
globalThis.lord = {
  fs: {
    searchAsync(dir, text, opts) { calls.push(['start', dir, text, opts.limit]); if (text === 'bad') { const e = new Error('fs.outsideHome'); e.code = 'fs.outsideHome'; throw e; } return 7; },
    searchNext(id) { calls.push(['next', id]); const req = nextReq++; pending.push([req, slices.shift()]); return req; },
    searchCancel(id) { calls.push(['cancel', id]); },
    search(dir, text, opts) { calls.push(['sync', dir, text]); return [{ path: `${dir}/a`, name: 'a' }, { path: `${dir}/b`, name: 'b' }].slice(0, opts.limit); },
  },
  locale: { get: () => 'en', catalog: () => null },
  settings: { load: () => '{}', save() {} },
};
const fs = await import('../../sdk/fs.js');
const { createLocalSearch, searchNotice } = await import('../../apps/files/localsearch.js');
// answers the slices asked so far (not the ones their answers ask for)
const deliver = () => { for (const [req, r] of pending.splice(0)) globalThis.__lordFsReply(req, r); };
const tick = () => new Promise((r) => setTimeout(r, 0));
const hit = (n) => ({ path: `/h/${n}`, name: n, dir: false, size: 1, mtime: 0 });

// 1. slices add up; the last one ends it with why
{
  calls.length = 0;
  slices = [{ hits: [hit('a'), hit('b')], done: false }, { hits: [hit('c')], done: true, stopped: 'limit', count: 3, ms: 40 }];
  const got = [];
  let end = null;
  fs.searchStream('/h', 'x', { limit: 3 }, { onHits: (h) => got.push(...h.map((e) => e.name)), onEnd: (r) => { end = r; } });
  deliver();
  assert.equal(end, null);                        // more to come: the next slice was asked
  deliver();
  assert.deepEqual(got, ['a', 'b', 'c']);
  assert.deepEqual(end, { stopped: 'limit', count: 3, ms: 40 });
  assert.deepEqual(calls.map((c) => c[0]), ['start', 'next', 'next']);
}

// 2. cancel: once to lord-server, the slice that still answers is ignored, nothing after it
{
  calls.length = 0;
  slices = [{ hits: [hit('a')], done: false }];
  const got = [];
  let ended = 0;
  const cancel = fs.searchStream('/h', 'x', {}, { onHits: (h) => got.push(...h), onEnd: () => ended++ });
  cancel();
  cancel();
  deliver();
  assert.equal(got.length, 0);
  assert.equal(ended, 0);
  assert.deepEqual(calls.filter((c) => c[0] === 'cancel'), [['cancel', 7]]);
}

// 3. an error ends it with the code; a refused start too
{
  slices = [{ error: 'share.notResponding', done: true }];
  let end = null;
  fs.searchStream('/h', 'x', {}, { onEnd: (r) => { end = r; } });
  deliver();
  assert.equal(end.error.code, 'share.notResponding');
  end = null;
  fs.searchStream('/h', 'bad', {}, { onEnd: (r) => { end = r; } });
  await tick();
  assert.equal(end.error.code, 'fs.outsideHome');
}

// 4. the model: a new text cancels the last walk, keeps nothing of it; stop keeps the hits and is not "busy"
{
  calls.length = 0;
  let changes = 0;
  const ls = createLocalSearch(fs.searchStream, () => changes++);
  slices = [{ hits: [hit('a')], done: false }];
  ls.run('/h|x', '/h', 'x', { limit: 300 });
  assert.equal(ls.get().busy, true);
  deliver();                                      // first slice; a second is asked
  assert.deepEqual(ls.get().hits.map((e) => e.name), ['a']);
  ls.run('/h|x', '/h', 'x', { limit: 300 });     // the same key: nothing new
  assert.equal(calls.filter((c) => c[0] === 'start').length, 1);
  slices = [{ hits: [hit('z')], done: true, stopped: null, count: 1 }];
  ls.run('/h|xy', '/h', 'xy', { limit: 300 });   // a new text: the old walk is cancelled
  assert.deepEqual(calls.filter((c) => c[0] === 'cancel').length, 1);
  deliver();                                      // the old walk's pending slice and the new first one
  assert.deepEqual(ls.get().hits.map((e) => e.name), ['z']);
  assert.equal(ls.get().busy, false);
  assert.equal(ls.get().key, '/h|xy');
  // typing again (key ''): what runs stops, what was found stays
  slices = [{ hits: [hit('q')], done: false }];
  ls.run('/h|q', '/h', 'q', {});
  deliver();
  ls.run('', '/h', 'q', {});
  assert.equal(ls.get().busy, false);
  assert.equal(ls.get().stopped, 'cancelled');
  assert.deepEqual(ls.get().hits.map((e) => e.name), ['q']);
  deliver();
  assert.deepEqual(ls.get().hits.map((e) => e.name), ['q']);   // nothing after the cancel
  assert.ok(changes > 4);
}

// 4b. searching again after a change (same base, new key): the hits shown stay until the new walk ends, then swap
{
  const ls = createLocalSearch(fs.searchStream, () => {});
  slices = [{ hits: [hit('old'), hit('gone')], done: true, stopped: null, count: 2 }];
  ls.run('/h|r|0', '/h', 'r', {}, '/h|r');
  deliver();
  assert.deepEqual(ls.get().hits.map((e) => e.name), ['old', 'gone']);
  slices = [{ hits: [hit('old')], done: false }, { hits: [hit('new')], done: true, stopped: null, count: 2 }];
  ls.run('/h|r|1', '/h', 'r', {}, '/h|r');
  assert.deepEqual(ls.get().hits.map((e) => e.name), ['old', 'gone']);   // no flicker
  deliver();
  assert.deepEqual(ls.get().hits.map((e) => e.name), ['old', 'gone']);   // still the old ones mid-walk
  deliver();
  assert.deepEqual(ls.get().hits.map((e) => e.name), ['old', 'new']);
  assert.equal(ls.get().busy, false);
}

// 5. what the search bar says
{
  const tr = (k, p) => `${k}${p ? JSON.stringify(p) : ''}`;
  assert.equal(searchNotice(null, tr), '');
  assert.equal(searchNotice({ busy: true, hits: [] }, tr), 'files.searching');
  assert.equal(searchNotice({ busy: false, hits: [1, 2], stopped: null }, tr), '');
  assert.equal(searchNotice({ busy: false, hits: [1, 2], stopped: 'cancelled' }, tr), '');
  assert.equal(searchNotice({ busy: false, hits: [1, 2], stopped: 'limit' }, tr), 'files.searchMoreNotShown{"count":"2"}');
  assert.equal(searchNotice({ busy: false, hits: [1], stopped: 'entries' }, tr), 'files.searchMoreNotShown{"count":"1"}');
  assert.equal(searchNotice({ busy: false, hits: [], stopped: 'time', ms: 10040 }, tr), 'files.searchStoppedTime{"seconds":"10"}');
  assert.equal(searchNotice({ busy: false, hits: [], error: 'x', stopped: null }, tr), '');
}

// 6. an isolated app (no searchAsync): search() at once, "limit" when it filled the limit
{
  delete globalThis.lord.fs.searchAsync;
  const got = [];
  let end = null;
  fs.searchStream('/h', 'x', { limit: 2 }, { onHits: (h) => got.push(...h), onEnd: (r) => { end = r; } });
  await tick();
  assert.equal(got.length, 2);
  assert.deepEqual(end, { stopped: 'limit', count: 2 });
}

// homeFolder (GitHub #698): asked by name, the home folder is never listed for it; one that doesn't answer isn't "no".
// An isolated app has no stat: from the listing, once for all the names
{
  const L = globalThis.lord.fs, had = { home: L.home, stat: L.stat, list: L.list }, seen = [];
  const share = Object.assign(new Error('x'), { code: 'share.notResponding' });
  L.home = () => '/h';
  L.list = (p) => { seen.push(`list ${p}`); return [{ name: 'Music', dir: true }, { name: 'a.txt', dir: false }]; };
  L.stat = (p) => { seen.push(p); if (p === '/h/Far') throw share; if (p === '/h/No') throw new Error('no'); return { dir: p === '/h/Music' }; };
  assert.deepEqual(['Music', 'a.txt', 'Far', 'No'].map((n) => fs.homeFolder(n)), [true, false, true, false]);
  assert.deepEqual(seen.splice(0), ['/h/Music', '/h/a.txt', '/h/Far', '/h/No']);
  delete L.stat;
  assert.deepEqual(['Music', 'a.txt', 'No'].map((n) => fs.homeFolder(n)), [true, false, false]);
  assert.deepEqual(seen, ['list /h']);
  for (const k of Object.keys(had)) { if (had[k]) L[k] = had[k]; else delete L[k]; }
}

console.log('files-search-test: ok');
