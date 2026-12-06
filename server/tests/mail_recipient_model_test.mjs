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

// (QA ws226, E1) an address typed in To, Cc or Bcc and left there (no Enter, no Tab: a click on Subject, Ctrl+S, the
// window closed) was in no draft. commitTyped: every complete address of the text becomes a recipient, the rest stays text.
eq(M.parseTyped('  "Olga Ruiz" <olga@friends.example> '), { name: 'Olga Ruiz', email: 'olga@friends.example' }, 'a name and an address');
eq(M.parseTyped('olga@friends.example'), { name: '', email: 'olga@friends.example' }, 'an address alone');
eq(M.commitTyped([], 'olga@friends.example'), { list: [{ name: '', email: 'olga@friends.example' }], rest: '' }, 'a whole address typed becomes a recipient');
eq(M.commitTyped([{ name: 'Ana', email: 'ana@x.example' }], ' olga@friends.example '), { list: [{ name: 'Ana', email: 'ana@x.example' }, { name: '', email: 'olga@friends.example' }], rest: '' }, 'after the ones already there');
eq(M.commitTyped([], 'olga@friends'), { list: [], rest: 'olga@friends' }, 'not an address yet: it stays text');
eq(M.commitTyped([], 'olga'), { list: [], rest: 'olga' }, 'a name being typed stays text');
eq(M.commitTyped([], ''), { list: [], rest: '' }, 'nothing typed');
eq(M.commitTyped([], '   '), { list: [], rest: '' }, 'only spaces');
eq(M.commitTyped([], 'a@x.example, b@y.example; nope'), { list: [{ name: '', email: 'a@x.example' }, { name: '', email: 'b@y.example' }], rest: 'nope' }, 'several: the whole ones in, the rest kept');
eq(M.commitTyped([], 'Olga Ruiz <olga@friends.example>'), { list: [{ name: 'Olga Ruiz', email: 'olga@friends.example' }], rest: '' }, 'a name with its address');
eq(M.commitTyped([{ name: '', email: 'Olga@Friends.example' }], 'olga@friends.example'), { list: [{ name: '', email: 'Olga@Friends.example' }], rest: '' }, 'already a recipient: not twice, and the text goes');
eq(M.commitTyped([], 'me <me@mine.example> <other@elsewhere.example>').list.length, 0, 'a text with two addresses in one piece is not guessed');
const list0 = [{ name: '', email: 'a@x.example' }];
ok(M.commitTyped(list0, 'zzz').list === list0, 'nothing committed: the same list (no change to save)');
eq(M.mergeTyped({ to: [], cc: [], bcc: [], subject: 's' }, { to: 'olga@friends.example', cc: 'x', bcc: '' }),
  { draft: { to: [{ name: '', email: 'olga@friends.example' }], cc: [], bcc: [], subject: 's' }, rest: { to: '', cc: 'x', bcc: '' }, changed: true, left: 'x' }, 'the three fields of a draft at once');
const d0 = { to: list0, cc: [], bcc: [] };
ok(M.mergeTyped(d0, { to: '', cc: '', bcc: '' }).draft === d0 && !M.mergeTyped(d0, {}).changed, 'nothing typed: the draft itself');
// (review 2026-12-05) Send with a typed address only in Cc: what Send checks and sends is the draft committed in that same
// call (sendCheck over mergeTyped's draft), never a later run with the draft as it was before the commit
{
  const r = M.mergeTyped({ to: [], cc: [], bcc: [], subject: 'Cc only' }, { to: '', cc: 'bob@friends.example', bcc: '' });
  eq(M.sendCheck(r.draft), { error: '', addr: '' }, 'an address typed only in Cc: ready to send');
  eq(r.draft.cc, [{ name: '', email: 'bob@friends.example' }], 'and it is in the draft that is sent');
  eq(M.sendCheck({ to: [], cc: [], bcc: [] }), { error: 'noRecipients', addr: '' }, 'no recipient at all');
  eq(M.sendCheck({ to: [], cc: [{ name: '', email: 'not-an-address' }], bcc: [] }), { error: 'badAddress', addr: 'not-an-address' }, 'a chip that is no address');
  eq(M.sendCheck({ to: [], cc: [], bcc: [{ name: '', email: 'c@z.example' }] }), { error: '', addr: '' }, 'Bcc alone is a recipient');
  eq(M.sendCheck(null), { error: 'noRecipients', addr: '' }, 'no draft');
}
console.log(`mail-recipient-model-test: ${pass} passed, ${fail} failed`);
process.exit(fail ? 1 : 0);
