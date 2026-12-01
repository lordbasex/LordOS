// mail_ribbon_options_test.mjs — apps/mail/ribbon/optionsmodel.js: the compose ribbon's options of a draft
import { normalizeOptions, replyToOk, toggleImportance, toggleFlag, toggleField, setReplyTo, requestOptions, activeOptionKeys } from '../../apps/mail/ribbon/optionsmodel.js';

let fails = 0, checks = 0;
const ok = (c, m) => { checks++; if (!c) { fails++; console.log('FAIL', m); } };
const eq = (a, b, m) => ok(JSON.stringify(a) === JSON.stringify(b), `${m}: ${JSON.stringify(a)} != ${JSON.stringify(b)}`);

const EMPTY = { importance: null, replyTo: '', show: { cc: false, bcc: false, from: false, replyTo: false }, readReceipt: false, deliveryReceipt: false, noReactions: false };
for (const bad of [undefined, null, 7, 'x', [], [1], { importance: 'urgent', readReceipt: 'true', noReactions: 1, replyTo: 7, show: 'all', other: 1 }]) eq(normalizeOptions(bad), EMPTY, 'normalize hostile');
eq(normalizeOptions({ importance: 'low', readReceipt: true, show: { bcc: true, x: true } }), { ...EMPTY, importance: 'low', readReceipt: true, show: { ...EMPTY.show, bcc: true } }, 'normalize keeps the known');

// importance: a toggle, one at a time
eq(toggleImportance(null, 'high').importance, 'high', 'high on');
eq(toggleImportance({ importance: 'high' }, 'high').importance, null, 'high off');
eq(toggleImportance({ importance: 'high' }, 'low').importance, 'low', 'high to low');
eq(toggleImportance({ importance: 'low' }, 'urgent').importance, 'low', 'unknown changes nothing');
ok(toggleImportance({ readReceipt: true }, 'high').readReceipt === true, 'importance keeps the rest');

// flags
eq(toggleFlag(null, 'readReceipt').readReceipt, true, 'flag on');
eq(toggleFlag({ readReceipt: true }, 'readReceipt').readReceipt, false, 'flag off');
eq(toggleFlag({}, 'importance'), EMPTY, 'not a flag');
eq(toggleFlag({}, '__proto__'), EMPTY, 'not a flag either');

// fields
eq(toggleField(null, 'bcc').show, { ...EMPTY.show, bcc: true }, 'show bcc');
eq(toggleField({ show: { replyTo: true }, replyTo: 'a@b.c' }, 'replyTo'), { ...EMPTY }, 'hiding Reply-To drops its address');
eq(toggleField({ replyTo: 'a@b.c' }, 'replyTo').replyTo, 'a@b.c', 'showing it keeps one');
eq(toggleField({}, 'subject'), EMPTY, 'not a field');
eq(setReplyTo({}, '  a@b.c ').replyTo, 'a@b.c', 'trimmed');
eq(setReplyTo({ replyTo: 'a@b.c' }, null).replyTo, '', 'cleared');

// the address rule is lord-maild's
for (const good of ['a@b.c', 'ana.perez+x@example.org', 'ñ@example.org']) ok(replyToOk(good), `ok ${good}`);
for (const bad of ['', 'noat', '@b.c', 'a@', 'a@b@c', 'a b@c.d', 'a@b.c\r\nBcc: x@y.z', 'a@b.c\n', '<a@b.c>', 'a@b.c,d@e.f', 'a@b.c;d@e.f', '"a"@b.c', 'a\\@b.c', 'a@b.c\t', ' a@b.c',
  'a@b.c\u007f', 'a'.repeat(251) + '@b.c', null, 7, {}]) ok(!replyToOk(bad), `refused ${JSON.stringify(bad)}`);
ok(replyToOk('a'.repeat(250) + '@b.c'), '254 bytes fit');
ok(!replyToOk('ñ'.repeat(126) + '@b.c'), 'bytes, not characters');

// the request: only what says something, never `show`, never a bad Reply-To
eq(requestOptions(null), null, 'nothing');
eq(requestOptions({ show: { cc: true, bcc: true }, replyTo: 'not an address', importance: 'x' }), null, 'still nothing');
eq(requestOptions({ importance: 'high', readReceipt: true, deliveryReceipt: true, noReactions: true, replyTo: 'r@example.net', show: { replyTo: true }, other: 1 }),
  { importance: 'high', readReceipt: true, deliveryReceipt: true, noReactions: true, replyTo: 'r@example.net' }, 'all of them');
eq(requestOptions({ importance: 'low', replyTo: 'a@b.c\r\nBcc: e@x.y' }), { importance: 'low' }, 'no injection through Reply-To');
eq(activeOptionKeys({ importance: 'low', noReactions: true, replyTo: 'a@b.c' }), ['importanceLow', 'noReactions', 'replyTo'], 'active keys');
eq(activeOptionKeys(null), [], 'no active keys');

console.log(`mail-ribbon-options-test: ${checks - fails}/${checks} checks passed`);
process.exit(fails ? 1 : 0);
