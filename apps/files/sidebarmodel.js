// sidebarmodel.js — the order of Files' sidebar (GitHub #303, docs/FILES.md "Sidebar"). Favorites: Recents, Home,
// Applications and the user folders, then the folders the person dragged there, in the order the person dragged them
// to (prefs.sideOrder); a built-in item can be taken out (prefs.hiddenSide) and brought back from Files → Settings →
// Sidebar. Locations: This Computer, Network, the disks and servers, the Trash last. Then the cloud accounts, then
// Tags. Pure: node-tested by server/tests/files_sidebar_model_test.mjs.

// the built-in Favorites, in their usual order
export const FAV_BUILTIN = ['recent', 'home', 'apps', 'desktop', 'documents', 'downloads', 'pictures', 'music', 'videos'];
export const LOCATION_ITEMS = ['computer', 'network', 'volumes', 'trash'];
// what Files → Settings → Sidebar switches on and off (#411: the Cloud section too)
export const SIDEBAR_ITEMS = [...FAV_BUILTIN, ...LOCATION_ITEMS, 'cloud', 'tags'];
// the sections, top to bottom
export const SECTIONS = ['favorites', 'locations', 'cloud', 'tags'];

// Whether two answers of lord.fs.volumes() are the same disks for Files: every field but their free bytes. Those move
// with every write anywhere on the computer (a download, a build, a log), nothing in Files shows them from this list
// (the status bar asks fs.free of the folder on screen, and the same look draws it again when its rounded text would
// change), and counting them drew the whole window again at every look.
export function sameVolumes(a, b) {
  const key = (l) => JSON.stringify((Array.isArray(l) ? l : []).map(({ free, ...v }) => v));
  return key(a) === key(b);
}

// a person's folder in the order: "fav:" and its path (a built-in id never has a colon)
export const favKey = (path) => `fav:${path}`;
export const isFavKey = (k) => typeof k === 'string' && k.startsWith('fav:');
export const favPath = (k) => (isFavKey(k) ? k.slice(4) : null);

// Every Favorites key in the person's order (the hidden ones too, so that one brought back is where it was).
// saved: prefs.sideOrder (null: the usual order); builtins: the built-in ids there are here (a user folder that
// doesn't exist isn't one), in FAV_BUILTIN's order; favPaths: the person's folders, oldest first.
// A built-in missing from saved goes after the one before it in the usual order; a new folder of the person's, last.
export function favoritesOrder(saved, builtins, favPaths) {
  const all = [...builtins, ...(favPaths || []).map(favKey)];
  if (!Array.isArray(saved) || !saved.length) return all;
  const known = new Set(all);
  const out = [];
  for (const k of saved) if (known.has(k) && !out.includes(k)) out.push(k);
  for (let i = 0; i < all.length; i++) {
    const k = all[i];
    if (out.includes(k)) continue;
    if (isFavKey(k)) { out.push(k); continue; }
    let at = 0;
    for (let j = i - 1; j >= 0; j--) { const p = out.indexOf(all[j]); if (p >= 0) { at = p + 1; break; } }
    out.splice(at, 0, k);
  }
  return out;
}

// What the sidebar shows of that order: without the built-ins the person took out.
export const visibleFavorites = (order, hidden) => order.filter((k) => isFavKey(k) || !(hidden || []).includes(k));

// Where a dragged item lands when dropped on another: before it when dragged up, after it when dragged down.
export function dropSide(order, from, to) {
  const a = order.indexOf(from), b = order.indexOf(to);
  if (a < 0 || b < 0 || a === b) return null;
  return a < b ? 'after' : 'before';
}

// The order after dragging `from` onto `to` (dropSide says which side); unchanged when either isn't in it.
export function moveFavorite(order, from, to) {
  const side = dropSide(order, from, to);
  if (!side) return order;
  const out = order.filter((k) => k !== from);
  const at = out.indexOf(to) + (side === 'after' ? 1 : 0);
  out.splice(at, 0, from);
  return out;
}

// hiddenSide after taking an item out of the sidebar, or bringing it back
export const hideItem = (hidden, id) => ((hidden || []).includes(id) ? hidden : [...(hidden || []), id]);
export const showItem = (hidden, id) => (hidden || []).filter((x) => x !== id);

// #411: "Show All Items" in Files → Settings → Sidebar. On when no item is taken out; switching it shows every item
// (on) or takes every one out (off) in one click. Items that aren't switches (a person's folder) stay as they are.
export const allItemsShown = (hidden) => SIDEBAR_ITEMS.every((id) => !(hidden || []).includes(id));
export function setAllItems(hidden, on) {
  const rest = (hidden || []).filter((id) => !SIDEBAR_ITEMS.includes(id));
  return on ? rest : [...rest, ...SIDEBAR_ITEMS];
}

// #411 point 1: the master switch (prefs.sidebarOff, false by default): the whole sidebar, its toolbar button in a
// narrow window too. Files → Settings → Sidebar and View → Show Sidebar bring it back.
export const sidebarShown = (prefs) => !(prefs && prefs.sidebarOff === true);

// #411 point 2: a section with nothing to show has no title either. counts: section → how many rows it shows now;
// the sections to draw, top to bottom.
export const shownSections = (counts) => SECTIONS.filter((s) => (counts && counts[s]) > 0);

// What prefs.sideOrder keeps: only what can be in it (a built-in id or a person's folder), at most 64.
export function cleanOrder(order) {
  if (!Array.isArray(order)) return null;
  const out = [];
  for (const k of order) {
    if (typeof k !== 'string' || k.length > 4100 || out.includes(k)) continue;
    if (FAV_BUILTIN.includes(k) || (isFavKey(k) && k.length > 5)) out.push(k);
    if (out.length >= 64) break;
  }
  return out.length ? out : null;
}
