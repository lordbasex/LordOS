// Mail's accessibility checker and the draft's message file (apps/mail/a11ymodel.js, emlmodel.js), from server/:
// node tests/mail_a11y_model_test.mjs
import assert from 'node:assert/strict';
import { emptyDoc, docEdit, docFormat, intern, docPara, OBJ } from '../../apps/mail/richdoc.js';
import {
  checkDraft, fixDoc, contrast, luminance, parseColor, isVagueLink, isBareUrl, sentenceCase, tablesOf, countBySeverity, sortFindings, AA,
} from '../../apps/mail/a11ymodel.js';
import { buildEml, encodeWord, address, base64, utf8, rfcDate, fileName, htmlPage } from '../../apps/mail/emlmodel.js';

let n = 0;
const ok = (c, m) => { assert.ok(c, m); n++; };
const eq = (a, b, m) => { assert.deepEqual(a, b, m); n++; };
const doc = (text) => docEdit(emptyDoc(), 0, 0, text, 0);
const kinds = (r) => r.map((f) => f.kind);
const has = (r, k) => r.some((f) => f.kind === k);
const run = (d, subject = 'Hello') => checkDraft({ subject, doc: d });

// ---- contrast math (WCAG) ----
eq(parseColor('#fff'), [255, 255, 255], '#rgb');
eq(parseColor('1a73E8'), [26, 115, 232], 'no hash, mixed case');
eq(parseColor('red'), null, 'a name is not read');
eq(luminance('#000000'), 0, 'black');
eq(luminance('#ffffff'), 1, 'white');
ok(Math.abs(contrast('#000000', '#ffffff') - 21) < 1e-9, 'black on white is 21');
ok(Math.abs(contrast('#ffffff', '#000000') - 21) < 1e-9, 'either order');
eq(contrast('#777777', '#777777'), 1, 'the same color is 1');
ok(Math.abs(contrast('#777777', '#ffffff') - 4.478) < 0.01, '#777 on white is 4.48 (just under AA)');
ok(contrast('#767676', '#ffffff') >= AA, '#767676 on white passes AA');
eq(contrast('nope', '#fff'), null, 'unreadable color');

// ---- a clean message ----
let d = doc('Hello Ana,\nthe report is attached.\n\nRegards');
eq(run(d), [], 'nothing to say about a plain message');
eq(kinds(checkDraft({ subject: '  ', doc: d })), ['subject'], 'empty subject');
eq(checkDraft({ subject: '', doc: d })[0].a, -1, 'the subject is not a place in the body');
eq(kinds(checkDraft({ subject: '' })), ['subject'], 'no document at all');

// ---- pictures ----
d = doc('See ');
d = docEdit(d, 4, 4, OBJ, intern(d, { img: 'pic1' }));
let r = run(d);
eq(kinds(r), ['alt'], 'a picture with no alternative text');
eq([r[0].severity, r[0].a, r[0].b, r[0].fix.type], ['error', 4, 5, 'alt'], 'where and how to fix');
eq(run({ ...d, alts: { pic1: 'Sales chart' } }), [], 'alternative text in a map of the document');
eq(run({ ...d, images: { pic1: { alt: 'Chart' } } }), [], 'or with the image');
eq(kinds(run({ ...d, alts: { pic1: '   ' } })), ['alt'], 'blank text is none');
// a model that keeps it in the style (read straight from the table: cleanStyle of today drops unknown keys)
const d2 = { text: OBJ, sty: [1], table: [{}, { img: 'p', alt: 'Logo' }], paras: [{}] };
eq(run(d2), [], 'alternative text in the style');

