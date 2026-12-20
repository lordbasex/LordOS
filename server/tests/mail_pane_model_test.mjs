// Mail's folder pane (apps/mail/panemodel.js), from server/: node tests/mail_pane_model_test.mjs
import assert from 'node:assert/strict';
import { RAIL, favoriteRows, unifiedRows, paneAccounts, sameSrc, orphanSettings } from '../../apps/mail/panemodel.js';

const folders = [
  { id: 'a1', name: 'Work', folders: [{ name: 'INBOX', special: 'inbox', unread: 4 }, { name: 'Sent', special: 'sent', unread: 2 },
    { name: 'Drafts', special: 'drafts', total: 3, unread: 0 }, { name: 'Projects', special: '', unread: 9 }] },
  { id: 'a2', name: 'Home', folders: [{ name: 'INBOX', special: 'inbox', unread: 1 }, { name: 'Drafts', special: 'drafts', total: 1 }] },
  { id: 'a3', name: 'Odd', folders: [{ name: 'Sent', special: 'sent', noselect: true }] },
];

assert.deepEqual(RAIL, ['mail', 'calendar', 'contacts', 'tasks']);
assert.deepEqual(favoriteRows().map((r) => r.src), [{ kind: 'unified', filter: 'unread' }, { kind: 'unified', filter: 'flagged' }]);

// every account: Inbox counts unread mail, Sent nothing, Drafts every draft
const all = unifiedRows(folders, null);
assert.deepEqual(all.map((r) => [r.key, r.count]), [['all:inbox', 5], ['all:sent', 0], ['all:drafts', 4]]);
assert.deepEqual(all[1].src, { kind: 'unified', folder: 'sent' });
// a profile with Home only: no Sent row (Home has none), its own counts
const home = unifiedRows(folders, ['a2']);
assert.deepEqual(home.map((r) => [r.key, r.count]), [['all:inbox', 1], ['all:drafts', 1]]);
// a profile with nothing that has an inbox: Inbox still shows, empty
assert.deepEqual(unifiedRows(folders, ['a3']).map((r) => [r.key, r.count]), [['all:inbox', 0]]);
assert.deepEqual(unifiedRows(null, null).map((r) => r.key), ['all:inbox']);
// Scheduled only when Stage 2 asks for it
assert.ok(!all.some((r) => r.key === 'all:scheduled'));
assert.equal(unifiedRows(folders, null, { scheduled: { count: 2 } }).at(-1).key, 'all:scheduled');
// the accounts the pane lists
assert.deepEqual(paneAccounts(folders, ['a2', 'a1']).map((a) => a.id), ['a1', 'a2']);
assert.deepEqual(paneAccounts(folders, []).map((a) => a.id), []);
assert.equal(paneAccounts(folders, null).length, 3);

// the same list, whatever the defaults
assert.ok(sameSrc({ kind: 'unified' }, { kind: 'unified', folder: 'inbox' }));
assert.ok(!sameSrc({ kind: 'unified' }, { kind: 'unified', folder: 'sent' }));
assert.ok(!sameSrc({ kind: 'unified' }, { kind: 'unified', filter: 'unread' }));
assert.ok(sameSrc({ kind: 'folder', acct: 'a1', folder: 'INBOX' }, { kind: 'folder', acct: 'a1', folder: 'INBOX' }));
assert.ok(!sameSrc({ kind: 'folder', acct: 'a1', folder: 'INBOX' }, { kind: 'folder', acct: 'a2', folder: 'INBOX' }));
assert.ok(sameSrc(null, null) && !sameSrc(null, { kind: 'unified' }));

// (GitHub #482) the Settings window goes with the last main window; compose windows and other apps' windows stay
const W = (id, args, app = 'mail') => ({ id, app, args });
assert.deepEqual(orphanSettings([W('mail#2', { settings: 'general' })]), ['mail#2']);
assert.deepEqual(orphanSettings([W('mail', null), W('mail#2', { settings: 'general' })]), []);
assert.deepEqual(orphanSettings([W('mail#3', { compose: true }), W('mail#2', { settings: 'security' })]), ['mail#2']);
assert.deepEqual(orphanSettings([W('mail#3', { compose: {} })]), []);
assert.deepEqual(orphanSettings([W('settings', { settings: 'x' }, 'settings'), W('files', null, 'files')]), []);
assert.deepEqual(orphanSettings(null), []);

console.log('mail-pane-model-test: ok');
