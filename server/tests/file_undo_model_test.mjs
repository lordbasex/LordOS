// file_undo_model_test.mjs — Files' Undo and Redo (sdk/fileundomodel.js): the history of a window, and every plan
// checked against a fake disk, so an undo or a redo whose target changed is refused before any step and nothing is ever
// overwritten.
import assert from 'node:assert';
import {
  UNDO_CAP, emptyHistory, record, recordRename, appendSteps, canUndo, canRedo, nextUndo, nextRedo, undone, redone, dropped,
  plan, afterRun, newTrashId, jobsAt, opKey, trashIdSince, withTrashIds,
} from '../../sdk/fileundomodel.js';

// ---- a fake disk: path → { dir, btime }, a Trash of id → { path, item }, the jobs running ----
function disk(paths = {}) {
  const items = new Map(Object.entries(paths));
  const trash = new Map();
  let nextId = 1, nextBtime = 1000;
  const parentOf = (p) => p.slice(0, p.lastIndexOf('/')) || '/';
  const d = {
    items, trash, jobs: [],
    add(p, dir = false) { items.set(p, { dir, btime: nextBtime++ }); },
    probe: {
      stat: (p) => (p === '/' ? { dir: true, btime: 0 } : items.get(p) || null),
      list: (p) => (items.get(p)?.dir ? [...items.keys()].filter((q) => parentOf(q) === p).map((q) => q.slice(p.length + 1)) : null),
      busy: (p) => jobsAt(d.jobs, p),
      inTrash: (id) => trash.has(id),
    },
    // runs a plan's actions the way apps/files/undo.js does, refusing a taken name as lord.fs does; → ids per step
    run(actions) {
      const ids = new Map();
      for (const a of actions) {
        if (a.op === 'rename') {
          assert.ok(items.has(a.from), `rename from ${a.from}`);
          assert.ok(!items.has(a.to), `rename onto ${a.to}: would overwrite`);
          for (const [q, v] of [...items]) if (q === a.from || q.startsWith(`${a.from}/`)) { items.delete(q); items.set(a.to + q.slice(a.from.length), v); }
        } else if (a.op === 'trash') {
          const id = `t${nextId++}`;
          const moved = [...items].filter(([q]) => q === a.path || q.startsWith(`${a.path}/`));
          for (const [q] of moved) items.delete(q);
          trash.set(id, { path: a.path, moved });
          ids.set(a.step, id);
        } else {
          const t = trash.get(a.id);
          assert.ok(t, 'restore from the Trash');
          assert.ok(!items.has(a.path), `restore onto ${a.path}: would overwrite`);
          for (const [q, v] of t.moved) items.set(q, v);
          trash.delete(a.id);
        }
      }
      return ids;
    },
  };
  for (const p of Object.keys(paths)) items.set(p, { dir: !!paths[p], btime: nextBtime++ });
  return d;
}
const stamp = (d, p) => ({ btime: d.items.get(p).btime });
// undo or redo the next entry on the fake disk: → { h, result }
function step(h, way, d) {
  const e = way === 'undo' ? nextUndo(h) : nextRedo(h);
  const p = plan(e, way, d.probe);
  if (!p.ok) return { h: p.why === 'busy' ? h : dropped(h, e), result: p };
  const ids = d.run(p.actions);
  const next = afterRun(e, p.actions, ids);
  return { h: way === 'undo' ? undone(h, next) : redone(h, next), result: p };
}

// ---- rename: undo, redo, undo again ----
{
  const d = disk({ '/h': true, '/h/b.txt': false });
  let h = emptyHistory();
  assert.ok(!canUndo(h) && !canRedo(h));
  h = recordRename(h, '/h/a.txt', '/h/b.txt', stamp(d, '/h/b.txt'));
  assert.equal(nextUndo(h).kind, 'rename');
  assert.equal(opKey(nextUndo(h)), 'files.undo.op.rename');
  let r = step(h, 'undo', d); h = r.h;
  assert.ok(d.items.has('/h/a.txt') && !d.items.has('/h/b.txt'));
  assert.ok(!canUndo(h) && canRedo(h));
  r = step(h, 'redo', d); h = r.h;
  assert.ok(d.items.has('/h/b.txt') && !d.items.has('/h/a.txt'));
  r = step(h, 'undo', d); h = r.h;
  assert.ok(d.items.has('/h/a.txt'));
}