// ---- contrast in the text ----
d = docFormat(doc('pale text here'), 0, 9, { c: '#9aa0a6' });
r = run(d);
eq(kinds(r), ['contrast'], 'grey on the white page');
eq([r[0].a, r[0].b, r[0].vars.need], [0, 9, '4.5'], 'the colored run');
ok(Number(r[0].vars.ratio) < 4.5, 'its ratio is given');
eq(run(docFormat(doc('dark text'), 0, 9, { c: '#1a73e8' })).length, 0, 'a blue that passes');
eq(kinds(run(docFormat(doc('white text'), 0, 10, { c: '#ffffff' }))), ['contrast'], 'white text: invisible to whoever reads on white');
eq(run(docFormat(docFormat(doc('white text'), 0, 10, { c: '#ffffff' }), 0, 10, { h: '#000000' })), [], 'white on a black highlight is fine');
eq(kinds(run(docFormat(doc('marked'), 0, 6, { h: '#000000' }))), ['contrast'], 'black highlight under black text');
// large text needs 3:1 only
let big = docFormat(docFormat(doc('Large pale'), 0, 10, { c: '#888888' }), 0, 10, { z: 'huge' });
eq(run(big), [], '#888 passes at 24 px (3.5 ≥ 3)');
eq(kinds(run(docFormat(doc('Small pale'), 0, 10, { c: '#888888' }))), ['contrast'], 'and fails at 14 px');
// bold inside a pale sentence is still one finding
d = docFormat(docFormat(doc('pale and bold'), 0, 13, { c: '#aaaaaa' }), 5, 8, { b: true });
eq(run(d).length, 1, 'neighbours joined');
eq([run(d)[0].a, run(d)[0].b], [0, 13], 'over the whole passage');
// a custom page (a dark reader)
eq(checkDraft({ subject: 's', doc: docFormat(doc('white text'), 0, 10, { c: '#ffffff' }), page: { fg: '#ffffff', bg: '#000000' } }), [], 'the page is a parameter');
// the signature is not judged
d = docFormat(doc('x\nSent from'), 2, 11, { c: '#cccccc', sig: true });
eq(run(d), [], 'signature left alone');

// ---- small text (sizes in pixels, when the model has them) ----
eq(run(docFormat(doc('fine print'), 0, 10, { z: 'small' })), [], 'the named small size (12 px) is fine');
const px = (z, extra = {}) => ({ text: 'tiny words', sty: new Array(10).fill(1), table: [{}, { z, ...extra }], paras: [{}] });
eq(kinds(run(px(9))), ['small'], '9 px');
eq(run(px(9))[0].vars.px, '9', 'says the size');
eq(run(px(11)), [], '11 px is the limit');
eq(run(px(8, { sup: true })), [], 'a superscript is small on purpose');

// ---- links ----
const link = (label, href = 'https://lordos.org/download') => docFormat(doc(`Go ${label} now`), 3, 3 + label.length, { a: href });
eq(kinds(run(link('click here'))), ['linkVague'], 'click here');
eq(kinds(run(link('Haz clic aquí'))), ['linkVague'], 'Spanish, with an accent and capitals');
eq(kinds(run(link('clique aqui'))), ['linkVague'], 'Portuguese');
eq(kinds(run(link('hier klicken'))), ['linkVague'], 'German');
eq(run(link('the download page')), [], 'a link that says where it goes');
eq(kinds(run(link('https://lordos.org/download'))), ['linkUrl'], 'a bare address');
eq(run(link('https://lordos.org/download'))[0].severity, 'tip', 'only a tip');
eq(run(link('lordos.org')), [], 'a short domain reads fine');
eq(run(link('ana@example.com', 'mailto:ana@example.com')), [], 'an address is the right text for a mailto');
ok(isVagueLink(' HERE. ') && !isVagueLink('here is the plan'), 'the whole text, not a word of it');
ok(isBareUrl('www.example.com/a') && !isBareUrl('example'), 'bare address');
r = run(link('aquí'));
eq([r[0].a, r[0].b, r[0].vars.text], [3, 7, 'aquí'], 'the link\'s own range');

// ---- capitals ----
d = doc('PLEASE READ THIS MESSAGE VERY CAREFULLY BEFORE REPLYING.\nthanks');
r = run(d);
eq(kinds(r), ['caps'], 'a paragraph in capitals');
eq(r[0].fix.text, 'Please read this message very carefully before replying.', 'sentence case offered');
eq(run(doc('NASA and the EU signed it.')), [], 'acronyms are not shouting');
eq(run(doc('URGENT')), [], 'one short word neither');
eq(sentenceCase('HOLA. ¿QUÉ TAL? BIEN'), 'Hola. ¿Qué tal? Bien', 'sentence case in Spanish');
let fx = fixDoc(docFormat(d, 7, 11, { b: true }), r[0]);
eq(fx.text.split('\n')[0], 'Please read this message very carefully before replying.', 'fixed');
ok(fx.table[fx.sty[8]].b && !fx.table[fx.sty[0]].b, 'the bold word stays bold');
eq(run(fx), [], 'and the finding is gone');

