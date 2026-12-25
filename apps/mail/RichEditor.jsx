// RichEditor — Mail's rich text editor (Mail roadmap stage 2): what you see is what is sent, with no marks in the text.
// It draws and edits a richdoc.js document: bold, italic, underline, strike, colors, highlight, fonts, sizes, links,
// lists, quotes, indents, headings, alignment, line spacing, tables and inline pictures. Like BodyEditor (the Markdown mode) it draws its own
// rows, so it has its own caret, selection, undo, clipboard, the spell checker's wavy lines and autocorrect.
//
// The engine has no italic face: italic text is drawn in a tint (the HTML that is sent has real <i>). The editor's mouse
// x is left to right (direction: 'ltr'), as BodyEditor's.
import { View, Text, ime, clipboard, takeTextFocus, keepTextFocus, releaseTextFocus, textFocusOwner, addListener, requestPermission, useTheme, useEditorSpell, EditorSquiggles, squiggleColorFor, spellHitAt, handsEditorValue, handsEditorText } from '@lordos/sdk';
import { useEffect, useRef, useState } from 'react';
import {
  docEdit, docFormat, intern, typingStyle, rangeHas, rangeValue, toggleList, toggleQuote, indent as indentDoc, docPara, docSlice,
  paraRanges, styleOf, lineOf, OBJ, HEADING_PX, normalizeHref, sizePx, sizeStep, PAINT_KEYS, tablesOf, tableAt, cellRange, docInsertTable,
  docTableOp, docInsertCaret, tableRowsRange, LINE_SPACINGS,
} from './richdoc.js';
import { wordBefore } from './autocorrect.js';

