// Mail merge (apps/mail/mergemodel.js, the ribbon's Options → Mail merge), from server/: node tests/mail_merge_model_test.mjs
import assert from 'node:assert/strict';
import {
  parseTable, fromRecipients, addressField, nameField, mergeRecipients, placeholders, usedFields, renderText, renderDoc, copyFor,
  mergeProblems, mergeReady, cleanValue, fieldName, fieldToken, emptyRun, runNote, retryList, splitByKey, templateRaw, mergeEmailOk,
  MERGE_MAX_ROWS, MERGE_MAX_COLS, MERGE_MAX_BYTES, MERGE_MAX_CELL,
} from '../../apps/mail/mergemodel.js';
import { emptyDoc, docEdit, docFormat, docToHtml, docToText, styleOf } from '../../apps/mail/richdoc.js';

let n = 0;
const ok = (c, m) => { assert.ok(c, m); n++; };
const eq = (a, b, m) => { assert.deepEqual(a, b, m); n++; };

// ---- CSV / TSV ----
let t = parseTable('name,email,city\nAna,ana@example.org,Lima\nLuis,luis@example.org,"Quito, Ecuador"\n');
eq(t.error, null, 'a plain CSV');
eq(t.fields, ['name', 'email', 'city'], 'the header row names the fields');
eq(t.rows.length, 2, 'two people');
eq(t.rows[1].city, 'Quito, Ecuador', 'a separator inside quotes stays in the cell');
eq(t.sep, ',', 'comma detected');

t = parseTable('Nombre;Correo;Nota\r\n"Pérez, Ana";ana@example.org;"dijo ""hola"""\r\nLuis;luis@example.org;"dos\nlíneas"\r\n');
eq(t.sep, ';', 'semicolon detected (a comma inside quotes does not count)');
eq(t.rows[0].Nombre, 'Pérez, Ana', 'quoted field');
eq(t.rows[0].Nota, 'dijo "hola"', 'a doubled quote is one quote');
eq(t.rows[1].Nota, 'dos\nlíneas', 'a line break inside quotes stays in the cell');
eq(t.rows.length, 2, 'CRLF records');

t = parseTable('name\temail\nAna\tana@example.org\nLuis, Jr.\tluis@example.org');
eq(t.sep, '\t', 'tab detected');
eq(t.rows[1].name, 'Luis, Jr.', 'a comma in a TSV cell is text');
eq(t.rows.length, 2, 'no final line break needed');

t = parseTable('﻿name,email\nAna,ana@example.org');
eq(t.fields, ['name', 'email'], 'a byte order mark is dropped');

t = parseTable('ana@example.org,Ana\nluis@example.org,Luis');
eq(t.header, false, 'a first row with an address is a person, not a header');
eq(t.fields, ['email', 'col2'], 'fields named by position, the address column "email"');
eq(t.rows.length, 2, 'both rows are people');

t = parseTable('name,name,\nAna,B,ana@example.org');
eq(t.fields, ['name', 'name 2', 'col3'], 'a repeated name gets a number, an empty one its position');

t = parseTable('a,b\n1,2\n\n3,4\n   \n');
eq(t.rows.length, 2, 'empty lines are skipped');
t = parseTable('a,b,c\n1\n1,2,3,');
eq(t.rows[0], { a: '1', b: '', c: '', col4: '' }, 'a short row is filled with empty cells');
eq(t.fields.length, 4, 'a longer row adds a column');

