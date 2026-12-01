// The compose ribbon's Insert group (apps/mail/quickpartsmodel.js, emojimodel.js, emojidata.js), from server/:
// node tests/mail_ribbon_insert_test.mjs
import assert from 'node:assert/strict';
import { normalizeInsert, partProblem, addPart, renamePart, removePart, movePart, partDoc, partPreview, pushRecent, cellTable, cellLit, clampTable, digits,
  QP_MAX, QP_BYTES, QP_NAME, RECENT_MAX, TABLE_ROWS, TABLE_COLS, GRID } from '../../apps/mail/quickpartsmodel.js';
import { searchEmoji, emojiName, emojiOf, emojiInfo, nameLang, fold, EMOJI_COUNT } from '../../apps/mail/emojimodel.js';
import { EMOJI } from '../../apps/mail/emojidata.js';
import { docFromText, docFormat, docSlice, docToText, rangeHas, emptyDoc, docSerialize } from '../../apps/mail/richdoc.js';

let n = 0;
const eq = (a, b, m) => { assert.deepEqual(a, b, m); n++; };
const ok = (c, m) => { assert.ok(c, m); n++; };
let seed = 7;
const rnd = () => { seed = (seed * 16807) % 2147483647; return seed / 2147483647; };

// ---- quick parts ----
const empty = normalizeInsert(null);
eq(empty, { v: 1, parts: [], recent: [] }, 'nothing yet');
eq(normalizeInsert('x'), empty, 'a string is nothing');
eq(normalizeInsert([1, 2]), empty, 'an array is nothing');

const doc = docFormat(docFromText('Kind regards,\nAna Souza'), 0, 4, { b: true });
eq(partProblem(empty, null), 'empty', 'no selection');
eq(partProblem(empty, emptyDoc()), 'empty', 'an empty piece');
eq(partProblem(empty, docFromText('  \n ')), 'empty', 'only spaces');
eq(partProblem(empty, doc), null, 'a piece can be saved');

let st = addPart(empty, '  Closing\nline ', doc, rnd);
eq(st.parts.length, 1, 'saved');
eq(st.parts[0].name, 'Closing line', 'the name on one line, trimmed');
ok(/^[a-z0-9]{8}$/.test(st.parts[0].id), 'an id of ours');
const back = partDoc(st, st.parts[0].id);
eq(docToText(back), 'Kind regards,\nAna Souza', 'the text comes back');
ok(rangeHas(back, 0, 4, 'b', true) && !rangeHas(back, 5, 8, 'b', true), 'with its formatting');
eq(partPreview(st.parts[0], 12), 'Kind regards', 'a one-line preview');
eq(partDoc(st, 'nope1234'), null, 'an unknown id');
eq(addPart(st, 'x', emptyDoc(), rnd), st, 'an empty piece is not kept');

st = addPart(st, '', docFromText('Second part of text that is long enough to cut'), rnd);
eq(st.parts[1].name, 'Second part of text that is lo', 'unnamed: the start of its text');
st = addPart(st, 'x'.repeat(200), docFromText('third'), rnd);
eq(st.parts[2].name.length, QP_NAME, 'a name is cut');
const ids = st.parts.map((p) => p.id);
eq(new Set(ids).size, 3, 'ids differ');

eq(renamePart(st, ids[0], 'Bye').parts[0].name, 'Bye', 'renamed');
eq(renamePart(st, ids[0], '   ').parts[0].name, 'Closing line', 'an empty name keeps the old one');
eq(renamePart(st, 'nope1234', 'x'), st, 'renaming an unknown one changes nothing');
eq(movePart(st, ids[0], 1).parts.map((p) => p.id), [ids[1], ids[0], ids[2]], 'moved down');
eq(movePart(st, ids[2], -1).parts.map((p) => p.id), [ids[0], ids[2], ids[1]], 'moved up');
eq(movePart(st, ids[0], -1), st, 'the first can\'t go up');
eq(movePart(st, ids[2], 1), st, 'the last can\'t go down');
eq(movePart(st, 'nope1234', 1), st, 'an unknown one doesn\'t move');
eq(removePart(st, ids[1]).parts.map((p) => p.id), [ids[0], ids[2]], 'removed');

