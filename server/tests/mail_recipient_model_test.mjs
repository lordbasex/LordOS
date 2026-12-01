// mail_recipient_model_test.mjs — apps/mail/recipientmodel.js: the address typed whole wins, and a name that looks like
// an address is never shown. Prints "ok …" / "FAIL …"; exits 1 on a failure.
import * as M from '../../apps/mail/recipientmodel.js';
let pass = 0, fail = 0;
const ok = (c, m) => { if (c) pass++; else { fail++; console.log(`FAIL ${m}`); } };
const eq = (a, b, m) => ok(JSON.stringify(a) === JSON.stringify(b), `${m}: ${JSON.stringify(a)} != ${JSON.stringify(b)}`);

const trap = { name: 'me <me@mine.example>', email: 'other@elsewhere.example', src: 'seen' };
eq(M.recipientName(trap), '', 'a name with an address in it is no name');
eq(M.recipientLabel(trap), 'other@elsewhere.example', 'the chip says where the message really goes');
eq(M.recipientLabel({ name: 'Ana Gómez', email: 'ana@example.com' }), 'Ana Gómez <ana@example.com>', 'a real name keeps its address beside it');
eq(M.recipientLabel({ name: '', email: 'ana@example.com' }), 'ana@example.com', 'no name: the address');
eq(M.recipientName({ name: 'a@b', email: 'x@y.example' }), '', 'an @ alone is enough');
eq(M.recipientName({ name: 'x > y', email: 'x@y.example' }), '', 'angle brackets too');

const s = M.recipientSuggestions('me@mine.example', [trap, { name: 'Me', email: 'ME@mine.example' }], []);
eq(s[0], { name: 'Me', email: 'ME@mine.example' }, 'the typed address first, merged with its own entry');
eq(s[1], { ...trap, name: '' }, 'the look-alike after it, without its false name');
eq(M.recipientSuggestions('me@mine.example', [trap], [])[0], { name: '', email: 'me@mine.example' }, 'typed whole and unknown: itself first');
eq(M.recipientSuggestions('me@mine', [trap], []).length, 1, 'not an address yet: only what was found');
eq(M.recipientSuggestions('me@mine.example', [trap], [{ email: 'Me@Mine.example' }]).map((x) => x.email), ['other@elsewhere.example'], 'already a recipient: not offered again');
eq(M.recipientSuggestions('x', [{ name: 'Bad', email: 'not an address' }, null, {}], []), [], 'junk entries are left out');
eq(M.recipientSuggestions('a', Array.from({ length: 20 }, (_, i) => ({ name: '', email: `a${i}@many.example` })), []).length, 8, 'at most eight');
console.log(`mail-recipient-model-test: ${pass} passed, ${fail} failed`);
process.exit(fail ? 1 : 0);
