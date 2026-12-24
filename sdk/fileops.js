// fileops.js — what Files and the desktop's icons share about files (moved out of apps/files/ops.js for the desktop
// icons, docs/DESKTOP-ICONS.md): the file clipboard, the copy and move jobs with their queue, free names and the
// "something changed on disk" counter. One copy for the whole session: a cut on the desktop pasted in Files moves, and
// the other way round. Files' own ops.js re-exports all of it.
import { createStore } from './store.js';
import * as fs from './fs.js';
import { errorText, parseCode } from './errors.js';
import { formatBytes } from './system.js';
import { createJobTrack, jobBar, jobErrorText } from './jobbar.js';
import { clipboard } from './clipboard.js';
import { pasteFrom, offerable } from './clipfiles.js';
import { createJobQueue } from './jobqueue.js';
import { freeNameOf } from './filenames.js';
import { planTransfer } from './fileconflicts.js';
import { handsEvent } from './handsevent.js';
import { newTrashId } from './fileundomodel.js';

// Changes every time something changed on disk (a copy finished, the trash…): the views reload.
export const fsVersion = createStore(0);
export const bump = () => fsVersion.set((v) => v + 1);

// ---- file clipboard ----
// Files keeps its own (a cut is a move only between its windows and the desktop) and also puts the paths on the session
// clipboard, where Linux apps read them as files (text/uri-list, gnome-copied-files) and text editors as the paths.
export const fileClipboard = createStore(null);          // { mode: 'copy' | 'cut', paths: [] }
const sessionFiles = () => { try { return clipboard.files(); } catch (e) { return null; } };
// The session clipboard's files older than Files' own copy: one Files couldn't offer (a place without local paths)
// leaves them there, and they mustn't win over it.
let olderGen = -1;
function offer(paths, cut) {
  const list = offerable(paths);
  let ok = false;
  if (list) { try { ok = clipboard.setFiles(list, { cut }); } catch (e) { /* the session clipboard keeps what it had */ } }
  const f = ok ? null : sessionFiles();
  olderGen = f ? f.gen : -1;
}
export const copyFiles = (paths) => { fileClipboard.set({ mode: 'copy', paths }); offer(paths, false); };
export const cutFiles = (paths) => { fileClipboard.set({ mode: 'cut', paths }); offer(paths, true); };
// What a paste would bring: Files' own copy or cut, or the files a Linux file manager copied (sdk/clipfiles.js).
const outside = () => { const f = sessionFiles(); return f && f.gen === olderGen ? null : f; };
export const canPaste = (inside) => !!pasteFrom(inside, outside());

// Free name in a folder: "photo.png" → "photo 2.png", "photo 3.png"…
export function freeName(dir, name, existing) {
  return freeNameOf(existing || new Set(lord.fs.list(dir).map((e) => e.name)), name);      // within 255 bytes (#102)
}