// the file is read again, never trusted
const round = normalizeInsert(JSON.parse(JSON.stringify(st)));
eq(round, st, 'a saved file reads back the same');
const dirty = normalizeInsert({ parts: [
  st.parts[0], st.parts[0],                                  // twice
  { id: '../../etc', name: 'x', doc: st.parts[0].doc },      // not an id of ours
  { id: 'abcdef12', name: 'x' },                             // no piece: an empty one
  null, 'text', 7,
  { id: 'abcdef34', name: 5, doc: st.parts[1].doc },
], recent: ['😀', '😀', 'a', '<b>', 5, null, '❤️', 'x'.repeat(40), '\u0000'] });
eq(dirty.parts.map((p) => p.id), [ids[0], 'abcdef12', 'abcdef34'], 'what is not a part is dropped');
eq(docToText(partDoc(dirty, 'abcdef12')), '', 'a part with no piece reads as empty');
eq(dirty.parts[2].name, '5', 'a name is always text');
eq(dirty.recent, ['😀', '❤️'], 'recent: emoji only, once each');

// limits
let full = empty;
for (let i = 0; i < QP_MAX + 5; i++) full = addPart(full, `p${i}`, docFromText(`text ${i}`), rnd);
eq(full.parts.length, QP_MAX, `at most ${QP_MAX} parts`);
eq(partProblem(full, doc), 'full', 'full says so');
const many = { parts: [...full.parts, ...full.parts.map((p, i) => ({ ...p, id: `zz${String(i).padStart(6, '0')}` }))] };
eq(normalizeInsert(many).parts.length, QP_MAX, 'a longer file is cut on load');
const big = docFromText('a'.repeat(QP_BYTES));
eq(partProblem(empty, big), 'big', 'too large');
eq(addPart(empty, 'big', big, rnd), empty, 'and not kept');
eq(normalizeInsert({ parts: [{ id: 'abcdef56', name: 'big', doc: docSerialize(big) }] }).parts.length, 0, 'nor read from a file');
ok(partProblem(empty, docFromText('a'.repeat(1000))) === null, 'an ordinary long piece is fine');

// a piece of a document: docSlice is what the Save command stores
const piece = docSlice(doc, 5, 12);
eq(piece.text, 'regards', 'the selection');
eq(addPart(empty, '', piece, rnd).parts[0].name, 'regards', 'named after it');

// ---- emoji used lately ----
let r = empty;
for (const e of ['😀', '👍', '😀', '🎉']) r = pushRecent(r, e);
eq(r.recent, ['🎉', '😀', '👍'], 'the latest first, once each');
eq(pushRecent(r, 'abc'), r, 'text is not an emoji');
eq(pushRecent(r, ''), r, 'nor nothing');
let lots = empty;
for (const it of EMOJI.flatMap((c) => c.list).slice(0, 60)) lots = pushRecent(lots, it.e);
eq(lots.recent.length, RECENT_MAX, `at most ${RECENT_MAX} kept`);
eq(normalizeInsert(JSON.parse(JSON.stringify(lots))).recent, lots.recent, 'and every one of ours passes the check on load');

// ---- the emoji list and its search ----
const all = EMOJI.flatMap((c) => c.list);
eq(all.length, EMOJI_COUNT, 'the index holds them all');
ok(all.length >= 400, 'a few hundred');
eq(new Set(all.map((x) => x.e)).size, all.length, 'no emoji twice');
ok(all.every((x) => x.e && x.en && x.es && x.pt), 'each has its three names');
ok(all.every((x) => [...x.e].length <= 2 && !/[‍]/.test(x.e)), 'one glyph each: no joined sequences');
ok(all.every((x) => normalizeInsert({ recent: [x.e] }).recent.length === 1), 'each is an emoji to the store');
ok(all.filter((x) => x.e.codePointAt(0) < 0x1f000 && !'©®™'.includes(x.e)).every((x) => x.e.endsWith('️')), 'the ones that are text by default ask for their emoji drawing');
eq(EMOJI.map((c) => c.id), ['smileys', 'people', 'nature', 'food', 'activities', 'travel', 'objects', 'symbols'], 'the categories');
eq(emojiOf('food')[0].en, 'red apple', 'a category\'s list');
eq(emojiOf('nope'), EMOJI[0].list, 'an unknown category is the first');

