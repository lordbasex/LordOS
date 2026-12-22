// sdk/langpickermodel.js: the language lists' search and keys (0.8.10): the login screen, the installer and Settings →
// Add language… find a language by its own name, its English name, its name in the person's language and its code,
// without regard to case or accents and in any script; ↑ ↓ Page Up/Down Home End Enter Escape; the highlight under a
// still pointer after the wheel (QA 228).
// Run: node server/tests/lang_picker_test.mjs
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import {
  foldText, matchRank, filterLanguages, secondName, buildRows, rowIndexes, stepRow, edgeRow, pageRow, layoutRows, rowAt,
  offsetToShow, centerOffset, escapeAction, firstActive, pickerKey,
} from '../../sdk/langpickermodel.js';

let n = 0, fails = 0;
const eq = (got, want, what) => {
  n++;
  if (JSON.stringify(got) !== JSON.stringify(want)) { fails++; console.error(`FAIL ${what}: got ${JSON.stringify(got)}, want ${JSON.stringify(want)}`); }
};
const ok = (cond, what) => eq(!!cond, true, what);

// the languages LordOS ships, as languages() gives them: id, its own name, the English one
const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..');
const dir = path.join(ROOT, 'assets/locales');
const all = fs.readdirSync(dir).filter((id) => fs.existsSync(path.join(dir, id, 'meta.json'))).map((id) => {
  const m = JSON.parse(fs.readFileSync(path.join(dir, id, 'meta.json'), 'utf8'));
  return { id, name: m.name || id, english: m.english || '' };
}).sort((a, b) => a.name.localeCompare(b.name));
ok(all.length >= 35, `the shipped languages are read (${all.length})`);
ok(all.every((l) => l.english), 'every shipped language has its English name in meta.json');
const ids = (list) => list.map((l) => l.id);
const first = (q) => (filterLanguages(all, q)[0] || {}).id;

// ---- folding ----
eq(foldText('Español'), 'espanol', 'accents go');
eq(foldText('  ESPAÑOL '), 'espanol', 'case and spaces go');
eq(foldText('Русский'), 'русскии', 'Cyrillic: lower case, й without its breve');
eq(foldText('Ελληνικά'), 'ελληνικα', 'Greek: lower case, without the accent');
eq(foldText('Tiếng Việt'), 'tieng viet', 'Vietnamese: every mark goes');
eq(foldText('Türkçe'), 'turkce', 'Turkish');
eq(foldText('İstanbul'), 'istanbul', 'the dotted capital I');
eq(foldText('Straße'), 'strasse', 'ß');
eq(foldText(null), '', 'nothing');
eq(foldText('日本語'), '日本語', 'Han characters stay');

// ---- the maintainer's examples: "rus", "Russian", "Русский", "ru" all find Русский ----
for (const q of ['rus', 'Russian', 'Русский', 'ru', 'RU', 'русский', 'Русс', 'russ']) eq(first(q), 'ru', `"${q}" finds Русский first`);
eq(first('Rusia'), undefined, 'a word that is no name finds nothing');
// accent and case blind
for (const q of ['espanol', 'ESPAÑOL', 'Español', 'spanish', 'es']) eq(first(q), 'es', `"${q}" finds Español`);
// 0.8.10.3: es is "Español (Argentina)", right before "Español (España)", and both are found by the plain word, by the country
// and by the name in the person's language
eq(['es', 'es-ES'].map((id) => all.find((l) => l.id === id)).map((l) => [l.name, l.english]),
  [['Español (Argentina)', 'Spanish (Argentina)'], ['Español (España)', 'Spanish (Spain)']], 'the two Spanish languages say their country');
