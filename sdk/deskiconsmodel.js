// deskiconsmodel.js — the icons on the desktop (files of the XDG Desktop folder, places, app launchers) as plain data:
// the grid of each display, where every icon goes, the two arrangements, the saved cells, the keyboard, the launcher
// list, the .desktop files other systems left there, names made safe to show and the Desktop folder's rules. Pure: no
// React, no lord.*, so server/tests/desk_icons_model_test.mjs checks it with node. The runtime is sdk/deskicons.js and
// the component sdk/deskicons.jsx (docs/DESKTOP-ICONS.md).
//
// Names: sdk/desktopmodel.js is the virtual desktops' model; everything here says "desk icons".
//
// The grid (one per display, keyed by its connector like the wallpapers: deskDisplayKey):
//   - cells follow the icon size (ICON_SIZES: s 32 px icons in 76×76 cells, m 48 in 92×96, l 64 in 108×116, xl 96 in
//     140×152), MARGIN px inside the display's work area;
//   - the flow is column-major from the START edge: top to bottom, then the next column towards the end edge (left to
//     right in English, right to left in Arabic or Hebrew). A cell is kept LOGICALLY: col 0 is the start edge's column in
//     every language, so a right-to-left language mirrors the arrangement as it mirrors the rest of the interface;
//   - obstacles (the widgets' rectangles, a theme's own: Workspaces' empty-activity card, Celeste's hover edges) take
//     every cell they touch: icons flow around them.
//
// Two arrangements: 'keep' (Keep Arranged: sorted, folders first, nothing stored per icon) and 'manual' (arranged by
// hand: an icon keeps the cell it was dropped on). In 'manual' a saved cell that is gone (a smaller screen, a larger
// icon size) or taken shows the icon on the nearest free cell FOR DISPLAY ONLY: the saved cell stays, and the icon goes
// back when the room comes back (the widgets' rule).
//
// Never more icons than cells: when there are more, the last free cell is the "N more — Show in Files" tile.
//
// Keys: an icon's key is its file name for a file (a file name never holds '/'), PLACE_PREFIX + id for a place and
// APP_PREFIX + launcher id for a launcher, so the three can never collide.

// ---- sizes and limits ----
export const ICON_SIZES = {
  s: { icon: 32, cellW: 76, cellH: 76, font: 11, lines: 2 },
  m: { icon: 48, cellW: 92, cellH: 96, font: 12, lines: 2 },
  l: { icon: 64, cellW: 108, cellH: 116, font: 12, lines: 2 },
  xl: { icon: 96, cellW: 140, cellH: 152, font: 13, lines: 2 },
};
export const SIZE_ORDER = ['s', 'm', 'l', 'xl'];
export const DEFAULT_SIZE = 'm';
export const MARGIN = 12;
export const MAX_LAUNCHERS = 64;
export const MAX_POSITIONS = 500;           // saved cells per display; the least recently moved go first
export const LAUNCHER_GRACE_MS = 30 * 24 * 3600 * 1000;   // an uninstalled app's launcher is kept hidden this long
export const ARRANGE = ['keep', 'manual'];
export const SORT_KEYS = ['name', 'kind', 'date', 'size'];
// 'drives': disks that plug in; 'internal': the ones inside the computer (0.8.10.3), which follow 'drives' until chosen
export const PLACES = ['home', 'trash', 'drives', 'internal', 'network'];
export const DISPLAY_MODES = ['main', 'all'];
export const PLACE_PREFIX = '/place/';
export const APP_PREFIX = '/app/';
export const MORE_KEY = '/more';
export const SELECTED_LINES = 5;            // a selected icon shows its whole name on up to this many lines

export const sizeOf = (s) => ICON_SIZES[SIZE_ORDER.includes(s) ? s : DEFAULT_SIZE];
export const cleanSize = (s) => (SIZE_ORDER.includes(s) ? s : DEFAULT_SIZE);
// Ctrl + wheel: one size up (+1) or down (-1), within the four
export function stepSize(s, dir) {
  const i = SIZE_ORDER.indexOf(cleanSize(s));
  return SIZE_ORDER[Math.max(0, Math.min(SIZE_ORDER.length - 1, i + (dir > 0 ? 1 : dir < 0 ? -1 : 0)))];
}
// the same rule as the wallpapers' (sdk/wallpapermodel.js displayWallpaperKey): the connector, never a model name
export const deskDisplayKey = (d) => (d && typeof d.connector === 'string' && d.connector ? d.connector : `#${d?.id ?? 0}`);
export const placeKey = (id) => `${PLACE_PREFIX}${id}`;
export const appKey = (id) => `${APP_PREFIX}${id}`;
export const isFileKey = (k) => typeof k === 'string' && k.length > 0 && !k.includes('/');

// ---- the grid ----
const num = (v) => (Number.isFinite(v) ? v : 0);

