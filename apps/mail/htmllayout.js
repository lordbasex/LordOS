// htmllayout.js — lays out the safe tree lord-maild's sanitizer makes from a message's HTML (server/src/mail/html.h)
// for a given width, the way mail clients lay out newsletters: the HTML table model (fixed, percentage and automatic
// column widths from each cell's narrowest and widest content, colspan, cellpadding, cellspacing, valign, row and cell
// colors filling the whole cell), tables placed by align / margin:0 auto / <center>, blocks with width, max-width and
// min-width (never wider than the pane: a 600 px newsletter shrinks to a narrower pane), images sized by their
// width/height, buttons (a link drawn as a box) as wide as their text, inline-block columns side by side (MJML), and
// the lines of each paragraph broken here with the real text measure, so a paragraph becomes one Text per line and
// style instead of one per word. Pure: no React, no lord.*; the measure comes from the caller (lord.measureText in
// Mail, an estimate in tests/mail_html_layout_test.mjs). The result is a tree of plain boxes HtmlView.jsx draws as is:
//   { k: 'v', st: {…view style}, kids: [box…], link?, row?: true }      a View (row: a table row, rendered in chunks)
//   { k: 't', txt, st: {…text style}, link?, u?, s? }                   one line's text in one style
//   { k: 'i', node, w, h, link? }                                       an image (node: the sanitizer's img)
// Nothing here can place a box outside the message: no absolute positions, no negative margins, every width
// clamped to the width given.

const DEFAULT_FS = 14;
export const LIMITS = {
  nodes: 24000,          // a tree with more nodes than this (the sanitizer's count, at most 40,000): the plain-text
  ms: 700,               // version first, with "Show full formatting"; also when the first screenful took longer
  firstChunk: 1200,      // boxes laid out and drawn at once; the table rows after them are laid out and drawn later,
  rowsPerChunk: 8,       // a few rows at a time (HtmlView's Deferred)
};

// An estimate of a text's width, for tests and when no measure is given: proportional faces average about half
// the font size per character (bold a little more, monospace 0.6).
export function estimateWidth(text, fs, bold, mono) {
  const per = mono ? 0.6 : bold ? 0.55 : 0.5;
  let n = 0;
  for (const ch of text) n += ch === ' ' ? 0.55 : /[ᄀ-ᅟ⺀-꓏가-힣豈-﫿＀-｠]/.test(ch) ? 1.8 : 1;
  return n * fs * per;
}

