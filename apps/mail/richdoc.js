// richdoc.js — the document of Mail's rich text editor (Mail roadmap stage 2; server/tests/mail_richdoc_test.mjs): text
// with formatting and no visible marks. The editor (RichEditor.jsx) only draws and edits it; this file is pure.
//
// A document is { text, sty, table, paras }:
//   text   the characters (UTF-16; a line break separates paragraphs; an inline picture is U+FFFC)
//   sty    one style index per UTF-16 unit, into table
//   table  the styles, interned and append-only (a copy of a document shares it):
//            b bold, i italic, u underline, s strike, c color '#rrggbb', h highlight '#rrggbb', f font ('sans' | 'brand' |
//            'mono'), z size ('small' | 'normal' | 'large' | 'huge', or a number of points from 8 to 72), sub / sup
//            (one or the other), a link (http, https or mailto), img a picture's key and alt its description,
//            sig the character belongs to the signature (so changing account or signature swaps exactly it)
//   paras  one object per paragraph: l list ('ul' | 'ol'), d indent level (0–4), q quote, hd heading (1–3), al alignment
//          ('start' | 'center' | 'end' | 'justify'), ls line spacing (1.15 | 1.5 | 2), dir direction ('ltr' | 'rtl')
//
// A table has no object of its own: each of its cells is one paragraph, in row order, that carries
//   tb the table's number in the document, tr and tc its row and column, tn the number of columns, th (first row only)
//      a header row
// so a cell holds one paragraph of text, the cells of a table are consecutive paragraphs, and every function here keeps
// that grid whole: docEdit never merges or splits a cell (a line break typed in a cell is a space; a deletion that
// crosses cells empties them), and fixTables takes the table marks off anything that is not a complete grid. At most
// TABLE_COLS columns and TABLE_ROWS rows.
//
// What goes out: docToHtml (our own HTML from the document: nothing typed passes through as HTML) and docToText (the
// text/plain alternative). docSerialize / docParse keep a document in drafts, templates, signatures and the outbox, and
// docParse validates every field (a file can be edited by hand). docToMarkdown / docFromMarkdown switch between the
// Rich and Markdown modes.
import { richStyles, B as MB, I as MI, S as MS, C as MC, M as MM, L as ML, H as MH, Q as MQ } from './richmodel.js';

export const OBJ = '￼';
export const FONTS = ['sans', 'brand', 'mono'];
export const SIZES = ['small', 'normal', 'large', 'huge'];
export const SIZE_PX = { small: 12, normal: 14, large: 18, huge: 24 };
export const HEADING_PX = { 1: 22, 2: 18, 3: 16 };
export const ALIGNS = ['start', 'center', 'end', 'justify'];
export const LINE_SPACINGS = [1, 1.15, 1.5, 2];
export const SIZE_STEPS = [8, 9, 10, 11, 12, 14, 16, 18, 20, 24, 28, 36, 48, 72];
export const SIZE_PT = { small: 9, normal: 10.5, large: 13.5, huge: 18 };
export const TABLE_COLS = 20, TABLE_ROWS = 200;
export const TEXT_MAX = 500000;
const STYLE_KEYS = ['b', 'i', 'u', 's', 'c', 'h', 'f', 'z', 'sub', 'sup', 'a', 'img', 'alt', 'sig'];
// the character formats the format painter carries (not a link, a picture or the signature mark)
export const PAINT_KEYS = ['b', 'i', 'u', 's', 'c', 'h', 'f', 'z', 'sub', 'sup'];
// a size (a name or a number of points) in the editor's pixels and in points
export const sizePx = (z) => (typeof z === 'number' ? Math.round((z * 4 / 3) * 10) / 10 : SIZE_PX[z] || 14);
export const sizePt = (z) => (typeof z === 'number' ? z : SIZE_PT[z] || SIZE_PT.normal);
// the next size up (by > 0) or down among SIZE_STEPS, from any size
export function sizeStep(z, by) {
  const cur = sizePt(z);
  if (by > 0) return SIZE_STEPS.find((x) => x > cur) || SIZE_STEPS[SIZE_STEPS.length - 1];
  return [...SIZE_STEPS].reverse().find((x) => x < cur) || SIZE_STEPS[0];
}
const COLOR = /^#[0-9a-f]{6}$/;
const IMG_KEY = /^[A-Za-z0-9._:-]{1,80}$/;

