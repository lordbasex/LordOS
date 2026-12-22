// files_sidebar_model_test.mjs — Files' sidebar (GitHub #303, apps/files/sidebarmodel.js): the Favorites' order with
// Home among them, a built-in taken out and brought back, dragging to reorder, new items landing where they belong.
import assert from 'node:assert';
import {
  FAV_BUILTIN, LOCATION_ITEMS, SIDEBAR_ITEMS, SECTIONS, favoritesOrder, visibleFavorites, dropSide, moveFavorite, hideItem, showItem,
  cleanOrder, favKey, favPath, isFavKey, allItemsShown, setAllItems, sidebarShown, shownSections,
  sameVolumes,
} from '../../apps/files/sidebarmodel.js';

// Home is a Favorite, right after Recents; Locations end with the Trash; sections: Favorites, Locations, Cloud, Tags
assert.deepEqual(FAV_BUILTIN.slice(0, 3), ['recent', 'home', 'apps']);
assert.ok(!LOCATION_ITEMS.includes('home'));
assert.equal(LOCATION_ITEMS[LOCATION_ITEMS.length - 1], 'trash');
assert.deepEqual(SECTIONS, ['favorites', 'locations', 'cloud', 'tags']);
assert.equal(new Set(SIDEBAR_ITEMS).size, SIDEBAR_ITEMS.length);
assert.ok(SIDEBAR_ITEMS.includes('home') && SIDEBAR_ITEMS.includes('trash') && SIDEBAR_ITEMS.includes('tags'));

// #303 point 6: the Tags section is shown unless the person takes it out (a switch of its own in Settings → Sidebar,
// "Remove from Sidebar" on its title), and comes back the same way
{
  const { readFileSync } = await import('node:fs');
  const src = (p) => readFileSync(new URL(`../../${p}`, import.meta.url), 'utf8');
  assert.match(src('apps/files/prefs.js'), /hiddenSide: \[\],/);                                  // shown by default
  assert.deepEqual(hideItem([], 'tags'), ['tags']);
  assert.deepEqual(showItem(['home', 'tags'], 'tags'), ['home']);
  assert.match(src('apps/files/dialogs.jsx'), /<Line t=\{t\} label=\{placeName\('tags'\)\} on=\{!p\.hiddenSide\.includes\('tags'\)\} onChange=\{\(\) => flip\('hiddenSide', 'tags'\)\} \/>/);
  const idx = src('apps/files/index.jsx');
  assert.match(idx, /sections\.includes\('tags'\) && <View onContextMenu=\{\(ev\) => sideMenu\(ev, \[\{ label: tr\('files\.side\.remove'\), onClick: \(\) => hideSideItem\('tags'\) \}\]\)\}>/);
  // the title and the colors go together: the colors only when side('tags'), the title only when there are colors
  assert.match(idx, /const tagRows = side\('tags'\) \? Object\.entries\(TAG_COLORS\)/);
}

const built = ['recent', 'home', 'apps', 'desktop', 'documents', 'downloads', 'pictures'];
const favs = ['/home/ana/Work', '/home/ana/Projects'];
// no order kept: the usual one, the person's folders last
const usual = favoritesOrder(null, built, favs);
assert.deepEqual(usual, [...built, 'fav:/home/ana/Work', 'fav:/home/ana/Projects']);
assert.deepEqual(favoritesOrder([], built, []), built);

// drag Downloads above Home, then Projects to the top
let o = moveFavorite(usual, 'downloads', 'home');
assert.deepEqual(o.slice(0, 4), ['recent', 'downloads', 'home', 'apps']);
assert.equal(dropSide(usual, 'downloads', 'home'), 'before');
assert.equal(dropSide(usual, 'home', 'downloads'), 'after');
assert.equal(dropSide(usual, 'home', 'home'), null);
assert.equal(dropSide(usual, 'home', 'nope'), null);
o = moveFavorite(o, favKey('/home/ana/Projects'), 'recent');
assert.equal(o[0], 'fav:/home/ana/Projects');
// dragged down: after the one dropped on
const down = moveFavorite(usual, 'recent', 'apps');
assert.deepEqual(down.slice(0, 3), ['home', 'apps', 'recent']);
assert.deepEqual(moveFavorite(usual, 'recent', 'nope'), usual, 'nothing moves when the target is unknown');
assert.equal(moveFavorite(usual, 'recent', 'recent'), usual);
// the saved order comes back the same
assert.deepEqual(favoritesOrder(o, built, favs), o);

