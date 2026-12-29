// fs.js — files in the home folder and on the user's mounted disks (/media/$USER,
// /run/media/$USER); the server rejects paths outside them. Writing is atomic and cannot touch
// ~/.local/share/applications, ~/.config/autostart, ~/.local/share/lordos/apps or
// ~/.config/lordos/settings.json (see server/src/ui/js_sys.c and server/src/fsops.c).
import { useEffect, useRef, useState } from 'react';
import { codeError } from './errors.js';
import { awayError, remoteOf } from './mountmodel.js';
export { awayError };
import { createDragPlan } from './dragmodel.js';
import { compareNames } from './collate.js';
import { createSaves, onDisk } from './savesmodel.js';

export const home = () => lord.fs.home();

export function list(path, { hidden = false } = {}) {
  const entries = lord.fs.list(path).filter((e) => hidden || !e.name.startsWith('.'));
  return entries.sort((a, b) => (b.dir - a.dir) || compareNames(a.name, b.name));
}

export const join = (...parts) => parts.filter(Boolean).join('/').replace(/\/+/g, '/');
export const parent = (path) => path.split('/').slice(0, -1).join('/');
export const basename = (path) => String(path).split('/').filter(Boolean).pop() || '/';

// Paths relative to the home folder: '' = home.
export function useDirectory(path, options) {
  const [state, setState] = useState({ entries: [], error: null });
  const [version, setVersion] = useState(0);
  useEffect(() => {
    try { setState({ entries: list(path || '.', options), error: null }); }
    catch (e) { setState({ entries: [], error: e.message }); }
  }, [path, version, options?.hidden]);
  return { ...state, reload: () => setVersion((v) => v + 1) };
}

// Contents of a file (max. 8 MB): UTF-8 text or, with { binary: true }, an ArrayBuffer.
export const read = (path, { binary = false } = {}) => lord.fs.read(path, binary ? 'binary' : 'text');

// Creates or replaces a file (text or ArrayBuffer, up to 32 MB). Keeps the permissions. On the interface's thread: for
// an app's own small files in the home folder. A file whose place the person chose may go to a slow stick, where this
// held the whole desktop for seconds: writeAsync, or useWrite in a window.
export const write = (path, data) => lord.fs.write(path, data);
export const mkdir = (path) => lord.fs.mkdir(path);
// Move or rename on the same disk (doesn't overwrite). Across disks, move() with a job.
export const rename = (from, to) => lord.fs.rename(from, to);

// Copy and move in the background (a server thread): they return the job id; the
// progress is read with jobs() → [{ id, src, dst, move, done, failed, cancelling, flushing, error, bytes, total, files }].
// Recursive, keeps permissions and dates, doesn't overwrite and copies links as links.
export const copy = (from, to) => lord.fs.copy(from, to, false);
export const move = (from, to) => lord.fs.copy(from, to, true);
export const jobs = () => lord.fs.jobs();
export const cancelJob = (id) => lord.fs.jobCancel(id);
export const forgetJob = (id) => lord.fs.jobForget(id);

// Trash (freedesktop: ~/.local/share/Trash, and $mount/.Trash-$uid on disks).
// Permanent deletion is only possible inside the Trash.
export const trash = (path) => lord.fs.trash(path);
export const trashList = () => lord.fs.trashList();          // [{ id, name, original, deleted, dir, size }]
export const restore = (id) => lord.fs.restore(id);
export const removeFromTrash = (id) => lord.fs.removeFromTrash(id);
// a style pack's "empty trash" tune plays after it (appskins.jsx; lord-server plays nothing when the theme has none)
export const emptyTrash = () => { const r = lord.fs.emptyTrash(); try { lord.sound?.play?.('emptyTrash'); } catch (e) { /* no sound */ } return r; };