// a float (float:left, <table align="left">: the "ghost table" columns of Mailchimp and the hybrid builders) flows like an
// inline-block: beside the next one while they fit, under it when they don't
const isFloat = (n) => (n.t === 'blk' || n.t === 'tbl') && !!n.s?.fl;
const isInline = (n) => n.t === 'x' || n.t === 'br' || (n.t === 'img' && !n.d && !n.a) || (n.t === 'blk' && n.s?.ib) || isFloat(n);
const side = (v) => Math.max(0, Math.min(200, num(v)));
// text-transform, applied before anything is measured
function transform(x, tt) {
  if (!tt || !x) return x;
  if (tt === 'u') return x.toUpperCase();
  if (tt === 'l') return x.toLowerCase();
  return x.replace(/(^|[\s\-(¿¡"'«])(\p{L})/gu, (m, a, b) => a + b.toUpperCase());
}
const num = (v) => (typeof v === 'number' && Number.isFinite(v) ? v : 0);
const pads = (s) => (Array.isArray(s?.p) ? s.p.map((x) => Math.max(0, Math.min(200, num(x)))) : null);
const lineHeight = (s, fs) => (s?.lh ? Math.max(s.lh, 1) : s?.lm ? (fs * s.lm) / 100 : Math.round(fs * 1.3));
const clampW = (v, max) => Math.max(0, Math.min(v, max));

function rgba(hex, fallback) {
  if (typeof hex !== 'string' || hex[0] !== '#') return fallback;
  if (hex.length === 9) {
    const a = parseInt(hex.slice(7), 16) / 255;
    const n = parseInt(hex.slice(1, 7), 16);
    return `rgba(${n >> 16},${(n >> 8) & 255},${n & 255},${a.toFixed(2)})`;
  }
  return hex;
}
export { rgba };

// ---- one laid-out document ----

// env: { measure(text, fs, bold, mono) → px, fg, dim, link, italic, links: [] }
export function createLayout(doc, env) {
  const measure = env.measure || estimateWidth;
  const wcache = new Map();
  const mw = (text, fs, bold, mono) => {
    const k = `${fs}|${bold ? 1 : 0}${mono ? 1 : 0}|${text}`;
    let v = wcache.get(k);
    if (v === undefined) { v = measure(text, fs, bold, mono); wcache.set(k, v); }
    return v;
  };
  const toks = new WeakMap();        // text node → its tokens (measured once)
  const intr = new WeakMap();        // node → [min, max] content width
  const grids = new WeakMap();       // table node → its grid

  // A text run's tokens: words with the space after them (a break may follow), or the whole run when it may not wrap.
  function tokens(n) {
    let t = toks.get(n);
    if (t) return t;
    const s = n.s || {};
    const fs = s.fs || DEFAULT_FS;
    const x = transform(typeof n.x === 'string' ? n.x : '', s.tt);
    const parts = s.nr ? [x] : x.split(/(?<= )/);
    t = parts.filter((p) => p.length).map((p) => {
      const sp = p.endsWith(' ');
      const core = sp ? p.replace(/ +$/, '') : p;
      const w = mw(p, fs, s.b, s.mono);
      return { text: p, w, wcore: sp ? (core ? mw(core, fs, s.b, s.mono) : 0) : w, brk: sp };
    });
    toks.set(n, t);
    return t;
  }

  // ---- intrinsic widths: [narrowest, widest] the content can be ----

  function inlineIntr(items) {
    let min = 0, max = 0, line = 0, chunk = 0;
    for (const n of items) {
      if (n.t === 'br') { max = Math.max(max, line); line = 0; min = Math.max(min, chunk); chunk = 0; continue; }
      if (n.t === 'x') {
        for (const k of tokens(n)) {
          line += k.w;
          chunk += k.wcore;
          if (k.brk) { min = Math.max(min, chunk); chunk = 0; } else chunk += k.w - k.wcore;
        }
        continue;
      }
      const [a, b] = n.t === 'img' ? imgIntr(n) : n.t === 'tbl' ? tableIntr(n) : blockIntr(n);
      min = Math.max(min, chunk + a);
      chunk = 0;
      line += b;
    }
    return [Math.max(min, chunk), Math.max(max, line)];
  }

  function imgIntr(n) {
    if (n.wp) return [0, 0];
    let w = num(n.w) || (n.h ? num(n.h) : 60);
    if (n.mw) w = Math.min(w, num(n.mw));
    return [w, w];
  }

  function listIntr(nodes) {
    let min = 0, max = 0, inl = [];
    const flush = () => { if (inl.length) { const [a, b] = inlineIntr(inl); min = Math.max(min, a); max = Math.max(max, b); inl = []; } };
    for (const n of nodes || []) {
      if (isInline(n)) { inl.push(n); continue; }
      flush();
      const [a, b] = n.t === 'img' ? imgIntr(n) : n.t === 'tbl' ? tableIntr(n) : n.t === 'hr' ? [0, 0] : blockIntr(n);
      min = Math.max(min, a); max = Math.max(max, b);
    }
    flush();
    return [min, max];
  }

  function boxExtra(s, mk) {
    const p = pads(s);
    return (p ? p[1] + p[3] : 0) + (s?.bw ? Math.min(8, num(s.bw)) * 2 : 0) + (s?.bl ? Math.min(8, num(s.bl)) : 0) + (s?.br ? Math.min(8, num(s.br)) : 0) + (mk ? 20 : 0);
  }

  function blockIntr(n) {
    let r = intr.get(n);
    if (r) return r;
    const s = n.s || {};
    if (n.t === 'tr' || n.t === 'td') r = listIntr(n.c);
    else if (s.w && !s.wp) { const w = Math.max(num(s.w), num(s.nw)); r = [w, w]; }
    else {
      const [a, b] = listIntr(n.c);
      const x = boxExtra(s, n.mk) + side(s.ml) + side(s.mr);
      r = [a + x, b + x];
      if (s.mw) r = [Math.min(r[0], s.mw), Math.min(r[1], s.mw)];
      if (s.nw) r = [Math.max(r[0], s.nw), Math.max(r[1], s.nw)];
    }
    intr.set(n, r);
    return r;
  }

  // the grid of a table: rows of cells with their columns, and per column the widths its cells ask for
  function grid(n) {
    let g = grids.get(n);
    if (g) return g;
    const s = n.s || {};
    const cp = Math.max(0, Math.min(30, num(n.cp)));
    const rows = (n.c || []).filter((r) => r.t === 'tr' && r.c?.length).map((r) => ({ node: r, cells: r.c.filter((c) => c.t === 'td') }));
    let ncols = 0;
    // rowspan: the columns a cell from a row above still holds are skipped by the rows under it (they stay empty
    // there: the cell is drawn in its first row), so every column keeps its place
    let held = [];                              // per column: rows it is still taken for
    for (const r of rows) {
      let k = 0;
      const gaps = [], next = held.map((v) => Math.max(0, v - 1));
      const skip = () => { const a = k; while (held[k] > 0) k++; if (k > a) gaps.push({ col: a, span: k - a }); };
      r.cells = r.cells.map((c) => {
        skip();
        const span = Math.max(1, Math.min(50, c.cs || 1));
        const o = { node: c, col: k, span };
        const rs = Math.max(1, Math.min(50, c.rs || 1));
        if (rs > 1) for (let i = k; i < k + span && i < 200; i++) next[i] = rs - 1;
        k += span;
        return o;
      });
      skip();
      r.gaps = gaps;
      held = next;
      ncols = Math.max(ncols, Math.min(k, 200));
    }
    for (const r of rows) for (const c of r.cells) {
      const cs = c.node.s || {};
      const p = pads(cs) || [cp, cp, cp, cp];
      c.pad = p;
      c.extra = p[1] + p[3] + (cs.bw ? Math.min(8, num(cs.bw)) * 2 : s.ba ? 2 : 0) + (cs.bl ? Math.min(8, num(cs.bl)) : 0) + (cs.br ? Math.min(8, num(cs.br)) : 0);
    }
    const tp = pads(s) || [0, 0, 0, 0];           // a table's own padding (it counts inside its width)
    g = { rows, ncols, cols: null, sp: Math.max(0, Math.min(30, num(s.sp))), border: s.bw ? Math.min(8, num(s.bw)) : 0, cellBorder: !!s.ba, pad: tp, padH: Math.min(120, tp[1] + tp[3]) };
    grids.set(n, g);
    return g;
  }

  // the widths each column asks for, from its cells' content: measured only when a width depends on them (a
  // one-column table of a known width, the usual 600 px newsletter body, never measures its rows)
  function metrics(n) {
    const g = grid(n);
    if (g.cols) return g;
    const { rows, ncols, sp } = g;
    const cols = Array.from({ length: ncols }, () => ({ min: 0, max: 0, fixed: 0, pct: 0 }));
    const spans = [];
    for (const r of rows) for (const c of r.cells) {
      const cs = c.node.s || {};
      const extra = c.extra;
      const [a, b] = listIntr(c.node.c);
      c.min = a + extra;
      c.max = b + extra;
      if (cs.nw) { c.min = Math.max(c.min, cs.nw); c.max = Math.max(c.max, cs.nw); }
      c.fixed = cs.w && !cs.wp ? num(cs.w) : 0;
      c.pct = cs.wp ? Math.min(100, num(cs.wp)) : 0;
      if (c.span === 1) {
        const col = cols[c.col];
        col.min = Math.max(col.min, c.min);
        col.max = Math.max(col.max, c.max, c.fixed);
        col.fixed = Math.max(col.fixed, c.fixed);
        col.pct = Math.max(col.pct, c.pct);
      } else spans.push(c);
    }
    for (const c of spans) {
      const cs = cols.slice(c.col, c.col + c.span);
      const inner = sp * (c.span - 1);
      const mins = cs.reduce((a, x) => a + x.min, 0) + inner, maxs = cs.reduce((a, x) => a + x.max, 0) + inner;
      if (c.min > mins) for (const x of cs) x.min += (c.min - mins) / c.span;
      if (Math.max(c.max, c.fixed) > maxs) for (const x of cs) x.max += (Math.max(c.max, c.fixed) - maxs) / c.span;
      if (c.fixed && c.span === cs.length && !cs.some((x) => x.fixed)) for (const x of cs) x.fixed = (c.fixed - inner) / c.span;
    }
    for (const col of cols) col.max = Math.max(col.max, col.min);
    g.cols = cols;
    return g;
  }

  function tableIntr(n) {
    let r = intr.get(n);
    if (r) return r;
    const s = n.s || {};
    const g = metrics(n);
    const chrome = g.sp * (g.cols.length + 1) + g.border * 2 + g.padH;
    const min = g.cols.reduce((a, c) => a + c.min, 0) + chrome;
    const max = g.cols.reduce((a, c) => a + Math.max(c.max, c.fixed), 0) + chrome;
    if (s.w && !s.wp) { const w = Math.max(num(s.w), min); r = [Math.min(w, s.mw || w), Math.min(w, s.mw || w)]; }
    else r = [min, s.mw ? Math.min(max, s.mw) : max];
    if (s.nw) r = [Math.max(r[0], s.nw), Math.max(r[1], s.nw)];
    intr.set(n, r);
    return r;
  }

  // ---- layout at a width ----

  let count = 0, lazyDepth = 0, lazyRows = 0;
  const box = (st, kids, extra) => { count++; return { k: 'v', st, kids, ...extra }; };

  // the width a block takes in avail: width / max-width / min-width, never wider than avail
  function usedWidth(s, avail, shrinkTo) {
    let w = s?.wp ? (avail * Math.min(100, s.wp)) / 100 : s?.w ? num(s.w) : null;
    const max = s?.mwp ? (avail * Math.min(100, s.mwp)) / 100 : s?.mw ? num(s.mw) : null;
    if (w === null && shrinkTo !== undefined) w = shrinkTo;
    if (w !== null && max !== null) w = Math.min(w, max);
    if (w === null && max !== null && max < avail) w = max;
    if (w !== null && s?.nw) w = Math.max(w, s.nw);
    if (w !== null) w = clampW(w, avail);
    return w;
  }

  // a box's own placement (margin:0 auto, align=right) first, then the one its container gives (align=center, <center>)
const place = (s, calign) => (s?.ac ? 'center' : s?.fe ? 'flex-end' : calign === 'c' ? 'center' : calign === 'e' ? 'flex-end' : 'flex-start');

  function decor(s, st) {
    if (s?.bg) st.backgroundColor = rgba(s.bg, undefined);
    if (s?.r) { st.borderRadius = Math.min(40, num(s.r)); st.overflow = 'hidden'; }
    if (s?.bw) { st.borderWidth = Math.min(8, num(s.bw)); st.borderColor = rgba(s.bc, env.dim); }
    if (s?.bt) { st.borderTopWidth = Math.min(8, num(s.bt)); st.borderTopColor = rgba(s.btc, env.dim); }
    if (s?.bl) { st.borderLeftWidth = Math.min(8, num(s.bl)); st.borderLeftColor = rgba(s.blc, env.dim); }
    if (s?.bb) { st.borderBottomWidth = Math.min(8, num(s.bb)); st.borderBottomColor = rgba(s.bbc, env.dim); }
    if (s?.br) { st.borderRightWidth = Math.min(8, num(s.br)); st.borderRightColor = rgba(s.brc, env.dim); }
    if (s?.ml) st.marginLeft = side(s.ml);
    if (s?.mr) st.marginRight = side(s.mr);
    if (s?.mt) st.marginTop = Math.min(60, num(s.mt));
    if (s?.mb) st.marginBottom = Math.min(60, num(s.mb));
    if (s?.h) st.minHeight = Math.min(2000, num(s.h));
    return st;
  }

  // children of a block: runs of inline content become paragraphs, the rest blocks
  function layList(nodes, avail, ia) {
    const out = [];
    let inl = [];
    const flush = () => { if (inl.length) { const p = layInline(inl, avail, ia); if (p) out.push(p); inl = []; } };
    for (const n of nodes || []) {
      if (isInline(n)) { inl.push(n); continue; }
      flush();
      const b = layNode(n, avail, ia);
      if (b) out.push(b);
    }
    flush();
    return out;
  }

  // ia: inherited alignment { a: text-align 's'|'c'|'e'|'j', ca: where tables and sized blocks go }
  function layNode(n, avail, ia) {
    if (n.t === 'hr') {
      // <hr size color width align>, or one drawn with CSS (border-top / height / background); else a thin rule
      const s = n.s;
      if (!s) return box({ height: 1, backgroundColor: env.dim, opacity: 0.4, marginTop: 8, marginBottom: 8, alignSelf: 'stretch' }, []);
      const line = s.bt || s.bb || s.bw;
      const color = s.bg || (s.bt ? s.btc : s.bb ? s.bbc : s.bw ? s.bc : null);
      const w = usedWidth(s, avail);
      const st = { height: Math.max(1, Math.min(40, num(s.h) || Math.min(8, num(line)) || 1)), backgroundColor: rgba(color, env.dim),
        marginTop: s.mt !== undefined ? Math.min(60, num(s.mt)) : 8, marginBottom: s.mb !== undefined ? Math.min(60, num(s.mb)) : 8 };
      if (!color) st.opacity = 0.4;
      if (w !== null) { st.width = w; st.alignSelf = s.ac || s.a === 'c' || (!s.a && ia.ca === 'c') ? 'center' : s.a === 'e' ? 'flex-end' : s.a === 's' ? 'flex-start' : 'center'; }
      else st.alignSelf = 'stretch';
      return box(st, []);
    }
    if (n.t === 'img') {
      const im = layImg(n, avail);
      const a = n.a === 'c' || ia.ca === 'c' || ia.a === 'c' ? 'center' : n.a === 'e' || ia.ca === 'e' || ia.a === 'e' ? 'flex-end' : 'flex-start';
      return box({ alignSelf: 'stretch', alignItems: a }, [im]);
    }
    if (n.t === 'tbl') return layTable(n, avail, ia);
    if (n.t === 'tr' || n.t === 'td') return box({ alignSelf: 'stretch' }, layList(n.c, avail, ia));
    return layBlock(n, avail, ia, false);
  }

  function layBlock(n, avail, ia, inline) {
    const s = n.s || {};
    let shrink;
    if (inline && !s.w && !s.wp) {                 // an inline-block (a button): as wide as its content, within avail
      const [a, b] = blockIntr(n);
      shrink = Math.min(Math.max(a, b), avail);
    }
    // margin-left / -right: the block's place and width inside what is left
    const mh = side(s.ml) + side(s.mr);
    if (mh && avail - mh >= 40) avail -= mh;
    const w = usedWidth(s, avail, shrink);
    const p = pads(s);
    const inner = Math.max(1, (w ?? avail) - boxExtra(s, n.mk));
    const kia = { a: s.a || ia.a, ca: s.ca || (s.a ? null : ia.ca) };
    const kids = layList(n.c, inner, kia);
    const st = decor(s, { flexDirection: 'column' });
    if (p) { st.paddingTop = p[0]; st.paddingRight = p[1]; st.paddingBottom = p[2]; st.paddingLeft = p[3]; }
    if (w !== null) { st.width = w; if (!inline) st.alignSelf = place(s, ia.ca); } else if (!inline) st.alignSelf = 'stretch';
    const link = n.l >= 0 ? env.links[n.l] : undefined;
    if (n.mk) {
      count++;
      const mark = { k: 't', txt: String(n.mk).slice(0, 8), st: { fontSize: DEFAULT_FS, color: env.fg, width: 14, textAlign: 'end' } };
      const body = box({ flex: 1, minWidth: 0, flexDirection: 'column' }, kids);
      return box({ ...st, flexDirection: 'row', gap: 6 }, [mark, body], { link });
    }
    return box(st, kids, { link });
  }

  function layImg(n, avail) {
    let w = n.wp ? (avail * Math.min(100, n.wp)) / 100 : num(n.w) || 0;
    let h = num(n.h) || 0;
    if (w && h && n.w && !n.wp) h = (h * w) / n.w;
    if (w && h && n.wp && n.rw) h = (h * w) / n.rw;               // height:auto with both attributes: the shape kept
    if (n.mw && w > n.mw) { if (h) h = (h * n.mw) / w; w = num(n.mw); }
    if (w > avail) { if (h) h = (h * avail) / w; w = avail; }
    if (!w) w = Math.min(n.mw || avail, h ? Math.min(avail, h) : Math.min(avail, 200));     // unknown: the picture's own size decides later
    count++;
    return { k: 'i', node: n, w, h: h || 0, avail, link: n.l >= 0 ? env.links[n.l] : undefined };
  }

  // ---- paragraphs: lines broken here ----

  function runStyle(s, link) {
    const fs = s?.fs || DEFAULT_FS;
    const st = { fontSize: fs, color: link ? (link.w ? '#e5383b' : rgba(s?.c, env.link)) : rgba(s?.c, env.fg), lineHeight: lineHeight(s, fs), whiteSpace: 'nowrap' };
    if (s?.b) st.fontWeight = 700;
    if (s?.i && !s?.c && !link) st.color = env.italic;           // the engine has no italic face: a tint, like Notes
    if (s?.mono) st.fontFamily = 'monospace';
    if (s?.bg) st.backgroundColor = rgba(s.bg, undefined);
    return st;
  }

  function layInline(items, avail, ia) {
    const lines = [];
    let line = [], lw = 0;
    const endLine = (force) => {
      // trailing spaces do not count and are not drawn
      for (let i = line.length - 1; i >= 0; i--) {
        const it = line[i];
        if (it.t !== 'w') break;
        if (it.text.endsWith(' ')) { it.text = it.text.replace(/ +$/, ''); if (!it.text) { line.splice(i, 1); continue; } }
        break;
      }
      if (line.length || force) lines.push(line);
      line = []; lw = 0;
    };
    // a chunk: what must stay on one line (words joined without a space, across runs)
    let chunk = [], cw = 0, cwFit = 0;
    const flushChunk = () => {
      if (!chunk.length) return;
      if (line.length && lw + cwFit > avail + 0.5) endLine(false);
      if (!line.length) while (chunk.length && chunk[0].t === 'w' && chunk[0].text === ' ') { cw -= chunk[0].w; chunk.shift(); }
      line.push(...chunk);
      lw += cw;
      chunk = []; cw = 0; cwFit = 0;
    };
    for (const n of items) {
      if (n.t === 'br') { flushChunk(); endLine(true); continue; }
      if (n.t === 'x') {
        const link = n.l >= 0 ? env.links[n.l] : null;
        for (const k of tokens(n)) {
          chunk.push({ t: 'w', text: k.text, w: k.w, node: n, link });
          cwFit = cw + k.wcore;
          cw += k.w;
          if (k.brk) flushChunk();
        }
        continue;
      }
      // an atomic box: an inline image or an inline-block
      // (a line may break before and after it, as browsers do around inline-blocks and images)
      flushChunk();
      const b = n.t === 'img' ? layImg(n, avail) : n.t === 'tbl' ? layTable(n, avail, ia) : layBlock(n, avail, ia, true);
      if (!b) continue;                                 // a table with no cells
      const bw = n.t === 'img' ? b.w : b.st.width ?? Math.min(blockIntr(n)[1], avail);
      chunk.push({ t: 'b', box: b, w: bw + side(n.s?.ml) + side(n.s?.mr), node: n });
      cw += bw; cwFit = cw;
      flushChunk();
    }
    flushChunk();
    endLine(false);
    if (!lines.length) return null;
    const justify = ia.a === 'c' ? 'center' : ia.a === 'e' ? 'flex-end' : 'flex-start';
    let prevLink = null;
    // a line of floats alone starts at the start edge whatever the text's alignment (a float is not text)
    const floatsOnly = (ln) => ln.length > 0 && ln.every((it) => it.t === 'b' && isFloat(it.node));
    const rows = lines.map((ln) => {
      const kids = [];
      let last = null, maxLh = 0;
      for (const it of ln) {
        if (it.t === 'b') {
          const va = isFloat(it.node) ? 't' : it.node.s?.va || (it.node.t === 'img' ? 'b' : 't');
          kids.push(it.node.t === 'img' ? it.box : { ...it.box, st: { ...it.box.st, alignSelf: va === 'm' ? 'center' : va === 'b' ? 'flex-end' : 'flex-start' } });
          last = null;
          continue;
        }
        prevLink = last ? last.link || null : prevLink;
        if (last && last.node === it.node) { last.txt += it.text; continue; }
        // the space before a link or an underlined run belongs to the text before it (no underlined gap)
        if (last && it.text === ' ' && (it.link || it.node.s?.u)) { last.txt += ' '; continue; }
        if (last && last.node.s === it.node.s && last.link === it.link && sameStyle(last.node.s, it.node.s)) { last.txt += it.text; continue; }
        const s = it.node.s;
        const st = runStyle(s, it.link);
        maxLh = Math.max(maxLh, st.lineHeight);
        count++;
        // a deceptive link starts with ⚠ (once, not on each of its lines)
        const warn = it.link?.w && it.link !== prevLink;
        last = { k: 't', txt: warn ? `⚠ ${it.text}` : it.text, st, node: it.node, link: it.link || undefined, u: !!(s?.u || (it.link && !s?.nu)), s: !!s?.st };
        kids.push(last);
      }
      for (const k of kids) if (k.k === 't') delete k.node;
      return box({ flexDirection: 'row', justifyContent: floatsOnly(ln) ? 'flex-start' : justify, alignItems: 'flex-end', minHeight: maxLh || undefined }, kids);
    });
    if (rows.length === 1) { rows[0].st.alignSelf = 'stretch'; return rows[0]; }
    return box({ flexDirection: 'column', alignSelf: 'stretch' }, rows);
  }

  function sameStyle(a, b) {
    if (a === b) return true;
    if (!a || !b) return !a && !b;
    const ka = Object.keys(a), kb = Object.keys(b);
    return ka.length === kb.length && ka.every((k) => a[k] === b[k]);
  }

  // ---- tables ----

  function distribute(cols, C) {
    const n = cols.length;
    const w = cols.map((c) => c.min);
    const sumMin = w.reduce((a, b) => a + b, 0);
    if (sumMin >= C) {                       // narrower than the content allows: every column gives up its share
      const k = sumMin > 0 ? C / sumMin : 0;
      return sumMin > 0 ? w.map((x) => x * k) : cols.map(() => C / Math.max(1, n));
    }
    let rest = C - sumMin;
    const grow = (idx, target) => {
      const want = idx.map((i) => Math.max(0, target(i) - w[i]));
      const tot = want.reduce((a, b) => a + b, 0);
      if (tot <= 0 || rest <= 0) return;
      const k = Math.min(1, rest / tot);
      idx.forEach((i, j) => { w[i] += want[j] * k; });
      rest -= tot * k;
    };
    const pct = [], fixed = [], auto = [];
    cols.forEach((c, i) => (c.pct ? pct : c.fixed ? fixed : auto).push(i));
    grow(pct, (i) => (C * cols[i].pct) / 100);
    grow(fixed, (i) => cols[i].fixed);
    grow(auto, (i) => cols[i].max);
    if (rest > 0.5) {
      const take = auto.length ? auto : fixed.length ? fixed : pct;
      const base = take.map((i) => (auto.length ? cols[i].max : w[i]));
      const tot = base.reduce((a, b) => a + b, 0);
      take.forEach((i, j) => { w[i] += tot > 0 ? (rest * base[j]) / tot : rest / take.length; });
    }
    return w;
  }

  function layTable(n, avail, ia) {
    const s = n.s || {};
    const g = grid(n);
    const ncols = g.ncols;
    if (!ncols) return null;
    const mh = side(s.ml) + side(s.mr);
    if (mh && avail - mh >= 40) avail -= mh;
    let tw = usedWidth(s, avail);
    const known = tw !== null && ncols === 1;      // one column of a known width: nothing to measure
    if (!known) {
      const [tmin, tmax] = tableIntr(n);
      // an automatic width: its content's widest, or the whole width when a column asks for a percentage
      if (tw === null) tw = g.cols.some((c) => c.pct) ? avail : Math.min(avail, Math.max(tmin, tmax));
      else tw = Math.min(avail, Math.max(tw, Math.min(tmin, avail)));
    }
    // cellspacing never takes more than a quarter of the table
    const padH = Math.min(g.padH, tw / 4);
    const sp = Math.min(g.sp, Math.max(0, (tw - g.border * 2 - padH) / (ncols + 1) / 4));
    const content = Math.max(0, tw - sp * (ncols + 1) - g.border * 2 - padH);
    const widths = known ? [content] : distribute(g.cols, content);
    const layRow = (r) => {
      const rs = r.node.s || {};
      const cells = r.cells.map((c) => {
        const cs = c.node.s || {};
        let cw = sp * (c.span - 1);
        for (let i = c.col; i < c.col + c.span && i < ncols; i++) cw += widths[i];
        const p = c.pad;
        cw = Math.min(cw, tw);
        const inner = Math.max(1, cw - c.extra);
        // a row's align (<tr align="center">, Google's mail) is its cells' unless a cell says its own
        const ra = rs.a || ia.a, rca = rs.ca || (rs.a ? null : ia.ca);
        const kia = { a: cs.a || ra, ca: cs.ca || (cs.a ? null : rca) };
        const st = decor(cs, { width: cw, flexDirection: 'column', paddingTop: p[0], paddingRight: p[1], paddingBottom: p[2], paddingLeft: p[3],
          justifyContent: cs.va === 't' ? 'flex-start' : cs.va === 'b' ? 'flex-end' : 'center' });
        if (cs.r) st.overflow = 'hidden';
        if (g.cellBorder && !cs.bw) { st.borderWidth = 1; st.borderColor = rgba(s.bc, env.dim); }
        return box(st, layList(c.node.c, inner, kia));
      });
      // the columns a rowspan above holds: an empty box of their width, in their place
      for (const gp of r.gaps || []) {
        let gw = sp * (gp.span - 1);
        for (let i = gp.col; i < gp.col + gp.span && i < ncols; i++) gw += widths[i];
        const at = r.cells.findIndex((c) => c.col > gp.col);
        cells.splice(at < 0 ? cells.length : at + (cells.length - r.cells.length), 0, box({ width: Math.max(0, gw) }, []));
      }
      // a row shorter than the grid keeps the place of its missing cells
      const lastCell = r.cells.length ? r.cells[r.cells.length - 1].col + r.cells[r.cells.length - 1].span : 0;
      const lastGap = r.gaps?.length ? r.gaps[r.gaps.length - 1].col + r.gaps[r.gaps.length - 1].span : 0;
      const used = Math.max(lastCell, lastGap);
      const st = { flexDirection: 'row', gap: sp || undefined };
      if (rs.bg) st.backgroundColor = rgba(rs.bg, undefined);
      if (rs.h) st.minHeight = Math.min(2000, num(rs.h));
      if (used < ncols) st.paddingRight = widths.slice(used).reduce((a, b) => a + b, 0) + sp * (ncols - used);
      return box(st, cells, { row: true });
    };
    // past the first screenful, a row is laid out only when HtmlView draws it, a few rows at a time
    const rows = g.rows.map((r) => {
      if (lazyDepth || count <= LIMITS.firstChunk) return layRow(r);
      const chunk = 1 + Math.floor(lazyRows++ / LIMITS.rowsPerChunk);
      let made = null;
      return { k: 'v', st: {}, kids: [], row: true, chunk, lazy: () => {
        if (!made) { lazyDepth++; try { made = layRow(r); } finally { lazyDepth--; } }
        return made;
      } };
    });
    const st = decor(s, { width: tw, flexDirection: 'column', alignSelf: place(s, ia.ca) });
    if (sp) st.gap = sp;
    if (padH || g.pad[0] || g.pad[2]) {
      const k = g.padH ? padH / g.padH : 0;
      st.paddingTop = sp + Math.min(60, g.pad[0]); st.paddingBottom = sp + Math.min(60, g.pad[2]);
      st.paddingLeft = sp + g.pad[3] * k; st.paddingRight = sp + g.pad[1] * k;
    } else if (sp) st.padding = sp;
    return box(st, rows);
  }

  return {
    // the boxes for a width (the message's own, inside the paper's padding), how many and how long it took
    at(width) {
      const t0 = Date.now();
      count = 0; lazyRows = 0;
      const avail = Math.max(40, width);
      const kids = layList(doc.blocks, avail, { a: 's', ca: null });
      const root = { k: 'v', st: { flexDirection: 'column', width: avail }, kids };
      // chunks: how many groups of rows are left to lay out and draw after the first screenful
      return { root, count: count + 1, ms: Date.now() - t0, chunks: lazyRows ? 1 + Math.floor((lazyRows - 1) / LIMITS.rowsPerChunk) : 0 };
    },
  };
}
