// app_hands_events_test.mjs — what Calendar, Contacts, Notes, the Terminal, Settings and the Text Editor tell Hands'
// events bus (apps/<id>/handseventsmodel.js; docs/HANDS.md "App events"). Every event is a closed word and small
// numbers: nothing of the fixtures' content (a title, a name, an address, a path, a command, a search) is in any of
// them, a person-only Settings page is not told at all, and lord-server's own table takes every one of them
// (build/handsapp-test --check), when it was built.
import { execFileSync } from 'node:child_process';
import { existsSync } from 'node:fs';
import * as CAL from '../../apps/calendar/handseventsmodel.js';
import * as CON from '../../apps/contacts/handseventsmodel.js';
import * as NOT from '../../apps/notes/handseventsmodel.js';
import * as TER from '../../apps/terminal/handseventsmodel.js';
import * as SET from '../../apps/settings/handseventsmodel.js';
import * as EDI from '../../apps/editor/handseventsmodel.js';
import { PERSON_ONLY_SETTINGS } from '../../sdk/handsdeny.js';
import { eventDetail } from '../../sdk/handseventmodel.js';

let pass = 0, fail = 0;
const ok = (c, name) => { if (c) pass++; else { fail++; console.log(`FAIL ${name}`); } };
const eq = (a, b, name) => ok(JSON.stringify(a) === JSON.stringify(b), `${name}: ${JSON.stringify(a)} != ${JSON.stringify(b)}`);
const all = [];                                  // [app, event]
const keep = (app, ...evs) => { for (const e of evs.flat()) if (e) all.push([app, e]); return evs.flat(); };

// ---- Calendar ----
eq(CAL.viewEvent('week'), { kind: 'view-changed', detail: { view: 'week' } }, 'calendar: a view');
eq(CAL.viewEvent('2026-12-03'), null, 'calendar: anything but the three views is not told');
const evs = [{ uid: 'u1', title: 'Dentist with Ana', loc: 'Av. Secreta 123', start: 1, end: 2 }, { uid: 'u2', title: 'Payroll review' }];
eq(CAL.loadedEvent('month', evs), { kind: 'events-loaded', detail: { count: 2, view: 'month' } }, 'calendar: the grid is a count');
eq(CAL.loadedEvent('month', null), null, 'calendar: nothing read, nothing told');
eq(CAL.loadedEvent('week', new Array(200000).fill(0)).detail.count, 99999, 'calendar: the count is capped');
eq(CAL.sheetEvent({ ev: evs[0], isNew: true }, ''), { kind: 'editor-opened', detail: { mode: 'new' } }, 'calendar: a new event\'s sheet');
eq(CAL.sheetEvent({ ev: evs[0] }, ''), { kind: 'editor-opened', detail: { mode: 'edit' } }, 'calendar: an event\'s sheet');
eq(CAL.sheetEvent({ cal: { name: 'Work secret' } }, ''), { kind: 'editor-opened', detail: { mode: 'calendar' } }, 'calendar: a calendar\'s sheet');
eq(CAL.sheetEvent({ ev: evs[0] }, 'edit'), null, 'calendar: the same sheet again is not told twice');
eq(CAL.sheetEvent(null, 'edit'), { kind: 'editor-closed' }, 'calendar: the sheet closed');
eq(CAL.sheetEvent(null, ''), null, 'calendar: no sheet, none before');
eq(CAL.requestEvents({ op: 'ev-save', ok: true, args: { cal: 'Work secret', event: { title: 'Dentist with Ana' } } }), [{ kind: 'event-saved', detail: { op: 'create', by: 'person' } }], 'calendar: a new event saved');
eq(CAL.requestEvents({ op: 'ev-save', ok: true, args: { event: { uid: 'u1', title: 'x' } } })[0].detail.op, 'update', 'calendar: an event changed');
eq(CAL.requestEvents({ op: 'ev-save', ok: false, code: 'the server said: quota for ana@example.com', args: {} }), [{ kind: 'change-failed', detail: { op: 'save', by: 'person' } }], 'calendar: a save that failed has no reason text');
eq(CAL.requestEvents({ op: 'ev-delete', ok: true, args: { uid: 'u1' } }), [{ kind: 'event-deleted', detail: { by: 'person' } }], 'calendar: an event deleted');
eq(CAL.requestEvents({ op: 'cal-update', ok: true, args: { id: 'c1', name: 'Work secret' } }), [{ kind: 'calendar-changed', detail: { op: 'update', by: 'person' } }], 'calendar: a calendar changed');
eq(CAL.requestEvents({ op: 'cal-delete', ok: false, args: {} }), [{ kind: 'change-failed', detail: { op: 'calendar', by: 'person' } }], 'calendar: a calendar\'s change failed');
eq(CAL.requestEvents({ op: 'ev-list', ok: true, data: { events: evs } }), [], 'calendar: a read is not a change');
eq(CAL.requestEvents({ op: 'ev-save', ok: true, by: 'hands', args: {} })[0].detail.by, 'person', 'calendar: hands is never the app\'s to say');
eq(CAL.requestEvents(null), [], 'calendar: nothing in, nothing out');
keep('calendar', ['day', 'week', 'month'].map(CAL.viewEvent), ['day', 'week', 'month'].map((v) => CAL.loadedEvent(v, evs)), CAL.sheetEvent({ ev: evs[0], isNew: true }, ''),
  CAL.sheetEvent({ ev: evs[0] }, ''), CAL.sheetEvent({ newCal: true }, ''), CAL.sheetEvent(null, 'new'), { kind: 'load-failed' },
  ['ev-save', 'ev-delete', 'cal-create', 'cal-update', 'cal-delete'].flatMap((op) => [true, false].flatMap((okk) => CAL.requestEvents({ op, ok: okk, args: { event: { uid: 'u1', title: 'Dentist with Ana' }, name: 'Work secret' } }))));