export const safeHref = (u) => {
  const s = String(u || '').trim();
  if (s.length > 2000 || /[\s<>"]/.test(s)) return '';
  if (/^(https?:\/\/[^/]|mailto:[^@\s]+@)/i.test(s)) return s;
  return '';
};
// a link the person typed: "lordos.org" → https://lordos.org, "ana@x.com" → mailto:
export function normalizeHref(u) {
  const s = String(u || '').trim();
  if (!s) return '';
  if (/^[^@\s/:]+@[^@\s/]+\.[^@\s/]+$/.test(s)) return safeHref(`mailto:${s}`);
  if (/^[a-z][a-z0-9+.-]*:/i.test(s)) return safeHref(s);
  return safeHref(`https://${s}`);
}

// ---- styles ----

function cleanStyle(o) {
  const s = {};
  if (!o || typeof o !== 'object') return s;
  for (const k of ['b', 'i', 'u', 's', 'sig']) if (o[k] === true) s[k] = true;
  for (const k of ['c', 'h']) if (typeof o[k] === 'string' && COLOR.test(o[k].toLowerCase())) s[k] = o[k].toLowerCase();
  if (FONTS.includes(o.f) && o.f !== 'sans') s.f = o.f;
  if (SIZES.includes(o.z) && o.z !== 'normal') s.z = o.z;
  else if (typeof o.z === 'number' && Number.isFinite(o.z) && o.z >= 8 && o.z <= 72) s.z = Math.round(o.z * 2) / 2;
  if (o.sub === true) s.sub = true;
  else if (o.sup === true) s.sup = true;
  if (typeof o.a === 'string' && safeHref(o.a)) s.a = safeHref(o.a);
  if (typeof o.img === 'string' && IMG_KEY.test(o.img)) {
    s.img = o.img;
    // eslint-disable-next-line no-control-regex
    if (typeof o.alt === 'string' && o.alt.trim()) s.alt = o.alt.replace(/[\u0000-\u001f\u007f]/g, ' ').trim().slice(0, 200);
  }
  return s;
}
const styleKey = (s) => STYLE_KEYS.filter((k) => s[k] !== undefined).map((k) => `${k}=${s[k]}`).join('|');

function cleanPara(o) {
  const p = {};
  if (!o || typeof o !== 'object') return p;
  if (o.l === 'ul' || o.l === 'ol') p.l = o.l;
  if (Number.isInteger(o.d) && o.d > 0) p.d = Math.min(4, o.d);
  if (o.q === true) p.q = true;
  if ([1, 2, 3].includes(o.hd)) p.hd = o.hd;
  if (ALIGNS.includes(o.al) && o.al !== 'start') p.al = o.al;
  if (LINE_SPACINGS.includes(o.ls) && o.ls !== 1) p.ls = o.ls;
  if (o.dir === 'ltr' || o.dir === 'rtl') p.dir = o.dir;
  if (Number.isInteger(o.tb) && o.tb > 0 && Number.isInteger(o.tn) && o.tn >= 1 && o.tn <= TABLE_COLS
    && Number.isInteger(o.tc) && o.tc >= 0 && o.tc < o.tn && Number.isInteger(o.tr) && o.tr >= 0 && o.tr < TABLE_ROWS) {
    p.tb = o.tb; p.tr = o.tr; p.tc = o.tc; p.tn = o.tn;
    if (o.th === true) p.th = true;
    delete p.l; delete p.d; delete p.q; delete p.hd;          // a cell is plain text: no list, indent, quote or heading
  }
  return p;
}
const PARA_KEYS = ['l', 'd', 'q', 'hd', 'al', 'ls', 'dir', 'tb', 'tr', 'tc', 'tn', 'th'];
const paraKey = (p) => PARA_KEYS.filter((k) => p[k] !== undefined).map((k) => `${k}=${p[k]}`).join('|');
const plainPara = (p) => { const o = { ...p }; delete o.tb; delete o.tr; delete o.tc; delete o.tn; delete o.th; return o; };

// ---- tables ----

// The paragraphs with every table a whole grid: a run of consecutive cells of one table whose columns go 0…tn-1 over
// and over keeps its marks (rows renumbered from 0, tables renumbered from 1, the header mark on the first row only when
// its first cell has it); any other cell becomes a plain paragraph. { paras, lost }: lost counts the cells that did.
export function fixTables(paras) {
  const out = paras.map((p) => p || {});
  let id = 0, lost = 0;
  for (let i = 0; i < out.length;) {
    if (!out[i].tb) { i++; continue; }
    let j = i + 1;
    while (j < out.length && out[j].tb === out[i].tb) j++;
    const tn = out[i].tn, n = j - i;
    let ok = Number.isInteger(tn) && tn >= 1 && tn <= TABLE_COLS && n % tn === 0 && n / tn <= TABLE_ROWS;
    for (let k = i; ok && k < j; k++) if (out[k].tn !== tn || out[k].tc !== (k - i) % tn) ok = false;
    if (ok) {
      id += 1;
      const head = out[i].th === true;
      for (let k = i; k < j; k++) {
        const r = Math.floor((k - i) / tn);
        const p = { ...plainPara(out[k]), tb: id, tr: r, tc: (k - i) % tn, tn };
        delete p.l; delete p.d; delete p.q; delete p.hd;
        if (head && r === 0) p.th = true;
        out[k] = p;
      }
    } else { for (let k = i; k < j; k++) out[k] = plainPara(out[k]); lost += n; }
    i = j;
  }
  return { paras: out, lost };
}
// the tables of a document: [{ id, first (its first cell's paragraph), rows, cols, header }]
export function tablesOf(doc) {
  const out = [];
  for (let i = 0; i < doc.paras.length;) {
    const p = doc.paras[i];
    if (!p || !p.tb) { i++; continue; }
    let j = i + 1;
    while (j < doc.paras.length && doc.paras[j].tb === p.tb) j++;
    out.push({ id: p.tb, first: i, rows: (j - i) / p.tn, cols: p.tn, header: p.th === true });
    i = j;
  }
  return out;
}

function newTable() {
  const table = [{}];
  table.index = new Map([['', 0]]);
  return table;
}
// the index of a style in the document's table (added when new)
export function intern(doc, style) {
  const s = cleanStyle(style);
  const k = styleKey(s);
  const t = doc.table;
  if (!t.index) t.index = new Map(t.map((x, i) => [styleKey(x), i]));
  let i = t.index.get(k);
  if (i === undefined) { i = t.length; t.push(Object.freeze(s)); t.index.set(k, i); }
  return i;
}

export function emptyDoc() { return { text: '', sty: [], table: newTable(), paras: [{}] }; }

// a document as its paragraphs [{ t, s, p }] and back (the table marks made whole again)
function explode(doc) {
  return paraRanges(doc.text).map(([a, b], i) => ({ t: doc.text.slice(a, b), s: doc.sty.slice(a, b), p: doc.paras[i] || {} }));
}
function implode(doc, arr) {
  if (!arr.length) arr = [{ t: '', s: [], p: {} }];
  let text = '';
  const sty = [];
  arr.forEach((x, i) => { if (i) { text += '\n'; sty.push(0); } text += x.t; for (const k of x.s) sty.push(k); });
  return { text, sty, table: doc.table, paras: fixTables(arr.map((x) => x.p)).paras };
}
// where paragraph li starts
export function paraStart(doc, li) {
  let off = 0;
  for (let i = 0; i < li; i++) { const n = doc.text.indexOf('\n', off); if (n < 0) return doc.text.length; off = n + 1; }
  return off;
}

const countNl = (s, a = 0, b = s.length) => { let n = 0; for (let i = a; i < b; i++) if (s.charCodeAt(i) === 10) n++; return n; };
export const lineOf = (doc, off) => countNl(doc.text, 0, Math.max(0, Math.min(off, doc.text.length)));
// [[start, end]] of every paragraph (end excludes the line break)
export function paraRanges(text) {
  const out = [];
  let s = 0;
  for (let i = 0; i <= text.length; i++) if (i === text.length || text.charCodeAt(i) === 10) { out.push([s, i]); s = i + 1; }
  return out;
}
export const styleOf = (doc, off) => doc.table[doc.sty[off]] || {};

// ---- editing ----

// The text [a, b) replaced by ins, whose characters get style sid. A line break inside ins starts a paragraph like the
// one it splits (a list goes on, a heading doesn't); the paragraphs between a and b are merged into the first.
export function docEdit(doc, a, b, ins, sid = 0) {
  a = Math.max(0, Math.min(a, doc.text.length));
  b = Math.max(a, Math.min(b, doc.text.length));
  ins = String(ins || '').replace(/\r\n?/g, '\n');
  const la = countNl(doc.text, 0, a), lb = la + countNl(doc.text, a, b);
  const pa = doc.paras[la] || {}, pb = doc.paras[lb] || {};
  // a table's grid stays whole: inside a cell a line break is a space; a range that starts or ends in a cell and
  // crosses paragraphs empties what it covers, paragraph by paragraph, instead of merging them
  if (pa.tb) ins = ins.replace(/\n/g, ' ');
  if (la !== lb && (pa.tb || pb.tb)) {
    if (doc.text.length - (b - a) + ins.length > TEXT_MAX) return doc;
    let d = doc;
    const lines = paraRanges(doc.text);
    for (let i = lb; i >= la; i--) {
      const x = Math.max(a, lines[i][0]), y = Math.min(b, lines[i][1]);
      if (y > x) d = docEdit(d, x, y, '', sid);
    }
    return ins ? docEdit(d, a, a, ins, sid) : d;
  }
  const text = doc.text.slice(0, a) + ins + doc.text.slice(b);
  if (text.length > TEXT_MAX) return doc;
  const fill = new Array(ins.length).fill(sid);
  const sty = doc.sty.slice(0, a).concat(fill, doc.sty.slice(b));
  const k = countNl(ins);
  const base = doc.paras[la] || {};
  const cont = plainPara(base);
  delete cont.hd;
  const added = [];
  for (let i = 0; i < k; i++) added.push({ ...cont });
  const paras = doc.paras.slice(0, la + 1).concat(added, doc.paras.slice(lb + 1));
  return { text, sty, table: doc.table, paras };
}

// The style to type with at off: the character before it (or after it at a paragraph's start), without a link, a picture
// or the signature mark (typing after a link doesn't make the link longer).
export function typingStyle(doc, off) {
  let s = {};
  if (off > 0 && doc.text[off - 1] !== '\n') s = styleOf(doc, off - 1);
  else if (off < doc.text.length && doc.text[off] !== '\n') s = styleOf(doc, off);
  const o = { ...s };
  delete o.a; delete o.img; delete o.alt; delete o.sig;
  return o;
}

// patch: { b: true } sets, { b: false } or { c: null } clears; applied to every character of [a, b)
export function docFormat(doc, a, b, patch) {
  if (b <= a) return doc;
  const sty = doc.sty.slice();
  const memo = new Map();
  for (let i = a; i < b && i < sty.length; i++) {
    if (doc.text.charCodeAt(i) === 10) continue;
    const old = sty[i];
    let nw = memo.get(old);
    if (nw === undefined) {
      const s = { ...doc.table[old] };
      for (const [k, v] of Object.entries(patch)) { if (v === false || v === null || v === undefined) delete s[k]; else s[k] = v; }
      if (patch.sub === true) delete s.sup;
      if (patch.sup === true) delete s.sub;
      nw = intern(doc, s);
      memo.set(old, nw);
    }
    sty[i] = nw;
  }
  return { ...doc, sty };
}

// does every character of [a, b) have style key k (with value v, when given)? Line breaks don't count.
export function rangeHas(doc, a, b, k, v) {
  let any = false;
  for (let i = a; i < b; i++) {
    if (doc.text.charCodeAt(i) === 10) continue;
    any = true;
    const x = styleOf(doc, i)[k];
    if (v === undefined ? !x : x !== v) return false;
  }
  return any;
}
// the value of k shared by [a, b) (or at the caret's typing style), or undefined
export function rangeValue(doc, a, b, k) {
  if (b <= a) return typingStyle(doc, a)[k];
  let v;
  let first = true;
  for (let i = a; i < b; i++) {
    if (doc.text.charCodeAt(i) === 10) continue;
    const x = styleOf(doc, i)[k];
    if (first) { v = x; first = false; } else if (x !== v) return undefined;
  }
  return v;
}

// fn(para, index) → the new paragraph, for every paragraph [a, b] touches
export function docPara(doc, a, b, fn) {
  const la = lineOf(doc, a), lb = lineOf(doc, Math.max(a, b));
  const paras = doc.paras.slice();
  for (let i = la; i <= lb && i < paras.length; i++) paras[i] = cleanPara(fn({ ...paras[i] }, i - la));
  return { ...doc, paras };
}
export const toggleList = (doc, a, b, kind) => {
  const all = doc.paras.slice(lineOf(doc, a), lineOf(doc, b) + 1).every((p) => p.l === kind);
  return docPara(doc, a, b, (p) => { if (all) delete p.l; else { p.l = kind; delete p.hd; } return p; });
};
export const toggleQuote = (doc, a, b) => {
  const all = doc.paras.slice(lineOf(doc, a), lineOf(doc, b) + 1).every((p) => p.q);
  return docPara(doc, a, b, (p) => { if (all) delete p.q; else p.q = true; return p; });
};
export const indent = (doc, a, b, by) => docPara(doc, a, b, (p) => { const d = Math.max(0, Math.min(4, (p.d || 0) + by)); if (d) p.d = d; else delete p.d; return p; });

// a piece of a document, to copy inside the editor or keep a signature or template
export function docSlice(doc, a, b) {
  const text = doc.text.slice(a, b);
  const piece = emptyDoc();
  piece.text = text;
  piece.sty = doc.sty.slice(a, b).map((i) => intern(piece, doc.table[i]));
  const la = lineOf(doc, a);
  piece.paras = fixTables(doc.paras.slice(la, la + countNl(text) + 1).map((p) => ({ ...p }))).paras;
  return piece;
}
// [a, b) grown to whole rows when it covers more than one cell of one table (what Copy takes: a piece that is a table)
export function tableRowsRange(doc, a, b) {
  const la = lineOf(doc, a), lb = lineOf(doc, Math.max(a, b));
  const pa = doc.paras[la] || {}, pb = doc.paras[lb] || {};
  if (la === lb || !pa.tb || pa.tb !== pb.tb) return [a, b];
  const s = paraStart(doc, la - pa.tc);
  const last = lb + (pb.tn - 1 - pb.tc);
  const e0 = paraStart(doc, last);
  const nl = doc.text.indexOf('\n', e0);
  return [s, nl < 0 ? doc.text.length : nl];
}

// piece inserted in place of [a, b): its formatting kept; its paragraphs after the first keep theirs
export function docInsert(doc, a, b, piece, extra = null) { return docInsertCaret(doc, a, b, piece, extra).doc; }
// the same, with where the caret goes after it: { doc, caret }. A piece with a table goes in as paragraphs of its own
// (a table never shares a line with text); into a cell it goes in as its plain text; a table past the limits is refused.
export function docInsertCaret(doc, a, b, piece, extra = null) {
  if (piece.paras.some((p) => p && p.tb)) {
    const fixed = fixTables(piece.paras);
    if (fixed.lost) return { doc, caret: b };
    const la0 = lineOf(doc, a), lb0 = lineOf(doc, Math.max(a, b));
    if ((doc.paras[la0] || {}).tb || (doc.paras[lb0] || {}).tb) {
      const flat = piece.text.replace(/\n/g, ' ');
      const d0 = docEdit(doc, a, b, flat, intern(doc, typingStyle(doc, a)));
      return { doc: d0, caret: d0 === doc ? b : a + flat.length };
    }
    if (doc.text.length - (b - a) + piece.text.length + 2 > TEXT_MAX) return { doc, caret: b };
    const d0 = docEdit(doc, a, b, '', 0);
    const arr = explode(d0);
    const li = lineOf(d0, a), k = a - paraStart(d0, li);
    const cur = arr[li];
    const before = { t: cur.t.slice(0, k), s: cur.s.slice(0, k), p: cur.p };
    const afterP = plainPara(cur.p);
    delete afterP.hd;
    const after = { t: cur.t.slice(k), s: cur.s.slice(k), p: before.t ? afterP : cur.p };
    const base = tablesOf(d0).reduce((m, t) => Math.max(m, t.id), 0);
    const memo = new Map();
    const mid = explode({ ...piece, paras: fixed.paras }).map((x) => ({
      t: x.t,
      s: x.s.map((src) => { let v = memo.get(src); if (v === undefined) { v = intern(d0, extra ? { ...piece.table[src], ...extra } : piece.table[src]); memo.set(src, v); } return v; }),
      p: x.p.tb ? { ...x.p, tb: x.p.tb + base } : { ...x.p },
    }));
    const head = before.t ? [before] : [];
    const out = implode(d0, [...arr.slice(0, li), ...head, ...mid, after, ...arr.slice(li + 1)]);
    return { doc: out, caret: paraStart(out, li + head.length + mid.length) };
  }
  return { doc: docInsertPlain(doc, a, b, piece, extra), caret: a + piece.text.length };
}
function docInsertPlain(doc, a, b, piece, extra) {
  let d = docEdit(doc, a, b, piece.text, 0);
  if (d === doc && piece.text) return doc;
  const cell = !!((doc.paras[lineOf(doc, a)] || {}).tb || (doc.paras[lineOf(doc, Math.max(a, b))] || {}).tb);
  const sty = d.sty.slice();
  const memo = new Map();
  for (let i = 0; i < piece.text.length; i++) {
    const src = piece.sty[i] || 0;
    let k = memo.get(src);
    if (k === undefined) { k = intern(d, extra ? { ...piece.table[src], ...extra } : piece.table[src]); memo.set(src, k); }
    sty[a + i] = k;
  }
  if (cell) return { ...d, sty };                 // in a cell the piece's line breaks became spaces: no paragraph to set
  const la = lineOf(doc, a);
  const paras = d.paras.slice();
  for (let i = 1; i < piece.paras.length; i++) paras[la + i] = { ...piece.paras[i] };
  // into an empty paragraph, the piece's first paragraph keeps its own kind (a list, a quote)
  const ls = a ? doc.text.lastIndexOf('\n', a - 1) + 1 : 0;
  if (ls === a && (a === doc.text.length || doc.text[a] === '\n') && piece.paras[0]) paras[la] = { ...piece.paras[0] };
  d = { ...d, sty, paras };
  return d;
}

// ---- a table's own edits ----

// the table the offset is in: { id, first, rows, cols, header, r, c } or null
export function tableAt(doc, off) {
  const li = lineOf(doc, off);
  const p = doc.paras[li];
  if (!p || !p.tb) return null;
  const first = li - p.tr * p.tn - p.tc;
  let n = 0;
  while (first + n < doc.paras.length && doc.paras[first + n].tb === p.tb) n++;
  return { id: p.tb, first, rows: n / p.tn, cols: p.tn, header: doc.paras[first].th === true, r: p.tr, c: p.tc };
}
// the offsets [start, end] of the text of cell (r, c) of table t
export function cellRange(doc, t, r, c) {
  const s = paraStart(doc, t.first + r * t.cols + c);
  const e = doc.text.indexOf('\n', s);
  return [s, e < 0 ? doc.text.length : e];
}
// A new table of rows × cols empty cells at off, on paragraphs of its own, with a plain paragraph after it.
// { doc, caret } (the caret in the first cell), or null: inside a table, or past the limits.
export function docInsertTable(doc, off, rows, cols, { header = false } = {}) {
  if (!Number.isInteger(rows) || !Number.isInteger(cols) || rows < 1 || cols < 1 || rows > TABLE_ROWS || cols > TABLE_COLS) return null;
  if (tableAt(doc, off) || doc.text.length + rows * cols + 2 > TEXT_MAX) return null;
  const arr = explode(doc);
  const li = lineOf(doc, off), k = off - paraStart(doc, li);
  const cur = arr[li];
  const before = { t: cur.t.slice(0, k), s: cur.s.slice(0, k), p: cur.p };
  const afterP = { ...cur.p };
  delete afterP.hd;
  const after = { t: cur.t.slice(k), s: cur.s.slice(k), p: before.t ? afterP : cur.p };
  const id = tablesOf(doc).reduce((m, t) => Math.max(m, t.id), 0) + 1;
  const cells = [];
  for (let r = 0; r < rows; r++) for (let c = 0; c < cols; c++) cells.push({ t: '', s: [], p: { tb: id, tr: r, tc: c, tn: cols, ...(header && r === 0 ? { th: true } : {}) } });
  const head = before.t ? [before] : [];
  const out = implode(doc, [...arr.slice(0, li), ...head, ...cells, after, ...arr.slice(li + 1)]);
  return { doc: out, caret: paraStart(out, li + head.length) };
}
export const TABLE_OPS = ['rowAbove', 'rowBelow', 'colLeft', 'colRight', 'delRow', 'delCol', 'delTable', 'header'];
// One edit of the table at off. { doc, caret }, or null (not in a table, an unknown op, or past the limits).
export function docTableOp(doc, off, op) {
  const t = tableAt(doc, off);
  if (!t || !TABLE_OPS.includes(op)) return null;
  const arr = explode(doc);
  let grid = [];
  for (let r = 0; r < t.rows; r++) grid.push(arr.slice(t.first + r * t.cols, t.first + (r + 1) * t.cols));
  const blank = () => ({ t: '', s: [], p: { tb: t.id } });
  let { r, c } = t;
  let header = t.header;
  if (op === 'rowAbove' || op === 'rowBelow') {
    if (t.rows >= TABLE_ROWS) return null;
    const at = op === 'rowAbove' ? r : r + 1;
    grid.splice(at, 0, Array.from({ length: t.cols }, blank));
    r = at;
  } else if (op === 'colLeft' || op === 'colRight') {
    if (t.cols >= TABLE_COLS) return null;
    const at = op === 'colLeft' ? c : c + 1;
    grid.forEach((row) => row.splice(at, 0, blank()));
    c = at;
  } else if (op === 'delRow') {
    grid.splice(r, 1);
    r = Math.min(r, grid.length - 1);
  } else if (op === 'delCol') {
    grid.forEach((row) => row.splice(c, 1));
    if (!grid[0].length) grid = [];
    c = Math.min(c, t.cols - 2);
  } else if (op === 'delTable') grid = [];
  else if (op === 'header') header = !header;
  const cols = grid.length ? grid[0].length : 0;
  const cells = [];
  grid.forEach((row, ri) => row.forEach((x, ci) => {
    const p = { ...plainPara(x.p), tb: t.id, tr: ri, tc: ci, tn: cols };
    if (header && ri === 0) p.th = true;
    cells.push({ t: x.t, s: x.s, p });
  }));
  const rest = arr.slice(t.first + t.rows * t.cols);
  // a document never ends in (or is only) what was a table: a plain paragraph stays where it was
  const tail = !cells.length && !rest.length && !t.first ? [{ t: '', s: [], p: {} }] : [];
  const out = implode(doc, [...arr.slice(0, t.first), ...cells, ...tail, ...rest]);
  const caret = cells.length ? paraStart(out, t.first + r * cols + c) : Math.min(paraStart(out, t.first), out.text.length);
  return { doc: out, caret };
}

// ---- the signature inside a message ----

// [a, b) of the characters marked as signature, or null
export function sigRange(doc) {
  let a = -1, b = -1;
  for (let i = 0; i < doc.text.length; i++) if (styleOf(doc, i).sig) { if (a < 0) a = i; b = i + 1; }
  return a < 0 ? null : [a, b];
}
// The signature sig (a document, or null to take it away) put into doc: in place of the one there, or for a new message
// after two empty lines, and for a reply above or below the quoted text (place 'above' | 'below'). The signature's
// characters are marked so the next change swaps exactly them.
export function applySignature(doc, sig, { place = 'above' } = {}) {
  const old = sigRange(doc);
  let d = doc;
  let at;
  if (old) {
    // the empty line kept before it goes with it
    let a = old[0];
    if (a >= 1 && d.text[a - 1] === '\n') a -= 1;
    d = docEdit(d, a, old[1], '', 0);
    at = a;
  } else {
    const q = d.paras.findIndex((p) => p.q);
    if (q >= 0 && place === 'above') {
      // before the quote's header line ("On … wrote:") when there is one, else before the quote
      const lines = paraRanges(d.text);
      let li = q;
      if (li > 0 && !d.paras[li - 1].q && lines[li - 1][1] > lines[li - 1][0]) li -= 1;
      at = Math.max(0, lines[li][0] - 1);
      // stay after the person's own text: an empty line at least
      while (at > 0 && d.text[at - 1] === '\n' && d.text[at - 2] === '\n') at -= 1;
    } else at = d.text.length;
  }
  if (!sig || !sig.text) return d;
  const lead = at > 0 && d.text[at - 1] !== '\n' ? '\n\n' : at > 0 ? '\n' : '\n\n';
  d = docEdit(d, at, at, lead, 0);
  at += lead.length;
  // a fresh line for the signature, so its paragraphs don't take the list or quote of the line it lands on
  const li = lineOf(d, at);
  const paras = d.paras.slice();
  paras[li] = {};
  d = { ...d, paras };
  d = docInsert(d, at, at, sig, { sig: true });
  // an empty line between the signature and the quote's header that follows it
  const e = at + sig.text.length;
  if (d.text[e] === '\n' && e + 1 < d.text.length && d.text[e + 1] !== '\n') d = docEdit(d, e, e, '\n', 0);
  return d;
}

// ---- plain text, markdown ----

// Plain text into a document; with quote, every line is a quoted paragraph (a reply's original).
export function docFromText(text, { quote = false, style = null } = {}) {
  let d = emptyDoc();
  const s = String(text || '').replace(/\r\n?/g, '\n').slice(0, TEXT_MAX);
  d = docEdit(d, 0, 0, s, style ? intern(d, style) : 0);
  if (quote) d = { ...d, paras: d.paras.map(() => ({ q: true })) };
  return d;
}

// Markdown (Mail's markdown mode, and the signatures and drafts of older versions) into a document: bold, italic,
// strike, code, links, headings, quotes and lists; the marks themselves are dropped.
export function docFromMarkdown(md) {
  const src = String(md || '').replace(/\r\n?/g, '\n').slice(0, TEXT_MAX);
  const f = richStyles(src);
  const hrefAt = new Map();
  for (const m of src.matchAll(/\[([^\]\n]+)\]\(([^)\s]+)\)/g)) {
    const t0 = m.index + 1;
    for (let i = t0; i < t0 + m[1].length; i++) hrefAt.set(i, m[2]);
  }
  let d = emptyDoc();
  const lines = src.split('\n');
  let off = 0;
  const paras = [];
  let text = '';
  const sty = [];
  lines.forEach((ln, li) => {
    const p = {};
    let skip = 0;
    const list = /^(\s*)([-*+]|\d+[.)])\s+/.exec(ln);
    if (list && !(f[off] & MC)) {
      p.l = /\d/.test(list[2]) ? 'ol' : 'ul';
      const lvl = Math.floor(list[1].replace(/\t/g, '  ').length / 2);
      if (lvl) p.d = Math.min(4, lvl);
      skip = list[0].length;
    }
    if (f[off] & MQ) p.q = true;
    const h = /^(#{1,3})\s+/.exec(ln);
    if (h && (f[off] & MH)) p.hd = h[1].length;
    paras.push(p);
    for (let i = skip; i < ln.length; i++) {
      const fl = f[off + i];
      if (fl & MM) continue;
      const s = {};
      if (fl & (MB | MH)) s.b = true;
      if (fl & MI) s.i = true;
      if (fl & MS) s.s = true;
      if (fl & MC) s.f = 'mono';
      if (fl & ML && hrefAt.has(off + i)) s.a = hrefAt.get(off + i);
      text += ln[i];
      sty.push(intern(d, s));
    }
    if (li < lines.length - 1) { text += '\n'; sty.push(0); }
    off += ln.length + 1;
  });
  // the fence lines of a code block are marks: their empty paragraphs go
  d = { ...d, text, sty, paras: paras.length ? paras : [{}] };
  return mdTables(d);
}
// Pipe tables ("| a | b |" lines, the second one a rule of dashes) become tables.
function mdTables(d) {
  const arr = explode(d);
  const isRow = (x) => x && !x.p.l && !x.p.q && !x.p.hd && /^\|.*\|\s*$/.test(x.t);
  const isRule = (x) => isRow(x) && /^\|(\s*:?-{2,}:?\s*\|)+\s*$/.test(x.t);
  const out = [];
  let id = 0, any = false;
  for (let i = 0; i < arr.length; i++) {
    if (!(isRow(arr[i]) && isRule(arr[i + 1]))) { out.push(arr[i]); continue; }
    let j = i + 2;
    while (isRow(arr[j]) && !isRule(arr[j])) j++;
    const split = (x) => {
      const cells = [];
      const end = x.t.replace(/\s+$/, '').length;
      let a = 1;
      for (let k = 1; k < end; k++) if (x.t[k] === '|') { cells.push([a, k]); a = k + 1; }
      return cells.map(([s0, e0]) => { let s = s0, e = e0; while (s < e && x.t[s] === ' ') s++; while (e > s && x.t[e - 1] === ' ') e--; return { t: x.t.slice(s, e), s: x.s.slice(s, e) }; });
    };
    const rowsIn = [arr[i], ...arr.slice(i + 2, j)].map(split);
    const cols = rowsIn[0].length;
    if (cols < 1 || cols > TABLE_COLS || rowsIn.length > TABLE_ROWS || rowsIn.some((r) => r.length !== cols)) { out.push(arr[i]); continue; }
    id += 1;
    any = true;
    rowsIn.forEach((r, ri) => r.forEach((c, ci) => out.push({ t: c.t, s: c.s, p: { tb: id, tr: ri, tc: ci, tn: cols, ...(ri === 0 ? { th: true } : {}) } })));
    i = j - 1;
  }
  return any ? implode(d, out) : d;
}

