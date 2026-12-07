// The original message inside a reply (apps/mail/quotemodel.js), from server/: node tests/mail_quote_model_test.mjs
import assert from 'node:assert/strict';
import { quotable, treeToHtml, originalOf, originalHtml, originalText, withOriginal, previewTree, packOriginal, unpackOriginal, QUOTE_MAX_TREE, QUOTE_MAX_HTML, QUOTE_MAX_STORED } from '../../apps/mail/quotemodel.js';

let n = 0;
const ok = (c, m) => { assert.ok(c, m); n++; };
const eq = (a, b, m) => { assert.deepEqual(a, b, m); n++; };
const x = (text, s, l) => ({ t: 'x', x: text, ...(s ? { s } : {}), ...(l !== undefined ? { l } : {}) });
const tree = (blocks, more = {}) => ({ v: 1, blocks, remote: [], links: [], ...more });

// ---- what can be quoted ----
ok(!quotable(null) && !quotable({}) && !quotable({ v: 2, blocks: [x('a')] }) && !quotable(tree([])), 'not a tree, another version, empty');
ok(quotable(tree([x('hello')])), 'a small tree');
ok(!quotable(tree([x('a'.repeat(QUOTE_MAX_TREE))])), 'over the tree budget');
eq(treeToHtml(null), null, 'no tree, no HTML');
eq(treeToHtml({ blocks: 'x' }), null, 'blocks must be a list');

// ---- text is escaped, styles come only from known keys ----
eq(treeToHtml(tree([x('a <b> & "c" \'d\'')])), '<div>a &lt;b&gt; &amp; &quot;c&quot; &#39;d&#39;</div>', 'text escaped');
eq(treeToHtml(tree([x('bold', { _: 0, b: 1, i: 1, u: 1, st: 1, c: '#ff0000', bg: '#00ff0080', fs: 18, mono: 1 })])),
  '<div><span style="font-weight:bold;font-style:italic;text-decoration:underline line-through;font-family:monospace;color:#ff0000;background-color:rgba(0,255,0,0.50);font-size:18px">bold</span></div>',
  'a styled run');
ok(!treeToHtml(tree([x('z', { c: 'red;background:url(http://evil/x)', fs: '18px;position:fixed' })])).includes('url('), 'a color that is not #hex is no color');
ok(!treeToHtml(tree([x('z', { c: 'expression(alert(1))' })])).includes('expression'), 'no CSS expressions');
eq(treeToHtml(tree([x('z', { fs: 99999 })])), '<div><span style="font-size:96px">z</span></div>', 'sizes are clamped');
eq(treeToHtml(tree([x('a\u0000b\u0007c\nd')])), '<div>abc<br>d</div>', 'control characters go, a newline is a break');
eq(treeToHtml(tree([{ t: 'script', c: [x('alert(1)')] }, { t: 'iframe', src: 'http://e' }, x('ok')])), '<div>ok</div>', 'unknown nodes are left out');
ok(!/<img|<script|href=/i.test(treeToHtml(tree([x('<img src=x onerror=alert(1)>'), x('<script>1</script>', null, 0)], { links: [{ h: 'javascript:alert(1)' }] }))), 'markup in a text stays text, and nothing runs');

// ---- links: only the cleaned http, https and mailto ones ----
const L = { links: [{ h: 'https://example.org/a?b=1&c=2', o: 'https://track.example/r?u=…' }, { h: 'javascript:alert(1)' }, { h: 'mailto:a@b.org' }, { h: 'https://x.org/"><script>' }, { h: 'data:text/html,hi' }] };
eq(treeToHtml(tree([x('site', null, 0)], L)), '<div><a href="https://example.org/a?b=1&amp;c=2">site</a></div>', 'the cleaned address, escaped');
eq(treeToHtml(tree([x('bad', null, 1)], L)), '<div>bad</div>', 'javascript: is no link');
eq(treeToHtml(tree([x('mail', null, 2)], L)), '<div><a href="mailto:a@b.org">mail</a></div>', 'mailto');
eq(treeToHtml(tree([x('q', null, 3)], L)), '<div>q</div>', 'an address with quotes or brackets is no link');
eq(treeToHtml(tree([x('d', null, 4), x('n', null, 99), x('m', null, -1), x('s', null, '0')], L)), '<div>dnms</div>', 'data:, a missing index, a negative one, a string');