// ---- Contacts ----
const people = [{ uid: 'p1', fn: 'Ana Secret', emails: [{ value: 'ana@example.com' }] }, { uid: 'p2', fn: 'Bob Hidden' }];
eq(CON.listEvent('all', '', people), { kind: 'list-loaded', detail: { count: 2, view: 'all' } }, 'contacts: every card');
eq(CON.listEvent('book:Family secret', '', people).detail.view, 'book', 'contacts: a book is only "book"');
eq(CON.listEvent('group:b1/Poker friends', '', people).detail.view, 'group', 'contacts: a group is only "group"');
eq(CON.listEvent('book:b1', 'ana secret', [people[0]]), { kind: 'list-loaded', detail: { count: 1, view: 'search' } }, 'contacts: a search is its count, never its text');
eq(CON.listEvent('all', '', null), null, 'contacts: nothing read, nothing told');
eq(CON.draftEvent({ _new: true, fn: 'Ana Secret' }, ''), { kind: 'editor-opened', detail: { mode: 'new' } }, 'contacts: a new card');
eq(CON.draftEvent(people[0], ''), { kind: 'editor-opened', detail: { mode: 'edit' } }, 'contacts: a card being edited');
eq(CON.draftEvent(people[0], 'edit'), null, 'contacts: typing in the card is not told');
eq(CON.draftEvent(null, 'edit'), { kind: 'editor-closed' }, 'contacts: the edit mode ended');
eq(CON.requestEvents({ op: 'contact-save', ok: true, args: { book: 'b1', contact: { fn: 'Ana Secret' } } }), [{ kind: 'contact-saved', detail: { op: 'create', kind: 'contact', by: 'person' } }], 'contacts: a new card saved');
eq(CON.requestEvents({ op: 'contact-save', ok: true, args: { contact: { uid: 'g1', kind: 'group', fn: 'Poker friends' } } })[0].detail, { op: 'update', kind: 'group', by: 'person' }, 'contacts: a group changed');
eq(CON.requestEvents({ op: 'contact-save', ok: false, args: {} }), [{ kind: 'change-failed', detail: { op: 'save', by: 'person' } }], 'contacts: a save that failed');
eq(CON.requestEvents({ op: 'contact-delete', ok: true, args: { uid: 'p1' } }), [{ kind: 'contact-deleted', detail: { by: 'person' } }], 'contacts: a card deleted');
eq(CON.requestEvents({ op: 'contact-import', ok: true, data: { added: 40 } }), [{ kind: 'import-finished', detail: { count: 40, by: 'person' } }], 'contacts: an import by its count');
eq(CON.requestEvents({ op: 'contact-import', ok: true, data: {} })[0].detail.count, 0, 'contacts: an import that says no count');
eq(CON.requestEvents({ op: 'contact-photo', ok: true }), [], 'contacts: a read is not a change');
keep('contacts', CON.listEvent('all', '', people), CON.listEvent('book:b', '', people), CON.listEvent('group:g', '', people), CON.listEvent('all', 'ana', people),
  CON.draftEvent({ _new: true }, ''), CON.draftEvent(people[0], ''), CON.draftEvent(null, 'new'), { kind: 'load-failed' }, { kind: 'contact-opened' },
  ['contact-save', 'contact-delete', 'contact-import'].flatMap((op) => [true, false].flatMap((okk) => CON.requestEvents({ op, ok: okk, data: { added: 3 }, args: { contact: { fn: 'Ana Secret', kind: 'group' } } }))));