const mdEsc = (s) => s.replace(/([\\*_~`[\]])/g, '\\$1');
// A document as markdown (Rich → Markdown mode)
export function docToMarkdown(doc) {
  const out = [];
  const num = [];
  let row = '';
  paraRanges(doc.text).forEach(([a, b], li) => {
    const p = doc.paras[li] || {};
    let line = '';
    for (let i = a; i < b;) {
      const s = styleOf(doc, i);
      let j = i + 1;
      while (j < b && doc.sty[j] === doc.sty[i]) j++;
      let t = doc.text.slice(i, j);
      if (s.img) t = '';
      else if (s.f === 'mono') t = `\`${t.replace(/`/g, "'")}\``;
      else t = mdEsc(t);
      if (t && s.b && !p.hd) t = `**${t}**`;
      if (t && s.i) t = `*${t}*`;
      if (t && s.s) t = `~~${t}~~`;
      if (t && s.a) t = `[${t}](${s.a})`;
      line += t;
      i = j;
    }
    if (p.tb) {
      // a pipe table: one line per row, the rule after the first
      const cell = line.replace(/\|/g, '¦');
      row = `${p.tc ? row : '|'} ${cell} |`;
      if (p.tc === p.tn - 1) { out.push(row); if (p.tr === 0) out.push(`|${' --- |'.repeat(p.tn)}`); }
      num.length = 0;
      return;
    }
    const pad = '  '.repeat(p.d || 0);
    if (p.l === 'ol') { const lvl = p.d || 0; num[lvl] = (num[lvl] || 0) + 1; num.length = lvl + 1; line = `${pad}${num[lvl]}. ${line}`; } else num.length = 0;
    if (p.l === 'ul') line = `${pad}- ${line}`;
    if (p.hd) line = `${'#'.repeat(p.hd)} ${line}`;
    if (p.q) line = `> ${line}`;
    out.push(line);
  });
  return out.join('\n');
}