// limits: nothing is taken over a limit
eq(parseTable('').error, 'empty', 'empty');
eq(parseTable('  \n \n').error, 'empty', 'only blank lines');
eq(parseTable('name,email\n').error, 'empty', 'a header and nobody');
eq(parseTable('name,email\n"Ana,ana@example.org\n').error, 'unclosed-quote', 'a quote never closed');
const many = (k) => `name,email\n${Array.from({ length: k }, (_, i) => `p${i},p${i}@example.org`).join('\n')}`;
eq(parseTable(many(MERGE_MAX_ROWS)).rows.length, MERGE_MAX_ROWS, 'exactly the most rows');
t = parseTable(many(MERGE_MAX_ROWS + 1));
eq([t.error, t.rows.length], ['too-many-rows', 0], 'one row too many: refused whole');
eq(parseTable(Array.from({ length: MERGE_MAX_COLS }, (_, i) => `c${i}`).join(',') + '\n' + Array(MERGE_MAX_COLS).fill('x').join(',')).error, null, 'exactly the most columns');
eq(parseTable(Array.from({ length: MERGE_MAX_COLS + 1 }, (_, i) => `c${i}`).join(',') + '\nx').error, 'too-many-columns', 'one column too many');
eq(parseTable(`a,b\n${'x'.repeat(MERGE_MAX_BYTES)}`).error, 'too-big', 'over 64 kB');
eq(parseTable(`a,b\n${'é'.repeat(MERGE_MAX_BYTES / 2)}`).error, 'too-big', 'bytes, not characters');
t = parseTable(`name,email\n${'n'.repeat(MERGE_MAX_CELL + 50)},a@example.org`);
eq(t.rows[0].name.length, MERGE_MAX_CELL, 'a cell is capped');

// hostile cells and names
t = parseTable('na{{me}}|x,email\nA\u0000na‮,ana@example.org');
eq(t.fields[0], 'namex', 'braces and bars never get into a field name');
eq(t.rows[0].namex, 'Ana', 'control characters and bidi overrides are dropped from a cell');
eq(fieldName('  ', 2), 'col3', 'an empty name');
eq(fieldName('a\nb', 0), 'a b', 'no line break in a name');
eq(cleanValue('a\r\nb\tc\u0007'), 'a\nb\tc', 'the body keeps line breaks and tabs');
eq(cleanValue('a\r\nBcc: x@evil.example y', { line: true }), 'a Bcc: x@evil.example y', 'one line: no break survives');

// ---- who ----
t = parseTable('Nombre,Correo electrónico,Otro\nAna,ana@example.org,x@example.org\nLuis,luis@example.org,nada\nMal,no-es-correo,z\nAna otra vez,ANA@example.org,\n,,\n');
eq(addressField(t), 'Correo electrónico', 'the column with the most addresses');
eq(nameField(t, 'Correo electrónico'), 'Nombre', 'the name column');
let who = mergeRecipients(t, addressField(t));
eq(who.ok.map((r) => r.email), ['ana@example.org', 'luis@example.org'], 'valid, once each');
eq(who.invalid.map((r) => [r.index, r.value]), [[2, 'no-es-correo']], 'an invalid address is reported and left out');
eq(who.duplicate.map((r) => r.index), [3], 'the same address again (any case) is reported and left out');
eq(mergeRecipients(t, '').ok.length, 0, 'no address column: nobody');
eq(addressField(parseTable('a,b\n1,2')), '', 'no column with addresses');
t = parseTable('email,contact\na@example.org,b@example.org\nc@example.org,d@example.org');
eq(addressField(t), 'email', 'a tie goes to the column whose name says so');
ok(!mergeEmailOk('a@b') && !mergeEmailOk('a b@example.org') && !mergeEmailOk('a@example.org,b@example.org') && !mergeEmailOk('<a@example.org>')
  && !mergeEmailOk('a@example.org\nBcc: x@example.org') && mergeEmailOk('a.b+c@sub.example.org'), 'what an address is');
const fr = fromRecipients([{ name: 'Ana\nBcc: x', email: 'ana@example.org' }, { email: 'luis@example.org' }, null, { name: 'none' }]);
eq(fr.rows, [{ name: 'Ana Bcc: x', email: 'ana@example.org' }, { name: '', email: 'luis@example.org' }], 'the To field as a table');
eq(fromRecipients([]).error, 'empty', 'an empty To field');

