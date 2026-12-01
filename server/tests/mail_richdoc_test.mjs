// Mail's rich text document (apps/mail/richdoc.js, Mail roadmap stage 2), from server/: node tests/mail_richdoc_test.mjs
import assert from 'node:assert/strict';
import {
  emptyDoc, docEdit, docFormat, intern, typingStyle, rangeHas, rangeValue, toggleList, toggleQuote, indent, docSlice, docInsert,
  sigRange, applySignature, docFromText, docFromMarkdown, docToMarkdown, docToText, docToHtml, docSerialize, docParse, docImages,
  docIsEmpty, normalizeHref, safeHref, styleOf, lineOf, OBJ, docEqual,
  docInsertTable, docTableOp, tableAt, tablesOf, cellRange, fixTables, docInsertCaret, tableRowsRange, paraStart, docPara, TABLE_OPS,
  TABLE_COLS, TABLE_ROWS, sizePx, sizePt, sizeStep, SIZE_STEPS, PAINT_KEYS,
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


// ---- tables (the ribbon's editor model): a cell is one paragraph, the grid stays whole through every edit ----
{
  const grid = (x) => tablesOf(x).map((t) => `${t.rows}x${t.cols}${t.header ? 'h' : ''}@${t.first}`).join(',');
  const cell = (x, t, r, c) => { const [a, b] = cellRange(x, t, r, c); return x.text.slice(a, b); };
  let t0 = docFromText('before\nafter');
  let r = docInsertTable(t0, 6, 2, 3, { header: true });
  ok(r && grid(r.doc) === '2x3h@1' && r.doc.text === 'before\n\n\n\n\n\n\n\nafter' && r.caret === 7, 'a table goes on paragraphs of its own, the caret in its first cell');
  eq(r.doc.paras[1], { tb: 1, tr: 0, tc: 0, tn: 3, th: true });
  eq(r.doc.paras[7], {}, 'a plain paragraph after it');
  ok(docInsertTable(r.doc, r.caret, 2, 2) === null, 'no table inside a table');
  ok(docInsertTable(t0, 0, 1, TABLE_COLS + 1) === null && docInsertTable(t0, 0, TABLE_ROWS + 1, 1) === null && docInsertTable(t0, 0, 0, 2) === null && docInsertTable(t0, 0, 2.5, 2) === null, 'past the limits: refused');
  ok(grid(docInsertTable(t0, 0, TABLE_ROWS, 1).doc) === `${TABLE_ROWS}x1@0` && grid(docInsertTable(t0, 0, 1, TABLE_COLS).doc) === `1x${TABLE_COLS}@0`, 'the limits themselves fit');
  // in an empty paragraph the table takes its place; in the middle of a line the line is split around it
  ok(grid(docInsertTable(emptyDoc(), 0, 1, 2).doc) === '1x2@0' && docInsertTable(emptyDoc(), 0, 1, 2).doc.paras.length === 3);
  const mid = docInsertTable(docFromText('abcd'), 2, 1, 1).doc;
  eq(mid.text, 'ab\n\ncd');
  ok(grid(mid) === '1x1@1');

  let d2 = r.doc;
  let tb = tableAt(d2, r.caret);
  eq([tb.rows, tb.cols, tb.r, tb.c, tb.header], [2, 3, 0, 0, true]);
  ok(tableAt(d2, 0) === null && tableAt(d2, d2.text.length) === null);
  // typing in cells; a line break typed in a cell is a space
  d2 = docEdit(d2, cellRange(d2, tb, 0, 0)[0], cellRange(d2, tb, 0, 0)[0], 'Name', 0);
  d2 = docEdit(d2, cellRange(d2, tb, 0, 1)[0], cellRange(d2, tb, 0, 1)[0], 'Price', 0);
  d2 = docEdit(d2, cellRange(d2, tb, 1, 0)[0], cellRange(d2, tb, 1, 0)[0], 'two\nlines', 0);
  d2 = docEdit(d2, cellRange(d2, tb, 1, 2)[0], cellRange(d2, tb, 1, 2)[0], 'x|y', 0);
  ok(grid(d2) === '2x3h@1' && cell(d2, tb, 1, 0) === 'two lines' && cell(d2, tb, 0, 1) === 'Price', 'typing keeps the grid');
  // the edges of a cell: nothing joins two cells, or a cell and the text around the table
  for (const [r0, c0] of [[0, 0], [0, 2], [1, 0], [1, 2]]) {
    const [a, b] = cellRange(d2, tb, r0, c0);
    ok(docEqual(docEdit(d2, a - 1, a, '', 0), d2) && docEqual(docEdit(d2, b, b + 1, '', 0), d2), `Backspace at the start and Delete at the end of cell ${r0},${c0} change nothing`);
  }
  // a deletion across cells empties them and keeps every cell
  const [a1] = cellRange(d2, tb, 0, 0), [, b1] = cellRange(d2, tb, 1, 0);
  let cut = docEdit(d2, a1 + 2, b1 - 2, '', 0);
  ok(grid(cut) === '2x3h@1' && cell(cut, tb, 0, 0) === 'Na' && cell(cut, tb, 0, 1) === '' && cell(cut, tb, 1, 0) === 'es' && cell(cut, tb, 1, 2) === 'x|y', 'a selection across cells is emptied cell by cell');
  cut = docEdit(d2, a1 + 2, b1 - 2, 'Z\nZ', 0);
  ok(grid(cut) === '2x3h@1' && cell(cut, tb, 0, 0) === 'NaZ Z', 'typing over it lands in the first cell');
  // from the text before into the table, and from the table into the text after
  cut = docEdit(d2, 3, a1 + 2, '', 0);
  ok(grid(cut) === '2x3h@1' && cut.text.startsWith('bef\nme\n'), 'a deletion that starts outside and ends in a cell');
  cut = docEdit(d2, b1 - 2, d2.text.length - 2, '', 0);
  ok(grid(cut) === '2x3h@1' && cut.text.endsWith('\n\ner') && cell(cut, tb, 1, 2) === '', 'a deletion that starts in a cell and ends outside');
  // around the whole table it goes away whole
  cut = docEdit(d2, 3, d2.text.length - 2, '', 0);
  ok(grid(cut) === '' && cut.text === 'befer' && cut.paras.length === 1, 'a selection around the table removes it');
  eq(docEdit(d2, 0, d2.text.length, '', 0).paras, [{}]);
  // paragraph formats in a cell: alignment stays, a list, a quote, a heading or an indent doesn't
  let pf = docPara(d2, a1, a1, (p) => ({ ...p, al: 'center', l: 'ul', q: true, hd: 1, d: 2 }));
  eq(pf.paras[1], { al: 'center', tb: 1, tr: 0, tc: 0, tn: 3, th: true });
  ok(grid(toggleList(d2, 0, d2.text.length, 'ul')) === '2x3h@1' && grid(toggleQuote(d2, 0, d2.text.length)) === '2x3h@1' && grid(indent(d2, 0, d2.text.length, 1)) === '2x3h@1');

  // every operation, from every cell: the grid is whole, no text is lost except what was deleted
  const want = { rowAbove: '3x3h', rowBelow: '3x3h', colLeft: '2x4h', colRight: '2x4h', delRow: '1x3h', delCol: '2x2h', delTable: '', header: '2x3' };
  for (const op of TABLE_OPS) for (let r0 = 0; r0 < 2; r0++) for (let c0 = 0; c0 < 3; c0++) {
    const o = docTableOp(d2, cellRange(d2, tb, r0, c0)[0], op);
    ok(o && grid(o.doc).replace(/@.*/, '') === want[op] && o.caret >= 0 && o.caret <= o.doc.text.length && o.doc.text.startsWith('before') && o.doc.text.endsWith('after'), `${op} at ${r0},${c0}: ${o && grid(o.doc)}`);
    if (want[op]) ok(tableAt(o.doc, o.caret) !== null, `${op}: the caret stays in the table`);
    if (!op.startsWith('del')) ok(o.doc.text.replace(/\n/g, '') === d2.text.replace(/\n/g, ''), `${op} loses no text`);
  }
  let o = docTableOp(d2, cellRange(d2, tb, 1, 0)[0], 'rowBelow');
  eq([tableAt(o.doc, o.caret).r, tableAt(o.doc, o.caret).c, cell(o.doc, tableAt(o.doc, o.caret), 1, 0)], [2, 0, 'two lines']);
  o = docTableOp(d2, cellRange(d2, tb, 0, 1)[0], 'colRight');
  eq([cell(o.doc, tableAt(o.doc, o.caret), 0, 1), cell(o.doc, tableAt(o.doc, o.caret), 0, 2), cell(o.doc, tableAt(o.doc, o.caret), 1, 3)], ['Price', '', 'x|y']);
  o = docTableOp(d2, cellRange(d2, tb, 0, 1)[0], 'delCol');
  eq([cell(o.doc, tableAt(o.doc, o.caret), 0, 0), cell(o.doc, tableAt(o.doc, o.caret), 1, 1)], ['Name', 'x|y']);
  ok(docTableOp(d2, 0, 'rowBelow') === null && docTableOp(d2, a1, 'explode') === null, 'outside a table, or an unknown operation: nothing');
  // the last row or column deleted takes the table; a document that was only a table keeps a paragraph
  const one = docInsertTable(emptyDoc(), 0, 1, 1).doc;
  ok(grid(docTableOp(one, 0, 'delRow').doc) === '' && grid(docTableOp(one, 0, 'delCol').doc) === '' && docTableOp(one, 0, 'delTable').doc.paras.length >= 1);
  const full = docInsertTable(emptyDoc(), 0, TABLE_ROWS, TABLE_COLS).doc;
  ok(docTableOp(full, 0, 'rowBelow') === null && docTableOp(full, 0, 'colRight') === null && docTableOp(full, 0, 'rowAbove') === null && docTableOp(full, 0, 'colLeft') === null, 'a row or a column past the limits is refused');

  // kept in a draft and read again; an older draft (no table marks) parses as before
  const kept = docParse(JSON.parse(JSON.stringify(docSerialize(d2))));
  ok(docEqual(kept, d2) && grid(kept) === '2x3h@1', 'serialize → parse keeps the table');
  const old = docParse({ v: 1, t: 'a\nb', r: [[0, 3]], s: [{}], p: [{ l: 'ul' }, {}] });
  eq(old.paras, [{ l: 'ul' }, {}]);
  // a file edited by hand: a broken grid, a wrong column count or a table past the limits becomes plain paragraphs
  const ser = docSerialize(d2);
  const broken = (fn) => { const x = JSON.parse(JSON.stringify(ser)); fn(x.p); const y = docParse(x); return [grid(y), y.text === d2.text]; };
  eq(broken((p) => { delete p[3].tb; }), ['1x3@4', true], 'a cell missing: its row is text, the whole row after it is still a table');
  eq(broken((p) => { p[2].tc = 2; }), ['', true], 'columns out of order');
  eq(broken((p) => { for (const q of p) if (q.tb) q.tn = 99; }), ['', true], 'more columns than allowed');
  eq(broken((p) => { p[4].tr = 7; p[1].tb = 'x'; }), ['', true], 'a mark of the wrong type');
  eq(broken((p) => { for (const q of p) if (q.tb) { q.tr = 0; delete q.th; q.l = 'ul'; q.hd = 2; } }), ['2x3@1', true], 'rows are renumbered, a cell is never a list or a heading');
  eq(fixTables(Array.from({ length: (TABLE_ROWS + 1) * 2 }, (_, i) => ({ tb: 1, tr: 0, tc: i % 2, tn: 2 }))).lost, (TABLE_ROWS + 1) * 2, 'more rows than allowed: not a table');
  // two tables one after the other stay two
  let two = docInsertTable(emptyDoc(), 0, 1, 2).doc;
  two = docInsertTable(two, two.text.length, 2, 2).doc;
  ok(grid(two) === '1x2@0,2x2@2' || grid(two) === '1x2@0,2x2@3', grid(two));

  // what is sent
  const html = docToHtml(d2);
  ok(html.includes('<table') && html.includes('border-collapse:collapse') && (html.match(/<tr>/g) || []).length === 2 && (html.match(/<th[ >]/g) || []).length === 3 && (html.match(/<td[ >]/g) || []).length === 3
    && html.includes('>Name</th>') && html.includes('>x|y</td>') && html.includes('&nbsp;</td>') && html.indexOf('</table>') > html.indexOf('x|y') && html.includes('<div>before</div><table') && !/<t[dh][^>]*>\s*<\/t[dh]>/.test(html), 'a real <table> with a header row');
  const quoted = docToHtml(docInsertTable(docFromText('q', { quote: true }), 1, 1, 1).doc);
  ok(quoted.indexOf('</blockquote>') < quoted.indexOf('<table') && (quoted.match(/<blockquote/g) || []).length === (quoted.match(/<\/blockquote>/g) || []).length, 'a table closes the quote before it');
  const esc = docInsertTable(emptyDoc(), 0, 1, 1).doc;
  ok(docToHtml(docEdit(esc, 0, 0, '<script>&"', 0)).includes('&lt;script&gt;&amp;&quot;'), 'a cell is escaped like any text');
  eq(docToText(d2).split('\n'), ['before', 'Name      | Price |', '----------+-------+----', 'two lines |       | x|y', '', 'after']);
  const md = docToMarkdown(d2);
  eq(md.split('\n'), ['before', '| Name | Price |  |', '| --- | --- | --- |', '| two lines |  | x¦y |', '', 'after']);
  const fromMd = docFromMarkdown(md);
  const tm = tablesOf(fromMd)[0];
  ok(grid(fromMd) === '2x3h@1' && cell(fromMd, tm, 0, 1) === 'Price' && cell(fromMd, tm, 1, 0) === 'two lines' && cell(fromMd, tm, 1, 1) === '' && fromMd.text.startsWith('before\n') && fromMd.text.endsWith('\nafter'), 'markdown → table');
  const fm2 = docFromMarkdown('| **a** | b |\n| --- | --- |\n| c | d |');
  ok(grid(fm2) === '2x2h@0' && rangeHas(fm2, 0, 1, 'b') && fm2.text === 'a\nb\nc\nd', 'formatting inside a markdown cell');
  ok(grid(docFromMarkdown('| a | b |\nnot a rule\n| c | d |')) === '' && grid(docFromMarkdown('| a | b |\n| --- | --- |\n| c |')) === '', 'not a table without its rule, or with a ragged row');
  ok(grid(docFromMarkdown(`|${' x |'.repeat(TABLE_COLS + 1)}\n|${' --- |'.repeat(TABLE_COLS + 1)}`)) === '', 'a markdown table past the limits stays text');

  // copy and paste: one cell's text is text; more than one cell is their whole rows, a table again
  const [s1, e1] = cellRange(d2, tb, 0, 0);
  ok(grid(docSlice(d2, s1, e1)) === '' && docSlice(d2, s1, e1).text === 'Name');
  const [ra, rb] = tableRowsRange(d2, cellRange(d2, tb, 1, 0)[0] + 2, cellRange(d2, tb, 1, 1)[0]);
  eq([ra, rb], [cellRange(d2, tb, 1, 0)[0], cellRange(d2, tb, 1, 2)[1]]);
  eq(tableRowsRange(d2, s1, e1), [s1, e1], 'inside one cell the range is itself');
  eq(tableRowsRange(d2, 0, e1), [0, e1], 'from outside the table too');
  const rowPiece = docSlice(d2, ra, rb);
  ok(grid(rowPiece) === '1x3@0' && rowPiece.text === 'two lines\n\nx|y', 'a row copied is a table without the header');
  const ragged = docSlice(d2, s1, cellRange(d2, tb, 0, 1)[1]);
  ok(grid(ragged) === '' && ragged.text === 'Name\nPrice', 'part of a row is plain paragraphs');
  let pasted = docInsertCaret(docFromText('xy'), 1, 1, rowPiece);
  eq([pasted.doc.text, grid(pasted.doc), pasted.caret], ['x\ntwo lines\n\nx|y\ny', '1x3@1', 17]);
  pasted = docInsertCaret(d2, d2.text.length, d2.text.length, docSlice(d2, paraStart(d2, 1), cellRange(d2, tb, 1, 2)[1]));
  ok(grid(pasted.doc) === '2x3h@1,2x3h@8' || tablesOf(pasted.doc).length === 2, `a second copy of the table: ${grid(pasted.doc)}`);
  ok(new Set(tablesOf(pasted.doc).map((t) => t.id)).size === 2, 'with a number of its own');
  // into a cell a table is pasted as its text; so is a piece of several paragraphs
  pasted = docInsertCaret(d2, s1, e1, rowPiece);
  ok(grid(pasted.doc) === '2x3h@1' && cell(pasted.doc, tb, 0, 0) === 'two lines  x|y' && pasted.caret === s1 + 14, 'a table pasted into a cell');
  const plain2 = docInsert(d2, s1, s1, docFromText('p\nq'));
  ok(grid(plain2) === '2x3h@1' && cell(plain2, tb, 0, 0) === 'p qName' && cell(plain2, tb, 0, 1) === 'Price', 'paragraphs pasted into a cell');
  // a piece whose table is past the limits is refused, the document untouched
  const huge = { ...emptyDoc(), text: '\n'.repeat(TABLE_COLS + 1), sty: new Array(TABLE_COLS + 1).fill(0), paras: Array.from({ length: TABLE_COLS + 2 }, (_, i) => ({ tb: 1, tr: 0, tc: i, tn: TABLE_COLS + 2 })) };
  ok(docInsertCaret(d2, 0, 0, huge).doc === d2, 'a pasted table past the limits is refused');
  // the signature and a later edit don't disturb it
  const withSig = applySignature(d2, docFromText('Ana'));
  ok(grid(withSig) === '2x3h@1' && sigRange(withSig));
}

// ---- the ribbon's character and paragraph formats ----
{
  let f = docFromText('H2O and x2 big');
  f = docFormat(f, 1, 2, { sub: true });
  f = docFormat(f, 9, 10, { sup: true });
  ok(styleOf(f, 1).sub && !styleOf(f, 1).sup && styleOf(f, 9).sup);
  ok(styleOf(docFormat(f, 1, 2, { sup: true }), 1).sup && !styleOf(docFormat(f, 1, 2, { sup: true }), 1).sub, 'one or the other');
  ok(!styleOf(docFormat(f, 1, 2, { sub: false }), 1).sub);
  eq(styleOf({ ...f, sty: [intern(f, { sub: true, sup: true })] }, 0), { sub: true }, 'never both in a style');
  f = docFormat(f, 11, 14, { z: 16 });
  const h = docToHtml(f);
  ok(h.includes('H<sub>2</sub>O') && h.includes('x<sup>2</sup>') && h.includes('<span style="font-size:16pt">big</span>'), h);
  ok(docEqual(docParse(JSON.parse(JSON.stringify(docSerialize(f)))), f), 'kept in a draft');
  eq([8, 72, 10.5, 'large'].map((z) => styleOf(docFormat(f, 0, 1, { z }), 0).z), [8, 72, 10.5, 'large']);
  eq([7, 73, '16', NaN, 'giant', 'normal'].map((z) => styleOf(docFormat(f, 0, 1, { z }), 0).z), [undefined, undefined, undefined, undefined, undefined, undefined], 'sizes out of range are no size');
  eq([sizePx('small'), sizePx('normal'), sizePx(12), sizePx(undefined), sizePt('huge'), sizePt(14)], [12, 14, 16, 14, 18, 14]);
  eq([sizeStep('normal', 1), sizeStep('normal', -1), sizeStep(12, 1), sizeStep(14, -1), sizeStep(72, 1), sizeStep(8, -1), sizeStep('huge', 1), sizeStep(undefined, 1)], [11, 10, 14, 12, 72, 8, 20, 11]);
  ok(SIZE_STEPS.length === 14 && SIZE_STEPS[0] === 8 && SIZE_STEPS[13] === 72 && PAINT_KEYS.includes('sub') && !PAINT_KEYS.includes('a') && !PAINT_KEYS.includes('img'));
  ok(!typingStyle(docFormat(docFromText(OBJ + 'a'), 0, 1, { img: 'k1', alt: 'x' }), 1).alt, 'typing after a picture does not take its description');

  let p = docFromText('one\ntwo\nthree\nfour');
  p = docPara(p, 0, 0, (x) => ({ ...x, al: 'justify', ls: 1.5 }));
  p = docPara(p, 4, 4, (x) => ({ ...x, dir: 'rtl' }));
  p = docPara(p, 8, 8, (x) => ({ ...x, dir: 'rtl', al: 'end', ls: 2 }));
  p = docPara(p, 14, 14, (x) => ({ ...x, ls: 3, dir: 'up', al: 'middle' }));
  eq(p.paras, [{ al: 'justify', ls: 1.5 }, { dir: 'rtl' }, { al: 'end', ls: 2, dir: 'rtl' }, {}]);
  eq(docPara(p, 0, 0, (x) => ({ ...x, ls: 1 })).paras[0], { al: 'justify' }, 'single spacing is no mark');
  const ph = docToHtml(p);
  ok(ph.includes('<div style="text-align:justify;line-height:2.17;">one</div>') && ph.includes('<div dir="rtl">two</div>') && ph.includes('<div dir="rtl" style="text-align:left;line-height:2.9;">three</div>') && ph.includes('<div>four</div>'), ph);
  ok(docEqual(docParse(JSON.parse(JSON.stringify(docSerialize(p)))), p));
  ok(docToHtml(toggleList(p, 4, 4, 'ul')).includes('<li dir="rtl">two</li>'));
  // a new paragraph typed after one keeps its spacing and direction, like its alignment
  eq(docEdit(p, 3, 3, '\n', 0).paras[1], { al: 'justify', ls: 1.5 });

  // a picture's description
  let im = docEdit(emptyDoc(), 0, 0, OBJ, 0);
  im = docFormat(im, 0, 1, { img: 'k1', alt: '  A "chart"\n<of> sales  ' });
  eq(styleOf(im, 0), { img: 'k1', alt: 'A "chart" <of> sales' });
  const ih = docToHtml(im, { img: () => ({ cid: 'c1', name: 'chart.png' }) });
  ok(ih.includes('alt="A &quot;chart&quot; &lt;of&gt; sales"'), ih);
  ok(docToHtml(docFormat(im, 0, 1, { alt: null }), { img: () => ({ cid: 'c1', name: 'chart.png' }) }).includes('alt="chart.png"'), 'without one, the file name as before');
  eq(docToText(im), '[A "chart" <of> sales]');
  ok(docEqual(docParse(JSON.parse(JSON.stringify(docSerialize(im)))), im));
  eq(styleOf(docFormat(docFromText('a'), 0, 1, { alt: 'x' }), 0), {}, 'a description only on a picture');
  eq(styleOf(docFormat(im, 0, 1, { alt: 'y'.repeat(500) }), 0).alt.length, 200);
  eq(styleOf(docParse({ v: 1, t: 'a', r: [[0, 1]], s: [{ img: 'k1', alt: 'x' }], p: [{}] }), 0), {}, 'a picture style on a letter loses both');
}

console.log(`mail_richdoc_test: ${n} checks passed`);