// ---- what is sent ----

// The text/plain alternative: lists with "•" and numbers, quotes with ">", a link as "text <address>", a picture as
// its name in brackets.
export function docToText(doc, { imgName = null } = {}) {
  const out = [];
  const num = [];
  let grid = [];
  paraRanges(doc.text).forEach(([a, b], li) => {
    const p = doc.paras[li] || {};
    let line = '';
    for (let i = a; i < b;) {
      const s = styleOf(doc, i);
      let j = i + 1;
      while (j < b && doc.sty[j] === doc.sty[i]) j++;
      let t = doc.text.slice(i, j);
      if (s.img) t = t.split('').map(() => `[${s.alt || (imgName && imgName(s.img)) || 'image'}]`).join('');
      else if (s.a && !s.a.startsWith('mailto:') && t.trim() !== s.a) t = `${t} <${s.a}>`;
      line += t;
      i = j;
    }
    if (p.tb) {
      // a table: its rows with the columns lined up (a column at most 40 wide), a rule under a header row
      if (p.tr === 0 && p.tc === 0) grid = [];
      if (p.tc === 0) grid.push([]);
      grid[grid.length - 1].push(line);
      const lastCell = p.tc === p.tn - 1 && !((doc.paras[li + 1] || {}).tb === p.tb);
      if (lastCell) {
        const w = [];
        for (let c = 0; c < p.tn; c++) w.push(Math.min(40, Math.max(1, ...grid.map((r) => [...r[c]].length))));
        grid.forEach((r, ri) => {
          out.push(r.map((x, c) => (c < p.tn - 1 ? x + ' '.repeat(Math.max(0, w[c] - [...x].length)) : x)).join(' | ').trimEnd());
          if (ri === 0 && (doc.paras[li - (grid.length * p.tn - 1)] || {}).th) out.push(w.map((n) => '-'.repeat(n)).join('-+-'));
        });
      }
      num.length = 0;
      return;
    }
    const pad = '   '.repeat(p.d || 0);
    if (p.l === 'ol') { const lvl = p.d || 0; num[lvl] = (num[lvl] || 0) + 1; num.length = lvl + 1; line = `${pad}${num[lvl]}. ${line}`; } else num.length = 0;
    if (p.l === 'ul') line = `${pad}• ${line}`;
    if (p.q) line = `> ${line}`;
    out.push(line);
  });
  return out.join('\n');
}