// ---- blocks, lists, tables ----
eq(treeToHtml(tree([{ t: 'blk', s: { _: 0, a: 'c', p: [4, 8, 4, 8], mt: 10, bg: '#eeeeee', bw: 1, bc: '#000000', r: 6, wp: 50 }, c: [x('hi')] }])),
  '<div><div style="background-color:#eeeeee;text-align:center;padding:4px 8px 4px 8px;margin-top:10px;width:50%;border:1px solid #000000;border-radius:6px">hi</div></div>', 'a block');
eq(treeToHtml(tree([{ t: 'blk', mk: '•', c: [x('one')] }, { t: 'blk', mk: '3.', c: [x('three')] }, { t: 'blk', mk: '<b>', c: [x('odd')] }])),
  '<div><ul style="margin:0;padding-left:28px"><li>one</li></ul><ol start="3" style="margin:0;padding-left:28px"><li>three</li></ol><ul style="margin:0;padding-left:28px"><li>odd</li></ul></div>',
  'list items keep their marks; a mark is never written as HTML');
const tbl = { t: 'tbl', cp: 6, s: { _: 0, sp: 2, w: 400 }, c: [{ t: 'tr', c: [{ t: 'td', cs: 2, s: { _: 0, va: 't', ca: 'e', bg: '#fafafa' }, c: [x('Market')] }] },
  { t: 'tr', c: [{ t: 'td', c: [x('Ecuador')] }, { t: 'td', c: [x('$0.0113')] }] }] };
eq(treeToHtml(tree([tbl])),
  '<div><table cellpadding="6" cellspacing="2" border="0" style="width:400px;border-collapse:separate"><tbody><tr><td colspan="2" valign="top" align="right" style="background-color:#fafafa">Market</td></tr>'
  + '<tr><td>Ecuador</td><td>$0.0113</td></tr></tbody></table></div>', 'a table stays a table');
eq(treeToHtml(tree([{ t: 'br' }, { t: 'hr' }])), '<div><br><hr style="border:none;border-top:1px solid #cccccc;margin:8px 0"></div>', 'breaks and rules');
eq(treeToHtml(tree([x('p')], { bg: '#102030' })), '<div style="background-color:#102030;color:#1f1f1f;padding:8px">p</div>', "the sender's paper");
eq(treeToHtml(tree([x('p')], { colors: 1 })), '<div style="background-color:#ffffff;color:#1f1f1f;padding:8px">p</div>', 'colors of its own: on white');

// ---- pictures ----
const P = { remote: ['https://img.example/logo.png', 'http://x/"onerror="1', 'file:///etc/passwd'] };
eq(treeToHtml(tree([{ t: 'img', src: 'r:0', w: 120, h: 40, alt: 'Logo "A"', d: 1 }], P)),
  '<div><img src="https://img.example/logo.png" alt="Logo &quot;A&quot;" width="120" height="40" style="max-width:100%;border:0;display:block"></div>', 'a remote picture keeps its address');
eq(treeToHtml(tree([{ t: 'img', src: 'r:1', alt: 'x' }, { t: 'img', src: 'r:2' }, { t: 'img', src: 'r:7', alt: 'gone' }], P)),
  '<div><span style="color:#888888">[x]</span><span style="color:#888888">[gone]</span></div>', 'an odd address, a file and a missing index are never a src');
eq(treeToHtml(tree([{ t: 'img', src: 'cid:abc', alt: 'Chart' }, { t: 'img', src: 'd:0' }])), '<div><span style="color:#888888">[Chart]</span></div>', 'cid: and data: pictures are not sent again');
eq(previewTree(tree([{ t: 'blk', c: [{ t: 'img', src: 'cid:abc', alt: 'Chart' }, { t: 'img', src: 'd:0' }, { t: 'img', src: 'r:0' }, x('t')] }], P)).blocks,
  [{ t: 'blk', c: [{ t: 'x', x: '[Chart]', s: { c: '#888888' } }, { t: 'img', src: 'r:0' }, x('t')] }], 'the window shows what is sent');

