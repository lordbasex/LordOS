// richdoc.js — the document of Mail's rich text editor (Mail roadmap stage 2; server/tests/mail_richdoc_test.mjs): text
// with formatting and no visible marks. The editor (RichEditor.jsx) only draws and edits it; this file is pure.
//
// A document is { text, sty, table, paras }:
//   text   the characters (UTF-16; a line break separates paragraphs; an inline picture is U+FFFC)
//   sty    one style index per UTF-16 unit, into table
//   table  the styles, interned and append-only (a copy of a document shares it):
//            b bold, i italic, u underline, s strike, c color '#rrggbb', h highlight '#rrggbb', f font ('sans' | 'brand' |
//            'mono'), z size ('small' | 'normal' | 'large' | 'huge'), a link (http, https or mailto), img a picture's key,
//            sig the character belongs to the signature (so changing account or signature swaps exactly it)
//   paras  one object per paragraph: l list ('ul' | 'ol'), d indent level (0–4), q quote, hd heading (1–3), al alignment
//          ('start' | 'center' | 'end')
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
export const ALIGNS = ['start', 'center', 'end'];
export const TEXT_MAX = 500000;
const STYLE_KEYS = ['b', 'i', 'u', 's', 'c', 'h', 'f', 'z', 'a', 'img', 'sig'];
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
  if (typeof o.a === 'string' && safeHref(o.a)) s.a = safeHref(o.a);
  if (typeof o.img === 'string' && IMG_KEY.test(o.img)) s.img = o.img;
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
  return p;
}
const paraKey = (p) => ['l', 'd', 'q', 'hd', 'al'].filter((k) => p[k] !== undefined).map((k) => `${k}=${p[k]}`).join('|');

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
  const text = doc.text.slice(0, a) + ins + doc.text.slice(b);
  if (text.length > TEXT_MAX) return doc;
  const fill = new Array(ins.length).fill(sid);
  const sty = doc.sty.slice(0, a).concat(fill, doc.sty.slice(b));
  const la = countNl(doc.text, 0, a), lb = la + countNl(doc.text, a, b);
  const k = countNl(ins);
  const base = doc.paras[la] || {};
  const cont = { ...base };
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
  delete o.a; delete o.img; delete o.sig;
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
  piece.paras = doc.paras.slice(la, la + countNl(text) + 1).map((p) => ({ ...p }));
  return piece;
}

// piece inserted in place of [a, b): its formatting kept; its paragraphs after the first keep theirs
export function docInsert(doc, a, b, piece, extra = null) {
  let d = docEdit(doc, a, b, piece.text, 0);
  const sty = d.sty.slice();
  const memo = new Map();
  for (let i = 0; i < piece.text.length; i++) {
    const src = piece.sty[i] || 0;
    let k = memo.get(src);
    if (k === undefined) { k = intern(d, extra ? { ...piece.table[src], ...extra } : piece.table[src]); memo.set(src, k); }
    sty[a + i] = k;
  }
  const la = lineOf(doc, a);
  const paras = d.paras.slice();
  for (let i = 1; i < piece.paras.length; i++) paras[la + i] = { ...piece.paras[i] };
  // into an empty paragraph, the piece's first paragraph keeps its own kind (a list, a quote)
  const ls = a ? doc.text.lastIndexOf('\n', a - 1) + 1 : 0;
  if (ls === a && (a === doc.text.length || doc.text[a] === '\n') && piece.paras[0]) paras[la] = { ...piece.paras[0] };
  d = { ...d, sty, paras };
  return d;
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
  return d;
}

const mdEsc = (s) => s.replace(/([\\*_~`[\]])/g, '\\$1');
// A document as markdown (Rich → Markdown mode)
export function docToMarkdown(doc) {
  const out = [];
  const num = [];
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
  paraRanges(doc.text).forEach(([a, b], li) => {
    const p = doc.paras[li] || {};
    let line = '';
    for (let i = a; i < b;) {
      const s = styleOf(doc, i);
      let j = i + 1;
      while (j < b && doc.sty[j] === doc.sty[i]) j++;
      let t = doc.text.slice(i, j);
      if (s.img) t = t.split('').map(() => `[${(imgName && imgName(s.img)) || 'image'}]`).join('');
      else if (s.a && !s.a.startsWith('mailto:') && t.trim() !== s.a) t = `${t} <${s.a}>`;
      line += t;
      i = j;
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
      t = m && m.cid ? `<img src="cid:${esc(m.cid)}" alt="${esc(m.name || '')}"${m.w ? ` width="${Math.round(m.w)}"` : ''}${m.h ? ` height="${Math.round(m.h)}"` : ''} style="max-width:100%">`.repeat(j - i) : '';
    } else t = esc(doc.text.slice(i, j)).replace(/ {2}/g, ' &nbsp;');
    const css = [];
    if (s.c) css.push(`color:${s.c}`);
    if (s.h) css.push(`background-color:${s.h}`);
    if (s.f) css.push(`font-family:${FONT_CSS[s.f]}`);
    if (s.z) css.push(`font-size:${SIZE_PX[s.z]}px`);
    if (t && css.length) t = `<span style="${css.join(';')}">${t}</span>`;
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
    const align = p.al ? `text-align:${p.al === 'end' ? 'right' : p.al};` : '';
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
      out.push(`<li${align ? ` style="${align}"` : ''}>${inner}</li>`);
      return;
    }
    closeLists();
    const pad = p.d ? `margin-left:${p.d * 24}px;` : '';
    if (p.hd) out.push(`<h${p.hd} style="margin:0;${pad}${align}font-size:${HEADING_PX[p.hd]}px">${inner}</h${p.hd}>`);
    else out.push(`<div${pad || align ? ` style="${pad}${align}"` : ''}>${inner}</div>`);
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
  for (let i = 0; i < text.length; i++) if (d.table[sty[i]].img && text[i] !== OBJ) { const s = { ...d.table[sty[i]] }; delete s.img; sty[i] = intern(d, s); }
  const n = countNl(text) + 1;
  const paras = [];
  for (let i = 0; i < n; i++) paras.push(cleanPara(Array.isArray(o.p) ? o.p[i] : null));
  return { text, sty, table: d.table, paras };
}

export const docIsEmpty = (doc) => !doc.text.replace(/[\s￼]/g, '') && !docImages(doc).length;
export const docEqual = (x, y) => JSON.stringify(docSerialize(x)) === JSON.stringify(docSerialize(y));
export { paraKey };
