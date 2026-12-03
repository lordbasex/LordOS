// Mail's message list: the request and the date sections over the virtual list (apps/mail/listmodel.js), from server/:
// node tests/mail_list_model_test.mjs
import assert from 'node:assert/strict';
import { dateBounds, listArgs, focusApplies, sections, layout, itemTop, visible, scrollFor, inScope, cutsOf, openSync, emptyKey, eventReload, sameList } from '../../apps/mail/listmodel.js';

// ---- the bounds: today, yesterday, this week, this month, newest first ----
const wed = new Date(2026, 10, 25, 15, 30);            // Wednesday 25 November 2026
const b = dateBounds(wed, 1);
assert.deepEqual(b.map((x) => x.key), ['today', 'yesterday', 'week', 'month']);
assert.equal(b[0].ms, new Date(2026, 10, 25).getTime());
assert.equal(b[1].ms, new Date(2026, 10, 24).getTime());
assert.equal(b[2].ms, new Date(2026, 10, 23).getTime());          // Monday
assert.equal(b[3].ms, new Date(2026, 10, 1).getTime());
// Sunday-first weeks
assert.equal(dateBounds(wed, 0)[2].ms, new Date(2026, 10, 22).getTime());
// a Monday: the week starts today, so it is clamped under yesterday (an empty "This week")
const mon = dateBounds(new Date(2026, 10, 23, 9), 1);
assert.ok(mon[2].ms <= mon[1].ms && mon[1].ms < mon[0].ms);
// the 1st of the month: "This month" is clamped too
const first = dateBounds(new Date(2026, 11, 1, 9), 1);
for (let i = 1; i < first.length; i++) assert.ok(first[i].ms <= first[i - 1].ms);

// ---- the request ----
const specialOf = (acct, folder) => (folder === 'INBOX' ? 'inbox' : '');
assert.deepEqual(listArgs({ kind: 'unified' }, { focused: true, tab: 'focused', bounds: b, count: 40 }),
  { op: 'list', folder: '*inbox', threaded: true, filter: 'focused', offset: 0, count: 40, bounds: b.map((x) => x.ms) });
assert.equal(listArgs({ kind: 'unified' }, { focused: true, tab: 'other' }).filter, 'other');
// (stage 4) what the person taught Focused / Other goes with the request, only where the split applies
assert.deepEqual(listArgs({ kind: 'unified' }, { focused: true, tab: 'other', focusYes: ['a@x.example'], focusNo: [] }).focusYes, ['a@x.example']);
assert.equal(listArgs({ kind: 'unified', filter: 'unread' }, { focused: true, focusYes: ['a@x.example'] }).focusYes, undefined);
assert.equal(listArgs({ kind: 'unified' }, { focused: true, tab: 'focused', focusYes: [], focusNo: [] }).focusYes, undefined);
assert.equal(listArgs({ kind: 'unified' }, { focused: false, tab: 'other' }).filter, 'all');
// a profile: only its accounts
assert.deepEqual(listArgs({ kind: 'unified', folder: 'sent' }, { scope: ['a1'] }).accts, ['a1']);
assert.equal(listArgs({ kind: 'unified', folder: 'sent' }, { scope: ['a1'], focused: true }).folder, '*sent');
assert.equal(listArgs({ kind: 'unified', folder: 'sent' }, { focused: true }).filter, 'all');            // Sent isn't split
// an account's inbox is split, its other folders aren't
assert.equal(listArgs({ kind: 'folder', acct: 'a1', folder: 'INBOX' }, { focused: true, specialOf }).filter, 'focused');
assert.equal(listArgs({ kind: 'folder', acct: 'a1', folder: 'Work' }, { focused: true, specialOf }).filter, 'all');
assert.equal(listArgs({ kind: 'folder', acct: 'a1', folder: 'INBOX' }, { focused: true, specialOf }).accts, undefined);
// a favorite (Unread, Flagged) or a category isn't split either
assert.equal(listArgs({ kind: 'unified', filter: 'unread' }, { focused: true }).filter, 'unread');
assert.equal(listArgs({ kind: 'unified', label: 3 }, { focused: true }).filter, 'all');
assert.equal(listArgs({ kind: 'unified', label: 3 }, {}).label, 3);
assert.equal(listArgs({ kind: 'unified' }, { threaded: false }).threaded, false);
assert.equal(focusApplies(null), false);
// search: every account, filtered here by the profile
assert.deepEqual(listArgs({ kind: 'search', q: 'invoice' }, { scope: ['a1'] }), { op: 'search', q: 'invoice', count: 1000 });
assert.ok(inScope({ acct: 'a1' }, ['a1']) && !inScope({ acct: 'a2' }, ['a1']) && inScope({ acct: 'a2' }, null));
assert.equal(listArgs(null), null);