// The grid of a work area ({ x, y, w, h }, logical pixels) for an icon size. rtl: the start edge is the right one.
export function deskGridOf(area, size = DEFAULT_SIZE, rtl = false, margin = MARGIN) {
  const z = sizeOf(size);
  const a = { x: num(area?.x), y: num(area?.y), w: Math.max(0, num(area?.w)), h: Math.max(0, num(area?.h)) };
  const cols = Math.max(0, Math.floor((a.w - 2 * margin) / z.cellW));
  const rows = Math.max(0, Math.floor((a.h - 2 * margin) / z.cellH));
  return { ...a, cols, rows, cw: z.cellW, ch: z.cellH, icon: z.icon, size: cleanSize(size), rtl: !!rtl, margin };
}
export const cellCount = (g) => g.cols * g.rows;
export const inGrid = (g, col, row) => Number.isInteger(col) && Number.isInteger(row) && col >= 0 && row >= 0 && col < g.cols && row < g.rows;
// The pixels of a logical cell
export function cellRect(g, col, row) {
  const x = g.rtl ? g.x + g.w - g.margin - (col + 1) * g.cw : g.x + g.margin + col * g.cw;
  return { x, y: g.y + g.margin + row * g.ch, w: g.cw, h: g.ch };
}
// The logical cell under a point, or null outside the grid
export function cellAtPoint(g, x, y) {
  const px = g.rtl ? g.x + g.w - g.margin - x : x - g.x - g.margin;
  const col = Math.floor(px / g.cw), row = Math.floor((y - g.y - g.margin) / g.ch);
  return inGrid(g, col, row) ? { col, row } : null;
}
// The nearest logical cell to a point, clamped into the grid (a drop just past the last column)
export function nearestCellToPoint(g, x, y) {
  if (!g.cols || !g.rows) return null;
  const px = g.rtl ? g.x + g.w - g.margin - x : x - g.x - g.margin;
  const col = Math.max(0, Math.min(g.cols - 1, Math.floor(px / g.cw)));
  const row = Math.max(0, Math.min(g.rows - 1, Math.floor((y - g.y - g.margin) / g.ch)));
  return { col, row };
}
export const flowIndex = (g, col, row) => col * g.rows + row;
export const cellOfIndex = (g, i) => ({ col: Math.floor(i / g.rows), row: i % g.rows });
const ck = (col, row) => `${col},${row}`;

const overlaps = (a, b) => a.x < b.x + b.w && a.x + a.w > b.x && a.y < b.y + b.h && a.y + a.h > b.y;
// The cells any obstacle touches (a Set of "col,row")
export function blockedCells(g, obstacles) {
  const out = new Set();
  for (const o of obstacles || []) {
    if (!o || !(o.w > 0) || !(o.h > 0)) continue;
    for (let c = 0; c < g.cols; c++) {
      for (let r = 0; r < g.rows; r++) if (overlaps(cellRect(g, c, r), o)) out.add(ck(c, r));
    }
  }
  return out;
}
// The free cells in flow order
export function freeCells(g, blocked) {
  const out = [];
  for (let i = 0; i < cellCount(g); i++) {
    const c = cellOfIndex(g, i);
    if (!blocked || !blocked.has(ck(c.col, c.row))) out.push(c);
  }
  return out;
}
// The free cell nearest to (col, row) that isn't in `taken` (a Set of "col,row"), or null when every cell is taken.
// Ties go to the earlier one in flow order, so the result never depends on the language.
export function nearestFreeCell(g, taken, col, row) {
  let best = null, bd = Infinity;
  const c0 = Math.max(0, Math.min(g.cols - 1, Number.isInteger(col) ? col : 0));
  const r0 = Math.max(0, Math.min(g.rows - 1, Number.isInteger(row) ? row : 0));
  for (let i = 0; i < cellCount(g); i++) {
    const c = cellOfIndex(g, i);
    if (taken.has(ck(c.col, c.row))) continue;
    const d = (c.col - c0) ** 2 + (c.row - r0) ** 2;
    if (d < bd) { bd = d; best = c; }
  }
  return best;
}

// ---- order ----
const collator = (a, b) => {
  const x = String(a).toLowerCase(), y = String(b).toLowerCase();
  return x < y ? -1 : x > y ? 1 : 0;
};
const extKey = (n) => { const i = String(n).lastIndexOf('.'); return i > 0 ? String(n).slice(i + 1).toLowerCase() : ''; };
// Keep Arranged's order: folders first, then by the key; equal ones by name. compare: the session's name order
// (sdk/collate.js compareNames: natural, case and accents aside); a plain one for tests.
export function sortItems(items, sortBy = 'name', compare = collator) {
  const by = SORT_KEYS.includes(sortBy) ? sortBy : 'name';
  const name = (a, b) => compare(a.label ?? a.name ?? a.key, b.label ?? b.name ?? b.key);
  return [...items].sort((a, b) => {
    const d = (b.dir ? 1 : 0) - (a.dir ? 1 : 0);
    if (d) return d;
    if (by === 'kind') { const k = collator(a.dir ? '' : extKey(a.name ?? ''), b.dir ? '' : extKey(b.name ?? '')); if (k) return k; }
    if (by === 'date') { const k = num(b.mtime) - num(a.mtime); if (k) return k; }       // newest first, as Files
    if (by === 'size') { const k = num(b.size) - num(a.size); if (k) return k; }         // largest first
    return name(a, b);
  });
}

