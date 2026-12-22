// scrollmemo.js — where each tab of a Files window was scrolled to (GitHub #407 point 2): going to another tab and
// back, or swapping the panes of the split view, finds the list where it was left instead of at the top. One record
// per slot: a tab (its id) for the pane with the keys, 'other' for the split view's other pane. A record holds the
// place it was taken in, so a tab that went to another folder opens that one at the top. Kept in a ref, not in the
// tabs' React state: a scroll must not draw the whole window again. Pure: node-tested by
// server/tests/files_scrollmemo_test.mjs.

// The most slots kept (a window with many tabs opened and closed): the oldest go first
export const MEMO_MAX = 64;
export const OTHER = 'other';

// What identifies a place for the memo (apps/files/index.jsx scrollKey without the tab)
export const placeKey = (loc) => (loc ? `${loc.type}|${loc.path || ''}|${loc.inner || ''}|${loc.color || ''}|${loc.root || ''}|${loc.query || ''}` : '');

// Where the slot's list opens for this place: the kept offset, or the top (another place, or nothing kept)
export function scrollFor(memo, slot, key) {
  const r = memo && memo.get(slot);
  return r && r.key === key && Number.isFinite(r.y) && r.y > 0 ? r.y : 0;
}

// The list of the slot was scrolled to y (in this place)
export function noteScroll(memo, slot, key, y) {
  if (!memo || typeof key !== 'string') return;
  const v = Number.isFinite(y) && y > 0 ? Math.round(y) : 0;
  const r = memo.get(slot);
  if (r && r.key === key && r.y === v) return;
  memo.delete(slot);
  memo.set(slot, { key, y: v });
  while (memo.size > MEMO_MAX) memo.delete(memo.keys().next().value);
}

// The split view's panes swap (splitmodel.js swapPanes): the active tab's record goes to the other pane and back
export function swapScroll(memo, slot) {
  if (!memo) return;
  const a = memo.get(slot), b = memo.get(OTHER);
  memo.delete(slot); memo.delete(OTHER);
  if (b) memo.set(slot, b);
  if (a) memo.set(OTHER, a);
}

// Split on: the other pane opens at the active pane's place, where the active pane is now
export function copyScroll(memo, from, to) {
  if (!memo) return;
  const r = memo.get(from);
  memo.delete(to);
  if (r) memo.set(to, { ...r });
}

// A tab closed, or the split view off: its record goes
export const forgetScroll = (memo, slot) => { if (memo) memo.delete(slot); };