// ---- Notes ----
eq(NOT.storeEvent({ op: 'created', ok: true }), { kind: 'note-created', detail: { by: 'person' } }, 'notes: a note made');
eq(NOT.storeEvent({ op: 'deleted', ok: false }), { kind: 'note-deleted', detail: { result: 'failed', by: 'person' } }, 'notes: a delete that failed');
eq(NOT.storeEvent({ op: 'saved', ok: true }), { kind: 'note-saved' }, 'notes: a save says nobody caused it');
eq(NOT.storeEvent({ op: 'save-failed', ok: false }), { kind: 'save-failed' }, 'notes: a save that failed');
eq(NOT.storeEvent({ op: 'renamed' }), null, 'notes: anything else is not told');
eq(NOT.listEvent([{ slug: 'shopping-secret', title: 'Shopping secret' }]), { kind: 'list-loaded', detail: { count: 1 } }, 'notes: the list is a count');
eq(NOT.openedEvent('shopping-secret', 'edit'), { kind: 'note-opened', detail: { mode: 'edit' } }, 'notes: a note shown, never which');
eq(NOT.openedEvent(null, 'read'), null, 'notes: no note, nothing told');
eq(NOT.importEvent(['/home/x/Documents/Shopping secret.md', '/home/x/big.md'], 1), { kind: 'import-finished', detail: { count: 1, failed: 1, by: 'person' } }, 'notes: an import by its counts');
eq(NOT.importEvent([], 0), null, 'notes: nothing picked, nothing told');
keep('notes', ['created', 'saved', 'save-failed'].map((op) => NOT.storeEvent({ op, ok: true })), NOT.storeEvent({ op: 'deleted', ok: true }), NOT.storeEvent({ op: 'deleted', ok: false }),
  NOT.listEvent([1, 2, 3]), NOT.openedEvent('shopping-secret', 'read'), NOT.openedEvent('shopping-secret', 'edit'), NOT.importEvent(['/home/x/Shopping secret.md'], 1));

// ---- Terminal ----
eq(TER.commandEvent('0'), { kind: 'command-finished', detail: { exit: 'ok' } }, 'terminal: a command ended well');
eq(TER.commandEvent('127'), { kind: 'command-finished', detail: { exit: 'failed' } }, 'terminal: any other status is only "failed"');
eq(TER.commandEvent(''), null, 'terminal: no status, nothing told');
eq(TER.commandEvent('rm -rf secret'), null, 'terminal: what isn\'t a number is not told');
const w1 = { 3: { tabs: [{ id: 't1', title: 'ssh root@secret-host' }] } };
const w2 = { 3: { tabs: [{ id: 't1' }, { id: 't2', title: 'vim passwords.txt' }] }, 4: { tabs: [{ id: 't3' }] } };
eq(TER.tabCounts(w2), { 3: 2, 4: 1 }, 'terminal: windows as tab counts');
eq(TER.tabEvents({}, TER.tabCounts(w1)), [{ kind: 'tab-opened', detail: { tabs: 1 } }], 'terminal: a window\'s first tab');
eq(TER.tabEvents(TER.tabCounts(w1), TER.tabCounts(w2)), [{ kind: 'tab-opened', detail: { tabs: 2 } }, { kind: 'tab-opened', detail: { tabs: 1 } }], 'terminal: a tab and a window');
eq(TER.tabEvents(TER.tabCounts(w2), TER.tabCounts(w1)), [{ kind: 'tab-closed', detail: { tabs: 1 } }, { kind: 'tab-closed', detail: { tabs: 0 } }], 'terminal: a tab and a window closed');
eq(TER.tabEvents(TER.tabCounts(w1), TER.tabCounts(w1)), [], 'terminal: a change that isn\'t a tab is not told');
keep('terminal', TER.commandEvent(0), TER.commandEvent(2), TER.tabEvents({}, TER.tabCounts(w2)), TER.tabEvents(TER.tabCounts(w2), {}));

