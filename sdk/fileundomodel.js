// fileundomodel.js — Files' Undo and Redo (Ctrl+Z, Ctrl+Shift+Z, Edit → Undo / Redo), no screen: the history of one
// window and the plan of each step, checked against the disk before anything is touched. The window's glue
// (apps/files/undo.js) asks lord.fs and runs the plan; everything here is pure and tested by
// server/tests/file_undo_model_test.mjs.
//
// What can be undone: a rename, a move, a copy (its copies go to the Trash, never deleted), a send to the Trash (it comes
// back from the Trash to where it was) and a new folder (it goes to the Trash while it is empty). Deleting for good and
// emptying the Trash are never in the history: they keep their warning. Only the person's own places (no Cloud account
// or network share: those go through their servers and a rename there can't refuse a taken name for sure).
//
// Nothing is ever overwritten: an undo or a redo whose target changed meanwhile (the item is gone, its name is taken, its
// folder is gone, a copy is still running, a new folder is no longer empty, a different item now has that name) is
// refused as a whole, before any step, with the reason and the name. lord.fs refuses a taken name natively as well
// (RENAME_NOREPLACE, fs.trashRestoreExists, O_EXCL).
//
// An entry: { id, kind: 'rename' | 'move' | 'copy' | 'trash' | 'newFolder', steps, naming? }. Its steps, each in the
// state the operation left it in:
//   { t: 'move', from, to, stamp }      the item is at `to`; undo renames it back to `from`, redo to `to` again
//   { t: 'create', path, stamp, newFolder }  a copy (or a new folder) is at `path`; undo sends it to the Trash and keeps
//                                       its trash id, redo puts it back from there. A new folder must be empty
//   { t: 'trash', path, id, since }     the item is in the Trash as `id`; undo puts it back at `path`, redo sends it again.
//                                       A send from Files' Delete keeps only `since` (when it was sent): its id is looked
//                                       up when it is undone (trashIdSince), so a Delete never lists the Trash
// stamp: { btime } of the item when it was recorded (lord.fs.stat), so an undo never acts on a different item that took
// the name since; a filesystem without a birth time (btime 0) skips that check.

export const UNDO_CAP = 50;

export const emptyHistory = () => ({ undo: [], redo: [], next: 1 });

const parentOf = (p) => { const i = p.lastIndexOf('/'); return i > 0 ? p.slice(0, i) : '/'; };
const under = (p, root) => p === root || p.startsWith(`${root}/`);
const rebase = (p, from, to) => (under(p, from) ? to + p.slice(from.length) : p);

// A new operation: on top of the history, what could be redone is dropped, the oldest goes past the cap. An entry with
// no steps (a copy whose every item failed) is not kept.
export function record(h, entry, cap = UNDO_CAP) {
  if (!entry || !Array.isArray(entry.steps) || !entry.steps.length) return h;
  // the folder New Folder made is named now: a later rename is a rename of its own
  const undo = h.undo.map((e, i) => (i === h.undo.length - 1 && e.naming ? { ...e, naming: false } : e));
  undo.push({ ...entry, id: h.next });
  return { undo: undo.slice(-cap), redo: [], next: h.next + 1 };
}

// A rename right after New Folder (the name field it opens) belongs to that folder: one Undo takes the folder back, with
// what New Folder With Selection moved into it. Otherwise a rename of its own.
export function recordRename(h, from, to, stamp, cap = UNDO_CAP) {
  const top = h.undo[h.undo.length - 1];
  if (top && top.naming && top.kind === 'newFolder' && !h.redo.length && top.steps.some((s) => s.t === 'create' && s.path === from)) {
    const steps = top.steps.map((s) => (s.t === 'create' ? { ...s, path: rebase(s.path, from, to), ...(s.path === from && stamp ? { stamp } : null) }
      : s.t === 'move' ? { ...s, to: rebase(s.to, from, to) } : s));
    return { ...h, undo: [...h.undo.slice(0, -1), { ...top, steps, naming: false }] };
  }
  return record(h, { kind: 'rename', steps: [{ t: 'move', from, to, stamp: stamp || null }] }, cap);
}

