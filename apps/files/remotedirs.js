// remotedirs.js — the listings Files shows of folders, read off the interface's thread (fs.listAsync,
// server/src/fsasync.c) and kept between visits. Up to 0.8.10.1 only the folders on slow file systems (a Cloud account,
// a Connect to Server or SMB/NFS share) came from here; now every folder does, so a slow USB disk or a folder of 50 000
// files never freezes the desktop either, and a folder is listed whole (up to 50 000 entries) instead of the first 5000
// readdir gave.
//
// Until 0.8.8.6 Files listed every folder with lord.fs.list on lord-server's only thread: deleting a file in an iCloud
// folder, or going back to its parent, froze the whole desktop until rclone answered. Here:
//   - get(dir) answers at once with what is known ({ entries, error, busy }) and lists the folder in the background
//     the first time; a folder seen before shows its last listing while a new one comes (going back is instant);
//   - refresh(dir) asks for a new listing; asked while one runs, one more follows it (never two at once per folder);
//   - hide(paths) takes items off the shown listing at once while they are being deleted or moved to the Trash, and
//     settle(paths) lists their folders again when that ends: they come back only if they are still there;
//   - invalidate(pred) marks the kept listings of the folders pred(dir) accepts as old: each is listed again the next
//     time get() asks for it (local folders after a change made here, without listing every folder kept at once);
//   - a folder on another computer whose server didn't answer (awayError) is `away`: Files says that it can't be reached
//     instead of showing what was in it (reachOf), and lists it again until it answers (GitHub #698). Its last listing is
//     kept meanwhile;
//   - get()'s `truncated` is the listing's own: the folder had more entries than were listed (Files says so);
//   - at most `maxEntries` entries are kept over every folder of every Files window (one JS heap holds them all, and
//     the desktop's with them): the folders unused longest go first, never one being listed, the one just listed or
//     one get() asked for in the last HOLD_MS (one on screen in some window: forgetting it would list it again at the
//     next draw, which would forget another, for ever). The bound is so exceeded only while that many are on screen.
// Pure logic (no React, no lord.*): `list(dir)` returns a Promise of entries, `onChange()` is called when an answer
// arrives. tests: server/tests/files_remote_test.mjs.

// lord.fs.list's and lord.fs.trashList's most entries (a trash), and Files' search's most results; Files lists folders
// whole with fs.listAsync's `all` instead: up to 50 000 (server/src/fsasync.h FSA_LIST_ALL_MAX)
export const LIST_CAP = 5000;
export const SEARCH_CAP = 300;

// What Files says when a place's list was cut at a cap (entries.capped), or '' when it is whole: a folder or the Trash
// ("limit: N", N = how many were listed), a search (its SEARCH_CAP results) or an archive lord-doc listed only in part.
export function cappedNotice(entries, type, t, formatNumber = String) {
  if (!entries || !entries.capped) return '';
  if (type === 'search') return t('files.status.searchCapped', { count: formatNumber(SEARCH_CAP) });
  if (type === 'archive') return t('files.status.archiveCapped');
  return t('files.status.listCapped', { count: formatNumber(type === 'trash' ? LIST_CAP : entries.capAt || entries.length) });
}

// Did the listing fail because the computer the folder is on doesn't answer? e: the error of fs.listAsync (sdk/errors.js).
// Asleep, off or on another network: lord-server says share.notResponding (server/src/fsops.c), cifs, nfs and rclone their
// own errno, once they gave up.
const AWAY = new Set(['EHOSTDOWN', 'EHOSTUNREACH', 'ENETUNREACH', 'ENETDOWN', 'ETIMEDOUT', 'ECONNREFUSED', 'ECONNRESET', 'ECONNABORTED', 'ENOTCONN', 'EREMOTEIO', 'EIO']);
export const awayError = (e) => !!e && (e.code === 'share.notResponding' || (e.code === 'sys.errno' && AWAY.has(e.params && e.params.errno)));

// What Files shows of a folder on another computer besides its listing, or null:
//   'trying'  it hasn't answered yet: "Trying to reach…" and Cancel, over the last listing if there is one
//   'gone'    it can't be reached: "Try Again", and nothing of the last listing
// r: reach(dir); late: it has been waited for longer than a blink; again: Try Again was just clicked; stopped: Cancel was,
// with nowhere to go back to.
export function reachOf(r, { late = false, again = false, stopped = false } = {}) {
  if (!r) return null;
  if (again) return 'trying';
  if (r.away || (stopped && (r.busy || !r.known))) return 'gone';
  return r.busy && late ? 'trying' : null;
}
export const RETRY_AWAY_MS = 5000;      // how often a folder that can't be reached is listed again while it's shown

const parentOf = (p) => { const i = p.lastIndexOf('/'); return i > 0 ? p.slice(0, i) : '/'; };

// every window's folders, for the bound over all of them (createRemoteDirs' maxEntries), and their shared clock
const everyDirs = new Set();
let tick = 0;

