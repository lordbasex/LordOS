// locations.js — what each sidebar place shows and how it is sorted and grouped.
//   { type: 'dir', path } | { type: 'recent' } | { type: 'apps' } | { type: 'trash' }
//   | { type: 'tag', color } | { type: 'search', root, query }
import { fs, safeModel, compareNames, nameParts, compareParts, nameSortKey } from '@lordos/sdk';
import { kindOf } from './kinds.js';
import { tagStore, tagsOf, commentOf } from './ops.js';
import { archiveEntries } from './archive.js';
import { SEARCH_CAP } from './remotedirs.js';
import { isHidden, noteRootsNow } from './lostfound.js';

export const sameLoc = (a, b) => a && b && a.type === b.type && a.path === b.path && a.color === b.color && a.query === b.query && a.root === b.root && (a.inner || '') === (b.inner || '');

// a list cut at any cap has `capped` (Files says so: remotedirs.js cappedNotice)
const norm = (dir) => (e) => ({ ...e, path: `${dir === '/' ? '' : dir}/${e.name}` });

// Entries of a place (unsorted). hidden: show the ones that start with a dot.
// safeTop: the folder is the top of an open safe (lostfound.js).
export function loadEntries(loc, { hidden, launcherApps, safeTop = false }) {
  switch (loc.type) {
    case 'dir': {
      // lord.fs.list stops at 5000 entries a folder and says so (`truncated`); Files lists folders with fs.listAsync
      const raw = lord.fs.list(loc.path);
      const all = raw.map(norm(loc.path));
      if (safeTop && !hidden) noteRootsNow(all);
      const out = all.filter((e) => hidden || !isHidden(e, safeTop));
      out.capped = !!raw.truncated;
      return out;
    }
    case 'recent': return fs.recent(80, 30).map((e) => ({ ...e, recent: true }));
    case 'apps': return launcherApps.map((a) => ({ app: true, id: a.id, name: a.name, Icon: a.Icon, path: `app:${a.id}`, dir: false, size: 0, mtime: 0, kindLabel: a.kind }));
    case 'trash': {
      // lord.fs.trashList lists at most 5000 items a trash and says so (`truncated`)
      const raw = fs.trashList();
      const out = raw.map((x) => ({ name: x.name, path: x.id, trash: true, original: x.original, deleted: x.deleted, dir: x.dir, size: x.size, mtime: Date.parse(x.deleted) || 0 }));
      out.capped = !!raw.truncated;
      return out;
    }
    case 'tag': {
      const all = tagStore.get();
      const out = [];
      for (const [p, colors] of Object.entries(all)) {
        if (!colors.includes(loc.color)) continue;
        try { const s = fs.stat(p); out.push({ name: s.name, path: s.path, dir: s.dir, size: s.size, disk: s.disk, mtime: s.mtime }); } catch (e) { /* no longer exists */ }
      }
      return out;
    }
    case 'search': {
      if (!loc.query) return [];
      const out = fs.search(loc.root, loc.query, { limit: SEARCH_CAP, depth: 10 });
      out.capped = out.length >= SEARCH_CAP;            // the search stops at its limit: there may be more
      return out;
    }
    case 'archive': return archiveEntries(loc);
    default: return [];
  }
}

const collator = compareNames;   // QuickJS ignores localeCompare's options (sdk/collate.js)

// Each item's name in compareNames' order, as ranks (equal names share one): through sdk nameSortKey's strings, sorted
// without a comparison function (in C), or with compareParts when a name has no such key. A folder of 100 000 files
// sorted with compareNames took seconds on QuickJS (1.7 million calls, the pieces made again past its 8192-name cache).
function nameRanks(list) {
  const n = list.length, rank = new Int32Array(n);
  const keys = new Array(n);
  let plain = true;
  // (Files' listings bring each name's key already, made in steps as they arrive: index.jsx)
  for (let i = 0; i < n && plain; i++) { const e = list[i]; keys[i] = e.sortKey !== undefined ? e.sortKey : nameSortKey(e.name); if (keys[i] === null) plain = false; }
  let order;
  if (plain) {
    // "\0\0" and the index (two characters) after the key: equal names keep their order, and the key is found again
    const tagged = new Array(n);
    for (let i = 0; i < n; i++) tagged[i] = `${keys[i]}\0\0${String.fromCharCode(1 + (i >>> 15), 1 + (i & 0x7fff))}`;
    tagged.sort();
    order = tagged.map((t) => { const l = t.length; return ((t.charCodeAt(l - 2) - 1) << 15) | (t.charCodeAt(l - 1) - 1); });
  } else {
    const parts = list.map((e) => nameParts(e.name));
    order = Array.from({ length: n }, (_, i) => i).sort((a, b) => compareParts(parts[a], parts[b]));
    for (let i = 0; i < n; i++) keys[i] = parts[i];
  }
  const same = plain ? (a, b) => keys[a] === keys[b] : (a, b) => compareParts(keys[a], keys[b]) === 0;
  let r = 0;
  for (let i = 0; i < n; i++) { if (i && !same(order[i - 1], order[i])) r++; rank[order[i]] = r; }
  return { rank, order };
}

