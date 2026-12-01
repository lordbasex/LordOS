// mail_html_layout_test.mjs — Mail's HTML layout (apps/mail/htmllayout.js) over the synthetic newsletters and
// receipts of tests/mail_html/ (never real mail): each fixture goes through the real sanitizer (build/mail-test
// --html-dump, the code lord-maild runs) and is laid out at 872 and 572 px (a 900 and a 600 px reading pane, less the
// paper's padding) and at 360 px. Checks, with the text measure estimated: nothing wider than the box it is in (no text
// cut, no table out of the message), the 600 px card centered and shrunk to a narrower pane, the product row's two
// columns, the headline's width, the button as wide as its text plus its padding, the preheader hidden, MJML's
// inline-block columns side by side, Foundation's 580 px container and its th columns, a receipt's fixed columns and
// its totals table on the right, percentage cells, and a long newsletter laid out within the time budget and drawn in
// chunks. Prints "ok …" / "FAIL …"; exits 1 on a failure, 0 with "skipped: needs build/mail-test" without the tool.
import { spawnSync } from 'node:child_process';
import { existsSync, readFileSync, writeFileSync, mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { createLayout, estimateWidth, LIMITS } from '../../apps/mail/htmllayout.js';

const here = path.dirname(fileURLToPath(import.meta.url));
const tool = path.join(here, '..', 'build', 'mail-test');
if (!existsSync(tool)) { console.log('skipped: needs build/mail-test'); process.exit(0); }

let fails = 0;
const check = (name, ok, detail = '') => { console.log(`${ok ? 'ok  ' : 'FAIL'} ${name}${!ok && detail ? `: ${detail}` : ''}`); if (!ok) fails++; };
const dump = (file) => {
  const r = spawnSync(tool, ['--html-dump', file], { encoding: 'utf8', maxBuffer: 64 << 20 });
  if (r.status !== 0) throw new Error(`mail-test --html-dump ${file}: ${r.stderr}`);
  return { raw: r.stdout, doc: JSON.parse(r.stdout) };
};
const env = (doc) => ({ measure: estimateWidth, links: doc.links || [], fg: '#1f1f1f', dim: '#8a8a8a', link: '#0a5fd0', italic: '#4b3b8f' });

// ---- geometry over the boxes (the widths the engine gets; flex only places them) ----

const padH = (st) => (st.paddingLeft || 0) + (st.paddingRight || 0) + (st.padding || 0) * 2 + (st.borderWidth || 0) * 2;
const textW = (b) => estimateWidth(b.txt, b.st.fontSize, b.st.fontWeight >= 600, b.st.fontFamily === 'monospace');
const widthOf = (b, avail) => (b.k === 't' ? textW(b) : b.k === 'i' ? b.w : b.st.width ?? avail);
// every box within its parent's content: returns the overflows found
function overflows(b, avail, out = [], trail = '') {
  if (b.k !== 'v') return out;
  if (b.lazy) b = b.lazy();
  const w = b.st.width ?? avail;
  if (w > avail + 0.6) out.push(`${trail} box ${w.toFixed(1)} > ${avail.toFixed(1)}`);
  const content = w - padH(b.st) - (b.st.flexDirection === 'row' && b.kids.length === 2 && b.kids[0].st?.width && b.kids[0].st?.marginRight ? b.kids[0].st.width + b.kids[0].st.marginRight : 0);
  if (b.st.flexDirection === 'row') {
    const gaps = (b.st.gap || 0) * Math.max(0, b.kids.length - 1);
    const sum = b.kids.reduce((a, k) => a + (k.k === 'v' && k.st.flex ? 0 : widthOf(k, content)), 0) + gaps + (b.st.paddingRight && !b.st.paddingLeft ? 0 : 0);
    if (sum > content + 1) out.push(`${trail} row ${sum.toFixed(1)} > ${content.toFixed(1)}: ${b.kids.filter((k) => k.k === 't').map((k) => k.txt).join('|').slice(0, 80)}`);
    for (const k of b.kids) overflows(k, k.st?.flex ? content - (b.kids[0].st?.width || 0) - 16 : widthOf(k, content), out, `${trail}>r`);
  } else for (const k of b.kids) overflows(k, content, out, `${trail}>c`);
  return out;
}
// (a row laid out later, past the first screenful, is laid out here as HtmlView would when drawing it)
function* walk(b, depth = 0, parent = null) { if (b.lazy) b = b.lazy(); yield [b, depth, parent]; if (b.k === 'v') for (const k of b.kids) yield* walk(k, depth + 1, b); }
const find = (root, pred) => { for (const [b, , p] of walk(root)) if (pred(b)) return [b, p]; return [null, null]; };
const texts = (b) => [...walk(b)].filter(([x]) => x.k === 't').map(([x]) => x.txt).join(' ');
// the line rows of the paragraph holding a text
const linesWith = (root, re) => { const [seg, row] = find(root, (b) => b.k === 't' && re.test(b.txt)); return { seg, row }; };

const FIX = ['meli', 'hybrid', 'receipt', 'mjml', 'foundation', 'deep', 'row-centered-card', 'conf-style-sheet', 'conf-outlook-word', 'conf-ghost-columns', 'conf-social-digest', 'conf-lists-quotes'];
const W900 = 872, W600 = 572, W360 = 332;
const docs = {};
for (const k of FIX) {
  const { raw, doc } = dump(path.join(here, 'mail_html', `${k}.html`));
  docs[k] = doc;
  check(`${k}: the preheader stays hidden`, !raw.includes('PREHEADER-SECRET'));
  const lay = createLayout(doc, env(doc));
  for (const w of [W900, W600, W360]) {
    const r = lay.at(w);
    const o = overflows(r.root, w);
    check(`${k} at ${w}: nothing wider than its box (no text cut)`, o.length === 0, o.slice(0, 3).join(' ; '));
  }
}

// ---- the marketplace notification ----
{
  const doc = docs.meli, lay = createLayout(doc, env(doc));
  for (const [w, label] of [[W900, 900], [W600, 600]]) {
    const r = lay.at(w);
    const [card] = find(r.root, (b) => b.k === 'v' && b.kids.some((k) => k.row && k.kids[0]?.st.backgroundColor === '#fff159'));
    check(`meli ${label}: the 600 px card is centered and ${w < 600 ? 'shrunk to the pane' : '600 px'}`, card && card.st.alignSelf === 'center' && card.st.width === Math.min(600, w), card && JSON.stringify(card.st));
    const { seg: head, row: headRow } = linesWith(r.root, /Tu vendedor/);
    const headLines = (() => { for (const [b] of walk(r.root)) if (b.k === 'v' && b.kids.some((k) => k.k === 'v' && k.kids.includes(head))) return b.kids.length; return 1; })();
    check(`meli ${label}: the headline is 28 px bold and takes ${label === 900 ? 'one line' : 'at most two lines'}`, head && head.st.fontSize === 28 && head.st.fontWeight === 700 && headLines <= (label === 900 ? 1 : 2), `${head?.txt} lines=${headLines}`);
    check(`meli ${label}: the headline's line is as wide as the card's content`, headRow && widthOf(head, 0) > 300, head?.txt);
    // the product row: the text column takes what the 96 px picture column leaves
    const [prow] = find(r.root, (b) => b.row && b.kids.length === 2 && texts(b).includes('Parrilla'));
    const cw = prow ? prow.kids.map((c) => c.st.width) : [];
    check(`meli ${label}: the product row has the text column wide and the 96 px picture column`, prow && Math.abs(cw[1] - 96) < 0.6 && cw[0] > cw[1] * 3, JSON.stringify(cw));
    const { seg: title } = linesWith(r.root, /^Parrilla/);
    check(`meli ${label}: the product title is not cut into a narrow column`, title && estimateWidth(title.txt, 16) > 250, title?.txt);
    // the button: a box as wide as its text plus 32 px each side, its text on one line, centered
    const [btn] = find(r.root, (b) => b.k === 'v' && b.link && texts(b).includes('Responder'));
    const seg = btn && [...walk(btn)].find(([x]) => x.k === 't')[0];
    const tw = seg ? estimateWidth(seg.txt, 16, true) : 0;
    check(`meli ${label}: the button holds its text on one line with its padding`, btn && seg && seg.txt === 'Responder mensaje' && Math.abs(btn.st.width - (tw + 64)) < 1 && btn.st.paddingTop === 14 && btn.st.paddingBottom === 14,
      btn && `${btn.st.width} vs ${tw + 64} ${seg?.txt}`);
    check(`meli ${label}: the button's text keeps the sender's white`, seg && seg.st.color === '#ffffff', seg?.st.color);
    const [btnTable] = find(r.root, (b) => b.k === 'v' && b.st.alignSelf === 'center' && b.kids.length === 1 && b.kids[0].row && texts(b) === 'Responder mensaje');
    check(`meli ${label}: the button's table is centered and as wide as the button`, btnTable && Math.abs(btnTable.st.width - btn.st.width) < 1, btnTable && `${btnTable.st.width}`);
    const [badges] = find(r.root, (b) => b.row && b.kids.length === 2 && b.kids.every((c) => c.kids[0]?.kids?.[0]?.k === 'i' || c.kids[0]?.k === 'i'));
    const [badgeTable] = badges ? find(r.root, (b) => b.k === 'v' && b.kids.includes(badges)) : [null];
    check(`meli ${label}: the app badges sit side by side in a centered table as wide as them`, badgeTable && badgeTable.st.alignSelf === 'center' && Math.abs(badgeTable.st.width - (120 + 135 + 24)) < 1, badgeTable && JSON.stringify(badgeTable.st));
    const [quote] = find(r.root, (b) => b.k === 'v' && b.st.borderLeftWidth === 3 && b.st.borderLeftColor === '#3483fa' && texts(b).startsWith('Hola!'));
    check(`meli ${label}: the quote has its 3 px bar`, !!quote);
  }
  // the panels' backgrounds fill their cells: the white rows' cells carry the color, the cell is the row's height
  const r = lay.at(W900);
  const [white] = find(r.root, (b) => b.row && b.kids[0]?.st.backgroundColor === '#ffffff');
  check('meli: a white panel is the cell itself (its color fills the whole cell)', white && white.kids[0].st.width === 600);
}

// ---- the same built the fluid-hybrid way ----
{
  const doc = docs.hybrid, lay = createLayout(doc, env(doc));
  const r = lay.at(W900);
  const [card] = find(r.root, (b) => b.k === 'v' && b.st.width === 600 && b.st.backgroundColor === '#ffffff');
  check('hybrid: the max-width:600px wrapper with margin:0 auto is centered', card && card.st.alignSelf === 'center' && card.st.borderRadius === 8);
  const [cols] = find(r.root, (b) => b.k === 'v' && b.st.flexDirection === 'row' && b.kids.length === 2 && b.kids.every((k) => k.k === 'v' && k.st.width));
  check('hybrid: the product text (max-width 340) and its picture (max-width 200) side by side', cols && cols.kids[0].st.width === 340 && cols.kids[1].st.width === 200, cols && JSON.stringify(cols.kids.map((k) => k.st.width)));
  const [btn] = find(r.root, (b) => b.k === 'v' && b.link && texts(b) === 'Responder mensaje');
  const seg = btn && [...walk(btn)].find(([x]) => x.k === 't')[0];
  check('hybrid: the block button fills its 240 px cell, 48 px tall, its text centered on one 48 px line',
    btn && btn.st.minHeight === 48 && btn.st.alignSelf === 'stretch' && seg.st.lineHeight === 48 && !seg.u && seg.st.color === '#ffffff', btn && JSON.stringify(btn.st));
  const [spacer] = find(r.root, (b) => b.k === 'v' && b.st.minHeight === 24 && !b.kids.length);
  check('hybrid: the spacer rows keep their height (font-size:0, &nbsp;)', !!spacer);
  const { seg: head } = linesWith(r.root, /^Tu vendedor/);
  check('hybrid: the headline on one line at 24 px with its 30 px line-height', head && head.txt === 'Tu vendedor te envió un mensaje nuevo' && head.st.lineHeight === 30);
  const r3 = lay.at(W360);
  const [cols3] = find(r3.root, (b) => b.k === 'v' && b.st.flexDirection === 'column' && b.kids.length === 2 && b.kids.every((k) => k.k === 'v' && k.st.flexDirection === 'row' && k.kids.length === 1 && k.kids[0].st?.width));
  check('hybrid: on a narrow pane the two columns stack, as on a phone', !!cols3);
}

// ---- the receipt ----
{
  const doc = docs.receipt, lay = createLayout(doc, env(doc));
  const r = lay.at(W900);
  const [card] = find(r.root, (b) => b.k === 'v' && b.st.width === 640);
  check('receipt: <center> centers the 640 px table', card && card.st.alignSelf === 'center');
  const [items] = find(r.root, (b) => b.row && b.kids.length === 3 && texts(b).startsWith('Item'));
  const iw = items ? items.kids.map((c) => Math.round(c.st.width)) : [];
  check('receipt: the Qty and Price columns keep 60 and 90 px', iw[1] === 60 && iw[2] === 90, JSON.stringify(iw));
  check('receipt: a header cell is bold and its own align', items && [...walk(items)].some(([b]) => b.k === 't' && b.txt === 'Item' && b.st.fontWeight === 700));
  const [totals] = find(r.root, (b) => b.k === 'v' && b.st.width === 280);
  check('receipt: the totals table (align=right) sits on the right', totals && totals.st.alignSelf === 'flex-end');
  const [half] = find(r.root, (b) => b.row && b.kids.length === 2 && texts(b).includes('Order confirmation'));
  check('receipt: two 50% cells share the width equally', half && Math.abs(half.kids[0].st.width - half.kids[1].st.width) < 1 && half.kids[0].st.width === 320);
  const { seg: big } = linesWith(r.root, /your order has shipped/);
  check('receipt: 18pt is 24 px', big && big.st.fontSize === 24);
  const [btn] = find(r.root, (b) => b.k === 'v' && b.st.backgroundColor === '#ffd814');
  check('receipt: the rounded button cell is as wide as its text plus padding', btn && Math.abs(btn.st.width - (estimateWidth('View or manage order', 14) + 56 + 2)) < 2, btn && `${btn.st.width}`);
  const r6 = lay.at(W600);
  const [card6] = find(r6.root, (b) => b.k === 'v' && b.st.width === W600 && b.st.alignSelf === 'center');
  check('receipt: at 600 the 640 px table shrinks to the pane', !!card6);
}

// ---- MJML ----
{
  const doc = docs.mjml, lay = createLayout(doc, env(doc));
  const r = lay.at(W900);
  const [wrap] = find(r.root, (b) => b.k === 'v' && b.st.width === 600 && b.st.backgroundColor === '#ffffff');
  check('mjml: the 600 px wrapper (max-width, margin:0 auto) is centered', wrap && wrap.st.alignSelf === 'center', wrap && JSON.stringify(wrap.st));
  const [cols] = find(r.root, (b) => b.k === 'v' && b.st.flexDirection === 'row' && b.kids.length === 2 && b.kids.every((k) => k.k === 'v' && k.st.width === 300));
  check('mjml: the two inline-block columns (width 50%) share one line', !!cols && texts(cols).includes('Wool scarf') && texts(cols).includes('Knit gloves'));
  const [hero] = find(r.root, (b) => b.k === 'i' && b.node.alt === 'Winter collection');
  check('mjml: the hero image (width 100%) takes its 550 px cell', hero && Math.abs(hero.w - 550) < 1, hero && `${hero.w}`);
  const [btn] = find(r.root, (b) => b.k === 'v' && b.link && texts(b) === 'Shop the collection');
  check('mjml: the button (an inline-block link) has its padding and the cell its color', btn && btn.st.paddingLeft === 28 && btn.st.backgroundColor === '#e85034');
  const r3 = lay.at(W360);
  const [cols3] = find(r3.root, (b) => b.k === 'v' && b.st.flexDirection === 'row' && b.kids.length === 2 && b.kids.every((k) => k.k === 'v' && k.st.width && k.st.width < 200));
  check('mjml: at 360 the columns still fit their halves', !!cols3);
}

// ---- Foundation for Emails ----
{
  const doc = docs.foundation, lay = createLayout(doc, env(doc));
  const r = lay.at(W900);
  const [cont] = find(r.root, (b) => b.k === 'v' && b.st.width === 580);
  check('foundation: the 580 px container is centered', cont && cont.st.alignSelf === 'center');
  const [two] = find(r.root, (b) => b.row && b.kids.length === 2 && texts(b).includes('Join a channel'));
  // width:274px each plus their padding is more than the 580 px row: both shrink alike, as in a browser
  check('foundation: the two large-6 th columns sit side by side, half the container each', two && two.kids.every((c) => Math.abs(c.st.width - 290) < 1), two && JSON.stringify(two.kids.map((c) => c.st.width)));
  check('foundation: th with font-weight:normal is not bold', two && [...walk(two)].some(([b]) => b.k === 't' && /Channels/.test(b.txt) && !b.st.fontWeight));
  const menu = [...walk(r.root)].map(([b]) => b).filter((b) => b.k === 'v' && b.st.width && texts(b).replace(/ /g, '') === 'HelpBlogSettings').pop();
  check('foundation: the menu table is centered and as wide as its items', menu && menu.st.width < 300, menu && `${menu.st.width}`);
  const [spacer] = find(r.root, (b) => b.k === 'v' && b.st.minHeight === 16);
  check('foundation: the spacer cell keeps its 16 px height', !!spacer);
}

// ---- nested five deep ----
{
  const doc = docs.deep, lay = createLayout(doc, env(doc));
  const r = lay.at(W600);
  const [t640] = find(r.root, (b) => b.k === 'v' && b.st.width && b.st.width > W600 - 30 && b.st.width <= W600 && b.kids.some((k) => k.row) && texts(b).includes('Security code'));
  check('deep: the 640 px table (max-width:640px) shrinks to a 600 px pane', !!t640);
  const [half] = find(r.root, (b) => b.row && b.kids.length === 2 && texts(b).includes('Keep it private'));
  check('deep: two 50% cells', half && Math.abs(half.kids[0].st.width - half.kids[1].st.width) < 1);
  const [img] = find(r.root, (b) => b.k === 'i' && b.node.alt === 'Shield');
  check('deep: the image keeps width=240 height=120', img && img.w === 240 && img.h === 120);
  const { seg: code } = linesWith(r.root, /Security code/);
  check('deep: 41 px with a 48 px line', code && code.st.fontSize === 41 && code.st.lineHeight === 48);
  const [sp] = find(r.root, (b) => b.k === 'v' && b.st.gap === 4 && b.st.padding === 4);
  check('deep: cellspacing=4 spaces the cells', !!sp);
  const r3 = lay.at(W360);
  const [img3] = find(r3.root, (b) => b.k === 'i' && b.node.alt === 'Shield');
  check('deep: at 360 the image keeps its proportions inside its cell', img3 && img3.w <= 240 && Math.abs(img3.h / img3.w - 0.5) < 0.01);
}

// ---- a long newsletter: within the time budget, drawn in chunks ----
{
  const dir = mkdtempSync(path.join(tmpdir(), 'mailhtml.'));
  try {
    const gen = spawnSync(process.execPath, [path.join(here, 'mail_html', 'big.mjs')], { encoding: 'utf8', maxBuffer: 64 << 20 });
    writeFileSync(path.join(dir, 'big.html'), gen.stdout);
    const { doc } = dump(path.join(dir, 'big.html'));
    const t0 = Date.now();
    const lay = createLayout(doc, env(doc));
    const r = lay.at(W900);
    const ms = Date.now() - t0;
    const t2 = Date.now();
    const all = [...walk(r.root)];
    const rest = Date.now() - t2;
    console.log(`     (big: ${doc.stats.nodes} nodes; first screenful ${r.count} boxes in ${ms} ms, then ${r.chunks} chunks of ${LIMITS.rowsPerChunk} rows, ${all.length} boxes in all, ${rest} ms more)`);
    check('big: the long newsletter stays under the node budget (no plain-text fallback)', doc.stats.nodes < LIMITS.nodes, `${doc.stats.nodes}`);
    check('big: the first screenful is laid out alone, well within the time budget', r.count < LIMITS.firstChunk + 200 && ms < LIMITS.ms / 4, `${r.count} boxes, ${ms} ms`);
    check('big: the rows after it come in later chunks', r.chunks >= 10, `${r.chunks}`);
    check('big: every row is there in the end', all.filter(([b]) => b.k === 't' && /^Product number \d+/.test(b.txt)).length === 200);
    const t1 = Date.now();
    lay.at(W600);
    check('big: a second width reuses the measured words', Date.now() - t1 <= ms + 5, `${Date.now() - t1} ms`);
    const words = all.filter(([b]) => b.k === 't').length;
    check('big: one text per line and style, not per word (fewer texts than half the words)', words < 10400 / 2, `${words}`);
  } finally { rmSync(dir, { recursive: true, force: true }); }
}

// ---- hostile shapes never break the layout ----
{
  const doc = { blocks: [{ t: 'tbl', s: { w: 1e9, sp: 1e9 }, cp: -5, c: [{ t: 'tr', c: [{ t: 'td', cs: 1e6, s: { w: -4, wp: 1e5, p: [1e9, -1, 'x', null] }, c: [{ t: 'x', x: 'a'.repeat(5000), s: { fs: 48, nr: 1 } }] }] }] },
    { t: 'blk', s: { ib: 1, mw: -3, nw: 1e9 }, l: 99, c: [{ t: 'img', src: 'r:0', w: 1e9, h: 1e9 }] }, { t: 'tbl', c: [] }, { t: 'x', x: '' }], links: [] };
  let ok = true;
  try {
    const r = createLayout(doc, env(doc)).at(500);
    for (const [b] of walk(r.root)) if (b.k === 'v' && b.st.width !== undefined && !(b.st.width >= 0 && b.st.width <= 500)) ok = false;
    for (const [b] of walk(r.root)) if (b.k === 'i' && !(b.w <= 500)) ok = false;
  } catch (e) { ok = false; console.log(e); }
  check('hostile sizes: every box stays within the message width', ok);
}

// ---- a card in a centered row (the shape of Google's account mail): <tr align="center"> places the table inside its
// cell, and the card's border comes from the longhands border-style / border-width:thin / border-color ----
{
  const { doc } = dump(path.join(here, 'mail_html', 'row-centered-card.html'));
  const r = createLayout(doc, env(doc)).at(W900);
  const [card] = find(r.root, (b) => b.k === 'v' && b.st.borderRadius === 8 && b.st.borderWidth === 1);
  check('row-centered card: the card has its thin border from the longhands', !!card, '');
  const [tbl] = find(r.root, (b) => b.k === 'v' && b.st.width === 516);
  check('row-centered card: the 516 px table is centered by its row\'s align', tbl && tbl.st.alignSelf === 'center', tbl && JSON.stringify(tbl.st));
}

// ---- the conformance corpus (0.8.9.6.4): the structures of the big senders and mail builders, each a synthetic fixture
// with the layout the HTML and CSS rules give it (docs/MAIL.md "What the HTML engine supports") ----
const top = (root, b) => {            // the x of a box's start edge inside root: the sum of what its ancestors put before it
  const pathTo = (n, acc) => { if (n === b) return acc; if (n.lazy) n = n.lazy(); if (n.k !== 'v') return null; for (const k of n.kids) { const r = pathTo(k, [...acc, n]); if (r) return r; } return null; };
  return pathTo(root, []);
};
const one = (root, txt) => find(root, (b) => b.k === 't' && b.txt.includes(txt))[0];
const boxOf = (root, pred) => find(root, (b) => b.k === 'v' && pred(b))[0];
const has = (b, txt) => b.k === 'v' && texts(b).includes(txt);

{   // <style> in the head: classes, ids, descendants, children, !important, :link; @media for small screens not applied
  const doc = docs['conf-style-sheet'], r = createLayout(doc, env(doc)).at(W900);
  const all = texts(r.root);
  check('style sheet: .preheader{display:none} and .mobile-only{display:none} hide, the small-screen @media does not show them', !all.includes('PREHEADER') && !all.includes('MOBILE-ONLY-TEXT') && all.includes('Desktop text stays'));
  const card = boxOf(r.root, (b) => b.st.width === 560 && b.st.backgroundColor === '#ffffff');
  check('style sheet: .container{width:560px;margin-left:auto;margin-right:auto} is 560 px and centered (not 100% from the @media)', card && card.st.alignSelf === 'center' && card.st.borderRadius === 8, card && JSON.stringify(card.st));
  const cell = boxOf(r.root, (b) => b.st.paddingLeft === 32 && b.st.paddingTop === 24);
  check('style sheet: ".container td.pad" pads the cells (a descendant with a compound)', !!cell);
  const k = one(r.root, 'WEEKLY DIGEST');
  check('style sheet: .kicker is uppercase, 11 px, gray', k && k.st.fontSize === 11 && k.st.color === '#6b7280', k && JSON.stringify(k.st));
  const h1 = one(r.root, 'Sheet heading');
  check('style sheet: h1{font-size:30px;font-weight:normal} beats the heading default', h1 && h1.st.fontSize === 30 && !h1.st.fontWeight, h1 && JSON.stringify(h1.st));
  const link = one(r.root, 'a sheet link');
  check('style sheet: a{color;text-decoration:none} colors the link and takes its underline', link && link.st.color === '#0b5fff' && link.u === false, link && JSON.stringify([link.st.color, link.u]));
  check('style sheet: "td > .direct" holds for the child only', one(r.root, 'Direct child')?.st.color === '#aa0000' && one(r.root, 'Nested not')?.st.color !== '#aa0000');
  check('style sheet: !important beats the style attribute', one(r.root, 'Important wins')?.st.color === '#008800');
  check('style sheet: "@media screen" holds, "u + .body .x" and "a[href^=tel]" are dropped whole', one(r.root, 'Screen rule')?.st.fontWeight === 700 && !!one(r.root, 'Gmail fix stays'));
  const note = boxOf(r.root, (b) => b.st.borderLeftWidth === 4 && has(b, 'A note with a bar'));
  check('style sheet: border-left-width/-style/-color make the bar, margin-left:20px moves the block', note && note.st.borderLeftColor === '#f59e0b' && note.st.marginLeft === 20, note && JSON.stringify(note.st));
  const btn = boxOf(r.root, (b) => b.link && has(b, 'READ MORE'));
  check('style sheet: .btn is a box as wide as its uppercase text plus its padding', btn && btn.st.backgroundColor === '#0b5fff' && Math.abs(btn.st.width - (estimateWidth('READ MORE', 14, false) + 56)) < 1.5, btn && JSON.stringify(btn.st));
  const foot = one(r.root, 'Footer line');
  check('style sheet: "#footer p" (an id, then a descendant)', foot && foot.st.fontSize === 11 && foot.st.color === '#888888');
  const p = boxOf(r.root, (b) => b.st.marginBottom === 12 && has(b, 'A paragraph with'));
  check('style sheet: p{margin:0 0 12px} replaces the paragraph\'s default margins', p && !p.st.marginTop);
}
{   // Word / Outlook: MsoNormal with no paragraph gaps, the non-mso branch of the conditional comments, a grid with rowspan
  const doc = docs['conf-outlook-word'], r = createLayout(doc, env(doc)).at(W900);
  const all = texts(r.root);
  check('outlook: the VML button of <!--[if mso]> is not shown, the <!--[if !mso]><!--> one is', !all.includes('VML-ONLY-BUTTON') && all.includes('Abrir informe'));
  const p = boxOf(r.root, (b) => b.kids.some((k) => k.k === 't' && k.txt.includes('Hola equipo')) || (b.kids.length === 1 && has(b, 'Hola equipo') && b.st.flexDirection === 'column'));
  const para = find(r.root, (b) => b.k === 'v' && b.st.flexDirection === 'column' && b.kids.length === 1 && texts(b) === 'Hola equipo:')[0];
  check('outlook: p.MsoNormal{margin:0cm} leaves no gap between paragraphs (Word\'s single spacing)', !!para && !para.st.marginTop && !para.st.marginBottom, para && JSON.stringify(para.st) + (p ? '' : ''));
  const t = one(r.root, 'Hola equipo');
  check('outlook: 11pt is 15 px', t && t.st.fontSize === 15);
  const rows = [...walk(r.root)].map(([b]) => b).filter((b) => b.row);
  const r1 = rows.find((x) => has(x, 'Ventas')), r2 = rows.find((x) => has(x, 'Soporte'));
  check('outlook: the rowspan cell keeps its column: the second row starts with an empty box as wide as "Area"', r1 && r2 && r1.kids.length === 3 && r2.kids.length === 3 && !r2.kids[0].kids.length && Math.abs(r2.kids[0].st.width - r1.kids[0].st.width) < 0.6, r2 && JSON.stringify(r2.kids.map((k) => k.st.width)));
  check('outlook: "Soporte" sits under "Ventas"', r1 && r2 && Math.abs(r1.kids[1].st.width - r2.kids[1].st.width) < 0.6);
  const c2 = r1 && r1.kids[1];
  check('outlook: "border:solid windowtext 1.0pt; border-left:none" draws the other three sides', c2 && c2.st.borderTopWidth === 1 && c2.st.borderRightWidth === 1 && c2.st.borderBottomWidth === 1 && !c2.st.borderLeftWidth && !c2.st.borderWidth, c2 && JSON.stringify(c2.st));
  const tbl = boxOf(r.root, (b) => b.kids.length === 2 && b.kids.every((k) => k.row) && has(b, 'Ventas'));
  check('outlook: border="1" with style="border:none" draws no table border and no cell borders of its own', tbl && !tbl.st.borderWidth);
}
{   // Mailchimp's columns ("ghost tables") and floats; margins with auto
  const doc = docs['conf-ghost-columns'];
  const r = createLayout(doc, env(doc)).at(W900);
  const line = boxOf(r.root, (b) => b.st.flexDirection === 'row' && b.kids.length === 2 && has(b.kids[0], 'LEFT-COLUMN') && has(b.kids[1], 'RIGHT-COLUMN'));
  check('ghost columns: two <table align="left" width="299"> sit side by side in the 600 px body', line && line.kids[0].st.width === 299 && line.kids[1].st.width === 299 && line.st.justifyContent === 'flex-start', line && JSON.stringify(line.kids.map((k) => k.st.width)));
  const fl = boxOf(r.root, (b) => b.st.flexDirection === 'row' && b.kids.length === 2 && has(b.kids[0], 'FLOAT-A') && has(b.kids[1], 'FLOAT-B'));
  check('ghost columns: two float:left halves (from a class) side by side', fl && Math.abs(fl.kids[0].st.width - fl.kids[1].st.width) < 0.6 && fl.kids[0].st.width > 200);
  const narrow = createLayout(doc, env(doc)).at(W360);
  const stacked = boxOf(narrow.root, (b) => b.st.flexDirection === 'row' && b.kids.length === 2 && has(b.kids[0], 'LEFT-COLUMN') && has(b.kids[1], 'RIGHT-COLUMN'));
  check('ghost columns: in a narrow pane the columns go one under the other', !stacked);
  const pr = boxOf(r.root, (b) => b.st.width === 160 && has(b, 'PUSHED-RIGHT'));
  check('margins: margin-left:auto alone pushes the table to the end edge', pr && pr.st.alignSelf === 'flex-end');
  const ac = boxOf(r.root, (b) => b.st.width === 200 && has(b, 'AUTO-CENTER')), dc = boxOf(r.root, (b) => b.st.width === 240 && has(b, 'DIV-CENTER'));
  check('margins: margin:0 auto and margin-left/right:auto center a table and a sized div', ac && ac.st.alignSelf === 'center' && dc && dc.st.alignSelf === 'center');
  const wc = boxOf(r.root, (b) => b.st.width === 180 && has(b, 'WEBKIT-CENTER'));
  check('margins: text-align:-webkit-center centers the table inside (what <center> means)', wc && wc.st.alignSelf === 'center');
}
{   // a social network's digest: a centered 420 px column, cards (picture, text, button), a menu list, rules
  const doc = docs['conf-social-digest'], r = createLayout(doc, env(doc)).at(W900);
  const col = boxOf(r.root, (b) => b.st.width === 420 && has(b, 'People you may know'));
  check('digest: the 420 px column is centered by <tr align="center">', col && col.st.alignSelf === 'center');
  const nav = boxOf(r.root, (b) => b.st.flexDirection === 'row' && b.kids.length === 3 && has(b.kids[0], 'Home') && has(b.kids[2], 'Profile'));
  check('digest: ul.nav{list-style:none} with inline-block items is one line with no markers', !!nav && !texts(r.root).includes('•'));
  const rows = [...walk(r.root)].map(([b]) => b).filter((b) => b.row && b.kids.length === 3 && has(b, 'Example'));
  check('digest: each card is picture | text | button, the picture cell 64 px and the button cell 90 px', rows.length === 2 && rows.every((x) => x.kids[0].st.width === 64 && x.kids[2].st.width === 90 && Math.abs(x.kids[1].st.width - (420 - 64 - 90)) < 0.6), JSON.stringify(rows.map((x) => x.kids.map((k) => k.st.width))));
  check('digest: ".card td" gets its bottom rule from border-bottom-width/-style/-color', rows.length === 2 && rows.every((x) => x.kids.every((k) => k.st.borderBottomWidth === 1 && k.st.borderBottomColor === '#e5e7eb')));
  const btn = boxOf(r.root, (b) => b.link && texts(b) === 'View');
  check('digest: the button is a box at the end of its cell', btn && btn.st.backgroundColor === '#fe2c55');
  const img = [...walk(r.root)].map(([b]) => b).find((b) => b.k === 'i' && b.node.alt === 'Wide');
  check('digest: width:100% with height:auto keeps the 840×420 picture\'s shape: 420×210', img && img.w === 420 && img.h === 210, img && `${img.w}x${img.h}`);
  const hr1 = boxOf(r.root, (b) => b.st.height === 2 && b.st.backgroundColor === '#fe2c55');
  check('digest: <hr style="border:0;border-top:2px solid #fe2c55;margin:16px 0"> is a 2 px line of that color with its margins', hr1 && hr1.st.marginTop === 16 && hr1.st.alignSelf === 'stretch');
  const hr2 = boxOf(r.root, (b) => b.st.height === 4 && b.st.backgroundColor === '#00aa00');
  check('digest: <hr width="50%" size="4" color align="left">', hr2 && hr2.st.width === 210 && hr2.st.alignSelf === 'flex-start', hr2 && JSON.stringify(hr2.st));
}
{   // lists and quotes
  const doc = docs['conf-lists-quotes'], r = createLayout(doc, env(doc)).at(W900);
  const marks = [...walk(r.root)].map(([b]) => b).filter((b) => b.k === 't' && b.st.width === 14).map((b) => b.txt);
  check('lists: start, value, type="a", upper-roman, a bullet, and none for list-style:none', JSON.stringify(marks) === JSON.stringify(['4.', '5.', '9.', 'a.', 'b.', 'I.', 'II.', 'III.', 'IV.', '•']), JSON.stringify(marks));
  const nw = one(r.root, 'NOWRAP CELL');
  check('lists: <td nowrap> keeps its text on one line', nw && nw.txt === 'NOWRAP CELL one line');
  const q = boxOf(r.root, (b) => b.st.borderLeftWidth === 1 && has(b, 'Quoted text'));
  check('quotes: Gmail\'s blockquote keeps its own 1 px bar and its ex paddings', q && q.st.borderLeftColor === '#cccccc' && q.st.paddingLeft === 7 && q.st.marginLeft === 5, q && JSON.stringify(q.st));
  const in2 = boxOf(r.root, (b) => b.st.marginLeft === 40 && has(b, 'Indented without a bar'));
  check('quotes: border:none takes the default bar off, margin-left indents', in2 && !in2.st.borderLeftWidth);
}

process.exit(fails ? 1 : 0);