// ---- copy / move jobs (server threads) ----
export const jobState = createStore([]);                  // [{ id, src, dst, move, done, bytes, total, …, cancelling, cancelAt, movedAt }]
const track = createJobTrack();
// what the bar of a job of jobState says now (sdk/jobbar.js): { label, detail, fraction, cancelling }, or null
export const jobBarOf = (job, t) => jobBar(job, { t, formatBytes, basename: fs.basename });
const whyFailed = (line) => jobErrorText(line, { text: errorText, parse: parseCode, formatBytes });
// lord-server runs a few at a time: the rest wait here and start as those finish (sdk/jobqueue.js, GitHub #104)
// A caller that passes onDone (Files' Undo, apps/files/undo.js) hears once which of its items ended well, when the last
// one ended (finished, failed, or dropped by a cancel): its items are found by their job id once started.
const batchAt = new Map();                // `${src}\0${dst}` → [batches], first in first out, while the items wait to start
const jobBatch = new Map();               // job id → { b, it }
const itemKey = (src, dst) => `${src}\0${dst}`;
function settleBatch(b) {
  if (!b || b.left > 0 || b.fired) return;
  b.fired = true;
  try { b.onDone({ items: b.ok, replaced: b.replaced }); } catch (e) { console.log(`fileops: ${e?.message || e}`); }
}
function itemEnded(b, it, ok) { if (!b) return; if (ok) b.ok.push(it); b.left--; settleBatch(b); }
// two asks for the same pair (a paste pressed twice while the first waits): each item to its own batch, in order
function takeBatch(src, dst) {
  const k = itemKey(src, dst);
  const list = batchAt.get(k);
  if (!list) return null;
  const b = list.shift();
  if (!list.length) batchAt.delete(k);
  return b;
}
function startsFailed(failed) {
  for (const f of failed) itemEnded(takeBatch(f.src, f.dst), null, false);
}
function startJob(src, dst, move) {
  const id = move ? fs.move(src, dst) : fs.copy(src, dst);
  const k = itemKey(src, dst);
  const b = takeBatch(src, dst);
  if (b) jobBatch.set(id, { b, it: { src, dst, move: !!move } });
  return id;
}
function batchFor(items, onDone, replaced = []) {
  if (typeof onDone !== 'function') return;
  const b = { onDone, left: items.length, ok: [], replaced, fired: false };
  for (const it of items) { const k = itemKey(it.src, it.dst); batchAt.set(k, [...(batchAt.get(k) || []), b]); }
  settleBatch(b);                         // nothing to wait for
}
const queue = createJobQueue({ start: startJob, jobs: () => fs.jobs(), forget: (id) => fs.forgetJob(id) });
export const jobsWaiting = createStore(0);
// the copies and moves running or waiting now ([{ src, dst }]): Files' Undo waits for them
export const jobsNow = () => { let now = []; try { now = fs.jobs().filter((j) => !j.done); } catch (e) { now = jobState.get(); } return [...now, ...queue.waiting()]; };
// "name: why", the name isolated (FSI, PDI): a Latin name mustn't turn an Arabic or Hebrew line round
const named = (path, why) => `\u2068${fs.basename(path)}\u2069: ${why}`;
const failText = (f) => named(f.src, f.error?.message || f.error);
// fn(src, dst) after every move that ended well, whoever asked for it (Files, a paste, a drag, the desktop's icons, Undo)
const movedHooks = new Set();
export const onFileMoved = (fn) => { movedHooks.add(fn); return () => movedHooks.delete(fn); };
// Files' windows show what failed; with none open (a drop on the desktop's icons), the desktop says it (sdk/deskicons.jsx):
// fn(lines) → true when it did
let teller = null;
export const setFailTeller = (fn) => { teller = fn; };
const told = (lines) => { try { return !!(teller && teller(lines)); } catch (e) { return false; } };
let polling = null;
function poll() {
  const { finished, failed, running } = queue.drain();
  for (const j of finished) { const r = jobBatch.get(j.id); if (r) { jobBatch.delete(j.id); itemEnded(r.b, r.it, !j.failed); } }
  for (const j of finished) if (j.move && !j.failed) for (const fn of movedHooks) { try { fn(j.src, j.dst); } catch (e) { console.log(`fileops: ${e?.message || e}`); } }
  startsFailed(failed);
  const errs = [...finished.filter((j) => j.failed).map((j) => { const why = whyFailed(j.error); return why && named(j.src, why); }).filter(Boolean), ...failed.map(failText)];
  if (errs.length && !told(errs)) jobErrors.set((e) => [...e, ...errs].slice(-5));
  if (finished.length) bump();
  // told to Hands' events bus (docs/HANDS.md "App events"): how many copies or moves ended, never their names
  if (finished.length) handsEvent('files', 'transfer-finished', { op: finished.some((j) => j.move) ? 'move' : 'copy', count: finished.length, failed: finished.filter((j) => j.failed).length, by: 'person' });
  jobState.set(track.see(running));
  jobsWaiting.set(queue.size());
  if (!running.length && !queue.size() && polling) { clearInterval(polling); polling = null; }
}
// what went wrong, the newest last (5 at most): every Files window shows it until the person puts it away
export const jobErrors = createStore([]);
function watchJobs() { if (!polling) polling = setInterval(poll, 250); poll(); }
// the ✕ of the copy shown: it stops, and what waits behind it doesn't start. Said at once (jobState's cancelling): the job
// itself ends when the disk lets go of it. Pressed again it does nothing (what was asked for since isn't dropped).
export function cancelJob(id) {
  if (!track.cancel(id)) return;
  const dropped = queue.waiting();
  queue.clear();
  startsFailed(dropped);
  jobsWaiting.set(0);
  fs.cancelJob(id);
  jobState.set((l) => track.see(l));
}

// Copy or move several paths to a folder. Copying to the same place = duplicate with a free name.
// known: the names already in destDir when the caller has them (a slow folder's listing, apps/files/remotedirs.js),
// so a Cloud or network folder isn't listed here on the interface's thread; a name taken since is refused (fs.exists)
// onDone({ items: [{ src, dst, move }], replaced: [] }): once, when every item ended (the ones that ended well)
export function transfer(paths, destDir, move, known, onDone) {
  const existing = known ? new Set(known) : new Set(lord.fs.list(destDir).map((e) => e.name));
  const errors = [];
  const items = [];
  for (const p of paths) {
    const name = fs.basename(p);
    if (move && fs.parent(p) === destDir) continue;                       // already there
    if (move && (destDir === p || destDir.startsWith(`${p}/`))) { errors.push(name); continue; }
    const target = freeName(destDir, name, existing);
    existing.add(target);                                                 // the name is taken now, even while it waits
    items.push({ src: p, dst: `${destDir}/${target}`, move });
  }
  batchFor(items, onDone);
  const failed = queue.add(items);
  startsFailed(failed);
  for (const f of failed) errors.push(failText(f));
  watchJobs();
  if (errors.length) jobErrors.set((e) => [...e, ...errors].slice(-5));
  return errors;
}

