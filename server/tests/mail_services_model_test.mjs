// What an account syncs (sdk/mailservicesmodel.js, GitHub #241), from server/: node tests/mail_services_model_test.mjs
import assert from 'node:assert/strict';
import { davBaseName, davServices, calSelection, calendarRows, hasNewCalendars, pickPatch, paneServiceRows, linkedAccounts, migrateDavAccounts, CAL_PICK_MAX }
  from '../../sdk/mailservicesmodel.js';

const presets = ['iCloud', 'Google', 'Gmail'];
// the name Mail saved before #241, in any language, reads as the provider's; the person's own label stays
assert.equal(davBaseName('iCloud — Calendars & Contacts', presets), 'iCloud');
assert.equal(davBaseName('iCloud — Calendarios y contactos', presets), 'iCloud');
assert.equal(davBaseName('icloud – Kalender', presets), 'icloud');
assert.equal(davBaseName('Family — shared', presets), 'Family — shared');
assert.equal(davBaseName('cloud.example.com', presets), 'cloud.example.com');
assert.equal(davBaseName('', presets), '');

assert.deepEqual(davServices({ kind: 'dav' }), { cal: true, card: true });
assert.deepEqual(davServices({ kind: 'dav', cal: false }), { cal: false, card: true });

// the selection: only valid keys; anything but pick is "every calendar"
const K = (n) => String(n).repeat(16).slice(0, 16);
assert.equal(calSelection({ calendars: { mode: 'all' } }).pick, false);
assert.equal(calSelection({}).pick, false);
const sel = calSelection({ calendars: { mode: 'pick', on: [K(1), 'nothex', '../../x', 5, K('a')], known: [K(1)] } });
assert.equal(sel.pick, true);
assert.deepEqual([...sel.on], [K(1), K('a')]);

const acct = { id: 'ic', kind: 'dav', name: 'iCloud', user: 'ana@icloud.com', url: 'https://caldav.icloud.com/', cal: true, card: true };
const colls = [
  { id: `ic-${K(1)}`, key: K(1), acct: 'ic', name: 'Work', color: '#ff2968', events: true, todos: false },
  { id: `ic-${K(2)}`, key: K(2), acct: 'ic', name: 'Home', color: '#0a84ff', events: true, todos: true },
  { id: `ic-${K(3)}`, key: K(3), acct: 'ic', name: 'Reminders', color: '#ff9f0a', events: false, todos: true, unsupported: true },
  { id: `ic-${K(4)}`, key: K(4), acct: 'ic', name: 'Birthdays', color: 'red', events: true, todos: false },
  { id: 'local-calendar', key: '', acct: '', name: 'Personal', events: true },              // another account's or local: not listed
  { id: `x-${K(5)}`, key: K(5), acct: 'x', name: 'Other', events: true },
];
// before #241 (no calendars object): every calendar checked, none new; the Reminders list last and never checked
let rows = calendarRows(colls, acct);
assert.deepEqual(rows.map((r) => r.name), ['Birthdays', 'Home', 'Work', 'Reminders']);
assert.deepEqual(rows.map((r) => r.checked), [true, true, true, false]);
assert.equal(rows.find((r) => r.name === 'Reminders').unsupported, true);
assert.equal(rows.find((r) => r.name === 'Birthdays').color, '');                         // only #rrggbb
assert.equal(hasNewCalendars(colls, acct), false);
// just added (pick, nothing chosen yet): all checked to start, none "new"
const added = { ...acct, calendars: { mode: 'pick', on: [], known: [] } };
rows = calendarRows(colls, added);
assert.deepEqual(rows.map((r) => r.checked), [true, true, true, false]);
assert.ok(rows.every((r) => !r.isNew));
// the person chose Work and Home; Birthdays appeared later: unchecked and new
const chose = { ...acct, calendars: { mode: 'pick', on: [K(1), K(2)], known: [K(1), K(2), K(3)] } };
rows = calendarRows(colls, chose);
assert.deepEqual(rows.map((r) => [r.name, r.checked, r.isNew]), [['Birthdays', false, true], ['Home', true, false], ['Work', true, false], ['Reminders', false, false]]);
assert.equal(hasNewCalendars(colls, chose), true);
// saving: on = the checked ones (never the Reminders list), known = every one shown
const patch = pickPatch(rows, new Set([K(2), K(3), K(4)]));
assert.deepEqual(patch, { calendars: { mode: 'pick', on: [K(4), K(2)], known: [K(4), K(2), K(1), K(3)] } });
assert.equal(hasNewCalendars(colls, { ...acct, ...patch }), false);
assert.deepEqual(pickPatch(rows, new Set()).calendars.on, []);
// at most CAL_PICK_MAX keys
const many = Array.from({ length: 200 }, (_, i) => ({ key: i.toString(16).padStart(16, '0'), unsupported: false }));
assert.equal(pickPatch(many, new Set(many.map((r) => r.key))).calendars.on.length, CAL_PICK_MAX);

