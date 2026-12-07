// mail_layout_model_test.mjs — apps/mail/layoutmodel.js: the panes' widths and their measured minimums, the hidden folder
// pane, the layouts, the grid's columns and its sort. node tests/mail_layout_model_test.mjs
import assert from 'node:assert/strict';
import {
  LAYOUTS, sizeClass, estimate, sideMin, listMin, sideBounds, listBounds, clampW, panes, normalizeSizes, dragWidth, gridColumns, gridFits,
  nextSort, sortPlan, sortItems, subjectKey, isDefaultSort, SIDE_ROW, LIST_ROW, GRID_RESIZE, GRID_FIXED, GRID_SUBJECT_MIN, GRID_SORT_MAX, RAIL_W, READ_MIN, MYDAY_W, SIDE_MAX,
  dropdownWidth, DROPDOWN,
} from '../../apps/mail/layoutmodel.js';
import { normalizePrefs, setPref, setSize, PREFS_DEFAULTS } from '../../apps/mail/prefsmodel.js';

let n = 0;
const ok = (c, m) => { n++; assert.ok(c, m); };
const eq = (a, b, m) => { n++; assert.deepEqual(a, b, m); };

// size classes
eq(sizeClass(640), 'compact'); eq(sizeClass(999), 'compact'); eq(sizeClass(1000), 'wide'); eq(sizeClass(0), 'wide', 'no size yet: the wide defaults');

// the folder pane's minimum: its longest standard row, whole
const fixed = (s, size) => [...s].length * size;                // a measure easy to check by hand
const labels = ['Unread', 'Flagged', 'Inbox', 'Correo no deseado'];
const sm = sideMin(labels, fixed);
eq(sm, 2 * SIDE_ROW.panePad + SIDE_ROW.start + SIDE_ROW.icon + SIDE_ROW.gap + 17 * 13 + SIDE_ROW.gap + 3 * 11 + SIDE_ROW.end, 'chrome + the longest label + a 3-digit count');
ok(sideMin(['Inbox'], fixed) < sm, 'a shorter language needs less');
ok(sideMin([], fixed) > 0 && sideMin(null, fixed) > 0, 'no labels: the chrome alone');
ok(sideMin(labels) > 150 && sideMin(labels) < 260, 'the estimate gives a sane width');

// the list's minimum: avatar, a sender, the marks, the date
const lm = listMin(fixed, '25/08/2025');
eq(lm, 2 * LIST_ROW.outer + 2 * LIST_ROW.inner + LIST_ROW.avatar + LIST_ROW.gap + 12 * 13 + LIST_ROW.lineGap
  + (LIST_ROW.count + LIST_ROW.att + LIST_ROW.pin + LIST_ROW.flag + 4 * LIST_ROW.lineGap) + 10 * 11 + LIST_ROW.bar);
ok(listMin(fixed, '9:41') < lm, 'a shorter date needs less');
ok(listMin() > 240 && listMin() < 340, 'the estimate gives a sane width');

// bounds
let b = sideBounds(1400, 200);
eq(b, { min: 200, max: SIDE_MAX, dflt: 220 });
b = sideBounds(900, 200);
eq(b, { min: 200, max: 360, dflt: 200 }, 'a compact window: 40 % of it at most, the compact default');
b = sideBounds(400, 230);
eq(b, { min: 230, max: 230, dflt: 230 }, 'the minimum wins over the window');
b = listBounds(1400, 290, { side: 220 });
eq(b, { min: 290, max: 1400 - RAIL_W - 220 - READ_MIN, dflt: 330 });
eq(listBounds(1400, 290, { side: 220, myDay: true }).max, 1400 - RAIL_W - 220 - MYDAY_W - READ_MIN, 'My Day takes room');
eq(listBounds(700, 290, { side: 0 }), { min: 290, max: 290, dflt: 290 }, 'no room: the minimum');
eq(listBounds(1400, 350, { side: 220 }).dflt, 350, 'the default is never under the minimum');

