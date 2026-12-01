// a11ymodel.js — the accessibility checker of Mail's compose window (the ribbon's "Check accessibility"): what in a
// draft would be hard to read for someone using a screen reader, with low vision or in a hurry. Pure: it reads the rich
// text document (richdoc.js: text, sty, table, paras) and the subject, and returns findings; fixDoc applies the fixes that
// are mechanical. It reads the document defensively, so a model with more in it (tables, pictures' alternative text,
// sizes in pixels) is checked too and an older one is not broken.
import { docEdit } from './richdoc.js';

export const OBJ = '￼';
export const SEVERITIES = ['error', 'warning', 'tip'];
// what the person who receives the message most likely sees it on: dark text on a white page
export const PAGE = { fg: '#000000', bg: '#ffffff' };
export const AA = 4.5, AA_LARGE = 3;
export const SMALL_PX = 11, CAPS_MIN = 30, BLANKS_MAX = 2, URL_LONG = 40;
const SIZE_PX = { small: 12, normal: 14, large: 18, huge: 24 };
const HEADING_PX = { 1: 22, 2: 18, 3: 16 };

// ---- contrast (WCAG 2.x relative luminance) ----

export function parseColor(c) {
  const m = /^#?([0-9a-f]{3}|[0-9a-f]{6})$/i.exec(String(c || '').trim());
  if (!m) return null;
  const h = m[1].length === 3 ? m[1].replace(/./g, (x) => x + x) : m[1];
  return [parseInt(h.slice(0, 2), 16), parseInt(h.slice(2, 4), 16), parseInt(h.slice(4, 6), 16)];
}
export function luminance(c) {
  const rgb = Array.isArray(c) ? c : parseColor(c);
  if (!rgb) return null;
  const [r, g, b] = rgb.map((v) => { const s = v / 255; return s <= 0.03928 ? s / 12.92 : ((s + 0.055) / 1.055) ** 2.4; });
  return 0.2126 * r + 0.7152 * g + 0.0722 * b;
}
// 1 (the same color) … 21 (black on white); null when a color can't be read
export function contrast(a, b) {
  const la = luminance(a), lb = luminance(b);
  if (la == null || lb == null) return null;
  const hi = Math.max(la, lb), lo = Math.min(la, lb);
  return (hi + 0.05) / (lo + 0.05);
}

// ---- reading the document ----

const styleAt = (doc, i) => (doc.table && doc.table[doc.sty ? doc.sty[i] : 0]) || {};
export function paraRanges(text) {
  const out = [];
  let s = 0;
  for (let i = 0; i <= text.length; i++) if (i === text.length || text.charCodeAt(i) === 10) { out.push([s, i]); s = i + 1; }
  return out;
}
const sizePx = (st, para) => (typeof st.z === 'number' ? st.z : SIZE_PX[st.z] || (para && HEADING_PX[para.hd]) || SIZE_PX.normal);
// the alternative text of the picture at i, wherever the model keeps it
function altOf(doc, i, st) {
  if (typeof st.alt === 'string') return st.alt;
  for (const k of ['alts', 'imgAlt', 'imgAlts', 'alt']) {
    const m = doc[k];
    if (m && typeof m === 'object' && typeof m[st.img] === 'string') return m[st.img];
  }
  const im = doc.images && doc.images[st.img];
  if (im && typeof im.alt === 'string') return im.alt;
  return '';
}
// every table of the document as { at, header }, whichever of the shapes the model uses
export function tablesOf(doc) {
  const out = [];
  const one = (tb, at, id) => {
    if (!tb || typeof tb !== 'object') return;
    const header = tb.header === true || tb.hd === true || tb.th === true || (Number.isInteger(tb.header) && tb.header > 0)
      || (Number.isInteger(tb.headerRows) && tb.headerRows > 0)
      || (Array.isArray(tb.rows) && tb.rows[0] && (tb.rows[0].header === true || tb.rows[0].th === true));
    out.push({ at: Number.isInteger(at) ? at : Number.isInteger(tb.at) ? tb.at : 0, header: !!header, id });
  };
  const t = doc.tables;
  if (Array.isArray(t)) t.forEach((tb, i) => one(tb, undefined, i));
  else if (t && typeof t === 'object') for (const k of Object.keys(t)) one(t[k], undefined, k);
  const text = doc.text || '';
  for (let i = 0; i < text.length; i++) {
    const st = styleAt(doc, i);
    if (st.tbl && typeof st.tbl === 'object') one(st.tbl, i, i);
  }
  // tables kept as paragraphs: a run of paragraphs with the same table id, the first row marked as the header or not
  const rs = paraRanges(text);
  let last = null;
  (doc.paras || []).forEach((p, i) => {
    const id = p && (p.tb ?? p.table ?? p.t);
    if (id === undefined || id === null || typeof id === 'object') { last = null; return; }
    if (id !== last) { out.push({ at: rs[i] ? rs[i][0] : 0, header: p.th === true || p.header === true, id }); last = id; }
  });
  return out;
}