// ---- where every icon goes ----
// items: [{ key, name?, label?, dir?, mtime?, size?, fixed? }] in the order wanted for a fresh placement: fixed ones
// (places) first. saved: { [key]: [col, row, stamp] } for this display. Returns
//   { placed: [{ key, col, row, x, y, w, h, saved }], more: null | { count, col, row, x, y, w, h }, order: [keys] }
// where `order` is the flow order of the placed icons (⇧+click ranges, Home/End, type-ahead) and `saved` is false for an
// icon shown away from its saved cell (or with none).
export function layoutIcons({ items, grid: g, obstacles = [], arrange = 'keep', saved = {}, sortBy = 'name', compare } = {}) {
  const blocked = blockedCells(g, obstacles);
  const free = freeCells(g, blocked);
  const list = Array.isArray(items) ? items.filter((it) => it && typeof it.key === 'string') : [];
  const fixed = list.filter((it) => it.fixed), rest = list.filter((it) => !it.fixed);
  const ordered = arrange === 'manual' ? [...fixed, ...rest] : [...fixed, ...sortItems(rest, sortBy, compare)];
  const room = free.length;
  // the overflow tile takes the last free cell when not everything fits
  const shownN = ordered.length > room ? Math.max(0, room - 1) : ordered.length;
  const taken = new Set(blocked);
  const placed = [];
  const put = (it, c, isSaved) => { taken.add(ck(c.col, c.row)); placed.push({ key: it.key, col: c.col, row: c.row, ...cellRect(g, c.col, c.row), saved: isSaved }); };
  if (arrange === 'manual') {
    // first the icons whose saved cell is there and free (the earliest saved wins a clash), then the others in order
    const want = ordered.map((it) => {
      const s = saved && Object.prototype.hasOwnProperty.call(saved, it.key) ? saved[it.key] : null;
      return { it, s: Array.isArray(s) && inGrid(g, s[0], s[1]) ? s : null, raw: Array.isArray(s) ? s : null };
    });
    // which ones are shown at all: the first shownN in order, keeping those with a saved cell ahead of new ones
    const keep = new Set([...want.filter((w) => w.raw), ...want.filter((w) => !w.raw)].slice(0, shownN).map((w) => w.it.key));
    const shown = want.filter((w) => keep.has(w.it.key));
    const late = [];
    for (const w of [...shown].sort((a, b) => num(a.s?.[2]) - num(b.s?.[2]))) {
      if (w.s && !taken.has(ck(w.s[0], w.s[1]))) put(w.it, { col: w.s[0], row: w.s[1] }, true);
      else late.push(w);
    }
    // the tile's cell is kept out while the others look for room
    const tile = ordered.length > room && room > 0 ? lastFree(free, taken) : null;
    if (tile) taken.add(ck(tile.col, tile.row));
    for (const w of shown.filter((x) => late.includes(x))) {
      const c = w.raw ? nearestFreeCell(g, taken, w.raw[0], w.raw[1]) : firstFreeIn(free, taken);
      if (c) put(w.it, c, false);
    }
    if (tile) taken.delete(ck(tile.col, tile.row));
  } else {
    for (let i = 0; i < shownN; i++) put(ordered[i], free[i], false);
  }
  let more = null;
  if (ordered.length > placed.length && room > 0) {
    const c = lastFree(free, taken);
    if (c) more = { count: ordered.length - placed.length, col: c.col, row: c.row, ...cellRect(g, c.col, c.row) };
  }
  const order = [...placed].sort((a, b) => flowIndex(g, a.col, a.row) - flowIndex(g, b.col, b.row)).map((p) => p.key);
  return { placed, more, order };
}
const firstFreeIn = (free, taken) => free.find((c) => !taken.has(ck(c.col, c.row))) || null;
function lastFree(free, taken) {
  for (let i = free.length - 1; i >= 0; i--) if (!taken.has(ck(free[i].col, free[i].row))) return free[i];
  return null;
}