// ---- conflicts never clobber: a taken name, a gone item, a gone folder, a different item ----
{
  const d = disk({ '/h': true, '/h/b.txt': false });
  let h = recordRename(emptyHistory(), '/h/a.txt', '/h/b.txt', stamp(d, '/h/b.txt'));
  d.add('/h/a.txt');                                       // something new took the old name
  const r = step(h, 'undo', d);
  assert.deepEqual([r.result.ok, r.result.why, r.result.path], [false, 'taken', '/h/a.txt']);
  assert.ok(d.items.has('/h/a.txt') && d.items.has('/h/b.txt'));       // both still there
  assert.ok(!canUndo(r.h));                                // it left the history: the next Ctrl+Z goes on before it
  h = recordRename(emptyHistory(), '/h/x', '/h/y', null);
  assert.equal(plan(nextUndo(h), 'undo', d.probe).why, 'gone');
}
{
  const d = disk({ '/h': true, '/h/b.txt': false });
  const h = recordRename(emptyHistory(), '/h/a.txt', '/h/b.txt', stamp(d, '/h/b.txt'));
  d.items.delete('/h/b.txt');
  d.add('/h/b.txt');                                       // another file under the same name (a new birth time)
  assert.equal(plan(nextUndo(h), 'undo', d.probe).why, 'changed');
  // a filesystem without birth times skips that check
  const h2 = recordRename(emptyHistory(), '/h/a.txt', '/h/b.txt', { btime: 0 });
  assert.ok(plan(nextUndo(h2), 'undo', d.probe).ok);
}
{
  const d = disk({ '/h': true, '/h/new': true, '/h/new/a.txt': false });
  const h = record(emptyHistory(), { kind: 'move', steps: [{ t: 'move', from: '/h/old/a.txt', to: '/h/new/a.txt', stamp: null }] });
  assert.equal(plan(nextUndo(h), 'undo', d.probe).why, 'noFolder');    // the folder it came from is gone
}

// ---- a copy still running (or waiting) there: refused and kept, to try again ----
{
  const d = disk({ '/h': true, '/h/a': false, '/h/b': true, '/h/b/a': false });
  let h = record(emptyHistory(), { kind: 'copy', steps: [{ t: 'create', path: '/h/b/a', stamp: stamp(d, '/h/b/a') }] });
  d.jobs = [{ src: '/h/a', dst: '/h/b/a' }];
  const r = step(h, 'undo', d);
  assert.equal(r.result.why, 'busy');
  assert.ok(canUndo(r.h));
  d.jobs = [{ src: '/m/big', dst: '/h/b' }];               // a copy into the folder above
  assert.equal(plan(nextUndo(h), 'undo', d.probe).why, 'busy');
  d.jobs = [];
  // undo a copy: the copy goes to the Trash (never deleted), the original stays; redo puts it back from there
  h = step(h, 'undo', d).h;
  assert.ok(!d.items.has('/h/b/a') && d.items.has('/h/a'));
  assert.equal(d.trash.size, 1);
  assert.ok(nextRedo(h).steps[0].id);
  h = step(h, 'redo', d).h;
  assert.ok(d.items.has('/h/b/a'));
  assert.equal(d.trash.size, 0);
  assert.equal(nextUndo(h).steps[0].id, null);
  // the copy emptied from the Trash meanwhile: redo refused
  h = step(h, 'undo', d).h;
  d.trash.clear();
  assert.equal(plan(nextRedo(h), 'redo', d.probe).why, 'notInTrash');
}

// ---- send to the Trash: undo puts it back where it was, refused when the name is taken ----
{
  const d = disk({ '/h': true, '/h/a': false, '/h/b': false });
  const ids = d.run([{ op: 'trash', path: '/h/a', step: 0 }, { op: 'trash', path: '/h/b', step: 1 }]);
  let h = record(emptyHistory(), { kind: 'trash', steps: [{ t: 'trash', path: '/h/a', id: ids.get(0) }, { t: 'trash', path: '/h/b', id: ids.get(1) }] });
  d.add('/h/b');                                           // a new /h/b meanwhile
  const r = step(h, 'undo', d);
  assert.equal(r.result.why, 'taken');
  assert.ok(!d.items.has('/h/a'), 'refused as a whole: not even the first one came back');
  // without the conflict: both back, then redo sends them again with new ids
  d.items.delete('/h/b');
  h = record(emptyHistory(), { kind: 'trash', steps: [{ t: 'trash', path: '/h/a', id: ids.get(0) }, { t: 'trash', path: '/h/b', id: ids.get(1) }] });
  h = step(h, 'undo', d).h;
  assert.ok(d.items.has('/h/a') && d.items.has('/h/b') && d.trash.size === 0);
  h = step(h, 'redo', d).h;
  assert.ok(!d.items.has('/h/a') && d.trash.size === 2);
  assert.ok(nextUndo(h).steps.every((s) => s.id && d.trash.has(s.id)));
  // its folder gone: refused, never recreated
  d.items.delete('/h');
  assert.equal(plan(nextUndo(h), 'undo', d.probe).why, 'noFolder');
}