// ---- placeholders ----
eq(placeholders('Hola {{ Nombre }}, {{ciudad|tu ciudad}} {{x|}}').map((p) => [p.field, p.fallback]), [['Nombre', null], ['ciudad', 'tu ciudad'], ['x', '']], 'fields and fallbacks');
eq(placeholders('{{}} {{a{b}} {{ a\nb }} { {a} }').length, 0, 'not placeholders');
eq(fieldToken('city'), '{{city}}', 'the token a button inserts');
const table = parseTable('name,email,city\nAna,ana@example.org,Lima\nLuis,luis@example.org,\n');
who = mergeRecipients(table, 'email');
eq(renderText('Hi {{NAME}} from {{ city }}', table.rows[0], table).text, 'Hi Ana from Lima', 'field names match in any case, spaces ignored');
eq(renderText('{{city|your city}}', table.rows[1], table), { text: 'your city', missing: [] }, 'the fallback for an empty cell');
eq(renderText('{{city}}', table.rows[1], table), { text: '', missing: [{ field: 'city', why: 'empty' }] }, 'an empty cell with no fallback is a problem, and no braces are left');
eq(renderText('{{nope}}', table.rows[0], table).missing, [{ field: 'nope', why: 'unknown' }], 'an unknown field');
eq(renderText('{{nope|x}}', table.rows[0], table).text, 'x', 'an unknown field with a fallback');
eq(usedFields({ subject: 'For {{name}}', format: 'plain', body: '{{Name}} {{city|x}}' }), ['name', 'city'], 'used fields, once each');

// injection: a cell is text
const evil = { name: 'Ana\r\nBcc: boss@example.org\r\n\r\nbody', email: 'ana@example.org', city: '**bold** [x](http://evil.example) <b>' };
const et = { fields: ['name', 'email', 'city'], rows: [evil] };
let r = renderText('Hello {{name}}', evil, et, { mode: 'subject' });
ok(!/[\r\n]/.test(r.text) && r.text === 'Hello Ana Bcc: boss@example.org body', 'a subject never gets a line break from a cell');
r = renderText('{{city}}', evil, et, { mode: 'markdown' });
eq(r.text, '\\*\\*bold\\*\\* \\[x\\](http://evil.example) \\<b>', 'Markdown marks in a cell are escaped');
eq(renderText('{{c}}', { c: '# title\n- item\n1. one\n> q' }, { fields: ['c'], rows: [] }, { mode: 'markdown' }).text, '\\# title\n\\- item\n\\1. one\n\\> q', 'block marks at a line start too');
eq(renderText('{{city}}', evil, et, { mode: 'plain' }).text, evil.city, 'plain text takes it as it is');
eq(renderText('{{v}}', { v: '{{email}}' }, { fields: ['v', 'email'], rows: [] }).text, '{{email}}', "a cell's braces are not read again");

// ---- the rich document ----
let d = emptyDoc();
d = docEdit(d, 0, 0, 'Hola {{name}}, de {{city|tu ciudad}}.\nChau');
d = docFormat(d, 5, 13, { b: true });                     // {{name}} in bold
let rd = renderDoc(d, table.rows[0], table);
eq(rd.doc.text, 'Hola Ana, de Lima.\nChau', 'placeholders replaced');
ok(styleOf(rd.doc, 5).b && styleOf(rd.doc, 7).b && !styleOf(rd.doc, 8).b && !styleOf(rd.doc, 4).b, "the value has the placeholder's style, its neighbours keep theirs");
eq(rd.doc.paras.length, 2, 'paragraphs kept');
rd = renderDoc(d, table.rows[1], table);
eq([rd.doc.text, rd.missing], ['Hola Luis, de tu ciudad.\nChau', []], 'the fallback in a document');
const dh = docEdit(emptyDoc(), 0, 0, 'x {{city}} y');
rd = renderDoc(dh, evil, et);
ok(docToHtml(rd.doc).includes('&lt;b&gt;') && !docToHtml(rd.doc).includes('<b>') && !docToHtml(rd.doc).includes('href'), 'markup in a cell is escaped text in the HTML, never a tag or a link');
eq(docToText(rd.doc), `x ${evil.city} y`, 'and plain text in the text part');
rd = renderDoc(docEdit(emptyDoc(), 0, 0, 'a {{city}} b'), table.rows[1], table);
eq([rd.doc.text, rd.missing], ['a  b', [{ field: 'city', why: 'empty' }]], 'an empty one leaves no braces and is reported');
ok(d.text.includes('{{name}}'), 'the draft itself is never changed');

