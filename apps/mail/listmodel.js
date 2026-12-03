// listmodel.js — Mail's message list, the pure part (server/tests/mail_list_model_test.mjs; docs/MAIL.md "Lists"): what
// to ask lord-maild for, and the date sections drawn over the virtual list (only the visible rows exist, so 10,000
// messages scroll like 10).
//
// lord-maild answers `list` with `pinned` (the pinned conversations, first) and `cuts`: for each bound sent (newest
// first) how many of the other conversations are as new or newer. From those counts the list knows where every section
// starts without loading a single row it doesn't show.
//
//   dateBounds(now, firstDay)       [{ key, ms }]: today, yesterday, this week, this month (each ≤ the one before)
//   listArgs(src, opts)             the `list` request for a source ({ kind: 'unified' | 'folder' | 'search', … })
//   focusApplies(src, folders)      Focused / Other only splits an inbox
//   openSync(src, specialOf)        the `sync` request for a folder the person just opened, or null
//   eventReload(ev, seen)           what an event of lord-maild has the window read again: 'list', 'folders' or ''
//   sameList(old, r, first, key)    an answer that holds what the list already shows (nothing to draw again)
//   emptyKey(src, accounts, opts)   what an empty list says: no messages, not read yet, or not read because it failed
//   sections(total, pinned, cuts, bounds)   [{ key, first, count }] in order, the empty ones left out
//   layout(secs, row, head)         { height, secs: [{ …, y }] } (y: the section header's top)
//   itemTop(lay, i, row, head)      the top of item i
//   visible(lay, y, h, row, head, extra)   [{ head: sec } | { i }] that touch [y, y + h], `extra` rows around
//   scrollFor(top, row, y, h)       the scroll that shows a row at `top` (y unchanged when it is in view)

export const SECTION_KEYS = ['pinned', 'today', 'yesterday', 'week', 'month', 'older'];

const dayStart = (d) => { const x = new Date(d); x.setHours(0, 0, 0, 0); return x; };

export function dateBounds(now, firstDay = 1) {
  const today = dayStart(now);
  const yest = new Date(today); yest.setDate(today.getDate() - 1);
  const week = new Date(today); week.setDate(today.getDate() - ((today.getDay() - firstDay + 7) % 7));
  const month = new Date(today.getFullYear(), today.getMonth(), 1);
  const out = [{ key: 'today', ms: today.getTime() }, { key: 'yesterday', ms: yest.getTime() },
    { key: 'week', ms: week.getTime() }, { key: 'month', ms: month.getTime() }];
  // never newer than the bound before (a Monday's week starts today: "This week" is then empty)
  for (let i = 1; i < out.length; i++) out[i].ms = Math.min(out[i].ms, out[i - 1].ms);
  return out;
}

// an inbox: the unified one, or an account's
export const focusApplies = (src, specialOf = () => '') =>
  !!src && !src.filter && !src.label && ((src.kind === 'unified' && (src.folder || 'inbox') === 'inbox') || (src.kind === 'folder' && specialOf(src.acct, src.folder) === 'inbox'));

// opts: { scope (account ids or null), focused (on), tab, threaded, bounds, offset, count, specialOf }
export function listArgs(src, opts = {}) {
  if (!src) return null;
  // a search covers every account; the list keeps the profile's (`inScope`)
  if (src.kind === 'search') return { op: 'search', q: src.q, count: 1000 };
  const tabbed = opts.focused && focusApplies(src, opts.specialOf);
  const filter = src.filter || (tabbed ? (opts.tab === 'other' ? 'other' : 'focused') : 'all');
  const where = src.kind === 'unified' ? { folder: `*${src.folder || 'inbox'}`, ...(opts.scope ? { accts: opts.scope } : {}) } : { acct: src.acct, folder: src.folder };
  // Focused / Other as the person taught it (Alma, alma.json): only where the split applies
  const learned = tabbed && (opts.focusYes?.length || opts.focusNo?.length) ? { focusYes: opts.focusYes || [], focusNo: opts.focusNo || [] } : {};
  return { op: 'list', ...where, ...learned, threaded: opts.threaded !== false, filter, ...(src.label ? { label: src.label } : {}),
    offset: opts.offset || 0, count: opts.count || 60, ...(opts.bounds ? { bounds: opts.bounds.map((b) => b.ms) } : {}) };
}

// A folder the person opens is read again from the server at once (lord-maild's `sync` with a folder runs between two
// batches of whatever is syncing). It is the only thing that ever reads Gmail's "All Mail", which the background sync
// leaves out until then. Not the Inbox: IDLE keeps it current, and its new mail goes through the rules.
export function openSync(src, specialOf = () => '') {
  if (!src || src.kind !== 'folder' || !src.acct || !src.folder) return null;
  if (specialOf(src.acct, src.folder) === 'inbox') return null;
  return { op: 'sync', acct: src.acct, folder: src.folder };
}

// What an event of lord-maild asks the window to read again: 'list' (the folder pane and the list), 'folders' (the
// folder pane only: its counts and what an empty folder says) or '' (nothing). An account that says the status it
// already had is no news: lord-maild said "idle" after every job it ran, and each one had the whole window read and
// drawn again (QA ws219, EV-1 and L). seen: { account id → its last status and error }, kept by the caller.
export function eventReload(ev, seen = {}) {
  if (!ev || typeof ev.ev !== 'string') return '';
  if (ev.ev === 'changed' || ev.ev === 'folders' || ev.ev === 'ready') return 'list';
  if (ev.ev !== 'status') return '';
  const id = String(ev.acct || ''), now = `${ev.status || ''}\n${ev.error || ''}`;
  if (seen[id] === now) return '';
  seen[id] = now;
  return 'folders';
}

