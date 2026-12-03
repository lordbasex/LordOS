// mail_save_model_test.mjs — apps/mail/savemodel.js: a save of Mail's accounts file from the Settings window that
// lord-server refuses (an AI agent's input) or that fails is reported, never swallowed, and answers false so the form
// keeps what was typed (QA ws216). Prints "mail-save-model-test: N passed, M failed"; exits 1 on a failure.
import { trySave, isRefused } from '../../apps/mail/savemodel.js';

let pass = 0, fail = 0;
const ok = (c, m) => { if (c) pass++; else { fail++; console.log(`FAIL ${m}`); } };
const err = (code) => Object.assign(new Error(code), { code });

const said = [];
const report = (e) => said.push(e);

// a save that goes well: true, and it clears what an earlier one said
ok(await trySave(() => {}, report) === true && said.length === 1 && said[0] === null, 'a save that went well answers true and reports nothing');
ok(await trySave(async () => 'whatever', report) === true && said[1] === null, 'a promise that resolves too');

// mailConfig.save throws (lord.mail.saveConfig refused): told, false
said.length = 0;
ok(await trySave(() => { throw err('hands.refused'); }, report) === false, 'a refused save answers false');
ok(said.length === 1 && said[0].code === 'hands.refused' && isRefused(said[0]), 'and its error is reported once, as a refusal');
// mailAccounts.update is async: it rejects
said.length = 0;
ok(await trySave(async () => { throw err('hands.refused'); }, report) === false && said.length === 1 && isRefused(said[0]), 'a rejected promise is the same refusal');
// another failure
said.length = 0;
ok(await trySave(() => { throw err('sys.writeFailed'); }, report) === false && said[0].code === 'sys.writeFailed' && !isRefused(said[0]), 'another failure is reported, and is not a refusal');
// something thrown that is no error at all
said.length = 0;
ok(await trySave(() => { throw undefined; }, report) === false && said[0] instanceof Error, 'nothing thrown still reports an error');
// the save starts before trySave returns (a switch must not wait a turn to write)
let started = false;
const p = trySave(() => { started = true; }, () => {});
ok(started === true, 'the save runs at once');
await p;
// the form: cleared only on true
let field = 'boss@example.invalid';
if (await trySave(() => { throw err('hands.refused'); }, () => {})) field = '';
ok(field === 'boss@example.invalid', 'a refused save keeps what was typed');
if (await trySave(() => {}, () => {})) field = '';
ok(field === '', 'a saved one clears it');

ok(isRefused({ message: 'hands.refused' }) && !isRefused(null) && !isRefused({}) && !isRefused(err('hands')), 'isRefused: the code, or the code as the message');

console.log(`mail-save-model-test: ${pass} passed, ${fail} failed`);
process.exit(fail ? 1 : 0);