// ---- sections ----
// 3 pinned, then 2 today, 0 yesterday, 5 this week, 0 this month, the rest older
const secs = sections(20, 3, [2, 2, 7, 7], b);
assert.deepEqual(secs, [{ key: 'pinned', first: 0, count: 3 }, { key: 'today', first: 3, count: 2 }, { key: 'week', first: 5, count: 5 },
  { key: 'older', first: 10, count: 10 }]);
// no cuts (search, an older lord-maild): one block with no header
assert.deepEqual(sections(5, 0, null, b), [{ key: '', first: 0, count: 5 }]);
assert.deepEqual(sections(0, 0, [0, 0, 0, 0], b), []);
// counts that make no sense (a race with a sync) never go past the total or backwards
assert.deepEqual(sections(4, 0, [3, 1, 9, 9], b), [{ key: 'today', first: 0, count: 3 }, { key: 'week', first: 3, count: 1 }]);
assert.deepEqual(sections(2, 9, [], b), [{ key: 'pinned', first: 0, count: 2 }]);

// ---- layout and the visible rows ----
const ROW = 80, HEAD = 26;
const lay = layout(secs, ROW, HEAD);
assert.equal(lay.height, 4 * HEAD + 20 * ROW);
assert.equal(itemTop(lay, 0, ROW), HEAD);
assert.equal(itemTop(lay, 3, ROW), HEAD + 3 * ROW + HEAD);
assert.equal(itemTop(lay, 10, ROW), 4 * HEAD + 10 * ROW);
// headerless: plain rows
const flat = layout(sections(5, 0, null, b), ROW, HEAD);
assert.equal(flat.height, 5 * ROW);
assert.equal(itemTop(flat, 4, ROW), 4 * ROW);
assert.equal(itemTop(layout([], ROW, HEAD), 2, ROW), 2 * ROW);
// a window at the top shows the first header and the first rows
const top = visible(lay, 0, 300, ROW, HEAD, 0);
assert.ok(top[0].head && top[0].head.key === 'pinned');
assert.deepEqual(top.filter((x) => x.i != null).map((x) => x.i), [0, 1, 2, 3]);
assert.ok(top.some((x) => x.head && x.head.key === 'today'));
// every row's top agrees with itemTop
for (const x of visible(lay, 500, 900, ROW, HEAD, 1)) if (x.i != null) assert.equal(x.top, itemTop(lay, x.i, ROW));
// 10,000 conversations: the visible slice stays small, wherever it is
const big = layout(sections(10000, 2, [5, 9, 30, 120], b), ROW, HEAD);
for (const y of [0, 40000, 400000, big.height - 700]) {
  const v = visible(big, y, 700, ROW, HEAD, 2);
  assert.ok(v.length > 0 && v.length < 20, `slice at ${y}: ${v.length}`);
  for (const x of v) if (x.i != null) assert.ok(x.i >= 0 && x.i < 10000);
}
// scrolling to show a row
assert.equal(scrollFor(100, ROW, 0, 500), 0);
assert.equal(scrollFor(600, ROW, 0, 500), 180);
assert.equal(scrollFor(40, ROW, 200, 500), 40);

// a list loaded whole (a search): its own cuts
const day = 86400000, t0 = b[0].ms;
assert.deepEqual(cutsOf([t0 + 5, t0 + 1, t0 - 10, t0 - 2 * day, t0 - 40 * day], b), [2, 3, 3 + (t0 - 2 * day >= b[2].ms ? 1 : 0), 4]);
assert.deepEqual(cutsOf([], b), [0, 0, 0, 0]);

