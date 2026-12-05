// mail_hands_events_test.mjs — apps/mail/handseventsmodel.js: what Mail tells Hands' events bus. Every event is a closed
// kind with numbers and closed words; an address, a subject, a folder's own name or a server's text never gets in.
// Each event is also checked against lord-server's own table (build/handsapp-test --table), when it was built.
// Prints "FAIL …"; exits 1 on a failure.
import * as M from '../../apps/mail/handseventsmodel.js';
import { eventDetail } from '../../sdk/handseventmodel.js';
import { execFileSync } from 'node:child_process';
import { existsSync, readFileSync } from 'node:fs';
let pass = 0, fail = 0;
const ok = (c, m) => { if (c) pass++; else { fail++; console.log(`FAIL ${m}`); } };
const eq = (a, b, m) => ok(JSON.stringify(a) === JSON.stringify(b), `${m}: ${JSON.stringify(a)} != ${JSON.stringify(b)}`);

const accounts = [
  { id: 'a1', email: 'ana@example.com', folders: [{ name: 'INBOX', special: 'inbox' }, { name: 'Papelera', special: 'trash' }, { name: 'Facturas 2026', special: '' }, { name: 'Archivo', special: 'archive' }] },
  { id: 'b2', email: 'bob@example.org', folders: [{ name: 'INBOX', special: '' }, { name: 'Junk', special: 'junk' }] },
];
const st = { order: accounts.map((a) => a.id), roles: M.foldersState(accounts), status: {} };
const all = [];                                    // every event made here, checked at the end
const R = (r) => { const e = M.requestEvents(st, r); all.push(...e); return e; };
const E = (ev) => { const e = M.mailEvents(st, ev); all.push(...e); return e; };

eq(M.roleOf('trash', 'Papelera'), 'trash', 'a role from special');
eq(M.roleOf('', 'inbox'), 'inbox', 'INBOX by its name');
eq(M.roleOf('', 'Facturas 2026'), 'other', 'a folder of the person\'s is "other", never its name');
eq(M.roleOf('weird', 'x'), 'other', 'an unknown special');
eq(st.roles.b2.INBOX, 'inbox', 'folders state');
eq(M.whyOf('offline'), 'offline', 'a known failure');
eq(M.whyOf('550 5.7.1 <ana@example.com> rejected'), 'error', 'a server\'s text is never a word');