// link texts that say nothing about where the link goes, in the languages Mail is most used in; compared without case,
// accents or punctuation
export const VAGUE = {
  en: ['click here', 'here', 'link', 'this link', 'read more', 'more', 'this'],
  es: ['clic aqui', 'click aqui', 'haz clic aqui', 'hace clic aqui', 'aqui', 'aca', 'enlace', 'este enlace', 'link', 'leer mas', 'mas', 'ver mas'],
  pt: ['clique aqui', 'aqui', 'link', 'este link', 'saiba mais', 'leia mais', 'mais'],
  fr: ['cliquez ici', 'ici', 'lien', 'ce lien', 'en savoir plus', 'lire la suite', 'plus'],
  de: ['hier klicken', 'klicken sie hier', 'hier', 'link', 'dieser link', 'mehr', 'weiterlesen', 'mehr erfahren'],
  it: ['clicca qui', 'qui', 'link', 'questo link', 'leggi di piu', 'scopri di piu', 'altro'],
  nl: ['klik hier', 'hier', 'link', 'deze link', 'lees meer', 'meer'],
  id: ['klik di sini', 'di sini', 'tautan', 'tautan ini', 'baca selengkapnya', 'selengkapnya'],
};
const plain = (s) => String(s || '').normalize('NFD').replace(/[̀-ͯ]/g, '').toLowerCase().replace(/[^\p{L}\p{N}]+/gu, ' ').trim();
const VAGUE_SET = new Set(Object.values(VAGUE).flat().map(plain));
export const isVagueLink = (s) => VAGUE_SET.has(plain(s));
export const isBareUrl = (s) => { const x = String(s || '').trim(); return /^(https?:\/\/|www\.)\S+$/i.test(x) || (x.length > URL_LONG && /^\S+\.\S+\/\S*$/.test(x)); };

const isCased = (ch) => ch.toLowerCase() !== ch.toUpperCase();
// "SOME LONG TEXT. MORE." → "Some long text. More."
export function sentenceCase(s) {
  let start = true, out = '';
  for (const ch of String(s).toLowerCase()) {
    if (start && isCased(ch)) { out += ch.toUpperCase(); start = false; } else out += ch;
    if (/[.!?¡¿\n]/.test(ch)) start = true;
  }
  return out;
}

// ---- the checks ----

