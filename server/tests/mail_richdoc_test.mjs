// Mail's rich text document (apps/mail/richdoc.js, Mail roadmap stage 2), from server/: node tests/mail_richdoc_test.mjs
import assert from 'node:assert/strict';
import {
  emptyDoc, docEdit, docFormat, intern, typingStyle, rangeHas, rangeValue, toggleList, toggleQuote, indent, docSlice, docInsert,
  sigRange, applySignature, docFromText, docFromMarkdown, docToMarkdown, docToText, docToHtml, docSerialize, docParse, docImages,
  docIsEmpty, normalizeHref, safeHref, styleOf, lineOf, OBJ, docEqual,
} from '../../apps/mail/richdoc.js';

let n = 0;
const ok = (c, m) => { assert.ok(c, m); n++; };
const eq = (a, b, m) => { assert.deepEqual(a, b, m); n++; };

// typing, formatting, no marks in the text
let d = emptyDoc();
d = docEdit(d, 0, 0, 'Hello world', 0);
d = docFormat(d, 6, 11, { b: true });
eq(d.text, 'Hello world', 'the text has no marks');
ok(rangeHas(d, 6, 11, 'b') && !rangeHas(d, 0, 5, 'b'), 'bold only on "world"');
eq(typingStyle(d, 11).b, true, 'typing after bold text goes on bold');
eq(typingStyle(d, 3).b, undefined, 'typing inside plain text stays plain');
d = docEdit(d, 11, 11, '!', intern(d, typingStyle(d, 11)));
ok(styleOf(d, 11).b, 'the typed "!" is bold');
d = docFormat(d, 6, 12, { b: false, c: '#FF0000' });
ok(!rangeHas(d, 6, 12, 'b'), 'bold cleared');
eq(rangeValue(d, 6, 12, 'c'), '#ff0000', 'a color, lowercased');
d = docFormat(d, 0, 5, { c: 'red' });
eq(rangeValue(d, 0, 5, 'c'), undefined, 'a color name is refused (only #rrggbb)');
d = docFormat(d, 0, 5, { f: 'mono', z: 'large', u: true, i: true, s: true, h: '#ffff00' });
const s0 = styleOf(d, 0);
ok(s0.f === 'mono' && s0.z === 'large' && s0.u && s0.i && s0.s && s0.h === '#ffff00', 'font, size, underline, italic, strike, highlight');
d = docFormat(d, 0, 5, { f: 'comic', z: 'giant' });
ok(styleOf(d, 0).f === undefined && styleOf(d, 0).z === undefined, 'an unknown font or size is dropped');

// links: only http, https, mailto
eq(normalizeHref('lordos.org'), 'https://lordos.org');
eq(normalizeHref('ana@example.com'), 'mailto:ana@example.com');
eq(normalizeHref('javascript:alert(1)'), '');
eq(safeHref('https://x.y/"onclick'), '');
d = docFormat(d, 0, 5, { a: 'javascript:alert(1)' });
eq(styleOf(d, 0).a, undefined, 'a javascript: link is never kept');
d = docFormat(d, 0, 5, { a: 'https://lordos.org' });
eq(styleOf(d, 0).a, 'https://lordos.org');
eq(typingStyle(d, 5).a, undefined, 'typing after a link does not make it longer');