// ---- Settings ----
eq(SET.pageEvent('appearance', false), { kind: 'page-changed', detail: { page: 'appearance' } }, 'settings: a page');
for (const p of PERSON_ONLY_SETTINGS) {
  eq(SET.pageEvent(p, true), null, `settings: ${p} is person-only: not told`);
  eq(SET.pageEvent(p, false), null, `settings: ${p} is not told whatever its flag says`);
  ok(!SET.TOLD_PAGES.includes(p), `settings: ${p} has no word`);
}
eq(SET.pageEvent('appearance', true), null, 'settings: a page that is denied is not told');
eq(SET.pageEvent('made-up', false), null, 'settings: a page outside the list');
eq(SET.searchEvent('wifi password', 2), { kind: 'search-finished', detail: { count: 2 } }, 'settings: a search is its count');
eq(SET.searchEvent('  ', 30), null, 'settings: an empty search is not told');
keep('settings', SET.TOLD_PAGES.map((p) => SET.pageEvent(p, false)), SET.searchEvent('wifi password', 0), SET.searchEvent('x', 500));

// ---- Text Editor ----
eq(EDI.openedEvent(true, 3), { kind: 'file-opened', detail: { tabs: 3, by: 'person' } }, 'editor: a file opened');
eq(EDI.openedEvent(false), { kind: 'open-failed', detail: { by: 'person' } }, 'editor: a file that didn\'t open');
eq(EDI.savedEvent(true), { kind: 'file-saved', detail: { by: 'person' } }, 'editor: saved');
eq(EDI.savedEvent(false), { kind: 'save-failed', detail: { by: 'person' } }, 'editor: not saved');
eq(EDI.closedEvent(1), { kind: 'tab-closed', detail: { tabs: 1, by: 'person' } }, 'editor: a tab closed');
eq(EDI.closedEvent(0), { kind: 'tab-closed', detail: { tabs: 0, by: 'person' } }, 'editor: the window closed with its tabs: tabs=0');
keep('editor', EDI.openedEvent(true, 1), EDI.openedEvent(true, 5000), EDI.openedEvent(false), EDI.savedEvent(true), EDI.savedEvent(false), EDI.closedEvent(1), EDI.closedEvent(0));

// nothing made above holds anything of the fixtures' content
const text = JSON.stringify(all.map(([app, e]) => [app, e.kind, eventDetail(e.detail)]));
ok(!text.includes('by=hands'), 'no app says hands');
for (const secret of ['Dentist', 'Ana', 'ana', 'Secret', 'secret', 'Payroll', 'example', '@', 'Poker', 'Bob', 'Family', 'Shopping', 'shopping', 'home/', '.md', 'ssh', 'vim', 'wifi', 'rm -rf', '127', 'u1', 'p1'])
  ok(!text.includes(secret), `no content in any event: ${secret}`);
ok(all.length > 60, `every app's events were made (${all.length})`);

// and lord-server's table takes every one of them (server/src/hands/handsapp.c)
const bin = new URL('../build/handsapp-test', import.meta.url).pathname;
if (existsSync(bin)) {
  const check = (app, kind, d) => { try { execFileSync(bin, ['--check', app, kind, d], { stdio: 'ignore' }); return true; } catch (err) { return false; } };
  let bad = 0;
  for (const [app, e] of all) {
    const d = eventDetail(e.detail);
    if (!check(app, e.kind, d)) { bad++; console.log(`FAIL lord-server refuses ${app} ${e.kind} ${d}`); }
  }
  ok(!bad, `lord-server's table takes all ${all.length} events`);
  ok(!check('calendar', 'event-saved', 'op=Dentist'), 'and refuses a title where a word goes');
  ok(!check('contacts', 'contact-saved', 'kind=ana@example.com'), 'and an address');
  ok(!check('terminal', 'command-finished', 'exit=127'), 'and an exit number');
  for (const p of PERSON_ONLY_SETTINGS) ok(!check('settings', 'page-changed', `page=${p}`), `and Settings' person-only page ${p}`);
  ok(!check('store', 'page-changed', 'page=home'), 'and the Store, a person-only app, has no table');
  ok(!check('editor', 'file-saved', 'by=hands'), 'and by=hands from an app');
} else console.log('skipped: lord-server\'s table (needs build/handsapp-test)');

console.log(`app-hands-events-test: ${pass} passed, ${fail} failed`);
process.exit(fail ? 1 : 0);