// ---- New Folder, its name, and New Folder With Selection: one entry ----
{
  const d = disk({ '/h': true, '/h/x': false, '/h/y': false, '/h/untitled folder': true });
  let h = record(emptyHistory(), { kind: 'newFolder', naming: true, steps: [{ t: 'create', path: '/h/untitled folder', stamp: stamp(d, '/h/untitled folder'), newFolder: true }] });
  const id = nextUndo(h).id;
  // the moves into it, when they ended
  d.run([{ op: 'rename', from: '/h/x', to: '/h/untitled folder/x' }, { op: 'rename', from: '/h/y', to: '/h/untitled folder/y' }]);
  h = appendSteps(h, id, [{ t: 'move', from: '/h/x', to: '/h/untitled folder/x', stamp: null }, { t: 'move', from: '/h/y', to: '/h/untitled folder/y', stamp: null }]);
  // then the name typed in its field: the same entry, its paths follow
  d.run([{ op: 'rename', from: '/h/untitled folder', to: '/h/Plans' }]);
  h = recordRename(h, '/h/untitled folder', '/h/Plans', stamp(d, '/h/Plans'));
  assert.equal(h.undo.length, 1);
  assert.deepEqual(nextUndo(h).steps.map((s) => s.path || s.to), ['/h/Plans', '/h/Plans/x', '/h/Plans/y']);
  // a later rename is one of its own
  const later = recordRename(h, '/h/Plans', '/h/Plans 2', null);
  assert.equal(later.undo.length, 2);
  // one Undo: the items back where they were, the (now empty) folder to the Trash
  h = step(h, 'undo', d).h;
  assert.ok(d.items.has('/h/x') && d.items.has('/h/y') && !d.items.has('/h/Plans'));
  assert.equal(d.trash.size, 1);
  // Redo: the folder back from the Trash, the items into it again
  h = step(h, 'redo', d).h;
  assert.ok(d.items.has('/h/Plans/x') && d.items.has('/h/Plans/y') && !d.items.has('/h/x'));
  // something else put in it meanwhile: a new folder that isn't empty is not sent to the Trash
  d.add('/h/Plans/notes.txt');
  const r = plan(nextUndo(h), 'undo', d.probe);
  assert.deepEqual([r.ok, r.why, r.path], [false, 'notEmpty', '/h/Plans']);
}

// ---- Replace: the old item came back after the copy that replaced it went to the Trash ----
{
  const d = disk({ '/h': true, '/m': true, '/m/a': false, '/h/a': false });
  const ids = d.run([{ op: 'trash', path: '/h/a', step: 0 }]);          // Replace sent the old one to the Trash
  d.add('/h/a');                                                       // and the copy took its place
  let h = record(emptyHistory(), { kind: 'copy', steps: [{ t: 'trash', path: '/h/a', id: ids.get(0) }, { t: 'create', path: '/h/a', stamp: stamp(d, '/h/a') }] });
  const newBtime = d.items.get('/h/a').btime;
  const p = plan(nextUndo(h), 'undo', d.probe);
  assert.deepEqual(p.actions.map((a) => a.op), ['trash', 'restore']);   // the copy first, then the old one back
  h = step(h, 'undo', d).h;
  assert.ok(d.items.get('/h/a').btime !== newBtime, 'the old one is back');
  assert.equal(d.trash.size, 1);
  h = step(h, 'redo', d).h;
  assert.equal(d.items.get('/h/a').btime, newBtime);
}

// ---- a move across folders: undo, redo ----
{
  const d = disk({ '/h': true, '/h/in': true, '/h/a': false });
  d.run([{ op: 'rename', from: '/h/a', to: '/h/in/a' }]);
  let h = record(emptyHistory(), { kind: 'move', steps: [{ t: 'move', from: '/h/a', to: '/h/in/a', stamp: stamp(d, '/h/in/a') }] });
  h = step(h, 'undo', d).h;
  assert.ok(d.items.has('/h/a') && !d.items.has('/h/in/a'));
  h = step(h, 'redo', d).h;
  assert.ok(d.items.has('/h/in/a'));
}

