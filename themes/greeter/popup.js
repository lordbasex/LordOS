// The login and lock screen's pop-up lists (the language and the keyboard layout), without React (tested in
// server/tests/greeter_popup_test.mjs): how tall one may be, where its rows are, and where it must be scrolled so a
// row is in sight.
//
// The list opened upward from the buttons with no limit: 35 languages are about 1070 px, so on a 1366×768 display the
// first twelve rows (English, Español and Português among them) were above the screen's top, and on 1920×1080 the
// first one and a half, with no way to reach them (GitHub #337). Now it is at most as tall as the main display allows
// and scrolls: with the wheel, the bar, the arrows, Home/End, Page Up/Down and by typing a name's first letters.
//
// items: [[id, label, on], …], ['-'] for a separator (as PopupList takes them).
export const ROW_H = 30;            // a row
export const SEP_H = 9;             // a separator: 1 px and 4 px above and below
export const PAD = 6;               // around the rows
export const ANCHOR_BOTTOM = 58;    // the list's bottom edge, from the display's bottom (above the buttons)
export const TOP_MARGIN = 12;       // what stays free above the list
export const BORDER = 1;            // the panel's border, above and below the view
const MIN_ROWS = 3;                 // never shorter than this many rows, however small the display

const isSep = (it) => !it || it[0] === '-';
const heightOf = (it) => (isSep(it) ? SEP_H : ROW_H);

// The whole list's height, padding included.
export function listHeight(items) {
  let h = 2 * PAD;
  for (const it of items || []) h += heightOf(it);
  return h;
}

// The tallest the list's view may be on a display that high (the main display's height, not the whole desktop's).
export function maxListHeight(displayHeight) {
  const h = Math.floor(Number(displayHeight) || 0) - ANCHOR_BOTTOM - TOP_MARGIN - 2 * BORDER;
  return Math.max(MIN_ROWS * ROW_H + 2 * PAD, h);
}

// What is seen of it: the whole list, or the cap.
export const viewHeight = (items, displayHeight) => Math.min(listHeight(items), maxListHeight(displayHeight));

// Where row i starts and ends inside the list (from its top edge, padding included); null for no such row.
export function rowSpan(items, i) {
  const list = items || [];
  if (!(i >= 0 && i < list.length)) return null;
  let top = PAD;
  for (let k = 0; k < i; k++) top += heightOf(list[k]);
  return { top, bottom: top + heightOf(list[i]) };
}

// The scroll offset that shows row i in a view that high, moving as little as possible from `offset`; the first
// and the last row bring the list's padding with them, so the list rests at its very top or end.
export function offsetToShow(items, i, offset, view) {
  const total = listHeight(items), max = Math.max(0, total - view);
  const cur = Math.max(0, Math.min(max, Number(offset) || 0));
  const r = rowSpan(items, i);
  if (!r) return cur;
  const first = (items || []).findIndex((it) => !isSep(it));
  let last = -1;
  (items || []).forEach((it, k) => { if (!isSep(it)) last = k; });
  const top = i === first ? 0 : r.top, bottom = i === last ? total : r.bottom;
  if (top < cur) return Math.max(0, top);
  if (bottom > cur + view) return Math.min(max, bottom - view);
  return cur;
}

// The offset the list opens at: the checked row in the middle of the view (0 when everything fits or none is checked).
export function openOffset(items, view) {
  const total = listHeight(items), max = Math.max(0, total - view);
  const i = (items || []).findIndex((it) => !isSep(it) && it[2]);
  const r = rowSpan(items, i);
  if (!r || !max) return 0;
  return Math.max(0, Math.min(max, Math.round((r.top + r.bottom) / 2 - view / 2)));
}

// The rows as sdk/menunav.js reads them (stepIndex, edgeIndex, matchIndex): '-' or { label }.
export const navItems = (items) => (items || []).map((it) => (isSep(it) ? '-' : { label: String(it[1] ?? '') }));

// One page for Page Up / Page Down: the row a view's height away from row i, at least one row on.
export function pageIndex(items, i, dir, view) {
  const list = items || [];
  const rows = list.map((it, k) => (isSep(it) ? -1 : k)).filter((k) => k >= 0);
  if (!rows.length) return -1;
  const at = rows.indexOf(i);
  if (at < 0) return dir > 0 ? rows[0] : rows[rows.length - 1];
  const step = Math.max(1, Math.floor((view - 2 * PAD) / ROW_H) - 1);
  return rows[Math.max(0, Math.min(rows.length - 1, at + dir * step))];
}

// ---- the language list with its search field (0.8.10, sdk/langpicker.jsx) ----
// The panel holds the field (SEARCH_H with the space under it) above the list, inside PAD; the list's own padding is
// LIST_PAD. The list keeps the height it opens with while results come and go, so the field never moves.
export const SEARCH_H = 36;         // sdk/langpicker.jsx LANG_SEARCH_H
export const LIST_PAD = 4;          // sdk/langpicker.jsx LANG_PAD
export const SEARCH_W = 324;        // the panel's width: "Español (Argentina) · Spanish (Argentina)" whole, the longest row

// The list's height under the field: every row when they fit, else what the display leaves (never below MIN_ROWS).
export function searchListHeight(items, displayHeight) {
  const rows = listHeight(items) - 2 * PAD + 2 * LIST_PAD;
  const room = maxListHeight(displayHeight) - 2 * PAD - SEARCH_H;
  return Math.min(rows, Math.max(MIN_ROWS * ROW_H + 2 * LIST_PAD, room));
}

// The whole panel's height, its border included.
export const searchPanelHeight = (items, displayHeight) => 2 * BORDER + 2 * PAD + SEARCH_H + searchListHeight(items, displayHeight);

// The panel's width on a display that wide, with the list `right` px from its right edge.
export const searchPanelWidth = (displayWidth, right) => Math.max(200, Math.min(SEARCH_W, Math.floor(Number(displayWidth) || 0) - right - 12));
