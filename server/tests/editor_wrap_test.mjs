// editor_wrap_test.mjs — the Text Editor's soft wrap (apps/editor/wrapmodel.js, GitHub #264): where long lines break
// at a width, the row that holds an offset, the last caret place on a row, the tokens of a row, the document's row index
// kept across edits, and a 10 000-line file indexed in a few milliseconds.
import { wrapBreaks, rowOfCol, rowSpan, caretEnd, sliceTokens, createWrapIndex } from '../../apps/editor/wrapmodel.js';

let n = 0, bad = 0;
const eq = (what, got, want) => { n++; if (JSON.stringify(got) !== JSON.stringify(want)) { bad++; console.log(`✗ ${what}\n    got  ${JSON.stringify(got)}\n    want ${JSON.stringify(want)}`); } };
const ok = (what, cond, detail = '') => { n++; if (!cond) { bad++; console.log(`✗ ${what} ${detail}`); } };

const C = 8;                                   // one cell
const opt = { cell: C, tab: 4, adv: (ch) => (/[　-鿿]/.test(ch) ? 2 * C : C) };
const rows = (s, cols) => { const b = wrapBreaks(s, cols * C, opt); return b.map((x, i) => s.slice(x, i + 1 < b.length ? b[i + 1] : s.length)); };

// breaking
eq('an empty line is one row', wrapBreaks('', 80, opt), [0]);
eq('a line that fits is one row', wrapBreaks('hello world', 11 * C, opt), [0]);
eq('at the last space that fits; the space stays on its row', rows('hello world again', 12), ['hello world ', 'again']);
eq('a space at the edge hangs', rows('hello world', 5), ['hello ', 'world']);
eq('several spaces at the edge hang together', rows('abcde   fgh', 5), ['abcde   ', 'fgh']);
eq('a word longer than the row is cut', rows('abcdefghij', 4), ['abcd', 'efgh', 'ij']);
eq('a long word after a short one', rows('ab abcdefghij', 4), ['ab ', 'abcd', 'efgh', 'ij']);
eq('trailing spaces never make an empty row', rows('abcd    ', 4), ['abcd    ']);
eq('a width under one cell still moves', rows('abc', 0), ['a', 'b', 'c']);
// the slow path (anything but printable ASCII) breaks the same way as the fast one
const ascii = 'the quick brown fox jumps over the lazy dog and keeps running far away';
for (const cols of [5, 9, 13, 20, 33]) {
  const fast = wrapBreaks(ascii, cols * C, opt);
  const slow = wrapBreaks(`${ascii}é`, cols * C, { ...opt, adv: () => C }).filter((b) => b < ascii.length);
  eq(`fast and general paths agree at ${cols} columns`, slow, fast);
}
eq('a wide character counts double', rows('漢字漢字', 4), ['漢字', '漢字']);
eq('a surrogate pair is never split', rows('😀😀😀', 2).map((r) => [...r].length), [2, 1]);
eq('a combining mark stays with its letter', rows('abécd', 3), ['abé', 'cd']);
// a tab goes to the next stop of the logical line: "\tab" is 4 + 2 cells
eq('a tab counts to its stop and is a place to break', rows('ab\tcd', 5), ['ab\t', 'cd']);
eq('a tab at the start takes four cells of the first row', rows('\tabcdefgh', 6), ['\t', 'abcdef', 'gh']);
eq('right-to-left text breaks in logical order at its spaces', rows('שלום עולם טוב', 6), ['שלום ', 'עולם ', 'טוב']);

// rows and caret places
const br = wrapBreaks('hello world again', 12 * C, opt);
eq('row of an offset', [0, 5, 11, 12, 16].map((c) => rowOfCol(br, c)), [0, 0, 0, 1, 1]);
eq('a row\'s span', [rowSpan(br, 0, 17), rowSpan(br, 1, 17)], [[0, 12], [12, 17]]);
eq('the last caret place of a row followed by another: before its last character', caretEnd(br, 0, 'hello world again'), 11);
eq('the last row: the end of the line', caretEnd(br, 1, 'hello world again'), 17);
eq('before a whole surrogate pair', caretEnd(wrapBreaks('😀😀😀', 2 * C, opt), 0, '😀😀😀'), 2);