// requests
eq(R({ op: 'move', args: { acct: 'a1', folder: 'INBOX', uids: [1, 2, 3], to: 'Papelera' }, ok: true, data: {} }), [{ kind: 'messages-moved', detail: { count: 3, to: 'trash' } }], 'moved to the trash');
eq(R({ op: 'move', args: { acct: 'a1', folder: 'INBOX', uids: [1], to: 'Facturas 2026' }, ok: true, data: {} }), [{ kind: 'messages-moved', detail: { count: 1, to: 'other' } }], 'moved to a folder of the person\'s');
eq(R({ op: 'move', args: { acct: 'a1', uids: [1], to: 'x' }, ok: false, code: 'offline' }), [{ kind: 'change-failed', detail: { op: 'move', why: 'offline' } }], 'a move refused');
eq(R({ op: 'delete', args: { acct: 'a1', uids: [4, 5] }, ok: true }), [{ kind: 'messages-deleted', detail: { count: 2 } }], 'deleted');
eq(R({ op: 'flag', args: { uids: [1], add: ['seen'] }, ok: true }), [{ kind: 'messages-marked', detail: { count: 1, as: 'read' } }], 'read');
eq(R({ op: 'flag', args: { uids: [1, 2], remove: ['seen'] }, ok: true })[0].detail.as, 'unread', 'unread');
eq(R({ op: 'flag', args: { uids: [1], add: ['flagged'] }, ok: true })[0].detail.as, 'flagged', 'flagged');
eq(R({ op: 'flag', args: { uids: [1], add: ['label3'] }, ok: true })[0].detail.as, 'labeled', 'a label: that one was put, not which');
eq(R({ op: 'flag', args: { uids: [1], remove: ['label3'] }, ok: true })[0].detail.as, 'unlabeled', 'a label taken off');
eq(R({ op: 'flag', args: { uids: [1] }, ok: false, code: 'weird text' }), [{ kind: 'change-failed', detail: { op: 'mark', why: 'error' } }], 'a mark refused');
eq(R({ op: 'draft', args: { subject: 'Secret plan', to: [{ email: 'ana@example.com' }] }, ok: true, data: { uid: 9 } }), [{ kind: 'draft-saved' }], 'a draft saved: nothing of it');
eq(R({ op: 'draft', args: {}, ok: false, code: 'offline' }), [{ kind: 'draft-failed', detail: { why: 'offline' } }], 'a draft not saved');
eq(R({ op: 'send', args: { subject: 'Secret plan' }, ok: true, data: {} }), [{ kind: 'send-accepted' }], 'a send accepted');
eq(R({ op: 'send', args: { sendAt: Date.now() + 86400000 }, ok: true, data: { scheduled: true, id: 4 } }), [{ kind: 'send-scheduled' }], 'a send scheduled');
const held = R({ op: 'send', args: { hold: true, sendAt: Date.now() + 10000 }, ok: true, data: { scheduled: true, id: 5 } });
ok(held[0].kind === 'send-held' && held[0].detail.seconds >= 9 && held[0].detail.seconds <= 10, 'a send held for Undo');
eq(R({ op: 'send', args: {}, ok: false, code: 'auth' }), [{ kind: 'send-failed', detail: { why: 'auth' } }], 'a send refused');
eq(R({ op: 'outbox-cancel', args: { id: 5 }, ok: true }), [{ kind: 'send-undone' }], 'Undo');
eq(R({ op: 'sync', args: {}, ok: true }), [{ kind: 'sync-requested' }], 'a sync asked');
eq(R({ op: 'open', ok: true, data: { subject: 'Hi', from: [{ email: 'ana@example.com' }], attachments: [{}, {}], safety: { level: 'caution', reasons: ['brand'] } } }),
  [{ kind: 'message-opened', detail: { attachments: 2, safety: 'caution' } }], 'a message opened: how many attachments, the warning\'s level');
eq(R({ op: 'open', ok: true, data: { safety: { level: 'made-up' } } }), [{ kind: 'message-opened', detail: { attachments: 0 } }], 'an unknown level is left out');
for (const op of ['list', 'search', 'folders', 'thread', 'attachment', 'key-list', 'crypto-create', 'rules-run', 'unknown']) eq(R({ op, args: { q: 'secret' }, ok: true, data: {} }), [], `nothing for ${op}`);
eq(M.requestEvents(st, null), [], 'no request');

// who caused it: only what the caller said, and only person, rule or alma
eq(R({ op: 'move', args: { acct: 'a1', uids: [1], to: 'Papelera' }, ok: true, by: 'person' })[0].detail, { count: 1, to: 'trash', by: 'person' }, 'the person moved it');
eq(R({ op: 'move', args: { acct: 'a1', uids: [1], to: 'Junk' }, ok: true, by: 'rule' })[0].detail.by, 'rule', 'a rule moved it');
eq(R({ op: 'flag', args: { uids: [1], add: ['label2'] }, ok: true, by: 'alma' })[0].detail, { count: 1, as: 'labeled', by: 'alma' }, 'Alma labelled it');
eq(R({ op: 'delete', args: { uids: [1] }, ok: false, code: 'offline', by: 'alma' })[0].detail, { op: 'delete', why: 'offline', by: 'alma' }, 'a refusal says whose it was');
eq(R({ op: 'draft', args: {}, ok: true, by: 'person' }), [{ kind: 'draft-saved', detail: { by: 'person' } }], 'the person saved the draft');
eq(R({ op: 'draft', args: {}, ok: true }), [{ kind: 'draft-saved' }], 'a save by itself: nobody named');
eq(R({ op: 'send', args: {}, ok: true, data: {}, by: 'person' }), [{ kind: 'send-accepted', detail: { by: 'person' } }], 'the person sent it');
eq(R({ op: 'sync', args: {}, ok: true, by: 'person' }), [{ kind: 'sync-requested', detail: { by: 'person' } }], 'the person asked for a sync');
for (const by of ['hands', 'agent', 'Alma', '3f2a9c1e-uuid', 7, {}, null]) eq(R({ op: 'delete', args: { uids: [1] }, ok: true, by })[0].detail, { count: 1 }, `not the app's to say: ${JSON.stringify(by)}`);
eq(M.requestEvents(st, { op: 'open', ok: true, data: {}, by: 'person' })[0].detail, { attachments: 0 }, 'opening a message has no author');