// ---- copies and problems ----
const draft = { subject: 'Para {{name}}', format: 'rich', doc: d };
let c = copyFor(draft, who.ok[0], table, { name: 'name' });
eq([c.to, c.subject, c.doc.text, c.missing, c.raw], [[{ name: 'Ana', email: 'ana@example.org' }], 'Para Ana', 'Hola Ana, de Lima.\nChau', [], false], "one person's copy");
c = copyFor({ ...draft, format: 'plain', body: 'Hola {{name}}' }, who.ok[1], table);
eq([c.to, c.body], [[{ name: '', email: 'luis@example.org' }], 'Hola Luis'], 'a plain copy, only that person in To');
c = copyFor(draft, { index: 0, email: 'e@example.org', row: { name: 'A <x@evil.example>, "B"' } }, { fields: ['name'], rows: [] }, { name: 'name' });
eq(c.to[0].name, 'A x@evil.example, B', 'a name can not add an address to the To line');
let p = mergeProblems(draft, table, who.ok, { name: 'name' });
eq([p.unknown, p.rows, p.raw, p.noFields], [[], [], false, false], 'nothing to fix');
ok(mergeReady(p, who.ok.length) && !mergeReady(p, 0), 'ready with people, never with nobody');
p = mergeProblems({ subject: '{{nope}} {{city}}', format: 'plain', body: '{{ok|x}} {{' }, table, who.ok);
eq(p.unknown, ['nope'], 'an unknown field with no fallback');
eq(p.rows, [{ index: 1, email: 'luis@example.org', fields: ['city'] }], 'who would get an empty field');
ok(p.raw && !mergeReady(p, 2), 'braces Mail can not read stop the merge');
ok(templateRaw({ subject: 'a }} b', format: 'plain', body: '' }) && !templateRaw({ subject: '{{a}} {{b|c}}', format: 'plain', body: '{ x }' }), 'raw braces');
ok(mergeProblems({ subject: 'same for all', format: 'plain', body: 'hi' }, table, who.ok).noFields, 'no placeholder at all is said');

// ---- the run ----
let run = emptyRun();
run = runNote(run, who.ok[0], { ok: true });
run = runNote(run, who.ok[1], { error: 'offline' });
eq([run.sent, run.failed], [[0], [{ index: 1, email: 'luis@example.org', error: 'offline' }]], 'sent and failed');
eq(retryList(who.ok, run).map((x) => x.email), ['luis@example.org'], 'retry: the failed ones, never someone already sent');
eq(retryList(who.ok, runNote(emptyRun(), who.ok[0], { skipped: 'no-key' })).map((x) => x.index), [1], 'a skipped person is not retried by itself');
eq(retryList(who.ok, emptyRun()).length, 2, 'a run stopped before anyone: everybody is left');
let s = splitByKey(who.ok, { 'ana@example.org': true }, false);
eq([s.encrypt.length, s.clear.length, s.held.map((x) => x.email)], [1, 0, ['luis@example.org']], 'no key: held back, not sent in clear');
s = splitByKey(who.ok, { 'ana@example.org': true }, true);
eq([s.encrypt.length, s.clear.length, s.held.length], [1, 1, 0], 'in clear only when the person said so');
eq(splitByKey(who.ok, null, false).held.length, 2, 'no answer about keys: everybody held');

console.log(`mail_merge_model_test: ${n} checks passed`);
