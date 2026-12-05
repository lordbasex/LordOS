// handseventsmodel.js — what Mail tells Hands' events bus, its pure part (server/tests/mail_hands_events_test.mjs;
// docs/HANDS.md "App events"). An agent that uses Mail reads these instead of guessing from a screenshot whether a sync
// ended, a message left its folder or a send went out.
//
// Nothing here carries content. An account is its place in the list (0 the first), never its address; a folder is its
// role (inbox, sent, drafts, trash, junk, archive, all, flagged, other), never its name; a message has no id, sender or
// subject; a failure is one of a few words, never the server's text. lord-server checks every event again against Mail's
// closed vocabulary (server/src/hands/handsapp.c MAIL), so anything else would be refused there.
//
//   roleOf(special, name)      a folder's role from lord-maild's `special` (and INBOX by its name)
//   whyOf(code)                a failure's closed word
//   foldersState(accounts)     the 'folders' answer → { acct id → { folder name → role } } (kept by the caller)
//   requestEvents(st, r)       a finished request ({ op, args, ok, data, code, by }) → [{ kind, detail }]; a change says
//                              who caused it (`by`: person, rule or alma) when its caller said so
//   mailEvents(st, ev)         an event of lord-maild → [{ kind, detail }]; st.status (account id → last status) is updated
//   viewEvent(st, src)         the list's source → { kind: 'view-changed', detail }
//   sheetId(sheet)             Main's sheet → a closed id, or '' for one that isn't told (a person-only sheet, none)
//   SETTINGS_PAGES             the Settings pages that are told (the person-only ones are not)
//
// st: { order: [account ids, as listed], roles: foldersState(), status: {} }

const ROLES = new Set(['inbox', 'sent', 'drafts', 'trash', 'junk', 'archive', 'all', 'flagged']);
export const roleOf = (special, name) => (ROLES.has(special) ? special : String(name || '').toUpperCase() === 'INBOX' ? 'inbox' : 'other');

const WHY = { offline: 'offline', auth: 'auth', cert: 'cert', 'not-found': 'not-found', timeout: 'timeout', 'too-large': 'too-large',
  'hands.refused': 'refused', refused: 'refused', denied: 'refused' };
export const whyOf = (code) => WHY[code] || 'error';

export function foldersState(accounts) {
  const out = {};
  for (const a of Array.isArray(accounts) ? accounts : []) {
    if (!a || typeof a.id !== 'string') continue;
    const m = {};
    for (const f of Array.isArray(a.folders) ? a.folders : []) if (f && typeof f.name === 'string') m[f.name] = roleOf(f.special, f.name);
    out[a.id] = m;
  }
  return out;
}

const acctIndex = (st, id) => { const i = (st.order || []).indexOf(id); return i >= 0 && i <= 63 ? i : -1; };
const withAcct = (st, id, d = {}) => { const i = acctIndex(st, id); return i >= 0 ? { acct: i, ...d } : d; };
// a folder as a request names it: '*inbox' (every account's) or a name of that account
const folderRole = (st, acct, folder) => {
  const f = String(folder || '');
  if (f.startsWith('*')) return roleOf(f.slice(1), '');
  return st.roles?.[acct]?.[f] || roleOf('', f);
};
const cap = (n, max) => Math.min(max, Math.max(0, Number.isFinite(n) ? Math.floor(n) : 0));
const uids = (args) => (Array.isArray(args?.uids) ? args.uids.length : 0);

function markedAs(args) {
  const add = Array.isArray(args?.add) ? args.add : [], rem = Array.isArray(args?.remove) ? args.remove : [];
  if (add.includes('seen')) return 'read';
  if (rem.includes('seen')) return 'unread';
  if (add.includes('flagged')) return 'flagged';
  if (rem.includes('flagged')) return 'unflagged';
  if (add.some((x) => /^label/.test(String(x)))) return 'labeled';
  if (rem.some((x) => /^label/.test(String(x)))) return 'unlabeled';
  return 'other';
}

// who caused a change, as the caller of mailRequest said it (its `by` option): the person's own action, a rule (an
// arrival rule, a snooze waking) or Alma (its labelling, its commands). Anything else, or nothing: not told, rather than
// guessed. `hands` is never said here: lord-server stamps it when an AI agent's input is the last input.
const BY = new Set(['person', 'rule', 'alma']);
export const byOf = (by) => (BY.has(by) ? { by } : {});

export function requestEvents(st, r) {
  const who = byOf(r?.by);
  return requestEvents0(st, r).map((e) => (e.kind === 'message-opened' || e.kind === 'open-failed' ? e : { ...e, detail: { ...(e.detail || {}), ...who } }))
    .map((e) => (e.detail && !Object.keys(e.detail).length ? { kind: e.kind } : e));
}