// lord-maild's events
eq(E({ ev: 'status', acct: 'a1', status: 'connecting' }), [{ kind: 'connecting', detail: { acct: 0 } }], 'connecting');
eq(E({ ev: 'status', acct: 'a1', status: 'sync' }), [{ kind: 'sync-started', detail: { acct: 0 } }], 'a sync started');
eq(E({ ev: 'status', acct: 'a1', status: 'sync' }), [], 'the same status again: nothing');
eq(E({ ev: 'status', acct: 'a1', status: 'idle' }), [{ kind: 'sync-finished', detail: { acct: 0 } }], 'a sync finished');
eq(E({ ev: 'status', acct: 'b2', status: 'idle' }), [], 'idle without a sync before: nothing');
eq(E({ ev: 'status', acct: 'b2', status: 'offline', error: 'getaddrinfo imap.example.org failed' }), [{ kind: 'sync-failed', detail: { acct: 1, why: 'offline' } }], 'offline: the word, never the server\'s text');
eq(E({ ev: 'status', acct: 'b2', status: 'auth', error: 'wrong password' }), [{ kind: 'sync-failed', detail: { acct: 1, why: 'auth' } }], 'sign-in needed');
eq(E({ ev: 'status', acct: 'gone', status: 'sync' }), [], 'an account not in the list: nothing');
eq(E({ ev: 'new', acct: 'b2', name: 'bob@example.org', folder: 'INBOX', count: 2, msgs: [{ from: 'x@example.com', subject: 'Hi' }] }), [{ kind: 'new-mail', detail: { acct: 1, count: 2, folder: 'inbox' } }], 'new mail: how many and where, nothing of it');
eq(E({ ev: 'sent', acct: 'a1', msgid: '<1@example.com>', subject: 'Secret plan' }), [{ kind: 'message-sent', detail: { acct: 0 } }], 'sent');
eq(E({ ev: 'send-failed', acct: 'a1', subject: 'Secret plan', error: '550 no such user ana@example.com' }), [{ kind: 'send-failed', detail: { why: 'error' } }], 'a send that failed later');
eq(E({ ev: 'ready' }), [{ kind: 'service-ready' }], 'ready');
eq(E({ ev: 'crash' }), [{ kind: 'service-crashed' }], 'crash');
for (const ev of ['changed', 'folders', 'cert', 'oauth', 'need-auth', 'auth-failed', 'pim-changed', 'unlocked']) eq(E({ ev, acct: 'a1', host: 'imap.example.com' }), [], `nothing for ${ev}`);

// the window
const V = (src) => { const e = M.viewEvent(st, src); all.push(e); return e; };
eq(V({ kind: 'folder', acct: 'a1', folder: 'Facturas 2026' }), { kind: 'view-changed', detail: { view: 'folder', folder: 'other' } }, 'a folder of the person\'s: its role only');
eq(V({ kind: 'folder', acct: 'a1', folder: 'Papelera' }).detail.folder, 'trash', 'the trash');
eq(V({ kind: 'unified' }).detail, { view: 'unified', folder: 'inbox' }, 'every inbox');
eq(V({ kind: 'unified', folder: 'sent' }).detail.folder, 'sent', 'every Sent');
eq(V({ kind: 'search', q: 'secret invoice' }), { kind: 'view-changed', detail: { view: 'search' } }, 'a search: never the words');
eq(V({ kind: 'made-up' }).detail, { view: 'other' }, 'an unknown source');
const L = (src, n) => { const e = M.listEvent(src, n); all.push(e); return e; };
eq(L({ kind: 'folder', acct: 'a1', folder: 'INBOX' }, 120), { kind: 'list-loaded', detail: { count: 120, view: 'folder' } }, 'the list read');
eq(L({ kind: 'search', q: 'secret' }, 4), { kind: 'search-finished', detail: { count: 4 } }, 'a search finished');
eq(L({ kind: 'folder' }, undefined).detail.count, 0, 'no total: zero');