// Steps that finish later join their entry (New Folder With Selection: the moves into the folder, when they are done).
export function appendSteps(h, id, steps) {
  if (!steps || !steps.length) return h;
  const i = h.undo.findIndex((e) => e.id === id);
  if (i < 0) return h;
  const undo = h.undo.slice();
  undo[i] = { ...undo[i], steps: [...undo[i].steps, ...steps] };
  return { ...h, undo };
}

export const canUndo = (h) => h.undo.length > 0;
export const canRedo = (h) => h.redo.length > 0;
export const nextUndo = (h) => h.undo[h.undo.length - 1] || null;
export const nextRedo = (h) => h.redo[h.redo.length - 1] || null;

// After the plan ran: the entry (with its new trash ids and stamps) goes to the other list.
export function undone(h, entry) {
  return { ...h, undo: h.undo.filter((e) => e.id !== entry.id), redo: [...h.redo, { ...entry, naming: false }] };
}
export function redone(h, entry) {
  return { ...h, redo: h.redo.filter((e) => e.id !== entry.id), undo: [...h.undo, { ...entry, naming: false }] };
}
// An entry that can't be undone or redone any more (refused, or stopped halfway by an error): it leaves the history, so
// the next Ctrl+Z goes on with the one before it.
export function dropped(h, entry) {
  return { ...h, undo: h.undo.filter((e) => e.id !== entry.id), redo: h.redo.filter((e) => e.id !== entry.id) };
}

// The actions of an undo (way 'undo') or a redo ('redo'), each checked against the disk as it will be when the actions
// before it have run. probe: { stat(path) → { dir, btime } | null, list(dir) → [names] | null, busy(path) → bool (a copy
// or move still running or waiting there), inTrash(id) → bool }.
// → { ok: true, actions: [{ op: 'rename', from, to, step } | { op: 'trash', path, step, empty } | { op: 'restore', id, path, step }] }
//   or { ok: false, why: 'busy' | 'gone' | 'changed' | 'taken' | 'noFolder' | 'notEmpty' | 'notInTrash', path }
export function plan(entry, way, probe) {
  const sim = new Map();                    // path → true (made by an earlier action) | false (gone)
  const exists = (p) => {
    if (sim.has(p)) return sim.get(p);
    for (let q = parentOf(p); q !== '/' && q; q = parentOf(q)) if (sim.get(q) === false) return false;
    if (p === '/') return true;
    return !!probe.stat(p);
  };
  const changed = (p, stamp) => {
    if (!stamp || !stamp.btime || sim.has(p)) return false;
    const st = probe.stat(p);
    return !!st && !!st.btime && st.btime !== stamp.btime;
  };
  const emptyDir = (p) => {
    const names = probe.list(p);
    if (names === null) return false;
    if (names.some((n) => exists(`${p}/${n}`))) return false;
    for (const [q, v] of sim) if (v && parentOf(q) === p) return false;
    return true;
  };
  const order = way === 'undo' ? entry.steps.map((s, i) => i).reverse() : entry.steps.map((s, i) => i);
  const actions = [];
  const no = (why, path) => ({ ok: false, why, path });
  for (const i of order) {
    const s = entry.steps[i];
    if (s.t === 'move') {
      const [from, to] = way === 'undo' ? [s.to, s.from] : [s.from, s.to];
      if (probe.busy(from) || probe.busy(to)) return no('busy', from);
      if (!exists(from)) return no('gone', from);
      if (changed(from, s.stamp)) return no('changed', from);
      if (exists(to)) return no('taken', to);
      if (!exists(parentOf(to))) return no('noFolder', to);
      sim.set(from, false);
      sim.set(to, true);
      actions.push({ op: 'rename', from, to, step: i });
    } else if ((s.t === 'create') === (way === 'undo')) {
      // to the Trash: a copy or a new folder undone, an item sent there again
      const p = s.path;
      if (probe.busy(p)) return no('busy', p);
      if (!exists(p)) return no('gone', p);
      if (changed(p, s.stamp)) return no('changed', p);
      if (s.t === 'create' && s.newFolder && !emptyDir(p)) return no('notEmpty', p);
      sim.set(p, false);
      actions.push({ op: 'trash', path: p, step: i, empty: s.t === 'create' && !!s.newFolder });
    } else {
      // back from the Trash: an item sent there undone, a copy or a new folder redone
      const p = s.path;
      if (!s.id || !probe.inTrash(s.id)) return no('notInTrash', p);
      if (exists(p)) return no('taken', p);
      if (!exists(parentOf(p))) return no('noFolder', p);
      sim.set(p, true);
      actions.push({ op: 'restore', id: s.id, path: p, step: i });
    }
  }
  return { ok: true, actions };
}