eq(all.findIndex((l) => l.id === 'es-ES') - all.findIndex((l) => l.id === 'es'), 1, 'sorted by name: one right after the other');
for (const q of ['espanol', 'Español', 'spanish', 'es']) eq(ids(filterLanguages(all, q)).slice(0, 2), ['es', 'es-ES'], `"${q}" finds both, Argentina first`);
for (const q of ['argentina', 'Español (Argentina)', 'spanish (arg', 'argent']) eq(ids(filterLanguages(all, q)), ['es'], `"${q}" finds only Español (Argentina)`);
for (const q of ['españa', 'spain', 'es-es']) eq(first(q), 'es-ES', `"${q}" finds Español (España) first`);
eq(ids(filterLanguages([{ id: 'es', name: 'Español (Argentina)', english: 'Spanish (Argentina)', local: 'Spanisch (Argentinien)' }], 'argentinien')), ['es'], 'and by the country in the person\'s language');
for (const q of ['portugues', 'Português', 'portuguese', 'pt']) eq(first(q), 'pt', `"${q}" finds Português`);
for (const q of ['francais', 'Français', 'french', 'fr']) eq(first(q), 'fr', `"${q}" finds Français`);
for (const q of ['turkce', 'turkish', 'tr']) eq(first(q), 'tr', `"${q}" finds Türkçe`);
for (const q of ['tieng viet', 'vietnamese', 'vi']) eq(first(q), 'vi', `"${q}" finds Tiếng Việt`);
for (const q of ['ελληνικα', 'Ελληνικά', 'greek', 'el']) eq(first(q), 'el', `"${q}" finds Ελληνικά`);
// non-Latin scripts
for (const [q, id] of [['العربية', 'ar'], ['عرب', 'ar'], ['arabic', 'ar'], ['فارسی', 'fa'], ['اردو', 'ur'], ['हिन्दी', 'hi'], ['বাংলা', 'bn'], ['ไทย', 'th'],
  ['日本', 'ja'], ['한국어', 'ko'], ['한국', 'ko'], ['Українська', 'uk'], ['укр', 'uk'], ['Български', 'bg'], ['japanese', 'ja'], ['korean', 'ko'], ['thai', 'th']]) {
  eq(first(q), id, `"${q}" finds ${id}`);
}
// both Chinese, the code with or without the script
eq(ids(filterLanguages(all, 'chinese')).sort(), ['zh-Hans', 'zh-Hant'], '"chinese" finds both Chinese');
eq(ids(filterLanguages(all, 'zh')).sort(), ['zh-Hans', 'zh-Hant'], '"zh" finds both Chinese');
eq(first('zh-hant'), 'zh-Hant', '"zh-hant" finds Traditional Chinese');
eq(first('中文'), all.find((l) => l.name.includes('中文')).id, '"中文" finds a Chinese');
// the name in the person's language (languages.json): "ruso" when LordOS is in Spanish
const withLocal = all.map((l) => (l.id === 'ru' ? { ...l, local: 'Ruso' } : l.id === 'de' ? { ...l, local: 'Alemán' } : l));
eq(filterLanguages(withLocal, 'ruso')[0].id, 'ru', 'the name in the person\'s language: "ruso"');
eq(filterLanguages(withLocal, 'aleman')[0].id, 'de', '"aleman" (accent blind) finds Deutsch');
// ranking: the code or a whole name first, then a start, then a word's start, then inside
eq(matchRank({ id: 'ru', name: 'Русский', english: 'Russian' }, 'ru'), 0, 'the code: rank 0');
eq(matchRank({ id: 'ru', name: 'Русский', english: 'Russian' }, 'russ'), 1, 'a name\'s start: rank 1');
eq(matchRank({ id: 'zh-Hans', name: '简体中文', english: 'Chinese (Simplified)' }, 'simpl'), 2, 'a word\'s start: rank 2');
eq(matchRank({ id: 'ru', name: 'Русский', english: 'Russian' }, 'ssi'), 3, 'inside a name: rank 3');
eq(matchRank({ id: 'ru', name: 'Русский', english: 'Russian' }, 'xyz'), -1, 'no match: -1');
eq(matchRank({ id: 'ru', name: 'Русский', english: 'Russian' }, ''), 3, 'nothing typed: everything');
// "in" prefers Bahasa Indonesia (id starts) over the ones that only contain it
ok(filterLanguages(all, 'ind')[0].id === 'id', '"ind" finds Bahasa Indonesia first');
eq(filterLanguages(all, '').length, all.length, 'an empty search keeps every language');
eq(ids(filterLanguages(all, '   ')), ids(all), 'spaces only: every language, in order');
eq(filterLanguages(null, 'x'), [], 'no list');
// stable: equal ranks keep the list's order
{ const list = [{ id: 'a1', name: 'Alpha' }, { id: 'b', name: 'Beta', english: 'Alphabet' }, { id: 'c', name: 'Alpine' }];
  eq(ids(filterLanguages(list, 'alp')), ['a1', 'b', 'c'], 'equal ranks keep the list\'s order'); }

// ---- the second label ----
const ru = all.find((l) => l.id === 'ru'), en = all.find((l) => l.id === 'en');
eq(secondName(ru, 'en'), 'Russian', 'Русский · Russian with LordOS in English');
eq(secondName(ru, 'es'), 'Russian', 'the English name in any other language too');
eq(secondName(ru, 'ru'), '', 'no English label when LordOS is in Russian already');
eq(secondName(en, 'es'), '', 'English has no second label (the same name)');
eq(secondName(all.find((l) => l.id === 'zh-Hant'), 'zh-Hant'), '', 'nor Traditional Chinese while LordOS is in it');
eq(secondName({ id: 'x', name: 'X' }, 'en'), '', 'no English name: no label');