// paragraphs: lists go on, headings don't, merging keeps the first
let p = docFromText('one\ntwo\nthree');
p = toggleList(p, 0, 7, 'ul');
eq(p.paras.map((x) => x.l), ['ul', 'ul', undefined]);
p = docEdit(p, 3, 3, '\n', 0);
eq(p.paras.map((x) => x.l), ['ul', 'ul', 'ul', undefined], 'Enter in a list item makes another item');
p = toggleList(p, 0, 0, 'ul');
eq(p.paras[0].l, undefined, 'one item toggled off');
p = toggleList(p, 0, 9, 'ul');
eq(p.paras.slice(0, 3).map((x) => x.l), ['ul', 'ul', 'ul'], 'not every line is a list: the whole selection becomes one');
p = toggleList(p, 0, 9, 'ul');
eq(p.paras.slice(0, 3).map((x) => x.l), [undefined, undefined, undefined], 'toggled off');
p = toggleQuote(p, 0, 0);
ok(p.paras[0].q, 'a quote');
p = indent(p, 0, 0, 9);
eq(p.paras[0].d, 4, 'indent at most 4');
p = indent(p, 0, 0, -9);
eq(p.paras[0].d, undefined);
let h = docFromText('Title\nbody');
h = { ...h, paras: [{ hd: 1 }, {}] };
h = docEdit(h, 5, 5, '\n', 0);
eq(h.paras.map((x) => x.hd), [1, undefined, undefined], 'Enter after a heading starts a plain paragraph');
h = docEdit(h, 4, 6, '', 0);
eq(h.paras.length, 2, 'deleting across a line break merges the paragraphs');
eq(h.paras[0].hd, 1, 'the first paragraph keeps its kind');

// slices and pieces keep their formatting
let src = docFromText('alpha beta');
src = docFormat(src, 6, 10, { b: true, c: '#00ff00' });
const piece = docSlice(src, 6, 10);
let dst = docFromText('x  y');
dst = docInsert(dst, 2, 2, piece);
eq(dst.text, 'x beta y');
ok(styleOf(dst, 2).b && styleOf(dst, 2).c === '#00ff00' && !styleOf(dst, 1).b, 'the pasted piece keeps bold and color');

// signatures: marked, swapped exactly, above or below the quote
const sigA = docFormat(docFromText('Ana\nIPERFEX'), 0, 3, { b: true });
const sigB = docFromText('Ana P.');
let m = docFromText('Hi');
m = applySignature(m, sigA);
eq(m.text, 'Hi\n\nAna\nIPERFEX');
ok(styleOf(m, 4).b && styleOf(m, 4).sig, 'the signature keeps its bold and is marked');
eq(sigRange(m), [4, 15]);
m = applySignature(m, sigB);
eq(m.text, 'Hi\n\nAna P.', 'the other signature replaces it');
m = applySignature(m, null);
eq(m.text, 'Hi\n', 'no signature: it goes, with its empty line');
let r = docFromText('\n\nOn Monday Ana wrote:');
r = docInsert(r, r.text.length, r.text.length, docFromText('\nold line 1\nold line 2', { quote: false }));
r = { ...r, paras: r.paras.map((x, i) => (i >= 3 ? { q: true } : x)) };
const above = applySignature(r, sigB, { place: 'above' });
ok(above.text.indexOf('Ana P.') < above.text.indexOf('On Monday'), 'a reply: the signature above the quote');
const below = applySignature(r, sigB, { place: 'below' });
ok(below.text.indexOf('Ana P.') > below.text.indexOf('old line 2'), 'or below it');
ok(!below.paras[lineOf(below, below.text.indexOf('Ana P.'))].q, 'the signature is never quoted');

// plain text alternative
let t = docFromText('Items\nfirst\nsecond\nsee site\nquoted');
t = toggleList(t, 6, 18, 'ol');
t = docFormat(t, 19, 27, { a: 'https://lordos.org' });
t = toggleQuote(t, 28, 28);
eq(docToText(t), 'Items\n1. first\n2. second\nsee site <https://lordos.org>\n> quoted');

// HTML: ours, escaped, no raw HTML from the text
let x = docFromText('<script>alert(1)</script> & "q"\nnext');
x = docFormat(x, 0, 8, { b: true, c: '#123456' });
x = toggleList(x, x.text.length, x.text.length, 'ul');
const html = docToHtml(x);
ok(!html.includes('<script>') && html.includes('&lt;script&gt;'), 'typed HTML is escaped');
ok(html.includes('<b><span style="color:#123456">&lt;script&gt;</span></b>'), 'bold and color as tags');
ok(/<ul[^>]*><li>next<\/li><\/ul>/.test(html), 'a list');
let q = docFromText('a\nb');
q = toggleQuote(q, 0, 3);
ok(/<blockquote[^>]*><div>a<\/div><div>b<\/div><\/blockquote>/.test(docToHtml(q)), 'a quote around both paragraphs');
const nested = { ...docFromText('a\nb\nc'), paras: [{ l: 'ul' }, { l: 'ul', d: 1 }, { l: 'ol' }] };
const nh = docToHtml(nested);
ok(nh.indexOf('<ul') < nh.lastIndexOf('<ul') && nh.includes('</ul></ul><ol'), 'a nested list, then a numbered one');
const empty = docToHtml(docFromText('a\n\nb'));
ok(empty.includes('<div><br></div>'), 'an empty paragraph keeps its height');

