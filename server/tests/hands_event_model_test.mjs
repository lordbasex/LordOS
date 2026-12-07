// hands_event_model_test.mjs — sdk/handseventmodel.js and sdk/handsevent.js: an app's event for Hands' events bus is a
// closed word and a detail of numbers and words; the sender pauses while Hands isn't recording and never throws.
// Prints "FAIL …"; exits 1 on a failure.
import * as M from '../../sdk/handseventmodel.js';
let pass = 0, fail = 0;
const ok = (c, m) => { if (c) pass++; else { fail++; console.log(`FAIL ${m}`); } };
const eq = (a, b, m) => ok(JSON.stringify(a) === JSON.stringify(b), `${m}: ${JSON.stringify(a)} != ${JSON.stringify(b)}`);

eq(M.eventWord('sync-finished'), 'sync-finished', 'a word');
for (const bad of ['', 'Sync', 'a b', 'a=b', 'a,b', 'x'.repeat(32), 'ñ', 'a\n', 3, null, undefined, {}]) eq(M.eventWord(bad), '', `not a word: ${JSON.stringify(bad)}`);

eq(M.eventDetail({ count: 3, to: 'trash' }), 'count=3,to=trash', 'numbers and words');
eq(M.eventDetail({ count: 3.9 }), 'count=3', 'a number is floored');
eq(M.eventDetail({ count: -4 }), 'count=0', 'never below zero');
eq(M.eventDetail({ count: 1e12 }), 'count=999999', 'never above the bound');
eq(M.eventDetail({ count: NaN, n: Infinity }), '', 'not a finite number: the key is dropped');
eq(M.eventDetail({ subject: 'Hello there', from: 'ana@example.com', why: 'auth' }), 'why=auth', 'what looks like content drops its key');
eq(M.eventDetail({ 'Bad Key': 1, ok: 2 }), 'ok=2', 'a key outside the alphabet is dropped');
eq(M.eventDetail({ a: 1, b: 2, c: 3, d: 4, e: 5 }), 'a=1,b=2,c=3,d=4', 'four keys at most');
eq(M.eventDetail({ on: true, list: [1], o: {}, u: undefined, z: null }), '', 'no booleans, lists or objects');
for (const none of [null, undefined, 'x', 3]) eq(M.eventDetail(none), '', 'no detail');

eq(M.backoff(0, 1, 1000), 1000 + M.EVENT_OFF_MS, 'Hands off: a pause');
eq(M.backoff(500, 0, 1000), 500, 'recorded: no pause');
eq(M.backoff(500, -1, 1000), 500, 'refused: no pause');

// the sender, against a fake lord
const realNow = Date.now;
let now = 10000;
Date.now = () => now;
const sent = [];
let answer = 0;
globalThis.lord = { appId: 'mail', broker: { handsEvent: (k, d) => { sent.push(['broker', k, d]); return answer; } } };
const { handsEvent } = await import('../../sdk/handsevent.js');
ok(handsEvent('mail', 'messages-moved', { count: 2, to: 'trash' }) === true, 'recorded');
eq(sent.pop(), ['broker', 'messages-moved', 'count=2,to=trash'], 'an isolated app: the broker, and no app name of its own');
ok(handsEvent('mail', 'Bad Kind') === false && sent.length === 0, 'a kind outside the alphabet is never sent');
answer = 1;
ok(handsEvent('mail', 'draft-saved') === false && sent.length === 1, 'Hands off: sent once');
sent.length = 0;
now += M.EVENT_OFF_MS - 1;
handsEvent('mail', 'draft-saved');
ok(sent.length === 0, 'and nothing more for two seconds');
now += 2;
answer = 0;
ok(handsEvent('mail', 'draft-saved') === true && sent.length === 1, 'then again');
sent.length = 0;
answer = -2;
handsEvent('mail', 'draft-saved'); handsEvent('mail', 'draft-saved');
ok(sent.length === 2, 'limited or refused: no pause (lord-server decides)');
sent.length = 0;
globalThis.lord = { hands: { appEvent: (a, k, d) => { sent.push(['shell', a, k, d]); return 0; } } };
ok(handsEvent('files', 'folder-loaded', { count: 7, place: 'home' }) === true, 'the desktop\'s own app');
eq(sent.pop(), ['shell', 'files', 'folder-loaded', 'count=7,place=home'], 'lord.hands.appEvent with its app');
ok(handsEvent('Files!', 'folder-loaded') === false && sent.length === 0, 'an app name outside the alphabet is never sent');
globalThis.lord = { hands: { appEvent: () => { throw new Error('boom'); } } };
ok(handsEvent('files', 'folder-failed') === false, 'a native that throws: false, never an exception');
globalThis.lord = {};
ok(handsEvent('files', 'folder-failed') === false, 'no native (a community theme\'s restricted lord): nothing');
delete globalThis.lord;
ok(handsEvent('files', 'folder-failed') === false, 'no lord at all (a test): nothing');
Date.now = realNow;

// QA ws219 (EV-1): an event says something happened; the same thing read again is not news
{
  const memo = {};
  ok(M.isNews(memo, 'inbox|14864') === true, 'the first time is news');
  let again = 0;
  for (let i = 0; i < 100; i++) if (M.isNews(memo, 'inbox|14864')) again++;
  eq(again, 0, 'a hundred reloads of the same list: not one event');
  ok(M.isNews(memo, 'inbox|14865') === true, 'another count is news');
  ok(M.isNews(memo, 'sent|14865') === true, 'another view is news');
  ok(M.isNews(memo, 'inbox|14865') === true, 'back to the first view: news again');
  M.forget(memo);
  ok(M.isNews(memo, 'inbox|14865') === true, 'not recorded (Hands was off): told again next time');
  ok(M.isNews(null, 'x') === false, 'no memo: nothing');
}

console.log(`hands-event-model-test: ${pass} passed, ${fail} failed`);
process.exit(fail ? 1 : 0);