// The entry once its actions ran: a step sent to the Trash keeps its new id, a step that came back forgets it.
// ids: step → trash id (null when the new id could not be found: that step can't come back, its redo is refused)
export function afterRun(entry, actions, ids = new Map()) {
  const steps = entry.steps.slice();
  for (const a of actions) {
    const s = steps[a.step];
    if (a.op === 'trash') steps[a.step] = { ...s, id: ids.get(a.step) || null };
    else if (a.op === 'restore') steps[a.step] = { ...s, id: null };
  }
  return { ...entry, steps };
}

// The trash id of an item just sent there: the new ids (in the list after, not before) whose original is the path; when
// lord-server wrote the original another way (a resolved link), the only new one with that name.
// before: Set of ids; after: lord.fs.trashList()
export function newTrashId(before, after, path) {
  const fresh = after.filter((x) => !before.has(x.id));
  const exact = fresh.filter((x) => x.original === path);
  if (exact.length === 1) return exact[0].id;
  if (exact.length > 1) return null;
  const base = path.slice(path.lastIndexOf('/') + 1);
  const named = fresh.filter((x) => typeof x.original === 'string' && x.original.slice(x.original.lastIndexOf('/') + 1) === base);
  return named.length === 1 ? named[0].id : null;
}

// The trash id of an item Files sent there between `since` and `until` (ms; the Delete's own moment), looked up when it
// is undone: the oldest entry of that moment whose original is the path (else, when lord-server wrote the original
// another way, the one whose name is the path's name), not one of `used`. The Trash's dates are whole seconds of local time ("2026-12-20T10:00:00"). Two
// alike in the same second: can't tell, null.
export function trashIdSince(list, path, since, used = new Set(), until = since) {
  const from = Math.floor(since / 1000) * 1000;
  const to = Math.floor(until / 1000) * 1000 + 1000;
  const when = (x) => { const t = Date.parse(x.deleted || ''); return Number.isFinite(t) ? t : -1; };
  const base = path.slice(path.lastIndexOf('/') + 1);
  const fresh = list.filter((x) => !used.has(x.id) && when(x) >= from && when(x) <= to);
  let hits = fresh.filter((x) => x.original === path);
  if (!hits.length) hits = fresh.filter((x) => typeof x.original === 'string' && x.original.slice(x.original.lastIndexOf('/') + 1) === base);
  if (!hits.length) return null;
  hits.sort((a, b) => when(a) - when(b));
  return hits.length > 1 && when(hits[0]) === when(hits[1]) ? null : hits[0].id;
}
// An entry whose sends to the Trash keep only `since`: their ids, from the Trash's list (lord.fs.trashList()).
export function withTrashIds(entry, list) {
  if (!entry.steps.some((s) => s.t === 'trash' && !s.id && s.since)) return entry;
  const used = new Set(entry.steps.map((s) => s.id).filter(Boolean));
  const steps = entry.steps.map((s) => {
    if (s.t !== 'trash' || s.id || !s.since) return s;
    const id = trashIdSince(list, s.path, s.since, used, s.until || s.since);
    if (!id) return s;
    used.add(id);
    return { t: 'trash', path: s.path, id };
  });
  return { ...entry, steps };
}

// Whether a copy or a move is running or waiting at a path or inside it (jobs: [{ src, dst }]).
export const jobsAt = (jobs, path) => jobs.some((j) => (j.src && (under(j.src, path) || under(path, j.src))) || (j.dst && (under(j.dst, path) || under(path, j.dst))));

// What the menu and the messages call an entry (files.undo.op.<kind>).
export const opKey = (entry) => `files.undo.op.${entry ? entry.kind : 'none'}`;
