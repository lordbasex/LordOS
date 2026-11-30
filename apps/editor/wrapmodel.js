// wrapmodel.js — the Text Editor's soft wrap (View → Wrap Long Lines, GitHub #264), pure: tested by
// server/tests/editor_wrap_test.mjs. EditorView.jsx draws, moves the caret and maps clicks with it.
//
//   wrapBreaks(line, width, { cell, adv, tab })  where each visual row of one logical line starts: [0, b1, b2, …]
//   rowOfCol(breaks, c)                          the row (index into breaks) that holds offset c
//   rowSpan(breaks, row, len)                    [from, to) of a row in the line
//   caretEnd(breaks, row, line)                  the last caret offset on a row (see "No caret affinity" below)
//   sliceTokens(tokens, from, to)                the highlighter's tokens of one row
//   createWrapIndex()                            the rows of a whole document, kept between renders (see below)
//
// A line is broken greedily at the last space or tab that fits; the spaces stay at the end of their row (they may go
// past the edge, as in most editors) and a word longer than the row is cut between characters, never inside a
// surrogate pair or before a combining mark. Widths are the editor's own: a printable ASCII character is one cell
// (JetBrains Mono), a tab goes to the next tab stop of the LOGICAL line (so a row that starts after a tab keeps the
// stops the unwrapped line had), anything else is adv(character), lord.measureText in the editor. Breaks are offsets in
// the logical line, in logical order, so right-to-left text is cut where its logical order says and each row is
// still drawn by the text engine (bidi inside the row), as an unwrapped line was.
//
// No caret affinity: an offset equal to a break belongs to the row it starts. So the last caret place on a row that has
// another one after it is just before the row's last character (usually the space the row was broken at), and End or ↓
// stop there; a second End goes to the end of the logical line.
//
// The index keeps, per logical line, its text and its breaks for the width it was wrapped at: a sync after an edit
// wraps again only the lines whose text changed (a printable-ASCII line that fits is one regex test), a new width or
// tab size wraps them all. Rows are found by a binary search over the lines' first rows, so a 10 000-line file costs
// a few milliseconds to index and nothing to scroll; only the rows in sight are drawn.

const PRINTABLE = /^[\x20-\x7e]*$/;
const MARK = /\p{M}|[‌‍️]/u;
const isLow = (code) => code >= 0xdc00 && code <= 0xdfff;

export function wrapBreaks(line, width, { cell = 8, adv = () => cell, tab = 4 } = {}) {
  const out = [0];
  const s = String(line || '');
  if (!s.length) return out;
  const w = Math.max(cell, Number(width) || 0);            // at least one character per row
  if (PRINTABLE.test(s)) {
    const cols = Math.max(1, Math.floor(w / cell));
    let start = 0;
    while (s.length - start > cols) {
      let b;
      if (s[start + cols] === ' ') { b = start + cols; while (b < s.length && s[b] === ' ') b++; }      // spaces hang
      else { const sp = s.lastIndexOf(' ', start + cols - 1); b = sp >= start ? sp + 1 : start + cols; }
      if (b >= s.length) break;
      out.push(b);
      start = b;
    }
    return out;
  }
  let rowStart = 0, x = 0, col = 0, spaceEnd = -1, xAtSpace = 0;
  for (let i = 0; i < s.length;) {
    const cp = s.codePointAt(i), n = cp > 0xffff ? 2 : 1, ch = s[i];
    let a;
    if (ch === '\t') { const k = tab - (col % tab); a = k * cell; col += k; }
    else { a = cp >= 0x20 && cp < 0x7f ? cell : adv(String.fromCodePoint(cp)); col++; }
    const space = ch === ' ' || ch === '\t';
    const glued = MARK.test(ch) || isLow(s.charCodeAt(i));
    if (!space && !glued && x + a > w && i > rowStart) {
      let b, xb;
      if (spaceEnd > rowStart) { b = spaceEnd; xb = x - xAtSpace; } else { b = i; xb = 0; }
      out.push(b);
      rowStart = b; x = xb; spaceEnd = -1;
    }
    x += a;
    i += n;
    if (space) { spaceEnd = i; xAtSpace = x; }
  }
  return out;
}

export function rowOfCol(breaks, c) {
  let lo = 0, hi = breaks.length - 1;
  while (lo < hi) { const mid = (lo + hi + 1) >> 1; if (breaks[mid] <= c) lo = mid; else hi = mid - 1; }
  return lo;
}

export const rowSpan = (breaks, row, len) => [breaks[row] ?? 0, row + 1 < breaks.length ? breaks[row + 1] : len];

export function caretEnd(breaks, row, line) {
  const [from, to] = rowSpan(breaks, row, line.length);
  if (row + 1 >= breaks.length) return to;
  const back = to - 1 > from && isLow(line.charCodeAt(to - 1)) ? 2 : 1;
  return Math.max(from, to - back);
}

// tokens are [[text, type], …] covering the whole line; the result covers [from, to)
export function sliceTokens(tokens, from, to) {
  const out = [];
  let at = 0;
  for (const tk of tokens) {
    const a = at, b = at + tk[0].length;
    at = b;
    if (b <= from || a >= to) continue;
    out.push(a >= from && b <= to ? tk : [tk[0].slice(Math.max(0, from - a), Math.min(tk[0].length, to - a)), tk[1]]);
  }
  return out;
}

export function createWrapIndex() {
  let texts = [], brk = [], starts = new Int32Array(1), key = '';
  const idx = {
    // lines: the document's lines; wrap(line) → breaks at the current width; k: width and tab size (a change wraps all)
    sync(lines, k, wrap) {
      if (k !== key) { texts = []; brk = []; key = k; }
      const n = lines.length;
      const nt = new Array(n), nb = new Array(n);
      // an edit that inserts or removes lines shifts the rest: match the unchanged tail from the end too
      const shift = n - texts.length;
      for (let i = 0; i < n; i++) {
        const s = lines[i];
        if (texts[i] === s) { nt[i] = s; nb[i] = brk[i]; continue; }
        const j = i - shift;
        if (shift && j >= 0 && j < texts.length && texts[j] === s) { nt[i] = s; nb[i] = brk[j]; continue; }
        nt[i] = s; nb[i] = wrap(s);
      }
      texts = nt; brk = nb;
      starts = new Int32Array(n + 1);
      for (let i = 0; i < n; i++) starts[i + 1] = starts[i] + nb[i].length;
      return idx;
    },
    get total() { return starts[starts.length - 1]; },
    get lineCount() { return texts.length; },
    breaks: (l) => brk[l] || [0],
    start: (l) => starts[Math.max(0, Math.min(texts.length, l))],
    rows: (l) => (brk[l] ? brk[l].length : 1),
    rowOf: (l, c) => starts[l] + rowOfCol(brk[l] || [0], c),
    // the logical line and its row at visual row r (clamped to the document)
    at(r) {
      const n = texts.length;
      if (!n) return { l: 0, row: 0 };
      const v = Math.max(0, Math.min(starts[n] - 1, Math.floor(r)));
      let lo = 0, hi = n - 1;
      while (lo < hi) { const mid = (lo + hi + 1) >> 1; if (starts[mid] <= v) lo = mid; else hi = mid - 1; }
      return { l: lo, row: v - starts[lo] };
    },
  };
  return idx;
}
