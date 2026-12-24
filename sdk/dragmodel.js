// dragmodel.js — whether files dragged onto a folder are moved or copied (the maintainer's rule, 2026-12-24): on the same
// disk a drag moves; onto another one (a USB stick, a network share, a Cloud account, an open safe) it copies. ⌥ always
// copies, Shift always moves; with both, it copies. Files and the desktop's icons ask here, while dragging (the + by the
// pointer) and at the release, so what was shown is what happens. Pure: the mount table and the stat are given
// (tests: server/tests/drag_model_test.mjs).
//
// "The same disk" is what rename(2) takes: the same mount, by the kernel's table. Links on the way to a folder are followed
// by a worker (statAsync), never on the interface's thread, and a path that is on a remote mount by its text is never asked
// about. While that isn't known, or can't be, the answer is a copy: it never loses the original. Several items go one way:
// if one of them is on another disk, all are copied, so that one + tells it all.

const parentOf = (p) => { const i = p.lastIndexOf('/'); return i > 0 ? p.slice(0, i) : '/'; };

// the mount point that holds an absolute path (the longest; table: lord.fs.mounts()), or null
export function mountOf(path, table) {
  let best = null;
  for (const m of table || []) {
    const p = m && m.path;
    if (typeof p !== 'string' || !(p === '/' || path === p || path.startsWith(`${p}/`))) continue;
    if (best === null || p.length >= best.length) best = p;
  }
  return best;
}

// One drag. mounts(): the table; isRemote(path): on a mount that may be slow; statAsync(path) → Promise of lord.fs.stat's
// answer; onKnown(): an answer came, the + may change.
export function createDragPlan({ mounts, isRemote, statAsync, onKnown = () => {} }) {
  const real = new Map();                    // folder → its real path; undefined while asked, null when it can't be known
  const resolve = (path, left) => {
    if (isRemote(path)) return Promise.resolve(path);
    return Promise.resolve(statAsync(path)).then((st) => {
      if (!st || typeof st.path !== 'string') return null;
      if (!st.link) return st.path;
      if (!st.target || left <= 0) return null;
      return resolve(st.target.startsWith('/') ? st.target : `${parentOf(st.path)}/${st.target}`, left - 1);
    });
  };
  const know = (dir) => {
    if (real.has(dir)) return real.get(dir) || null;
    if (isRemote(dir)) { real.set(dir, dir); return dir; }
    real.set(dir, undefined);
    let p;
    try { p = resolve(dir, 8); } catch (e) { p = Promise.reject(e); }
    p.then((r) => r, () => null).then((r) => { real.set(dir, r); onKnown(); });
    return null;
  };
  let table = null;
  const sameDisk = (path, dir) => {
    if (!table) { try { table = mounts() || []; } catch (e) { table = []; } }
    const from = know(parentOf(path)), to = know(dir);
    if (!from || !to) return false;
    // the item itself, not its folder: a disk's own folder dragged from where it is mounted is that disk's
    const a = mountOf(`${from === '/' ? '' : from}/${path.slice(path.lastIndexOf('/') + 1)}`, table);
    return a !== null && a === mountOf(to, table);
  };
  return {
    // the folders the items are in, asked as the drag starts so that the answer is there when it gets to a folder
    start(paths) { for (const p of paths) know(parentOf(p)); },
    // → { move, paths }: what a release on `dir` does. What is in it already is left alone, unless ⌥ asks for a copy of it.
    plan(paths, dir, { alt = false, shift = false } = {}) {
      if (alt) return { move: false, paths };
      const rest = paths.filter((p) => parentOf(p) !== dir);
      const same = rest.map((p) => sameDisk(p, dir));      // every one is asked about
      return { move: shift || same.every(Boolean), paths: rest };
    },
  };
}