// clamping
b = { min: 200, max: 480, dflt: 220 };
eq(clampW(100, b), 200); eq(clampW(900, b), 480); eq(clampW(301.6, b), 302); eq(clampW(null, b), 220); eq(clampW('x', b), 220); eq(clampW(NaN, b), 220); eq(clampW(-5, b), 220);

// a drag: toward the end edge grows, mirrored right to left
eq(dragWidth(220, 500, 560, false, b), 280); eq(dragWidth(220, 500, 440, false, b), 200); eq(dragWidth(220, 500, 900, false, b), 480);
eq(dragWidth(220, 500, 440, true, b), 280, 'right to left: to the left grows'); eq(dragWidth(220, 500, 560, true, b), 200);

// what the view file keeps
eq(normalizeSizes(null), { sideW: {}, listW: {}, sideHidden: {}, gridCols: {}, gridSort: { key: 'date', dir: 'desc' } });
eq(normalizeSizes({ sideW: { wide: 300, compact: 'x', huge: 2 }, listW: { wide: 1e9 }, sideHidden: { wide: true, compact: 1 }, gridCols: { from: 240.4, x: 5, date: -1 }, gridSort: { key: 'size', dir: 'up' }, junk: 1 }),
  { sideW: { wide: 300 }, listW: {}, sideHidden: { wide: true }, gridCols: { from: 240 }, gridSort: { key: 'date', dir: 'desc' } });
eq(normalizeSizes([1, 2]).sideW, {}); eq(normalizeSizes('x').gridSort.key, 'date');
eq(normalizeSizes({ gridSort: { key: 'from', dir: 'asc' } }).gridSort, { key: 'from', dir: 'asc' });

// the prefs carry them
ok(LAYOUTS.includes('grid') && LAYOUTS.includes('right') && LAYOUTS.includes('bottom') && LAYOUTS.includes('off'));
eq(PREFS_DEFAULTS.sizes, normalizeSizes(null));
let p = normalizePrefs(null);
eq(setPref(p, 'reading', 'grid').reading, 'grid'); eq(setPref(p, 'reading', 'tiles').reading, 'right');
p = setSize(p, 'sideW', 'wide', 310);
eq(p.sizes.sideW, { wide: 310 });
p = setSize(p, 'sideW', 'compact', 190);
eq(p.sizes.sideW, { wide: 310, compact: 190 }, 'one width per size class');
p = setSize(p, 'sideHidden', 'wide', true);
eq(p.sizes.sideHidden, { wide: true });
p = setSize(p, 'listW', 'wide', 400);
p = setSize(p, 'gridCols', 'from', 260);
p = setSize(p, 'gridSort', null, { key: 'subject', dir: 'asc' });
eq(p.sizes, { sideW: { wide: 310, compact: 190 }, listW: { wide: 400 }, sideHidden: { wide: true }, gridCols: { from: 260 }, gridSort: { key: 'subject', dir: 'asc' } });
eq(setSize(p, 'sideW', 'wide', null).sizes.sideW, { compact: 190 }, 'null: back to the default');
eq(setSize(p, 'sideW', 'wide', 'wide').sizes.sideW, { compact: 190 }, 'junk is dropped');
eq(setSize(p, 'nope', 'wide', 3), p); eq(setSize(p, 'sideW', 7, 3), p);
eq(normalizePrefs(JSON.parse(JSON.stringify(p))).sizes, p.sizes, 'survives the file');

