// pre.js — goes before the theme bundle in tests/app_scene_headless.sh mail_lumo_scene (a test tool, never shipped; Mail
// roadmap stage 4): mail_window_scene's made-up lord-maild (two accounts, folders, made-up messages, events) and a made-up
// Lumo behind lord.writing: each of writing.c's actions answers a fixed text, streamed in pieces, so the screenshots show
// Summarize, Suggested replies, a translated mail and the command panel without a model. Nothing is sent anywhere and no
// real mail is read; the requests are kept in globalThis.__mailFake.reqs and the Lumo jobs in globalThis.__lumoJobs.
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
        imap: { host: 'imap.work.example', port: 993 }, smtp: { host: 'smtp.work.example', port: 465 }, signature: 'Ana Pérez · Work' },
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
  globalThis.__mailFake = { reqs, msgs, cfg: () => cfg, outbox: () => outbox };
  const view = (a) => {
    let list = msgs;
    const f = String(a.folder || '');
    if (f.startsWith('*')) { const sp = f.slice(1); list = sp === 'inbox' ? list : []; if (Array.isArray(a.accts)) list = list.filter((m) => a.accts.includes(m.acct)); }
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
      for (const u of a.uids || []) { const m = msgs.find((x) => x.acct === a.acct && x.uid === u); if (!m) continue;
        for (const k of a.add || []) { if (k === 'seen') m.seen = true; if (k === 'flagged') m.flagged = true; if (k === 'pinned') m.pinned = true; }
        for (const k of a.remove || []) { if (k === 'seen') m.seen = false; if (k === 'flagged') m.flagged = false; if (k === 'pinned') m.pinned = false; } }
      return { ok: true };
    }
    // Mail stage 2: the outbox (Undo send, schedule send), follow-ups, time zones, pictures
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
    if (op === 'followups') return { items: follow };
    if (op === 'tz-zones') return { zones: ['America/Argentina/Buenos_Aires', 'Europe/Madrid', 'Asia/Tokyo'], local: 'America/Argentina/Buenos_Aires' };
    if (op === 'tz') { const w = a.wall; const utc = new Date(w.y, w.mo - 1, w.d, w.h, w.mi).getTime(); return { utc, offset: -new Date(utc).getTimezoneOffset() * 60, zone: a.zone || 'America/Argentina/Buenos_Aires' }; }
    if (op === 'image-file' || op === 'sig-image') return { image: 0, w: 160, h: 60 };
    if (op === 'sig-image-put') return { id: '0123456789abcdef.png', w: 160, h: 60 };
    return { ok: true };
  };
  const outbox = globalThis.MAIL_FAKE_OUTBOX || [];
  const follow = globalThis.MAIL_FAKE_FOLLOW || [];
  const events = [];
  function ymd(d) { const p = (n) => String(n).padStart(2, '0'); return `${d.getFullYear()}-${p(d.getMonth() + 1)}-${p(d.getDate())}`; }
  let nextId = 1;
  const queue = [];
  lord.mail = {
    available: () => true, start: () => true, appMode: false,
    request: (json) => { const a = JSON.parse(json); const id = nextId++; reqs.push(a); const r = reply(a.op, a); queue.push(r && r.error ? { id, type: 'err', data: r } : { id, type: 'ok', data: r }); return id; },
    poll: () => [...queue.splice(0), ...events.splice(0).map((data) => ({ type: 'evt', data }))],
    config: () => JSON.stringify(cfg),
    saveConfig: (s) => { cfg = JSON.parse(s); },
    cacheDir: () => '/nonexistent', allowImages: () => true, bind: () => true, release: () => true,
  };
})();
(function () {
  const ANSWER = {
    summary: '- Nimbus sends the migration plan with the timing of each step.\n- They propose going over it tomorrow between 10 and 12.\n- Nothing is asked of you before then.',
    inbox: '- Nimbus Networks: the migration plan, to review tomorrow at 10.\n- Garnet Payments: your subscription was paid.\n- Olga Ruiz asks about dinner on Friday.',
    replies: '- Thanks! Tomorrow at 10 works for me.\n- Could we make it Thursday instead?\n- Sorry, I can’t this week.',
    answer: 'Hi,\n\nYes, tomorrow between 10 and 12 works for me: [...] would be the best time.\n\nThanks.',
    translate: 'Hola Ana:\n\nTe envío el plan con los tiempos de cada paso. Si te parece bien, lo repasamos mañana entre las 10 y las 12.\n\nSaludos.',
    ask: 'The migration plan arrived today from Nimbus Networks; they propose going over it tomorrow between 10 and 12. [1]',
  };
  const jobs = new Map();
  let jn = 0;
  globalThis.__lumoJobs = [];
  lord.writing = {
    start: (model, action, target, text) => { const id = ++jn; const all = ANSWER[action] || text; jobs.set(id, { i: 0, all }); globalThis.__lumoJobs.push({ action, target, text }); return id; },
    peek: (id) => { const j = jobs.get(id); if (!j || j.i >= 3) return null; j.i++; return { state: 'writing', text: j.all.slice(0, Math.ceil(j.all.length * j.i / 3)) }; },
    take: (id) => { const j = jobs.get(id); if (!j || j.i < 3) return null; jobs.delete(id); return { ok: true, content: j.all, truncated: false }; },
    cancel: () => true,
  };
  if (lord.sentinela) { lord.sentinela.available = () => true; lord.sentinela.models = () => [{ id: 'qwen3-4b', bytes: 2500000000 }]; }
})();
