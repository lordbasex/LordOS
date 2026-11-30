// pre.js — goes before the theme bundle in tests/app_scene_headless.sh mail_icloud_scene (a test tool, never shipped;
// GitHub #241): keeps which text each node shows and where it hangs, and puts a made-up lord-maild behind lord.mail. The
// accounts file has a work mail account and an iCloud-style account split as Mail keeps it: its mail, and its calendars
// and contacts with two calendars chosen, one found later (new) and a Reminders list. A calendars-and-contacts account
// added in the scene "finds" its calendars a moment later, as lord-maild does after discovery. Nothing is sent anywhere,
// no password is typed and no real mail is read. The requests are kept in globalThis.__mailFake.reqs.
(function () {
  const texts = new Map(), parent = new Map(), opened = [];
  const wrap = (name, fn) => { const real = lord[name]; if (typeof real !== 'function') return; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  wrap('setText', (id, s) => texts.set(id, String(s)));
  wrap('appendChild', (p, c) => parent.set(c, p));
  wrap('insertBefore', (p, c) => parent.set(c, p));
  wrap('destroy', (id) => { texts.delete(id); parent.delete(id); });
  if (lord.apps && typeof lord.apps === 'object') {
    lord.apps.launchPackage = () => false;
    lord.apps.launchUri = (app, url) => { opened.push(`${app} ${url}`); return true; };
  }
  globalThis.__appScene = { texts, parent, opened };

  const K = (c) => c.repeat(16);
  let cfg = {
    accounts: [
      { id: 'w1', kind: 'mail', name: 'Work', email: 'ana@work.example', user: 'ana@work.example', color: '#0a84ff', folded: true,
        imap: { host: 'imap.work.example', port: 993 }, smtp: { host: 'smtp.work.example', port: 465 } },
      { id: 'ana-icloud-com', kind: 'mail', name: 'ana@icloud.com', email: 'ana@icloud.com', user: 'ana@icloud.com',
        imap: { host: 'imap.mail.me.com', port: 993, security: 'ssl' }, smtp: { host: 'smtp.mail.me.com', port: 587, security: 'starttls' } },
      // saved before #241 with the old name: Mail's migration turns it into "iCloud" and keeps { mode: 'pick' } as it is
      { id: 'ic', kind: 'dav', name: 'iCloud — Calendars & Contacts', user: 'ana@icloud.com', url: 'https://caldav.icloud.com/', carddav: 'https://contacts.icloud.com/',
        cal: true, card: true, calendars: { mode: 'pick', on: [K('1'), K('2')], known: [K('1'), K('2'), K('4')] } },
    ],
    notify: true,
  };
  // what each calendars account "has on the server"
  const SERVER = {
    ic: [['1', 'Home', '#34c759', 1, 0], ['2', 'Work', '#0a84ff', 1, 1], ['3', 'Family', '#ff2968', 1, 0], ['4', 'Reminders', '#ff9f0a', 0, 1]],
    fresh: [['a', 'Home', '#34c759', 1, 0], ['b', 'Work', '#0a84ff', 1, 1], ['c', 'Birthdays', '#8e8e93', 1, 0], ['d', 'Holidays', '#af52de', 1, 0], ['e', 'Tasks', '#ff9f0a', 0, 1]],
  };
  const found = new Set(['ic']);          // accounts whose calendars lord-maild has listed already
  const reqs = [], events = [], queue = [];
  globalThis.__mailFake = { reqs, cfg: () => cfg };
  const davOf = (id) => cfg.accounts.find((a) => a.id === id && a.kind === 'dav');
  const picked = (a, key, ev, td) => {
    const c = a.calendars;
    if (!c || c.mode !== 'pick') return true;
    if (!ev && td) return false;
    return (c.on || []).includes(key);
  };
  const colls = (all) => {
    const out = [];
    for (const a of cfg.accounts) {
      if (a.kind !== 'dav' || a.cal === false || !found.has(a.id)) continue;
      for (const [c, name, color, ev, td] of SERVER[a.id === 'ic' ? 'ic' : 'fresh']) {
        const key = K(c);
        const off = !picked(a, key, ev, td);
        if (off && !all) continue;
        out.push({ id: `${a.id}-${key}`, key, name, color, acct: a.id, acctName: a.name, acctUser: a.user, kind: 'dav', events: !!ev, todos: !!td, hidden: false, count: off ? 0 : 3, off, unsupported: !ev && !!td });
      }
    }
    return out;
  };
  const FOLDERS = [{ name: 'INBOX', display: 'INBOX', special: 'inbox', unread: 2 }, { name: 'Sent', display: 'Sent', special: 'sent' }, { name: 'Drafts', display: 'Drafts', special: 'drafts' }];
  const day0 = new Date(); day0.setHours(0, 0, 0, 0);
  const t0 = day0.getTime(), H = 3600000;
  const reply = (op, a) => {
    if (op === 'folders') return { accounts: cfg.accounts.filter((x) => x.kind === 'mail').map((x) => ({ id: x.id, name: x.name, status: 'idle', folders: FOLDERS })) };
    if (op === 'list') return { total: 0, messages: 0, version: 1, pinned: 0, cuts: (a.bounds || []).map(() => 0), items: [] };
    if (op === 'status') return { accounts: cfg.accounts.map((x) => ({ id: x.id, kind: x.kind, status: 'idle', error: '' })) };
    if (op === 'counts') return { unread: 2 };
    if (op === 'cal-list') return { cals: [...colls(!!a.all), { id: 'local-calendar', key: '', name: 'Personal', color: '#0a84ff', acct: '', acctName: '', kind: 'local', events: true, todos: false, hidden: false, count: 1, off: false, unsupported: false }] };
    if (op === 'book-list') return { books: cfg.accounts.filter((x) => x.kind === 'dav' && x.card !== false).map((x) => ({ id: `${x.id}-book`, key: K('9'), name: 'Card', color: '#8e8e93', acct: x.id, acctName: x.name, kind: 'dav', count: 2, off: false })) };
    if (op === 'ev-list') {
      const shown = new Set(colls(false).map((c) => c.id));
      return { events: [
        { uid: 'e1', cal: `ic-${K('1')}`, color: '#34c759', title: 'Dentist', start: t0 + 10 * H, end: t0 + 11 * H, allDay: false },
        { uid: 'e2', cal: `ic-${K('2')}`, color: '#0a84ff', title: 'Planning', start: t0 + 15 * H, end: t0 + 16 * H, allDay: false },
        { uid: 'e3', cal: `ic-${K('3')}`, color: '#ff2968', title: 'Family dinner (not synced)', start: t0 + 20 * H, end: t0 + 21 * H, allDay: false },
      ].filter((e) => shown.has(e.cal)) };
    }
    if (op === 'todo-list') return { todos: [] };
    if (op === 'contact-list') return { contacts: [] };
    return { ok: true };
  };
  let nextId = 1;
  lord.mail = {
    available: () => true, start: () => true, appMode: false,
    request: (json) => { const a = JSON.parse(json); const id = nextId++; reqs.push(a); const r = reply(a.op, a); queue.push(r && r.error ? { id, type: 'err', data: r } : { id, type: 'ok', data: r }); return id; },
    poll: () => [...queue.splice(0), ...events.splice(0).map((data) => ({ type: 'evt', data }))],
    config: () => JSON.stringify(cfg),
    saveConfig: (s) => {
      const before = new Set(cfg.accounts.map((x) => x.id));
      cfg = JSON.parse(s);
      for (const x of cfg.accounts) {
        if (before.has(x.id)) continue;
        // a new account: connecting, then (calendars) found a moment later
        events.push({ ev: 'status', acct: x.id, status: 'sync', error: '' });
        setTimeout(() => { if (x.kind === 'dav') found.add(x.id); events.push({ ev: 'status', acct: x.id, status: 'idle', error: '' }, { ev: 'pim-changed', what: 'all' }); }, 1500);
      }
      events.push({ ev: 'pim-changed', what: 'colls' });
    },
    cacheDir: () => '/nonexistent', allowImages: () => true, bind: () => true, release: () => true,
  };
  for (const x of cfg.accounts) events.push({ ev: 'status', acct: x.id, status: 'idle', error: '' });
})();