eq(nameLang('es-AR'), 'es', 'es');
eq(nameLang('pt_BR'), 'pt', 'pt');
eq(nameLang('de'), 'en', 'others search in English');
eq(nameLang(undefined), 'en', 'no language');
eq(fold('Corazón ÁRBOL'), 'corazon arbol', 'no accents, no capitals');
eq(searchEmoji('', 'en'), [], 'nothing typed');
eq(searchEmoji('   ', 'en'), [], 'only spaces');
ok(searchEmoji('heart', 'en').some((x) => x.e === '❤️'), 'by its English name');
ok(searchEmoji('corazon', 'es').some((x) => x.e === '❤️'), 'in Spanish, without the accent');
ok(searchEmoji('coração', 'pt').some((x) => x.e === '❤️'), 'in Portuguese');
ok(searchEmoji('heart', 'es').some((x) => x.e === '❤️'), 'English still works in another language');
eq(searchEmoji('corazon', 'en'), [], 'but Spanish is not searched in English');
eq(searchEmoji('heart red', 'en').map((x) => x.e), ['❤️'], 'every word, in any order');
eq(searchEmoji('zzzzqq', 'en'), [], 'no such name');
eq(searchEmoji('a', 'en', 5).length, 5, 'at most what is asked');
eq(searchEmoji('mate', 'es')[0].e, '🧉', 'a name that starts with the word comes first');
eq(emojiName(all[0], 'es'), 'cara sonriente', 'its name in Spanish');
eq(emojiName(all[0], 'ja'), 'grinning face', 'English elsewhere');
eq(emojiInfo('👍').en.split(' ')[0], 'thumbs', 'a known emoji');
eq(emojiInfo('nope'), null, 'an unknown one');

// ---- the table grid ----
eq(GRID, 10, 'ten by ten');
eq(cellTable(0), { rows: 1, cols: 1 }, 'the first cell');
eq(cellTable(9), { rows: 1, cols: 10 }, 'the end of the first row');
eq(cellTable(10), { rows: 2, cols: 1 }, 'the second row');
eq(cellTable(34), { rows: 4, cols: 5 }, 'a cell in the middle');
eq(cellTable(99), { rows: 10, cols: 10 }, 'the last cell');
eq(cellTable(100), null, 'past the grid');
eq(cellTable(-1), null, 'before it');
eq(cellTable(1.5), null, 'not a cell');
const pick = cellTable(34);
ok(cellLit(0, pick) && cellLit(34, pick) && cellLit(4, pick) && cellLit(30, pick), 'inside the picked table');
ok(!cellLit(35, pick) && !cellLit(44, pick) && !cellLit(5, pick), 'outside it');
ok(!cellLit(0, null), 'nothing picked');
let lit = 0;
for (let i = 0; i < 100; i++) if (cellLit(i, pick)) lit++;
eq(lit, 20, 'as many cells lit as the table has');
eq(clampTable(3, 4), { rows: 3, cols: 4 }, 'a size');
eq(clampTable('7', '2'), { rows: 7, cols: 2 }, 'typed');
eq(clampTable(0, -3), { rows: 1, cols: 1 }, 'at least one');
eq(clampTable(999, 999), { rows: TABLE_ROWS, cols: TABLE_COLS }, 'at most the editor\'s limits');
eq(clampTable('', 'x'), { rows: 1, cols: 3 }, 'empty is the least, not a number the default');
eq(clampTable(undefined, NaN), { rows: 3, cols: 3 }, 'nothing: three by three');
eq(clampTable(2.9, 3.1), { rows: 2, cols: 3 }, 'whole numbers');
eq(digits('1a2b3'), '12', 'digits only, two of them');
eq(digits(null), '', 'nothing');

console.log(`mail-ribbon-insert-test: ${n} checks ok`);