// Info: { name, path, dir, link, target, size, mode, user, group, mtime, atime, ctime, btime, writable, protected }
// protected: it is, or lies in, a folder lord.fs never writes (autostart, the apps' launchers, settings…), links followed.
export const stat = (path) => lord.fs.stat(path);
export const du = (path, ms) => lord.fs.du(path, ms);          // { size, files, dirs, complete } (bounded)
export const free = (path) => lord.fs.free(path);              // { total, free } of the disk
export const search = (dir, text, opts) => lord.fs.search(dir, text, opts);   // by name, no hidden files
export const recent = (limit = 60, days = 30) => lord.fs.recent(limit, days);
// The recently changed files for what refreshes by itself (the Recent widget, the search, a menu): the last walk's list,
// at once, while a new walk runs on lord-server's workers when that one is a minute old (lord.fs.recentAsync, QA
// 0.8.9.6.2: walking a 37 GB home on the interface's thread held it 250 ms to 1.6 s about every minute). [] until the
// first walk answers; recentFiles says when a new list came. Files' Recents still asks lord.fs.recent (a person's click).
const RECENT_MAX = 200;
let recentList = null, recentAt = 0, recentBusy = false;
const recentSubs = new Set();
const NO_RECENT = Object.freeze([]);
export const recentFiles = { get: () => recentList || NO_RECENT, subscribe: (fn) => { recentSubs.add(fn); return () => recentSubs.delete(fn); } };
export function recentCached(limit = 60, days = 30) {
  if (typeof lord === 'undefined' || typeof lord.fs?.recentAsync !== 'function') return lord.fs.recent(limit, days);
  if (!recentBusy && (!recentList || Date.now() - recentAt > 60000)) {
    recentBusy = true;
    let req = 0;
    try { req = lord.fs.recentAsync(RECENT_MAX, 30); } catch (e) { req = 0; }
    if (!req) recentBusy = false;
    else waiting.set(req, (r) => {
      recentBusy = false;
      recentAt = Date.now();
      if (r && Array.isArray(r.recent)) { recentList = r.recent; for (const fn of recentSubs) fn(); }
    });
  }
  const cut = Date.now() / 1000 - days * 86400;
  return (recentList || []).filter((f) => !(f.mtime < cut)).slice(0, limit);
}
// what a drag onto a folder does, copy or move (dragmodel.js): one for each drag
export const dragPlan = (onKnown) => createDragPlan({ mounts: () => (typeof lord.fs.mounts === 'function' ? lord.fs.mounts() : []), isRemote, statAsync, onKnown });
export const volumes = () => lord.fs.volumes();                // [{ path, name, fs, total, free }]

