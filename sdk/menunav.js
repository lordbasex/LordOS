// menunav.js — how a menu answers the keyboard and the pointer, with no screen. Flow's menus and menu bar
// (themes/default/components/Menu.jsx, MenuBar.jsx), Classic's (themes/classic/components/Menu.jsx and the
// window's menu strip) and the apps' right-click menus (sdk/contextmenu.jsx) read these rules. Tested by
// server/tests/menu_nav_test.mjs.
//
//   selectable(item)                       a row the highlight can rest on (not '-', a header, swatches or disabled)
//   stepIndex(items, active, dir)          the next (+1) or previous (-1) one, wrapping; -1 when there is none
//   edgeIndex(items, end)                  the first one, or the last one with end = true (Home, End)
//   menuAction(e, rtl)                     what a key does in an open menu ('next', 'open', 'back', 'type'…)
//   typeAhead(state, ch, now, ms)          the letters typed so far ({ buf, at }), reset after a pause
//   matchIndex(items, active, buf)         the next row whose label starts with them
//   subPlace(parent, width, area, rtl)     where a submenu goes: { x, side }, beside the parent on the side with room
//   aiming(from, to, box, side)            the pointer is on its way to the open submenu (the safe triangle)
//   barIndex(count, at, dir)               the menu of a bar after (dir +1) or before (-1) this one, wrapping:
//                                          'open' on a row without a submenu and 'back' in a top menu move along
//                                          the bar
//   barHover(open, name)                   the pointer came onto a bar's menu title: the menu to open now (that
//                                          one, when another of the bar's menus is open; #190), or null
//   MENU_MAX_W                             (0.8.10) no menu is wider than this: a longer label (a window's title in
//                                          the Window menu) is cut with an ellipsis at its end, its shortcut stays
//   menuWidth(items, { min, max, area, row })  a menu's width: its widest row (row(item) → px, a theme's own
//                                          paddings), at least min, at most max and the display's width less a margin
//
// Directions follow the reading order: in Arabic and Hebrew → goes back and ← opens a submenu, because the menus
// and their submenus are mirrored.

// The submenu under the pointer opens after this pause, so passing over a row on the way to another does not flash
// its submenu; on the way to an open submenu the pointer gets longer before another row takes over.
export const SUB_DELAY = 180;
export const SUB_GRACE = 400;
// Letters typed further apart than this start a new search.
export const TYPE_MS = 900;

export const selectable = (it) => !!it && it !== '-' && typeof it === 'object' && !it.header && !it.swatches && !it.note && !it.disabled;

export function stepIndex(items, active, dir) {
  const list = items || [];
  const n = list.length;
  if (!n) return -1;
  // with nothing highlighted ↓ starts at the top and ↑ at the bottom
  const from = active >= 0 && active < n ? active : dir > 0 ? -1 : n;
  for (let k = 1; k <= n; k++) {
    const i = (((from + dir * k) % n) + n) % n;
    if (selectable(list[i])) return i;
  }
  return -1;
}

export const edgeIndex = (items, end = false) => stepIndex(items, -1, end ? -1 : 1);

// e: { key, char, ctrl, alt, meta }. A printable character with no modifier (other than Shift) searches the labels.
export function menuAction(e, rtl = false) {
  const k = e && e.key;
  if (k === 'ArrowDown') return 'next';
  if (k === 'ArrowUp') return 'prev';
  if (k === 'Home' || k === 'PageUp') return 'first';
  if (k === 'End' || k === 'PageDown') return 'last';
  if (k === 'Enter' || k === ' ' || k === 'Space') return 'activate';
  if (k === 'Escape') return 'close';
  if (k === 'ArrowRight') return rtl ? 'back' : 'open';
  if (k === 'ArrowLeft') return rtl ? 'open' : 'back';
  if (!e || e.ctrl || e.alt || e.meta) return null;
  const ch = typeof e.char === 'string' ? e.char : '';
  return ch.length && /\S/u.test(ch) && [...ch].length === 1 ? 'type' : null;
}

export function typeAhead(state, ch, now, ms = TYPE_MS) {
  const fresh = !state || !state.buf || now - state.at > ms;
  return { buf: (fresh ? '' : state.buf) + String(ch).toLocaleLowerCase(), at: now };
}

const labelOf = (it) => (selectable(it) && typeof it.label === 'string' ? it.label.trim().toLocaleLowerCase() : '');

// One letter (or the same letter again and again) goes to the next row that starts with it, round the menu; more
// letters narrow the search and keep the current row while it still matches. -1: no row matches.
export function matchIndex(items, active, buf) {
  const list = items || [];
  const n = list.length;
  if (!n || !buf) return -1;
  const chars = [...buf];
  const same = chars.every((c) => c === chars[0]);
  const tries = same && chars.length > 1 ? [buf, chars[0]] : [buf];
  for (const want of tries) {
    const start = want.length > 1 && want === buf ? Math.max(active, 0) : active + 1;
    for (let k = 0; k < n; k++) {
      const i = (((start + k) % n) + n) % n;
      if (labelOf(list[i]).startsWith(want)) return i;
    }
  }
  return -1;
}