// ---- bounds ----
let deep = x('bottom');
for (let i = 0; i < 200; i++) deep = { t: 'blk', c: [deep] };
eq(treeToHtml(tree([deep])), null, 'too deep');
const big = tree(Array.from({ length: 40 }, () => x('y'.repeat(QUOTE_MAX_HTML / 30))));
eq(treeToHtml(big), null, 'over the HTML budget');

// ---- the compose window's block and both parts of the message ----
const msg = { acct: 'a1', folder: 'INBOX', uid: 7, extra: 'no' };
eq(originalOf({ head: 'On Tuesday, Ana wrote:', text: 'plain', quoted: true }, msg), null, 'no HTML: quoted as text, as before');
eq(originalOf({ head: 'h', text: 't', quoted: true, html: big }, msg), null, 'too big: quoted as text');
// what a held or scheduled message keeps in the outbox stays under its limit, however JSON escapes it
ok(originalOf({ head: 'h', text: 't', quoted: true, html: tree([x('é'.repeat(150000))]) }, msg) !== null, 'well under the stored budget');
eq(originalOf({ head: 'h', text: 't', quoted: true, html: tree([x('é'.repeat(210000))]) }, msg), null, 'non-ASCII counted at its worst: over the stored budget');
ok(210000 * 6 > QUOTE_MAX_STORED && 210000 < QUOTE_MAX_TREE, 'that tree was within the plain budgets');
const o = originalOf({ head: 'On Tuesday, Ana <ana@x.org> wrote:', text: 'Market\nEcuador $0.0113', quoted: true, html: tree([tbl]) }, msg);
eq(o.msg, { acct: 'a1', folder: 'INBOX', uid: 7 }, 'only the message it came from');
ok(originalHtml(o).startsWith('<div style="margin:16px 0 8px 0;color:#555555">On Tuesday, Ana &lt;ana@x.org&gt; wrote:</div><blockquote '), 'the header line, escaped, then the quote');
ok(originalHtml(o).includes('<table ') && originalHtml(o).endsWith('</blockquote>'), 'the original inside the blockquote');
eq(originalText(o), 'On Tuesday, Ana <ana@x.org> wrote:\n> Market\n> Ecuador $0.0113', 'the text part quotes it');
const f = originalOf({ head: '---------- Forwarded ----------\nFrom: Ana <ana@x.org>', text: 'body', quoted: false, html: tree([x('body')]) }, msg);
ok(!originalHtml(f).includes('<blockquote') && originalHtml(f).includes('Forwarded ----------<br>From: Ana &lt;ana@x.org&gt;'), 'a forward: as it was, under its header lines');
eq(originalText(f), '---------- Forwarded ----------\nFrom: Ana <ana@x.org>\n\nbody', 'a forward as text');
const w = withOriginal('<div>Thanks!</div>', 'Thanks!\n\n', o);
ok(w.html.startsWith('<div>Thanks!</div><div style="margin:16px') && w.text === `Thanks!\n\n${originalText(o)}`, 'own words first, then the original');
eq(withOriginal('<div>a</div>', 'a', null), { html: '<div>a</div>', text: 'a' }, 'nothing to add');
eq(originalHtml(null), '', 'no original');

// ---- as the outbox and a recovery copy keep it: the tree as one string (lord-maild re-serializes only 40 levels) ----
const pk = packOriginal(o);
ok(typeof pk.tree === 'string' && pk.head === o.head && pk.text === o.text && pk.quoted === true && !('html' in pk), 'packed: no nested tree');
eq(unpackOriginal(JSON.parse(JSON.stringify(pk))), o, 'and back, the same block');
eq([unpackOriginal(null), unpackOriginal({ tree: '{' }), unpackOriginal({ tree: 'x'.repeat(QUOTE_MAX_TREE + 1) }), unpackOriginal({ tree: '{"v":1,"blocks":[]}' }), unpackOriginal({ html: tree([tbl]) })],
  [null, null, null, null, null], 'junk, too big, an empty tree or the old shape: no block');
eq(packOriginal(null), null, 'nothing to pack');

console.log(`mail-quote-model-test: ${n} checks passed`);