// ---- off the interface's thread (server/src/fsasync.c, 0.8.8.7) ----
// A folder on a Cloud account (rclone), a Connect to Server or SMB/NFS share answers when its server does: the calls
// above would hold the whole desktop until then. These run on lord-server's workers, with the same checks, and answer
// with a Promise; an error is an Error with `code` and `params` (errors.js). isRemote(path) says which folders need
// them (from the mount table, without touching the path). Isolated apps without them fall back to the calls above.
const waiting = new Map();          // req → settle(answer)
// told of a save that failed with nobody left to say it: (path | null, error). sdk/savenotes.js
let lost = null;
export const onSaveLost = (fn) => { lost = fn; };
const saveLost = (path, e) => { try { if (lost) lost(path, e); } catch (x) { /* the notice only */ } };
globalThis.__lordFsReply = (req, res) => {
  const done = waiting.get(req);
  if (done) { waiting.delete(req); done(res); }
  else if (res && res.write && res.error) saveLost(null, codeError(res.error));     // asked before a theme switch
};
// What is being changed on a disk now (savesmodel.js): ejecting a disk, closing a safe and logging out wait for it.
const saves = createSaves();
const full = (p) => (String(p).startsWith('/') ? String(p) : `${home()}/${p}`);
const track = (promise, ...paths) => saves.track(promise, ...paths.map(full));
export const savesPending = (test) => saves.pending(test);
export const afterSaves = (test, fn, ms) => saves.after(test, fn, ms);
// Whether any trash holds something, on the workers (#291: the whole list measured every trashed folder on the
// interface's thread). A Promise of true or false; without lord.fs.trashFullAsync, from trashList().
export function trashFull() {
  if (typeof lord === 'undefined' || typeof lord.fs?.trashFullAsync !== 'function') {
    return Promise.resolve().then(() => lord.fs.trashList().length > 0);
  }
  let req;
  try { req = lord.fs.trashFullAsync(); } catch (e) { return Promise.reject(e); }
  return new Promise((resolve) => waiting.set(req, (r) => resolve(!!(r && r.full))));
}
// the answer to a request another native call put on the same workers (lord.media.camerasAsync: sdk/cameras.js)
export function workerReply(req) {
  return new Promise((resolve, reject) => waiting.set(req, (r) => (r && r.error ? reject(codeError(r.error)) : resolve(r || {}))));
}
function later(fn, sync, path) {
  if (typeof lord.fs[fn] !== 'function') return Promise.resolve().then(() => sync(path));
  let req;
  try { req = lord.fs[fn](path); } catch (e) { return Promise.reject(e); }
  return new Promise((resolve, reject) => waiting.set(req, (r) => (r && r.error ? reject(codeError(r.error)) : resolve(r || {}))));
}
// [{ name, link, dir, locked?, size, disk (files: the bytes it takes on its disk, fewer when it has holes), mtime, mode, user, group, atime, ctime }] (as lord.fs.list, with what the list
// view's columns would ask lord.fs.stat for). At most 5000 entries; opts.all (Files) lists the whole folder, up to
// 50 000 (server/src/fsasync.h), and opts.lean with it gives only lord.fs.list's fields (no mode, user, group, atime,
// ctime). The array's `truncated` is true when the folder had more than were listed.
export function listAsync(path, opts) {
  const all = !!(opts && opts.all);
  let p;
  let req = null;
  if (typeof lord.fs.listAsync === 'function') {
    try { req = all ? lord.fs.listAsync(path, { all: true, lean: !!opts.lean }) : lord.fs.listAsync(path); } catch (e) { return Promise.reject(e); }
  }
  // no worker request (an older lord-server, a test's stub lord): lord.fs.list, on this thread
  if (req == null) p = Promise.resolve().then(() => ({ entries: lord.fs.list(path) }));
  else p = new Promise((resolve, reject) => waiting.set(req, (r) => (r && r.error ? reject(codeError(r.error)) : resolve(r || {}))));
  return p.then((r) => {
    const out = Array.isArray(r.entries) ? r.entries : [];
    if (r.truncated || (r.entries && r.entries.truncated)) out.truncated = true;
    return out;
  });
}
export const statAsync = (path) => later('statAsync', (p) => ({ stat: lord.fs.stat(p) }), path).then((r) => r.stat);
export const trashAsync = (path) => track(later('trashAsync', (p) => ({ ok: lord.fs.trash(p) }), path).then(() => true), path);
// restore, removeFromTrash and emptyTrash on a worker: a big folder or a slow disk takes its time. The last one's answer is
// how many went. The last two are refused to an AI agent's input, as those are.
export const restoreAsync = (id) => track(later('restoreAsync', (p) => ({ ok: lord.fs.restore(p) }), id).then(() => true), id);
export const removeFromTrashAsync = (id) => track(later('removeFromTrashAsync', (p) => ({ ok: lord.fs.removeFromTrash(p) }), id).then(() => true), id);
export const emptyTrashAsync = () => track(later('emptyTrashAsync', () => ({ count: lord.fs.emptyTrash() }))
  .then((r) => { try { lord.sound?.play?.('emptyTrash'); } catch (e) { /* no sound */ } return r.count; }), '/media/');