// inline pictures
let im = docFromText('logo: ');
im = docEdit(im, 6, 6, OBJ, intern(im, { img: 'sig:0123456789abcdef.png' }));
eq(docImages(im), ['sig:0123456789abcdef.png']);
ok(docToHtml(im, { img: (k) => ({ cid: 'logo1@lordos', name: 'logo.png', w: 80, h: 40 }) }).includes('<img src="cid:logo1@lordos" alt="logo.png" width="80" height="40"'), 'a picture by cid');
ok(!docToHtml(im).includes('<img'), 'a picture with no cid is left out');
eq(docToText(im, { imgName: () => 'logo.png' }), 'logo: [logo.png]');
ok(!docIsEmpty(im) && docIsEmpty(docFromText(' \n ')), 'empty');
const badImg = docFormat(docFromText('abc'), 0, 3, { img: '../../etc' });
eq(styleOf(badImg, 0).img, undefined, 'a bad picture key is refused');

// kept and read back, validated
const round = docParse(JSON.parse(JSON.stringify(docSerialize(t))));
ok(docEqual(round, t), 'serialize → parse gives the same document');
eq(docParse({ t: 'abc', r: [[0, 5]], s: [{}], p: [] }).text, 'abc', 'runs longer than the text: plain text');
ok(!rangeHas(docParse({ t: 'abc', r: [[0, 2], [1, 1]], s: [{}, { b: true }] }), 0, 2, 'b'), 'runs read in order');
eq(docParse({ t: 'abc', r: [[9, 3]], s: [{}] }).text, 'abc', 'a style index out of range: plain text');
eq(docParse({ t: 'abc', r: [[0, 3]], s: [{ a: 'javascript:x', c: 'url(x)', img: 'x' }] }).table.length >= 1, true);
ok(!styleOf(docParse({ t: 'abc', r: [[0, 3]], s: [{ img: 'k' }] }), 0).img, 'a picture style only on U+FFFC');
eq(docParse(null).text, '');
eq(docParse({ t: 5 }).text, '');
eq(docParse({ t: 'a\nb', r: [[0, 3]], s: [{}], p: [{ l: 'zz', d: 99, hd: 7, al: 'left' }] }).paras, [{ d: 4 }, {}], 'paragraphs cleaned');
eq(docParse({ t: 'x'.repeat(600000), r: [], s: [] }).text, '', 'too long');

// markdown both ways
const md = '# Title\n**bold** and *it* and `code` [site](https://lordos.org)\n- one\n- two\n1. first\n> quoted';
const fm = docFromMarkdown(md);
eq(fm.text, 'Title\nbold and it and code site\none\ntwo\nfirst\nquoted', 'no marks left');
eq(fm.paras.map((x) => x.l || x.hd || (x.q ? 'q' : '')), [1, '', 'ul', 'ul', 'ol', 'q']);
ok(rangeHas(fm, 6, 10, 'b') && rangeHas(fm, 15, 17, 'i') && rangeValue(fm, 22, 26, 'f') === 'mono' && rangeValue(fm, 27, 31, 'a') === 'https://lordos.org');
const back = docToMarkdown(fm);
ok(back.includes('**bold**') && back.includes('*it*') && back.includes('`code`') && back.includes('[site](https://lordos.org)') && back.includes('- one') && back.includes('1. first') && back.includes('> quoted'));
eq(docToMarkdown(docFromText('2*3=6')), '2\\*3=6', 'a literal star is escaped');

console.log(`mail_richdoc_test: ${n} checks passed`);