const HOLD_MS = 5000;

export function createRemoteDirs({ list, onChange = () => {}, max = 64, maxEntries = 100000, now = () => Date.now() }) {
  const dirs = new Map();       // dir → { entries, error, busy, asked, listed, startedAt, used }
  const hidden = new Map();     // path → the `asked` count of its folder after which a new listing may show it again
  everyDirs.add(dirs);

  const state = (dir) => {
    let s = dirs.get(dir);
    if (!s) {
      s = { entries: null, error: null, busy: false, asked: 1, listed: 0, started: 0, used: 0, seen: 0, truncated: false, away: false };
      dirs.set(dir, s);
      if (dirs.size > max) {
        // the folder unused longest goes (never one being listed)
        let old = null;
        for (const [k, v] of dirs) if (!v.busy && k !== dir && (!old || v.used < dirs.get(old).used)) old = k;
        if (old) dirs.delete(old);
      }
    }
    s.used = ++tick;
    s.seen = now();
    return s;
  };

  const start = (dir, s) => {
    s.busy = true;
    s.started = s.asked;
    let p;
    try { p = Promise.resolve(list(dir)); } catch (e) { p = Promise.reject(e); }
    p.then((entries) => { s.entries = Array.isArray(entries) ? entries : []; s.truncated = !!(entries && entries.truncated); s.error = null; s.away = false; },
      (e) => { s.error = (e && e.message) || String(e); s.away = awayError(e); if (!s.entries && !s.away) s.entries = []; })
      .then(() => {
        s.busy = false;
        s.listed = s.started;
        // what was hidden until a listing asked after its operation ended: this listing tells whether it is still there
        for (const [path, after] of hidden) if (after !== null && after <= s.listed && parentOf(path) === dir) hidden.delete(path);
        if (s.asked > s.listed && dirs.get(dir) === s) start(dir, s);       // asked again meanwhile
        trim(dir);
        onChange(dir);
      });
  };

  // the memory bound: past maxEntries kept over every window, the folders unused longest are forgotten (never one
  // being listed, this window's `keep` or one asked for in the last HOLD_MS)
  const trim = (keep) => {
    const t = now();
    let total = 0;
    for (const m of everyDirs) for (const v of m.values()) total += v.entries ? v.entries.length : 0;
    while (total > maxEntries) {
      let old = null, oldIn = null;
      for (const m of everyDirs) {
        for (const [k, v] of m) if (!v.busy && v.entries && !(m === dirs && k === keep) && t - v.seen >= HOLD_MS && (!old || v.used < oldIn.get(old).used)) { old = k; oldIn = m; }
      }
      if (!old) break;
      total -= oldIn.get(old).entries.length;
      oldIn.delete(old);
    }
  };

  const view = (dir, s) => {
    const e = s.entries;
    if (!e || !hidden.size) return { entries: e, error: s.error, busy: s.busy, truncated: s.truncated, away: s.away };
    const pre = dir === '/' ? '/' : `${dir}/`;
    return { entries: e.filter((x) => !hidden.has(pre + x.name)), error: s.error, busy: s.busy, truncated: s.truncated, away: s.away };
  };

  return {
    get(dir) {
      const s = state(dir);
      if (!s.busy && s.asked > s.listed) start(dir, s);
      return view(dir, s);
    },
    has: (dir) => !!(dirs.get(dir) && dirs.get(dir).entries),
    busy: (dir) => !!(dirs.get(dir) && dirs.get(dir).busy),
    // is the computer it is on there? { busy, away, known: it was listed some time }. Asks for nothing
    reach(dir) { const s = dirs.get(dir); return { busy: !!(s && s.busy), away: !!(s && s.away), known: !!(s && s.entries) }; },
    invalidate(pred) { for (const [dir, s] of dirs) if (pred(dir)) s.asked++; },
    refresh(dir) {
      const s = dirs.get(dir);
      if (!s) return;
      s.asked++;
      if (!s.busy) start(dir, s);
    },
    refreshAll() { for (const dir of dirs.keys()) this.refresh(dir); },
    hide(paths) {
      for (const p of paths) hidden.set(p, null);
      onChange(null);
    },
    // the operation on these paths ended (well or not): their folders are listed again, and each comes back if it is
    // still there
    settle(paths) {
      const folders = new Set();
      for (const p of paths) {
        const dir = parentOf(p);
        const s = dirs.get(dir);
        if (!s) { hidden.delete(p); continue; }
        if (hidden.has(p)) hidden.set(p, s.asked + 1);
        folders.add(dir);
      }
      for (const dir of folders) this.refresh(dir);
      onChange(null);
    },
    hidden: (p) => hidden.has(p),
    forget(dir) { if (!dirs.get(dir)?.busy) dirs.delete(dir); },
    // the window closed: its folders are no longer kept (nor counted)
    dispose() { everyDirs.delete(dirs); dirs.clear(); },
  };
}