const esc = (s) => String(s).replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;').replace(/"/g, '&quot;');
const FONT_CSS = { sans: 'Inter,Arial,Helvetica,sans-serif', brand: "'Plus Jakarta Sans',Helvetica,Arial,sans-serif", mono: "'JetBrains Mono',Consolas,monospace" };

function runHtml(doc, a, b, img) {
  let h = '';
  for (let i = a; i < b;) {
    const s = styleOf(doc, i);
    let j = i + 1;
    while (j < b && doc.sty[j] === doc.sty[i]) j++;
    let t;
    if (s.img) {
      const m = img ? img(s.img) : null;
      t = m && m.cid ? `<img src="cid:${esc(m.cid)}" alt="${esc(s.alt || m.name || '')}"${m.w ? ` width="${Math.round(m.w)}"` : ''}${m.h ? ` height="${Math.round(m.h)}"` : ''} style="max-width:100%">`.repeat(j - i) : '';
    } else t = esc(doc.text.slice(i, j)).replace(/ {2}/g, ' &nbsp;');
    const css = [];
    if (s.c) css.push(`color:${s.c}`);
    if (s.h) css.push(`background-color:${s.h}`);
    if (s.f) css.push(`font-family:${FONT_CSS[s.f]}`);
    if (s.z) css.push(typeof s.z === 'number' ? `font-size:${s.z}pt` : `font-size:${SIZE_PX[s.z]}px`);
    if (t && css.length) t = `<span style="${css.join(';')}">${t}</span>`;
    if (t && s.sub) t = `<sub>${t}</sub>`;
    if (t && s.sup) t = `<sup>${t}</sup>`;
    if (t && s.b) t = `<b>${t}</b>`;
    if (t && s.i) t = `<i>${t}</i>`;
    if (t && s.u) t = `<u>${t}</u>`;
    if (t && s.s) t = `<s>${t}</s>`;
    if (t && s.a) t = `<a href="${esc(s.a)}">${t}</a>`;
    h += t;
    i = j;
  }
  return h;
}

