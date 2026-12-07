// themes/greeter/popup.js: the login and lock screen's language list fits the display and scrolls (GitHub #337).
// 35 languages were about 1070 px opening upward with no limit: on 1366×768 the first twelve rows were above the
// screen, on 1920×1080 the first one and a half.
// Run: node server/tests/greeter_popup_test.mjs
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { ROW_H, SEP_H, PAD, ANCHOR_BOTTOM, TOP_MARGIN, BORDER, listHeight, maxListHeight, viewHeight, rowSpan, offsetToShow, openOffset, navItems, pageIndex,
  SEARCH_H, LIST_PAD, SEARCH_W, searchListHeight, searchPanelHeight, searchPanelWidth } from '../../themes/greeter/popup.js';
import { stepIndex, edgeIndex, matchIndex, typeAhead } from '../../sdk/menunav.js';

let n = 0, fails = 0;
const eq = (got, want, what) => {
  n++;
  if (JSON.stringify(got) !== JSON.stringify(want)) { fails++; console.error(`FAIL ${what}: got ${JSON.stringify(got)}, want ${JSON.stringify(want)}`); }
};
const ok = (cond, what) => eq(!!cond, true, what);

// the languages LordOS ships, in the list's order: English, Español, Português, a separator, the others by name
const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..');
const dir = path.join(ROOT, 'assets/locales');
const all = fs.readdirSync(dir).filter((id) => fs.existsSync(path.join(dir, id, 'meta.json')))
  .map((id) => ({ id, name: JSON.parse(fs.readFileSync(path.join(dir, id, 'meta.json'), 'utf8')).name || id }));
const core = ['en', 'es', 'pt'].map((id) => all.find((l) => l.id === id));
const rest = all.filter((l) => !['en', 'es', 'pt'].includes(l.id)).sort((a, b) => a.name.localeCompare(b.name));
const items = (checked) => [...core, ...rest].flatMap((l, i) => [...(i === 3 ? [['-']] : []), [l.id, l.name, l.id === checked]]);
const list = items('pt');
ok(all.length >= 30, `the shipped languages are read (${all.length})`);
eq(listHeight(list), all.length * ROW_H + SEP_H + 2 * PAD, 'the list\'s height: its rows, the separator and the padding');

// the fault: taller than what any of these displays has above the buttons
for (const [w, h] of [[1024, 768], [1366, 768], [1280, 800], [1920, 1080], [1024, 600]]) {
  const room = h - ANCHOR_BOTTOM;
  ok(listHeight(list) > room, `${w}×${h}: the whole list (${listHeight(list)}) is taller than the room above the buttons (${room})`);
  const view = viewHeight(list, h);
  ok(view + 2 * BORDER <= room - TOP_MARGIN && view > 3 * ROW_H, `${w}×${h}: the view (${view}) and its border fit with a margin`);
  eq(h - ANCHOR_BOTTOM - view - 2 * BORDER >= TOP_MARGIN, true, `${w}×${h}: its top edge is on the display`);
  // every row can be brought into sight, and is then wholly inside the view
  let off = openOffset(list, view), reach = true;
  list.forEach((it, i) => {
    if (it[0] === '-') return;
    off = offsetToShow(list, i, off, view);
    const r = rowSpan(list, i);
    if (r.top < off - 0.01 || r.bottom > off + view + 0.01 || off < 0 || off > listHeight(list) - view) reach = false;
  });
  ok(reach, `${w}×${h}: every language can be shown`);
  // the checked language is in sight when the list opens (Português is third: the list opens at its top)
  for (const id of ['pt', 'en', rest[rest.length - 1].id, rest[Math.floor(rest.length / 2)].id]) {
    const l = items(id), o = openOffset(l, view), i = l.findIndex((it) => it[2]), r = rowSpan(l, i);
    ok(r.top >= o && r.bottom <= o + view && o >= 0 && o <= listHeight(l) - view, `${w}×${h}: opens with ${id} in sight (offset ${o})`);
  }
}
// 4K and a tall display: everything fits, nothing scrolls
eq([viewHeight(list, 2160), openOffset(list, viewHeight(list, 2160))], [listHeight(list), 0], '2160 high: the whole list, no scrolling');
// a short list (two keyboard layouts) is its own height everywhere
const kb = [['0', 'English (US)', true], ['1', 'Spanish (Latin American)', false]];
eq([listHeight(kb), viewHeight(kb, 768), openOffset(kb, viewHeight(kb, 768))], [2 * ROW_H + 2 * PAD, 2 * ROW_H + 2 * PAD, 0], 'a short list');
// a display too small for anything still shows three rows; nonsense heights don't break it
eq([maxListHeight(100), maxListHeight(0), maxListHeight(undefined), maxListHeight(NaN)], [102, 102, 102, 102], 'never under three rows');
eq(maxListHeight(768), 768 - 58 - 12 - 2, 'the cap on a 768 display');

