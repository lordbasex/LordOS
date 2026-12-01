// mail_fluid_scene.mjs — a scene of tests/textfield_menu_test.mjs (not run by itself): Mail's window over the made-up
// lord-maild of tests/mail_window_scene/pre.js, for the changes of a mailbox the window shows before the server has
// made them (apps/mail/actionmodel.js, Main.jsx `change` and `leave`). The fake holds an answer back as a server busy
// with a long sync does (fail.hold) and refuses like a read-only mailbox (release(false), fail.refuse): a deleted
// message is out of the list and the next one is open while the answer is still on its way; a refusal brings the row
// back and says why over the list; archive, move to Junk, flag, pin and read/unread behave the same way, in the three
// panes and in the grid. Prints "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import { enableShellLayers } from '../../sdk/layers.js';
import { AppWindowContext } from '../../sdk/components.jsx';
import { MailMain } from '../../apps/mail/Main.jsx';
import { setMailPref } from '../../apps/mail/prefs.js';
import { mailLabels } from '../../apps/mail/Labels.jsx';
import mailEn from '../../assets/locales/en/mail.json';
import calEn from '../../assets/locales/en/calendar.json';
import remEn from '../../assets/locales/en/reminders.json';
import contactsEn from '../../assets/locales/en/contacts.json';
import filesEn from '../../assets/locales/en/files.json';

const { texts, parents, removed } = globalThis.__lordTest;
const fake = globalThis.__mailFake;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 30)); for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); };
const settle = async () => { await new Promise((r) => setTimeout(r, 450)); await flush(); await flush(); };    // 'changed' events are read after 400 ms
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const CATS = { mail: mailEn, calendar: calEn, reminders: remEn, contacts: contactsEn, files: filesEn };
const shellCatalog = lord.locale.catalog;
lord.locale.catalog = (lang, ns) => (lang === 'en' && CATS[ns] ? JSON.stringify(CATS[ns]) : shellCatalog(lang, ns));

const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const nodes = (s) => [...texts].filter(([id, x]) => String(x) === s && inTree(id)).map(([id]) => id);
const shown = (s) => nodes(s).length > 0;
const click = async (id) => { __lordEvent('down', id, 2, 2, 0); __lordEvent('up', id, 2, 2, 0); await flush(); };
const clickText = async (s, done, k = 0) => { let n = nodes(s)[k]; for (let i = 0; n && i < 6 && !done(); i++, n = parents.get(n)) await click(n); };
const key = async (name, chr = '', flags = 0) => { __lordKey(0, 1, name, chr, (chr || name).toLowerCase(), flags); __lordKey(0, 0, name, '', '', flags); await flush(); };
const ctrl = 2;
const reqs = (op) => fake.reqs.filter((r) => r.op === op);
const last = (op) => reqs(op).at(-1);
const msg = (uid) => fake.msgs.find((m) => m.uid === uid);
const open = async (subject, uid) => { await clickText(subject, () => last('open')?.uid === uid); await flush(); };
const noticeOf = (reason) => mailEn['action.failed'].replace('{reason}', reason);

enableShellLayers();
mailLabels.set((x) => ({ ...x, labels: x.labels.map((l) => ({ ...l, pane: false })) }));
setMailPref('reading', 'right');
setMailPref('myDay', false);
setMailPref('focused', false);
await flush();
// the window has the keyboard (❖E, Delete)
rt.render(h(rt.View, { style: { width: 1920, height: 1080 } }, h(AppWindowContext.Provider, { value: { id: 'mail', focused: true, args: null } }, h(MailMain))));
await new Promise((r) => setTimeout(r, 900));          // the window measures itself every 400 ms
await settle();

// the list: the pinned one first, then by date: 1000 "Migration proposal", 1001, 1002, 1003…
const S = { 1000: 'Migration proposal', 1001: 'Your subscription was paid', 1002: 'Dinner on Friday?', 1003: 'This week’s offers', 1004: 'Build #812 passed' };
check('the list shows the newest messages', Object.values(S).every(shown), Object.values(S).filter((x) => !shown(x)).join('|'));

// ---- delete: gone and the next one open before the server answers ----
await open(S[1000], 1000);
check('a message is open', last('open')?.uid === 1000 && nodes(S[1000]).length >= 2, `${nodes(S[1000]).length}`);
fake.fail.hold = ['delete'];
const lists0 = reqs('list').length;
await key('Delete');
check('Delete asks lord-maild for it', last('delete')?.acct === 'w1' && JSON.stringify(last('delete')?.uids) === '[1000]', JSON.stringify(last('delete')));
check('the answer has not come', fake.held.length === 1);
check('the row is out of the list at once', !shown(S[1000]), `${nodes(S[1000]).length}`);
check('the list was read again without waiting', reqs('list').length > lists0);
check('the next message is open at once', last('open')?.uid === 1001 && nodes(S[1001]).length >= 2, JSON.stringify(last('open')));
check('nothing is said while it is on its way', !shown(noticeOf('NO [CANNOT] The mailbox is read-only')));
fake.release(true);
await settle();
check('done by the server: still gone, nothing said', !shown(S[1000]) && !msg(1000) && ![...texts.values()].some((x) => /did not make that change/.test(String(x))));

