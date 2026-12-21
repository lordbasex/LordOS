// mail_action_model_test.mjs — apps/mail/actionmodel.js: the message that takes the place of one that leaves, and the
// words for a change the server did not make. Prints "mail-action-model-test: N passed, M failed"; exits 1 on a failure.
import { successor, sameMessage, failure, isUnread, withRead, openedRead } from '../../apps/mail/actionmodel.js';

let pass = 0, fail = 0;
const ok = (c, m) => { if (c) pass++; else { fail++; console.log(`FAIL ${m}`); } };
const eq = (a, b, m) => ok(JSON.stringify(a) === JSON.stringify(b), `${m}: ${JSON.stringify(a)} != ${JSON.stringify(b)}`);

// a list of three: the neighbour function of List.jsx / Grid.jsx
const items = [{ acct: 'a', folder: 'INBOX', uid: 3 }, { acct: 'a', folder: 'INBOX', uid: 2 }, { acct: 'a', folder: 'INBOX', uid: 1 }];
const keyOf = (it) => `${it.acct}|${it.folder}|${it.uid}`;
const neighbour = (key, d) => { const i = items.findIndex((it) => keyOf(it) === key); const n = i < 0 ? null : items[i + d]; return n ? { it: n, i: i + d } : null; };
eq(successor(neighbour, keyOf(items[0]))?.uid, 2, 'the next one down the list');
eq(successor(neighbour, keyOf(items[1]))?.uid, 1, 'from the middle: down');
eq(successor(neighbour, keyOf(items[2]))?.uid, 2, 'the last one: the one above');
eq(successor(neighbour, 'a|INBOX|99'), null, 'not in the list: nothing');
eq(successor((k, d) => (d === 1 ? null : null), keyOf(items[0])), null, 'a list of one: nothing');
eq(successor(null, keyOf(items[0])), null, 'no list yet');
eq(successor(neighbour, null), null, 'nothing selected');

ok(sameMessage({ acct: 'a', folder: 'INBOX', uid: 1, n: 3 }, { acct: 'a', folder: 'INBOX', uid: 1 }), 'the same message, whatever else it carries');
ok(!sameMessage({ acct: 'a', folder: 'INBOX', uid: 1 }, { acct: 'a', folder: 'Sent', uid: 1 }) && !sameMessage({ acct: 'a', folder: 'INBOX', uid: 1 }, { acct: 'b', folder: 'INBOX', uid: 1 }), 'another folder or account is another message');
ok(!sameMessage(null, items[0]) && !sameMessage(items[0], undefined), 'nothing is not a message');

const err = (code, detail) => Object.assign(new Error(detail || code), { code });
eq(failure(err('offline', 'connection lost')), { key: 'mail.action.failedOffline', args: {} }, 'no connection has its own words');
eq(failure(err('server', 'NO [CANNOT] The mailbox is read-only')), { key: 'mail.action.failed', args: { reason: 'NO [CANNOT] The mailbox is read-only' } }, 'the server\'s words');
eq(failure(err('server', '')), { key: 'mail.action.failed', args: { reason: 'server' } }, 'no text: the code');
eq(failure(err('no-folder')), { key: 'mail.action.failed', args: { reason: 'no-folder' } }, 'a code alone');
eq(failure(err('hands.refused', '')), { key: 'mail.crypto.err.hands', args: {} }, 'an agent refused: person-only words, not the server (RC1-08)');
eq(failure(err('hands.refused', 'hands.refused')), { key: 'mail.crypto.err.hands', args: {} }, 'an agent refused: never the raw code');
eq(failure({ message: 'hands.refused' }), { key: 'mail.crypto.err.hands', args: {} }, 'an agent refused, as a message');
eq(failure(null), { key: 'mail.action.failedPlain', args: {} }, 'nothing known');
eq(failure({}), { key: 'mail.action.failedPlain', args: {} }, 'an empty error');
const hostile = failure(err('server', `NO line one\r\nline two\u0000\u001b[31m ${'x'.repeat(400)}`));
ok(hostile.key === 'mail.action.failed' && !/[\u0000-\u001f]/.test(hostile.args.reason) && hostile.args.reason.length <= 160 && hostile.args.reason.startsWith('NO line one line two'), 'the server\'s text: one clean line, cut');

// Read / Unread on the open message (QA ws216): opening marks it read, and the selection must learn it
const fresh = { acct: 'a', folder: 'INBOX', uid: 7, seen: false };
ok(isUnread(fresh), 'an unseen message is unread: the command marks it read');
const opened = openedRead(fresh);
ok(opened.seen === true && !isUnread(opened) && opened.uid === 7 && fresh.seen === false, 'after opening marked it read, the command marks it unread (and the selection it came from is untouched)');
ok(isUnread(withRead(opened, false)) && withRead(opened, false).seen === false, 'Read / Unread on a read message: unread');
ok(!isUnread(withRead(fresh, true)), 'and on an unread one: read');
ok(isUnread(withRead(withRead(opened, false), !false)) === false, 'a refusal puts it back');
// a conversation: unreadN counts its unread messages
const conv = { acct: 'a', folder: 'INBOX', uid: 9, seen: true, unreadN: 2 };
ok(isUnread(conv), 'a conversation with unread messages is unread whatever its last message says');
eq(openedRead(conv).unreadN, 1, 'opening one of them: one less');
eq(openedRead({ ...conv, unreadN: 0 }).unreadN, 0, 'never below none');
eq([withRead(conv, true).unreadN, withRead(conv, false).unreadN], [0, 1], 'the command: all read, or one unread');
ok(!('unreadN' in withRead(fresh, true)) && !('unreadN' in openedRead(fresh)), 'a single message never gets a count');
ok(isUnread(null) === false && isUnread(undefined) === false, 'nothing selected is not unread');

console.log(`mail-action-model-test: ${pass} passed, ${fail} failed`);
process.exit(fail ? 1 : 0);