eq(M.sheetId(null), '', 'no sheet');
for (const s of ['setup', 'accounts', { setup: 'dav' }, { accounts: 'a1' }, { accounts: '', confirm: true }, { password: 'a1' }, { signin: 'a1' }, { cert: {} }]) eq(M.sheetId(s), '', `a sheet of the person's own is not told: ${JSON.stringify(s)}`);
eq(['palette', 'attachments', 'later', 'almaInbox', 'almaPanel'].map(M.sheetId), ['palette', 'attachments', 'later', 'alma-inbox', 'alma-panel'], 'the named sheets');
eq([{ link: { h: 'https://example.com/secret' } }, { menu: 'labels' }, { almaLabel: [{}] }, { something: 1 }, 'new-one'].map(M.sheetId), ['link', 'labels', 'alma-label', 'other', 'other'], 'the object sheets');
for (const id of ['palette', 'attachments', 'later', 'alma-inbox', 'alma-panel', 'link', 'labels', 'alma-label', 'other']) all.push({ kind: 'dialog-opened', detail: { id } });
all.push({ kind: 'dialog-closed' }, { kind: 'compose-closed' }, { kind: 'list-failed', detail: { why: M.whyOf('offline') } }, { kind: 'open-failed', detail: { why: M.whyOf('x') } });

eq(M.settingsEvent('labels', false), { kind: 'settings-page', detail: { page: 'labels' } }, 'a Settings page');
eq(M.settingsEvent('security', true), null, 'a person-only page is not told');
eq(M.settingsEvent('accounts', false), null, 'nor one outside the list, whatever its flag says');
for (const p of M.SETTINGS_PAGES) all.push(M.settingsEvent(p, false));
eq([{}, { kind: 'reply' }, { kind: 'forward' }, { draftUid: 4, kind: 'reply' }, null].map(M.composeMode), ['new', 'reply', 'forward', 'draft', 'new'], 'how a compose window started');
for (const mode of ['new', 'reply', 'forward', 'draft']) all.push({ kind: 'compose-opened', detail: { mode } });

// nothing made above holds anything of the fixtures' content
const text = JSON.stringify(all.map((e) => [e.kind, eventDetail(e.detail)]));
ok(!text.includes('by=hands'), 'Mail never says hands');
for (const secret of ['example', 'Secret', 'Facturas', 'Papelera', 'Archivo', 'password', 'getaddrinfo', '550', 'Hi', 'bob', 'ana', '@'])
  ok(!text.includes(secret), `no content in any event: ${secret}`);

// and lord-server's table takes every one of them (server/src/hands/handsapp.c)
const bin = new URL('../build/handsapp-test', import.meta.url).pathname;
if (existsSync(bin)) {
  let bad = 0;
  for (const e of all) {
    const d = eventDetail(e.detail);
    try { execFileSync(bin, ['--check', 'mail', e.kind, d], { stdio: 'ignore' }); } catch (err) { bad++; console.log(`FAIL lord-server refuses ${e.kind} ${d}`); }
  }
  ok(!bad, `lord-server's table takes all ${all.length} events`);
  let refused = false;
  try { execFileSync(bin, ['--check', 'mail', 'messages-moved', 'to=Facturas'], { stdio: 'ignore' }); } catch (err) { refused = true; }
  ok(refused, 'and refuses a folder\'s own name');
  refused = false;
  try { execFileSync(bin, ['--check', 'mail', 'messages-moved', 'count=1,by=hands'], { stdio: 'ignore' }); } catch (err) { refused = true; }
  ok(refused, 'and by=hands from an app');
} else console.log('skipped: lord-server\'s table (needs build/handsapp-test)');