// ---- a folder the person opens is read from the server (QA ws216: Gmail's "All" stayed empty for hours) ----
// Gmail in Spanish: the \\All folder is "[Gmail]/Todos", never part of the background sync; opening it asks for it
assert.deepEqual(openSync({ kind: 'folder', acct: 'g1', folder: '[Gmail]/Todos' }, specialOf), { op: 'sync', acct: 'g1', folder: '[Gmail]/Todos' });
assert.deepEqual(openSync({ kind: 'folder', acct: 'g1', folder: '[Gmail]Papelera' }, specialOf), { op: 'sync', acct: 'g1', folder: '[Gmail]Papelera' });
// the Inbox is kept current by IDLE; a unified list, a search and a half-made source ask for nothing
assert.equal(openSync({ kind: 'folder', acct: 'g1', folder: 'INBOX' }, specialOf), null);
assert.equal(openSync({ kind: 'unified', folder: 'inbox' }, specialOf), null);
assert.equal(openSync({ kind: 'search', q: 'x' }, specialOf), null);
assert.equal(openSync({ kind: 'folder', acct: 'g1' }, specialOf), null);
assert.equal(openSync(null), null);

// ---- an empty list: "No messages" only for a folder that was read ----
const gmail = (sync, extra = {}) => [{ id: 'g1', status: 'sync', folders: [
  { name: 'INBOX', special: 'inbox', sync: 'done' },
  { name: '[Gmail]', special: '', noselect: true, sync: 'done' },
  { name: '[Gmail]/Todos', special: 'all', sync, ...extra },
  { name: '[Gmail]/Borradores', special: 'drafts', sync: 'done' },
  { name: '[Gmail]Papelera', special: '', sync: 'none' },
] }, { id: 'o1', status: 'idle', folders: [{ name: 'INBOX', special: 'inbox', sync: 'done' }, { name: 'Drafts', special: 'drafts', sync: 'run' }] }];
const all = { kind: 'folder', acct: 'g1', folder: '[Gmail]/Todos' };
assert.equal(emptyKey(all, gmail('none')), 'mail.ms.state.waiting');          // never read: not "No messages"
assert.equal(emptyKey(all, gmail('run')), 'mail.ms.state.waiting');           // being read
assert.equal(emptyKey(all, gmail('failed')), 'mail.ms.state.offline');        // the last try failed
assert.equal(emptyKey(all, gmail('done')), 'mail.empty');                     // read, and empty
assert.equal(emptyKey(all, gmail(undefined)), 'mail.empty');                  // an older lord-maild: as before
// the account went offline before the folder was read (the live status wins over the folder list's)
assert.equal(emptyKey(all, gmail('none'), { statusOf: () => 'offline' }), 'mail.ms.state.offline');
assert.equal(emptyKey(all, gmail('done'), { statusOf: () => 'offline' }), 'mail.empty');
// a folder whose name merely starts with "[Gmail]" is a folder like any other
assert.equal(emptyKey({ kind: 'folder', acct: 'g1', folder: '[Gmail]Papelera' }, gmail('done')), 'mail.ms.state.waiting');
// a unified list waits while one of its folders is still unread, in the profile's accounts only
assert.equal(emptyKey({ kind: 'unified', folder: 'drafts' }, gmail('done')), 'mail.ms.state.waiting');
assert.equal(emptyKey({ kind: 'unified', folder: 'drafts' }, gmail('done'), { scope: ['g1'] }), 'mail.empty');
assert.equal(emptyKey({ kind: 'unified' }, gmail('done')), 'mail.empty');
assert.equal(emptyKey({ kind: 'search', q: 'x' }, gmail('none')), 'mail.search.none');
assert.equal(emptyKey({ kind: 'folder', acct: 'gone', folder: 'X' }, gmail('none')), 'mail.empty');
assert.equal(emptyKey(null, null), 'mail.empty');

