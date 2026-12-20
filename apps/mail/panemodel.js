// panemodel.js — Mail's folder pane, the pure part (server/tests/mail_pane_model_test.mjs; Mail roadmap stage 1, docs/MAIL.md
// "The window"): Favorites, the "All accounts" folders over every account in the active profile, then each account under
// its label and color dot, and the rail at the bottom. No imports: tested with node.
//
//   favoriteRows()                     the fixed favorites: Unread and Flagged over the profile's accounts
//   unifiedRows(folders, scope, opts)  Inbox, Sent, Drafts (and Scheduled once Stage 2 brings it: opts.scheduled)
//                                      with their counts; a role no account in scope has is left out, Inbox always shows
//   paneAccounts(folders, scope)       the accounts the pane lists, in the server's order
//   sameSrc(a, b)                      do two list sources name the same list?
//   orphanSettings(windows)            the Settings windows to close now that no main window is left (GitHub #482)
//   RAIL                               the rail's views, in order

export const RAIL = ['mail', 'calendar', 'contacts', 'tasks'];

const inScope = (id, scope) => !scope || scope.includes(String(id));

export const paneAccounts = (folders, scope) => (Array.isArray(folders) ? folders : []).filter((a) => a && inScope(a.id, scope));

const special = (a, role) => (a.folders || []).find((f) => f && f.special === role && !f.noselect);

export function favoriteRows() {
  return [
    { key: 'fav:unread', label: 'mail.unread', icon: 'unread', src: { kind: 'unified', filter: 'unread' } },
    { key: 'fav:flagged', label: 'mail.flagged', icon: 'flagged', src: { kind: 'unified', filter: 'flagged' } },
  ];
}

const UNIFIED = [
  { role: 'inbox', label: 'mail.folder.inbox', count: (f) => f.unread || 0, always: true },
  { role: 'sent', label: 'mail.folder.sent', count: () => 0 },
  { role: 'drafts', label: 'mail.folder.drafts', count: (f) => f.total || 0 },
];

export function unifiedRows(folders, scope, opts = {}) {
  const accts = paneAccounts(folders, scope);
  const out = [];
  for (const u of UNIFIED) {
    const hits = accts.map((a) => special(a, u.role)).filter(Boolean);
    if (!hits.length && !u.always) continue;
    out.push({ key: `all:${u.role}`, label: u.label, icon: u.role, count: hits.reduce((n, f) => n + u.count(f), 0),
      src: { kind: 'unified', folder: u.role } });
  }
  // the Scheduled folder is Stage 2's (Schedule send); its row comes with it
  if (opts.scheduled) out.push({ key: 'all:scheduled', label: 'mail.folder.scheduled', icon: 'scheduled', count: opts.scheduled.count || 0, src: { kind: 'scheduled' } });
  return out;
}

const norm = (s) => (s ? { kind: s.kind, folder: s.kind === 'unified' ? s.folder || 'inbox' : s.folder || '', acct: s.acct || '', filter: s.filter || '', label: s.label || 0, q: s.q || '' } : null);

export function sameSrc(a, b) {
  const x = norm(a), y = norm(b);
  if (!x || !y) return x === y;
  return x.kind === y.kind && x.folder === y.folder && x.acct === y.acct && x.filter === y.filter && x.label === y.label && x.q === y.q;
}

// (GitHub #482) Mail's Settings window belongs to the main window: closing the last main window closes it too. windows:
// the window list (sdk wm: { id, app, args }); a Settings window has args.settings, a compose window args.compose. While a
// main Mail window is open nothing goes; compose windows always stay (a draft, its own question before closing).
export function orphanSettings(windows) {
  const mail = (Array.isArray(windows) ? windows : []).filter((w) => w && w.app === 'mail');
  const kind = (w) => (w.args && w.args.settings ? 'settings' : w.args && w.args.compose ? 'compose' : 'main');
  if (mail.some((w) => kind(w) === 'main')) return [];
  return mail.filter((w) => kind(w) === 'settings').map((w) => w.id);
}