// the person's order survives what changes around it
// a new folder dragged to Favorites goes last
assert.deepEqual(favoritesOrder(o, built, [...favs, '/x']).slice(-1), ['fav:/x']);
// a folder removed from Favorites leaves the order
assert.ok(!favoritesOrder(o, built, ['/home/ana/Work']).includes('fav:/home/ana/Projects'));
// a user folder that appears (Pictures made later) goes after the one before it in the usual order
const without = favoritesOrder(moveFavorite(favoritesOrder(null, built.filter((k) => k !== 'documents'), []), 'downloads', 'recent'), built.filter((k) => k !== 'documents'), []);
const withDocs = favoritesOrder(without, built, []);
assert.equal(withDocs.indexOf('documents'), withDocs.indexOf('desktop') + 1);
// a built-in missing from an old order whose predecessors are all gone goes first
assert.equal(favoritesOrder(['apps'], ['recent', 'apps'], [])[0], 'recent');
// keys that aren't here any more, and duplicates, are dropped
assert.deepEqual(favoritesOrder(['videos', 'home', 'home', 'fav:/gone', 'recent'], ['recent', 'home'], []), ['home', 'recent']);

// a built-in taken out stays in the order (it comes back where it was); the person's folders are never hidden
const hidden = hideItem([], 'home');
assert.deepEqual(hidden, ['home']);
assert.equal(hideItem(hidden, 'home'), hidden, 'hiding twice changes nothing');
assert.deepEqual(visibleFavorites(o, hidden).includes('home'), false);
assert.ok(favoritesOrder(o, built, favs).includes('home'));
assert.deepEqual(visibleFavorites(o, showItem(hidden, 'home')), o);
assert.deepEqual(visibleFavorites(['fav:/a', 'recent'], ['fav:/a', 'recent']), ['fav:/a'], 'a folder of the person\'s is removed, not hidden');
assert.deepEqual(showItem(undefined, 'x'), []);
assert.deepEqual(hideItem(undefined, 'x'), ['x']);

// what is kept in settings.json
assert.equal(cleanOrder(null), null);
assert.equal(cleanOrder([]), null);
assert.deepEqual(cleanOrder(['home', 'home', 'evil', 42, 'fav:', 'fav:/a', 'trash']), ['home', 'fav:/a'], 'only Favorites keys, once');
assert.equal(cleanOrder(Array.from({ length: 100 }, (_, i) => `fav:/f${i}`)).length, 64);
assert.equal(cleanOrder([`fav:/${'x'.repeat(5000)}`]), null);
assert.equal(favPath('fav:/a/b'), '/a/b');
assert.equal(favPath('home'), null);
assert.ok(isFavKey(favKey('/a')) && !isFavKey('desktop'));
console.log('files-sidebar-model-test: ok');

