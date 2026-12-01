// RichEditor — Mail's rich text editor (Mail roadmap stage 2): what you see is what is sent, with no marks in the text.
// It draws and edits a richdoc.js document: bold, italic, underline, strike, colors, highlight, fonts, sizes, links,
// lists, quotes, indents, headings, alignment and inline pictures. Like BodyEditor (the Markdown mode) it draws its own
// rows, so it has its own caret, selection, undo, clipboard, the spell checker's wavy lines and autocorrect.
//
// The engine has no italic face: italic text is drawn in a tint (the HTML that is sent has real <i>). The editor's mouse
// x is left to right (direction: 'ltr'), as BodyEditor's.
import { View, Text, ime, clipboard, takeTextFocus, keepTextFocus, releaseTextFocus, textFocusOwner, addListener, requestPermission, useTheme, useEditorSpell, EditorSquiggles, squiggleColorFor, spellHitAt } from '@lordos/sdk';
import { useEffect, useRef, useState } from 'react';
import {
  docEdit, docFormat, intern, typingStyle, rangeHas, rangeValue, toggleList, toggleQuote, indent as indentDoc, docPara, docSlice, docInsert,
  paraRanges, styleOf, lineOf, OBJ, SIZE_PX, HEADING_PX, normalizeHref,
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

// copy inside the editor keeps the formatting: the last copied piece, used when the clipboard still holds its text
let richClip = null;

export function RichEditor({ doc, onChange, colors, apiRef, autoFocus, padding = 14, spellCheck = true, onContextMenu, imgs = {}, renderImage,
  onPasteImage, onLinkRequest, autocorrect = null, onSel, onEscape, minHeight = 0, onCommand }) {
  const area = useRef(null);
  const token = useRef({}).current;
  const st = useRef({ undo: [], redo: [], last: 0, w: 300, h: 200, pending: null, auto: null });
  const [sel, setSel] = useState({ a: 0, b: 0 });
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
  const sizeAt = (i, p) => (p.hd ? HEADING_PX[p.hd] : SIZE_PX[styleOf(doc, i).z] || 14);
  const weightAt = (s, p) => (s.b || p.hd ? 700 : 400) + (FAMILY_W[s.f] || 0);
  const imgBox = (key, room) => {
    const m = imgs[key] || {};
    let w = m.w || 120, h = m.h || 60;
    const max = Math.min(room, IMG_MAX);
    if (w > max) { h = (h * max) / w; w = max; }
    return { w: Math.max(8, w), h: Math.max(8, h) };
  };
  const rows = [];
  {
    let y = 0;
    lines.forEach(([ls, le], li) => {
      const p = doc.paras[li] || {};
      const left = (p.d || 0) * INDENT + (p.l ? LIST_IN : 0) + (p.q ? QUOTE_IN : 0);
      const room = Math.max(40, avail - left);
      const base = p.hd ? HEADING_PX[p.hd] : 14;
      const adv = (i) => {
        const s = styleOf(doc, i);
        if (s.img && text[i] === OBJ) return imgBox(s.img, room).w;
        return cw(text[i], sizeAt(i, p), weightAt(s, p));
      };
      const push = (a, b, w) => {
        let h = base * LH, top = base;
        for (let i = a; i < b; i++) {
          const s = styleOf(doc, i);
          if (s.img && text[i] === OBJ) { const bx = imgBox(s.img, room); h = Math.max(h, bx.h + 6); } else { const z = sizeAt(i, p); top = Math.max(top, z); h = Math.max(h, z * LH); }
        }
        const x0 = left + (p.al === 'center' ? (room - w) / 2 : p.al === 'end' ? room - w : 0);
        rows.push({ start: a, end: b, line: li, y, h, x0: Math.max(left, x0), top, first: a === ls });
        y += h;
      };
      if (ls === le) { push(ls, ls, 0); return; }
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
    });
  }
  const totalH = rows.length ? rows[rows.length - 1].y + rows[rows.length - 1].h : 20;
  const rowParas = (r) => doc.paras[rows[r].line] || {};
  const advIn = (r, i) => {
    const p = rowParas(r);
    const s = styleOf(doc, i);
    if (s.img && text[i] === OBJ) return imgBox(s.img, Math.max(40, avail - rows[r].x0)).w;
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
  const rowAtY = (y) => { for (let r = 0; r < rows.length; r++) if (y < rows[r].y + rows[r].h) return r; return rows.length - 1; };
  const offAt = (x, y) => {
    const r = Math.max(0, rowAtY(y));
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
  const commit = (next, a, b = a, kind = 'edit') => {
    pushUndo(kind);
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
    format({ [k]: !on });
  };
  const paraOp = (fn) => commit(fn(doc, lo, hi), sel.a, sel.b);

  const newline = () => {
    const li = lineOf(doc, lo);
    const p = doc.paras[li] || {};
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
    if (richClip && richClip.text === txt) { commit(docInsert(doc, lo, hi, richClip.piece), lo + txt.length, lo + txt.length); return; }
    replace(lo, hi, txt, 'edit', styleNow());
  };
  const copy = () => {
    if (hi <= lo) return;
    const piece = docSlice(doc, lo, hi);
    const plain = text.slice(lo, hi).replace(/￼/g, '');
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
    const vert = (dir) => {
      const r = rowOf(sel.b) + dir;
      const goal = st.current.goal ?? xOf(sel.b);
      if (r < 0) return 0;
      if (r >= rows.length) return text.length;
      const off = offAt(goal, rows[r].y + 1);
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
      case 'Delete': return lo === hi ? replace(lo, nextChar(lo), '', 'type') : replace(lo, hi, '', 'edit');
      case 'Enter': return newline();
      case 'Tab': {
        const p = doc.paras[lineOf(doc, lo)] || {};
        if (p.l || hi > lo) return paraOp((d, a2, b2) => indentDoc(d, a2, b2, e.shift ? -1 : 1));
        return insertTyped('    ');
      }
      case 'Escape': if (hi > lo) return setSel({ a: sel.b, b: sel.b }); return onEscape?.();
      default: break;
    }
    if (e.char && !e.ctrl && !e.meta && e.char >= ' ') insertTyped(e.char);
    return undefined;
  };

  st.current.onKey = onKey;
  st.current.paste = pasteNow;
  st.current.docNow = doc;
  st.current.caretNow = sel.b;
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
    return { b: !!v('b'), i: !!v('i'), u: !!v('u'), s: !!v('s'), c: v('c'), h: v('h'), f: v('f') || 'sans', z: v('z') || 'normal', a: lo === hi ? linkAt(lo)?.href : v('a'),
      l: p.l, q: !!p.q, al: p.al || 'start', hd: p.hd || 0 };
  };
  if (apiRef) apiRef.current = {
    spellHit: (e) => { try { return spellHitAt(spellR, text, posFromEvent(e)); } catch (err) { return null; } },
    spellCount: () => spellR.length, selRange: () => [lo, hi], textNow: () => text, docNow: () => doc,
    replaceRange: (a, b2, s) => replace(a, b2, s, 'edit', intern(doc, typingStyle(doc, a + (b2 > a ? 1 : 0)))),
    insertText: (txt) => replace(lo, hi, txt, 'edit', styleNow()),
    insertDoc: (piece) => { const d = docInsert(doc, lo, hi, piece); commit(d, lo + piece.text.length, lo + piece.text.length); },
    replaceDoc: (d, caret = null) => { const c = caret == null ? Math.min(sel.b, d.text.length) : caret; commit(d, c, c); },
    insertImage: (key) => { const d = docEdit(doc, lo, hi, OBJ, intern(doc, { ...typingStyle(doc, lo), img: key })); commit(d, lo + 1, lo + 1); },
    focus: () => take(), hasSelection: () => hi > lo, cut, copy, paste: () => paste(true), selectAll: () => { take(); setSel({ a: 0, b: text.length }); },
    toggle, format, link: setLink, linkAt: () => (lo === hi ? linkAt(lo) : { a: lo, b: hi, text: text.slice(lo, hi), href: rangeValue(doc, lo, hi, 'a') || '' }),
    list: (kind) => paraOp((d, a2, b2) => toggleList(d, a2, b2, kind)), quote: () => paraOp(toggleQuote),
    indent: (by) => paraOp((d, a2, b2) => indentDoc(d, a2, b2, by)),
    align: (al) => paraOp((d, a2, b2) => docPara(d, a2, b2, (p) => { if (al === 'start') delete p.al; else p.al = al; return p; })),
    heading: (n) => paraOp((d, a2, b2) => docPara(d, a2, b2, (p) => { if (!n || p.hd === n) delete p.hd; else { p.hd = n; delete p.l; } return p; })),
    clearFormat: () => { if (hi > lo) commit(docFormat(doc, lo, hi, { b: null, i: null, u: null, s: null, c: null, h: null, f: null, z: null }), sel.a, sel.b); st.current.pending = null; },
    state: stateNow, undo, redo,
  };
  useEffect(() => { onSel?.(lo, hi); }, [lo, hi, doc]);
  useEffect(() => {
    if (!focus) return undefined;
    ime.attach(token, () => st.current.caret(), { inline: true });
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
      return;
    }
    if (c.n >= 3) { setSel({ a: lineStart(p), b: lineEnd(p) }); return; }
    setSel((x) => (e.shift ? { a: x.a, b: p } : { a: p, b: p }));
    drag.current = { anchor: e.shift ? sel.a : p };
  };
  useEffect(() => {
    const offMove = addListener('pointermove', (e) => { if (drag.current && area.current) setSel({ a: drag.current.anchor, b: posFromEvent(e) }); });
    const offUp = addListener('pointerup', () => { drag.current = null; });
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
      const z = p.hd ? HEADING_PX[p.hd] : SIZE_PX[styleOf(doc, row.start).z] || 14;
      out.push(<Text key={`m${r}`} style={{ position: 'absolute', left: padding + lvl * INDENT + (p.q ? QUOTE_IN : 0), width: LIST_IN - 4, top: y + row.h - z * 1.3 - (row.h - row.top * 1.3) / 2,
        fontSize: z, color: colors.dim, textAlign: 'end', whiteSpace: 'nowrap' }}>{mark}</Text>);
    }
    const bottom = y + row.h - (row.h - row.top * 1.3) / 2;
    for (let a = row.start; a < row.end;) {
      const s = styleOf(doc, a);
      const x = row.x0 + span(r, row.start, a);
      if (s.img && text[a] === OBJ) {
        const bx = imgBox(s.img, Math.max(40, avail - row.x0));
        out.push(<View key={`i${a}`} style={{ position: 'absolute', left: padding + x, top: y + row.h - bx.h - 3, width: bx.w, height: bx.h }}>{renderImage ? renderImage(s.img, bx.w, bx.h) : null}</View>);
        a += 1;
        continue;
      }
      let b2 = a + 1;
      while (b2 < row.end && doc.sty[b2] === doc.sty[a] && text[b2] !== OBJ) b2++;
      const z = p.hd ? HEADING_PX[p.hd] : SIZE_PX[s.z] || 14;
      const w = span(r, a, b2);
      const color = s.c || (s.a ? colors.link || colors.accent : p.q ? colors.dim : s.i ? colors.italic || colors.text : colors.text);
      if (s.h) out.push(<View key={`h${a}`} style={{ position: 'absolute', left: padding + x, top: bottom - z * 1.3, width: w, height: z * 1.3, backgroundColor: s.h, borderRadius: 2 }} />);
      const ts = { position: 'absolute', left: padding + x, top: bottom - z * 1.3, fontSize: z, whiteSpace: 'nowrap', color };
      if (s.b || p.hd) ts.fontWeight = 700;
      if (s.f === 'mono') ts.fontFamily = 'monospace';
      else if (s.f === 'brand') ts.fontFamily = 'brand';
      out.push(<Text key={`t${a}`} style={ts}>{text.slice(a, b2).replace(/\t/g, '    ')}</Text>);
      if (s.u || s.a) out.push(<View key={`u${a}`} style={{ position: 'absolute', left: padding + x, top: bottom - z * 0.12, width: w, height: 1, backgroundColor: color }} />);
      if (s.s) out.push(<View key={`x${a}`} style={{ position: 'absolute', left: padding + x, top: bottom - z * 0.68, width: w, height: 1, backgroundColor: color }} />);
      a = b2;
    }
  }
  const caretRow = rows[rowOf(sel.b)];
  const caretIdx = rowOf(sel.b);
  return (
    <View ref={area} onMouseDown={onMouseDown} onWheel={onWheel} onContextMenu={onContextMenu} style={{ flex: 1, minHeight, overflow: 'hidden', direction: 'ltr', cursor: 'text' }}>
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