// ---- saved cells ----
// settings.desktopIcons.cells = { [display key]: { [icon key]: [col, row, stamp] } }; anything else is dropped
const DK = /^[A-Za-z0-9#._-]{1,40}$/;
export function cleanCells(raw) {
  const out = {};
  if (!raw || typeof raw !== 'object' || Array.isArray(raw)) return out;
  for (const [dk, m] of Object.entries(raw).slice(0, 16)) {
    if (!DK.test(dk) || !m || typeof m !== 'object' || Array.isArray(m)) continue;
    const rows = Object.entries(m).filter(([k, v]) => typeof k === 'string' && k.length > 0 && k.length <= 1024 && Array.isArray(v)
      && Number.isInteger(v[0]) && Number.isInteger(v[1]) && v[0] >= 0 && v[1] >= 0 && v[0] < 1000 && v[1] < 1000)
      .map(([k, v]) => [k, [v[0], v[1], Number.isFinite(v[2]) ? v[2] : 0]]);
    out[dk] = Object.fromEntries(capped(rows));
  }
  return out;
}
// the newest MAX_POSITIONS by stamp
const capped = (rows) => (rows.length <= MAX_POSITIONS ? rows : [...rows].sort((a, b) => b[1][2] - a[1][2]).slice(0, MAX_POSITIONS));
// cells after moving icons: moves [{ key, col, row }] on display dk at time `now`
export function withCells(cells, dk, moves, now) {
  const all = cleanCells(cells);
  const m = { ...(all[dk] || {}) };
  let t = Number.isFinite(now) ? now : 0;
  for (const mv of moves || []) if (mv && typeof mv.key === 'string' && Number.isInteger(mv.col) && Number.isInteger(mv.row)) m[mv.key] = [mv.col, mv.row, t++];
  return { ...all, [dk]: Object.fromEntries(capped(Object.entries(m))) };
}
// a renamed file keeps its cell on every display
export function renamedCells(cells, from, to) {
  const all = cleanCells(cells);
  const out = {};
  for (const [dk, m] of Object.entries(all)) {
    if (!Object.prototype.hasOwnProperty.call(m, from)) { out[dk] = m; continue; }
    const { [from]: v, ...rest } = m;
    out[dk] = { ...rest, [to]: v };
  }
  return out;
}
export function forgetCells(cells, keys) {
  const drop = new Set(keys || []);
  const all = cleanCells(cells);
  return Object.fromEntries(Object.entries(all).map(([dk, m]) => [dk, Object.fromEntries(Object.entries(m).filter(([k]) => !drop.has(k)))]));
}
// "Clean Up" / "Sort By" in the manual arrangement: the shown icons packed once in flow order (Clean Up keeps their
// order on screen; Sort By sorts them first). Returns the moves for withCells.
export function packedMoves(layout, g, obstacles, sortedKeys) {
  const free = freeCells(g, blockedCells(g, obstacles));
  const keys = sortedKeys || layout.order;
  return keys.slice(0, free.length).map((key, i) => ({ key, col: free[i].col, row: free[i].row }));
}
// Icons dropped on the grid: `keys` dragged with the pointer's icon `lead` landing on cell `at`; each keeps its offset
// from the lead when that cell is in the grid and free, else takes the nearest free one. `layout` is the current one.
export function dropMoves(g, obstacles, layout, keys, lead, at) {
  const by = new Map(layout.placed.map((p) => [p.key, p]));
  const moving = new Set(keys);
  const taken = blockedCells(g, obstacles);
  for (const p of layout.placed) if (!moving.has(p.key)) taken.add(ck(p.col, p.row));
  const l = by.get(lead);
  const out = [];
  for (const key of [lead, ...keys.filter((k) => k !== lead)]) {
    const p = by.get(key);
    if (!p || !l) continue;
    const want = { col: at.col + (p.col - l.col), row: at.row + (p.row - l.row) };
    const c = inGrid(g, want.col, want.row) && !taken.has(ck(want.col, want.row)) ? want : nearestFreeCell(g, taken, want.col, want.row);
    if (!c) continue;
    taken.add(ck(c.col, c.row));
    out.push({ key, col: c.col, row: c.row });
  }
  return out;
}

// ---- drag and drop (docs/DESKTOP-ICONS.md §3.7) ----
// What the node under the pointer takes, walking up its parents (the runtime's instances: { props, parent }), the way
// Files reads a drop place (apps/files/index.jsx dropOf / filesDropOf):
//   { kind: 'desk', root }       inside one of the desktops' own nodes (isDeskRoot(node)): the desktop decides by the
//                                point (a folder icon, the Trash place, a cell)
//   { kind: 'trash' }            a node with dropTrash (the Dock's or the taskbar's Trash, Files' sidebar)
//   { kind: 'dir', dir }         a node with dropPath: a folder that takes files (Files' views, tabs and sidebar)
//   { kind: 'app', fn, over }    a LordOS app's window that takes files (onFilesDrop, and onFilesOver when it has one)
//   { kind: 'none' }             anything else: a Linux window, the Dock, a panel, nothing
// The desktop's own folder icons carry dropPath too (for Files' drags), so the desktop is looked for first.
export function dropTargetOf(node, isDeskRoot = () => false) {
  for (let n = node, i = 0; n && i < 512; n = n.parent, i++) if (isDeskRoot(n)) return { kind: 'desk', root: n };
  for (let n = node, i = 0; n && i < 512; n = n.parent, i++) {
    const p = n.props || {};
    if (typeof p.dropPath === 'string' && p.dropPath) return { kind: 'dir', dir: p.dropPath };
    if (p.dropTrash) return { kind: 'trash' };
  }
  for (let n = node, i = 0; n && i < 512; n = n.parent, i++) {
    const p = n.props || {};
    if (typeof p.onFilesDrop === 'function') return { kind: 'app', fn: p.onFilesDrop, over: typeof p.onFilesOver === 'function' ? p.onFilesOver : null };
  }
  return { kind: 'none' };
}

// Whether an icon takes files dropped on it, and where they go: a folder, Home, a disk or a network place (their path);
// the Trash place takes them too, but to the Trash ('trash'); anything else (a file, a launcher) null.
export function dropIntoOf(it) {
  if (!it) return null;
  if (it.place === 'trash') return 'trash';
  if (it.place && typeof it.path === 'string' && it.path) return it.path;
  if (it.dir && typeof it.path === 'string' && it.path && !it.launcher) return it.path;
  return null;
}

// Icons dragged off their places and released. → one action:
//   { do: 'trash', paths, launchers }   to the Trash (files) and off the desktop (launchers)
//   { do: 'transfer', paths, dir, move } into a folder: `plan` says which and how (sdk/dragmodel.js: the same disk moves,
//                                       another one copies; ⌥ copies, Shift moves)
//   { do: 'cells' }                     onto a cell of the same desktop, arranged by hand: they stay there
//   { do: 'cross', dk }                 onto another display's desktop, arranged by hand with icons on every display
//   { do: 'app', paths, fn }            onto a LordOS app that takes files (its onFilesDrop)
//   { do: 'linux' }                     a Linux window took the paths (wayland.dragFiles): nothing left to do here
//   { do: 'appsOnly' }                  only apps were dragged onto a place for files: they don't go there (said)
//   { do: 'hook' }                      somewhere the desktop doesn't know: the theme's onDrop
//   { do: 'none' }                      nothing happens (kept arranged, or onto itself): they spring back
// items: the dragged items ({ key, path?, launcher? }); target: dropTargetOf's; hit: the desktop's item under the
// point when the target is a desktop (not one of the dragged ones), dk / fromDk: the display key there and the one the
// drag started on; arrange, displayMode: the prefs; plan(paths, dir) → { move, paths } (without it, a copy); taken: what a Linux window under the pointer agreed to ('' none).
export function deskDropAction({ items = [], target, hit = null, dk = null, fromDk = null, arrange = 'keep', displayMode = 'main', plan = (p) => ({ move: false, paths: p }), taken = '' } = {}) {
  const paths = items.filter((it) => it && isFileKey(it.key) && typeof it.path === 'string' && it.path).map((it) => it.path);
  const launchers = items.filter((it) => it && typeof it.launcher === 'string').map((it) => it.launcher);
  const own = (dir) => paths.some((p) => dir === p || dir.startsWith(`${p}/`));
  const send = (dir) => { const how = plan(paths, dir); return how.paths.length ? { do: 'transfer', paths: how.paths, dir, move: how.move } : { do: 'none' }; };
  const kind = target?.kind || 'none';
  if (kind === 'desk') {
    const into = hit && !items.some((it) => it && it.key === hit.key) ? dropIntoOf(hit) : null;
    if (into === 'trash') return paths.length || launchers.length ? { do: 'trash', paths, launchers } : { do: 'none' };
    if (into) {
      if (!paths.length) return launchers.length ? { do: 'appsOnly' } : { do: 'none' };
      if (own(into)) return { do: 'none' };
      return send(into);
    }
    if (arrange !== 'manual') return { do: 'none' };
    if (dk === fromDk) return { do: 'cells' };
    return displayMode === 'all' ? { do: 'cross', dk } : { do: 'none' };
  }
  if (kind === 'trash') return paths.length || launchers.length ? { do: 'trash', paths, launchers } : { do: 'none' };
  if (kind === 'dir') {
    if (target.dir === 'fav:') return { do: 'none' };                     // Files' "Add to Favorites": its own drags only
    if (!paths.length) return launchers.length ? { do: 'appsOnly' } : { do: 'none' };
    if (own(target.dir)) return { do: 'none' };
    return send(target.dir);
  }
  if (kind === 'app') {
    if (!paths.length) return launchers.length ? { do: 'appsOnly' } : { do: 'none' };
    return { do: 'app', paths, fn: target.fn };
  }
  if (taken && paths.length) return { do: 'linux' };
  return { do: 'hook' };
}

// Icons dropped on another display's desktop (arranged by hand, icons on every display): from cell `at` on, each takes
// the next free cell there in drag order. → the moves for withCells on that display.
export function crossMoves(g, obstacles, layout, keys, at) {
  const taken = blockedCells(g, obstacles);
  for (const p of layout.placed) if (!(keys || []).includes(p.key)) taken.add(ck(p.col, p.row));
  const out = [];
  for (const key of keys || []) {
    const c = nearestFreeCell(g, taken, at.col, at.row);
    if (!c) break;
    taken.add(ck(c.col, c.row));
    out.push({ key, col: c.col, row: c.row });
  }
  return out;
}
// The saved cells after icons moved from display fromDk to display toDk: forgotten there, kept here.
export function movedAcross(cells, fromDk, toDk, moves, now) {
  const keys = new Set((moves || []).map((m) => m.key));
  const all = cleanCells(cells);
  const out = { ...all, [fromDk]: Object.fromEntries(Object.entries(all[fromDk] || {}).filter(([k]) => !keys.has(k))) };
  return withCells(out, toDk, moves, now);
}

// A Linux app's files released over a desktop (wayland.takeDrop): the folder they are copied into. hit: the item under
// the point; deskDir: the Desktop folder (null while it doesn't exist yet: '' asks for it to be made). null: not taken
// (the Trash place: a message dragged from a mail app isn't thrown away by mistake; the drop is cancelled, as Files does).
export function linuxDropDir(hit, deskDir) {
  const into = dropIntoOf(hit);
  if (into === 'trash') return null;
  if (into) return into;
  return deskDir || '';
}

// ---- several displays ----
// Which display each icon is on. displays: [{ key, main }] in Settings → Displays' order; mode 'main' puts every icon on
// the main display; 'all' keeps an icon on the display its saved cell is on (when that display is connected), and the
// rest go to the main display first and flow onto the next ones as each fills (capacity(key) icons). A display that is
// gone leaves its icons on the main one (not saved there). Returns { [display key]: [item] }.
export function assignDisplays(items, displays, { mode = 'main', cells = {}, capacity = () => Infinity } = {}) {
  const ds = (displays || []).filter((d) => d && typeof d.key === 'string');
  const main = ds.find((d) => d.main) || ds[0];
  const out = Object.fromEntries(ds.map((d) => [d.key, []]));
  if (!main) return out;
  if (mode !== 'all') { out[main.key] = [...items]; return out; }
  const here = new Set(ds.map((d) => d.key));
  const homeOf = (it) => { for (const [dk, m] of Object.entries(cells || {})) if (here.has(dk) && m && Object.prototype.hasOwnProperty.call(m, it.key)) return dk; return null; };
  const rest = [];
  for (const it of items) { const dk = homeOf(it); if (dk) out[dk].push(it); else rest.push(it); }
  const flow = [main, ...ds.filter((d) => d !== main)];
  for (const it of rest) {
    const d = flow.find((x) => out[x.key].length < capacity(x.key)) || main;
    out[d.key].push(it);
  }
  return out;
}

// ---- the keyboard ----
// The icon an arrow key goes to from `from` (a key), in the layout's placed icons. key: 'ArrowUp' | 'ArrowDown' |
// 'ArrowLeft' | 'ArrowRight' | 'Home' | 'End'. Left and right are physical: in right to left, Right goes to the
// previous column. No icon in that direction: `from` itself. Nothing selected: the first icon.
export function keyTarget(layout, from, key, rtl = false) {
  const ps = layout.placed;
  if (!ps.length) return null;
  const order = layout.order;
  if (key === 'Home') return order[0];
  if (key === 'End') return order[order.length - 1];
  const cur = ps.find((p) => p.key === from);
  if (!cur) return order[0];
  let dc = 0, dr = 0;
  if (key === 'ArrowUp') dr = -1;
  else if (key === 'ArrowDown') dr = 1;
  else if (key === 'ArrowLeft') dc = rtl ? 1 : -1;
  else if (key === 'ArrowRight') dc = rtl ? -1 : 1;
  else return from;
  let best = null, bd = Infinity;
  for (const p of ps) {
    if (p === cur) continue;
    const c = p.col - cur.col, r = p.row - cur.row;
    // only what lies that way; along the axis first, then the nearest across it
    const along = dc ? c * dc : r * dr, across = dc ? Math.abs(r) : Math.abs(c);
    if (along <= 0) continue;
    const d = along * 1000 + across;
    if (d < bd) { bd = d; best = p; }
  }
  return best ? best.key : from;
}
// ⇧+click and ⇧+arrows: the keys from the anchor to `to` in flow order (both included)
export function rangeKeys(order, anchor, to) {
  const a = order.indexOf(anchor), b = order.indexOf(to);
  if (b < 0) return [];
  if (a < 0) return [to];
  return order.slice(Math.min(a, b), Math.max(a, b) + 1);
}
// Type-ahead: the first icon (in flow order, from the one after `from` when the typed text is a single repeated
// letter, else from `from` itself) whose shown name starts with `typed`, case aside. nameOf(key) → the shown name.
export function typeAheadTarget(order, nameOf, typed, from) {
  const q = String(typed || '').toLowerCase();
  if (!q || !order.length) return null;
  const cur = order.indexOf(from);
  // the same letter again and again ("sss"): the next name starting with it, round and round
  const cycle = [...q].every((ch) => ch === [...q][0]);
  const want = cycle ? [...q][0] : q;
  const begin = cur < 0 ? 0 : cycle ? cur + 1 : cur;
  for (let i = 0; i < order.length; i++) {
    const k = order[(begin + i) % order.length];
    if (String(nameOf(k) || '').toLowerCase().startsWith(want)) return k;
  }
  return null;
}
export const TYPE_AHEAD_MS = 900;          // a pause this long starts a new search, as Files

// ---- launchers ----
// settings.desktopIcons.launchers = [{ id, missing? }], ids validated with the Dock's own rules (sdk/dockmodel.js
// parseDockId, passed in so this file stays free of imports): 'app:', 'lpk:', 'desktop:', 'web:', 'flatpak:'. The
// app launcher itself ('shell:launcher') is no launcher. missing: since when (ms) its app isn't installed.
export function cleanLaunchers(raw, parseId) {
  const out = [];
  const seen = new Set();
  for (const e of Array.isArray(raw) ? raw : []) {
    const id = typeof e === 'string' ? e : e && typeof e === 'object' ? e.id : null;
    const p = typeof id === 'string' ? parseId(id) : null;
    if (!p || p.kind === 'shell' || seen.has(id)) continue;
    seen.add(id);
    const it = { id };
    if (e && typeof e === 'object' && Number.isFinite(e.missing) && e.missing > 0) it.missing = e.missing;
    out.push(it);
    if (out.length >= MAX_LAUNCHERS) break;
  }
  return out;
}
// → { list, added, full }: an id already there or invalid adds nothing; past MAX_LAUNCHERS it is refused (full)
export function addLauncher(raw, id, parseId) {
  const list = cleanLaunchers(raw, parseId);
  const p = typeof id === 'string' ? parseId(id) : null;
  if (!p || p.kind === 'shell' || list.some((x) => x.id === id)) return { list, added: false, full: false };
  if (list.length >= MAX_LAUNCHERS) return { list, added: false, full: true };
  return { list: [...list, { id }], added: true, full: false };
}
export const removeLaunchers = (raw, ids, parseId) => { const drop = new Set(ids || []); return cleanLaunchers(raw, parseId).filter((x) => !drop.has(x.id)); };
// Installed or not, now: a missing one is marked (shown no more), one back is unmarked, one missing for longer than
// LAUNCHER_GRACE_MS is dropped. isInstalled(id) → bool. Returns { list, shown: [ids], changed }.
export function pruneLaunchers(raw, isInstalled, now, parseId) {
  const list = cleanLaunchers(raw, parseId);
  let changed = false;
  const out = [];
  for (const it of list) {
    if (isInstalled(it.id)) {
      if (it.missing) changed = true;
      out.push({ id: it.id });
    } else if (!it.missing) {
      changed = true;
      out.push({ id: it.id, missing: now });
    } else if (now - it.missing > LAUNCHER_GRACE_MS) changed = true;
    else out.push(it);
  }
  return { list: out, shown: out.filter((x) => !x.missing).map((x) => x.id), changed };
}

// ---- .desktop files other systems left in the Desktop folder ----
// One whose FILE NAME (without .desktop) is the id of an installed app is shown as that app and opens it by its id;
// nothing in the file is read. installed: { desktop: Set of desktop ids, flatpak: Set of Flatpak ids }; validId(kind,
// key) → the typed id or null (sdk/dockmodel.js dockId). → 'desktop:<id>' | 'flatpak:<id>' | null (a plain file).
export function desktopFileApp(entry, installed, validId) {
  if (!entry || entry.dir || typeof entry.name !== 'string') return null;
  const m = /^(.+)\.desktop$/.exec(entry.name);
  if (!m) return null;
  const stem = m[1];
  const d = validId('desktop', stem);
  if (d && installed?.desktop?.has(stem)) return d;
  const f = validId('flatpak', stem);
  if (f && installed?.flatpak?.has(stem)) return f;
  return null;
}

// ---- names made safe to show ----
// A file name is untrusted (any program can write the Desktop folder): shown, it never carries control characters (a
// line break, ESC), which show as U+FFFD so the person sees something is odd, nor the bidi controls that reorder what
// follows them (U+202A–U+202E, U+2066–U+2069: "invoice‮fdp.exe" would show as "invoiceexe.pdf") nor zero-width
// marks, which are dropped. Runs of spaces stay (they are part of a name). Operations always use the real name.
// eslint-disable-next-line no-control-regex
const CONTROL = /[\u0000-\u001f\u007f-\u009f]/g;
const INVISIBLE = /[​-‏‪-‮⁠-⁩﻿￹-￻]/g;
export const NAME_SHOW_MAX = 255;
export function displayName(name, { hideExtension = false, dir = false } = {}) {
  if (typeof name !== 'string' || !name) return '';
  let s = name.replace(INVISIBLE, '').replace(CONTROL, '�');
  if (hideExtension && !dir) {
    const i = s.lastIndexOf('.');
    if (i > 0 && i < s.length - 1) s = s.slice(0, i);
  }
  const cps = [...s];
  if (cps.length > NAME_SHOW_MAX) s = `${cps.slice(0, NAME_SHOW_MAX - 1).join('')}…`;
  return s || '�';
}
// Whether a name had to be changed to be shown
export const nameIsOdd = (name) => typeof name === 'string' && displayName(name) !== name;

// A new name typed in the rename field: trimmed; null when it can't be a name (empty, '/', NUL, '.' or '..', more
// than 255 bytes of UTF-8: Files' rules, apps/files/names.js) or is the same.
export function renameTarget(oldName, typed) {
  const n = String(typed ?? '').trim();
  if (!n || n === oldName || n === '.' || n === '..' || n.includes('/') || n.includes('\0')) return null;
  if (utf8Bytes(n) > 255) return null;
  return n;
}
function utf8Bytes(s) {
  let n = 0;
  for (const ch of s) { const c = ch.codePointAt(0); n += c < 0x80 ? 1 : c < 0x800 ? 2 : c < 0x10000 ? 3 : 4; }
  return n;
}
// The part of a name the rename field selects first: all but the extension (a folder: all)
export function stemRange(name, dir) {
  const i = String(name).lastIndexOf('.');
  return !dir && i > 0 ? [0, i] : [0, String(name).length];
}

// ---- the Desktop folder ----
// XDG_DESKTOP_DIR from ~/.config/user-dirs.dirs (conf: its text, home: the home folder, no trailing slash):
//   { path }            the folder to show ("$HOME/<relative>", or an absolute path inside the home)
//   { none: 'home' }    it is the home folder itself ($HOME: what xdg-user-dirs-update writes when the folder is missing):
//                       never shown, the whole home on the desktop is never right
//   { none: 'invalid' } a path with '..', outside the home, or not in either form: nothing is shown
// With no line for it (or no file) it is $HOME/Desktop, as xdg-user-dirs' default.
export function parseDesktopDir(conf, home) {
  const h = String(home || '').replace(/\/+$/, '');
  const lines = String(conf || '').split('\n').filter((l) => /^\s*XDG_DESKTOP_DIR\s*=/.test(l));
  if (!lines.length) return { path: `${h}/Desktop` };
  const m = /^\s*XDG_DESKTOP_DIR\s*=\s*"([^"]*)"\s*$/.exec(lines[lines.length - 1]);
  if (!m) return { none: 'invalid' };
  let v = m[1];
  if (v === '$HOME' || v === '$HOME/' || v === h || v === `${h}/`) return { none: 'home' };
  if (v.startsWith('$HOME/')) v = v.slice(6);
  else if (h && v.startsWith(`${h}/`)) v = v.slice(h.length + 1);
  else return { none: 'invalid' };
  const parts = v.split('/').filter(Boolean);
  if (!parts.length) return { none: 'home' };
  if (parts.some((p) => p === '..' || p === '.')) return { none: 'invalid' };
  return { path: `${h}/${parts.join('/')}` };
}
// Where a resolved folder may be: inside the home (not the home itself) or a mounted disk of the user's, never under a
// hidden folder of the home (~/.config, ~/.local: where the system keeps what it reads to launch things; the C side
// refuses writes there anyway, fsops_protected) and never a protected folder (lord.fs.stat's `protected`).
const under = (p, dir) => p === dir || p.startsWith(`${dir}/`);
export function desktopDirState(real, stat, home) {
  const h = String(home || '').replace(/\/+$/, '');
  if (!stat) return 'missing';
  if (!stat.dir) return 'notDir';
  const p = String(real || '').replace(/\/+$/, '');
  if (!p || p === h || under(h, p)) return 'home';
  const inHome = !!h && under(p, h);
  const onDisk = /^\/(run\/)?media\/[^/]+\/[^/]+/.test(p);
  if (!inHome && !onDisk) return 'outside';
  if (inHome && p.slice(h.length + 1).split('/').some((s) => s.startsWith('.'))) return 'protected';
  if (stat.protected === true) return 'protected';
  return 'ok';
}