const charW = new Map();
const REP = 32;
const FAMILY_W = { mono: 1000, brand: 2000 };
const cw = (ch, size, weight) => {
  const k = `${size}:${weight}:${ch}`;
  if (!charW.has(k)) charW.set(k, lord.measureText((ch === '\t' ? '    ' : ch).repeat(REP), size, weight) / REP || size * 0.55);
  return charW.get(k);
};
const WORD = /[\p{L}\p{N}_'’-]/u;
const LH = 1.5;                       // line height: font size × LH
const LIST_IN = 24, QUOTE_IN = 14, INDENT = 24;
const IMG_MAX = 480;
const CELL_PAD = 5;                   // inside a table's cell, on every side
const SMALL = 0.7;                    // subscript and superscript: this much of the size

// copy inside the editor keeps the formatting: the last copied piece, used when the clipboard still holds its text
let richClip = null;

export function RichEditor({ doc, onChange, colors, apiRef, autoFocus, padding = 14, spellCheck = true, onContextMenu, imgs = {}, renderImage,
  onPasteImage, onLinkRequest, autocorrect = null, onSel, onEscape, minHeight = 0, onCommand, label }) {
  const area = useRef(null);
  const token = useRef({}).current;
  const st = useRef({ undo: [], redo: [], last: 0, w: 300, h: 200, pending: null, auto: null });
  const [sel, setSel] = useState({ a: 0, b: 0 });
  // The format painter's state as the toolbar must know it: counted at every change of it (armed, applied, given up), so
  // the editor always draws again and says its state (onSel) when the painter stops waiting, whatever else did or did
  // not change in that turn (QA ws219, UI-1: the button stayed pressed after the format was applied).
  const [paintRev, setPaintRev] = useState(0);
  const setPainter = (style) => { st.current.painter = style ? { ...style } : null; setPaintRev((n) => n + 1); };
  const [scroll, setScroll] = useState(0);
  const [focus, setFocusState] = useState(false);
  const [blink, setBlink] = useState(true);
  const [dims, setDims] = useState({ w: 300, h: 200 });
  const text = doc.text;
  const theme = useTheme();

  const readSize = () => {
    if (!area.current) return;
    const [, , w, h] = lord.getLayout(area.current.id);
    if (Math.abs(w - st.current.w) > 0.5 || Math.abs(h - st.current.h) > 0.5) { st.current.w = w; st.current.h = h; setDims({ w, h }); }
  };
  useEffect(() => { readSize(); const id = setInterval(readSize, 400); return () => clearInterval(id); }, []);

  // ---- layout ----
  const avail = Math.max(60, dims.w - padding * 2 - 6);
  const lines = paraRanges(text);
  const fullZ = (s, p) => (p.hd ? HEADING_PX[p.hd] : sizePx(s.z));
  const zOf = (s, p) => fullZ(s, p) * (s.sub || s.sup ? SMALL : 1);
  const sizeAt = (i, p) => zOf(styleOf(doc, i), p);
  const weightAt = (s, p) => (s.b || p.hd || p.th ? 700 : 400) + (FAMILY_W[s.f] || 0);
  const imgBox = (key, room) => {
    const m = imgs[key] || {};
    let w = m.w || 120, h = m.h || 60;
    const max = Math.min(room, IMG_MAX);
    if (w > max) { h = (h * max) / w; w = max; }
    return { w: Math.max(8, w), h: Math.max(8, h) };
  };
  const rows = [];
  const cellBoxes = [];               // { x, y, w, h, th } of every table cell: its border, and where a click lands
  // One paragraph's rows from y0 down, between left and left + room; cell: the table cell it is. Returns its height.
  const layPara = (li, left, room, y0, cell) => {
    const [ls, le] = lines[li];
    const p = doc.paras[li] || {};
    const base = p.hd ? HEADING_PX[p.hd] : 14;
    const sp = p.ls || 1;
    const rtl = p.dir === 'rtl';
    const al = p.al === 'center' ? 'center' : (p.al === 'end') !== rtl ? 'end' : 'start';
    let y = y0;
    const adv = (i) => {
      const s = styleOf(doc, i);
      if (s.img && text[i] === OBJ) return imgBox(s.img, room).w;
      return cw(text[i], sizeAt(i, p), weightAt(s, p));
    };
    const push = (a, b, w) => {
      let h = base * LH * sp, top = base;
      for (let i = a; i < b; i++) {
        const s = styleOf(doc, i);
        if (s.img && text[i] === OBJ) { const bx = imgBox(s.img, room); h = Math.max(h, bx.h + 6); } else { const z = fullZ(s, p); top = Math.max(top, z); h = Math.max(h, z * LH * sp); }
      }
      const x0 = left + (al === 'center' ? (room - w) / 2 : al === 'end' ? room - w : 0);
      rows.push({ start: a, end: b, line: li, y, h, x0: Math.max(left, x0), top, first: a === ls, room, cell });
      y += h;
    };
    if (ls === le) { push(ls, ls, 0); return y - y0; }
    let rs = ls, w = 0, lastSpace = -1, wAtSpace = 0;
    for (let i = ls; i < le; i++) {
      const a2 = adv(i);
      if (w + a2 > room && i > rs) {
        const cut = lastSpace >= rs ? lastSpace + 1 : i;
        const rw = lastSpace >= rs ? wAtSpace : w;
        push(rs, cut, rw);
        w = 0;
        for (let j = cut; j < i; j++) w += adv(j);
        rs = cut;
        lastSpace = -1;
      }
      if (text[i] === ' ') { lastSpace = i; wAtSpace = w + a2; }
      w += a2;
    }
    push(rs, le, w);
    return y - y0;
  };
  let docH = 0;
  {
    const tabs = new Map(tablesOf(doc).map((t) => [t.first, t]));
    for (let li = 0; li < lines.length; li++) {
      const t = tabs.get(li);
      if (!t) {
        const p = doc.paras[li] || {};
        const left = (p.d || 0) * INDENT + (p.l ? LIST_IN : 0) + (p.q ? QUOTE_IN : 0);
        docH += layPara(li, left, Math.max(40, avail - left), docH, null);
        continue;
      }
      // a table: its columns share the width; a row is as tall as its tallest cell
      const colW = Math.floor(avail / t.cols);
      for (let r = 0; r < t.rows; r++) {
        let hmax = 0;
        const boxes = [];
        for (let c = 0; c < t.cols; c++) {
          const box = { x: c * colW, y: docH, w: colW, h: 0, th: t.header && r === 0 };
          hmax = Math.max(hmax, layPara(t.first + r * t.cols + c, c * colW + CELL_PAD, Math.max(20, colW - 2 * CELL_PAD), docH + CELL_PAD, box));
          boxes.push(box);
        }
        for (const b of boxes) { b.h = hmax + 2 * CELL_PAD; cellBoxes.push(b); }
        docH += hmax + 2 * CELL_PAD;
      }
      li += t.rows * t.cols - 1;
    }
  }
  const totalH = Math.max(20, docH);
  const rowParas = (r) => doc.paras[rows[r].line] || {};
  const advIn = (r, i) => {
    const p = rowParas(r);
    const s = styleOf(doc, i);
    if (s.img && text[i] === OBJ) return imgBox(s.img, rows[r].room).w;
    return cw(text[i], sizeAt(i, p), weightAt(s, p));
  };
  const span = (r, a, b) => { let w = 0; for (let i = a; i < b; i++) w += advIn(r, i); return w; };
  const rowOf = (off) => {
    for (let r = 0; r < rows.length; r++) {
      const row = rows[r], next = rows[r + 1];
      if (off >= row.start && (off < row.end || (off === row.end && (!next || next.line !== row.line || next.start > off)))) return r;
      if (off === row.end && next && next.line === row.line && next.start === off) return r + 1;
    }
    return rows.length - 1;
  };
  const xOf = (off) => { const r = rowOf(off); return rows[r].x0 + span(r, rows[r].start, off); };
  // the row at a point: in a table, the row of the cell under it (its last one below the cell's text)
  const rowAt = (x, y) => {
    let band = -1;
    for (let r = 0; r < rows.length; r++) {
      const row = rows[r], c = row.cell;
      if (c) {
        if (y < c.y || y >= c.y + c.h || x < c.x || x >= c.x + c.w) continue;
        if (y < row.y + row.h) return r;
        band = r;
      } else {
        if (band >= 0) return band;
        if (y < row.y + row.h) return r;
      }
    }
    return band >= 0 ? band : rows.length - 1;
  };
  const offAt = (x, y) => {
    const r = Math.max(0, rowAt(x, y));
    const row = rows[r];
    let w = row.x0;
    for (let i = row.start; i < row.end; i++) {
      const a2 = advIn(r, i);
      if (x < w + a2 / 2) return i;
      w += a2;
    }
    return row.end;
  };

  // ---- editing ----
  const lo = Math.min(sel.a, sel.b), hi = Math.max(sel.a, sel.b);
  const spellR = useEditorSpell(text.replace(/￼/g, ' '), spellCheck, focus ? sel.b : -1);
  const pushUndo = (kind) => {
    const now = Date.now(), s = st.current;
    if (kind !== 'type' || now - s.last > 900 || s.kind !== kind) s.undo.push({ doc, sel });
    if (s.undo.length > 300) s.undo.shift();
    s.last = now;
    s.kind = kind;
    s.redo = [];
  };
  const ensureVisible = (off) => {
    const r = rows[rowOf(off)];
    if (!r) return;
    const h = st.current.h - padding * 2;
    setScroll((t) => (r.y < t ? r.y : r.y + r.h > t + h ? r.y + r.h - h : t));
  };
  // st.current.live: what the last commit of this turn made, until the next draw: a second call of the handle in the same
  // turn (insertTable, then tableOp('header')) works on it, and the two are one step to undo
  const commit = (next, a, b = a, kind = 'edit') => {
    if (!st.current.live) pushUndo(kind);
    st.current.live = { doc: next, a, b };
    onChange(next);
    setSel({ a, b });
    setBlink(true);
    setTimeout(() => ensureVisible(b), 0);
  };
  const styleNow = () => intern(doc, { ...typingStyle(doc, lo), ...(st.current.pending || {}) });
  const replace = (from, to, ins, kind = 'edit', sid = null) => {
    const next = docEdit(doc, from, to, ins, sid == null ? intern(doc, typingStyle(doc, from)) : sid);
    commit(next, from + ins.length, from + ins.length, kind);
    return next;
  };
  const moveTo = (off, extend) => { st.current.pending = null; st.current.auto = null; setSel((x) => (extend ? { a: x.a, b: off } : { a: off, b: off })); setBlink(true); setTimeout(() => ensureVisible(off), 0); };
  const prevChar = (o) => (o > 0 ? o - (/[\udc00-\udfff]/.test(text[o - 1]) ? 2 : 1) : 0);
  const nextChar = (o) => (o < text.length ? o + (/[\ud800-\udbff]/.test(text[o]) ? 2 : 1) : o);
  const wordLeft = (o) => { let i = o; while (i > 0 && !WORD.test(text[i - 1])) i--; while (i > 0 && WORD.test(text[i - 1])) i--; return i; };
  const wordRight = (o) => { let i = o; while (i < text.length && !WORD.test(text[i])) i++; while (i < text.length && WORD.test(text[i])) i++; return i; };
  const lineStart = (o) => text.lastIndexOf('\n', o - 1) + 1;
  const lineEnd = (o) => { const i = text.indexOf('\n', o); return i < 0 ? text.length : i; };

  // autocorrect: after a word ends (a space or punctuation typed), the person's replacements at once, then the spell
  // checker's one close suggestion for a misspelled word; a Backspace right after puts the word back
  const applyAuto = (d, ws, we, word, rep, caret) => {
    const sid = d.sty[ws] || 0;
    const nd = docEdit(d, ws, we, rep, sid);
    const delta = rep.length - (we - ws);
    commit(nd, caret + delta, caret + delta, 'edit');
    st.current.auto = { a: ws, b: ws + rep.length, word, caret: caret + delta };
  };
  const afterType = (d, caret) => {
    if (!autocorrect) return;
    const w = wordBefore(d.text, caret - 1);
    if (!w) return;
    const rep = autocorrect.replace?.(w.word, d.text, w.a);
    if (rep && rep !== w.word) { applyAuto(d, w.a, w.b, w.word, rep, caret); return; }
    if (!autocorrect.suggest || !spellR.some(([a, b]) => a === w.a && b === w.b)) return;
    autocorrect.suggest(w.word).then((s) => {
      const cur = st.current.docNow;
      if (!s || s === w.word || !cur || cur.text.slice(w.a, w.b) !== w.word || st.current.caretNow !== caret) return;
      applyAuto(cur, w.a, w.b, w.word, s, caret);
    }).catch(() => {});
  };
  const insertTyped = (s) => {
    const sid = styleNow();
    const next = docEdit(doc, lo, hi, s, sid);
    commit(next, lo + s.length, lo + s.length, 'type');
    st.current.auto = null;
    if (/^[\s.,;:!?)]$/.test(s)) setTimeout(() => afterType(next, lo + s.length), 0);
  };

  const format = (patch) => {
    if (lo === hi) { st.current.pending = { ...(st.current.pending || {}), ...patch }; setBlink(true); setSel({ ...sel }); return; }
    commit(docFormat(doc, lo, hi, patch), sel.a, sel.b);
  };
  const toggle = (k) => {
    const on = lo === hi ? !!({ ...typingStyle(doc, lo), ...(st.current.pending || {}) })[k] : rangeHas(doc, lo, hi, k);
    const patch = { [k]: !on };
    if (!on && k === 'sub') patch.sup = false;         // one or the other
    if (!on && k === 'sup') patch.sub = false;
    format(patch);
  };
  // ---- tables ----
  const tableHere = () => { const cur = st.current.live; return cur ? tableAt(cur.doc, cur.b) : tableAt(doc, sel.b); };
  const tableDo = (op) => { const cur = st.current.live; const r = docTableOp(cur ? cur.doc : doc, cur ? cur.b : sel.b, op); if (!r) return false; commit(r.doc, r.caret); return true; };
  // to cell number n of the table (its text selected, as Tab does in a word processor); past the last one a row is added
  const goCell = (t, n, col = 0) => {
    if (n < 0) return;
    if (n >= t.rows * t.cols) {
      const r = docTableOp(doc, cellRange(doc, t, t.rows - 1, 0)[0], 'rowBelow');
      if (r) { const at = cellRange(r.doc, t, t.rows, col)[0]; commit(r.doc, at); }
      return;
    }
    const [a, b] = cellRange(doc, t, Math.floor(n / t.cols), n % t.cols);
    st.current.pending = null;
    setSel({ a, b });
    setBlink(true);
    setTimeout(() => ensureVisible(b), 0);
  };
  const paraOp = (fn) => commit(fn(doc, lo, hi), sel.a, sel.b);

  const newline = () => {
    const li = lineOf(doc, lo);
    const p = doc.paras[li] || {};
    if (p.tb) { const t = tableAt(doc, lo); goCell(t, t.r + 1 >= t.rows ? t.rows * t.cols : (t.r + 1) * t.cols + t.c, t.c); return; }      // a cell is one paragraph: Enter goes down
    const empty = lineStart(lo) === lineEnd(lo) && lo === hi;
    if (empty && (p.l || p.q || p.d)) {          // Enter on an empty item ends the list (the quote, the indent)
      commit(docPara(doc, lo, lo, (x) => { if (x.l) delete x.l; else if (x.q) delete x.q; else delete x.d; return x; }), lo, lo);
      return;
    }
    replace(lo, hi, '\n', 'edit', styleNow());
  };
  const backspace = () => {
    if (lo !== hi) { replace(lo, hi, '', 'edit'); return; }
    const a = st.current.auto;
    if (a && a.caret === lo) {                    // undo the autocorrection just made
      st.current.auto = null;
      const nd = docEdit(doc, a.a, a.b, a.word, doc.sty[a.a] || 0);
      commit(nd, lo + (a.word.length - (a.b - a.a)), lo + (a.word.length - (a.b - a.a)));
      return;
    }
    const li = lineOf(doc, lo);
    const p = doc.paras[li] || {};
    if (lo === lineStart(lo) && (p.l || p.q || p.d || p.hd || p.al)) {
      commit(docPara(doc, lo, lo, (x) => { if (x.l) delete x.l; else if (x.q) delete x.q; else if (x.d) x.d -= 1; else { delete x.hd; delete x.al; } return x; }), lo, lo);
      return;
    }
    // a cell's start, and the paragraph after a table: nothing to join with
    if (lo === lineStart(lo) && (p.tb || (li > 0 && (doc.paras[li - 1] || {}).tb))) return;
    replace(prevChar(lo), lo, '', 'type');
  };

  // ---- clipboard ----
  const paste = async (fromMenu) => {
    const st2 = lord.clipboard.state ? lord.clipboard.state() : { kind: 'text' };
    if (st2.kind === 'image' && onPasteImage) { onPasteImage(); return; }
    let txt = '';
    try { txt = clipboard.get(); } catch (e) {
      if (!fromMenu || !(await requestPermission('mail', 'clipboard'))) return;
      try { txt = clipboard.get(); } catch (e2) { return; }
    }
    if (!txt) return;
    st.current.paste(txt.replace(/\r\n?/g, '\n'));
  };
  const pasteNow = (txt) => {
    if (richClip && richClip.text === txt) { const r = docInsertCaret(doc, lo, hi, richClip.piece); if (r.doc !== doc) commit(r.doc, r.caret, r.caret); return; }
    replace(lo, hi, txt, 'edit', styleNow());
  };
  const copy = () => {
    if (hi <= lo) return;
    const [ca, cb] = tableRowsRange(doc, lo, hi);       // more than one cell: their whole rows, a table again when pasted
    const piece = docSlice(doc, ca, cb);
    const plain = text.slice(ca, cb).replace(/￼/g, '');
    richClip = { text: plain, piece };
    clipboard.set(plain);
  };
  const cut = () => { if (hi > lo) { copy(); replace(lo, hi, '', 'edit'); } };
  const undo = () => { const s = st.current; const u = s.undo.pop(); if (!u) return; s.redo.push({ doc, sel }); onChange(u.doc); setSel(u.sel); s.last = 0; };
  const redo = () => { const s = st.current; const r = s.redo.pop(); if (!r) return; s.undo.push({ doc, sel }); onChange(r.doc); setSel(r.sel); s.last = 0; };

  const linkAt = (off) => {
    const href = styleOf(doc, off).a || (off > 0 ? styleOf(doc, off - 1).a : '');
    if (!href) return null;
    let a = off, b = off;
    while (a > 0 && styleOf(doc, a - 1).a === href) a--;
    while (b < text.length && styleOf(doc, b).a === href) b++;
    return { a, b, href, text: text.slice(a, b) };
  };
  // the link of the selection: a new one on the selected text, the text typed for one with no selection, or none
  const setLink = (href, label) => {
    const h = href ? normalizeHref(href) : '';
    const cur = lo === hi ? linkAt(lo) : null;
    if (cur && lo === hi) {
      let d = docFormat(doc, cur.a, cur.b, { a: h || null });
      let end = cur.b;
      if (label && label !== cur.text) { d = docEdit(d, cur.a, cur.b, label, intern(d, { ...styleOf(d, cur.a), a: h || undefined })); end = cur.a + label.length; }
      commit(d, end, end);
      return;
    }
    if (lo === hi) {
      if (!h) return;
      const s = label || h.replace(/^mailto:/, '');
      const d = docEdit(doc, lo, hi, s, intern(doc, { ...typingStyle(doc, lo), a: h, u: true, c: colors.link || undefined }));
      commit(d, lo + s.length, lo + s.length);
      return;
    }
    commit(docFormat(doc, lo, hi, h ? { a: h } : { a: null }), sel.a, sel.b);
  };

  const onKey = (e) => {
    const prim = e.ctrl || e.meta;
    const k = e.key;
    const b = (e.base || '').toLowerCase();
    if (prim && !e.alt) {
      if (b === 'z' && !e.shift) return undo();
      if ((b === 'z' && e.shift) || b === 'y') return redo();
      if (b === 'a') return setSel({ a: 0, b: text.length });
      if (b === 'x' && e.shift) return toggle('s');
      if (b === 'c') { copy(); return undefined; }
      if (b === 'x') { cut(); return undefined; }
      if (b === 'v') { paste(false); return undefined; }
      if (b === 'b') return toggle('b');
      if (b === 'i') return toggle('i');
      if (b === 'u') return toggle('u');
      if (b === 'k') { onLinkRequest?.(lo === hi ? linkAt(lo) : { text: text.slice(lo, hi), href: rangeValue(doc, lo, hi, 'a') || '' }); return undefined; }
      if (b === '7' && e.shift) return paraOp((d, a2, b2) => toggleList(d, a2, b2, 'ol'));
      if (b === '8' && e.shift) return paraOp((d, a2, b2) => toggleList(d, a2, b2, 'ul'));
      if (b === ']') return paraOp((d, a2, b2) => indentDoc(d, a2, b2, 1));
      if (b === '[') return paraOp((d, a2, b2) => indentDoc(d, a2, b2, -1));
      if (k === 'ArrowLeft') return moveTo(wordLeft(sel.b), e.shift);
      if (k === 'ArrowRight') return moveTo(wordRight(sel.b), e.shift);
      if (k === 'ArrowUp' || k === 'Home') return moveTo(0, e.shift);
      if (k === 'ArrowDown' || k === 'End') return moveTo(text.length, e.shift);
      if (k === 'Backspace') return lo === hi ? replace(wordLeft(lo), lo, '', 'edit') : replace(lo, hi, '', 'edit');
      if (k === 'Enter') { onCommand?.('enter', e.shift); return undefined; }      // Ctrl+Enter: the window's (Mail sends)
      if (b) onCommand?.(b, e.shift);
      return undefined;
    }
    if (e.alt && (k === 'ArrowLeft' || k === 'ArrowRight')) return moveTo(k === 'ArrowLeft' ? wordLeft(sel.b) : wordRight(sel.b), e.shift);
    // up and down go by place, not by row number: in a table that is the cell above or below, in the same column
    const vert = (dir) => {
      const r0 = rowOf(sel.b), row = rows[r0], c = row.cell;
      const goal = st.current.goal ?? xOf(sel.b);
      let ty;
      if (dir > 0) ty = c && !(rows[r0 + 1] && rows[r0 + 1].cell === c) ? c.y + c.h + CELL_PAD + 1 : row.y + row.h + 1;
      else ty = c && !(r0 > 0 && rows[r0 - 1].cell === c) ? c.y - CELL_PAD - 1 : row.y - 1;
      if (ty < 0) return 0;
      if (ty >= totalH) return text.length;
      const off = offAt(goal, ty);
      setTimeout(() => { st.current.goal = goal; }, 0);
      return off;
    };
    if (k !== 'ArrowUp' && k !== 'ArrowDown') st.current.goal = null;
    switch (k) {
      case 'ArrowLeft': return moveTo(!e.shift && hi > lo ? lo : prevChar(sel.b), e.shift);
      case 'ArrowRight': return moveTo(!e.shift && hi > lo ? hi : nextChar(sel.b), e.shift);
      case 'ArrowUp': return moveTo(vert(-1), e.shift);
      case 'ArrowDown': return moveTo(vert(1), e.shift);
      case 'Home': return moveTo(rows[rowOf(sel.b)].start, e.shift);
      case 'End': return moveTo(rows[rowOf(sel.b)].end, e.shift);
      case 'Backspace': return backspace();
      case 'Delete': {
        if (lo !== hi) return replace(lo, hi, '', 'edit');
        const li = lineOf(doc, lo);
        // a cell's end, and the paragraph before a table: nothing to join with
        if (lo === lineEnd(lo) && ((doc.paras[li] || {}).tb || (doc.paras[li + 1] || {}).tb)) return undefined;
        return replace(lo, nextChar(lo), '', 'type');
      }
      case 'Enter': return newline();
      case 'Tab': {
        const p = doc.paras[lineOf(doc, lo)] || {};
        if (p.tb) { const t = tableAt(doc, sel.b); return goCell(t, t.r * t.cols + t.c + (e.shift ? -1 : 1)); }
        if (p.l || hi > lo) return paraOp((d, a2, b2) => indentDoc(d, a2, b2, e.shift ? -1 : 1));
        return insertTyped('    ');
      }
      case 'Escape':
        if (st.current.painter) return setPainter(null);                                        // the format painter gives up first
        if (hi > lo) return setSel({ a: sel.b, b: sel.b });
        return onEscape?.();
      default: break;
    }
    if (e.char && !e.ctrl && !e.meta && e.char >= ' ') insertTyped(e.char);
    return undefined;
  };

  st.current.onKey = onKey;
  st.current.paste = pasteNow;
  st.current.docNow = doc;
  st.current.caretNow = sel.b;
  st.current.live = null;
  const caretRect = () => {
    if (!area.current) return null;
    const [ax, ay] = lord.getLayout(area.current.id);
    const r = rows[rowOf(sel.b)];
    return { x: ax + padding + xOf(sel.b), y: ay + padding + r.y - scroll, h: r.h };
  };
  st.current.caret = caretRect;
  const take = () => {
    if (textFocusOwner() === token) { keepTextFocus(token); return; }      // a press on the field that has the keys keeps them
    takeTextFocus(token, (e) => st.current.onKey(e), () => setFocusState(textFocusOwner() === token));
    setFocusState(true);
  };
  // what the toolbar shows: the selection's (or the caret's typing) formatting and its paragraph's
  const stateNow = () => {
    const s = lo === hi ? { ...typingStyle(doc, lo), ...(st.current.pending || {}) } : null;
    const v = (k) => (s ? s[k] : rangeValue(doc, lo, hi, k));
    const p = doc.paras[lineOf(doc, lo)] || {};
    const one = hi === lo + 1 && text[lo] === OBJ ? styleOf(doc, lo) : null;
    return { b: !!v('b'), i: !!v('i'), u: !!v('u'), s: !!v('s'), c: v('c'), h: v('h'), f: v('f') || 'sans', z: v('z') || 'normal', a: lo === hi ? linkAt(lo)?.href : v('a'),
      sub: !!v('sub'), sup: !!v('sup'), l: p.l, q: !!p.q, al: p.al || 'start', hd: p.hd || 0, ls: p.ls || 1, dir: p.dir || null, inTable: !!p.tb, tableHeader: !!p.tb && !!tableAt(doc, lo)?.header,
      img: one && one.img ? { key: one.img, alt: one.alt || '' } : null, painter: !!st.current.painter };
  };
  // the format painter: the character formats in PAINT_KEYS, all of them (what the source doesn't have is cleared)
  const paintPatch = (style) => Object.fromEntries(PAINT_KEYS.map((k) => [k, style[k] === undefined ? null : style[k]]));
  st.current.paintUp = () => {
    const style = st.current.painter;
    if (!style || hi <= lo) return;
    setPainter(null);
    commit(docFormat(doc, lo, hi, paintPatch(style)), sel.a, sel.b);
  };
  if (apiRef) apiRef.current = {
    spellHit: (e) => { try { return spellHitAt(spellR, text, posFromEvent(e)); } catch (err) { return null; } },
    spellCount: () => spellR.length, selRange: () => [lo, hi], textNow: () => text, docNow: () => doc,
    replaceRange: (a, b2, s) => replace(a, b2, s, 'edit', intern(doc, typingStyle(doc, a + (b2 > a ? 1 : 0)))),
    insertText: (txt) => replace(lo, hi, txt, 'edit', styleNow()),
    insertDoc: (piece) => { const r = docInsertCaret(doc, lo, hi, piece); if (r.doc !== doc) commit(r.doc, r.caret, r.caret); },
    replaceDoc: (d, caret = null) => { const c = caret == null ? Math.min(sel.b, d.text.length) : caret; commit(d, c, c); },
    insertImage: (key) => { const d = docEdit(doc, lo, hi, OBJ, intern(doc, { ...typingStyle(doc, lo), img: key })); commit(d, lo + 1, lo + 1); },
    select: (a, b = a) => { const n = text.length, c = (v) => Math.max(0, Math.min(n, v | 0)); take(); setSel({ a: c(a), b: c(b) }); },
    focus: () => take(), hasSelection: () => hi > lo, cut, copy, paste: () => paste(true), selectAll: () => { take(); setSel({ a: 0, b: text.length }); },
    toggle, format, link: setLink, linkAt: () => (lo === hi ? linkAt(lo) : { a: lo, b: hi, text: text.slice(lo, hi), href: rangeValue(doc, lo, hi, 'a') || '' }),
    list: (kind) => paraOp((d, a2, b2) => toggleList(d, a2, b2, kind)), quote: () => paraOp(toggleQuote),
    indent: (by) => paraOp((d, a2, b2) => indentDoc(d, a2, b2, by)),
    align: (al) => paraOp((d, a2, b2) => docPara(d, a2, b2, (p) => { if (al === 'start') delete p.al; else p.al = al; return p; })),
    heading: (n) => paraOp((d, a2, b2) => docPara(d, a2, b2, (p) => { if (!n || p.hd === n) delete p.hd; else { p.hd = n; delete p.l; } return p; })),
    clearFormat: () => { if (hi > lo) commit(docFormat(doc, lo, hi, { b: null, i: null, u: null, s: null, c: null, h: null, f: null, z: null, sub: null, sup: null }), sel.a, sel.b); st.current.pending = null; },
    state: stateNow, undo, redo,
    // a size up or down among the steps (richdoc.js SIZE_STEPS), from whatever the selection has
    grow: (by) => { const cur = lo === hi ? ({ ...typingStyle(doc, lo), ...(st.current.pending || {}) }).z : (rangeValue(doc, lo, hi, 'z') ?? styleOf(doc, lo).z); format({ z: sizeStep(cur || 'normal', by) }); },
    lineSpacing: (v) => { if (LINE_SPACINGS.includes(v)) paraOp((d, a2, b2) => docPara(d, a2, b2, (p) => { if (v === 1) delete p.ls; else p.ls = v; return p; })); },
    direction: (v) => paraOp((d, a2, b2) => docPara(d, a2, b2, (p) => { if (v === 'ltr' || v === 'rtl') p.dir = v; else delete p.dir; return p; })),
    // tables: false when it can't be done here (inside a table, past 20 columns or 200 rows, not in a table)
    insertTable: (r, c, opts) => { const res = docInsertTable(doc, hi, r, c, opts || {}); if (!res) return false; commit(res.doc, res.caret); return true; },
    tableOp: tableDo, table: tableHere,
    // the format painter: copyFormat() gives the caret's character formats (the selection's first character's, with one);
    // applyFormat(style) puts them on the selection, or with none waits for the next one made with the mouse
    // (applyFormat(null) gives up). armFormat(style) always waits for the next selection made with the mouse, also when
    // the format was copied from a selection: the ribbon's Copy formatting, one press as in a word processor. While it
    // waits, state().painter is true and Escape gives up.
    copyFormat: () => { const src = lo === hi ? { ...typingStyle(doc, lo), ...(st.current.pending || {}) } : styleOf(doc, lo); return Object.fromEntries(PAINT_KEYS.filter((k) => src[k] !== undefined).map((k) => [k, src[k]])); },
    applyFormat: (style) => {
      if (!style) { setPainter(null); return; }
      if (hi > lo) { setPainter(null); commit(docFormat(doc, lo, hi, paintPatch(style)), sel.a, sel.b); return; }
      setPainter(style);
    },
    armFormat: (style) => setPainter(style),
    // the description of the selected picture (one picture selected: fmt.img)
    imageAlt: (alt) => { if (hi !== lo + 1 || text[lo] !== OBJ || !styleOf(doc, lo).img) return false; commit(docFormat(doc, lo, hi, { alt: String(alt || '').trim() || null }), sel.a, sel.b); return true; },
  };
  // also at every change of the format painter (armed, applied, given up: paintRev), so the toolbar's state
  // (state().painter) follows it
  useEffect(() => { onSel?.(lo, hi); }, [lo, hi, doc, paintRev]);
  useEffect(() => {
    if (!focus) return undefined;
    ime.attach(token, () => st.current.caret(), { inline: true, words: 'keep' });
    const id = setInterval(() => setBlink((v) => !v), 530);
    return () => { clearInterval(id); ime.detach(token); };
  }, [focus]);
  useEffect(() => { if (autoFocus) take(); return () => releaseTextFocus(token); }, []);

  // ---- mouse ----
  const drag = useRef(null);
  const clicks = useRef({ t: 0, n: 0 });
  const posFromEvent = (e) => {
    const [ax, ay] = lord.getLayout(area.current.id);
    return offAt(e.x - ax - padding, e.y - ay - padding + scroll);
  };
  // the picture under the pointer (its offset), or -1
  const imgAt = (e) => {
    const [ax, ay] = lord.getLayout(area.current.id);
    const x = e.x - ax - padding, y = e.y - ay - padding + scroll;
    const r = rowAt(x, y), row = rows[r];
    if (!row || y < row.y || y >= row.y + row.h) return -1;
    let w = row.x0;
    for (let i = row.start; i < row.end; i++) {
      const a2 = advIn(r, i);
      if (text[i] === OBJ && styleOf(doc, i).img && x >= w && x < w + a2) return i;
      w += a2;
    }
    return -1;
  };
  const onMouseDown = (e) => {
    take();
    const p = posFromEvent(e);
    st.current.pending = null;
    st.current.auto = null;
    if (e.button === 2) { if (p < lo || p > hi) setSel({ a: p, b: p }); return; }
    const now = Date.now(), c = clicks.current;
    c.n = now - c.t < 400 ? c.n + 1 : 1;
    c.t = now;
    if (c.n === 2) {
      let a = p, b2 = p;
      while (a > 0 && WORD.test(text[a - 1])) a--;
      while (b2 < text.length && WORD.test(text[b2])) b2++;
      setSel({ a, b: b2 });
      setTimeout(() => st.current.paintUp?.(), 0);
      return;
    }
    if (c.n >= 3) { setSel({ a: lineStart(p), b: lineEnd(p) }); setTimeout(() => st.current.paintUp?.(), 0); return; }
    const im = e.shift ? -1 : imgAt(e);
    if (im >= 0) { setSel({ a: im, b: im + 1 }); return; }           // a press on a picture selects it
    setSel((x) => (e.shift ? { a: x.a, b: p } : { a: p, b: p }));
    drag.current = { anchor: e.shift ? sel.a : p };
  };
  useEffect(() => {
    const offMove = addListener('pointermove', (e) => { if (drag.current && area.current) setSel({ a: drag.current.anchor, b: posFromEvent(e) }); });
    const offUp = addListener('pointerup', () => { if (drag.current) setTimeout(() => st.current.paintUp?.(), 0); drag.current = null; });
    return () => { offMove(); offUp(); };
  });
  const onWheel = (e) => setScroll((s) => Math.max(0, Math.min(Math.max(0, totalH - st.current.h + padding * 2 + 20), s + e.deltaY)));

  // ---- drawing ----
  const viewH = dims.h;
  let first = 0;
  while (first < rows.length - 1 && rows[first].y + rows[first].h < scroll - 40) first++;
  let last = first;
  while (last < rows.length - 1 && rows[last].y < scroll + viewH + 40) last++;
  const out = [];
  const selRects = [];
  // list numbers: each numbered item's number, counted per level
  const numbers = new Map();
  {
    const cnt = [];
    doc.paras.forEach((p, li) => {
      if (p.l !== 'ol') { if (!p.l) cnt.length = 0; else cnt.length = Math.min(cnt.length, (p.d || 0)); return; }
      const lvl = p.d || 0;
      cnt.length = lvl + 1;
      cnt[lvl] = (cnt[lvl] || 0) + 1;
      numbers.set(li, cnt[lvl]);
    });
  }
  // a table's cells: their borders, and a tint behind a header row
  const headTint = /^#[0-9a-f]{6}$/i.test(colors.dim || '') ? `${colors.dim}26` : 'transparent';
  cellBoxes.forEach((c, i) => {
    if (c.y + c.h < scroll - 40 || c.y > scroll + viewH + 40) return;
    out.push(<View key={`cb${i}`} style={{ position: 'absolute', left: padding + c.x, top: padding + c.y - scroll, width: c.w + 1, height: c.h + 1, borderWidth: 1,
      borderColor: colors.tableBorder || colors.quoteBar || colors.dim, backgroundColor: c.th ? headTint : 'transparent' }} />);
  });
  for (let r = first; r <= last; r++) {
    const row = rows[r];
    const p = rowParas(r);
    const y = padding + row.y - scroll;
    if (hi > lo && row.end >= lo && row.start <= hi) {
      const a = Math.max(lo, row.start), b2 = Math.min(hi, row.end);
      const x0 = row.x0 + span(r, row.start, a);
      const x1 = row.x0 + span(r, row.start, b2) + (hi > row.end ? 6 : 0);
      if (x1 > x0) selRects.push(<View key={`s${r}`} style={{ position: 'absolute', left: padding + x0, top: y, width: x1 - x0, height: row.h, backgroundColor: colors.selection }} />);
    }
    if (p.q) out.push(<View key={`q${r}`} style={{ position: 'absolute', left: padding + (p.d || 0) * INDENT + 2, top: y, width: 3, height: row.h, borderRadius: 1, backgroundColor: colors.quoteBar || colors.dim }} />);
    if (p.l && row.first) {
      const lvl = p.d || 0;
      const mark = p.l === 'ol' ? `${numbers.get(row.line) || 1}.` : ['•', '◦', '▪'][lvl % 3];
      const z = fullZ(styleOf(doc, row.start), p);
      out.push(<Text key={`m${r}`} style={{ position: 'absolute', left: padding + lvl * INDENT + (p.q ? QUOTE_IN : 0), width: LIST_IN - 4, top: y + row.h - z * 1.3 - (row.h - row.top * 1.3) / 2,
        fontSize: z, color: colors.dim, textAlign: 'end', whiteSpace: 'nowrap' }}>{mark}</Text>);
    }
    const bottom = y + row.h - (row.h - row.top * 1.3) / 2;
    for (let a = row.start; a < row.end;) {
      const s = styleOf(doc, a);
      const x = row.x0 + span(r, row.start, a);
      if (s.img && text[a] === OBJ) {
        const bx = imgBox(s.img, row.room);
        out.push(<View key={`i${a}`} style={{ position: 'absolute', left: padding + x, top: y + row.h - bx.h - 3, width: bx.w, height: bx.h }}>{renderImage ? renderImage(s.img, bx.w, bx.h) : null}</View>);
        a += 1;
        continue;
      }
      let b2 = a + 1;
      while (b2 < row.end && doc.sty[b2] === doc.sty[a] && text[b2] !== OBJ) b2++;
      const z = zOf(s, p);
      // subscript sits a little under the line, superscript near the top of a full-size letter
      const lift = s.sup ? fullZ(s, p) * 0.4 : s.sub ? -fullZ(s, p) * 0.1 : 0;
      const w = span(r, a, b2);
      const color = s.c || (s.a ? colors.link || colors.accent : p.q ? colors.dim : s.i ? colors.italic || colors.text : colors.text);
      if (s.h) out.push(<View key={`h${a}`} style={{ position: 'absolute', left: padding + x, top: bottom - z * 1.3 - lift, width: w, height: z * 1.3, backgroundColor: s.h, borderRadius: 2 }} />);
      const ts = { position: 'absolute', left: padding + x, top: bottom - z * 1.3 - lift, fontSize: z, whiteSpace: 'nowrap', color };
      if (s.b || p.hd || p.th) ts.fontWeight = 700;
      if (s.f === 'mono') ts.fontFamily = 'monospace';
      else if (s.f === 'brand') ts.fontFamily = 'brand';
      out.push(<Text key={`t${a}`} style={ts}>{text.slice(a, b2).replace(/\t/g, '    ')}</Text>);
      if (s.u || s.a) out.push(<View key={`u${a}`} style={{ position: 'absolute', left: padding + x, top: bottom - z * 0.12 - lift, width: w, height: 1, backgroundColor: color }} />);
      if (s.s) out.push(<View key={`x${a}`} style={{ position: 'absolute', left: padding + x, top: bottom - z * 0.68 - lift, width: w, height: 1, backgroundColor: color }} />);
      a = b2;
    }
  }
  const caretRow = rows[rowOf(sel.b)];
  const caretIdx = rowOf(sel.b);
  return (
    // (QA ws226, E4 and F3: an agent could not write a message's text; typing with keys stays refused while a person-only
    // control such as Dictate is in the window.) For a screen reader and Hands: a text area with its name and the beginning of its text; its rows stay readable. The
    // setter replaces the text through replace (one undo step, in the style typed at the start) and refuses a message
    // that holds a picture or a table: plain text can't put those back, so that one is edited with the keyboard
    <View ref={area} onMouseDown={onMouseDown} onWheel={onWheel} onContextMenu={onContextMenu} style={{ flex: 1, minHeight, overflow: 'hidden', direction: 'ltr', cursor: 'text' }}
      accessibilityRole="textarea" accessibilityLabel={label || undefined} accessibilityValue={handsEditorValue(text.split(OBJ).join(' '))} handsLines
      handsSetValue={(v) => {
        const next = handsEditorText(v);
        if (text.includes(OBJ) || next.includes(OBJ) || tablesOf(doc).length) return false;
        if (next !== text) replace(0, text.length, next, 'edit');
        return true;
      }}>
      {selRects}
      {out}
      <EditorSquiggles ranges={spellR} rows={rows} first={first} last={last} left={padding} color={squiggleColorFor(theme.mode)}
        xOf={(row, off) => { const r = rows.indexOf(row); return row.x0 + span(r, row.start, off); }} top={(r) => Math.round(padding + rows[r].y + rows[r].h - scroll) - 4} />
      {focus && blink && caretIdx >= first && caretIdx <= last && caretRow && (
        <View style={{ position: 'absolute', left: padding + xOf(sel.b) - 1, top: padding + caretRow.y - scroll + 2, width: 2, height: caretRow.h - 4, backgroundColor: colors.caret }} />
      )}
    </View>
  );
}
