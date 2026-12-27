// saves_model_test.mjs — what waits for a file being written (sdk/savesmodel.js, sdk/fs.js, sdk/admin.js) over a made-up lord.fs whose
// answers come when the test says, and the Text Editor's buffer when more is typed meanwhile.
import assert from 'node:assert/strict';
import { createSaves, onDisk, under } from '../../sdk/savesmodel.js';

const turn = () => new Promise((r) => setTimeout(r, 5));
const look = () => new Promise((r) => setTimeout(r, 160));
let req = 0, agent = false;
const asked = [], sync = [];
globalThis.lord = {
  fs: {
    home: () => '/home/ana', mounts: () => [], write: (p) => { sync.push(p); return true; },
    writeAsync: (p) => { asked.push(p); return ++req; }, trashAsync: () => ++req, renameAsync: () => ++req, emptyTrashAsync: () => ++req,
  },
  admin: { available: () => true, request: (a) => { asked.push(a); return 100 + asked.length; } },
  hands: { injecting: () => agent },
  locale: { get: () => 'en', catalog: () => null },
  settings: { load: () => '{}', save() {} },
};
const answer = (id, r) => globalThis.__lordFsReply(id, r);
const fs = await import('../../sdk/fs.js');
const { admin } = await import('../../sdk/admin.js');

// the model: only what the question is about, what failed too, and no more than its time
{
  const s = createSaves();
  let end, fail;
  s.track(new Promise((r) => { end = r; }), '/media/ana/stick/a');
  s.track(new Promise((r, no) => { fail = no; }), '/home/ana/b').catch(() => {});
  assert.equal(s.pending(), 2);
  assert.equal(s.pending(onDisk), 1);
  assert.equal(s.pending(under('/media/ana/other')), 0);
  assert.equal(await s.after(under('/media/ana/sti'), () => s.pending(under('/media/ana/stick'))), 1);        // a name that only starts the same
  const t0 = Date.now();
  assert.equal(await s.after(onDisk, () => 'late', 60), 'late');
  assert.ok(Date.now() - t0 >= 55);
  await assert.rejects(s.after(null, () => { throw new Error('no'); }, 0), /no/);
  let said = null;
  s.after(null, () => { said = true; });
  end(); await look();
  assert.equal(said, null);
  fail(new Error('x')); await look();
  assert.equal(said, true);
  assert.equal(s.pending(), 0);
}

// nothing is saved before its answer; a refusal is an error with its code
{
  let done = null;
  const p = fs.writeAsync('/media/ana/stick/a.txt', 'x').then((v) => { done = v; });
  await turn();
  assert.equal(done, null);
  answer(req, { ok: true }); await p;
  assert.equal(done, true);
  const bad = fs.writeAsync('b.txt', 'x');
  answer(req, { write: true, error: 'fs.waiting' });
  await assert.rejects(bad, (e) => e.code === 'fs.waiting');
}

// a picture saved over itself is one request, not a trash whose answer asks for a rename: a session that ends between the two would
// leave the picture without its name. Without replaceAsync (an isolated app), the two it is made of, in order
{
  const calls = [], f = globalThis.lord.fs, { trashAsync, renameAsync } = f;
  f.trashAsync = (p) => { calls.push(`trash ${p}`); return ++req; };
  f.renameAsync = (a, b) => { calls.push(`rename ${a} ${b}`); return ++req; };
  f.replaceAsync = (a, b) => { calls.push(`replace ${a} ${b}`); return ++req; };
  let p = fs.replaceAsync('/home/ana/.a.part', '/home/ana/a.png');
  await turn();
  assert.deepEqual(calls.splice(0), ['replace /home/ana/.a.part /home/ana/a.png']);
  assert.equal(fs.savesPending(under('/home/ana')), 1);
  answer(req, { ok: true });
  assert.equal(await p, true);
  p = fs.replaceAsync('/home/ana/.a.part', '/home/ana/a.png');
  answer(req, { error: 'fs.noTrash' });
  await assert.rejects(p, (e) => e.code === 'fs.noTrash');
  assert.equal(calls.splice(0).length, 1);
  delete f.replaceAsync;
  p = fs.replaceAsync('/home/ana/.a.part', '/home/ana/a.png');
  await turn();
  assert.deepEqual(calls, ['trash /home/ana/a.png']);
  answer(req, { ok: true }); await turn();
  assert.equal(calls[1], 'rename /home/ana/.a.part /home/ana/a.png');
  answer(req, { ok: true });
  assert.equal(await p, true);
  Object.assign(f, { trashAsync, renameAsync });
}

// ejecting waits for the files being written to a disk, and not for one at home; an agent's request goes at once, to be refused
{
  fs.writeAsync('notes.txt', 'x');
  const home = req;
  asked.length = 0;
  admin.run('disk-eject', 'sdb');
  assert.deepEqual(asked, ['disk-eject']);
  fs.writeAsync('/media/ana/stick/c.txt', 'x');
  const disk = req;
  asked.length = 0;
  admin.run('disk-unmount', 'sdb1');
  await turn();
  assert.deepEqual(asked, []);
  admin.run('disk-mount', 'sdc1');
  agent = true;
  admin.run('disk-eject', 'sdb');
  agent = false;
  assert.deepEqual(asked, ['disk-mount', 'disk-eject']);
  answer(disk, { ok: true }); await look();
  assert.deepEqual(asked, ['disk-mount', 'disk-eject', 'disk-unmount']);
  answer(home, { ok: true }); await turn();
  assert.equal(fs.savesPending(), 0);
}