// the window's columns
let L = panes({ rootW: 1400, reading: 'right', sizes: normalizeSizes(null), sideMin: 200, listMin: 290 });
eq([L.cls, L.side, L.sideHidden, L.list, L.grid], ['wide', 220, false, 330, false]);
L = panes({ rootW: 1400, reading: 'right', sizes: normalizeSizes({ sideW: { wide: 900 }, listW: { wide: 3000 } }), sideMin: 200, listMin: 290 });
eq([L.side, L.list], [SIDE_MAX, 1400 - RAIL_W - SIDE_MAX - READ_MIN], 'kept widths are clamped to the window: the reading pane keeps its minimum');
L = panes({ rootW: 1400, reading: 'right', sizes: normalizeSizes({ sideW: { wide: 90 }, listW: { wide: 100 } }), sideMin: 200, listMin: 290 });
eq([L.side, L.list], [200, 290], 'never under the measured minimums');
L = panes({ rootW: 1400, reading: 'right', sizes: normalizeSizes({ sideW: { compact: 180 }, sideHidden: { compact: true } }), sideMin: 170, listMin: 290 });
eq([L.side, L.sideHidden], [220, false], 'the other size class is not used');
L = panes({ rootW: 900, reading: 'right', sizes: normalizeSizes({ sideW: { compact: 180 }, sideHidden: { compact: true } }), sideMin: 170, listMin: 290 });
eq([L.cls, L.side, L.sideHidden], ['compact', 180, true]);
eq(L.listB.max, 900 - RAIL_W - READ_MIN, 'a hidden folder pane gives its room to the list');
eq(L.bodyW, 900 - RAIL_W);
L = panes({ rootW: 800, reading: 'right', sizes: normalizeSizes({ sideHidden: { compact: true } }), sideMin: 170, listMin: 290, narrow: true });
eq(L.sideHidden, false, 'a small window: the pane is behind its button, not hidden for good');
L = panes({ rootW: 1400, reading: 'grid', sizes: normalizeSizes(null), sideMin: 200, listMin: 290 });
ok(L.grid, 'the grid where it fits');
eq(L.bodyW, 1400 - RAIL_W - 220);
L = panes({ rootW: 1400, reading: 'grid', sizes: normalizeSizes(null), sideMin: 200, listMin: 290, myDay: true });
eq(L.bodyW, 1400 - RAIL_W - 220 - MYDAY_W);
L = panes({ rootW: 700, reading: 'grid', sizes: normalizeSizes(null), sideMin: 200, listMin: 290, narrow: true });
ok(L.grid, 'a small window with the folder pane behind its button still fits it');
L = panes({ rootW: 560, reading: 'grid', sizes: normalizeSizes(null), sideMin: 200, listMin: 290, narrow: true });
ok(!L.grid, 'too narrow for the columns: the cards');
ok(!panes({ rootW: 1400, reading: 'off', sizes: normalizeSizes(null) }).grid);
ok(panes(null).side > 0 && panes({}).list > 0, 'no state: the defaults');

// the grid's columns
const sum = (c) => c.marks + c.from + c.subject + c.labels + c.att + c.date;
let c = gridColumns(1100, normalizeSizes(null));
eq(sum(c), 1100, 'the columns fill the width'); eq([c.from, c.date], [GRID_RESIZE.from.dflt, GRID_RESIZE.date.dflt]);
c = gridColumns(1100, normalizeSizes({ gridCols: { from: 300, date: 160 } }));
eq([c.from, c.date, sum(c)], [300, 160, 1100]);
c = gridColumns(600, normalizeSizes({ gridCols: { from: 400, date: 200 } }));
ok(c.subject >= GRID_SUBJECT_MIN && c.from >= GRID_RESIZE.from.min && c.date >= GRID_RESIZE.date.min, 'the resizable columns give way before the subject');
eq(sum(c), 600);
c = gridColumns(300, normalizeSizes(null));
eq([c.from, c.date], [GRID_RESIZE.from.min, GRID_RESIZE.date.min], 'at their minimums');
ok(c.subject >= 60);
eq(gridColumns(1100, null).from, GRID_RESIZE.from.dflt);
ok(gridFits(GRID_FIXED.marks + 200 + GRID_SUBJECT_MIN + GRID_FIXED.labels + GRID_FIXED.att + 120, normalizeSizes(null)));
ok(!gridFits(GRID_FIXED.marks + 200 + GRID_SUBJECT_MIN + GRID_FIXED.labels + GRID_FIXED.att + 119, normalizeSizes(null)));