// Our own HTML of the document. img(key) → { cid, name, w, h } for an inline picture sent with the message (multipart/
// related), or null (the picture is left out).
export function docToHtml(doc, { img = null } = {}) {
  const out = [];
  const lines = paraRanges(doc.text);
  const open = [];                // the lists open now: [{ tag, d }]
  let inQuote = false;
  const closeLists = (toDepth = -1) => { while (open.length && open[open.length - 1].d > toDepth) out.push(`</${open.pop().tag}>`); };
  lines.forEach(([a, b], li) => {
    const p = doc.paras[li] || {};
    if (!!p.q !== inQuote) {
      closeLists();
      out.push(p.q ? '<blockquote style="margin:0 0 0 4px;padding-left:10px;border-left:3px solid #c8c8c8;color:#555">' : '</blockquote>');
      inQuote = !!p.q;
    }
    const inner = runHtml(doc, a, b, img) || '<br>';
    // 'start' and 'end' follow the paragraph's direction; line-height is the message's 1.45 times the spacing
    const rtl = p.dir === 'rtl';
    const align = (p.al ? `text-align:${p.al === 'end' ? (rtl ? 'left' : 'right') : p.al};` : '') + (p.ls ? `line-height:${Math.round(1.45 * p.ls * 100) / 100};` : '');
    const dir = p.dir ? ` dir="${p.dir}"` : '';
    if (p.tb) {
      if (p.tr === 0 && p.tc === 0) {
        closeLists();
        if (inQuote) { out.push('</blockquote>'); inQuote = false; }
        out.push('<table border="1" cellspacing="0" cellpadding="6" style="border-collapse:collapse;border:1px solid #c8c8c8;width:100%;table-layout:fixed">');
      }
      if (p.tc === 0) out.push('<tr>');
      const tag = p.th ? 'th' : 'td';
      out.push(`<${tag}${dir} style="border:1px solid #c8c8c8;padding:4px 8px;vertical-align:top;${p.th ? 'background-color:#f0f0f0;font-weight:bold;' : ''}${align || (p.th ? 'text-align:left;' : '')}">${inner === '<br>' ? '&nbsp;' : inner}</${tag}>`);
      if (p.tc === p.tn - 1) out.push('</tr>');
      if (p.tc === p.tn - 1 && (doc.paras[li + 1] || {}).tb !== p.tb) out.push('</table>');
      return;
    }
    if (p.l) {
      const d = p.d || 0;
      const tag = p.l;
      closeLists(d);
      if (open.length && open[open.length - 1].d === d && open[open.length - 1].tag !== tag) out.push(`</${open.pop().tag}>`);
      while (!open.length || open[open.length - 1].d < d) {
        const nd = open.length ? open[open.length - 1].d + 1 : d;
        out.push(`<${tag} style="margin:0;padding-left:24px">`);
        open.push({ tag, d: nd });
      }
      out.push(`<li${dir}${align ? ` style="${align}"` : ''}>${inner}</li>`);
      return;
    }
    closeLists();
    const pad = p.d ? `margin-left:${p.d * 24}px;` : '';
    if (p.hd) out.push(`<h${p.hd}${dir} style="margin:0;${pad}${align}font-size:${HEADING_PX[p.hd]}px">${inner}</h${p.hd}>`);
    else out.push(`<div${dir}${pad || align ? ` style="${pad}${align}"` : ''}>${inner}</div>`);
  });
  closeLists();
  if (inQuote) out.push('</blockquote>');
  return `<div style="font-family:Inter,Arial,Helvetica,sans-serif;font-size:14px;line-height:1.45">${out.join('')}</div>`;
}

