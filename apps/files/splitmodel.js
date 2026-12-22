// splitmodel.js — Files' split view as data, no screen: two panes side by side in one window, each with its own place,
// history, view and selection. The pane that has the keys (the active one) is the window's tab, drawn by Files with all
// its machinery; the other pane keeps the same fields here and is drawn by apps/files/splitpane.jsx. Activating the
// other pane swaps the two, so every action (menus, keys, the skin's view model) keeps working on "the tab" unchanged.
// Node-tested by server/tests/files_split_model_test.mjs; docs/FILES.md "Split view".

// What a pane keeps of its own: the same fields as a tab (apps/files/index.jsx newTab)
export const PANE_FIELDS = ['loc', 'back', 'fwd', 'view', 'sort', 'zoom', 'group', 'chain', 'sortChosen'];
// Below this width (the files' area, without the sidebar) the panes go one above the other (a Workspaces tile)
export const SPLIT_STACK_W = 640;
// The most paths the other pane keeps selected, and the most history steps it keeps (as a tab: 50)
const SEL_MAX = 10000;
const HISTORY_MAX = 50;

export const otherSide = (side) => (side === 'end' ? 'start' : 'end');

// The pane fields of a tab (or of a pane), copied: never the tab's id or anything else
export function paneOf(tab) {
  const p = {};
  for (const k of PANE_FIELDS) if (tab && tab[k] !== undefined) p[k] = tab[k];
  if (!Array.isArray(p.back)) p.back = [];
  if (!Array.isArray(p.fwd)) p.fwd = [];
  if (!Array.isArray(p.chain)) p.chain = [];
  return p;
}

// Split on: the other pane opens at the same place as the active one, in its view, with a history of its own. The
// active pane is the one at the start (left in left-to-right, right in right-to-left).
export function splitOpen(tab) {
  const p = paneOf(tab);
  return { other: { ...p, back: [], fwd: [], chain: [] }, sel: [], side: 'start' };
}

// F3 / View → Split View: on with the tab's place, off drops the other pane (the active one stays as the tab)
export const splitToggle = (split, tab) => (split ? null : splitOpen(tab));

// The other pane becomes the active one: the tab takes its fields and its selection, the pane keeps the tab's, and the
// active side moves to where the other pane was drawn (the panes stay where they are on screen). selected: the active
// pane's selection now (a Set or an array). Returns { tab, split, selected } (selected an array).
export function swapPanes(tab, split, selected) {
  if (!split || !split.other) return { tab, split, selected: [...(selected || [])] };
  const mine = paneOf(tab);
  // every pane field comes from the incoming pane, a missing one included (a Recents pane without sortChosen must not
  // keep the outgoing folder's chosen sort)
  const inc = paneOf(split.other);
  const next = { ...tab };
  for (const k of PANE_FIELDS) { if (k in inc) next[k] = inc[k]; else delete next[k]; }
  next.sortChosen = !!inc.sortChosen;
  return {
    tab: next,
    split: { other: mine, sel: [...(selected || [])].slice(0, SEL_MAX), side: otherSide(split.side) },
    selected: (split.sel || []).slice(0, SEL_MAX),
  };
}

// Which pane is drawn first in the row (the start edge) and which second: 'active' | 'other'
export const paneOrder = (split) => (split && split.side === 'end' ? ['other', 'active'] : ['active', 'other']);

// Whether the panes go one above the other: a narrow files' area
export const splitStacked = (width) => typeof width === 'number' && width > 0 && width < SPLIT_STACK_W;

// The folder of the other pane that copies and moves go to (F5, F6, "Copy to Other Pane"), or null: only a folder of the
// disk (never the Recents, a tag, the Trash, the Network page or the inside of an archive)
export function otherDir(split) {
  const l = split && split.other && split.other.loc;
  if (!l || l.type !== 'dir' || typeof l.path !== 'string' || !l.path.startsWith('/')) return null;
  return l.path;
}

// What "Copy/Move to Other Pane" may do with these paths: null when nothing, else { dir, paths } with the items that
// would land on themselves or inside themselves left out (a folder into its own subfolder)
export function transferPlan(split, paths) {
  const r = transferCheck(split, paths);
  return r.reason ? null : r;
}
// The same with why nothing goes: { reason: 'noFolder' } (the other pane shows no disk folder), 'same' (every item is
// already there, or is that folder or holds it), 'none' (nothing selected, or nothing on disk: the Trash, Applications)
export function transferCheck(split, paths) {
  const dir = otherDir(split);
  if (!dir) return { reason: 'noFolder' };
  const disk = (Array.isArray(paths) ? paths : []).filter((p) => typeof p === 'string' && p.startsWith('/'));
  if (!disk.length) return { reason: 'none' };
  const parent = (p) => { const i = p.lastIndexOf('/'); return i <= 0 ? '/' : p.slice(0, i); };
  const ok = disk.filter((p) => parent(p) !== dir && dir !== p && !dir.startsWith(`${p}/`));
  return ok.length ? { dir, paths: ok } : { reason: 'same' };
}

// "Open in Other Pane" (a folder's menu): the other pane goes there without becoming the active one, a step of its
// history as a tab's navigate makes
export function otherNavigate(split, loc, viewOf = () => ({}), same = (a, b) => JSON.stringify(a) === JSON.stringify(b)) {
  if (!split || !split.other || !loc || same(loc, split.other.loc)) return split;
  const o = split.other;
  return { ...split, sel: [], other: { ...o, ...viewOf(loc), loc, back: [...o.back, { ...o.loc, chain: o.chain || [] }].slice(-HISTORY_MAX), fwd: [], chain: [] } };
}

// A split kept for a window (winStates) or read back: anything malformed is no split at all
export function cleanSplit(s) {
  if (!s || typeof s !== 'object' || !s.other || typeof s.other !== 'object') return null;
  const l = s.other.loc;
  if (!l || typeof l !== 'object' || typeof l.type !== 'string') return null;
  return {
    other: paneOf(s.other),
    sel: Array.isArray(s.sel) ? s.sel.filter((p) => typeof p === 'string').slice(0, SEL_MAX) : [],
    side: s.side === 'end' ? 'end' : 'start',
  };
}

// The keys of the split view, from a key event ({ key, shift, ctrl, alt, meta }): 'toggle' (F3), 'switch' (Tab, only
// while split and when no control has the keyboard's focus ring), 'copy' (F5), 'move' (F6), or null. Shift+Tab is left
// to the keyboard focus (sdk/focus.js), so the controls stay reachable: it enters them, and Tab then walks them with
// the ring showing. Ctrl+Tab stays the tabs' key, ⌥Tab the shell's.
export function splitKey(e, { split, ringed = false } = {}) {
  if (!e || e.ctrl || e.alt || e.meta) return null;
  if (e.key === 'F3' && !e.shift) return 'toggle';
  if (!split) return null;
  if (e.key === 'Tab' && !e.shift && !ringed) return 'switch';
  if (e.key === 'F5' && !e.shift) return 'copy';
  if (e.key === 'F6' && !e.shift) return 'move';
  return null;
}