export const freeAsync = (path) => later('freeAsync', (p) => lord.fs.free(p), path).then((r) => ({ total: r.total, free: r.free }));
export const mkdirAsync = (path) => track(later('mkdirAsync', (p) => ({ ok: lord.fs.mkdir(p) }), path).then(() => true), path);
// a folder's size, as du() but walked on a worker (for at most ms, 10 s at most): for a page that shows how much a big
// folder holds (Settings → Flatpak, Web Apps), which du() would measure while the pointer waits
export function duAsync(path, ms) {
  if (typeof lord.fs.duAsync !== 'function') return Promise.resolve().then(() => lord.fs.du(path, Math.min(ms || 800, 3000)));
  let req;
  try { req = lord.fs.duAsync(path, ms); } catch (e) { return Promise.reject(e); }
  return new Promise((resolve, reject) => waiting.set(req, (r) => (r && r.error ? reject(codeError(r.error)) : resolve(r))));
}
// Files' search by name on lord-server's workers, in slices (lord.fs.searchAsync, server/src/fssearch.c): searching a big
// home folder with search() held the whole desktop for the walk. onHits(hits) for each slice's hits ({ path, name, dir,
// size, mtime }, as search()), then onEnd({ stopped, count, ms } | { error }) once: stopped is null (all of it), 'limit'
// (more not shown), 'entries' (100 000 looked at) or 'time' (opts.ms, 10 s by default). Returns cancel(): the walk stops
// on lord-server and nothing more is called. Isolated apps (no searchAsync in the broker) get search() at once.
export function searchStream(dir, text, opts = {}, { onHits, onEnd } = {}) {
  let over = false;
  const end = (r) => { if (!over) { over = true; if (onEnd) onEnd(r); } };
  if (typeof lord === 'undefined' || typeof lord.fs?.searchAsync !== 'function') {
    Promise.resolve().then(() => {
      if (over) return;
      let hits;
      try { hits = lord.fs.search(dir, text, opts); } catch (e) { end({ error: e }); return; }
      if (onHits && hits.length) onHits(hits);
      end({ stopped: hits.length >= (opts.limit || 200) ? 'limit' : null, count: hits.length });
    });
    return () => { over = true; };
  }
  let id;
  try { id = lord.fs.searchAsync(dir, text, opts); } catch (e) { Promise.resolve().then(() => end({ error: e })); return () => { over = true; }; }
  const next = () => {
    let req;
    try { req = lord.fs.searchNext(id); } catch (e) { end({ error: e }); return; }
    waiting.set(req, (r) => {
      if (over) return;
      if (!r || r.error) { end({ error: codeError(r ? r.error : 'sys.outOfMemory') }); return; }
      if (onHits && r.hits && r.hits.length) onHits(r.hits);
      if (r.done) end({ stopped: r.stopped || null, count: r.count, ms: r.ms });
      else next();
    });
  };
  next();
  return () => {
    if (over) return;
    over = true;
    try { lord.fs.searchCancel(id); } catch (e) { /* already ended */ }
  };
}
// lord.fs.write on a worker (0.8.9.6.2): the same checks; resolves true once the file is on the disk (written to a
// temporary file, fsync'd, renamed over it). Writes to one file land in the order asked, and a later lord.fs.write waits
// for them. Isolated apps (no writeAsync in the broker) write at once instead.
export function writeAsync(path, data) {
  if (typeof lord.fs.writeAsync !== 'function') return Promise.resolve().then(() => { lord.fs.write(path, data); return true; });
  let req;
  try { req = lord.fs.writeAsync(path, data); } catch (e) { return Promise.reject(e); }
  return track(new Promise((resolve, reject) => waiting.set(req, (r) => (r && r.error ? reject(codeError(r.error)) : resolve(true)))), path);
}
// writeAsync for a window: const write = useWrite(); write(path, data).then(saved, failed). "Saved" is only said when it
// resolves. A save that fails after the window closed is told in a notification, since the window can't.
export function useWrite() {
  const alive = useRef(true);
  useEffect(() => { alive.current = true; return () => { alive.current = false; }; }, []);
  return (path, data) => writeAsync(path, data).catch((e) => { if (!alive.current) saveLost(path, e); throw e; });
}
// The file that a helper then fills (a picture exported, a PDF, a recording), made on a worker: on a disk that another program is
// filling, making it waits for seconds, as writing does. call(out) starts the helper when the file is there; out goes in the native
// call in the path's place, in that call and no later. What the call needs is taken before, not when the file comes. Resolves as what
// call gives (the disk isn't ejected meanwhile). kind: 'media' | 'doc' | 'vault' | 'mail' | 'kit' | 'speech' (server/src/ui/ticket.h).
// started.cancel(), while it waits: it isn't made, or is gone again, started.off is true and the promise fails.
// Without createAsync (an isolated app), call gets the path at once.
export function intoNewFile(path, kind, call, started = {}) {
  started.cancel = () => {};
  if (typeof lord.fs.createAsync !== 'function') {
    try { return Promise.resolve(call(path)); } catch (e) { return Promise.reject(e); }
  }
  let req, off = false;
  try { req = lord.fs.createAsync(path, kind); } catch (e) { return Promise.reject(e); }
  return track(new Promise((resolve, reject) => {
    waiting.set(req, (r) => {
      started.cancel = () => {};
      if (off) return;                      // a file that comes and isn't used is gone again
      if (!r || r.error) { reject(codeError((r && r.error) || 'sys.badArgument')); return; }
      try { resolve(call(r.file)); } catch (e) { reject(e); }
    });
    started.cancel = () => {
      off = started.off = true;
      started.cancel = () => {};
      try { lord.fs.createCancel(req); } catch (e) { /* it comes, and isn't used */ }
      reject(codeError('sys.errno errno=ECANCELED'));
    };
  }), path);
}
// lord.doc.blobSave on a worker: a PDF kept in lord-server, written whole
export function saveBlobAsync(blob, path) {
  if (typeof lord.doc.blobSaveAsync !== 'function') {
    return Promise.resolve().then(() => { if (!lord.doc.blobSave(blob, path)) throw codeError('sys.errno errno=EIO'); return true; });
  }
  let req;
  try { req = lord.doc.blobSaveAsync(blob, path); } catch (e) { return Promise.reject(e); }
  return track(new Promise((resolve, reject) => waiting.set(req, (r) => (r && r.error ? reject(codeError(r.error)) : resolve(true)))), path);
}
// read() on a worker, for a file whose place the person chose: a stick that sleeps or a server that takes its time holds nothing up
export function readAsync(path, { binary = false } = {}) {
  if (typeof lord.fs.readAsync !== 'function') return Promise.resolve().then(() => read(path, { binary }));
  let req;
  try { req = lord.fs.readAsync(path, binary ? 'binary' : 'text'); } catch (e) { return Promise.reject(e); }
  return new Promise((resolve, reject) => waiting.set(req, (r) => (r && r.error ? reject(codeError(r.error)) : resolve(r.data))));
}
// The file opened on a worker, and call(file) with it in the path's place (lord.media.image and play)
export function withOpenFile(path, call) {
  if (typeof lord.fs.readAsync !== 'function') { try { return Promise.resolve(call(path)); } catch (e) { return Promise.reject(e); } }
  let req;
  try { req = lord.fs.readAsync(path, 'file'); } catch (e) { return Promise.reject(e); }
  return new Promise((resolve, reject) => waiting.set(req, (r) => {
    if (r && r.error) { reject(codeError(r.error)); return; }
    try { resolve(call(r.file)); } catch (e) { reject(e); }
  }));
}
export function renameAsync(from, to) {
  if (typeof lord.fs.renameAsync !== 'function') return Promise.resolve().then(() => lord.fs.rename(from, to));
  let req;
  try { req = lord.fs.renameAsync(from, to); } catch (e) { return Promise.reject(e); }
  return track(new Promise((resolve, reject) => waiting.set(req, (r) => (r && r.error ? reject(codeError(r.error)) : resolve(true)))), from, to);
}
// from takes the name of to, which goes to the Trash (a picture saved over itself): one request, so a session that ends doesn't
// leave it halfway. If it fails, to is where it was. In an isolated app, which has no replaceAsync, the two calls it is made of.
export function replaceAsync(from, to) {
  if (typeof lord.fs.replaceAsync !== 'function') return trashAsync(to).then(() => renameAsync(from, to)).then(() => true);
  let req;
  try { req = lord.fs.replaceAsync(from, to); } catch (e) { return Promise.reject(e); }
  return track(new Promise((resolve, reject) => waiting.set(req, (r) => (r && r.error ? reject(codeError(r.error)) : resolve(true)))), from, to);
}
// one Async call for each of many paths, four at a time (lord-server takes 256 requests and refuses more): the answers in order
export async function forEachPath(paths, call) {
  const out = [];
  let i = 0;
  const next = async () => { while (i < paths.length) { const k = i++; out[k] = await call(paths[k]); } };
  await Promise.all([next(), next(), next(), next()]);
  return out;
}
// where a change may take its time: a network or cloud folder, or a disk that can be taken out
export const isSlow = (path) => !!path && (onDisk(full(path)) || isRemote(path));
// the mount table, read at most once a second (a string match per question after that: Files asks per row)
let mounts = null, mountsAt = 0;
export function isRemote(path) {
  if (!path || typeof path !== 'string' || typeof lord.fs.mounts !== 'function') return false;
  const now = Date.now();
  if (!mounts || now - mountsAt > 1000) {
    try { mounts = lord.fs.mounts(); } catch (e) { mounts = []; }
    mountsAt = now;
  }
  return remoteOf(full(path), mounts);
}