// ---- the rows: the login screen's two groups (English, Español, Português | the others) ----
const core = ['en', 'es', 'pt'].map((id) => all.find((l) => l.id === id));
const rest = all.filter((l) => !['en', 'es', 'pt'].includes(l.id));
const greeterGroups = [{ key: 'core', items: core }, { key: 'others', items: rest }];
let rows = buildRows(greeterGroups, '');
eq(rows.length, all.length + 1, 'no search: every language and one separator');
eq(rows[3].kind, 'sep', 'the separator after the three first');
eq(rows.filter((r) => r.kind === 'head').length, 0, 'no headers in groups without a title');
rows = buildRows(greeterGroups, 'ru');
eq(rows[0].kind === 'row' && rows[0].item.id, 'ru', 'searching: the groups without a title become one list, best first');
ok(!rows.some((r) => r.kind === 'sep'), 'searching: no separator');
eq(buildRows(greeterGroups, 'zzzz'), [], 'nothing found: no rows (the list says "No language found")');
// Settings' two titled groups stay apart while searching
const settingsGroups = [{ key: 'ready', title: 'READY', items: rest.slice(0, 10) }, { key: 'later', title: 'LATER', items: [{ id: 'later:ga', name: 'Gaeilge', english: 'Irish', later: true }] }];
rows = buildRows(settingsGroups, '');
eq(rows.filter((r) => r.kind === 'head').map((r) => r.title), ['READY', 'LATER'], 'Settings: both headers');
rows = buildRows(settingsGroups, 'irish');
eq(rows.map((r) => r.kind), ['head', 'row'], 'Settings: a group with no match loses its header too');
eq(rows[0].title, 'LATER', 'the header of the group that matched');
eq(buildRows(null, 'x'), [], 'no groups');

// ---- keys ----
rows = buildRows(greeterGroups, '');
const ix = rowIndexes(rows);
eq(ix.length, all.length, 'every language row can be picked; the separator not');
eq(edgeRow(rows, false), 0, 'Home: the first');
eq(edgeRow(rows, true), rows.length - 1, 'End: the last');
eq(stepRow(rows, 2, 1), 4, '↓ jumps over the separator');
eq(stepRow(rows, 4, -1), 2, '↑ jumps back over it');
eq(stepRow(rows, rows.length - 1, 1), 0, '↓ after the last goes round to the first');
eq(stepRow(rows, 0, -1), rows.length - 1, '↑ before the first goes round to the last');
eq(stepRow(rows, -1, 1), 0, 'nothing highlighted: ↓ starts at the top');
eq(stepRow(rows, -1, -1), rows.length - 1, 'nothing highlighted: ↑ starts at the bottom');
eq(stepRow([], 0, 1), -1, 'no rows: nowhere to go');
eq(pageRow(rows, 0, 1, 10), 11, 'Page Down: ten rows on (over the separator)');
eq(pageRow(rows, rows.length - 2, 1, 10), rows.length - 1, 'Page Down stops at the last');
eq(pageRow(rows, 11, -1, 10), 0, 'Page Up back to the first');
eq(pageRow(rows, 5, -1, 0), 4, 'a page is at least one row');
{ const dis = [{ kind: 'row', item: { id: 'a' } }, { kind: 'row', item: { id: 'b', disabled: true } }, { kind: 'row', item: { id: 'c' } }];
  eq(stepRow(dis, 0, 1), 2, 'a disabled row is skipped'); }
eq(firstActive(rows, 'pt'), 2, 'opening: the checked language is highlighted');
eq(firstActive(rows, 'nope'), 0, 'no such language: the first');
eq(firstActive(buildRows(greeterGroups, 'rus'), 'pt'), 0, 'a search: its best match, even when the checked one is elsewhere');
eq(firstActive([], 'pt'), -1, 'nothing found: nothing highlighted');
eq(escapeAction('ru'), 'clear', 'Escape with text: clears it');
eq(escapeAction(''), 'close', 'Escape with nothing typed: closes');
eq(pickerKey({ key: 'ArrowDown' }, ''), 'next', '↓');
eq(pickerKey({ key: 'ArrowUp' }, 'x'), 'prev', '↑ while typing too');
eq(pickerKey({ key: 'Enter' }, 'x'), 'pick', 'Enter picks');
eq(pickerKey({ key: 'Escape' }, 'x'), 'escape', 'Escape');
eq(pickerKey({ key: 'PageDown' }, 'x'), 'pageDown', 'Page Down');
eq(pickerKey({ key: 'Home' }, ''), 'first', 'Home with nothing typed: the first row');
eq(pickerKey({ key: 'Home' }, 'ru'), null, 'Home while typing: the field\'s caret');
eq(pickerKey({ key: 'End' }, ''), 'last', 'End with nothing typed: the last row');
eq(pickerKey({ key: 'a', char: 'a' }, ''), null, 'a letter is the field\'s');
eq(pickerKey({ key: 'Backspace' }, 'ru'), null, 'Backspace is the field\'s');
eq(pickerKey({ key: 'ArrowDown', ctrl: true }, ''), null, 'with Ctrl: not the list\'s');
eq(pickerKey(null, ''), null, 'no event');