// One move to an exact place, never under another name (Files' Undo of a move across disks): lord-server refuses a name
// that is taken (fs.exists). onDone as transfer's.
export function moveExact(src, dst, onDone) {
  const items = [{ src, dst, move: true }];
  batchFor(items, onDone);
  const failed = queue.add(items);
  startsFailed(failed);
  watchJobs();
  if (failed.length) jobErrors.set((e) => [...e, ...failed.map(failText)].slice(-5));
}

// The same, asking when a name is taken (sdk/fileconflicts.js, #263): ask(conflict) → Promise<{ answer, all }> is the
// window's dialog. Every answer comes first, then: each item Replace was chosen for goes to the Trash (never deleted;
// one that can't be trashed is kept and its copy left out), and the copies start. canReplace(path): false where the
// Trash would delete it (a cloud account's folder). Merge only between local folders, whose listings are quick.
// onDone({ items, replaced: [{ path, id }] }): as transfer's; replaced are the items Replace sent to the Trash, with their
// trash ids (null when it could not be told); called with nothing on a cancel.
// → Promise<{ errors, cancelled }>
export async function transferAsking(paths, destDir, move, known, ask, { canReplace = () => true, t, onDone } = {}) {
  const local = (p) => !fs.isRemote(p);
  const isDir = (p) => { if (!local(p)) return false; try { return !!lord.fs.stat(p).dir; } catch (e) { return false; } };
  const env = {
    basename: fs.basename, parent: fs.parent, isDir, canReplace,
    names: (dir) => { try { return lord.fs.list(dir).map((e) => e.name); } catch (e) { return []; } },
    canMerge: (src, dst) => local(src) && local(dst),
    free: (taken, name) => freeNameOf(taken, name),
  };
  const plan = await planTransfer({ paths, destDir, move, known, env, ask });
  const errors = [...plan.errors];
  if (plan.cancelled) { batchFor([], onDone); return { errors, cancelled: true }; }
  const items = [];
  const replaced = [];
  let before = null;
  if (typeof onDone === 'function' && plan.items.some((it) => it.replace)) { try { before = new Set(fs.trashList().map((x) => x.id)); } catch (e) { before = null; } }
  for (const it of plan.items) {
    if (it.replace) {
      try { if (local(it.dst)) fs.trash(it.dst); else await fs.trashAsync(it.dst); } catch (e) {
        errors.push(t ? t('files.conflict.trashFailed', { name: fs.basename(it.dst) }) : fs.basename(it.dst));
        continue;
      }
      replaced.push({ path: it.dst, id: null });
    }
    items.push({ src: it.src, dst: it.dst, move: it.move });
  }
  if (before && replaced.length) {
    let after = [];
    try { after = fs.trashList(); } catch (e) { after = []; }
    for (const r of replaced) r.id = newTrashId(before, after, r.path);
  }
  batchFor(items, onDone, replaced);
  const failed = queue.add(items);
  startsFailed(failed);
  for (const f of failed) errors.push(failText(f));
  watchJobs();
  if (plan.items.some((it) => it.replace)) bump();
  if (errors.length) jobErrors.set((e) => [...e, ...errors].slice(-5));
  return { errors, cancelled: false };
}

// What a paste brings now (sdk/clipfiles.js pasteFrom): files from another app are pasted only after the person says
// yes (pasteAsk), so the window asks first and then passes the same plan to paste.
export const pastePlan = () => pasteFrom(fileClipboard.get(), outside());
// ask: the window's conflict dialog (transferAsking); without it, a taken name gets a free one (transfer)
export function paste(destDir, known, c = pastePlan(), ask, opts) {
  if (!c) { batchFor([], opts?.onDone); return; }
  // a cut stays on the clipboard when the person cancels at a conflict
  if (ask) return transferAsking(c.paths, destDir, c.move, known, ask, opts).then((r) => { if (c.move && !r.cancelled) fileClipboard.set(null); return r; });
  transfer(c.paths, destDir, c.move, known, opts?.onDone);
  if (c.move) fileClipboard.set(null);
}
