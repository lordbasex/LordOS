// livewatchmodel.js — the rules of Files' live folders (livewatch.js), without React or lord.*: one watch per folder
// shared by every window that shows it, at most MAX_WATCHES; bursts coalesced (DEBOUNCE_MS after the last event, at
// least once every MAX_WAIT_MS); what the poll compares; a finished download keeping its selection.
// tests: server/tests/files_live_test.mjs.

export const MAX_WATCHES = 8;
export const DEBOUNCE_MS = 250;
export const MAX_WAIT_MS = 1000;
export const POLL_MS = 3000;
export const REMOTE_POLL_MS = 5000;

// watch(path, fn) → a function that stops it, or throws (e.code); fn(ev) with ev.gone when the folder is gone
export function createLiveWatch({ watch, setTimer = setTimeout, clearTimer = clearTimeout, now = Date.now, max = MAX_WATCHES, debounceMs = DEBOUNCE_MS, maxWaitMs = MAX_WAIT_MS }) {
  const reg = new Map();      // path → { stop, owners: Set }
  const owners = new Map();   // owner → { dirs: [], fire, timer, first }

  const release = (path, owner) => {
    const r = reg.get(path);
    if (!r) return;
    r.owners.delete(owner);
    if (r.owners.size) return;
    reg.delete(path);
    try { r.stop(); } catch (e) { /* already ended */ }
  };
  const schedule = (o, gone) => {
    const t = now();
    if (gone) o.gone = true;
    if (!o.first) o.first = t;
    if (o.timer) clearTimer(o.timer);
    const wait = Math.max(0, Math.min(debounceMs, o.first + maxWaitMs - t));
    o.timer = setTimer(() => { const g = o.gone; o.timer = 0; o.first = 0; o.gone = false; o.fire(g); }, wait);
  };
  const onEvent = (path, ev) => {
    const r = reg.get(path);
    if (!r) return;
    const users = [...r.owners];
    const gone = !!(ev && ev.gone);
    if (gone) { reg.delete(path); try { r.stop(); } catch (e) { /* already ended */ } }
    for (const owner of users) { const o = owners.get(owner); if (o) schedule(o, gone); }
  };
  const attach = (path, owner) => {
    const r = reg.get(path);
    if (r) { r.owners.add(owner); return null; }
    if (reg.size >= max) return 'fs.tooManyWatches';
    let stop;
    try { stop = watch(path, (ev) => onEvent(path, ev)); } catch (e) { return (e && e.code) || 'sys.unsupported'; }
    if (typeof stop !== 'function') return 'sys.unsupported';
    reg.set(path, { stop, owners: new Set([owner]) });
    return null;
  };

  return {
    // the folders this owner shows; fire(gone) lists them again (gone: a watch was let go because its folder went away:
    // call want again to watch what can be). → whether the first is watched
    want(owner, dirs, fire) {
      const list = [...new Set((dirs || []).filter(Boolean))];
      let o = owners.get(owner);
      if (!o) { o = { dirs: [], fire, timer: 0, first: 0, gone: false }; owners.set(owner, o); }
      o.fire = fire;
      for (const d of o.dirs) if (!list.includes(d)) release(d, owner);
      for (const d of list) if (!reg.get(d) || !reg.get(d).owners.has(owner)) attach(d, owner);
      o.dirs = list;
      return this.watched(owner, list[0]);
    },
    // try the owner's folders that aren't watched again (the poll's tick) → whether the first is watched now
    retry(owner) {
      const o = owners.get(owner);
      if (!o) return false;
      for (const d of o.dirs) if (!reg.get(d) || !reg.get(d).owners.has(owner)) attach(d, owner);
      return this.watched(owner, o.dirs[0]);
    },
    watched(owner, path) { const r = path ? reg.get(path) : null; return !!r && r.owners.has(owner); },
    drop(owner) {
      const o = owners.get(owner);
      if (!o) return;
      if (o.timer) clearTimer(o.timer);
      for (const d of o.dirs) release(d, owner);
      owners.delete(owner);
    },
    size: () => reg.size,
  };
}

// what the poll compares: the names, kinds, sizes and dates (not the order)
export function listingSignature(entries) {
  if (!Array.isArray(entries)) return '';
  return entries.map((e) => `${e.name}\u0000${e.dir ? 1 : 0}\u0000${e.size || 0}\u0000${e.mtime || 0}`).sort().join('\u0001');
}

// A download that finishes renames its partial file (name.crdownload → name): a selected partial file stays selected
// as the finished one. → the new selection, or null when nothing changes. paths: what the folder lists now.
const PARTIAL = /\.(crdownload|part|partial|download|opdownload)$/i;
export function carryPartials(selected, paths) {
  if (!selected || !selected.size) return null;
  const now = new Set(paths);
  let next = null;
  for (const p of selected) {
    if (now.has(p) || !PARTIAL.test(p)) continue;
    const done = p.replace(PARTIAL, '');
    if (!now.has(done)) continue;
    if (!next) next = new Set(selected);
    next.delete(p);
    next.add(done);
  }
  return next;
}

