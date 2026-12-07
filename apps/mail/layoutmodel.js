// layoutmodel.js — Mail's main window layout, the pure part (server/tests/mail_layout_model_test.mjs; docs/MAIL.md "The
// window"): the widths of the folder pane and of the message list (resizable; their minimums come from what a row has to
// show, measured, not from a fixed number), the collapsed folder pane, and the layouts. No imports: tested with node.
//
// The sizes are kept per window size class ('compact' below COMPACT_AT, else 'wide'): a width chosen in a large window
// would not fit a Workspaces tile, and the other way round.
//
//   LAYOUTS                          'right' | 'bottom' | 'off' | 'grid' (prefs.reading): three panes, the reading pane
//                                    at the bottom, no reading pane, and the list as a full-width grid of columns
//   sizeClass(rootW)                 'compact' | 'wide'
//   SIDE_ROW, LIST_ROW               the metrics of a folder row (Pane.jsx SideRow) and of a list row (List.jsx Row)
//   estimate(s, size, weight)        a text's width when nothing measures it (tests, the first frame)
//   sideMin(labels, measure)         the folder pane's minimum: its longest standard row, whole
//   listMin(measure, dateSample)     the list's minimum: avatar, a sender, the marks, the date, one line of subject
//   sideBounds / listBounds          { min, max, dflt } for a window
//   clampW(w, b)                     a width inside its bounds (dflt when it isn't a number)
//   panes(state)                     the window's columns: { cls, side, sideHidden, list, sideB, listB, grid }
//   normalizeSizes(raw)              the part of the view file this module owns (junk → the defaults)
//   dragWidth(start, x0, x, rtl, b)  the width while a handle is dragged from x0 to x
//   GRID_COLS, gridColumns(w, sizes) the grid's columns and their widths for a width
//   SORT_KEYS, sortItems(items, s)   the grid's sort, on a list loaded whole; sortPlan(total, s) says whether it can
//   nextSort(sort, key)              a click on a column's header

export const LAYOUTS = ['right', 'bottom', 'off', 'grid'];
export const COMPACT_AT = 1000;
export const RAIL_W = 52;
export const MYDAY_W = 260;
export const READ_MIN = 360;          // the reading pane: its 20 px margins and a column of text that still reads
export const SIDE_MAX = 480;
export const HANDLE = 7;              // a handle's hit width

export const sizeClass = (rootW) => (rootW > 100 && rootW < COMPACT_AT ? 'compact' : 'wide');

// Pane.jsx: the pane's padding, then SideRow (start padding with its disclosure column, the icon's box, the gaps, the
// label, a count of up to three digits, the end padding)
export const SIDE_ROW = { panePad: 10, start: 12, icon: 18, gap: 8, end: 8, font: 13, countFont: 11, countDigits: 3 };
// List.jsx Row: the outer and inner padding, the avatar, the gap, then the first line (sender, the conversation's count,
// attachment, pin, flag, date) with its gaps, and the scroll bar
export const LIST_ROW = { outer: 6, inner: 8, avatar: 32, gap: 8, lineGap: 5, senderChars: 12, senderFont: 13, senderWeight: 600,
  count: 18, att: 12, pin: 11, flag: 11, dateFont: 11, bar: 8 };

// about 0.56 em a character: close enough to lay a first frame out, and what the tests use
export const estimate = (s, size = 13, weight = 400) => Math.ceil([...String(s || '')].length * size * (weight >= 600 ? 0.6 : 0.56));

const num = (v) => (typeof v === 'number' && Number.isFinite(v) ? v : null);

// A pop-up button wide enough for its longest option (an account's address in Settings → Import and export was cut:
// "iperfexteam@hotmail..."; QA ws219, UI-2): the text at the button's 13 px, its padding, the gap and the arrow, never
// narrower than the SDK's own 180 nor wider than `max` (what fits beside the row's label in the Settings pane; a
// longer label is cut with an ellipsis as before).
export const DROPDOWN = { font: 13, pad: 9, gap: 6, arrow: 10, slack: 4, min: 180, max: 420 };
export function dropdownWidth(labels, measure = estimate, max = DROPDOWN.max) {
  const m = DROPDOWN;
  let widest = 0;
  for (const l of Array.isArray(labels) ? labels : []) widest = Math.max(widest, measure(String(l ?? ''), m.font, 400) || 0);
  const top = Math.max(m.min, num(max) ?? m.max);
  return Math.max(m.min, Math.min(top, Math.ceil(widest + 2 * m.pad + m.gap + m.arrow + m.slack)));
}