// #411: more sidebar options. Point 1: a master switch, on by default and for every older settings.json (no key)
{
  assert.equal(sidebarShown({}), true);
  assert.equal(sidebarShown(undefined), true);
  assert.equal(sidebarShown({ sidebarOff: false }), true);
  assert.equal(sidebarShown({ sidebarOff: true }), false);
  assert.equal(sidebarShown({ sidebarOff: 'yes' }), true);                                         // only a real true hides it
  const { readFileSync } = await import('node:fs');
  const src = (p) => readFileSync(new URL(`../../${p}`, import.meta.url), 'utf8');
  assert.match(src('apps/files/prefs.js'), /sidebarOff: false,/);                                   // the old behaviour: no migration
  const idx = src('apps/files/index.jsx');
  // off: no sidebar pane, no toolbar button and no overlay in a narrow window, no width taken from the files
  assert.match(idx, /const sideInW = sb\.narrow \|\| !sideOn \? 0 : sideW;/);
  assert.match(idx, /\{sb\.narrow \|\| !sideOn \? null : <View style=\{\{ width: sideW/);
  assert.match(idx, /\{sb\.narrow && sideOn \? <SidebarToggle/);
  assert.match(idx, /\{sb\.narrow && sb\.shown && sideOn \? <SidebarOverlay/);
  // and two ways back, each one click: View → Show Sidebar and the switch in Settings → Sidebar
  assert.match(idx, /label: tr\('files\.menu\.showSidebar'\), checked: sideOn, onClick: \(\) => setSidebarShown\(!sideOn\)/);
  const dlg = src('apps/files/dialogs.jsx');
  assert.match(dlg, /label=\{tr\('files\.settings\.sidebarShow'\)\} on=\{sidebarShown\(p\)\}/);
  assert.match(dlg, /label=\{tr\('files\.settings\.sidebarAll'\)\} on=\{allItemsShown\(p\.hiddenSide\)\}/);
  // point 3: the Cloud section has a switch of its own, and the sidebar honours it
  assert.ok(SIDEBAR_ITEMS.includes('cloud'));
  assert.match(dlg, /label=\{placeName\('cloud'\)\} on=\{!p\.hiddenSide\.includes\('cloud'\)\} onChange=\{\(\) => flip\('hiddenSide', 'cloud'\)\}/);
  assert.match(idx, /\{side\('cloud'\) && <CloudSection /);
  // every locale has the three new texts
  for (const loc of ['en', 'es', 'pt', 'de', 'ja', 'ar', 'zh-Hant']) {
    const j = JSON.parse(src(`assets/locales/${loc}/files.json`));
    for (const k of ['menu.showSidebar', 'settings.sidebarShow', 'settings.sidebarAll']) assert.ok(j[k], `${loc} ${k}`);
  }
}

// Point 4: every item on or off in one click; a person's own entries in hiddenSide (none today) are left alone
{
  assert.equal(allItemsShown([]), true);
  assert.equal(allItemsShown(undefined), true);
  assert.equal(allItemsShown(['trash']), false);
  assert.equal(allItemsShown(['cloud']), false);
  const off = setAllItems(['home'], false);
  assert.deepEqual([...off].sort(), [...SIDEBAR_ITEMS].sort());
  assert.equal(new Set(off).size, off.length);                                                    // no duplicates
  assert.equal(allItemsShown(off), false);
  assert.deepEqual(setAllItems(off, true), []);
  assert.deepEqual(setAllItems(['x-unknown', 'tags'], true), ['x-unknown']);
  assert.deepEqual(setAllItems(['x-unknown'], false), ['x-unknown', ...SIDEBAR_ITEMS]);
  assert.equal(allItemsShown(setAllItems(['tags', 'trash'], true)), true);
}

// Point 2: a section with nothing in it is left out, title and all; the order stays top to bottom
{
  assert.deepEqual(shownSections({ favorites: 3, locations: 2, cloud: 1, tags: 7 }), SECTIONS);
  assert.deepEqual(shownSections({ favorites: 0, locations: 2, tags: 7 }), ['locations', 'tags']);
  assert.deepEqual(shownSections({ favorites: 1, locations: 0, tags: 0 }), ['favorites']);
  assert.deepEqual(shownSections({}), []);
  assert.deepEqual(shownSections(null), []);
  const { readFileSync } = await import('node:fs');
  const idx = readFileSync(new URL('../../apps/files/index.jsx', import.meta.url), 'utf8');
  assert.match(idx, /\{sections\.includes\('favorites'\) \? <SideTitle t=\{t\} first>\{tr\('files\.favorites'\)\}/);
  assert.match(idx, /\{sections\.includes\('locations'\) \? <SideTitle/);
  // a folder dragged while no Favorite is shown still finds "Add to Favorites", under its title
  assert.match(idx, /<FavDropSlot [^\n]*title=\{sections\.includes\('favorites'\) \? null : tr\('files\.favorites'\)\}/);
}
console.log('files sidebar model (#411): ok');
// the disks looked at every 4 s: only their free bytes moving is the same disks; anything else is a change
{
  const v = { path: '/mnt/a', name: 'a', fs: 'ext4', total: 100, free: 50 };
  assert.equal(sameVolumes([v], [{ ...v, free: 49 }]), true);
  assert.equal(sameVolumes([], []), true);
  assert.equal(sameVolumes(null, []), true);
  assert.equal(sameVolumes([v], []), false);
  assert.equal(sameVolumes([v], [{ ...v, name: 'b' }]), false);
  assert.equal(sameVolumes([v], [{ ...v, path: '/mnt/b' }]), false);
  assert.equal(sameVolumes([v], [{ ...v, total: 101 }]), false);
  assert.equal(sameVolumes([v], [v, { ...v, path: '/mnt/b' }]), false);
}
console.log('files disks poll (sameVolumes): ok');