// ---- folder changes (lord.fs.watch, server/src/fswatch.c; read-only) ----
// fn({ changed: true, overflow, gone }) at most every 150 ms per watch, with no file names: list the folder again
// (listAsync). overflow: something may have been missed, or the folder itself was deleted or moved (resolve it again);
// gone: this watch no longer sees the folder. Returns a function that stops watching. Throws like lord.fs: fs.watchRemote
// on cloud and network folders, fs.tooManyWatches past 16 per session, fs.notFolder, sys.unsupported in an isolated app;
// then list again on focus instead. Every watch ends with the theme (a theme switch).
export function watch(path, fn) {
  if (typeof lord.fs.watch !== 'function') throw codeError('sys.unsupported');
  const id = lord.fs.watch(path, (ev) => fn(ev || { changed: true, overflow: false, gone: false }));
  let on = true;
  return () => {
    if (!on) return;
    on = false;
    try { lord.fs.unwatch(id); } catch (e) { /* the context already ended */ }
  };
}

// The same, while a component is shown: fn runs on each change (the latest fn, without watching again). Returns whether
// the folder is watched; false (refused, as above) means the caller lists again on focus or on a timer instead.
export function useWatch(path, fn) {
  const ref = useRef(fn);
  ref.current = fn;
  const [watched, setWatched] = useState(false);
  useEffect(() => {
    if (!path) { setWatched(false); return undefined; }
    let stop = null;
    try { stop = watch(path, (ev) => ref.current && ref.current(ev)); } catch (e) { stop = null; }
    setWatched(!!stop);
    return () => { if (stop) stop(); };
  }, [path]);
  return watched;
}

// Is there a folder of this name in the home folder? Asked by name, never by listing the home folder: a link in it may
// lead to a computer that doesn't answer (GitHub #698). One that leads there itself is a folder: no answer isn't "no".
// An isolated app has no lord.fs.stat: there the names come from the listing the broker allows it, kept for 5 s.
let homeNames = null, homeAt = 0;
export function homeFolder(name) {
  if (typeof lord.fs.stat !== 'function') {
    if (!homeNames || Date.now() - homeAt >= 5000) {
      try { homeNames = new Set(lord.fs.list(lord.fs.home()).filter((e) => e.dir).map((e) => e.name)); } catch (e) { homeNames = new Set(); }
      homeAt = Date.now();
    }
    return homeNames.has(name);
  }
  try { return !!lord.fs.stat(`${lord.fs.home()}/${name}`).dir; } catch (e) { return awayError(e); }
}