// the file a helper fills: the call starts when the file is there and with its number, what it was asked with is taken before, and the
// disk isn't ejected until it ends; called off, the call never starts
{
  const got = [], cancelled = [];
  Object.assign(lord.fs, { createAsync: (p, kind) => { asked.push([p, kind]); return ++req; }, createCancel: (id) => { cancelled.push(id); },
    readAsync: (p, as) => { asked.push([p, as]); return ++req; } });
  asked.length = 0;
  let end, done = null;
  fs.intoNewFile('/media/ana/stick/a.pdf', 'doc', (file) => { got.push(file); return new Promise((r) => { end = r; }); }).then((v) => { done = v; });
  await turn();
  assert.deepEqual([asked, got], [[['/media/ana/stick/a.pdf', 'doc']], []]);
  answer(req, { ok: true, file: 7 });
  assert.deepEqual(got, [7]);                 // in the answer itself: the number is good for no longer
  await turn();
  assert.equal(fs.savesPending(onDisk), 1);
  end('whole'); await turn();
  assert.deepEqual([done, fs.savesPending()], ['whole', 0]);

  const started = {};
  const off = fs.intoNewFile('b.pdf', 'doc', (file) => got.push(file), started);
  const id = req;
  started.cancel();
  await assert.rejects(off);
  answer(id, { ok: true, file: 8 });
  assert.deepEqual([got, cancelled, started.off], [[7], [id], true]);

  const refused = fs.intoNewFile('c.pdf', 'doc', (file) => got.push(file));
  answer(req, { error: 'fs.exists' });
  await assert.rejects(refused, (e) => e.code === 'fs.exists');
  const threw = fs.intoNewFile('d.pdf', 'doc', () => { throw new Error('no helper'); });
  answer(req, { ok: true, file: 9 });
  await assert.rejects(threw, /no helper/);
  assert.equal(got.length, 1);

  const text = fs.readAsync('/media/ana/stick/t.txt');
  answer(req, { ok: true, data: 'words' });
  assert.equal(await text, 'words');
  const none = fs.readAsync('gone.txt', { binary: true });
  assert.deepEqual(asked.at(-1), ['gone.txt', 'binary']);
  answer(req, { error: 'sys.errno errno=ENOENT' });
  await assert.rejects(none, (e) => e.code === 'sys.errno');

  // an app that isolation leaves without it goes as before, at once and with the path
  delete lord.fs.createAsync;
  const plain = [];
  assert.equal(await fs.intoNewFile('/out.png', 'media', (file) => { plain.push(file); return 5; }), 5);
  assert.deepEqual(plain, ['/out.png']);
  delete lord.fs.readAsync;
}

// whose request it is: asked in a timer that an AI agent's click set, where injecting() is already false, an eject that waits is
// still sent as the agent's (js_prelude.h: a timer runs as the run that set it; anything else is a run of its own)
{
  const real = globalThis.setTimeout, request = lord.admin.request, as = [];
  let origin = 'other';
  const run = (o, fn) => { const was = origin; origin = o; try { fn(); } finally { origin = was; } };
  globalThis.setTimeout = (fn, ms) => { const o = origin; return real(() => run(o, fn), ms); };
  lord.admin.request = (a) => { as.push(origin); return request(a); };
  for (const who of ['agent', 'other']) {
    fs.writeAsync('/media/ana/stick/d.txt', 'x');
    run(who, () => setTimeout(() => { admin.run('disk-eject', 'sdb'); }, 1));
    await new Promise((r) => real(r, 20));
    answer(req, { ok: true });
    await new Promise((r) => real(r, 160));
  }
  assert.deepEqual(as, ['agent', 'other']);
  globalThis.setTimeout = real; lord.admin.request = request;
}

// a save asked before a change of desktop style that fails is told; a list that fails isn't
{
  const lost = [];
  fs.onSaveLost((path, e) => lost.push([path, e.code]));
  answer(9001, { write: true, error: 'fs.waiting' });
  answer(9002, { error: 'fs.waiting' });
  answer(9003, { ok: true });
  assert.deepEqual(lost, [[null, 'fs.waiting']]);
}

// many paths: four at a time, every answer in its place
{
  let now = 0, most = 0;
  const got = await fs.forEachPath([...Array(20).keys()], async (n) => { most = Math.max(most, ++now); await turn(); now--; return n * 2; });
  assert.equal(most, 4);
  assert.deepEqual(got, [...Array(20).keys()].map((n) => n * 2));
}

assert.equal(fs.isSlow('/media/ana/stick/x'), true);
assert.equal(fs.isSlow('/run/media/ana/stick/x'), true);
assert.equal(fs.isSlow('Documents/x'), false);
assert.deepEqual(sync, []);

// the editor: what is typed while the file is being written stays unsaved, and undoing it is what the file holds
{
  const { Doc } = await import('../../apps/editor/buffer.js');
  const b = new Doc('one');
  b.touch();
  const state = b.serial;
  b.touch();
  b.markSaved(state);
  assert.equal(b.dirty, true);
  b.serial = state;
  assert.equal(b.dirty, false);
}
console.log('saves-model-test: ok');