// ---- headings ----
d = doc('Title\nDeep\nSub\nBody');
d = docPara(d, 0, 0, (p) => ({ ...p, hd: 1 }));
d = docPara(d, 6, 6, (p) => ({ ...p, hd: 3 }));
r = run(d);
eq(kinds(r), ['heading'], 'from level 1 to level 3');
eq([r[0].vars.level, r[0].vars.want, r[0].fix.level], ['3', '2', 2], 'wants level 2');
fx = fixDoc(d, r[0]);
eq(fx.paras[1].hd, 2, 'fixed');
eq(run(fx), [], 'gone');
let h = docPara(docPara(doc('A\nB\nC'), 0, 0, (p) => ({ ...p, hd: 2 })), 2, 2, (p) => ({ ...p, hd: 3 }));
eq(run(h), [], 'starting at level 2 and going to 3 is fine');
h = docPara(docPara(doc('A\nB'), 0, 0, (p) => ({ ...p, hd: 3 })), 2, 2, (p) => ({ ...p, hd: 1 }));
eq(run(h), [], 'going back up any number of levels is fine');

// ---- blank paragraphs ----
d = doc('One\n\n\n\n\nTwo');
r = run(d);
eq(kinds(r), ['blanks'], 'four empty paragraphs between two lines');
eq(r[0].vars.count, '4', 'counted');
fx = fixDoc(d, r[0]);
eq(fx.text, 'One\n\nTwo', 'one is kept');
eq(fx.paras.length, 3, 'paragraphs follow the text');
eq(run(doc('One\n\n\nTwo')), [], 'two are fine');
eq(run(doc('One\n\n\n\n\n')), [], 'the empty lines a draft ends with are not a finding');
eq(run(doc('\n\n\n\nOne')), [], 'nor the ones it starts with');

// ---- tables, in the shapes a model may keep them ----
eq(tablesOf(doc('x')), [], 'no tables today');
eq(kinds(run({ ...doc('x'), tables: [{ rows: [[1]], at: 0 }] })), ['tableHeader'], 'a list of tables, none with a header');
eq(run({ ...doc('x'), tables: [{ header: true }] }), [], 'header: true');
eq(run({ ...doc('x'), tables: { t1: { headerRows: 1 } } }), [], 'a map, headerRows');
eq(kinds(run({ ...doc('a\nb\nc'), paras: [{ tb: 1 }, { tb: 1 }, {}] })), ['tableHeader'], 'paragraphs of one table');
eq(run({ ...doc('a\nb'), paras: [{ tb: 1, th: true }, { tb: 1 }] }), [], 'first row marked as the header');
eq(run({ ...doc('x'), tables: [{}] })[0].fix.type, 'tableHeader', 'the editor fixes it');
eq(fixDoc(doc('x'), { fix: { type: 'tableHeader' } }), null, 'not a fix of this file');
eq(fixDoc(doc('x'), { fix: null }), null, 'no fix');

// ---- order and counts ----
d = docFormat(doc('click here\n' + 'THIS WHOLE PARAGRAPH IS WRITTEN IN CAPITAL LETTERS OK'), 0, 10, { a: 'https://x.example/' });
d = docEdit(d, 0, 0, OBJ, intern(d, { img: 'p' }));
r = checkDraft({ subject: '', doc: d });
eq(r.map((f) => f.severity), ['error', 'warning', 'warning', 'tip'], 'errors first, tips last');
eq(countBySeverity(r), { error: 1, warning: 2, tip: 1 }, 'counts');
ok(new Set(r.map((f) => f.id)).size === r.length, 'ids are unique');
eq(sortFindings([{ severity: 'tip', a: 1, b: 2 }, { severity: 'tip', a: 0, b: 1 }]).map((f) => f.a), [0, 1], 'by place inside a severity');