// statOf: what a column needs beyond the listing (views.jsx); foldersFirst: Files → Settings. The order is
// compareNames' (folders first unless by kind; then the column's value; then the name; equal ones as they came).
// The last orders of a list, by its identity: a column of the column view, or the same listing drawn again, isn't sorted
// again (only orders that read nothing but the entries themselves: name, date, size, kind)
const sortedOf = new WeakMap();
export function sortEntries(list, sort, opts = {}) {
  const pure = !sort.by || sort.by === 'name' || sort.by === 'date' || sort.by === 'size' || sort.by === 'kind';
  if (!pure) return sortNow(list, sort, opts);
  const sig = `${sort.by}|${sort.desc ? 1 : 0}|${opts.foldersFirst === false ? 0 : 1}`;
  let m = sortedOf.get(list);
  if (!m) { m = new Map(); sortedOf.set(list, m); }
  let out = m.get(sig);
  if (!out) { out = sortNow(list, sort, opts); m.set(sig, out); }
  return out;
}
function sortNow(list, sort, { statOf, foldersFirst = true } = {}) {
  const dir = sort.desc ? -1 : 1;
  const key = sort.by;
  const num = { created: 'btime', opened: 'atime', changed: 'ctime' }[key];
  const text = { perms: (e) => statOf?.(e)?.mode || '', owner: (e) => statOf?.(e)?.user || '', comments: (e) => commentOf(e.path), tags: (e) => (tagsOf(e.path)[0] || '') }[key];
  const { rank, order } = nameRanks(list);
  const byValue = key === 'date' || key === 'size' || key === 'kind' || !!num || !!text;
  if (!byValue) {
    // by name alone: the ranks' order as it is (ascending), or its runs of equal names backwards (descending, each run
    // in the order it came); folders first, each part keeping that order
    let idx = order;
    if (dir < 0) {
      idx = [];
      for (let end = order.length; end > 0;) {
        let start = end - 1;
        while (start > 0 && rank[order[start - 1]] === rank[order[end - 1]]) start--;
        for (let i = start; i < end; i++) idx.push(order[i]);
        end = start;
      }
    }
    const out = idx.map((i) => list[i]);
    return foldersFirst ? [...out.filter((e) => e.dir), ...out.filter((e) => !e.dir)] : out;
  }
  const rows = list.map((e, i) => ({
    e,
    n: rank[i],
    k: key === 'kind' ? nameParts(kindOf(e)) : text ? nameParts(text(e)) : null,
    v: key === 'date' ? (e.mtime || 0) : key === 'size' ? (e.dir ? -1 : safeModel.shownSize(e)) : num ? (statOf?.(e)?.[num] || 0) : 0,
  }));
  const cmp = (a, b) => {
    if (foldersFirst && a.e.dir !== b.e.dir && key !== 'kind') return a.e.dir ? -1 : 1;
    let r = a.k ? compareParts(a.k, b.k) : a.v - b.v;
    if (!r) r = a.n - b.n;
    return r * dir;
  };
  rows.sort(cmp);
  return rows.map((x) => x.e);
}

// Groups: [{ key, label, items }] (a single untitled group if group = 'none').
export function groupEntries(list, group, t) {
  if (group === 'none') return [{ key: 'all', label: '', items: list }];
  const buckets = new Map();
  const now = Date.now(), day = 86400000;
  for (const e of list) {
    let k;
    if (group === 'kind') k = kindOf(e);
    else if (group === 'date') {
      const age = now - (e.mtime || 0);
      k = age < day ? 'today' : age < 7 * day ? 'week' : age < 30 * day ? 'month' : age < 365 * day ? 'year' : 'older';
    } else if (group === 'size') {
      const n = safeModel.shownSize(e);
      k = e.dir ? 'folders' : n < 1e5 ? 'small' : n < 1e7 ? 'medium' : n < 1e9 ? 'large' : 'huge';
    }
    if (!buckets.has(k)) buckets.set(k, []);
    buckets.get(k).push(e);
  }
  const order = { date: ['today', 'week', 'month', 'year', 'older'], size: ['folders', 'small', 'medium', 'large', 'huge'] }[group];
  const label = (k) => t(`files.group.${group}.${k}`);
  // by kind: folders first, then by kind name
  const keys = order ? order.filter((k) => buckets.has(k))
    : [...buckets.keys()].sort((a, b) => (a === 'folder' ? -1 : b === 'folder' ? 1 : collator(label(a), label(b))));
  return keys.map((k) => ({ key: k, label: label(k), items: buckets.get(k) }));
}

export { userDirs } from '../../sdk/fileparts.jsx';