// ---- preferences ----
// settings.desktopIcons (new key, no migration: missing reads as the defaults):
//   { on: { [theme id]: bool }, size, arrange, sortBy, places: { [theme id]: { home, trash, drives, internal, network } },
//     display: 'main' | 'all', previews, launchers: [{ id, missing? }], cells: { [display key]: { [key]: [c, r, t] } } }
// A theme's defaults come from its theme.json "desktopIcons": { "default": bool, "places": [...] } (sdk/thememeta.js).
const THEME = /^[a-z][a-z0-9-]{0,39}$/;
const boolMap = (m) => (m && typeof m === 'object' && !Array.isArray(m)
  ? Object.fromEntries(Object.entries(m).filter(([k, v]) => THEME.test(k) && typeof v === 'boolean')) : {});
function placesMap(m) {
  if (!m || typeof m !== 'object' || Array.isArray(m)) return {};
  const out = {};
  for (const [k, v] of Object.entries(m)) {
    if (!THEME.test(k) || !v || typeof v !== 'object') continue;
    out[k] = Object.fromEntries(PLACES.filter((p) => typeof v[p] === 'boolean').map((p) => [p, v[p]]));
  }
  return out;
}
export function cleanDeskPrefs(raw, parseId = () => null) {
  const r = raw && typeof raw === 'object' && !Array.isArray(raw) ? raw : {};
  return {
    on: boolMap(r.on),
    size: cleanSize(r.size),
    arrange: ARRANGE.includes(r.arrange) ? r.arrange : 'keep',
    sortBy: SORT_KEYS.includes(r.sortBy) ? r.sortBy : 'name',
    places: placesMap(r.places),
    display: DISPLAY_MODES.includes(r.display) ? r.display : 'main',
    previews: r.previews !== false,
    launchers: cleanLaunchers(r.launchers, parseId),
    cells: cleanCells(r.cells),
  };
}
// theme: { id, desktopIcons: { default, places } } (cleanThemeMeta's); → the effective choices for that theme
export function deskPrefsFor(raw, theme, parseId) {
  const p = cleanDeskPrefs(raw, parseId);
  const id = theme && THEME.test(theme.id || '') ? theme.id : '';
  const meta = theme?.desktopIcons || {};
  const on = Object.prototype.hasOwnProperty.call(p.on, id) ? p.on[id] : meta.default === true;
  const defPlaces = Array.isArray(meta.places) ? meta.places : [];
  const own = p.places[id] || {};
  const places = Object.fromEntries(PLACES.map((k) => [k, typeof own[k] === 'boolean' ? own[k] : defPlaces.includes(k)]));
  // before 0.8.10.3 'drives' was every disk: a theme or a saved choice that doesn't name 'internal' still means both
  if (typeof own.internal !== 'boolean' && !defPlaces.includes('internal')) places.internal = places.drives;
  return { ...p, on, places, themeId: id };
}
// The settings value after a change: { on } and { places: { home: true } } apply to `themeId` only; the rest to all.
export function deskPrefsPatch(raw, themeId, change, parseId) {
  const p = cleanDeskPrefs(raw, parseId);
  const out = { ...p };
  for (const [k, v] of Object.entries(change || {})) {
    if (k === 'on' && THEME.test(themeId || '')) out.on = { ...p.on, [themeId]: v === true };
    else if (k === 'places' && THEME.test(themeId || '') && v && typeof v === 'object') out.places = { ...p.places, [themeId]: { ...(p.places[themeId] || {}), ...Object.fromEntries(PLACES.filter((x) => typeof v[x] === 'boolean').map((x) => [x, v[x]])) } };
    else if (k === 'size') out.size = cleanSize(v);
    else if (k === 'arrange' && ARRANGE.includes(v)) out.arrange = v;
    else if (k === 'sortBy' && SORT_KEYS.includes(v)) out.sortBy = v;
    else if (k === 'display' && DISPLAY_MODES.includes(v)) out.display = v;
    else if (k === 'previews') out.previews = v !== false;
    else if (k === 'launchers') out.launchers = cleanLaunchers(v, parseId);
    else if (k === 'cells') out.cells = cleanCells(v);
  }
  return out;
}
// theme.json "desktopIcons": { "default": true, "places": ["drives"] } → { default, places } (anything else dropped)
export function cleanThemeDeskIcons(v) {
  if (!v || typeof v !== 'object' || Array.isArray(v)) return null;
  return { default: v.default === true, places: Array.isArray(v.places) ? PLACES.filter((p) => v.places.includes(p)) : [] };
}