// A `list` answer that holds exactly what the list already has at those rows: the state is kept as it is, so React
// draws nothing. old: the list's state ({ src, total, ver, pinned, cuts, items: Map(index → item), error }); r: the
// answer; first: the index of its first item; key: the source's key. The items are compared whole: a flag set on one
// message changes that row and nothing else in the answer. Never for a search (its answer is the whole list).
export function sameList(old, r, first, key) {
  if (!old || !r || old.src !== key || old.error || old.loading) return false;
  if (old.ver === null || old.ver !== r.version || old.total !== r.total || (old.pinned || 0) !== (r.pinned || 0)) return false;
  if (JSON.stringify(old.cuts || null) !== JSON.stringify(Array.isArray(r.cuts) ? r.cuts : null)) return false;
  const items = r.items || [];
  for (let k = 0; k < items.length; k++) {
    const had = old.items.get(first + k);
    if (!had || JSON.stringify(had) !== JSON.stringify(items[k])) return false;
  }
  return true;
}

// The text of an empty list. A folder lord-maild has not read yet is not an empty folder: `accounts` is its `folders`
// answer ([{ id, status, folders: [{ name, special, noselect, sync }] }], sync: 'none' | 'run' | 'done' | 'failed'),
// opts.statusOf(id) the account's live status, opts.scope the profile's account ids (null: all).
//   'mail.search.none'       a search that found nothing
//   'mail.ms.state.waiting'  not read yet ("Waiting for the first sync…")
//   'mail.ms.state.offline'  not read: the last try failed or the account is offline
//   'mail.empty'             read, and there is nothing in it
export function emptyKey(src, accounts, opts = {}) {
  if (!src) return 'mail.empty';
  if (src.kind === 'search') return 'mail.search.none';
  const want = [];
  for (const a of accounts || []) {
    if (!a || (opts.scope && !opts.scope.includes(a.id))) continue;
    if (src.kind === 'folder' && a.id !== src.acct) continue;
    for (const f of a.folders || []) {
      if (!f || f.noselect) continue;
      if (src.kind === 'folder' ? f.name === src.folder : f.special === (src.folder || 'inbox')) want.push({ a, f });
    }
  }
  let waiting = false;
  for (const { a, f } of want) {
    if (!f.sync || f.sync === 'done') continue;               // an older lord-maild says nothing: as before
    const status = (opts.statusOf && opts.statusOf(a.id)) || a.status;
    if (f.sync === 'failed' || status === 'offline') return 'mail.ms.state.offline';
    waiting = true;
  }
  return waiting ? 'mail.ms.state.waiting' : 'mail.empty';
}

export function sections(total, pinned = 0, cuts = null, bounds = []) {
  const n = Math.max(0, total | 0);
  const pin = Math.max(0, Math.min(n, pinned | 0));
  const out = [];
  if (pin) out.push({ key: 'pinned', first: 0, count: pin });
  if (!Array.isArray(cuts) || !cuts.length) {
    // no sections from the server (search, an older lord-maild): one block without a header
    if (n > pin) out.push({ key: '', first: pin, count: n - pin });
    return out;
  }
  let at = pin, prev = 0;
  for (let k = 0; k < bounds.length && k < cuts.length; k++) {
    const c = Math.max(prev, Math.min(n - pin, cuts[k] | 0));
    if (c > prev) out.push({ key: bounds[k].key, first: at, count: c - prev });
    at = pin + c;
    prev = c;
  }
  if (n > at) out.push({ key: 'older', first: at, count: n - at });
  return out;
}

export function layout(secs, row, head) {
  let y = 0;
  const out = secs.map((s) => {
    const h = s.key ? head : 0;
    const r = { ...s, y, h };
    y += h + s.count * row;
    return r;
  });
  return { height: y, secs: out };
}

function secOf(lay, i) {
  let lo = 0, hi = lay.secs.length - 1;
  while (lo < hi) {
    const mid = (lo + hi + 1) >> 1;
    if (lay.secs[mid].first <= i) lo = mid; else hi = mid - 1;
  }
  return lay.secs[lo];
}

export function itemTop(lay, i, row) {
  if (!lay.secs.length) return i * row;
  const s = secOf(lay, i);
  return s.y + s.h + (i - s.first) * row;
}

export function visible(lay, y, h, row, head, extra = 2) {
  const out = [];
  const lo = y - extra * row, hi = y + h + extra * row;
  for (const s of lay.secs) {
    const end = s.y + s.h + s.count * row;
    if (end < lo || s.y > hi) continue;
    if (s.h && s.y + s.h >= lo && s.y <= hi) out.push({ head: s });
    const top = s.y + s.h;
    const a = Math.max(0, Math.floor((lo - top) / row)), b = Math.min(s.count, Math.ceil((hi - top) / row));
    for (let k = a; k < b; k++) out.push({ i: s.first + k, top: top + k * row });
  }
  return out;
}

export function scrollFor(top, row, y, h) {
  if (top < y) return top;
  if (top + row > y + h) return top + row - h;
  return y;
}

// a search result in the active profile (scope: its account ids, or null for every account)
export const inScope = (it, scope) => !scope || (!!it && scope.includes(String(it.acct)));

// the cuts for a list loaded whole (a search, newest first): for each bound, how many items are as new or newer
export function cutsOf(dates, bounds) {
  const out = [];
  let at = 0;
  for (const b of bounds) {
    while (at < dates.length && dates[at] >= b.ms) at++;
    out.push(at);
  }
  return out;
}

// what a row shows (its marks and its label chips) and its quick buttons: labelsmodel.js, for every layout of the list
export { rowMarks, HOVER_ACTIONS } from './labelsmodel.js';
