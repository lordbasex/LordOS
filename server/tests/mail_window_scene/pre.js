// pre.js — goes before the theme bundle in tests/app_scene_headless.sh mail_window_scene (a test tool, never shipped; Mail
// roadmap stage 1), and is imported by tests/mail_window_scene.mjs over the node stub: keeps which text each node shows
// and where it hangs (so a driver can find and click them), and puts a made-up lord-maild behind lord.mail: two accounts
// (Work and Personal, each with its color), folders, a list of made-up messages (some bulk mail, some pinned, flagged,
// important) served the way lord-maild serves it (Focused / Other, unified folders, a profile's accounts, pinned first,
// the date sections' counts), a message to open, and today's and tomorrow's events and to-dos. Nothing is sent anywhere
// and no real mail is read. globalThis.MAIL_FAKE_COUNT (before this file) asks for that many messages (10,000: the long
// list). The requests are kept in globalThis.__mailFake.reqs.
// Its newest message is a minute old and an event of today is still to come: near midnight neither is of today (the suite failed so in the first minute after 00:00).
// A run that begins then has its clock at noon
(function () {
  const Real = Date, d = new Real(), minute = d.getHours() * 60 + d.getMinutes();
  if (minute >= 15 && minute < 1425) return;
  const by = (12 * 60 - minute) * 60000;
  globalThis.Date = class extends Real { constructor(...a) { if (a.length) super(...a); else super(Real.now() + by); } static now() { return Real.now() + by; } };
}());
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

  const N = globalThis.MAIL_FAKE_COUNT || 46;
  const now = Date.now(), H = 3600000, D = 24 * H;
  const today0 = new Date(); today0.setHours(0, 0, 0, 0);
  const t0 = today0.getTime();
  let cfg = {
    accounts: [
      { id: 'w1', kind: 'mail', name: 'Work', email: 'ana@work.example', user: 'ana@work.example', fullName: 'Ana Pérez', color: '#0a84ff',
        imap: { host: 'imap.work.example', port: 143, security: 'starttls' }, smtp: { host: 'smtp.work.example', port: 465, security: 'ssl' }, signature: 'Ana Pérez · Work' },
      { id: 'h1', kind: 'mail', name: 'Personal', email: 'ana@home.example', user: 'ana@home.example', color: '#ff9f0a',
        imap: { host: 'imap.home.example', port: 993 }, smtp: { host: 'smtp.home.example', port: 465 } },
    ],
    profiles: [{ id: 'p1', name: 'Work', accts: ['w1'], notify: true }],
    notify: true, trustedSenders: ['news@shop.example'],
  };
  const FOLDERS = {
    w1: [{ name: 'INBOX', display: 'INBOX', special: 'inbox' }, { name: 'Sent', display: 'Sent', special: 'sent' }, { name: 'Drafts', display: 'Drafts', special: 'drafts' },
      { name: 'Archive', display: 'Archive', special: 'archive' }, { name: 'Junk', display: 'Junk', special: 'junk' }, { name: 'Trash', display: 'Trash', special: 'trash' },
      { name: 'Projects', display: 'Projects', special: '', delim: '/' }],
    h1: [{ name: 'INBOX', display: 'INBOX', special: 'inbox' }, { name: 'Sent', display: 'Sent', special: 'sent' }, { name: 'Drafts', display: 'Drafts', special: 'drafts' }],
  };
  const PEOPLE = [['Nimbus Networks', 'team@nimbus.example', 0], ['Garnet Payments', 'receipts@garnet.example', 1], ['Olga Ruiz', 'olga@friends.example', 0],
    ['Shop Weekly', 'news@shop.example', 1], ['Build Robot', 'ci@builds.example', 1], ['Marcos Díaz', 'marcos@work.example', 0], ['City Library', 'loans@library.example', 0]];
  const SUBJ = ['Migration proposal', 'Your subscription was paid', 'Dinner on Friday?', 'This week’s offers', 'Build #812 passed', 'Budget review', 'Your loan is due soon'];
  const msgs = [];
  for (let i = 0; i < N; i++) {
    const [name, email, bulk] = PEOPLE[i % PEOPLE.length];
    // spread over today, yesterday, this week, this month and before
    const age = i < 4 ? i * H : i < 8 ? D + (i - 4) * 2 * H : i < 14 ? 2 * D + (i - 8) * 5 * H : i < 20 ? 8 * D + (i - 14) * D : 40 * D + (i - 20) * 7 * H;
    msgs.push({ acct: i % 3 === 2 ? 'h1' : 'w1', folder: 'INBOX', uid: 1000 + i, date: Math.min(now - 60000, t0 + 11 * H) - age, from: name, email, to: 'ana@work.example',
      subject: `${SUBJ[i % SUBJ.length]}${i >= SUBJ.length ? ` (${i})` : ''}`, preview: 'Hello Ana, here is what we talked about. The details are attached; tell me what you think before Friday.',
      seen: i % 4 !== 0, flagged: i === 2 || i === 9, answered: i === 5, forwarded: false, draft: false, labels: i === 1 ? [4] : i === 6 ? [1, 5] : [], att: i % 5 === 0,
      pinned: i === 7, bulk: !!bulk, ...(i === 0 ? { prio: 1 } : i === 4 ? { prio: 5 } : {}) });
  }
  const sentTo = new Set(['olga@friends.example', 'team@nimbus.example']);
  const reqs = [];
  // (drafts never lose text) the recovery copies lord-maild keeps, and switches to make a save fail
  const recovery = new Map();
  const fail = { draft: '', recovery: false };
  // (Settings → Security) the person's keys as lord-vault lists them (public parts) and the contacts' public keys
  const cryptoKeys = [];
  const pubKeys = [];
  globalThis.__mailFake = { reqs, msgs, cfg: () => cfg, outbox: () => outbox, recovery, fail, cryptoKeys, pubKeys };
  const view = (a) => {
    let list = msgs.filter((m) => !m.leaving);         // on their way out: in no list, as lord-maild's F_LEAVING
    const f = String(a.folder || '');
    if (f.startsWith('*')) { const sp = f.slice(1); list = sp === 'inbox' ? list.filter((m) => m.folder === 'INBOX') : []; if (Array.isArray(a.accts)) list = list.filter((m) => a.accts.includes(m.acct)); }
    else list = list.filter((m) => m.acct === a.acct && m.folder === f);
    const known = (m) => sentTo.has(m.email) || msgs.some((x) => x.answered && x.email === m.email);
    if (a.filter === 'unread') list = list.filter((m) => !m.seen);
    if (a.filter === 'flagged') list = list.filter((m) => m.flagged);
    if (a.filter === 'focused') list = list.filter((m) => m.pinned || !m.bulk || known(m));
    if (a.filter === 'other') list = list.filter((m) => !m.pinned && m.bulk && !known(m));
    if (a.label) list = list.filter((m) => m.labels.includes(a.label));
    list = [...list].sort((x, y) => (y.pinned - x.pinned) || y.date - x.date);
    const pinned = list.filter((m) => m.pinned).length;
    const cuts = Array.isArray(a.bounds) ? a.bounds.map((ms) => list.slice(pinned).filter((m) => m.date >= ms).length) : undefined;
    return { list, pinned, cuts };
  };
  const cal = [{ id: 'c1', name: 'Work', color: '#0a84ff', events: true, todos: false }, { id: 'r1', name: 'Tasks', color: '#30d158', todos: true, events: false }];
  const reply = (op, a) => {
    if (op === 'folders') return { accounts: cfg.accounts.filter((x) => x.kind === 'mail').map((x) => ({ id: x.id, name: x.name, status: 'idle',
      folders: FOLDERS[x.id].map((f) => ({ ...f, unread: f.special === 'inbox' ? msgs.filter((m) => m.acct === x.id && !m.seen).length : 0, total: f.special === 'drafts' ? 1 : 10 })) })) };
    if (op === 'list') {
      const v = view(a);
      const off = a.offset || 0, cnt = a.count || 60;
      return { total: v.list.length, messages: v.list.length, version: 1, pinned: v.pinned, ...(v.cuts ? { cuts: v.cuts } : {}), items: v.list.slice(off, off + cnt).map((m) => ({ ...m, n: 1, unreadN: m.seen ? 0 : 1, anyFlag: m.flagged, tk: '0' })) };
    }
    if (op === 'search') { const q = String(a.q || '').toLowerCase(); const list = msgs.filter((m) => `${m.subject} ${m.from}`.toLowerCase().includes(q)).sort((x, y) => y.date - x.date); return { total: list.length, items: list }; }
    if (op === 'open') {
      const m = msgs.find((x) => x.acct === a.acct && x.uid === a.uid) || msgs[0];
      return { ...m, from: [{ name: m.from, email: m.email }], to: [{ name: 'Ana', email: 'ana@work.example' }], cc: [], text: `Hello Ana,\n\nI'm sending the plan with the timing of each step. If it suits you, we can go over it tomorrow between 10 and 12.\n\nRegards,\n${m.from}`, atts: [] };
    }
    if (op === 'cal-list') return { cals: cal };
    if (op === 'ev-list') return { events: [
      { uid: 'e1', cal: 'c1', color: '#0a84ff', title: 'Meeting with Nimbus', start: t0 + 19 * H, end: t0 + 19.75 * H, allDay: false, loc: 'Video call' },
      { uid: 'e2', cal: 'c1', color: '#ff9f0a', title: 'Olga’s birthday', start: t0, end: t0 + D, allDay: true, sdate: ymd(today0), edate: ymd(new Date(t0 + D + 2 * H)) },
      { uid: 'e3', cal: 'c1', color: '#0a84ff', title: 'Budget review', start: t0 + D + 11 * H, end: t0 + D + 12 * H, allDay: false } ] };
    if (op === 'todo-list') return { todos: [{ uid: 't1', list: 'r1', color: '#30d158', title: 'Pay the power bill', due: t0 + D + 9 * H, dueAllDay: false, done: false, prio: 0 },
      { uid: 't2', list: 'r1', color: '#30d158', title: 'Send the signed form', due: t0 + 15 * H, dueAllDay: false, done: false, prio: 1 }] };
    if (op === 'flag') {
      // changed at once, as lord-maild's cache; a refusal (fail.refuse, or a held answer released with ok false) puts
      // every message's marks back
      const before = [];
      for (const u of a.uids || []) { const m = msgs.find((x) => x.acct === a.acct && x.uid === u); if (!m) continue;
        before.push([m, m.seen, m.flagged, m.pinned]);
        for (const k of a.add || []) { if (k === 'seen') m.seen = true; if (k === 'flagged') m.flagged = true; if (k === 'pinned') m.pinned = true; }
        for (const k of a.remove || []) { if (k === 'seen') m.seen = false; if (k === 'flagged') m.flagged = false; if (k === 'pinned') m.pinned = false; } }
      const finish = (ok) => {
        if (ok) return { ok: true };
        for (const [m, seen, flagged, pinned] of before) { m.seen = seen; m.flagged = flagged; m.pinned = pinned; }
        events.push({ ev: 'changed', acct: a.acct, folder: a.folder });
        return { error: 'server', detail: fail.refusalText || 'NO [CANNOT] The mailbox is read-only' };
      };
      if ((fail.hold || []).includes(op)) return { held: finish };
      return finish(!(fail.refuse || []).includes(op));
    }
    // a move or a delete as lord-maild does it: the messages leave every list when the request is taken and the server
    // is told after. fail.hold lists the operations whose answer waits (as behind a long sync) until
    // __mailFake.release(ok) sends it: ok false is the server's refusal, and the messages come back.
    if (op === 'delete' || op === 'move') {
      const gone = msgs.filter((m) => m.acct === a.acct && m.folder === a.folder && (a.uids || []).includes(m.uid));
      for (const m of gone) m.leaving = true;
      events.push({ ev: 'changed', acct: a.acct, folder: a.folder });
      const finish = (ok) => {
        for (const m of gone) { delete m.leaving; if (ok) { if (op === 'move') m.folder = a.to; else msgs.splice(msgs.indexOf(m), 1); } }
        events.push({ ev: 'changed', acct: a.acct, folder: a.folder });
        return ok ? { ok: true } : { error: fail.refusal || 'server', detail: fail.refusalText || 'NO [CANNOT] The mailbox is read-only' };
      };
      if ((fail.hold || []).includes(op)) return { held: finish };
      return finish(!(fail.refuse || []).includes(op));
    }
    // Mail stage 2: the outbox (Undo send, schedule send), follow-ups, time zones, pictures
    if (op === 'draft') return fail.draft ? { error: fail.draft, message: fail.draft } : { ok: true, uid: 500 + reqs.length };
    if (op === 'recovery-put') { if (fail.recovery) return { error: 'store' }; recovery.set(a.slot, JSON.parse(JSON.stringify(a.data))); return { ok: true }; }
    if (op === 'recovery-del') { recovery.delete(a.slot); return { ok: true }; }
    if (op === 'recovery-list') return { items: [...recovery].map(([slot, data]) => ({ slot, data })) };
    if (op === 'send') {
      const msgid = `<fake${reqs.length}@work.example>`;
      if (a.hold || (a.sendAt && a.sendAt > Date.now() + 20000)) {
        const id = outbox.length ? Math.max(...outbox.map((x) => x.id)) + 1 : 0;
        outbox.push({ id, acct: a.acct, sendAt: a.sendAt || Date.now(), subject: a.subject || '', to: (a.to || []).map((x) => x.email), cc: [], msgid, size: 1000, atts: 0, editable: !!a.src, hold: !!a.hold, src: a.src });
        events.push({ ev: 'outbox-changed' });
        return { ok: true, scheduled: true, msgid, id };
      }
      return { ok: true, msgid };
    }
    if (op === 'outbox') return { items: outbox.map(({ src, ...x }) => x).sort((x, y) => x.sendAt - y.sendAt) };
    if (op === 'outbox-cancel') { const i = outbox.findIndex((x) => x.id === a.id); if (i < 0) return { error: 'not-found' }; outbox.splice(i, 1); events.push({ ev: 'outbox-changed' }); return { ok: true }; }
    if (op === 'outbox-send-now') { const i = outbox.findIndex((x) => x.id === a.id); if (i >= 0) outbox.splice(i, 1); events.push({ ev: 'outbox-changed' }); return { ok: true }; }
    if (op === 'outbox-reschedule') { const x = outbox.find((y) => y.id === a.id); if (x) x.sendAt = a.sendAt; events.push({ ev: 'outbox-changed' }); return { ok: true }; }
    if (op === 'outbox-open') { const x = outbox.find((y) => y.id === a.id); return x ? { src: x.src || null, env: { subject: x.subject, to: x.to.map((email) => ({ email })), cc: [], bcc: [] }, atts: [] } : { error: 'not-found' }; }
    // the recipients' public keys: fail.knows lists the addresses that have one; fail.lookup, fail.keys: what fails, and how
    if (op === 'crypto-lookup') return fail.lookup ? { error: fail.lookup } : { has: (a.emails || []).map((e) => ((fail.knows || []).includes(e) ? '1' : '0')).join('') };
    if (op === 'crypto-keys') { const w = () => (fail.keys ? { error: fail.keys } : { keys: [...cryptoKeys] }); return (fail.hold || []).includes(op) ? { held: w } : w(); }
    if (op === 'crypto-create') {
      const acc = cfg.accounts.find((x) => x.id === a.acct);
      const n = cryptoKeys.length + 1;
      cryptoKeys.push({ eid: `e${n}`, kind: 'pgp', id: String(n).repeat(40).slice(0, 40), email: acc.email, created: 1900000000 + n, expires: 1963072000, revoked: false, trash: false,
        pub: '-----BEGIN PGP PUBLIC KEY BLOCK-----\n\nmQ==\n-----END PGP PUBLIC KEY BLOCK-----\n' });
      return { ok: true };
    }
    if (op === 'key-list') return { keys: [...pubKeys] };
    if (op === 'key-remove') { const i = pubKeys.findIndex((k) => k.id === a.id); if (i >= 0) pubKeys.splice(i, 1); return { ok: true }; }
    if (op === 'followups') return { items: follow };
    // (stage 6) the lists never opened, and a rule's test
    // (#449) the same list in both accounts, each while its Inbox still has some. fail.unread: lord-maild hasn't read the Inbox again yet
    if (op === 'unsub-suggest') return { items: fail.unread ? [] : cfg.accounts.filter((x) => x.kind === 'mail').flatMap((x) => {
      const m = msgs.filter((y) => y.acct === x.id && y.folder === 'INBOX' && y.email === 'news@shop.example' && !y.leaving);
      return m.length ? [{ email: 'news@shop.example', name: 'Shop News', acct: x.id, folder: 'INBOX', uid: m[0].uid, count: m.length }] : [];
    }) };
    if (op === 'disk-use') return fail.disk ? { error: 'busy' } : { accounts: [
      { id: 'w1', bytes: 52428800, att: 3145728, folders: [{ name: 'INBOX', display: 'INBOX', special: 'inbox', n: 30, bytes: 10485760 }, { name: 'Projects', display: 'Projects', special: '', n: 1234, bytes: 38797312 }] },
      { id: 'h1', bytes: 2097152, att: 0, folders: [{ name: 'INBOX', display: 'INBOX', special: 'inbox', n: 15, bytes: 2088960 }] }] };
    if (op === 'rules-test') return { items: [], count: 0, days: 30 };
    if (op === 'tz-zones') return { zones: ['America/Argentina/Buenos_Aires', 'Europe/Madrid', 'Asia/Tokyo'], local: 'America/Argentina/Buenos_Aires' };
    if (op === 'tz') { const w = a.wall; const utc = new Date(w.y, w.mo - 1, w.d, w.h, w.mi).getTime(); return { utc, offset: -new Date(utc).getTimezoneOffset() * 60, zone: a.zone || 'America/Argentina/Buenos_Aires' }; }
    if (op === 'image-file' || op === 'sig-image') return { image: 0, w: 160, h: 60 };
    if (op === 'sig-image-put') return { id: '0123456789abcdef.png', w: 160, h: 60 };
    return { ok: true };
  };
  const outbox = globalThis.MAIL_FAKE_OUTBOX || [];
  const follow = globalThis.MAIL_FAKE_FOLLOW || [];
  const events = [];
  globalThis.__mailFake.events = events;       // a scene says what lord-maild would ("changed", "status")
  function ymd(d) { const p = (n) => String(n).padStart(2, '0'); return `${d.getFullYear()}-${p(d.getMonth() + 1)}-${p(d.getDate())}`; }
  let nextId = 1;
  const queue = [];
  // the answers that wait (fail.hold): release(ok) sends the oldest one
  const held = [];
  globalThis.__mailFake.held = held;
  globalThis.__mailFake.idle = () => !queue.length && !events.length;     // nothing ready that Mail hasn't taken (mail_flush.mjs)
  globalThis.__mailFake.release = (ok = true) => { const f = held.shift(); if (f) f(ok); return !!f; };
  lord.mail = {
    available: () => true, start: () => true, appMode: false,
    request: (json) => {
      const a = JSON.parse(json); const id = nextId++; reqs.push(a); const r = reply(a.op, a);
      const answer = (x) => queue.push(x && x.error ? { id, type: 'err', data: x } : { id, type: 'ok', data: x });
      if (r && r.held) held.push((ok) => answer(r.held(ok))); else answer(r);
      return id;
    },
    poll: () => [...queue.splice(0), ...events.splice(0).map((data) => ({ type: 'evt', data }))],
    config: () => JSON.stringify(cfg),
    saveConfig: (s) => { cfg = JSON.parse(s); },
    cacheDir: () => '/nonexistent', allowImages: () => true, bind: () => true, release: () => true,
  };
})();
