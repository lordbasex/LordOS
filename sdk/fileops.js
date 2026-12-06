// fileops.js — what Files and the desktop's icons share about files (moved out of apps/files/ops.js for the desktop
// icons, docs/DESKTOP-ICONS.md): the file clipboard, the copy and move jobs with their queue, free names and the
// "something changed on disk" counter. One copy for the whole session: a cut on the desktop pasted in Files moves, and
// the other way round. Files' own ops.js re-exports all of it.
import { createStore } from './store.js';
import * as fs from './fs.js';
import { errorText } from './errors.js';
import { clipboard } from './clipboard.js';
import { pasteFrom, offerable } from './clipfiles.js';
import { createJobQueue } from './jobqueue.js';
import { freeNameOf } from './filenames.js';
import { planTransfer } from './fileconflicts.js';
import { handsEvent } from './handsevent.js';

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
export const jobState = createStore([]);                  // [{ id, src, dst, move, done, bytes, total, … }]
// lord-server runs a few at a time: the rest wait here and start as those finish (sdk/jobqueue.js, GitHub #104)
const queue = createJobQueue({ start: (src, dst, move) => (move ? fs.move(src, dst) : fs.copy(src, dst)), jobs: () => fs.jobs(), forget: (id) => fs.forgetJob(id) });
export const jobsWaiting = createStore(0);
const failText = (f) => `${fs.basename(f.src)}: ${f.error?.message || f.error}`;
let polling = null;
function poll() {
  const { finished, failed, running } = queue.drain();
  const errs = [...finished.filter((j) => j.failed).map((j) => `${fs.basename(j.src)}: ${errorText(j.error)}`), ...failed.map(failText)];
  if (errs.length) jobErrors.set((e) => [...e, ...errs].slice(-5));
  if (finished.length) bump();
  // told to Hands' events bus (docs/HANDS.md "App events"): how many copies or moves ended, never their names
  if (finished.length) handsEvent('files', 'transfer-finished', { op: finished.some((j) => j.move) ? 'move' : 'copy', count: finished.length, failed: finished.filter((j) => j.failed).length, by: 'person' });
  jobState.set(running);
  jobsWaiting.set(queue.size());
  if (!running.length && !queue.size() && polling) { clearInterval(polling); polling = null; }
}
export const jobErrors = createStore([]);
function watchJobs() { if (!polling) polling = setInterval(poll, 250); poll(); }
// the ✕ of the copy shown: it stops, and what waits behind it doesn't start
export function cancelJob(id) {
  queue.clear();
  jobsWaiting.set(0);
  fs.cancelJob(id);
}

// Copy or move several paths to a folder. Copying to the same place = duplicate with a free name.
// known: the names already in destDir when the caller has them (a slow folder's listing, apps/files/remotedirs.js),
// so a Cloud or network folder isn't listed here on the interface's thread; a name taken since is refused (fs.exists)
export function transfer(paths, destDir, move, known) {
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
  for (const f of queue.add(items)) errors.push(failText(f));
  watchJobs();
  if (errors.length) jobErrors.set((e) => [...e, ...errors].slice(-5));
  return errors;
}

// The same, asking when a name is taken (sdk/fileconflicts.js, #263): ask(conflict) → Promise<{ answer, all }> is the
// window's dialog. Every answer comes first, then: each item Replace was chosen for goes to the Trash (never deleted;
// one that can't be trashed is kept and its copy left out), and the copies start. canReplace(path): false where the
// Trash would delete it (a cloud account's folder). Merge only between local folders, whose listings are quick.
// → Promise<{ errors, cancelled }>
export async function transferAsking(paths, destDir, move, known, ask, { canReplace = () => true, t } = {}) {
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
  if (plan.cancelled) return { errors, cancelled: true };
  const items = [];
  for (const it of plan.items) {
    if (it.replace) {
      try { if (local(it.dst)) fs.trash(it.dst); else await fs.trashAsync(it.dst); } catch (e) {
        errors.push(t ? t('files.conflict.trashFailed', { name: fs.basename(it.dst) }) : fs.basename(it.dst));
        continue;
      }
    }
    items.push({ src: it.src, dst: it.dst, move: it.move });
  }
  for (const f of queue.add(items)) errors.push(failText(f));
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
  if (!c) return;
  // a cut stays on the clipboard when the person cancels at a conflict
  if (ask) return transferAsking(c.paths, destDir, c.move, known, ask, opts).then((r) => { if (c.move && !r.cancelled) fileClipboard.set(null); return r; });
  transfer(c.paths, destDir, c.move, known);
  if (c.move) fileClipboard.set(null);
}