// findings: [{ id, kind, severity, a, b, vars, fix }] sorted by severity, then by place. a === b === -1: not in the body
// (the subject). fix: null, or { type: 'text', text } | { type: 'heading', para, level } | { type: 'alt' } |
// { type: 'tableHeader', table } — 'alt' and 'tableHeader' are done by the editor itself (see fixDoc).
export function checkDraft({ subject = '', doc = null, page = PAGE } = {}) {
  const out = [];
  const add = (kind, severity, a, b, vars = {}, fix = null) => out.push({ id: `${kind}:${a}:${b}`, kind, severity, a, b, vars, fix });
  if (!String(subject || '').trim()) add('subject', 'warning', -1, -1);
  if (!doc || typeof doc.text !== 'string') return sortFindings(out);
  const text = doc.text, paras = doc.paras || [], ranges = paraRanges(text);
  const paraOf = new Array(text.length + 1);
  ranges.forEach(([s, e], i) => { for (let k = s; k <= e && k <= text.length; k++) paraOf[k] = i; });

  // pictures without alternative text
  for (let i = 0; i < text.length; i++) {
    if (text[i] !== OBJ) continue;
    const st = styleAt(doc, i);
    if (st.img && !altOf(doc, i, st).trim()) add('alt', 'error', i, i + 1, {}, { type: 'alt', img: st.img });
  }

  // runs of one style: contrast and size; runs of one link: its text
  let i = 0;
  const lows = [], smalls = [];
  while (i < text.length) {
    const sid = doc.sty ? doc.sty[i] : 0;
    let j = i + 1;
    while (j < text.length && (doc.sty ? doc.sty[j] : 0) === sid && text[j] !== '\n' && text[i] !== '\n') j++;
    const st = styleAt(doc, i), seg = text.slice(i, j);
    if (seg.replace(/[\s￼]/g, '') && !st.sig) {
      const para = paras[paraOf[i]] || {};
      const px = sizePx(st, para);
      if (st.c || st.h) {
        const fg = st.c || (st.a ? null : page.fg), bg = st.h || page.bg;
        const r = fg ? contrast(fg, bg) : null;
        const need = px >= 18 || ((st.b || para.hd) && px >= 14) ? AA_LARGE : AA;
        if (r != null && r < need) lows.push([i, j, { ratio: (Math.floor(r * 10) / 10).toFixed(1), need: String(need) }]);
      }
      if (px < SMALL_PX && !st.sub && !st.sup) smalls.push([i, j, { px: String(px) }]);
    }
    i = j;
  }
  // neighbours with the same finding are one finding (bold in the middle of a pale sentence)
  const join = (list, same) => {
    const res = [];
    for (const x of list) {
      const p = res[res.length - 1];
      if (p && p[1] === x[0] && same(p[2], x[2])) p[1] = x[1]; else res.push([...x]);
    }
    return res;
  };
  for (const [a, b, v] of join(lows, (x, y) => x.ratio === y.ratio)) add('contrast', 'warning', a, b, v, null);
  for (const [a, b, v] of join(smalls, (x, y) => x.px === y.px)) add('small', 'tip', a, b, v, null);

  for (let k = 0; k < text.length;) {
    const href = styleAt(doc, k).a;
    if (!href) { k++; continue; }
    let e = k + 1;
    while (e < text.length && styleAt(doc, e).a === href) e++;
    const label = text.slice(k, e).replace(/￼/g, '').trim();
    if (label) {
      if (isVagueLink(label)) add('linkVague', 'warning', k, e, { text: label });
      else if (!/^mailto:/i.test(href) && isBareUrl(label)) add('linkUrl', 'tip', k, e, { text: label.length > 48 ? `${label.slice(0, 45)}…` : label });
    }
    k = e;
  }

  // a paragraph in capitals
  ranges.forEach(([s, e]) => {
    const seg = text.slice(s, e);
    let cased = 0, upper = 0;
    for (const ch of seg) if (isCased(ch)) { cased++; if (ch === ch.toUpperCase()) upper++; }
    if (cased >= CAPS_MIN && upper === cased && /\s/.test(seg.trim())) add('caps', 'tip', s, e, {}, { type: 'text', text: sentenceCase(seg) });
  });

  // headings that skip a level going down (1 → 3)
  let prev = 0;
  paras.forEach((p, n) => {
    const hd = p && p.hd;
    if (!hd || !ranges[n]) return;
    if (prev && hd > prev + 1) {
      add('heading', 'tip', ranges[n][0], ranges[n][1], { level: String(hd), want: String(prev + 1) }, { type: 'heading', para: n, level: prev + 1 });
      prev += 1;
    } else prev = hd;
  });

  // more than BLANKS_MAX empty paragraphs in a row
  for (let n = 0; n < ranges.length;) {
    if (ranges[n][0] !== ranges[n][1]) { n++; continue; }
    let m = n;
    while (m + 1 < ranges.length && ranges[m + 1][0] === ranges[m + 1][1]) m++;
    const count = m - n + 1;
    // not the blank lines the message ends with, nor the ones before a signature: those are how drafts start
    const trailing = m === ranges.length - 1 || (m + 1 < ranges.length && styleAt(doc, ranges[m + 1][0]).sig);
    if (count > BLANKS_MAX && !trailing && n > 0) add('blanks', 'tip', ranges[n][0], ranges[m][1], { count: String(count) }, { type: 'text', text: '' });
    n = m + 1;
  }

  for (const tb of tablesOf(doc)) if (!tb.header) add('tableHeader', 'warning', tb.at, tb.at + 1, {}, { type: 'tableHeader', table: tb.id });

  return sortFindings(out);
}

export function sortFindings(list) {
  return list.slice().sort((x, y) => SEVERITIES.indexOf(x.severity) - SEVERITIES.indexOf(y.severity) || x.a - y.a || x.b - y.b);
}
export const countBySeverity = (list) => SEVERITIES.reduce((o, s) => ({ ...o, [s]: list.filter((f) => f.severity === s).length }), {});

// The document with a finding's mechanical fix applied, or null when the fix isn't one this file can do ('alt' and
// 'tableHeader' are the editor's: A11yPanel calls its handle).
export function fixDoc(doc, f) {
  if (!doc || !f || !f.fix) return null;
  if (f.fix.type === 'text') {
    if (f.kind === 'blanks') {
      // keep one empty paragraph of the run: [a, b] covers `count` empty paragraphs, that is count - 1 line breaks
      return docEdit(doc, f.a, f.b, '', 0);
    }
    const sid = doc.sty[f.a] || 0;
    let d = doc;
    // character by character where the styles differ, so bold and links inside the passage stay
    const src = doc.text.slice(f.a, f.b), dst = f.fix.text;
    if (dst.length !== src.length) return docEdit(doc, f.a, f.b, dst, sid);
    const text = doc.text.slice(0, f.a) + dst + doc.text.slice(f.b);
    d = { ...doc, text };
    return d;
  }
  if (f.fix.type === 'heading') {
    const paras = doc.paras.map((p) => ({ ...p }));
    if (!paras[f.fix.para]) return null;
    paras[f.fix.para].hd = f.fix.level;
    return { ...doc, paras };
  }
  return null;
}
