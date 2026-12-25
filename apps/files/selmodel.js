// selmodel.js — what the keys and the pointer select in Files' views, as data, no screen (GitHub #600, #484). Every
// function works on the rows the person sees, in the order they are drawn: in the list, an unfolded folder's items too;
// in the column view, one column. The keys and Shift looked only at the folder's own items before, so from inside an
// unfolded folder ↓ jumped to the top of the list and took folders nobody had chosen (#600).
//
// A selection has two ends: the anchor (where Shift's range starts) and the lead (the item the keys are on). Shift
// selects exactly what is between them, so it takes back as well as adds. An end that is no longer shown, or no longer
// selected, isn't one: the first selected item is, and with nothing selected there is none.
// Tests: server/tests/files_selection_test.mjs.

const parentOf = (p) => p.slice(0, Math.max(0, p.lastIndexOf('/')));

// where each path is among the rows
export function indexRows(rows) {
  const at = new Map();
  rows.forEach((e, i) => { if (!at.has(e.path)) at.set(e.path, i); });
  return at;
}

// the two ends now, as indexes (-1: none). at: indexRows(rows)
export function endsOf(at, { selected, anchor, lead }) {
  const valid = (p) => (p && selected.has(p) && at.has(p) ? at.get(p) : -1);
  let a = valid(anchor), l = valid(lead);
  if (a < 0) {
    for (const p of selected) { const i = at.get(p); if (i !== undefined && (a < 0 || i < a)) a = i; }
    l = a;                                    // the lead belongs to the range that anchor started
  }
  return { anchor: a, lead: l < 0 ? a : l };
}

const pathsOf = (rows, i, j) => rows.slice(Math.min(i, j), Math.max(i, j) + 1).map((e) => e.path);

// the selection with the lead moved to row `to`: that row alone, or with extend (Shift) from the anchor to it
export function selectTo(rows, at, sel, to, extend = false) {
  if (!rows[to]) return null;
  const path = rows[to].path;
  const a = extend ? endsOf(at, sel).anchor : -1;
  if (a < 0) return { selected: new Set([path]), anchor: path, lead: path };
  return { selected: new Set(pathsOf(rows, a, to)), anchor: rows[a].path, lead: path };
}

// Shift + click on a row: from the anchor to it; with no anchor, that row alone
export function clickRange(rows, at, sel, path) {
  const to = at.get(path);
  return to === undefined ? { selected: new Set([path]), anchor: path, lead: path } : selectTo(rows, at, sel, to, true);
}

// An arrow held down: its repeats are counted and applied once a frame, together. Drawing the list can take longer than the
// keyboard's repeat (33 ms), and then one move for each repeat never let a frame out: nothing seemed to answer, and after 10 s
// the watchdog stopped the app (GitHub #484). apply({ key, shift, lead, n }), lead the item they start from. drop(): another
// key came first, so what wasn't drawn yet isn't applied: Delete takes what the person sees selected, never an item further on.
export function heldSteps(apply, frame) {
  let p = null;
  return {
    add(key, shift, lead) {
      if (p && p.key === key && p.shift === shift && p.lead === lead) { p.n++; return; }
      const mine = p = { key, shift, lead, n: 1 };
      frame(() => { if (p === mine) { p = null; apply(mine); } });
    },
    drop() { p = null; },
  };
}

// Where a key takes the lead from row i of n (-1: nothing selected, the first row; End the last). step: 1 or -1 along
// the rows, or { rows: 1 | -1, cols, groups } a line of cards up or down (groups: how many items each group has, as each
// one starts a line of its own). At an end it stays where it is.
export function stepIndex(i, n, step) {
  if (!(n > 0)) return -1;
  if (step === 'home') return 0;
  if (step === 'end') return n - 1;
  if (i < 0) return 0;
  if (typeof step === 'number') return Math.max(0, Math.min(n - 1, i + step));
  const cols = Math.max(1, step.cols | 0);
  let start = 0, g = 0;
  const groups = (step.groups && step.groups.length ? step.groups : [n]).filter((x) => x > 0);
  while (g < groups.length - 1 && i >= start + groups[g]) { start += groups[g]; g++; }
  const at = i - start, size = groups[g], col = at % cols;
  if (step.rows > 0) {
    if (at + cols < size) return i + cols;
    if (Math.floor(at / cols) < Math.floor((size - 1) / cols)) return start + size - 1;       // the last line is shorter
    return g + 1 < groups.length ? start + size + Math.min(col, groups[g + 1] - 1) : i;
  }
  if (at >= cols) return i - cols;
  if (!g) return i;
  const above = groups[g - 1], line = Math.floor((above - 1) / cols) * cols;
  return start - above + Math.min(line + col, above - 1);
}

// The column view's rows for a key: the column of the lead (else of the first selected item), else the deepest one with
// an item picked down the chain, else the first. pool: columnEntries' items (colview.js), column after column.
export function columnRows(pool, at, sel, chain = []) {
  if (!pool.length) return pool;
  let i = endsOf(at, sel).lead;
  for (let k = chain.length - 1; i < 0 && k >= 0; k--) if (at.has(chain[k])) i = at.get(chain[k]);
  return columnOf(pool, pool[Math.max(0, i)].path);
}
export function columnOf(pool, path) {
  const dir = parentOf(path);
  return pool.filter((e) => parentOf(e.path) === dir);
}

// the first row whose name starts with what was typed (lower case), or -1
export const typedIndex = (rows, text) => rows.findIndex((e) => e.name.toLowerCase().startsWith(text));

// What an action on whole items takes: an item inside a folder that is taken too goes with it. A range over an unfolded
// folder holds the folder and what is in it: copied one by one, those items would come twice, and moved or sent to the
// Trash they would be gone with the folder before their turn.
export function topmost(paths) {
  if (paths.length < 2) return paths;
  const all = new Set(paths);
  return paths.filter((p) => {
    for (let d = parentOf(p); d; d = parentOf(d)) if (all.has(d)) return false;
    return true;
  });
}