// parent: { x, w } of the open menu; width: the submenu's; area: { x, w } of the display (or the window, for an
// app's menu). The submenu starts at the parent's far edge in the reading direction, overlapping it by `overlap`;
// with no room there it goes to the other side, and with room on neither, to the side with more of it.
export function subPlace(parent, width, area, rtl = false, overlap = 4, margin = 4) {
  const lo = area.x + margin, hi = area.x + area.w - margin;
  const right = parent.x + parent.w - overlap, left = parent.x + overlap - width;
  const fitsRight = right + width <= hi, fitsLeft = left >= lo;
  let side = rtl ? 'left' : 'right';
  if (side === 'right' && !fitsRight && (fitsLeft || parent.x - lo > hi - (parent.x + parent.w))) side = 'left';
  else if (side === 'left' && !fitsLeft && (fitsRight || hi - (parent.x + parent.w) > parent.x - lo)) side = 'right';
  const x = side === 'right' ? right : left;
  return { x: Math.round(Math.max(lo, Math.min(x, hi - width))), side };
}

// The safe triangle: from the point the pointer was at, the triangle to the near edge of the submenu's box
// ({ x, y, w, h }) holds the point it is at now. While it does, the row under it does not take over yet.
export function aiming(from, to, box, side) {
  if (!from || !to || !box) return false;
  if (from.x === to.x && from.y === to.y) return false;
  const ex = side === 'left' ? box.x + box.w : box.x;
  const a = from, b = { x: ex, y: box.y - 4 }, c = { x: ex, y: box.y + box.h + 4 };
  const cross = (p, q, r) => (q.x - p.x) * (r.y - p.y) - (q.y - p.y) * (r.x - p.x);
  const d1 = cross(a, b, to), d2 = cross(b, c, to), d3 = cross(c, a, to);
  const neg = d1 < 0 || d2 < 0 || d3 < 0, pos = d1 > 0 || d2 > 0 || d3 > 0;
  return !(neg && pos);
}

export const barIndex = (count, at, dir) => (count > 0 ? (((at + dir) % count) + count) % count : -1);

// A menu bar: while one of its menus is open, moving the pointer onto another title opens that one (no click), as
// every menu bar does. With none open, or on the open one's own title, nothing changes: a click opens and closes.
// open: the open menu's name or null; name: the title under the pointer.
export const barHover = (open, name) => (open && name && open !== name ? name : null);

// (0.8.10) How wide a menu is. A menu as wide as its longest row stretched across the whole screen for a window
// with a long title (a browser tab's) in the Window menu; and a fixed width cut labels a translation makes longer.
// The menu is as wide as its widest row, between min and MENU_MAX_W (and inside the display, less 8 px on each
// side); a row wider than that cuts its label with an ellipsis at its end and keeps its shortcut (each theme's row
// gives its label flex: 1 and textOverflow: 'ellipsis', the shortcut and the submenu's arrow after it).
export const MENU_MAX_W = 420;
export function menuWidth(items, { min = 0, max = MENU_MAX_W, area = 0, row } = {}) {
  let w = min;
  for (const it of items || []) {
    if (!it || it === '-' || typeof it !== 'object' || it.label == null) continue;
    const need = row(it);
    if (Number.isFinite(need) && need > w) w = need;
  }
  const cap = Math.max(0, area > 0 ? Math.min(max, area - 16) : max);
  return Math.ceil(Math.min(Math.max(w, Math.min(min, cap)), cap));
}

// A submenu, at any depth, holds a row only the person chooses (never, final). The row that opens it then carries a
// mark of no size (handsDeny never), so lord-server refuses an agent's keys while the parent menu is open: the key that
// would open the submenu is asked before the submenu is on the screen (docs/HANDS.md, handsPopup). A submenu that is
// not a list yet (made when opened) counts as holding one.
// What a row says to its own node (handsDeny): 'never', true for any other handsDeny it carries, else undefined. One
// test for the row's mark and for the submenu's (holdsPersonRow), so a row the helper counts is always marked itself.
export const rowDeny = (it) => (!it || typeof it !== 'object' || !it.handsDeny ? undefined : it.handsDeny === 'never' ? 'never' : true);
export const holdsPersonRow = (items) => (!Array.isArray(items) ? !!items
  : items.some((it) => !!it && typeof it === 'object' && (rowDeny(it) !== undefined || it.final === true || (!!it.submenu && holdsPersonRow(it.submenu)))));
// A row's handsFinal, one test for LordOS's own menus and a skin's (appskinmodel.js skinMenuMark): final true; a danger
// or destructive row 'auto' (final inside a person-only surface or the lent window), unless it says final: false
export const rowFinal = (it) => (!it || typeof it !== 'object' ? undefined : it.final === true ? true : it.final === false ? undefined : it.danger || it.destructive ? 'auto' : undefined);
export const SUBMENU_MARK_STYLE = Object.freeze({ position: 'absolute', left: 0, top: 0, width: 0, height: 0 });