// the picture keys a document uses, in order, each once
export function docImages(doc) {
  const seen = new Set();
  for (let i = 0; i < doc.text.length; i++) { const k = styleOf(doc, i).img; if (k) seen.add(k); }
  return [...seen];
}

// ---- kept in files ----

// { v, t, r: [[style, length]…], s: [styles], p: [paragraphs] }; only the styles in use are written
export function docSerialize(doc) {
  const used = new Map();
  const s = [];
  const r = [];
  for (let i = 0; i < doc.text.length;) {
    let j = i + 1;
    while (j < doc.text.length && doc.sty[j] === doc.sty[i]) j++;
    const src = doc.sty[i] || 0;
    if (!used.has(src)) { used.set(src, s.length); s.push({ ...doc.table[src] }); }
    r.push([used.get(src), j - i]);
    i = j;
  }
  return { v: 1, t: doc.text, r, s, p: doc.paras.map((p) => ({ ...p })) };
}

// A kept document, validated: anything wrong in the runs or the text gives the plain text (or an empty document).
export function docParse(o) {
  if (!o || typeof o !== 'object' || typeof o.t !== 'string' || o.t.length > TEXT_MAX) return emptyDoc();
  const text = o.t.replace(/\r\n?/g, '\n');
  if (!Array.isArray(o.r) || !Array.isArray(o.s) || o.s.length > 5000 || o.r.length > TEXT_MAX) return docFromText(text);
  const d = emptyDoc();
  const ids = o.s.map((x) => intern(d, x));
  const sty = [];
  for (const run of o.r) {
    if (!Array.isArray(run) || !Number.isInteger(run[0]) || !Number.isInteger(run[1]) || run[0] < 0 || run[0] >= ids.length || run[1] < 1 || sty.length + run[1] > text.length) return docFromText(text);
    for (let k = 0; k < run[1]; k++) sty.push(ids[run[0]]);
  }
  if (sty.length !== text.length) return docFromText(text);
  // a picture's style only on its own character, never on letters
  for (let i = 0; i < text.length; i++) if (d.table[sty[i]].img && text[i] !== OBJ) { const s = { ...d.table[sty[i]] }; delete s.img; delete s.alt; sty[i] = intern(d, s); }
  const n = countNl(text) + 1;
  const paras = [];
  for (let i = 0; i < n; i++) paras.push(cleanPara(Array.isArray(o.p) ? o.p[i] : null));
  // a table that isn't a whole grid, or is past the limits, is kept as plain paragraphs: no text is lost
  return { text, sty, table: d.table, paras: fixTables(paras).paras };
}

export const docIsEmpty = (doc) => !doc.text.replace(/[\s￼]/g, '') && !docImages(doc).length;
export const docEqual = (x, y) => JSON.stringify(docSerialize(x)) === JSON.stringify(docSerialize(y));
export { paraKey };