// ---- the history: the cap, redo dropped by a new operation, empty entries not kept ----
{
  let h = emptyHistory();
  for (let i = 0; i < UNDO_CAP + 10; i++) h = recordRename(h, `/h/${i}`, `/h/${i}b`, null);
  assert.equal(h.undo.length, UNDO_CAP);
  assert.equal(nextUndo(h).steps[0].from, `/h/${UNDO_CAP + 9}`);
  assert.equal(h.undo[0].steps[0].from, '/h/10');
  const e = nextUndo(h);
  h = undone(h, e);
  assert.ok(canRedo(h));
  h = recordRename(h, '/h/z', '/h/zz', null);
  assert.ok(!canRedo(h));
  assert.equal(record(h, { kind: 'copy', steps: [] }), h);
  assert.equal(appendSteps(h, 9999, [{ t: 'move', from: '/a', to: '/b' }]), h);
  // dropped: gone from both lists
  const top = nextUndo(h);
  assert.ok(!dropped(h, top).undo.some((x) => x.id === top.id));
}

// ---- the trash id of an item just sent there ----
{
  const before = new Set(['old1']);
  const after = [{ id: 'old1', original: '/h/a' }, { id: 'n1', original: '/h/a' }, { id: 'n2', original: '/h/b' }];
  assert.equal(newTrashId(before, after, '/h/a'), 'n1');
  assert.equal(newTrashId(before, after, '/h/b'), 'n2');
  assert.equal(newTrashId(before, after, '/h/c'), null);
  // written another way (a resolved link): the only new one with that name
  assert.equal(newTrashId(before, [{ id: 'n3', original: '/real/home/c' }], '/h/c'), 'n3');
  // two new ones, both with that path: can't tell
  assert.equal(newTrashId(new Set(), [{ id: 'a', original: '/h/a' }, { id: 'b', original: '/h/a' }], '/h/a'), null);
}

// ---- a send from Delete keeps only when it was sent: its id is looked up when undone ----
{
  const z = (n) => String(n).padStart(2, '0');
  const at = (ms) => { const d = new Date(ms); return `${d.getFullYear()}-${z(d.getMonth() + 1)}-${z(d.getDate())}T${z(d.getHours())}:${z(d.getMinutes())}:${z(d.getSeconds())}`; };
  const t0 = new Date(2026, 11, 20, 10, 0, 0, 400).getTime();            // 10:00:00.4, local time
  const list = [
    { id: 'old', original: '/h/a', deleted: at(t0 - 60000) },             // an older send of the same path
    { id: 'mine', original: '/h/a', deleted: at(t0) },                    // same second, written as whole seconds
    { id: 'later', original: '/h/a', deleted: at(t0 + 5000) },            // sent again later
    { id: 'b', original: '/real/h/b', deleted: at(t0 + 1000) },
  ];
  assert.equal(trashIdSince(list, '/h/a', t0), 'mine');
  // only within the Delete's own moment: a later send of the same path or name is never taken for it
  assert.equal(trashIdSince(list, '/h/a', t0, new Set(['mine'])), null);
  assert.equal(trashIdSince(list, '/h/a', t0, new Set(['mine']), t0 + 5000), 'later');
  assert.equal(trashIdSince(list, '/h/b', t0, new Set(), t0 + 200), 'b');  // the original written another way: by name
  assert.equal(trashIdSince(list, '/h/b', t0 - 9000, new Set(), t0 - 8000), null);
  assert.equal(trashIdSince(list, '/h/c', t0), null);
  assert.equal(trashIdSince([{ id: 'x', original: '/h/a', deleted: at(t0) }, { id: 'y', original: '/h/a', deleted: at(t0) }], '/h/a', t0), null);
  const e = withTrashIds({ id: 1, kind: 'trash', steps: [{ t: 'trash', path: '/h/a', id: null, since: t0, until: t0 + 300 }, { t: 'trash', path: '/h/b', id: null, since: t0, until: t0 + 300 }] }, list);
  assert.deepEqual(e.steps.map((s) => s.id), ['mine', 'b']);
  // not found: the step stays without an id, and the plan refuses it
  const gone = withTrashIds({ id: 2, kind: 'trash', steps: [{ t: 'trash', path: '/h/q', id: null, since: t0 }] }, list);
  assert.equal(plan(gone, 'undo', disk({ '/h': true }).probe).why, 'notInTrash');
}

// ---- jobs at a path: the path itself, inside it, or a folder above it ----
assert.ok(jobsAt([{ src: '/m/a', dst: '/h/x/a' }], '/h/x'));
assert.ok(jobsAt([{ src: '/m/a', dst: '/h/x' }], '/h/x/a'));
assert.ok(!jobsAt([{ src: '/m/a', dst: '/h/xy' }], '/h/x'));

console.log('file-undo-model-test: ok');
