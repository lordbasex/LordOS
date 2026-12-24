// prefs.js — Files → Settings, kept in settings.json under `files`. Every value here changes something (docs/FILES.md,
// "Settings").
import { settings, useSettings, safes } from '@lordos/sdk';
import { normalColumns } from './columns.js';
import { SIDE_DEFAULT } from './viewprefs.js';
import { hideItem, cleanOrder, setAllItems } from './sidebarmodel.js';

export { clampSide, viewFor, viewKey, folderViewsWith } from './viewprefs.js';

export { SIDEBAR_ITEMS } from './sidebarmodel.js';
const DEFAULTS = {
  newWindow: 'home',          // 'home' | 'recent' | 'computer' | a user folder's name
  foldersInTabs: false,       // a double click opens a folder in a new tab
  hiddenSide: [],             // sidebar items turned off
  sidebarOff: false,          // #411: the whole sidebar hidden (0.8.10.3, new key with the old behaviour: no migration)
  sideOrder: null,            // the Favorites' order, as the person dragged them (sidebarmodel.js); null: the usual one
  hiddenTags: [],             // tag colors left out of the sidebar
  tagNames: {},               // color → the person's name for it
  showExtensions: true,
  warnExtension: true,
  warnEmptyTrash: true,
  trash30: false,             // Trash items older than 30 days go when Files starts
  foldersFirst: true,
  searchScope: 'here',        // 'here' | 'home' | 'last'
  lastScope: 'here',
  columns: null,              // columns.js
  colWidths: {},              // folder → its column's width in the column view (colview.js), the newest last
  recentFolders: [],
  sideWidth: SIDE_DEFAULT,
  defaultView: null,          // { view, sort } for a folder with none of its own
  folderViews: {},            // place → { view, sort }, the newest last
  servers: { history: [], favorites: [] },
  favoriteFolders: [],        // { path, name, address }: folders dragged to Favorites; address when on a server
  pins: [],                   // { address, path, name }: servers kept in Locations; passwords stay in the keyring
  netAllDevices: false,       // Network also lists the machines with nothing to open (a Wi-Fi repeater, a printer)
};

export const prefsOf = (s) => ({ ...DEFAULTS, ...(s.files || {}) });
export const filesPrefs = () => prefsOf(settings.get());
export function setPrefs(p) { settings.set({ files: { ...filesPrefs(), ...p } }); }
export function useFilesPrefs() { const [s] = useSettings(); return prefsOf(s); }
export const columnsOf = (p) => normalColumns(p.columns);

export function noteFolder(path) {
  const list = [path, ...filesPrefs().recentFolders.filter((x) => x !== path)].slice(0, 10);
  setPrefs({ recentFolders: list });
}
export function noteServer(address) {
  const { servers } = filesPrefs();
  setPrefs({ servers: { ...servers, history: [address, ...servers.history.filter((x) => x !== address)].slice(0, 12) } });
}
// Where a mounted folder came from, so that it can be pinned: its folder name alone doesn't say (fixed per server, share_leaf)
export function noteOrigin(path, address) {
  const { servers } = filesPrefs();
  const origin = Object.entries({ ...(servers.origin || {}), [path]: address }).slice(-32);
  setPrefs({ servers: { ...servers, origin: Object.fromEntries(origin) } });
}
export const originOf = (path, fstype, name) => {
  const known = (filesPrefs().servers.origin || {})[path];
  if (known) return known;
  const m = /^(.+) on ([^ ]+)$/.exec(name || '');
  return m && (fstype === 'cifs' || fstype === 'smb3') ? `smb://${m[2]}/${m[1]}` : '';
};
export function togglePin(pin) {
  const { pins } = filesPrefs();
  setPrefs({ pins: pins.some((p) => p.path === pin.path) ? pins.filter((p) => p.path !== pin.path) : [...pins, pin] });
}
export function addFavoriteFolder(fav) {
  if (safes.names(fav.path)) return;                       // a folder inside a safe isn't written down outside it
  const list = filesPrefs().favoriteFolders;
  if (!list.some((x) => x.path === fav.path)) setPrefs({ favoriteFolders: [...list, fav] });
}
// the sidebar (#303): a built-in item taken out (Settings → Sidebar brings it back) and the Favorites' order
export const hideSideItem = (id) => setPrefs({ hiddenSide: hideItem(filesPrefs().hiddenSide, id) });
export const setAllSideItems = (on) => setPrefs({ hiddenSide: setAllItems(filesPrefs().hiddenSide, on) });
export const setSidebarShown = (on) => setPrefs({ sidebarOff: !on });
export const setSideOrder = (order) => setPrefs({ sideOrder: cleanOrder(order) });
export const removeFavoriteFolder = (path) => setPrefs({ favoriteFolders: filesPrefs().favoriteFolders.filter((x) => x.path !== path) });
export function toggleFavorite(address) {
  const { servers } = filesPrefs();
  const has = servers.favorites.includes(address);
  setPrefs({ servers: { ...servers, favorites: has ? servers.favorites.filter((x) => x !== address) : [...servers.favorites, address] } });
}