// Mail's sidebar: a row per thing synced
assert.deepEqual(paneServiceRows(acct, 'iCloud'), [{ kind: 'calendar', name: 'iCloud' }, { kind: 'contacts', name: 'iCloud' }]);
assert.deepEqual(paneServiceRows({ ...acct, card: false }, 'iCloud'), [{ kind: 'calendar', name: 'iCloud' }]);
assert.deepEqual(paneServiceRows({ ...acct, cal: false }, 'iCloud'), [{ kind: 'contacts', name: 'iCloud' }]);
assert.deepEqual(paneServiceRows({ ...acct, calendars: { mode: 'pick', on: [], known: [K(1)] } }, 'iCloud'), [{ kind: 'contacts', name: 'iCloud' }]);
assert.deepEqual(paneServiceRows({ id: 'm', kind: 'mail' }, 'x'), []);

// the same person's mail and calendars at the same provider
const ICLOUD = { name: 'iCloud', known: true, imap: { host: 'imap.mail.me.com' }, caldav: 'https://caldav.icloud.com/', carddav: 'https://contacts.icloud.com/' };
const providerOf = (addr) => (/@icloud\.com$/i.test(String(addr || '')) ? ICLOUD : { name: 'x', known: false });
const mail = { id: 'm1', kind: 'mail', email: 'Ana@icloud.com', user: 'ana@icloud.com' };
const contactsOnly = { id: 'c1', kind: 'dav', user: 'ana@icloud.com', url: 'https://contacts.icloud.com', cal: false, card: true };
assert.deepEqual(linkedAccounts([mail, acct], mail, providerOf), { mail, dav: { ...acct, user: 'ana@icloud.com' }, provider: ICLOUD });
assert.equal(linkedAccounts([mail, acct], acct, providerOf).mail, mail);
assert.equal(linkedAccounts([mail, contactsOnly], mail, providerOf).dav, contactsOnly);
assert.equal(linkedAccounts([mail], mail, providerOf).dav, null);
assert.equal(linkedAccounts([acct], acct, providerOf).mail, null);
assert.equal(linkedAccounts([mail, acct], { id: 'o', kind: 'mail', email: 'a@other.example' }, providerOf).provider, null);
assert.equal(linkedAccounts([mail, { ...acct, user: 'bob@icloud.com' }], mail, providerOf).dav, null);   // another person
assert.equal(linkedAccounts([], { ...acct, url: 'https://dav.example.test/' }, providerOf).provider, null);

// the migration: existing accounts keep syncing everything; idempotent
const old = [{ ...acct, name: 'iCloud — Calendars & Contacts' }, { id: 'r', kind: 'dav', name: 'dav.example.test', url: 'https://dav.example.test/' }, mail,
  { ...acct, id: 'p', calendars: { mode: 'pick', on: [K(1)], known: [K(1)] } }];
const m1 = migrateDavAccounts(old, presets);
assert.equal(m1.changed, true);
assert.deepEqual(m1.accounts[0].calendars, { mode: 'all' });
assert.equal(m1.accounts[0].name, 'iCloud');
assert.deepEqual(m1.accounts[1].calendars, { mode: 'all' });
assert.equal(m1.accounts[2], mail);
assert.equal(m1.accounts[3], old[3]);                         // already chosen: untouched
const m2 = migrateDavAccounts(m1.accounts, presets);
assert.equal(m2.changed, false);
assert.deepEqual(m2.accounts, m1.accounts);
assert.deepEqual(migrateDavAccounts([{ ...acct, calendars: { mode: 'weird' } }], presets).accounts[0].calendars, { mode: 'all' });

console.log('mail-services-model-test: ok');