// rows
eq(rowSpan(list, 0), { top: PAD, bottom: PAD + ROW_H }, 'the first row');
eq(rowSpan(list, 3), { top: PAD + 3 * ROW_H, bottom: PAD + 3 * ROW_H + SEP_H }, 'the separator');
eq(rowSpan(list, 4), { top: PAD + 3 * ROW_H + SEP_H, bottom: PAD + 4 * ROW_H + SEP_H }, 'the row after the separator');
eq([rowSpan(list, -1), rowSpan(list, list.length), rowSpan(null, 0)], [null, null, null], 'no such row');

// scrolling to a row moves as little as possible; the ends rest at the list's very top and bottom
{
  const view = 300, total = listHeight(list), max = total - view;
  eq(offsetToShow(list, 0, 200, view), 0, 'the first row: the very top');
  eq(offsetToShow(list, list.length - 1, 0, view), max, 'the last row: the very end');
  eq(offsetToShow(list, 5, 0, view), 0, 'a row in sight: no move');
  const r = rowSpan(list, 20);
  eq(offsetToShow(list, 20, 0, view), r.bottom - view, 'a row below: its bottom at the view\'s bottom');
  eq(offsetToShow(list, 20, max, view), r.top, 'a row above: its top at the view\'s top');
  eq([offsetToShow(list, 99, 50, view), offsetToShow(list, 5, -40, view), offsetToShow(list, 5, 1e9, view), offsetToShow(list, 99, 1e9, view)], [50, 0, rowSpan(list, 5).top, max], 'no such row, offsets out of range');
}

// the keyboard, with the SDK's menu rules (sdk/menunav.js): arrows skip the separator and wrap, Home/End, typing
{
  const nav = navItems(list);
  eq(nav[3], '-', 'the separator is no row for the keys');
  eq([stepIndex(nav, 2, 1), stepIndex(nav, 4, -1)], [4, 2], 'arrows skip the separator');
  eq([stepIndex(nav, nav.length - 1, 1), stepIndex(nav, 0, -1)], [0, nav.length - 1], 'arrows wrap');
  eq([edgeIndex(nav), edgeIndex(nav, true)], [0, nav.length - 1], 'Home and End');
  const typed = typeAhead(null, 'E', 1000);
  eq(list[matchIndex(nav, -1, typed.buf)][0], 'en', 'typing e: English');
  eq(list[matchIndex(nav, 0, typed.buf)][0], 'es', 'e again: Español');
  const po = typeAhead(typeAhead(null, 'p', 1000), 'o', 1200);
  ok(/^po/i.test(list[matchIndex(nav, -1, po.buf)][1]), 'typing "po": a language that starts with it');
  eq(matchIndex(nav, 0, '§'), -1, 'no language starts with that');
  // pages
  const view = viewHeight(list, 768);
  const per = Math.floor((view - 2 * PAD) / ROW_H) - 1;
  ok(pageIndex(list, 0, 1, view) > 0 && pageIndex(list, 0, 1, view) <= per + 1, 'Page Down from the top: about a view further');
  eq([pageIndex(list, 0, -1, view), pageIndex(list, list.length - 1, 1, view)], [0, list.length - 1], 'pages stop at the ends');
  ok(list[pageIndex(list, 2, 1, view)][0] !== '-' && list[pageIndex(list, 20, -1, view)][0] !== '-', 'a page never lands on the separator');
  eq([pageIndex(list, -1, 1, view), pageIndex(list, -1, -1, view), pageIndex([], 0, 1, view)], [0, list.length - 1, -1], 'nothing highlighted, an empty list');
}

// ---- 0.8.10: the language list with its search field on top (sdk/langpicker.jsx) ----
{
  for (const [w, h] of [[1024, 768], [1366, 768], [1280, 800], [1920, 1080], [800, 600], [640, 360], [3840, 2160]]) {
    const panel = searchPanelHeight(list, h);
    ok(panel <= h - ANCHOR_BOTTOM - TOP_MARGIN || h < 400, `${w}×${h}: the panel with its field fits above the buttons (${panel} px)`);
    ok(searchListHeight(list, h) >= 3 * ROW_H + 2 * LIST_PAD, `${w}×${h}: at least three rows under the field`);
    const width = searchPanelWidth(w, 180);
    ok(width <= SEARCH_W && width >= 200 && (width + 180 + 12 <= w || w < 400), `${w}×${h}: the panel is ${width} px wide, inside the display`);
  }
  eq(searchListHeight(list, 4000), listHeight(list) - 2 * PAD + 2 * LIST_PAD, 'a tall display: every row, no scrolling');
  eq(searchPanelHeight(list, 4000), 2 * BORDER + 2 * PAD + SEARCH_H + searchListHeight(list, 4000), 'the panel: the field, the list, the padding and the border');
  ok(searchListHeight(list, 768) < listHeight(list), '768 px: the list scrolls under the field');
  eq(searchListHeight(list, 768), maxListHeight(768) - 2 * PAD - SEARCH_H, '768 px: the list takes what the field leaves');
}

if (fails) { console.error(`greeter-popup: ${n} checks, ${fails} failed`); process.exit(1); }
console.log(`greeter-popup: ${n} checks, ok`);