// the sort
eq(nextSort({ key: 'date', dir: 'desc' }, 'date'), { key: 'date', dir: 'asc' });
eq(nextSort({ key: 'date', dir: 'asc' }, 'from'), { key: 'from', dir: 'asc' }, 'a text column starts A to Z');
eq(nextSort({ key: 'from', dir: 'asc' }, 'from'), { key: 'from', dir: 'desc' });
eq(nextSort({ key: 'from', dir: 'desc' }, 'date'), { key: 'date', dir: 'desc' }, 'the date starts newest first');
eq(nextSort({ key: 'date', dir: 'desc' }, 'size'), { key: 'date', dir: 'desc' });
ok(isDefaultSort(null) && isDefaultSort({ key: 'date', dir: 'desc' }) && !isDefaultSort({ key: 'date', dir: 'asc' }));
eq(sortPlan(50000, { key: 'date', dir: 'desc' }), 'server'); eq(sortPlan(GRID_SORT_MAX, { key: 'from', dir: 'asc' }), 'client');
eq(sortPlan(GRID_SORT_MAX + 1, { key: 'from', dir: 'asc' }), 'limit'); eq(sortPlan(10, { key: 'date', dir: 'asc' }), 'client');
const items = [
  { uid: 1, from: 'Zoe', subject: 'Re: budget', date: 300 },
  { uid: 2, from: 'ana', subject: 'Budget', date: 100 },
  { uid: 3, from: '', email: 'Mark@x.example', subject: 'FW: RE: agenda', date: 200 },
  { uid: 4, from: 'Ana', subject: 'zebra', date: 400 },
  null,
];
const ids = (l) => l.map((x) => x.uid);
eq(ids(sortItems(items, { key: 'date', dir: 'desc' })), [4, 1, 3, 2]);
eq(ids(sortItems(items, { key: 'date', dir: 'asc' })), [2, 3, 1, 4]);
eq(ids(sortItems(items, { key: 'from', dir: 'asc' })), [4, 2, 3, 1], 'case folded; the same sender newest first; the address when there is no name');
eq(ids(sortItems(items, { key: 'from', dir: 'desc' })), [1, 3, 4, 2]);
eq(ids(sortItems(items, { key: 'subject', dir: 'asc' })), [3, 1, 2, 4], 'replies and forwards sort with their thread');
eq(ids(sortItems(items, { key: 'size', dir: 'asc' })), [4, 1, 3, 2], 'an unknown key: newest first');
eq(sortItems(null, null), []); eq(items.length, 5, 'the input is not changed');
eq(subjectKey('  RE: Fwd:  re : Hola '), 'hola'); eq(subjectKey('Rex: a'), 'rex: a'); eq(subjectKey(null), '');
ok(estimate('abcd', 10) > 0 && estimate('abcd', 10, 600) > estimate('abcd', 10) - 1 && estimate('', 10) === 0 && estimate(null) === 0);

// QA ws219, UI-2: Settings → Import and export's account pop-up was 180 px whatever it held, so an address was cut
{
  const w = dropdownWidth(['Work', 'iperfexteam@hotmail.example']);
  ok(w >= estimate('iperfexteam@hotmail.example', DROPDOWN.font) + 2 * DROPDOWN.pad + DROPDOWN.arrow && w <= DROPDOWN.max, `an address fits whole (${w})`);
  eq(dropdownWidth(['Work', 'Home']), DROPDOWN.min, 'short names: the usual width');
  eq(dropdownWidth([]), DROPDOWN.min); eq(dropdownWidth(null), DROPDOWN.min);
  eq(dropdownWidth(['x'.repeat(300)]), DROPDOWN.max, 'never wider than the row has room for');
  eq(dropdownWidth(['x'.repeat(300)], estimate, 260), 260, 'a narrower limit');
  eq(dropdownWidth(['x'.repeat(300)], estimate, 20), DROPDOWN.min, 'a limit below the usual width is not taken');
  eq(dropdownWidth(['abc'], () => NaN), DROPDOWN.min, 'a measure that fails');
  ok(dropdownWidth(['a much longer account name here'], (s) => s.length * 9) === Math.ceil(31 * 9 + 2 * DROPDOWN.pad + DROPDOWN.gap + DROPDOWN.arrow + DROPDOWN.slack), 'the real measure is used');
}

console.log(`mail-layout-model-test: ${n} checks passed`);