function requestEvents0(st, r) {
  if (!r || typeof r.op !== 'string') return [];
  const { op, args = {}, ok, data = {}, code } = r;
  const why = { why: whyOf(code) };
  switch (op) {
    case 'sync': return ok ? [{ kind: 'sync-requested' }] : [];
    case 'open':
      return ok ? [{ kind: 'message-opened', detail: { attachments: cap((data.attachments || []).length, 999),
        ...(['none', 'caution', 'danger'].includes(data.safety?.level) ? { safety: data.safety.level } : {}) } }]
        : [{ kind: 'open-failed', detail: why }];
    case 'move':
      return ok ? [{ kind: 'messages-moved', detail: { count: cap(uids(args), 9999), to: folderRole(st, args.acct, args.to) } }]
        : [{ kind: 'change-failed', detail: { op: 'move', ...why } }];
    case 'delete':
      return ok ? [{ kind: 'messages-deleted', detail: { count: cap(uids(args), 9999) } }] : [{ kind: 'change-failed', detail: { op: 'delete', ...why } }];
    case 'flag':
      return ok ? [{ kind: 'messages-marked', detail: { count: cap(uids(args), 9999), as: markedAs(args) } }] : [{ kind: 'change-failed', detail: { op: 'mark', ...why } }];
    case 'draft': return ok ? [{ kind: 'draft-saved' }] : [{ kind: 'draft-failed', detail: why }];
    case 'send':
      if (!ok) return [{ kind: 'send-failed', detail: why }];
      if (data.scheduled && args.hold) return [{ kind: 'send-held', detail: { seconds: cap(Math.round((Number(args.sendAt) - Date.now()) / 1000), 600) } }];
      return [{ kind: data.scheduled ? 'send-scheduled' : 'send-accepted' }];
    case 'outbox-cancel': return ok ? [{ kind: 'send-undone' }] : [];
    default: return [];
  }
}

const FAILED = { offline: 'offline', auth: 'auth', cert: 'cert' };

export function mailEvents(st, ev) {
  if (!ev || typeof ev.ev !== 'string') return [];
  switch (ev.ev) {
    case 'ready': return [{ kind: 'service-ready' }];
    case 'crash': return [{ kind: 'service-crashed' }];
    case 'status': {
      if (typeof ev.acct !== 'string' || acctIndex(st, ev.acct) < 0) return [];
      const was = st.status[ev.acct] || '', now = String(ev.status || '');
      st.status[ev.acct] = now;
      if (now === was) return [];
      if (now === 'connecting') return [{ kind: 'connecting', detail: withAcct(st, ev.acct) }];
      if (now === 'sync') return [{ kind: 'sync-started', detail: withAcct(st, ev.acct) }];
      if (now === 'idle') return was === 'sync' ? [{ kind: 'sync-finished', detail: withAcct(st, ev.acct) }] : [];
      return [{ kind: 'sync-failed', detail: withAcct(st, ev.acct, { why: FAILED[now] || 'error' }) }];
    }
    case 'new':
      return [{ kind: 'new-mail', detail: withAcct(st, ev.acct, { count: cap(ev.count, 9999), folder: folderRole(st, ev.acct, ev.folder) }) }];
    case 'sent': return [{ kind: 'message-sent', detail: withAcct(st, ev.acct) }];
    case 'send-failed': return [{ kind: 'send-failed', detail: { why: 'error' } }];
    default: return [];
  }
}

const VIEWS = new Set(['folder', 'unified', 'search', 'scheduled', 'tray']);
export const viewOf = (src) => (VIEWS.has(src?.kind) ? src.kind : 'other');
export function viewEvent(st, src) {
  const view = viewOf(src);
  const folder = view === 'folder' ? folderRole(st, src.acct, src.folder) : view === 'unified' ? roleOf(src.folder || 'inbox', '') : '';
  return { kind: 'view-changed', detail: folder ? { view, folder } : { view } };
}
// the list on the screen, read: how many it holds (a search says only how many it found)
export const listEvent = (src, total) => (viewOf(src) === 'search' ? { kind: 'search-finished', detail: { count: cap(total, 999999) } }
  : { kind: 'list-loaded', detail: { count: cap(total, 999999), view: viewOf(src) } });