// ---- QA ws224, F4: a big mailbox syncing said "list-loaded" with a growing count every 5 to 8 s for minutes ----
{
  const tell = (memo, view, count, now, syncing, said) => { const g = M.listGate(memo, view, count, now, syncing); if (g === 'tell') said.push(count); return g; };
  // ten minutes of a first sync: a batch every 6 s, the count growing each time
  let memo = {}, said = [], now = 1000000;
  eq(tell(memo, 'unified', 0, now, true, said), 'tell', 'a view just opened is told at once');
  let count = 0;
  for (let i = 0; i < 100; i++) {
    now += 6000; count += 41;
    tell(memo, 'unified', count, now, true, said);
    const c = M.listFlush(memo, now, true, false);          // the list's own timer, when it is due
    if (c != null) said.push(c);
  }
  ok(said.length <= 12, `ten minutes of batches while it syncs: at most one a minute, not one a batch (${said.length} of 101)`);
  ok(said.every((c, i) => i === 0 || c > said[i - 1]), 'each one newer than the last');
  // the sync ends: the newest count is told once, whatever the room
  now += 6000; count += 41;
  eq(tell(memo, 'unified', count, now, true, said), 'hold', 'the last batch is held');
  eq(M.listDue(memo, now, true) > 0, true, 'and not due yet');
  eq(M.listFlush(memo, now, true, false), null, 'nothing told before it is due');
  eq(M.listFlush(memo, now + 1500, false, true), count, 'the sync ended: the held count is told');
  eq(M.listFlush(memo, now + 1500, false, true), null, 'once');
  eq(M.listDue(memo, now + 1500, false), -1, 'and nothing is held any more');
  eq(tell(memo, 'unified', count, now + 3000, false, said), 'same', 'the same count read again is not news');
  // not syncing: a message arrived, one moved, one deleted are told at once; a flood is held and the newest wins
  memo = {}; said = []; now = 5000000;
  tell(memo, 'folder', 10, now, false, said);
  eq([tell(memo, 'folder', 11, now + 1000, false, said), tell(memo, 'folder', 10, now + 2000, false, said)], ['tell', 'tell'], 'a message arrived and went: both told at once');
  eq([tell(memo, 'folder', 12, now + 3000, false, said), tell(memo, 'folder', 13, now + 4000, false, said)], ['hold', 'hold'], 'past the burst the count is held');
  eq(said, [10, 11, 10], 'three told');
  // (QA ws226, F12) the held count is due when the list has been still for LIST_SETTLE_MS, not a minute later
  eq(M.listDue(memo, now + 4000, false), M.LIST_SETTLE_MS, 'due when the list has settled');
  eq(M.listFlush(memo, now + 4000 + M.LIST_SETTLE_MS - 1, false, false), null, 'not before');
  eq(M.listFlush(memo, now + 4000 + M.LIST_SETTLE_MS, false, false), 13, 'then the newest count, once');
  eq(M.listDue(memo, now + 4000 + M.LIST_SETTLE_MS, false), -1, 'nothing held after it');
  // ---- QA ws226, F12: the list kept growing after "sync-finished" (2244, 2375, 2505 …), three "list-loaded" a minute.
  // No account is in "sync" (lord-maild reads one big folder on after it said "idle"): the list is "filling" by what
  // it does. Ten minutes of a batch every 6 s, then it stops.
  {
    const run = (gap, batches) => {
      const m = {}, out = [];
      let t = 7000000, n = 2244, due = null;
      const fire = (until) => {           // the list's own timer (handsevents.js arm): fires when listDue said, re-arms
        while (due != null && due <= until) {
          const at = due, c = M.listFlush(m, at, false, false);
          if (c != null) { out.push([at, c]); due = null; } else { const d = M.listDue(m, at, false); due = d < 0 ? null : at + Math.max(d, 250); }
        }
      };
      if (M.listGate(m, 'folder', n, t, false) === 'tell') out.push([t, n]);
      for (let i = 0; i < batches; i++) {
        t += gap; n += 130;
        fire(t);
        const g = M.listGate(m, 'folder', n, t, false);
        if (g === 'tell') { out.push([t, n]); due = null; } else if (g === 'hold' && due == null) due = t + Math.max(M.listDue(m, t, false), 250);
      }
      const end = t;
      fire(t + 10 * 60000);
      return { out, end, last: n };
    };
    const r = run(6000, 100);
    const during = r.out.filter(([at]) => at <= r.end), after = r.out.filter(([at]) => at > r.end);
    ok(during.length <= 4 + 10, `ten minutes of batches with no account syncing: the burst, then one a minute (${during.length} of 101, was ${3 * 10 + 1})`);
    const perMinute = (list) => Math.max(0, ...list.map(([at]) => list.filter(([x]) => x >= at && x < at + 60000).length));
    ok(perMinute(during.slice(4)) <= 1, `past the burst never more than one in a minute (${perMinute(during.slice(4))})`);
    eq(after.length, 1, 'when it stops: one more, once');
    eq(after[0] && after[0][1], r.last, 'with the count the list ended with');
    eq(after[0] && after[0][0] - r.end, M.LIST_SETTLE_MS, 'told when the list has been still for LIST_SETTLE_MS');
    // batches slower than the settle time are not a run: each is a change of its own, three a minute as before
    const slow = run(M.LIST_SETTLE_MS + 3000, 20);
    ok(slow.out[slow.out.length - 1][1] === slow.last, 'slow batches: the last count is always told');
    ok(perMinute(slow.out) <= M.LIST_BURST + 1, `and never more than the burst and one in a minute (${perMinute(slow.out)})`);
    // a sync ending in the middle of a fill: its forced word, then the rest held until the list settles
    const m = {};
    let t = 8000000;
    M.listGate(m, 'folder', 100, t, true);
    for (let i = 1; i <= 5; i++) M.listGate(m, 'folder', 100 + i * 50, t + i * 5000, true);
    t += 25000;
    eq(M.listFlush(m, t + 1500, false, true), 350, 'the sync ended: its count told');
    eq([M.listGate(m, 'folder', 480, t + 6000, false), M.listGate(m, 'folder', 610, t + 12000, false)], ['hold', 'hold'], 'the folder goes on growing after "idle": held, not told one by one');
    eq(M.listDue(m, t + 12000, false), M.LIST_SETTLE_MS, 'until it settles');
    eq(M.listFlush(m, t + 12000 + M.LIST_SETTLE_MS, false, false), 610, 'then its real count, once');
    // one message arriving a minute later is news again, told at once
    eq(M.listGate(m, 'folder', 611, t + 90000, false), 'tell', 'a message that arrives later is told at once');
  }
  // a held count that came back to what was told is forgotten
  memo = {}; now = 9000000;
  M.listGate(memo, 'v', 5, now, true);
  M.listGate(memo, 'v', 6, now + 10, true);
  eq(M.listGate(memo, 'v', 5, now + 20, true), 'same', 'back to the told count');
  eq(M.listDue(memo, now + 20, true), -1, 'nothing held');
  // another view is always told, and starts its own count
  eq(M.listGate(memo, 'w', 5, now + 30, true), 'tell', 'another view: told at once, even while it syncs');
  // not recorded (Hands is off): forgotten, so the next read tells it
  M.listForget(memo);
  eq(M.listGate(memo, 'w', 5, now + 40, true), 'tell', 'forgotten: told again');
  eq([M.syncingNow({ status: { a: 'idle', b: 'sync' } }), M.syncingNow({ status: { a: 'idle', b: 'offline' } }), M.syncingNow({}), M.syncingNow(null)], [true, false, false, false], 'syncing: any account being read');
  // the lists really go through the gate (List.jsx, Grid.jsx), not straight to the bus
  for (const f of ['List.jsx', 'Grid.jsx']) {
    const src = readFileSync(new URL(`../../apps/mail/${f}`, import.meta.url), 'utf8');
    ok(src.includes('sayListNews(told.current, src, srcKey, count)') && !/\bsayList\(/.test(src), `${f} tells its list through the gate`);
  }
}

console.log(`mail-hands-events-test: ${pass} passed, ${fail} failed`);
process.exit(fail ? 1 : 0);
