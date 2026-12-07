// mail_safety_model_test.mjs — apps/mail/safetymodel.js: the scam warning banner, Show anyway, blocked senders, reports.
import assert from 'node:assert/strict';
import { verifiedText, signedState, safetyKey, isShown, blocks, banner, withShown, withBlocked, withoutBlocked, withReport, trackerNote, MAX_SHOWN, MAX_BLOCKED, MAX_REPORTS, REASON_ORDER } from '../../apps/mail/safetymodel.js';

let n = 0;
const ok = (c, m) => { assert.ok(c, m); n++; };
const eq = (a, b, m) => { assert.deepEqual(a, b, m); n++; };

const danger = { acct: 'a1', folder: 'INBOX', uid: 7, msgid: '<x@evil>', from: [{ name: 'PayPal', email: 'Svc@Evil.example' }], subject: 'Hi',
  safety: { level: 'danger', score: 8, reasons: ['first', 'brand', 'bogus', 'urgent'], verified: false, brand: 'paypal', domain: 'evil.example' } };

eq(safetyKey(danger), 'id:<x@evil>', 'key from the Message-ID');
eq(safetyKey({ acct: 'a', folder: 'F', uid: 3 }), 'a|F|3', 'key without a Message-ID');
ok(blocks({}, danger), 'danger blocks');
ok(!blocks({}, { ...danger, safety: { ...danger.safety, level: 'caution' } }), 'caution does not block');
ok(!blocks({}, { uid: 1 }), 'no safety: nothing blocked');
const b = banner({}, danger);
eq(b.reasons.map((r) => r.code), ['brand', 'urgent', 'first'], 'known reasons only, in order');
eq(b.reasons[0].params.brand, 'Paypal', 'brand capitalized');
eq(banner({}, { safety: { level: 'danger', reasons: ['new-domain'], young: 'new.example' } }).reasons[0].params.young, 'new.example', 'young domain param');
eq(banner({}, { safety: { level: 'none', reasons: [] } }), null, 'no banner for none');
const c1 = withShown({}, danger);
ok(isShown(c1, danger) && !blocks(c1, danger), 'show anyway unblocks');
ok(banner(c1, danger).shown, 'banner knows it was shown');
let big = {};
for (let i = 0; i < MAX_SHOWN + 20; i++) big = withShown(big, { msgid: `<m${i}>` });
eq(big.scamShown.length, MAX_SHOWN, 'shown list bounded');
ok(!isShown(big, { msgid: '<m0>' }) && isShown(big, { msgid: `<m${MAX_SHOWN + 19}>` }), 'oldest dropped');
const bl = withBlocked({}, ' Svc@Evil.example ');
eq(bl.blockedSenders, ['svc@evil.example'], 'blocked lower case');
eq(withBlocked(bl, 'svc@evil.example').blockedSenders.length, 1, 'no duplicates');
eq(withBlocked({}, 'not-an-address'), {}, 'not an address: unchanged');
eq(withoutBlocked(bl, 'SVC@evil.example').blockedSenders, [], 'unblock');
let bb = {};
for (let i = 0; i < 30; i++) bb = withBlocked(bb, `u${i}@x.example`);
ok(bb.blockedSenders.length === 30 && MAX_BLOCKED >= 30, 'blocked kept');
const r = withReport({}, danger, 1000);
eq(r.scamReports[0].reasons, ['first', 'brand', 'urgent'], 'report keeps known reasons');
eq(r.scamReports[0].from, 'svc@evil.example', 'report sender');
let rr = {};
for (let i = 0; i < MAX_REPORTS + 5; i++) rr = withReport(rr, danger, i);
eq(rr.scamReports.length, MAX_REPORTS, 'reports bounded');
eq(trackerNote({ html: { stats: { trackers: 2, tparams: 5, redirects: 1 } } }), { pixels: 2, params: 5, redirects: 1 }, 'tracker note');
eq(trackerNote({ html: { stats: { trackers: -1, tparams: 'x' } } }), { pixels: 0, params: 0, redirects: 0 }, 'bad stats are 0');
ok(REASON_ORDER.length === 21, 'every reason code of scam.h has a place');
// signatures: valid only for the From address and the whole message
const sm = (whole, email, status = 'valid') => signedState({ sig: { kind: 'pgp', whole }, from: [{ email: 'Ana@X.example' }] }, { status, email });
eq(sm(true, 'ana@x.example').key, 'mail.signed.validBy', 'valid: From address, whole message');
eq(sm(true, 'ANA@x.example').tone, 'ok', 'address case folded');
eq(sm(true, 'boss@bank.example').key, 'mail.signed.notSender', 'another address: not the sender');
eq(sm(true, '').key, 'mail.signed.noAddress', 'no address: never valid');
eq(sm(true, undefined).tone, 'warn', 'missing address: warning');
eq(sm(false, 'ana@x.example').key, 'mail.signed.partOnly', 'a signed part: never the whole message');
eq(sm(undefined, 'ana@x.example').key, 'mail.signed.partOnly', 'scope unknown: a part');
eq(sm(true, 'ana@x.example', 'invalid').tone, 'bad', 'invalid');
eq(sm(true, 'ana@x.example', 'unknown').key, 'mail.signed.unknownPgp', 'unknown key');
eq(signedState({ sig: { kind: 'smime', whole: true }, from: [] }, { status: 'valid', email: 'a@b.example' }).key, 'mail.signed.notSender', 'no From: not valid');
eq(signedState({ uid: 1 }, null), null, 'not signed');
// a clearsigned message signed as a whole shows only the verified text
const cm = (whole, mode = 'clear') => ({ sig: { kind: 'pgp', mode, whole }, text: 'RAW' });
eq(verifiedText(cm(true), { status: 'valid', body: 'hello' }), 'hello', 'verified body shown');
eq(verifiedText(cm(true), { status: 'unknown', body: 'hello' }), null, 'not valid: raw part');
eq(verifiedText(cm(false), { status: 'valid', body: 'hello' }), null, 'a part: raw');
eq(verifiedText(cm(true, 'detached'), { status: 'valid', body: 'x' }), null, 'only clearsigned');
eq(verifiedText(cm(true), { status: 'valid' }), null, 'no body: raw');
console.log(`mail-safety-model-test: ${n} checks ok`);