// tokens of a row
const tk = [['const', 'keyword'], [' ', 'text'], ['value', 'name'], [' = 1;', 'text']];
eq('the tokens inside a row, cut at its edges', sliceTokens(tk, 3, 9), [['st', 'keyword'], [' ', 'text'], ['val', 'name']]);
eq('a whole token is kept as it is', sliceTokens(tk, 0, 5)[0] === tk[0], true);
eq('the rows cover the line', [0, 6, 12].map((a, i, all) => sliceTokens(tk, a, all[i + 1] ?? 16).map((x) => x[0]).join('')).join(''), 'const value = 1;');

// the index
const wrap = (s) => wrapBreaks(s, 10 * C, opt);
const idx = createWrapIndex();
let lines = ['short', 'a line that is longer than ten', '', 'x'.repeat(25)];
idx.sync(lines, 'w', wrap);
eq('rows per line', [0, 1, 2, 3].map(idx.rows), [1, 4, 1, 3]);
eq('the total', idx.total, 9);
eq('first rows', [0, 1, 2, 3, 4].map(idx.start), [0, 1, 5, 6, 9]);
eq('visual row → line and row', [0, 1, 4, 5, 6, 8, 99, -3].map((r) => idx.at(r)), [
  { l: 0, row: 0 }, { l: 1, row: 0 }, { l: 1, row: 3 }, { l: 2, row: 0 }, { l: 3, row: 0 }, { l: 3, row: 2 }, { l: 3, row: 2 }, { l: 0, row: 0 }]);
eq('offset → visual row', [idx.rowOf(1, 0), idx.rowOf(1, 10), idx.rowOf(3, 24)], [1, 2, 8]);
let calls = 0;
const counted = (s) => { calls++; return wrap(s); };
lines = ['short', 'a line that is longer than ten', 'typed', 'x'.repeat(25)];
idx.sync(lines, 'w', counted);
eq('an edit wraps only the line that changed', calls, 1);
calls = 0;
lines = ['new first line', ...lines];
idx.sync(lines, 'w', counted);
eq('a line inserted above: the lines below keep their rows', calls, 1);
eq('and the index moved with them', idx.at(idx.start(4)), { l: 4, row: 0 });
calls = 0;
idx.sync(lines, 'other width', counted);
eq('a new width wraps every line', calls, lines.length);

// a 10 000-line file: indexed once, then an edit, both quick
const big = [];
for (let i = 0; i < 10000; i++) big.push(i % 7 ? `  const value${i} = compute(${i}, "some text here", other);` : `// ${'a long comment line that goes on '.repeat(6)}`);
const w2 = (s) => wrapBreaks(s, 60 * C, opt);
const big1 = createWrapIndex();
let t0 = performance.now();
big1.sync(big, 'k', w2);
const first = performance.now() - t0;
big[5000] = `${big[5000]} edited`;
t0 = performance.now();
big1.sync(big, 'k', w2);
const again = performance.now() - t0;
ok('10 000 lines indexed under 200 ms', first < 200, `${first.toFixed(1)} ms`);
ok('an edit re-indexed under 50 ms', again < 50, `${again.toFixed(1)} ms`);
ok('the long comments wrapped', big1.total > 10000 + 1400, String(big1.total));
const mid = big1.at(big1.total / 2);
eq('the middle row maps back to itself', big1.rowOf(mid.l, big1.breaks(mid.l)[mid.row]), Math.floor(big1.total / 2));
console.log(`10k lines: ${big1.total} rows, first index ${first.toFixed(1)} ms, after an edit ${again.toFixed(1)} ms`);

console.log(bad ? `${bad} of ${n} failed` : `editor-wrap: ${n} checks passed`);
process.exit(bad ? 1 : 0);