export function sideMin(labels, measure = estimate) {
  const m = SIDE_ROW;
  let widest = 0;
  for (const l of Array.isArray(labels) ? labels : []) widest = Math.max(widest, measure(String(l || ''), m.font, 400));
  const count = measure('8'.repeat(m.countDigits), m.countFont, 500);
  return Math.ceil(2 * m.panePad + m.start + m.icon + m.gap + widest + m.gap + count + m.end);
}

export function listMin(measure = estimate, dateSample = '88/88/8888') {
  const m = LIST_ROW;
  const sender = measure('n'.repeat(m.senderChars), m.senderFont, m.senderWeight);
  const date = measure(String(dateSample), m.dateFont, 400);
  const marks = m.count + m.att + m.pin + m.flag + 4 * m.lineGap;
  return Math.ceil(2 * m.outer + 2 * m.inner + m.avatar + m.gap + sender + m.lineGap + marks + date + m.bar);
}

// the folder pane in a window rootW wide: never wider than 40 % of it
export function sideBounds(rootW, min) {
  const lo = Math.max(120, Math.round(min || 0));
  const hi = Math.max(lo, Math.min(SIDE_MAX, Math.round((rootW || 0) * 0.4)));
  return { min: lo, max: hi, dflt: Math.max(lo, Math.min(hi, sizeClass(rootW) === 'compact' ? 200 : 220)) };
}

// the list beside the reading pane: what is left of the window after the rail, the folder pane, My Day and the reading
// pane's own minimum
export function listBounds(rootW, min, { side = 0, myDay = false } = {}) {
  const lo = Math.max(160, Math.round(min || 0));
  const room = Math.round((rootW || 0) - RAIL_W - side - (myDay ? MYDAY_W : 0) - READ_MIN);
  const hi = Math.max(lo, room);
  return { min: lo, max: hi, dflt: Math.max(lo, Math.min(hi, sizeClass(rootW) === 'compact' ? 290 : 330)) };
}

export function clampW(w, b) {
  const v = num(w);
  if (v == null || v <= 0) return b.dflt;
  return Math.max(b.min, Math.min(b.max, Math.round(v)));
}

const CLASSES = ['compact', 'wide'];
const perClass = (raw, ok) => {
  const out = {};
  for (const c of CLASSES) { const v = raw && typeof raw === 'object' ? raw[c] : undefined; if (ok(v)) out[c] = v; }
  return out;
};
const widthOk = (v) => num(v) != null && v >= 80 && v <= 4000;

export const SORT_KEYS = ['date', 'from', 'subject'];
export const SORT_DEFAULT = Object.freeze({ key: 'date', dir: 'desc' });
export const GRID_COLS = ['marks', 'from', 'subject', 'labels', 'att', 'date'];
export const GRID_FIXED = { marks: 58, labels: 56, att: 26 };
export const GRID_RESIZE = { from: { min: 110, max: 420, dflt: 200 }, date: { min: 84, max: 220, dflt: 120 } };
export const GRID_SUBJECT_MIN = 180;
export const GRID_SORT_MAX = 2000;    // a sort other than newest first needs the whole list in memory

export function normalizeSizes(raw) {
  const r = raw && typeof raw === 'object' && !Array.isArray(raw) ? raw : {};
  const cols = {};
  for (const k of Object.keys(GRID_RESIZE)) if (r.gridCols && widthOk(r.gridCols[k])) cols[k] = Math.round(r.gridCols[k]);
  const s = r.gridSort && typeof r.gridSort === 'object' ? r.gridSort : {};
  return {
    sideW: perClass(r.sideW, widthOk),
    listW: perClass(r.listW, widthOk),
    sideHidden: perClass(r.sideHidden, (v) => typeof v === 'boolean'),
    gridCols: cols,
    gridSort: { key: SORT_KEYS.includes(s.key) ? s.key : SORT_DEFAULT.key, dir: s.dir === 'asc' || s.dir === 'desc' ? s.dir : SORT_DEFAULT.dir },
  };
}