// ---- delete refused: the row comes back and the window says why ----
await key('Delete');                                    // 1001, the one open now
check('the second delete: out at once, the next one open', !shown(S[1001]) && last('open')?.uid === 1002 && fake.held.length === 1, `${shown(S[1001])} ${last('open')?.uid}`);
fake.release(false);
await settle();
check('refused: the row is back in the list', shown(S[1001]) && !!msg(1001) && !msg(1001).leaving);
check('refused: the reason is said over the list', shown(noticeOf('NO [CANNOT] The mailbox is read-only')), [...texts.values()].filter((x) => /change/.test(String(x))).join('|'));
check('refused: the message opened meanwhile stays open', nodes(S[1002]).length >= 2);
await clickText(noticeOf('NO [CANNOT] The mailbox is read-only'), () => !shown(noticeOf('NO [CANNOT] The mailbox is read-only')));
check('a click dismisses the notice', !shown(noticeOf('NO [CANNOT] The mailbox is read-only')));

// ---- no connection has its own words ----
fake.fail.refusal = 'offline'; fake.fail.refusalText = 'connection lost';
await open(S[1001], 1001);
await key('Delete');
fake.release(false);
await settle();
check('offline: said in the person\'s words, the row back', shown(mailEn['action.failedOffline']) && shown(S[1001]) && !shown(noticeOf('connection lost')));
fake.fail.refusal = ''; fake.fail.refusalText = '';
fake.fail.hold = [];

// ---- archive (❖E) and Junk: the same, as a move ----
fake.fail.hold = ['move'];
await open(S[1003], 1003);
await key('e', 'e', ctrl);
check('archive: a move to the account\'s Archive', last('move')?.to === 'Archive' && JSON.stringify(last('move')?.uids) === '[1003]', JSON.stringify(last('move')));
check('archive: out of the list and the next one open before the answer', !shown(S[1003]) && fake.held.length === 1 && last('open')?.uid === 1004, `${shown(S[1003])} ${last('open')?.uid}`);
fake.release(true);
await settle();
check('archive done: the message is in Archive', msg(1003)?.folder === 'Archive' && !shown(S[1003]));
fake.fail.hold = [];
fake.fail.refuse = ['move'];
await key('e', 'e', ctrl);                         // 1004, refused at once
await settle();
check('archive refused: back in the list, and said', shown(S[1004]) && msg(1004).folder === 'INBOX' && shown(noticeOf('NO [CANNOT] The mailbox is read-only')));
fake.fail.refuse = [];

// ---- the marks: at once, and back when refused ----
await open('Budget review', 1005);                      // read already: nothing marks it by itself
await settle();
const seenReqs = () => reqs('flag').filter((r) => r.uids?.[0] === 1005);
fake.fail.hold = ['flag'];
const lists1 = reqs('list').length;
await clickText(mailEn.markUnreadShort, () => seenReqs().length > 0);
check('Read / Unread asks for it', JSON.stringify(seenReqs().at(-1)?.remove) === '["seen"]' && fake.held.length === 1, JSON.stringify(seenReqs()));
check('unread at once: the list is read again before the answer', msg(1005).seen === false && reqs('list').length > lists1);
fake.release(false);
await settle();
check('refused: read again, and said', msg(1005).seen === true && shown(noticeOf('NO [CANNOT] The mailbox is read-only')));
fake.fail.hold = [];

// ---- the grid layout: the message open in place leaves the same way ----
setMailPref('reading', 'grid');
await settle();
fake.fail.hold = ['delete'];
const before = fake.msgs.filter((m) => !m.leaving).length;
const deletes = reqs('delete').length;
await key('Delete');
check('grid: the message leaves before the answer', reqs('delete').length === deletes + 1 && fake.held.length === 1 && fake.msgs.filter((m) => !m.leaving).length === before - 1 && last('delete')?.uids?.[0] === 1005, JSON.stringify(last('delete')));
check('grid: the next one takes its place', last('open')?.uid !== 1005, JSON.stringify(last('open')));
fake.release(false);
await settle();
check('grid: refused, the message is back', !!msg(1005) && !msg(1005).leaving && fake.msgs.filter((m) => !m.leaving).length === before);
fake.fail.hold = [];
process.exit(0);
