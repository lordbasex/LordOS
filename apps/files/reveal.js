// reveal.js — "Show in folder": Files opened on a folder with one item selected and scrolled into sight
// (sdk/sysopen.js revealPath: wm.open('files', { args: { path: <its folder>, select: <its name> } }), what a Linux app's
// FileManager1.ShowItems, the desktop's "Show in Files" and Mail reach). Pure: node tests import it
// (server/tests/files_model_test.mjs).

// The item's path from the folder and the name given, or null for a name that is no single entry of that folder.
export function revealedPath(dir, name) {
  if (typeof dir !== 'string' || !dir.startsWith('/') || typeof name !== 'string') return null;
  if (!name || name === '.' || name === '..' || /[/\0]/.test(name)) return null;
  return `${dir === '/' ? '' : dir.replace(/\/+$/, '')}/${name}`;
}

// Where the view scrolls so the item's box ({ y, h } in the content's space) is in sight: null when it already is
// (whole), else the offset that puts it in the middle, never below 0.
export function revealOffset(box, viewH, offset) {
  if (!box || !(viewH > 0) || !(box.h >= 0)) return null;
  const at = offset > 0 ? offset : 0;
  if (box.y >= at && box.y + box.h <= at + viewH) return null;
  return Math.max(0, Math.round(box.y - (viewH - box.h) / 2));
}

// Where the view scrolls so the item the keys moved to (its box as above) is in sight: just enough, so the list goes on
// line by line under a held arrow; null when it already is. first: nothing is above it, so the very top.
export function followOffset(box, viewH, offset, { first = false, margin = 4 } = {}) {
  if (!box || !(viewH > 0) || !(box.h >= 0)) return null;
  const at = offset > 0 ? offset : 0;
  const top = first ? 0 : Math.max(0, Math.round(box.y - margin)), end = Math.round(box.y + box.h + margin);
  if (top < at || end - top > viewH) return top === at ? null : top;
  return end > at + viewH ? end - viewH : null;
}