// the grid needs room for its columns: below this the cards list shows instead
export const gridFits = (w, sizes) => {
  const from = clampW(sizes?.gridCols?.from, GRID_RESIZE.from), date = clampW(sizes?.gridCols?.date, GRID_RESIZE.date);
  return w >= GRID_FIXED.marks + from + GRID_SUBJECT_MIN + GRID_FIXED.labels + GRID_FIXED.att + date;
};

// state: { rootW, reading, sizes (normalizeSizes), sideMin, listMin, myDay, narrow (the folder pane behind its button) }
export function panes(state) {
  const { rootW = 0, reading = 'right', sizes = normalizeSizes(null), myDay = false, narrow = false } = state || {};
  const cls = sizeClass(rootW);
  const sideB = sideBounds(rootW, state?.sideMin);
  const sideHidden = !narrow && sizes.sideHidden[cls] === true;
  const side = clampW(sizes.sideW[cls], sideB);
  const taken = narrow || sideHidden ? 0 : side;
  const listB = listBounds(rootW, state?.listMin, { side: taken, myDay });
  const list = clampW(sizes.listW[cls], listB);
  const bodyW = Math.max(0, rootW - RAIL_W - taken - (myDay ? MYDAY_W : 0));
  return { cls, side, sideHidden, sideB, list, listB, bodyW, grid: reading === 'grid' && gridFits(bodyW, sizes) };
}

// a handle dragged from x0 to x: the pane grows toward the end edge (to the left in a right-to-left window)
export const dragWidth = (start, x0, x, rtl, b) => Math.max(b.min, Math.min(b.max, Math.round(start + (rtl ? x0 - x : x - x0))));

export function gridColumns(w, sizes) {
  const from = clampW(sizes?.gridCols?.from, GRID_RESIZE.from), date = clampW(sizes?.gridCols?.date, GRID_RESIZE.date);
  const fixed = GRID_FIXED.marks + GRID_FIXED.labels + GRID_FIXED.att;
  // the resizable columns give way before the subject goes under its minimum
  let f = from, d = date;
  const over = fixed + f + d + GRID_SUBJECT_MIN - w;
  if (over > 0) {
    const cut = Math.min(over, f - GRID_RESIZE.from.min);
    f -= cut;
    d = Math.max(GRID_RESIZE.date.min, d - (over - cut));
  }
  return { marks: GRID_FIXED.marks, from: f, subject: Math.max(60, w - fixed - f - d), labels: GRID_FIXED.labels, att: GRID_FIXED.att, date: d };
}

export const nextSort = (sort, key) => {
  if (!SORT_KEYS.includes(key)) return sort;
  if (sort && sort.key === key) return { key, dir: sort.dir === 'asc' ? 'desc' : 'asc' };
  return { key, dir: key === 'date' ? 'desc' : 'asc' };
};

export const isDefaultSort = (s) => !s || (s.key === SORT_DEFAULT.key && s.dir === SORT_DEFAULT.dir);

// 'server': lord-maild's own order (newest first, pinned first, with the date sections); 'client': the whole list is
// loaded and sorted here; 'limit': too many messages to sort here, the server's order shows
export const sortPlan = (total, sort) => (isDefaultSort(sort) ? 'server' : total <= GRID_SORT_MAX ? 'client' : 'limit');

const fold = (s) => String(s || '').trim().toLocaleLowerCase();
// the subject without its reply and forward marks, so a thread's answers sort with it
export const subjectKey = (s) => fold(String(s || '').replace(/^(\s*(re|fw|fwd|rv|aw|sv|tr)\s*:\s*)+/i, ''));

export function sortItems(items, sort) {
  const list = Array.isArray(items) ? items.filter(Boolean) : [];
  const s = sort && SORT_KEYS.includes(sort.key) ? sort : SORT_DEFAULT;
  const sign = s.dir === 'asc' ? 1 : -1;
  const key = s.key === 'from' ? (it) => fold(it.from || it.email) : s.key === 'subject' ? (it) => subjectKey(it.subject) : null;
  return list.map((it, i) => [it, i]).sort(([a, ia], [b, ib]) => {
    if (key) {
      const ka = key(a), kb = key(b);
      if (ka !== kb) return (ka < kb ? -1 : 1) * sign;
      return (b.date || 0) - (a.date || 0) || ia - ib;          // then newest first
    }
    return ((a.date || 0) - (b.date || 0)) * sign || ia - ib;
  }).map(([it]) => it);
}