// ---- QA ws219 (EV-1, L): what an event of lord-maild has the window read again, and an answer that changes nothing ----
{
  const seen = {};
  assert.equal(eventReload({ ev: 'changed', acct: 'a', folder: 'INBOX' }, seen), 'list');
  assert.equal(eventReload({ ev: 'folders', acct: 'a' }, seen), 'list');
  assert.equal(eventReload({ ev: 'ready' }, seen), 'list');
  assert.equal(eventReload({ ev: 'status', acct: 'a', status: 'idle', error: '' }, seen), 'folders', 'the first status of an account');
  // lord-maild said "idle" after every job: the same status again asks for nothing
  for (let i = 0; i < 50; i++) assert.equal(eventReload({ ev: 'status', acct: 'a', status: 'idle', error: '' }, seen), '');
  assert.equal(eventReload({ ev: 'status', acct: 'b', status: 'idle', error: '' }, seen), 'folders', 'another account');
  assert.equal(eventReload({ ev: 'status', acct: 'a', status: 'sync', error: '' }, seen), 'folders', 'a new status: the folder pane only');
  assert.equal(eventReload({ ev: 'status', acct: 'a', status: 'offline', error: 'connection lost' }, seen), 'folders');
  assert.equal(eventReload({ ev: 'status', acct: 'a', status: 'offline', error: 'connection lost' }, seen), '');
  assert.equal(eventReload({ ev: 'status', acct: 'a', status: 'offline', error: 'no route' }, seen), 'folders', 'another error');
  for (const ev of [{ ev: 'new', acct: 'a' }, { ev: 'sent' }, { ev: 'pim-changed' }, { ev: 'cert' }, {}, null, undefined, { ev: 7 }]) assert.equal(eventReload(ev, seen), '');

  const item = (uid, extra = {}) => ({ acct: 'a', folder: 'INBOX', uid, subject: `s${uid}`, seen: true, flagged: false, labels: [], ...extra });
  const key = 'k1';
  const old = { src: key, total: 14864, ver: 41, pinned: 1, cuts: [2, 3, 9, 40], loading: false, items: new Map([[10, item(1)], [11, item(2)], [12, item(3)]]) };
  const r = () => ({ total: 14864, version: 41, pinned: 1, cuts: [2, 3, 9, 40], items: [item(1), item(2), item(3)] });
  assert.equal(sameList(old, r(), 10, key), true, 'the same rows read again');
  assert.equal(sameList(old, { ...r(), items: [item(2), item(3)] }, 11, key), true, 'a part of them');
  assert.equal(sameList(old, r(), 10, 'k2'), false, 'another source');
  assert.equal(sameList(old, { ...r(), version: 42 }, 10, key), false, 'another version');
  assert.equal(sameList(old, { ...r(), total: 14865 }, 10, key), false, 'another total');
  assert.equal(sameList(old, { ...r(), pinned: 0 }, 10, key), false, 'another pinned count');
  assert.equal(sameList(old, { ...r(), cuts: [3, 3, 9, 40] }, 10, key), false, 'a message crossed a date section');
  assert.equal(sameList(old, { ...r(), cuts: undefined }, 10, key), false);
  assert.equal(sameList(old, { ...r(), items: [item(1), item(2, { seen: false }), item(3)] }, 10, key), false, 'a row marked unread');
  assert.equal(sameList(old, { ...r(), items: [item(1), item(2), item(3), item(4)] }, 10, key), false, 'a row the list does not have yet');
  assert.equal(sameList(old, r(), 11, key), false, 'the same rows at other places');
  assert.equal(sameList({ ...old, error: 'offline' }, r(), 10, key), false, 'a list that failed is always drawn again');
  assert.equal(sameList({ ...old, loading: true }, r(), 10, key), false, 'the first answer');
  assert.equal(sameList({ ...old, ver: null }, { ...r(), version: null }, 10, key), false, 'a search has no version');
  assert.equal(sameList(null, r(), 10, key), false);
  assert.equal(sameList(old, { total: 14864, version: 41, pinned: 1, cuts: [2, 3, 9, 40] }, 10, key), true, 'no rows asked for');
}

console.log('mail-list-model-test: ok');