// ---- <DesktopIcons /> props (deskicons.jsx): a style re-renders its desktop whenever any window changes (a terminal's
// spinning title four times a second), handing new objects and closures that say the same. The callbacks (on…,
// menuItems) are called through the newest props, so they never decide a re-render; the rest is the same when each
// prop is the same value, or an object or array whose own entries are the same values (a display, an area, a look,
// a list of obstacles of such rects). A function anywhere else (area or obstacles as a function of the display) is
// compared as itself: its result may differ.
export const isDeskCallback = (k) => k === 'menuItems' || /^on[A-Z]/.test(k);
const sameEntry = (a, b) => {
  if (a === b) return true;
  if (!a || !b || typeof a !== 'object' || typeof b !== 'object') return false;
  if (Array.isArray(a) !== Array.isArray(b)) return false;
  if (Array.isArray(a)) return a.length === b.length && a.every((x, i) => x === b[i] || sameFlat(x, b[i]));
  return sameFlat(a, b);
};
function sameFlat(a, b) {
  if (!a || !b || typeof a !== 'object' || typeof b !== 'object' || Array.isArray(a) || Array.isArray(b)) return false;
  const ka = Object.keys(a), kb = Object.keys(b);
  return ka.length === kb.length && ka.every((k) => Object.prototype.hasOwnProperty.call(b, k) && a[k] === b[k]);
}
export function sameDeskProps(a, b) {
  const ka = Object.keys(a), kb = Object.keys(b);
  if (ka.length !== kb.length) return false;
  for (const k of ka) {
    if (!Object.prototype.hasOwnProperty.call(b, k)) return false;
    if (isDeskCallback(k)) {
      // a callback that comes or goes (onChangeWallpaper={null} hides the item) is a change; another closure is not
      if ((typeof a[k] === 'function') !== (typeof b[k] === 'function') || (typeof a[k] !== 'function' && a[k] !== b[k])) return false;
    } else if (!sameEntry(a[k], b[k])) return false;
  }
  return true;
}