// ---- where the rows are; the row under a still pointer after the wheel (QA 228) ----
const dims = { row: 30, head: 24, sep: 9, pad: 4 };
const lay = layoutRows(rows, dims);
eq(lay.tops[0], 4, 'the first row starts after the padding');
eq(lay.tops[4], 4 + 3 * 30 + 9, 'a row after the separator');
eq(lay.total, all.length * 30 + 9 + 8, 'the whole list');
eq(rowAt(rows, dims, 5), 0, 'y 5: the first row');
eq(rowAt(rows, dims, 4 + 3 * 30 + 2), -1, 'on the separator: no row');
eq(rowAt(rows, dims, 2), -1, 'in the padding: no row');
// the pointer rests at 110 px from the list's top; the wheel scrolled 120 px: the row under it is the one at 230
eq(rowAt(rows, dims, 110), 4, 'before the wheel: the row under the pointer (the first after the separator)');
eq(rowAt(rows, dims, 110 + 120), 8, 'after the wheel the row under the still pointer is four rows on, not the old one');
eq(rowAt(rows, dims, 1e6), -1, 'past the end: none');
// scrolling a row into view
const view = 300;
eq(offsetToShow(rows, dims, 0, 200, view), 0, 'the first row brings the top padding: offset 0');
eq(offsetToShow(rows, dims, rows.length - 1, 0, view), lay.total - view, 'the last row: the very end');
eq(offsetToShow(rows, dims, 5, 0, view), 0, 'a row in sight: no move');
const r20 = lay.tops[20];
eq(offsetToShow(rows, dims, 20, 0, view), r20 + 30 - view, 'a row below: the least move that shows it');
eq(offsetToShow(rows, dims, 6, r20, view), lay.tops[6], 'a row above: its top at the view\'s top');
eq(offsetToShow(rows, dims, 99, 50, view), 50, 'no such row: where it was');
{ const sr = buildRows(settingsGroups, '');
  eq(offsetToShow(sr, dims, 1, 100, view), 0, 'Settings: the first language brings its header (and the top)'); }
eq(centerOffset(rows, dims, 0, view), 0, 'opening on the first: the top');
ok(Math.abs(centerOffset(rows, dims, 20, view) - (lay.tops[20] + 15 - view / 2)) <= 1, 'opening on a row lower down: it in the middle');
eq(centerOffset(rows.slice(0, 3), dims, 2, view), 0, 'a list that fits: never scrolled');

// ---- the SDK component keeps its numbers in step with the login screen's panel (themes/greeter/popup.js) ----
const jsx = fs.readFileSync(path.join(ROOT, 'sdk/langpicker.jsx'), 'utf8');
const popup = await import('../../themes/greeter/popup.js');
eq(Number(/LANG_SEARCH_H = (\d+)/.exec(jsx)[1]), popup.SEARCH_H, 'popup.js SEARCH_H is langpicker.jsx LANG_SEARCH_H');
eq(Number(/LANG_PAD = (\d+)/.exec(jsx)[1]), popup.LIST_PAD, 'popup.js LIST_PAD is langpicker.jsx LANG_PAD');
// the search reaches nothing but the list: no fs, network, storage or settings in the model or the component
const model = fs.readFileSync(path.join(ROOT, 'sdk/langpickermodel.js'), 'utf8').replace(/^\s*\/\/.*$/gm, '');
for (const src of [model, jsx.replace(/^\s*\/\/.*$/gm, '')]) {
  ok(!/\b(lord\.fs|fs\.|lord\.net|fetch\(|settings\.set|localStorage|lord\.spell|lord\.writing|lord\.clipboard)/.test(src), 'the search touches nothing but the in-memory list');
}
ok(/writing=\{false\}/.test(jsx), 'the field has no ✨ writing menu');

console.log(`lang-picker-test: ${n - fails}/${n} ok`);
process.exit(fails ? 1 : 0);