// ---- the message file ----
eq(base64(utf8('Man')), 'TWFu', 'base64');
eq(base64(utf8('Ma')), 'TWE=', 'one pad');
eq(base64(utf8('M')), 'TQ==', 'two pads');
eq(base64(utf8('ñ€😀')), Buffer.from('ñ€😀', 'utf8').toString('base64'), 'UTF-8 of 2, 3 and 4 bytes');
eq(encodeWord('Hello'), 'Hello', 'ASCII as it is');
eq(encodeWord('Año nuevo'), `=?UTF-8?B?${Buffer.from('Año nuevo').toString('base64')}?=`, 'an encoded word');
ok(encodeWord('ñ'.repeat(80)).split('\r\n ').every((w) => w.length <= 75), 'long subjects folded in words of at most 75');
eq(encodeWord('a\r\nBcc: x@y.z'), 'a Bcc: x@y.z', 'no line break reaches a header');
eq(address({ name: 'Ana "A" Pérez', email: 'ana@example.com' }).endsWith(' <ana@example.com>'), true, 'a name and an address');
eq(address({ name: 'Ana', email: 'ana@example.com' }), '"Ana" <ana@example.com>', 'quoted name');
eq(address({ name: 'x', email: 'bad address' }), '', 'a bad address is left out');
eq(address({ email: 'a@b.c>\r\nBcc: e@f.g' }), '', 'nor one made to add a header');
eq(rfcDate(Date.UTC(2026, 11, 1, 9, 5, 7)), 'Tue, 1 Dec 2026 09:05:07 +0000', 'the date');
let eml = buildEml({ from: { name: 'Fede', email: 'f@example.com' }, to: [{ email: 'a@example.com' }, { email: 'nope' }], cc: [], bcc: [{ email: 'h@example.com' }],
  subject: 'Reunión', text: 'Hola', html: '<p>Hola</p>', date: Date.UTC(2026, 11, 1), boundary: 'b1' });
ok(eml.startsWith('From: "Fede" <f@example.com>\r\nTo: a@example.com\r\nBcc: h@example.com\r\nSubject: =?UTF-8?B?'), 'headers in order, the bad address dropped');
ok(eml.includes('X-Unsent: 1\r\nMIME-Version: 1.0\r\nContent-Type: multipart/alternative; boundary="=_b1"'), 'an unsent message, two alternatives');
ok(eml.includes(`Content-Type: text/plain; charset=UTF-8\r\nContent-Transfer-Encoding: base64\r\n\r\n${Buffer.from('Hola').toString('base64')}\r\n`), 'the plain part');
ok(eml.includes(Buffer.from('<p>Hola</p>').toString('base64')) && eml.endsWith('--=_b1--\r\n'), 'the HTML part and the closing boundary');
ok(!/[^\r]\n/.test(eml), 'every line ends with CRLF');
ok(eml.split('\r\n').every((l) => l.length <= 998), 'no line too long');
eml = buildEml({ subject: 'x', text: 'a'.repeat(200), boundary: '../"x' });
ok(eml.includes('Content-Type: text/plain; charset=UTF-8') && !eml.includes('multipart'), 'plain text alone when there is no HTML');
ok(eml.split('\r\n').every((l) => l.length <= 76), 'base64 wrapped at 76');
ok(!buildEml({ subject: 'x', html: '<b>x</b>', boundary: '../"x' }).includes('"=_../'), 'the boundary is cleaned');
eq(fileName('Re: ¿Qué/tal?  ..', 'eml'), 'Re ¿Qué tal ...eml', 'a file name from the subject');
eq(fileName('', 'html'), 'message.html', 'a default name');
eq(fileName('../../etc/passwd', 'eml'), 'etc passwd.eml', 'never a path');
ok(fileName('x'.repeat(300), 'eml').length <= 84, 'bounded');
ok(htmlPage('A <b>', '<p>x</p>').includes('<title>A &lt;b&gt;</title>') && htmlPage('s', '<p>x</p>').includes('<body>\n<p>x</p>\n</body>'), 'a page with its title escaped');

console.log(`mail-a11y-model-test: ${n} checks ok`);