// ---- how often the list is told (QA ws224, F4) ----
// "list-loaded" means: the view on the screen changed, or how many it holds changed. While lord-maild reads a big mailbox
// the count grows with every batch, every few seconds for many minutes, and each one was an event: three quarters of
// Hands' ring were Mail's. A new view is always told at once. The same view's new count is told at once only while
// there is room: one in LIST_QUIET_MS while an account syncs, LIST_BURST otherwise (a message arrived, one was moved).
// Past that the newest count is held and told once: when the sync ends, when the list has settled, or when there is room again.
//   listGate(memo, view, count, now, syncing) → 'tell' | 'hold' | 'same'      memo: {} kept by the list
//   listDue(memo, now, syncing)   → ms until the held count may be told (0: now), -1: nothing held
//   listFlush(memo, now, syncing, force) → the held count to tell now, or null (force: a sync just ended)
//   listForget(memo)              the event was not recorded (Hands is off): the next read tells it again
export const LIST_QUIET_MS = 60000;
export const LIST_BURST = 3;
// (QA ws226, F12) A list may go on growing with no account in the state "sync": lord-maild says "sync" for the whole
// mailbox's read, and goes on reading one big folder (the one the person opened, the rest of a long one) batch by batch
// after it said "idle"; a Microsoft account never says "sync". So a list is also "filling" by what it does: more than
// LIST_BURST changes in a row, each within LIST_SETTLE_MS of the one before. While it fills it is told as while an
// account syncs (one a minute), and the count it ends with is told once, when it has been still for LIST_SETTLE_MS
// (one place past the burst is kept for that, so the last word is the list's real count).
export const LIST_SETTLE_MS = 12000;
const room = (busy) => (busy ? 1 : LIST_BURST);
const recent = (memo, now) => (Array.isArray(memo.times) ? memo.times.filter((t) => now - t < LIST_QUIET_MS && t <= now) : []);
const still = (memo, now) => !(typeof memo.changed === 'number' && now - memo.changed < LIST_SETTLE_MS && now >= memo.changed);
const filling = (memo, now) => (memo.run | 0) > LIST_BURST && !still(memo, now);
export function listGate(memo, view, count, now, syncing) {
  if (memo.view !== view) { memo.view = view; memo.count = count; memo.times = [now]; memo.pending = null; memo.run = 0; delete memo.changed; return 'tell'; }
  if (memo.count === count && memo.pending == null) return 'same';
  if (memo.pending !== count) { memo.run = still(memo, now) ? 1 : (memo.run | 0) + 1; memo.changed = now; }
  if (memo.count === count) { memo.pending = null; return 'same'; }
  const times = recent(memo, now);
  memo.times = times;
  if (times.length >= room(syncing || filling(memo, now))) { memo.pending = count; return 'hold'; }
  times.push(now);
  memo.count = count;
  memo.pending = null;
  return 'tell';
}
// the held count may be told for having settled: not while an account syncs (its end tells it), one place past the burst
const settled = (memo, now, syncing, times) => !syncing && still(memo, now) && times.length < LIST_BURST + 1;
export function listDue(memo, now, syncing) {
  if (memo.pending == null) return -1;
  const times = recent(memo, now), n = room(syncing || filling(memo, now));
  if (times.length < n || settled(memo, now, syncing, times)) return 0;
  const byRoom = Math.max(0, times[times.length - n] + LIST_QUIET_MS - now);
  const bySettle = !syncing && times.length < LIST_BURST + 1 && typeof memo.changed === 'number' ? Math.max(0, memo.changed + LIST_SETTLE_MS - now) : Infinity;
  return Math.min(byRoom, bySettle);
}
export function listFlush(memo, now, syncing, force) {
  if (memo.pending == null) return null;
  const times = recent(memo, now);
  if (!force && times.length >= room(syncing || filling(memo, now)) && !settled(memo, now, syncing, times)) return null;
  const count = memo.pending;
  times.push(now);
  memo.times = times;
  memo.count = count;
  memo.pending = null;
  return count;
}
export function listForget(memo) { delete memo.view; delete memo.count; delete memo.times; delete memo.pending; delete memo.run; delete memo.changed; }
// an account is being read now (st.status: account id → lord-maild's last status)
export const syncingNow = (st) => Object.values((st && st.status) || {}).some((s) => s === 'sync');

// Main's sheets an agent may be told of. The account, password, sign-in and certificate sheets are the person's own
// (handsDeny): nothing is said of them, not even that one opened.
const SHEETS = { palette: 'palette', attachments: 'attachments', later: 'later', almaInbox: 'alma-inbox', almaPanel: 'alma-panel' };
export function sheetId(sheet) {
  if (!sheet) return '';
  if (typeof sheet === 'string') return SHEETS[sheet] || (sheet === 'setup' || sheet === 'accounts' ? '' : 'other');
  if (sheet.setup || sheet.accounts !== undefined || sheet.password || sheet.signin || sheet.cert) return '';
  if (sheet.link) return 'link';
  if (sheet.menu === 'labels') return 'labels';
  if (sheet.almaLabel) return 'alma-label';
  return 'other';
}

export const SETTINGS_PAGES = ['general', 'appearance', 'notifications', 'shortcuts', 'reading', 'composing', 'signatures', 'templates', 'spelling', 'sorting', 'labels', 'alma'];
export const settingsEvent = (page, personOnly) => (!personOnly && SETTINGS_PAGES.includes(page) ? { kind: 'settings-page', detail: { page } } : null);

export const composeMode = (draft) => (draft?.draftUid ? 'draft' : draft?.kind === 'forward' ? 'forward' : draft?.kind === 'reply' ? 'reply' : 'new');
