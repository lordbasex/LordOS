// Files — a file browser: tabs, four views (icons, list, columns and gallery), a sidebar
// with Favorites, Locations and Tags, the freedesktop Trash, Quick Preview, Get Info,
// copy/cut/paste, drag and drop, and search. Locations also has This computer (the whole tree,
// read-only outside the home folder and the user's disks) and every disk, mounted or not.
// Disk operations go through lord.fs (server/src/fsops.c); see docs/FILES.md.
import {
  needsDiskFormats, openDiskFormats, View, Text, useTheme, useAppWindow, useNavigateButtons, useKeyboard, useStore, useLauncherApps, addListener, wm, fs, clipboard, archive, warmDocs,
  formatBytes, t as tr, ScrollView, Toolbar, ToolbarButton, ToolbarGroup, SearchField, Hairline, direction, spacing, typeScale, registerDockActions,
  useDisks, admin, systemInfo, lan, shortcutTaken, useSettings, cloudModel, cloud, errorText, useCloud, formatNumber, Button, openUrl,
  wayland, linuxAppFor, shortAppName, unmountedDisks, diskRelease, statusText, useSidebar, SidebarToggle, SidebarOverlay,
  ConfirmDialog, Checkbox, Spinner, EmptyState, setDefaultProvider, openExtOf, openHintsFor, slowClick, DOUBLE_CLICK_MS, SkinRegion, useSkinned, useSkinDraws,
  keyFocused, FlatpakFolderSheets, grantFolder, flatpakFoldersModel, compareNames, nameSortKey, canShareWithAndroid, AndroidShareSheet, trashMenuItems, countTrash, handsEvent, handsNews, handsForget,
  DenyView, unkeptText, keptWithText, freeUp, safes, safesAvailable, safeRefusesAgent, useSafes, useKnownSafes, forgetSafe, forgetSafes, safeMoved, safeModel, useSafeSpace, SafeSheets, SafeSideMeter, fileSizeText, spaceText, safeMenu,
} from '@lordos/sdk';
import { useEffect, useMemo, useRef, useState } from 'react';
import { TAG_COLORS, TrashGlyph, DriveGlyph, LockGlyph, SafeGlyph, EntryIcon, NewFolderGlyph, PlaceIcon, folderKindAt } from './glyphs.jsx';
import { filesViewModel, addressPath, SKIN_PLACES } from './skinmodel.js';
import { IconView, ListView, ColumnView, GalleryView } from './views.jsx';
import { shownFileName } from './names.js';
import { ContextMenu, QuickLook, InfoPanel, Confirm } from './panels.jsx';
import { loadEntries, sortEntries, groupEntries, sameLoc, userDirs } from './locations.js';
import { useLiveFolders, carryPartials } from './livewatch.js';
import {
  fsVersion, bump, fileClipboard, copyFiles, cutFiles, paste, pastePlan, canPaste, transfer, transferAsking, freeName, jobState, jobErrors, jobBarOf, jobsWaiting, cancelJob, tagStore, toggleTag, moveTags,
  openersFor, openEntry,
} from './ops.js';
import { archiveVersion, archiveState, extractEntry, extractHere, compress, isArchiveFile } from './archive.js';
import { NetGlyph, isShareFs, shareTitle, rememberHostName, ConnectSheet, RemoteSheet, useLan, hostEntries, lanStatus, netStatus, hostName, placeEntry } from './network.jsx';
import { connectedEntries, netGroups } from './netplaces.js';
import { GoToFolder, ConnectServer, FilesSettings, ConflictDialog } from './dialogs.jsx';
import { parseAddress, sshLine, hostAddress, looksDav, davOf } from './connect.js';
import { filesPrefs, setPrefs, useFilesPrefs, columnsOf, noteFolder, noteServer, noteOrigin, originOf, togglePin, addFavoriteFolder, removeFavoriteFolder, viewFor, viewKey, folderViewsWith, clampSide, hideSideItem, setSideOrder, setSidebarShown } from './prefs.js';
import { placeKey, scrollFor, noteScroll, forgetScroll, swapScroll, copyScroll, OTHER } from './scrollmemo.js';
import { FAV_BUILTIN, favoritesOrder, visibleFavorites, moveFavorite, dropSide, favPath, sidebarShown, shownSections, sameVolumes } from './sidebarmodel.js';
import { ZOOM_MIN, ZOOM_MAX, ZOOM_VIEWS, zoomOf, zoomWith, iconColumns } from './viewprefs.js';
import { ALL_COLUMNS, toggleColumn } from './columns.js';
import { columnEntries, columnAll, byFolder, folderReadOnly, colWidthsWith, chainStep, historyStep, newFolderDir, listEntries, readOnlyWhy } from './colview.js';
import { indexRows, endsOf, selectTo, clickRange, stepIndex, heldSteps, columnRows, columnOf, typedIndex, topmost } from './selmodel.js';
import { askRefresh, cloudAnswered, REFRESH_WAIT_MS } from './refresh.js';
import { SideItem, SideTitle, PlaceGlyph, PathCrumbs, useWidth, ZoomControl } from '../../sdk/fileparts.jsx';
import { pathCrumbs } from '../../sdk/filepickermodel.js';
import { pasteAsk } from './clipfiles.js';
import { revealedPath } from './reveal.js';
import { useCloudFiles, CloudSection, TransfersPill, footerLine, cloudMenuItems, ShareSheet, CloudInfo, OfflineDialog } from './cloud.jsx';
import { createRemoteDirs, cappedNotice, reachOf, RETRY_AWAY_MS } from './remotedirs.js';
import { createLocalSearch, searchNotice } from './localsearch.js';
import { createDnd, DropHot, DropSideItem, FavDropSlot, DragGhost } from './dnd.jsx';
import { imageMenuItems } from './imageactions.js';
import { isHidden, isSafeTop, noteRoots } from './lostfound.js';
import { splitToggle, swapPanes, paneOrder, splitStacked, otherDir, transferPlan, transferCheck, otherNavigate, cleanSplit, splitKey } from './splitmodel.js';
import { PaneStrip, OtherPane } from './splitpane.jsx';
import { createUndo } from './undo.js';
import { opKey } from '../../sdk/fileundomodel.js';

export function Icon({ size: s }) {
  return (
    <View style={{ width: s, height: s, borderRadius: s * 0.225, background: 'linear-gradient(180deg, #74c7ff, #1f6fe8)',
      boxShadow: `0 ${s * 0.04}px ${s * 0.12}px rgba(0,0,0,0.35)`, overflow: 'hidden' }}>
      <View style={{ position: 'absolute', left: s * 0.2, top: s * 0.27, width: s * 0.27, height: s * 0.12,
        borderRadius: s * 0.03, backgroundColor: 'rgba(255,255,255,0.75)' }} />
      <View style={{ position: 'absolute', left: s * 0.2, top: s * 0.33, width: s * 0.6, height: s * 0.42,
        borderRadius: s * 0.06, backgroundColor: 'rgba(255,255,255,0.95)' }} />
    </View>
  );
}

// A menu never shows a key the theme takes: Classic has ❖N, ❖D, ❖I, ❖A and ❖1…4, where Files answers to Ctrl as well.
const ARROW_KEY = { '↑': 'ArrowUp', '↓': 'ArrowDown' };
function localKey(hint) {
  const m = /^❖([A-Z0-9,↑↓])$/.exec(hint || '');
  if (!m) return hint;
  const key = ARROW_KEY[m[1]] || m[1];
  if (!shortcutTaken(`Meta+${key}`)) return hint;
  return shortcutTaken(`Ctrl+${key}`) ? undefined : `Ctrl+${m[1]}`;
}
const localKeys = (items) => items.map((i) => (typeof i === 'string' ? i : { ...i, hint: localKey(i.hint), ...(i.items ? { items: localKeys(i.items) } : null), ...(Array.isArray(i.submenu) ? { submenu: localKeys(i.submenu) } : null) }));

const VIEWS = ['icons', 'list', 'columns', 'gallery'];
const VIEW_GLYPH = { icons: '▦', list: '≡', columns: '◫', gallery: '▣' };
let tabSeq = 1;
// the Dock's Trash menu asks once per request: a window drawn again (a language change) doesn't ask again
const askedNonces = new Set();
const newTab = (loc, from) => ({ id: tabSeq++, loc, back: [], fwd: [], view: from?.view || 'icons', sort: from?.sort || { by: 'name', desc: false }, zoom: from?.zoom || {}, group: from?.group || 'none', chain: [] });
// State of each window: it survives the interface being remounted (a language change).
const winStates = new Map();

const homeLoc = () => ({ type: 'dir', path: fs.home() });
const computerLoc = () => ({ type: 'dir', path: '/' });
// Settings → General: what a new window shows
function startLoc(k) {
  if (k === 'recent') return { type: 'recent' };
  if (k === 'computer') return computerLoc();
  const d = userDirs().find((x) => x.label === k);
  return d ? { type: 'dir', path: d.path } : homeLoc();
}
// the session's user, for the disks Files writes on (/media/$USER, /run/media/$USER): asked once
let userOnce = null;
const userName = () => { if (userOnce === null) { try { userOnce = String(systemInfo().user || ''); } catch (e) { userOnce = ''; } } return userOnce; };
// This computer is named after the machine
const computerName = () => { try { return systemInfo().hostname || tr('files.place.computer'); } catch (e) { return tr('files.place.computer'); } };
// Partitions (or whole disks without a table) that hold a file system and aren't mounted, and a system
// disk's free partitions (#122: Windows' NTFS in a dual boot): the sidebar offers them, mounted with the
// Disks app's disk-mount (sdk/diskplaces.js).
// What ⏏ does for a mounted volume: a removable disk is ejected whole (disk-eject), another disk's
// partition, or a system disk's partition mounted under /media, is unmounted (disk-unmount).
function volumeRelease(list, path, fstype) {
  if (fstype === 'fuse.rclone') return { remote: true, name: path };
  if (isShareFs(fstype)) return { action: 'share-unmount', name: path };
  return diskRelease(list, path);
}
function argLoc(args) {
  if (args?.place === 'trash') return { type: 'trash' };
  if (args?.place === 'network') return { type: 'network' };
  if (!args?.path) return null;
  const home = fs.home();
  const p = String(args.path).replace(/^~(?=\/|$)/, home);
  const path = p.startsWith('/') ? p.replace(/\/+$/, '') || '/' : `${home}/${p}`;
  // an archive opens browsed, like double-clicking it
  if (archive.isArchive(fs.basename(path))) { try { if (!fs.stat(path).dir) return { type: 'archive', path, inner: '' }; } catch (e) { /* not there */ } }
  return { type: 'dir', path };
}
// The Dock's quick actions: Home, Downloads, Documents and the Trash (sdk/dock.js).
registerDockActions('files', () => {
  const dirs = userDirs();
  const dir = (label) => dirs.find((d) => d.label === label);
  return [
    { id: 'home', label: 'files.place.home', args: { path: '~' } },
    ...['downloads', 'documents'].filter(dir).map((k) => ({ id: k, label: `files.place.${k}`, args: { path: dir(k).path } })),
    { id: 'trash', label: 'files.place.trash', args: { place: 'trash' } },
  ];
});

// args.view ('icons' | 'list' | 'columns' | 'gallery') picks the view of the opened folder
const argView = (args) => (VIEWS.includes(args?.view) ? args.view : null);

const tagName = (color) => filesPrefs().tagNames[color]?.trim() || tr(`files.tag.${color}`);
// a mounted share's own folder ("<share> on <address>", share_leaf) under the name its server is known by (GitHub #490),
// wherever a folder is named: the window, its tabs, the path bar
const shareRootTitle = (path, volumes) => { const v = (volumes || []).find((x) => x.path === path && isShareFs(x.fs)); return v ? shareTitle(v.name) : null; };
function locTitle(loc, dirs, volumes) {
  switch (loc.type) {
    case 'recent': return tr('files.place.recent');
    case 'apps': return tr('files.place.apps');
    case 'trash': return tr('files.place.trash');
    case 'network': return tr('files.place.network');
    case 'tag': return filesPrefs().tagNames[loc.color]?.trim() || tr(`files.tag.${loc.color}`);
    case 'search': return tr('files.searchTitle', { q: loc.query });
    case 'archive': return loc.inner ? fs.basename(loc.inner) : fs.basename(loc.path);
    default: {
      if (loc.path === fs.home()) return tr('files.place.home');
      if (loc.path === '/') return computerName();
      const share = shareRootTitle(loc.path, volumes);
      if (share) return share;
      const d = dirs.find((x) => x.path === loc.path);
      return d ? tr(`files.place.${d.label}`) : fs.basename(loc.path);
    }
  }
}

// what an unfolded computer of the Network page shows: its folders and the other ways in
const netKids = (e) => e.ways.map((w) => ({ name: w.label, path: `${e.path}/${w.id}`, dir: false, size: 0, mtime: 0, netWay: w, netParent: e.netHost, sub: w.sub || w.label }));

// ---- window pieces ----

const Dot = ({ color }) => <View style={{ width: 10, height: 10, borderRadius: 5, backgroundColor: color }} />;
// Search scope chip ("Search: Home | “Folder”"), as in a search scope bar.
function ScopeChip({ label, on, onClick, t }) {
  return (
    <View onClick={onClick} style={{ paddingHorizontal: 10, height: 22, borderRadius: 6, justifyContent: 'center',
      backgroundColor: on ? (t.mode === 'dark' ? 'rgba(255,255,255,0.14)' : 'rgba(0,0,0,0.08)') : 'transparent' }}>
      <Text style={{ fontSize: typeScale.callout, fontWeight: on ? 600 : 400, color: on ? t.text : t.textDim, whiteSpace: 'nowrap' }}>{label}</Text>
    </View>
  );
}

// The status bar's zoom (issue #33) is the SDK's ZoomControl (sdk/fileparts.jsx), shared with the file dialog's
// thumbnails. Narrow windows keep only the glyphs.
const ZOOM_AT = { position: 'absolute', top: 0, bottom: 0, insetInlineEnd: spacing.m };

// ---- the window ----

export default function Files() {
  const t = useTheme();
  const appWin = useAppWindow();
  const { id: wid, args } = appWin;
  // whether the window had the focus before the press now in progress: read at render, so a press that brings the window
  // forward still sees false (the slow click that renames, below)
  const winFocused = !!appWin.focused;
  const focusedRef = useRef(winFocused);
  focusedRef.current = winFocused;
  const launcherApps = useLauncherApps();
  const [liveVer, setLiveVer] = useState(0);          // the folders on screen changed outside Files (livewatch.js)
  const version = useStore(fsVersion) + liveVer;
  const tags = useStore(tagStore);
  const arcVer = useStore(archiveVersion);
  const clip = useStore(fileClipboard);
  const jobs = useStore(jobState);
  const waiting = useStore(jobsWaiting);
  const errs = useStore(jobErrors);
  const saved = winStates.get(wid);
  const prefs = useFilesPrefs();
  const [tabs, setTabs] = useState(() => {
    if (saved?.tabs) return saved.tabs;
    const l = argLoc(args) || startLoc(prefs.newWindow), v = viewFor(prefs, l);
    return [{ ...newTab(l), ...v, sortChosen: !!viewKey(l) && !!prefs.folderViews[viewKey(l)], view: argView(args) || v.view }];
  });
  const [active, setActive] = useState(() => saved?.active || 0);
  // where each tab's list was scrolled to, per place (#407, scrollmemo.js): a ref, a scroll draws nothing again
  const scrollMemo = useRef(null);
  if (!scrollMemo.current) scrollMemo.current = new Map();
  const tab = tabs[Math.min(active, tabs.length - 1)];
  // the split view (splitmodel.js): the other pane's place, history, view and selection, and on which side the active
  // pane is; null when the window shows one pane. Kept per window, as its tabs are
  const [split, setSplit] = useState(() => cleanSplit(saved?.split));
  useEffect(() => { winStates.set(wid, { tabs, active, split }); }, [tabs, active, split]);
  useEffect(() => () => { if (!wm.get(wid)) winStates.delete(wid); }, []);
  // the sidebar's width, dragged from its edge and kept
  const [dragW, setDragW] = useState(null);
  const sideW = clampSide(dragW ?? prefs.sideWidth);
  // a narrow window (a Workspaces tile): the sidebar hides behind a toolbar button and lays over the files when shown
  const sb = useSidebar(640);
  // #411: the sidebar switched off altogether (Files → Settings → Sidebar, View → Show Sidebar)
  const sideOn = sidebarShown(prefs);
  const sideInW = sb.narrow || !sideOn ? 0 : sideW;
  const startSide = (e) => {
    const x0 = e.x, w0 = sideW;
    const off = [addListener('pointermove', (m) => setDragW(clampSide(w0 + (m.x - x0)))),
      addListener('pointerup', (m) => { off.forEach((f) => f()); setDragW(null); setPrefs({ sideWidth: clampSide(w0 + (m.x - x0)) }); })];
  };
  const patchTab = (p) => setTabs((ts) => ts.map((x, i) => (i === active ? { ...x, ...(typeof p === 'function' ? p(x) : p) } : x)));

  const [selected, setSelected] = useState(() => new Set());
  const anchor = useRef(null);                            // where Shift's range starts
  const lead = useRef(null);                              // the item the keys are on (selmodel.js)
  const followed = useRef(0);
  const [follow, setFollow] = useState(null);             // { path, index, dir }: where the keys just went, kept in sight (views.jsx)
  const [renaming, setRenaming] = useState(null);         // { path, value }
  const [menu, setMenu] = useState(null);                 // { x, y, items }
  const [quick, setQuick] = useState(false);
  const [info, setInfo] = useState(false);
  const [confirm, setConfirm] = useState(null);
  const [providerAsk, setProviderAsk] = useState(null);     // { e, p, start, offerAlways, always }: "Open with" a provider (askProvider)
  const [query, setQuery] = useState('');
  const [scope, setScope] = useState(() => (prefs.searchScope === 'last' ? prefs.lastScope : prefs.searchScope));
  const [sheet, setSheet] = useState(null);               // 'goto' | 'connect' | 'settings' | 'settings:<tab>'
  const [connAsk, setConnAsk] = useState(null);           // Connect to Server's sign-in
  const [remoteAsk, setRemoteAsk] = useState(null);       // the same for sftp, ftp and WebDAV
  const [debounced, setDebounced] = useState('');
  const [hidden, setHidden] = useState(false);
  const [expanded, setExpanded] = useState(() => new Set());
  const netExpanded = useRef(new Set());
  // the drag's ghost and drop place: stores, not this component's state, so a pointer move doesn't draw the whole
  // window again (GitHub #218, dnd.jsx)
  const dnd = useMemo(createDnd, []);
  const [volumes, setVolumes] = useState(() => fs.volumes());
  const [diskList] = useDisks();
  useEffect(() => { setTimeout(warmDocs, 800); }, []);             // PDF Quick Preview without waiting for the helper
  const [msg, setMsg] = useState(null);
  // Undo and Redo (undo.js): this window's history; a tick draws the Edit menu again when it changes
  const [undoTick, setUndoTick] = useState(0);
  const alive = useRef(true);
  useEffect(() => () => { alive.current = false; }, []);
  const undo = useMemo(() => createUndo(() => { if (alive.current) setUndoTick((n) => n + 1); }), []);
  // the onDone a copy or move of this window passes (sdk/fileops.js), settled as well when asking failed
  const undoDone = (run, into) => {
    const done = undo.transfer(into);
    let r;
    try { r = run(done); } catch (e) { done(); throw e; }
    if (r && typeof r.catch === 'function') r.catch(() => done());
    return r;
  };
  const [sharing, setSharing] = useState(null);           // Cloud: the Share Link sheet's entry
  const [droidShare, setDroidShare] = useState(null);     // "Share with an Android app": the paths whose apps are listed
  // safes (sdk/safesheets.jsx; docs/ENCRYPTED-DISKS.md): only where lord-server has them, in no release yet
  const withSafes = safesAvailable();
  const safeMap = useSafes();
  const safesKnown = useKnownSafes();
  const [safeAsk, setSafeAsk] = useState(null);           // the sheet shown: { kind, path | dir }
  useEffect(() => { if (withSafes) safes.refresh(); }, []);
  const [offlineAsk, setOfflineAsk] = useState(null);     // Cloud: a file that isn't here, with the cloud out of reach
  const [userSettings] = useSettings();
  // folders on a Cloud account or a network share: listed, created, renamed and sent to the Trash off lord-server's
  // thread (fs.*Async, server/src/fsasync.c), so a provider that takes seconds never freezes the desktop (0.8.8.7).
  // Every folder is listed there, whole (`all`: up to 50 000 entries, past which the list says it is cut), so a slow
  // USB disk or a folder of 50 000 files doesn't hold the desktop up either
  const [remoteVer, setRemoteVer] = useState(0);
  // (a local folder's listing is lean: lord.fs.list's fields, the columns ask lord.fs.stat; each entry gets its path
  // once, here, not a copy of every entry each time the window draws)
  const rdirs = useMemo(() => createRemoteDirs({
    away: fs.awayError,
    list: (dir) => fs.listAsync(dir, { all: true, lean: !fs.isRemote(dir) }).then(async (list) => {
      // and its name's sort key (sdk nameSortKey), 4000 entries at a time with a pause between: a folder of 100 000
      // files is about a second of keys, never in one run that would hold the desktop
      const pre = dir === '/' ? '' : dir;
      for (let i = 0; i < list.length; i += 4000) {
        if (i) await new Promise((r) => setTimeout(r, 0));
        for (let k = i; k < Math.min(list.length, i + 4000); k++) { const e = list[k]; e.path = `${pre}/${e.name}`; e.sortKey = nameSortKey(e.name); }
      }
      return noteRoots(list);
    }),
    onChange: () => setRemoteVer((n) => n + 1),
  }), []);
  useEffect(() => () => rdirs.dispose(), [rdirs]);
  // the names in a slow folder, as last listed (copies and new folders pick free names from them); undefined elsewhere
  const knownNames = (dir) => (fs.isRemote(dir) ? (rdirs.get(dir).entries || []).map((e) => e.name) : undefined);
  const root = useRef(null);
  const rootWidthRef = useRef(960);
  const press = useRef(null);
  const favOrderRef = useRef([]);         // the Favorites' order now (the drag that reorders them reads it)
  const sideDragEnd = useRef(0);          // when a Favorites item was last dragged: the click that ends it opens nothing
  const typed = useRef({ text: '', at: 0 });

  const dirs = useMemo(() => userDirs(), []);
  const baseLoc = tab.loc;
  // a place picked in a narrow window's sidebar closes it
  useEffect(() => { if (sb.narrow && sb.shown) sb.close(); }, [JSON.stringify(baseLoc)]);
  const loc = debounced ? { type: 'search', root: scope === 'home' || baseLoc.type !== 'dir' ? fs.home() : baseLoc.path, query: debounced } : baseLoc;
  const [netState, searchLan] = useLan(baseLoc.type === 'network', (m) => setMsg(m));
  // a search inside a cloud account goes to cloud.search, off the interface's thread (docs/CLOUD.md 17.2 item 31)
  const cloudSt = useCloud();
  const searchAcc = loc.type === 'search' ? cloudModel.accountOf(loc.root, cloudModel.liveAccounts(cloudSt && cloudSt.accounts)) : null;
  const [cs, setCs] = useState(null);            // { key, busy, hits, complete, error }
  const csKey = useRef('');
  const searchKey = searchAcc && loc.query ? `${loc.root}|${loc.query}` : '';
  useEffect(() => {
    if (!searchKey) { csKey.current = ''; setCs(null); return; }
    if (csKey.current === searchKey) return;          // this search already ran or runs: only its own answer counts
    csKey.current = searchKey;
    setCs({ key: searchKey, busy: true, hits: [] });
    cloud.search(loc.root, loc.query).then((r) => {
      if (csKey.current === searchKey) setCs({ key: searchKey, busy: false, hits: (r && r.hits) || [], complete: !r || r.complete !== false, error: r && r.error });
    });
  }, [searchKey]);
  // a search on this computer runs on lord-server's workers and fills the list as it goes (localsearch.js); typing
  // again (before the new text is searched), leaving the search or closing Files cancels the walk that runs
  const [, setLsTick] = useState(0);
  const lsRef = useRef(null);
  if (!lsRef.current) lsRef.current = createLocalSearch(fs.searchStream, () => setLsTick((n) => n + 1));
  // (a change in the folders, `version`, searches again behind the hits shown: a renamed or trashed hit isn't left)
  const localBase = loc.type === 'search' && !searchAcc && loc.query && query.trim() === loc.query ? `${loc.root}|${loc.query}` : '';
  const localKey = localBase ? `${localBase}|${version}` : '';
  useEffect(() => { lsRef.current.run(localKey, loc.root, loc.query, { limit: 300, depth: 10 }, localBase); }, [localKey]);
  useEffect(() => () => lsRef.current.stop(), []);
  const ls = loc.type === 'search' && !searchAcc ? lsRef.current.get() : null;
  // a folder of a cloud account (docs/CLOUD.md 7.3): listed from rclone's listing, which the cloud side keeps current in
  // the background (cloud.browse), and listed again here when that one changed (the account's `listed`) or once a minute,
  // not on the 4-second volumes tick that local folders get: every listing of a mount is a call to rclone per file, and
  // one that falls on an expired folder waits for the provider
  const listAcc = loc.type === 'dir' ? cloudModel.accountOf(loc.path, cloudModel.liveAccounts(cloudSt && cloudSt.accounts)) : null;
  const [cloudTick, setCloudTick] = useState(0);
  useEffect(() => {
    if (!listAcc) return undefined;
    cloud.browse(loc.path);
    const id = setInterval(() => { cloud.browse(loc.path); setCloudTick((n) => n + 1); }, 60000);
    return () => clearInterval(id);
  }, [listAcc ? loc.path : null]);
  // every folder's listing comes from rdirs, which asks lord-server's workers and shows the last listing meanwhile. A
  // folder whose file system may be slow (fs.isRemote: rclone's Cloud mounts, Connect to Server, SMB/NFS) is listed again
  // when something changed (version); a local one is only marked old then (invalidate, here while drawing, before the
  // listings below are read), so the folders the column view and the list's unfolded folders show are listed again too,
  // and the next rdirs.get lists each once
  const remoteDir = loc.type === 'dir' && fs.isRemote(loc.path);
  const asyncDir = loc.type === 'dir';
  const verSeen = useRef(version);
  if (verSeen.current !== version) { verSeen.current = version; rdirs.invalidate((d) => !fs.isRemote(d)); }
  const remoteSeen = useRef(null);
  useEffect(() => {
    if (!asyncDir) { remoteSeen.current = null; return; }
    const first = remoteSeen.current !== loc.path;
    remoteSeen.current = loc.path;
    // the first look at a folder lists it (rdirs.get); one seen before (going back) is listed again behind its last
    // listing (unless rdirs.get, drawing it, already started that), and so is the shown one when something changed
    if (first ? rdirs.has(loc.path) && !rdirs.busy(loc.path) : true) {
      rdirs.refresh(loc.path);
      if (fs.isRemote(loc.path)) setRemoteVer((n) => n + 1);      // drawn as being asked again: it may take long, or never answer (#698)
    }
  }, [asyncDir, loc.path, remoteDir ? version : 0, listAcc ? listAcc.listed : 0, listAcc ? cloudTick : 0, listAcc ? null : volumes]);
  const shownList = useRef({ raw: null, hidden: null, out: null });
  const atTop = withSafes && loc.type === 'dir' && isSafeTop(safeMap, loc.path);     // the top of an open safe (lostfound.js)
  const [entries, error] = useMemo(() => {
    if (loc.type === 'network') {
      // the places this person is connected to first, then what was found (netplaces.js, issue #59)
      const mine = connectedEntries({ volumes, pins: prefs.pins, accounts: cloudSt && cloudSt.accounts, hiddenAccounts: userSettings.cloudHidden || [], home: fs.home() }).map(placeEntry);
      const found = hostEntries(netState, volumes, !!prefs.netAllDevices);
      const all = [...mine, ...found];
      all.foundCount = found.length;
      all.hiddenDevices = found.hiddenDevices;
      return [all, null];
    }
    if (searchAcc) return [cloudModel.searchEntries(cs && cs.hits), cs && cs.error ? errorText(cs.error) : null];
    if (loc.type === 'search') {
      // (until this text's walk has started: what the last one found while typing, "Searching…" once it starts)
      const fresh = !!ls && ls.base === `${loc.root}|${loc.query}`;
      const out = ls ? ls.hits.slice() : [];
      out.loading = fresh ? ls.busy && !ls.hits.length : !!localKey;
      out.busy = fresh ? ls.busy : !!localKey;
      return [out, ls && ls.error ? ls.error : null];
    }
    if (asyncDir) {
      const r = rdirs.get(loc.path);
      const raw = r.entries || [];
      // the same listing drawn again keeps its array (so it isn't sorted again: a folder of 100 000 files)
      const c = shownList.current;
      const out = c.raw === raw && c.hidden === hidden && c.top === atTop ? c.out : raw.filter((e) => hidden || !isHidden(e, atTop));
      shownList.current = { raw, hidden, top: atTop, out };
      // the folder had more than were listed (50 000, or less on a huge listing): Files says so (capAt: how many)
      out.capped = !!r.truncated;
      out.capAt = raw.length;
      out.loading = !r.entries && !r.away;
      out.busy = r.busy;
      if (r.away && remoteDir) { const none = []; none.busy = r.busy; none.away = true; return [none, null]; }      // its last listing opens nothing
      return [out, r.error && !raw.length ? r.error : null];
    }
    try { return [loadEntries(loc, { hidden, launcherApps, safeTop: atTop }), null]; } catch (e) { return [[], e.message]; }
  }, [netState, listAcc ? null : volumes, listAcc ? listAcc.listed : 0, listAcc ? cloudTick : 0, loc.type, loc.path, loc.color, loc.query, loc.root, loc.inner, hidden, version, tags, launcherApps, arcVer, cs, !!searchAcc, asyncDir, remoteVer, ls, atTop,
    loc.type === 'network' ? prefs.pins : null, loc.type === 'network' ? !!prefs.netAllDevices : null, loc.type === 'network' ? cloudSt : null, loc.type === 'network' ? userSettings.cloudHidden : null]);
  // a slow folder still being listed: the status bar says so once it takes longer than a blink (no flicker on a fast one)
  const listBusy = !!entries.busy;
  const folderTold = useRef({});
  // told to Hands' events bus (docs/HANDS.md "App events"): the folder shown was read, by the kind of place and how many
  // entries, never its path
  useEffect(() => {
    if (listBusy) return;
    // told when the place shown, how many entries it has or whether it could be read changed: the same folder listed
    // again (a file watched, a download growing) with as many entries is not news (QA ws219, EV-1)
    const place = loc.type === 'dir' ? (loc.path === fs.home() ? 'home' : 'folder') : ['recent', 'apps', 'trash', 'network', 'tag', 'search', 'archive'].includes(loc.type) ? loc.type : 'other';
    if (!handsNews(folderTold.current, `${loc.type}\n${loc.path || ''}\n${loc.query || ''}\n${loc.color || ''}\n${loc.root || ''}\n${loc.inner || ''}\n${error ? 'failed' : entries.length}`)) return;
    const told = error ? handsEvent('files', 'folder-failed') : handsEvent('files', 'folder-loaded', { count: entries.length, place });
    if (!told) handsForget(folderTold.current);
  }, [entries, listBusy, !!error]);
  const [waitShown, setWaitShown] = useState(false);
  useEffect(() => {
    if (!listBusy) { setWaitShown(false); return undefined; }
    const id = setTimeout(() => setWaitShown(true), 400);
    return () => clearTimeout(id);
  }, [listBusy, loc.path]);
  // a share whose computer is asleep (GitHub #698; remotedirs.js reachOf): said at once, Try Again, and tried again by itself
  const [again, setAgain] = useState(0);                  // when Try Again was clicked
  const [stopped, setStopped] = useState(null);           // the folder Cancel was clicked on, with nowhere to go back to
  const reachNow = remoteDir ? rdirs.reach(loc.path) : null;
  const reach = reachOf(reachNow, { late: waitShown, again: !!again, stopped: stopped === loc.path });
  useEffect(() => { setAgain(0); setStopped(null); }, [loc.path]);
  useEffect(() => {
    if (!again || listBusy) return undefined;
    const id = setTimeout(() => setAgain(0), Math.max(0, 600 - (Date.now() - again)));       // seen, however soon the answer comes
    return () => clearTimeout(id);
  }, [again, listBusy]);
  useEffect(() => {
    if (reach !== 'gone' || stopped === loc.path) return undefined;
    const id = setInterval(() => rdirs.refresh(loc.path), RETRY_AWAY_MS);
    return () => clearInterval(id);
  }, [reach, stopped, loc.path]);
  const tryAgain = () => { setStopped(null); setAgain(Date.now()); rdirs.refresh(loc.path); };
  const stopTrying = () => { if (tab.back.length) goBack(); else { setAgain(0); setStopped(loc.path); } };
  // Recents and the Trash go by date (newest first), unless another order is chosen
  const sortBy = (loc.type === 'recent' || loc.type === 'trash') && !tab.sortChosen ? { by: 'date', desc: true } : tab.sort;
  // what the list's extra columns need, asked once per file until something changes
  const stats = useRef({ v: -1, m: new Map() });
  const statOf = (e) => {
    if (stats.current.v !== version) stats.current = { v: version, m: new Map() };
    const m = stats.current.m;
    if (!m.has(e.path)) {
      let st = null;
      // a slow folder's listing already brings what the columns need (fs.listAsync): its files aren't asked one by one
      // (a local file is: its stat has the creation date too, which a listing lacks)
      if (e.mode != null && e.user != null && fs.isRemote(e.path)) st = e;
      else if (!e.trash && !e.app && !e.arc && !e.netHost && !e.netWay && !fs.isRemote(e.path)) { try { st = lord.fs.stat(e.path); } catch (err) { /* gone */ } }
      m.set(e.path, st);
    }
    return m.get(e.path);
  };
  const sortOpts = { statOf, foldersFirst: prefs.foldersFirst };
  const sorted = useMemo(() => sortEntries(entries, sortBy, sortOpts), [entries, sortBy.by, sortBy.desc, prefs.foldersFirst]);
  const groups = useMemo(() => (loc.type === 'network' ? netGroups(sorted, tr) : groupEntries(sorted, tab.group, tr)), [sorted, tab.group, loc.type]);
  const flat = useMemo(() => groups.flatMap((g) => g.items), [groups]);
  const byPath = useMemo(() => new Map(flat.map((e) => [e.path, e])), [flat]);
  const byPathRef = useRef(byPath);
  byPathRef.current = byPath;
  // Cloud (docs/CLOUD.md): the statuses of what is shown, the account of this folder
  const cf = useCloudFiles(useMemo(() => flat.map((e) => e.path), [flat]));
  const curDir = baseLoc.type === 'dir' ? baseLoc.path : null;
  const curAcc = curDir ? cf.accountOf(curDir) : null;
  // a name already taken where items are copied or moved (#263): the dialog asks, one conflict at a time (conflicts.js);
  // stable functions, so the drag and drop listeners set up once use them too
  const [conflict, setConflict] = useState(null);          // { c, resolve, all }
  const conflictOpts = useRef(null);
  conflictOpts.current = { canReplace: (p) => !cf.accountOf(p), t: tr };      // a cloud account's Trash deletes
  const askConflict = useRef((c) => new Promise((resolve) => setConflict({ c, resolve, all: false }))).current;
  const send = useRef((paths, dir, move, known) => undoDone((onDone) => transferAsking(paths, dir, move, known, askConflict, { ...conflictOpts.current, onDone }))).current;
  // outside the home folder and the user's disks a folder is only browsed (lord.fs reads there but
  // doesn't write): the actions that change it are left out
  // on a slow folder that is asked off the thread too, with the space left (rdirs' folders: fs.isRemote)
  const curRemote = !!curDir && fs.isRemote(curDir);
  const [remoteInfo, setRemoteInfo] = useState(null);     // { path, writable, free }
  useEffect(() => {
    if (!curRemote) return undefined;
    let live = true;
    const dir = curDir;
    const put = (p) => { if (live) setRemoteInfo((x) => ({ ...(x && x.path === dir ? x : { path: dir }), ...p })); };
    // a share that doesn't answer in time leaves it unknown, not read-only (GitHub #491): its listing says it is down
    fs.statAsync(dir).then((s) => put({ writable: !!(s && s.writable) }), () => put({ writable: null }));
    // not in a cloud account: its status bar tells its own space, and statfs there waits for the provider
    if (!curAcc && !dir.includes('/.local/share/lordos/remote/')) fs.freeAsync(dir).then((f) => put({ free: f }), () => {});
    return () => { live = false; };
  }, [curRemote ? curDir : null, version, !!curAcc, !!reachNow && reachNow.away]);
  const readOnly = useMemo(() => {
    if (!curDir) return false;
    if (curRemote) return !!remoteInfo && remoteInfo.path === curDir && remoteInfo.writable === false;
    return folderReadOnly(curDir, fs.home(), fs.stat);         // the home folder takes changes (apps/files/colview.js)
  }, [curDir, version, curRemote, remoteInfo]);
  const wDir = readOnly ? null : curDir;
  // why it is only browsed (GitHub #139): a bar says so, and an action that would change it says why instead of doing
  // nothing; lord.fs's rules are not widened (server/src/fsops.c)
  const roWhy = readOnlyWhy(curDir, readOnly, fs.home(), userName());
  // a place's name: a mounted share by its own name, else locTitle's (both panes of the split view use it)
  const placeTitle = (l) => locTitle(l, dirs, volumes);
  const title = placeTitle(loc);

  const viewOf = (l) => { const k = viewKey(l); return { ...viewFor(filesPrefs(), l), sortChosen: !!k && !!filesPrefs().folderViews[k] }; };
  // what this place shows is kept for it, across windows and restarts (in settings.json, never as a file in the folder)
  const keepView = (view, sort, zoom = tab.zoom) => { const k = safes.holds(tab.loc.path) ? null : viewKey(tab.loc); if (k) setPrefs({ folderViews: folderViewsWith(filesPrefs().folderViews, k, { view, sort, zoom }) }); };
  function navigate(next, push = true) {
    if (sameLoc(next, tab.loc)) return;
    if (tab.loc.type === 'network') netExpanded.current = expanded;      // back in Network, what was unfolded stays
    setSelected(new Set()); setRenaming(null); setQuery(''); setDebounced(''); setExpanded(next.type === 'network' ? netExpanded.current : new Set());
    if (next.type === 'dir' && !safes.holds(next.path)) noteFolder(next.path);      // what a safe holds isn't kept outside it
    patchTab((x) => ({ loc: next, back: push ? [...x.back, { ...x.loc, chain: x.chain || [] }].slice(-50) : x.back, fwd: push ? [] : x.fwd, chain: [], ...viewOf(next) }));
  }
  // in the column view each folder opened down the columns is a step too (GitHub #133: Back left the column view for the
  // place before, in its own view); in the same place only the columns change (apps/files/colview.js)
  const goHistory = (d) => { if (!(d < 0 ? tab.back : tab.fwd).length) return; setSelected(new Set()); patchTab((x) => historyStep(x, d, viewOf, sameLoc) || {}); };
  const goBack = () => goHistory(-1);
  const goForward = () => goHistory(1);
  // the mouse's back and forward buttons over this window (GitHub #234)
  useNavigateButtons((d) => goHistory(d === 'back' ? -1 : 1));
  const goUp = () => {
    if (baseLoc.type === 'archive') { navigate(baseLoc.inner ? { type: 'archive', path: baseLoc.path, inner: baseLoc.inner.split('/').slice(0, -1).join('/') } : { type: 'dir', path: fs.parent(baseLoc.path) || '/' }); return; }
    if (curDir && curDir !== '/' && curDir !== fs.home()) navigate({ type: 'dir', path: fs.parent(curDir) || '/' });
  };

  // other apps open a folder: wm.open('files', { args: { path } })
  useEffect(() => { const l = argLoc(args); if (l && args?.nonce && saved) navigate(l); if (args?.nonce && saved && argView(args)) patchTab({ view: argView(args) }); }, [args?.nonce]);
  // "Show in folder" (reveal.js; sdk/sysopen.js revealPath, a Linux app's FileManager1.ShowItems, the desktop's "Show in
  // Files"): the item args.select names is selected, and scrolled into sight, once its folder lists it
  const revealAsk = useRef(null);
  const [revealed, setRevealed] = useState(null);         // { path, at }: the icon and list views scroll it into sight
  useEffect(() => {
    const l = argLoc(args);
    const path = l && l.type === 'dir' ? revealedPath(l.path, args?.select) : null;
    revealAsk.current = path ? { dir: l.path, path } : null;
  }, [args?.nonce]);
  useEffect(() => {
    const want = revealAsk.current;
    if (!want || loc.type !== 'dir' || curDir !== want.dir || !flat.some((x) => x.path === want.path)) return;
    revealAsk.current = null;
    setSelected(new Set([want.path]));
    anchor.current = lead.current = want.path;
    setRevealed({ path: want.path, at: Date.now() });
  }, [flat, curDir, loc.type]);
  // the Dock's Trash menu (sdk/dock.js trashMenu, #303): Put Back All asks here, Trash Settings opens Files' settings
  useEffect(() => {
    if (!args?.nonce || askedNonces.has(args.nonce) || (args.ask !== 'restoreAll' && args.sheet !== 'trashSettings')) return;
    askedNonces.add(args.nonce);
    if (args.ask === 'restoreAll') askRestoreAll();
    if (args.sheet === 'trashSettings') setSheet('settings:advanced');
  }, [args?.nonce]);
  const freeLook = useRef(null);                         // { dir, text }: the local folder whose free space is shown, and how
  const [freeTick, setFreeTick] = useState(0);
  // the disks are looked at every 4 s; the window draws again only when they changed, their free bytes aside
  // (sameVolumes: those move with every write on the computer; the list is a new array each time:
  // every look drew the whole window, 231 nodes, and gave its menus again; ws216 QA, bug L)
  useEffect(() => {
    const id = setInterval(() => {
      let next;
      try { next = fs.volumes(); } catch (e) { return; }
      setVolumes((old) => (sameVolumes(old, next) ? old : next));
      // the status bar's free space: asked again too, and drawn only when the text it shows would be another one
      const f = freeLook.current;
      if (!f) return;
      try { if (formatBytes(fs.free(f.dir).free) !== f.text) setFreeTick((n) => n + 1); } catch (e) { /* the folder went away: the list says so */ }
    }, 4000);
    return () => clearInterval(id);
  }, []);
  useEffect(() => { const id = setTimeout(() => setDebounced(query.trim()), 280); return () => clearTimeout(id); }, [query]);
  useEffect(() => { if (!msg) return undefined; const id = setTimeout(() => setMsg(null), 4000); return () => clearTimeout(id); }, [msg]);
  useEffect(() => { wm.setTitle(wid, title); }, [title]);

  // what a folder in the column view or an unfolded one in the list shows: from rdirs, never on this thread
  const listOf = (dir) => rdirs.get(dir).entries || [];
  // (the same listing gives the same array, so a column or an unfolded folder isn't sorted again on every draw)
  const shownOf = useRef(new WeakMap());
  const entriesOf = (dir) => {
    let raw;
    try { raw = listOf(dir); } catch (e) { return []; }
    let c = shownOf.current.get(raw);
    const top = withSafes && isSafeTop(safeMap, dir);
    if (!c || c.hidden !== hidden || c.top !== top) { c = { hidden, top, out: raw.filter((x) => hidden || !isHidden(x, top)) }; shownOf.current.set(raw, c); }
    return c.out;
  };
  // the column view shows the folders down its chain too: what is picked in a deeper column is part of the selection
  // (GitHub #100: it was looked up only among the first column's items, so Copy, Move to Trash… had nothing to act on)
  // (a theme that draws the items itself shows the folder's own ones only: nothing unfolded, no columns)
  const ownItems = !useSkinDraws('files', 'itemView');
  const colView = ownItems && tab.view === 'columns' && loc.type === 'dir';
  const shownView = tab.view === 'columns' && loc.type !== 'dir' ? 'list' : tab.view;
  const colItems = useMemo(() => (colView ? columnEntries(curDir || fs.home(), tab.chain, (d) => sortEntries(entriesOf(d), tab.sort, sortOpts)) : null),
    [colView, curDir, tab.chain, tab.sort.by, tab.sort.desc, prefs.foldersFirst, hidden, version, remoteVer, safeMap]);
  // the list shows the unfolded folders' items too: what is selected in one is part of the selection (GitHub #134)
  // (and, on the Network page, an unfolded computer's folders)
  const listItems = useMemo(() => (ownItems && shownView === 'list' && expanded.size
    ? listEntries(flat, expanded, (e) => (e.netHost ? netKids(e) : e.trash || e.app || e.arc ? null : sortEntries(entriesOf(e.path), sortBy, sortOpts))) : null),
  [ownItems, shownView, flat, expanded, loc.type, hidden, version, remoteVer, safeMap, sortBy.by, sortBy.desc, prefs.foldersFirst]);
  // changed outside Files (a download, the Terminal, another app): the folders on screen are watched, the shown one listed
  // on a timer when it can't be (livewatch.js); a rename in progress ends only if its file went away
  const liveDirs = loc.type === 'dir' ? [remoteDir ? null : loc.path, ...[...(colView ? tab.chain || [] : []), ...(shownView === 'list' ? expanded : [])].filter((d) => !fs.isRemote(d))] : [];
  const liveTick = useLiveFolders(liveDirs, loc.type === 'dir' && !listAcc ? { dir: loc.path, remote: remoteDir } : null);
  useEffect(() => { if (liveTick) setLiveVer(liveTick); }, [liveTick]);
  useEffect(() => {
    if (!liveVer || remoteDir) return;
    const paths = (colItems || listItems || flat).map((e) => e.path);
    const carried = carryPartials(selected, paths);
    if (carried) setSelected(carried);
    if (renaming && !paths.includes(renaming.path)) setRenaming(null);
  }, [liveVer]);
  // Refresh (GitHub #602, refresh.js): the button, the menus, Ctrl/❖R and F5
  const [asked, setAsked] = useState(null);               // { ...askRefresh, dir, cloud: [] once its accounts answered }
  const [askSlow, setAskSlow] = useState(false);          // it shows as busy only when it takes a moment
  const cloudAccs = cloudModel.liveAccounts(cloudSt && cloudSt.accounts);
  const refresh = () => {
    if (loc.type === 'network') { if (!netState.running) searchLan(); return; }
    if (loc.type !== 'dir' || asked) return;
    const more = [...(colView ? tab.chain || [] : []), ...(shownView === 'list' ? expanded : [])].filter((d) => rdirs.has(d));
    const ask = askRefresh([loc.path, ...more], (d) => cloudModel.accountOf(d, cloudAccs), Date.now());
    for (const d of ask.local) rdirs.refresh(d);
    for (const d of ask.cloud) cloud.browse(d, true);
    setAsked({ ...ask, dir: loc.path });
  };
  useEffect(() => {
    if (!asked) return undefined;
    const slow = setTimeout(() => setAskSlow(true), 200), late = setTimeout(() => setAsked(null), REFRESH_WAIT_MS + 1000);
    return () => { clearTimeout(slow); clearTimeout(late); setAskSlow(false); };
  }, [asked && asked.at]);
  useEffect(() => {
    if (!asked) return;
    if (asked.dir !== loc.path) setAsked(null);
    else if (asked.cloud.length) {
      if (!cloudAnswered(asked, cloudAccs, Date.now())) return;
      for (const d of asked.cloud) rdirs.refresh(d);
      setAsked({ ...asked, local: [...asked.local, ...asked.cloud], cloud: [] });
    } else if (!asked.local.some((d) => rdirs.busy(d))) setAsked(null);
  });
  const canRefresh = loc.type === 'dir' || (loc.type === 'network' && !netState.running);
  // the selected items in the list's order: looked up by path (a walk of the whole list on every draw was ~100 ms with
  // 100 000 entries; a few selected items are then a few lookups)
  const shownItems = colItems || listItems || flat;
  const shownAt = useMemo(() => indexRows(shownItems), [shownItems]);
  const sel = useMemo(() => {
    if (!selected.size) return [];
    if (selected.size * 8 > shownItems.length) return shownItems.filter((e) => selected.has(e.path));
    const at = [];
    for (const p of selected) { const i = shownAt.get(p); if (i !== undefined) at.push(i); }
    return at.sort((x, y) => x - y).map((i) => shownItems[i]);
  }, [selected, shownItems, shownAt]);
  const selPaths = sel.map((e) => e.path);
  const first = sel[0];
  const local = (ev) => (root.current ? ev.local(root.current) : { x: ev.x, y: ev.y });
  const bounds = () => { const l = root.current ? lord.getLayout(root.current.id) : [0, 0, 800, 600]; return { w: l[2], h: l[3] }; };

  // ---- actions ----
  const report = (e) => { console.log(`files: ${e?.code || 'error'}`); setMsg(String(e?.message || e)); };
  // the read-only notice (GitHub #139): an action that would change a folder Files only browses says why, with the way
  // to change it (the Terminal there), instead of being greyed out or doing nothing. true when it was shown.
  const blocked = (why = roWhy, dir = curDir) => {
    if (!why || !dir) return false;
    setConfirm({ text: tr('files.readOnly.title', { name: shareRootTitle(dir, volumes) || fs.basename(dir) }), detail: tr(`files.readOnly.${why}`), ok: tr('files.menu.openTerminal'),
      run: () => openTerminal(dir) });
    return true;
  };
  // at: the folder it goes in; left out, where New Folder puts it (GitHub #134: in the column view the last column's
  // folder, in the list the selected folder or the selected items' folder, else the folder shown; colview.js)
  const newFolder = (withPaths, at) => {
    if (withPaths) withPaths = topmost(withPaths);
    if (at === undefined) at = curDir ? newFolderDir({ view: shownView, dir: curDir, chain: tab.chain, selected: selPaths, isDir: (p) => viewCtx.isDir(p) }) : null;
    if (!at) return;
    const ro = at === curDir ? readOnly : !fs.isRemote(at) && folderReadOnly(at, fs.home(), fs.stat);
    if (ro) { blocked(readOnlyWhy(at, true, fs.home(), userName()), at); return; }
    // in the list a folder made inside a folded one is shown: the folder is unfolded, so its name can be typed
    if (shownView === 'list' && at !== curDir) setExpanded((x) => (x.has(at) ? x : new Set([...x, at])));
    if (fs.isSlow(at)) {
      // a slow folder (a disk that can be taken out too): the names it shows, and the folder made off the thread (the field opens when it exists)
      const dir = at;
      const name = freeName(dir, tr('files.newFolder'), new Set((rdirs.get(dir).entries || []).map((e) => e.name)));
      fs.mkdirAsync(`${dir}/${name}`).then(() => {
        const id = undo.newFolder(`${dir}/${name}`);           // null on a network folder: not undone
        if (withPaths && withPaths.length) {
          if (id === null) transfer(withPaths, `${dir}/${name}`, true, new Set());
          else undoDone((onDone) => transfer(withPaths, `${dir}/${name}`, true, undefined, onDone), id);
        }
        rdirs.refresh(dir);
        bump();
        setSelected(new Set([`${dir}/${name}`]));
        setRenaming({ path: `${dir}/${name}`, value: name });
      }, report);
      return;
    }
    const name = freeName(at, tr('files.newFolder'));
    try {
      fs.mkdir(`${at}/${name}`);
      const id = undo.newFolder(`${at}/${name}`);
      if (withPaths && withPaths.length) undoDone((onDone) => transfer(withPaths, `${at}/${name}`, true, undefined, onDone), id);
      bump();
      setSelected(new Set([`${at}/${name}`]));
      setRenaming({ path: `${at}/${name}`, value: name });
    } catch (e) { report(e); }
  };
  // an open safe's file stays where it is and as it is called, and isn't copied: Close first. true when it was said
  const heldOpen = (paths) => {
    const held = withSafes ? safeModel.openAmong(safeMap, paths) : [];
    if (held.length) setMsg(tr('safes.closeFirst', { name: safeModel.safeName(held[0]) }));
    return held.length > 0;
  };
  const heldRef = useRef(heldOpen);
  heldRef.current = heldOpen;
  const startRename = (e = first) => { if (e && heldOpen([e.path])) return; if (e && !e.app && !e.trash && blocked()) return; if (e && !e.app && !e.trash && wDir !== null) { setSelected(new Set([e.path])); setRenaming({ path: e.path, value: e.name }); } };
  // The slow second click on a selected item's name renames it in place (sdk/slowclick.js: after the double-click
  // interval, within 1.5 s, the pointer still, no modifier, one item selected, the window already focused). Only what
  // Rename would change without a word: never a read-only folder (no notice pops up for a click), the Trash, an archive's
  // inside, an app or a computer on the network.
  const slow = useRef(null);
  if (!slow.current) slow.current = slowClick();
  const slowTimer = useRef(null);
  const canSlowRename = (e) => !!e && !e.app && !e.trash && !e.arc && !e.netHost && !e.netWay && !e.netPlace && loc.type !== 'trash'
    && loc.type !== 'archive' && wDir !== null && !roWhy && !volumes.some((v) => v.path === e.path);    // a mount point stays
  const slowRename = useRef(null);
  slowRename.current = (path) => {
    const e = byPath.get(path);
    if (!e || renaming || selected.size !== 1 || !selected.has(path) || !canSlowRename(e) || !focusedRef.current) return;
    startRename(e);
  };
  const cancelSlow = () => { slow.current.cancel(); if (slowTimer.current) { clearTimeout(slowTimer.current); slowTimer.current = null; } };
  useEffect(() => { if (!winFocused) cancelSlow(); }, [winFocused]);
  useEffect(() => cancelSlow, [loc.type, loc.path, active]);
  useEffect(() => () => cancelSlow(), []);
  const commitRename = () => {
    const r = renaming;
    setRenaming(null);
    if (!r) return;
    const name = r.value.trim();
    if (!name || name === fs.basename(r.path) || name.includes('/')) return;
    const to = `${fs.parent(r.path)}/${name}`;
    const go = () => {
      if (fs.isSlow(r.path)) {
        // on a slow folder (rclone moves it at the provider; a stick being written to): off the thread, shown when done
        fs.renameAsync(r.path, to).then(() => { undo.rename(r.path, to); moveTags(r.path, to); safeMoved(r.path, to); rdirs.settle([r.path]); bump(); setSelected(new Set([to])); }, report);
        return;
      }
      try { fs.rename(r.path, to); undo.rename(r.path, to); moveTags(r.path, to); safeMoved(r.path, to); bump(); setSelected(new Set([to])); } catch (e) { report(e); }
    };
    const ext = (n) => { const i = n.lastIndexOf('.'); return i > 0 ? n.slice(i + 1).toLowerCase() : ''; };
    const entry = byPath.get(r.path);
    if (prefs.warnExtension && entry && !entry.dir && ext(name) !== ext(entry.name)) {
      setConfirm({ text: tr('files.confirm.extension', { from: `.${ext(entry.name)}`, to: ext(name) ? `.${ext(name)}` : tr('files.confirm.noExtension') }), detail: tr('files.confirm.extensionDetail'), ok: tr('files.confirm.extensionOk'), run: go });
      return;
    }
    go();
  };
  // actions receive the paths to use (the context menu fixes them when it opens: the selection
  // at that moment, or the right-clicked item if it was not selected)
  const askDelete = (paths = selPaths) => setConfirm({ text: tr('files.confirm.delete', { count: paths.length }), detail: tr('files.confirm.cantUndo'), ok: tr('files.menu.deleteNow'), destructive: true,
    run: async () => { for (const p of paths) await fs.removeFromTrashAsync(p).catch(report); bump(); } });
  // an AI agent's input (Hands): dropped, and its call told why (lord.hands.refuseInput, person-only) instead of
  // "done"; a LordOS without the native drops it all the same
  const agentRefused = () => {
    let agent = false;
    try { agent = typeof lord !== 'undefined' && !!lord.hands?.injecting?.(); } catch (e) { agent = true; }
    if (agent) { try { lord.hands?.refuseInput?.('person-only'); } catch (e) { /* dropped anyway */ } }
    return agent;
  };
  const askEmpty = () => {
    // emptying the Trash is the person's own (Hands: the skin's button and the menu included; fs.emptyTrash is refused
    // natively to an agent's input too)
    if (agentRefused()) return;
    const run = () => { fs.emptyTrashAsync().catch(report).finally(bump); };
    if (!prefs.warnEmptyTrash) { run(); return; }
    setConfirm({ text: tr('files.confirm.empty'), detail: tr('files.confirm.cantUndo'), ok: tr('files.menu.emptyTrash'), destructive: true, run });
  };
  // Settings → Advanced: what has been in the Trash over 30 days goes when Files starts
  useEffect(() => {
    if (!prefs.trash30) return;
    const limit = Date.now() - 30 * 86400000;
    const old = fs.trashList().filter((x) => { const at = Date.parse(x.deleted); return at && at < limit; });
    if (old.length) (async () => { for (const x of old) await fs.removeFromTrashAsync(x.id).catch(() => { /* stays */ }); bump(); })();
  }, []);
  // Open in Terminal: the Terminal app in a window of its own, at this folder
  const openTerminal = (path = curDir) => { if (path) wm.open('terminal', { new: true, args: { cwd: path } }); };
  // Connect to Server: returns { error, store } to show, or nothing when it went on
  // how: for an http(s) address, 'folder' (WebDAV, in Files) or 'web' (the browser); asked when the address doesn't say
  const connectTo = (text, how = null) => {
    let a = parseAddress(text);
    if (!a.error && a.kind === 'web' && how !== 'web') {
      if (how !== 'folder' && !looksDav(a.path)) return { choose: true };
      a = davOf(a);
    }
    if (a.error) return { error: tr(`files.connect.err.${a.error}`, { scheme: a.scheme || '' }) };
    const clientFor = (scheme) => launcherApps.find((x) => x.kind === 'linux' && (x.mimeTypes || []).includes(`x-scheme-handler/${scheme}`));
    if (a.kind === 'mount') {
      if (a.port) return { error: tr('files.connect.err.port') };
      const addr = hostAddress(lan.available() ? lan.poll().hosts : [], a.host);
      if (!addr) return { error: tr('files.connect.err.name', { name: a.host }) };
      noteServer(a.text);
      setSheet(null);
      setConnAsk({ kind: a.scheme, addr, host: a.host, user: a.user, share: a.scheme === 'smb' ? a.share : a.path });
      return null;
    }
    if (a.kind === 'folder') {
      noteServer(a.text);
      setSheet(null);
      setRemoteAsk({ kind: a.scheme === 'ssh' ? 'sftp' : a.scheme, host: a.host, port: a.port, user: a.user, path: a.path, ssh: a.scheme === 'ssh' ? sshLine(a) : null });
      return null;
    }
    if (a.kind === 'remote') {
      noteServer(a.text);
      setSheet(null);
      wm.open('remote-desk', { new: true, args: { proto: a.scheme, host: a.host, port: a.port, user: a.user } });
      return null;
    }
    const app = clientFor(a.scheme);
    if (!app) return { error: tr('files.connect.err.noClient', { scheme: a.scheme }) };
    noteServer(a.text);
    if (!lord.apps.launchUri(app.desktopId, a.text)) return { error: tr('files.connect.err.launch', { name: app.name }) };
    setSheet(null);
    return null;
  };
  const toTrash = (from = selPaths) => {
    const paths = topmost(from);         // what is inside a folder that goes too goes with it (selmodel.js)
    if (paths.length && blocked()) return;
    if (!paths.length || readOnly || loc.type === 'network' || heldOpen(paths)) return;
    // deleting from the Trash for good is the person's own: never an AI agent's key or click (Hands; lord-server also
    // refuses fs.removeFromTrash to an agent's input)
    if (loc.type === 'trash') { if (agentRefused()) return; askDelete(paths); return; }
    // Cloud (docs/CLOUD.md 17.2): what is in a cloud account is deleted there, after asking, and never moved into a
    // .Trash folder inside the cloud; it goes to the provider's own trash where it has one, so Restore isn't offered
    const split = cloudModel.splitTrash(paths, cf.accounts);
    let n = 0;
    // on a slow folder (a disk that can be taken out, a network share, Connect to Server) the move to its Trash runs off the thread: the items leave the
    // view at once and come back only if the move failed
    const slow = split.local.filter((p) => fs.isSlow(p));
    const quick = split.local.length - slow.length;
    const noteTrash = undo.trashing(), noteSlow = undo.trashing();
    const gone = [];
    for (const p of split.local) { if (slow.includes(p)) continue; try { fs.trash(p); n++; gone.push(p); } catch (e) { report(e); } }
    // a local folder is listed off the thread too: what went leaves the view now, not when the new listing comes (a
    // second Delete meanwhile would ask for it again)
    noteTrash(gone);
    if (gone.length) { rdirs.hide(gone); rdirs.settle(gone); const g = new Set(gone); setSelected((s) => (s.size ? new Set([...s].filter((p) => !g.has(p))) : s)); }
    if (n) { setMsg(tr('files.trashed', { count: n })); bump(); }
    // told to Hands' events bus (docs/HANDS.md "App events"): how many items went to the Trash and how many did not, never
    // their names. Deleting for good and emptying the Trash are the person's own and are not told
    if (quick) handsEvent('files', 'trash-finished', { op: 'trash', count: quick, failed: quick - n, by: 'person' });
    if (slow.length) {
      rdirs.hide(slow);
      setSelected(new Set());
      fs.forEachPath(slow, (p) => fs.trashAsync(p).then(() => 1, (e) => { report(e); return 0; })).then((done) => {
        rdirs.settle(slow);
        noteSlow(slow.filter((p, i) => done[i] && !fs.isRemote(p)));
        const k = done.reduce((a, b) => a + b, 0);
        handsEvent('files', 'trash-finished', { op: 'trash', count: slow.length, failed: slow.length - k, by: 'person' });
        if (k) { setMsg(tr('files.trashed', { count: k })); bump(); }
      });
    }
    const ask = (i) => {
      const g = split.cloud[i];
      if (!g) return;
      const pr = cloudModel.deletePrompt(g.acc, g.paths.length);
      setConfirm({ text: tr(pr.title.key, pr.title.vars), detail: tr(pr.detail.key, pr.detail.vars), ok: tr('cloud.delete.ok'), destructive: true, run: () => {
        // the delete runs on the cloud's thread; the items leave the view now, and a new listing (off this thread too)
        // brings back any the provider refused
        rdirs.hide(g.paths);
        setSelected(new Set());
        cloud.delete(g.paths).then((r) => {
          rdirs.settle(g.paths);
          const failed = (r && r.failed) || [];
          setMsg(r && r.error ? errorText(r.error) : failed.length ? errorText(failed[0].error)
            : tr('cloud.delete.done', { count: g.paths.length, provider: cloudModel.providerName(g.acc) }));
          bump();
        });
        setTimeout(() => ask(i + 1), 0);
      } });
    };
    ask(0);
  };
  const trashRef = useRef(toTrash);
  trashRef.current = toTrash;
  const cutSel = (paths = selPaths) => { if (!paths.length || blocked() || heldOpen(paths)) return; if (!readOnly) cutFiles(topmost(paths)); };
  // Put Back All (the Trash's menu, #303): everything goes back where it was, after asking
  // no longer kept, its copies still here: freed now if the person says so; Enter leaves them (#598)
  const askFreeUp = (off) => setConfirm({ text: tr('cloud.unkept.title'), detail: unkeptText(off), ok: tr('cloud.freeUp'), cancel: tr('cloud.unkept.notNow'), cautious: true,
    run: () => setMsg(freeUp(off.paths)) });
  // still kept, through a folder above: said, and that folder is no longer kept if the person says so
  const askKeptWith = (acc, above) => { const said = keptWithText(acc, above); setConfirm({ text: said.title, detail: said.body, ok: tr('cloud.stopKeeping'), cautious: true,
    run: () => { const off = cloudModel.unkept(acc, above); cloud.unkeep(above); if (off) askFreeUp(off); } }); };
  const askRestoreAll = () => setConfirm({ text: tr('files.confirm.restoreAll'), detail: tr('files.confirm.restoreAllDetail'), ok: tr('files.menu.restore'),
    run: () => { let ids = []; try { ids = fs.trashList().map((x) => x.id); } catch (e) { report(e); } restore(ids); } });
  const restore = async (paths = selPaths) => {
    let n = 0;
    for (const p of paths) await fs.restoreAsync(p).then(() => { n++; }, report);
    if (n) { setMsg(tr('files.restored', { count: n })); bump(); }
    if (paths.length) handsEvent('files', 'trash-finished', { op: 'restore', count: paths.length, failed: paths.length - n, by: 'person' });
  };
  // disks: the same closed actions as the Disks app (an internal disk asks for an administrator)
  const mount = (p) => {
    if (needsDiskFormats(p.fstype)) {
      setConfirm({ text: tr('files.disk.formatsTitle', { name: p.label || p.name }), detail: tr('files.disk.formatsDetail'), ok: tr('files.disk.formatsGet'), run: openDiskFormats });
      return;
    }
    setMsg(tr('files.disk.mounting', { name: p.label || p.name }));
    // a LOG line says it was mounted read-only (NTFS that Windows left hibernated): it stays on screen
    let note = null;
    admin.run('disk-mount', p.name, (line) => { note = statusText(line); }, { quiet: true }).then(
      (path) => { setVolumes(fs.volumes()); setMsg(note); const at = String(path || '').trim(); if (at.startsWith('/')) navigate(dirLoc(at)); },
      (e) => setMsg(e.message));
  };
  const release = (r, path) => {
    if (r.remote) { if (lan.disconnect(path)) { setVolumes(fs.volumes()); if (curDir && (curDir === path || curDir.startsWith(`${path}/`))) navigate(homeLoc()); } else setMsg(tr('errors.share.busy')); return; }
    admin.run(r.action, r.name, null, { quiet: true }).then(
      () => { setVolumes(fs.volumes()); setMsg(tr(r.action === 'disk-eject' ? 'disks.ejected' : 'disks.unmounted')); if (curDir && (curDir === path || curDir.startsWith(`${path}/`))) navigate(homeLoc()); },
      (e) => setMsg(e.message));
  };
  // ---- safes ----
  // opening asks (sdk/safesheets.jsx); one that is open is a folder. Never an AI agent's (docs/HANDS.md)
  const openSafe = (path) => {
    const s = safeMap[path];
    if (safeModel.isOpenState(s) && s.mount) { navigate(dirLoc(s.mount)); return; }
    if (!safeModel.isWorking(s) && !safeRefusesAgent()) setSafeAsk({ kind: 'open', path });
  };
  const safeClosed = (path) => setMsg(tr('safes.closed', { name: safeModel.safeName(path) }));
  const closeSafe = (path) => {
    if (safeModel.isWorking(safeMap[path]) || safeRefusesAgent()) return;
    safes.close(path).then(() => safeClosed(path), (e) => { if (e.code === 'busy') setSafeAsk({ kind: 'busy', path }); else if (safeModel.errorKey(e.code)) setMsg(tr(safeModel.errorKey(e.code))); });
  };
  const newSafe = () => { if (!safeRefusesAgent()) setSafeAsk({ kind: 'new', dir: wDir || dirs.find((d) => d.label === 'documents')?.path || fs.home() }); };
  const safeActs = { close: closeSafe, ask: (a) => { if (!safeRefusesAgent()) setSafeAsk(a); } };
  const inSafe = useSafeSpace(withSafes ? safeModel.safeAt(safeMap, loc.type === 'dir' ? loc.path : '') : null);     // looking inside one: the status bar says how much is used
  // a safe that closed, here, in another window or by itself: this window doesn't stay in a folder that is gone
  const openMounts = Object.values(safeMap).filter((s) => safeModel.isOpenState(s) && s.mount).map((s) => s.mount);
  const hadMounts = useRef([]);
  useEffect(() => {
    const gone = hadMounts.current.filter((m) => !openMounts.includes(m));
    hadMounts.current = openMounts;
    if (curDir && gone.some((m) => curDir === m || curDir.startsWith(`${m}/`))) navigate(homeLoc());
  }, [openMounts.join('\n')]);
  // opened from elsewhere (the desktop's icons, a search: sdk/sysopen.js)
  useEffect(() => {
    if (!withSafes || !args?.safe || !args.nonce || askedNonces.has(args.nonce)) return;
    askedNonces.add(args.nonce);
    openSafe(String(args.safe));
  }, [args?.nonce]);
  const safeRows = useMemo(() => (withSafes ? safeModel.sidebarSafes(safesKnown, safeMap, (p) => { try { return !fs.stat(p).dir; } catch (e) { return false; } }) : []), [safesKnown.join('\n'), safeMap, volumes, version]);
  // next to each item: in the column view one picked in a deeper column stays in its own folder
  const copySel = (paths) => { if (paths.length && !heldOpen(paths)) copyFiles(topmost(paths)); };
  const duplicate = (paths = selPaths) => { if (paths.length && (blocked() || heldOpen(paths))) return; if (wDir && paths.length) for (const g of byFolder(topmost(paths))) undoDone((onDone) => transfer(g.paths, g.dir, false, knownNames(g.dir), onDone)); };
  // Undo / Redo (Ctrl+Z, Ctrl+Shift+Z, Edit menu): what this window did last, refused with the reason when the disk
  // changed since (undo.js); deleting for good is never in the history
  const undoLabel = (way) => { const e = undo.next(way); return e ? tr(way === 'undo' ? 'files.menu.undoOp' : 'files.menu.redoOp', { action: tr(opKey(e)) }) : tr(way === 'undo' ? 'files.menu.undo' : 'files.menu.redo'); };
  const undoRun = (way) => {
    const tell = (r) => {
      if (r.none) { setMsg(tr(way === 'undo' ? 'files.undo.nothing' : 'files.undo.nothingRedo')); return; }
      const action = tr(opKey(r.entry));
      if (r.wait) { setMsg(tr('files.undo.wait')); return; }
      if (r.refused) setMsg(`${tr(way === 'undo' ? 'files.undo.cantUndo' : 'files.undo.cantRedo', { action })} ${tr(`files.undo.why.${r.refused}`, { name: fs.basename(r.path || '') })}`);
      else if (r.error) report(r.error);
      else setMsg(tr(way === 'undo' ? 'files.undo.undone' : 'files.undo.redone', { action }));
      // stopped halfway: what already ran is said too
      if ((r.refused || r.error) && r.partial) setMsg((m) => `${m || ''} ${tr('files.undo.partial')}`.trim());
      bump();
    };
    const r = undo.run(way, tell);
    if (!r.running) tell(r);
  };
  // Files another app copied are copied for real: a sheet first says how many, from which app and which ones
  // (Enter cancels), so a list put on the clipboard behind the person's back is never pasted unseen.
  const doPaste = () => {
    if (canPaste(clip) && blocked()) return;
    if (!wDir) return;
    const c = pastePlan();
    const ask = pasteAsk(c);
    if (!ask) { undoDone((onDone) => paste(wDir, knownNames(wDir), c, askConflict, { ...conflictOpts.current, onDone })); return; }
    const dir = wDir;
    const app = shortAppName(linuxAppFor(ask.from)) || ask.from || tr('files.confirm.pasteAnotherApp');
    const lines = [...ask.names, ...(ask.more ? [tr('files.confirm.pasteMore', { count: formatNumber(ask.more) })] : [])];
    setConfirm({ text: tr('files.confirm.pasteFrom', { count: ask.count, app }), detail: lines.join('\n'), ok: tr('files.menu.paste'), cautious: true,
      run: () => undoDone((onDone) => paste(dir, knownNames(dir), c, askConflict, { ...conflictOpts.current, onDone })) });
  };
  // a provider for a file no app here opens, or the person's choice that starts a machine first (ops.js openEntry):
  // asked, with "Always open .ext files with …" when offerAlways
  const askProvider = (e, p, o = {}) => setProviderAsk({ e, p, start: !!o.start, offerAlways: !!o.offerAlways, always: false });
  const ctx = { navigate, linuxApps: launcherApps, t: tr, say: setMsg, askProvider, quickLook: (e) => { setSelected(new Set([e.path])); setQuick(true); },
    openArc: (e) => { setMsg(tr('docs.opening', { name: e.name })); extractEntry(e).then((real) => openEntry({ name: e.name, path: real, size: e.size, mtime: e.mtime }, ctx)).catch((err) => setMsg(tr('docs.extractError', { name: e.name, error: err.message }))); } };
  const arcReport = (m) => setMsg(m);
  // a computer: its best way in; connected shares open as folders
  const openWay = (w, h) => {
    if (w.volume) { navigate(dirLoc(w.volume.path)); return; }
    if (w.mode === 'screen') { wm.open('remote-desk', { new: true, args: { proto: w.app, host: h.addr, port: w.port, user: '' } }); return; }
    if (w.mode === 'remote') { setRemoteAsk({ ...w.ask, ssh: w.ask.kind === 'sftp' ? `ssh ${h.addr}` : null }); return; }
    // a share open to guests, or an NFS export, mounts by itself; anything else asks who connects
    if (w.share && (w.kind === 'nfs' || ['anonymous', 'guest'].includes(h.session))) {
      setMsg(tr('files.net.connecting'));
      lan.mount({ kind: w.kind, addr: h.addr, share: w.share }).then((at) => { rememberHostName(h.addr, hostName(h)); setMsg(null); setVolumes(fs.volumes()); navigate(dirLoc(at)); },
        () => { setMsg(null); setConnAsk({ kind: w.kind, addr: h.addr, host: hostName(h), user: '', share: w.share }); });
      return;
    }
    setConnAsk({ kind: w.kind, addr: h.addr, host: hostName(h), user: '', share: w.share });
  };
  const open = (e) => {
    if (e.netWay) { openWay(e.netWay, e.netParent); return; }
    if (e.netPlace) { if (e.netPlace.kind === 'pin') reconnect(e.netPlace.pin); else navigate(dirLoc(e.netPlace.path)); return; }
    if (e.netHost) { if (e.ways[0]) openWay(e.ways[0], e.netHost); else setMsg(tr('files.net.nothing')); return; }
    if (e.trash) { setSelected(new Set([e.path])); setQuick(true); return; }
    if (!e.dir && cloudModel.cantOpen(cf.accountOf(e.path), cf.status[e.path])) { setOfflineAsk(e); return; }
    if (withSafes && safeModel.isSafeEntry(e)) { openSafe(e.path); return; }
    if (prefs.foldersInTabs && e.dir && !e.arc && !e.app) { newTabAt({ type: 'dir', path: e.path }); return; }
    openEntry(e, ctx);
  };
  const openSel = (list = sel) => { for (const e of list.slice(0, 8)) open(e); };
  const newTabAt = (l) => { setTabs((ts) => [...ts, newTab(l || tab.loc, tab)]); setActive(tabs.length); setSelected(new Set()); };
  const closeTab = (i) => {
    if (tabs.length === 1) { wm.close(wid); return; }
    if (tabs[i]) forgetScroll(scrollMemo.current, tabs[i].id);
    setTabs((ts) => ts.filter((_, j) => j !== i));
    setActive((a) => (a >= i && a > 0 ? a - 1 : a));
  };
  // ---- split view (splitmodel.js, splitpane.jsx) ----
  // F3 / View → Split View; Tab makes the other pane the active one: the two swap, so the tab is always the pane with
  // the keys and every action, menu and skin works on it unchanged
  const pendingMenu = useRef(null);
  const toggleSplit = () => {
    if (renaming) commitRename();
    // #407: a new other pane opens where the active pane is scrolled to (both show the same place); closed, its record goes
    if (split) forgetScroll(scrollMemo.current, OTHER);
    else copyScroll(scrollMemo.current, tab.id, OTHER);
    setSplit((s) => splitToggle(s, tab));
  };
  // how: { select, ev } an item of the other pane pressed (selected, and dragged if the pointer moves on), { context: ev }
  // a right click there (the menu opens once the pane is the active one), { select, open } a double click
  const activatePane = (how = {}) => {
    if (!split) return;
    if (renaming) commitRename();
    cancelSlow();
    const r = swapPanes(tab, split, selected);
    // #407: the scroll offsets swap with the panes, so each list stays where it was
    swapScroll(scrollMemo.current, tab.id);
    let picked = r.selected;
    if (how.select) picked = picked.includes(how.select) ? picked : [how.select];
    setTabs((ts) => ts.map((x, i) => (i === active ? r.tab : x)));
    setSplit(r.split);
    setSelected(new Set(picked));
    anchor.current = lead.current = how.select || null;
    setQuery(''); setDebounced('');
    // what was unfolded on the Network page comes back with it, as navigate() does
    if (tab.loc.type === 'network') netExpanded.current = expanded;
    setExpanded(r.tab.loc.type === 'network' ? netExpanded.current : new Set());
    setQuick(false);
    // the newly active pane is drawn by the active pane's view, which opens at the top: its selected item is scrolled
    // into sight (reveal, as "Show in folder" does)
    if (picked.length) setRevealed({ path: how.select || picked[0], at: Date.now() });
    const at = r.tab.loc.type;
    if (how.ev && !how.ev.button && how.select && at !== 'trash' && at !== 'network' && at !== 'apps') press.current = { paths: picked, x: how.ev.x, y: how.ev.y };
    if (how.context) { const p = local(how.context); pendingMenu.current = { x: p.x, y: p.y, path: how.select || null }; }
    if (how.open) pendingMenu.current = { open: how.select };
  };
  // the right click or double click that made the other pane active acts once it is drawn as the active one
  useEffect(() => {
    const p = pendingMenu.current;
    if (!p) return;
    pendingMenu.current = null;
    const e = p.path || p.open ? byPath.get(p.path || p.open) : null;
    if (p.open) { if (e) open(e); return; }
    setMenu({ x: p.x, y: p.y, items: e ? itemMenu(e) : bgMenu() });
  });
  // F5 / F6, "Copy to Other Pane" and "Move to Other Pane": the selection goes to the other pane's folder through the
  // same copy engine as a drag (names taken there are asked about, conflicts.js); a move from a folder Files only browses
  // says why instead, and so does a folder there that takes no changes
  const toOther = (move, paths = selPaths) => {
    if (!split || !paths.length) return;
    const plan = transferCheck(split, topmost(paths));
    if (plan.reason === 'noFolder') { setMsg(tr('files.split.noFolder')); return; }
    if (plan.reason) { if (plan.reason === 'same') setMsg(tr('files.split.sameFolder')); return; }
    if (move && blocked()) return;
    if (move && readOnly) return;
    const dir = plan.dir;
    if (!fs.isRemote(dir) && folderReadOnly(dir, fs.home(), fs.stat)) { blocked(readOnlyWhy(dir, true, fs.home(), userName()), dir); return; }
    send(plan.paths, dir, move, knownNames(dir));
  };
  // a folder's "Open in Other Pane": the other pane goes there and stays the one without the keys
  const openInOther = (path) => setSplit((s) => otherNavigate(s, dirLoc(path), viewOf, sameLoc));
  const otherTarget = split ? otherDir(split) : null;
  // a slow folder (a cloud account, a share) in the other pane is listed again when something changed, as the active
  // pane's is: a copy, a move or a drop into it shows up there
  useEffect(() => { if (otherTarget && fs.isRemote(otherTarget) && rdirs.has(otherTarget)) rdirs.refresh(otherTarget); }, [otherTarget, version]);
  // another view lays the items out anew: its list opens at the top (#407 keeps an offset for one view)
  const setView = (view) => { if (view !== tab.view) forgetScroll(scrollMemo.current, tab.id); patchTab({ view }); keepView(view, tab.sort); };
  // zoom (issue #33): icon and text size of the icon and list views, a step per view, kept with the place
  const zoomable = ZOOM_VIEWS.includes(shownView);
  const zoom = zoomOf(tab.zoom, shownView);
  const setZoom = (z) => {
    if (!zoomable) return;
    const next = Math.max(ZOOM_MIN, Math.min(ZOOM_MAX, Math.round(z)));
    if (next === zoom) return;
    const map = zoomWith(tab.zoom, shownView, next);
    patchTab({ zoom: map });
    keepView(tab.view, tab.sort, map);
  };
  const zoomStep = (d) => setZoom(zoom + d);
  // Ctrl + wheel (or two fingers on a touchpad with Ctrl) zooms instead of scrolling
  const onZoomWheel = (e) => {
    if (!e.ctrl) return;
    e.stopPropagation();
    if (!e.precise || e.notches) zoomStep(e.deltaY < 0 ? 1 : -1);
  };
  const setSort = (by) => {
    const sort = { by, desc: tab.sort.by === by ? !tab.sort.desc : by === 'date' || by === 'size' };
    patchTab({ sortChosen: true, sort });
    keepView(tab.view, sort);
  };

  // ---- selection (selmodel.js: over the rows shown) ----
  const ends = () => ({ selected, anchor: anchor.current, lead: lead.current });
  const select = (s) => { anchor.current = s.anchor; lead.current = s.lead; setSelected(s.selected); return s.selected; };
  const onItemDown = (e, ev) => {
    if (renaming && renaming.path !== e.path) commitRename();
    slow.current.press({ key: e.path, t: lord.now(), x: ev.x, y: ev.y, button: ev.button, mods: !!(ev.shift || ev.alt || ev.ctrl || ev.meta), onName: !!ev.onName,
      focused: focusedRef.current, sole: selected.size === 1 && selected.has(e.path), canRename: canSlowRename(e) });
    if (ev.button === 2) return;
    let next;
    let single = null;                    // one of several, pressed with no modifier: they may be dragged; let go without that, it alone stays
    if (ev.meta || ev.ctrl) { next = new Set(selected); if (next.has(e.path)) next.delete(e.path); else next.add(e.path); anchor.current = lead.current = e.path; }
    else if (ev.shift) {
      // over the rows shown: an unfolded folder's too, and in the column view this column's (#600)
      const rows = colItems ? columnOf(colItems, e.path) : shownItems;
      next = select(clickRange(rows, colItems ? indexRows(rows) : shownAt, ends(), e.path));
    } else {
      const drags = !e.app && !e.netHost && !e.netWay && !e.netPlace && loc.type !== 'trash' && !ev.noDrag;
      if (selected.has(e.path) && selected.size > 1 && drags) { next = selected; single = e.path; } else next = new Set([e.path]);
      anchor.current = lead.current = e.path;
    }
    setSelected(next);
    // (dragged: what is selected and shown, not what was selected in a folder folded since)
    if (!e.app && !e.netHost && !e.netWay && !e.netPlace && loc.type !== 'trash') press.current = { paths: next.has(e.path) ? topmost([...next].filter((p) => shownAt.has(p))) : [e.path], single, x: ev.x, y: ev.y };
  };

  // a shortcut, not a copy: a folder on a server remembers how to get back to it
  const addFavorite = (path) => {
    const known = byPath.get(path);
    if (known) { if (!known.dir) return; } else { try { if (!fs.stat(path).dir) return; } catch (e) { return; } }
    const v = fs.volumes().find((x) => isShareFs(x.fs) && (path === x.path || path.startsWith(`${x.path}/`)));
    addFavoriteFolder({ path, name: v && path === v.path ? v.name : fs.basename(path), address: v ? originOf(v.path, v.fs, v.name) : '' });
  };
  const offline = (f) => !!f.address && !volumes.some((v) => f.path === v.path || f.path.startsWith(`${v.path}/`));
  const openFavorite = (f) => {
    if (offline(f)) { reconnect(f); return; }
    // on a Cloud account or a share the folder opens at once: its listing (off the thread) says if it is gone
    if (fs.isRemote(f.path)) { navigate(dirLoc(f.path)); return; }
    try { if (fs.stat(f.path).dir) { navigate(dirLoc(f.path)); return; } } catch (e) { /* below */ }
    setMsg(tr('files.fav.gone', { name: f.name }));
  };
  // ---- drag and drop (the same disk moves, another one copies; ⌥ copies, Shift moves: sdk/dragmodel.js. Into a Linux
  // app it copies, Shift moves: wl.c) ----
  const dropOf = (inst) => { for (let n = inst; n; n = n.parent) { if (n.props?.dropPath) return n.props.dropPath; if (n.props?.dropTrash) return 'trash:'; } return null; };
  // a Favorites item under the pointer (#303: dragging one reorders the list), its key (sidebarmodel.js)
  const sideKeyOf = (inst) => { for (let n = inst; n; n = n.parent) if (n.props?.sideKey) return n.props.sideKey; return null; };
  // another app's window under the pointer that takes files (an onFilesDrop prop, e.g. the Terminal: their paths)
  const filesDropOf = (inst) => { for (let n = inst; n; n = n.parent) if (typeof n.props?.onFilesDrop === 'function') return n.props.onFilesDrop; return null; };
  // and its onFilesOver(paths, how), if it has one: told while the drag is over it, and with null once it leaves or drops
  // (the Terminal says where the files will go)
  const filesOverOf = (inst) => { for (let n = inst; n; n = n.parent) if (typeof n.props?.onFilesDrop === 'function') return typeof n.props.onFilesOver === 'function' ? n.props.onFilesOver : null; return null; };
  const overNow = useRef(null);
  const tellOver = (fn, paths, how) => {
    if (overNow.current && overNow.current !== fn) { try { overNow.current(null); } catch (e) { /* its app is gone */ } }
    overNow.current = fn;
    if (fn) { try { fn(paths, how); } catch (e) { overNow.current = null; } }
  };
  useEffect(() => {
    // the ghost and the place under it, from the pointer's last event: drawn again when ⌥ or Shift changes with the pointer
    // still, and when it gets known which disk a folder is on
    const showDrag = () => {
      const p = press.current;
      const e = p && p.last;
      if (!e) return;
      const target = dropOf(e.target);
      const onto = target && !p.paths.includes(target) && (!p.favOnly || target === 'fav:') ? target : null;
      // over another app's window that takes files, or a Linux window that agreed to: the ghost says so (a +)
      const takes = !target && !p.favOnly && (!!filesDropOf(e.target) || (p.linux && !!wayland.dragTaken()));
      const how = onto && onto !== 'trash:' && onto !== 'fav:' ? p.plan.plan(p.paths, onto, e) : null;
      dnd.ghost.set({ paths: p.paths, x: e.x, y: e.y, copy: !!how && !how.move && how.paths.length > 0, favOnly: p.favOnly, takes, dir: p.dir });
      tellOver(!target && !p.favOnly ? filesOverOf(e.target) : null, p.paths, { alt: e.alt });
      dnd.target.set(onto);
    };
    const modKey = (e) => {
      const l = press.current && press.current.last;
      if (!l || (e.key !== 'Alt' && e.key !== 'Shift')) return;
      l[e.key === 'Alt' ? 'alt' : 'shift'] = !!e.down;
      showDrag();
    };
    const kd = addListener('keydown', modKey), ku = addListener('keyup', modKey);
    const mv = addListener('pointermove', (e) => {
      slow.current.move(e.x, e.y);
      const p = press.current;
      if (!p) return;
      if (!p.moved && Math.hypot(e.x - p.x, e.y - p.y) < 6) return;
      if (p.reorder) {
        p.moved = true;
        sideDragEnd.current = Date.now();
        const to = sideKeyOf(e.target);
        const side = to ? dropSide(favOrderRef.current, p.reorder, to) : null;
        const r = side ? { from: p.reorder, to, side } : null;
        const was = dnd.reorder.get();
        if ((was && was.to) !== (r && r.to) || (was && was.side) !== (r && r.side)) dnd.reorder.set(r);
        return;
      }
      // the drag starts: a Linux window it goes over gets the paths too (lord-server offers them as text/uri-list)
      if (!p.moved && !p.favOnly) p.linux = wayland.dragFiles(p.paths);
      if (!p.moved) p.dir = !!byPathRef.current?.get(p.paths[0])?.dir;      // the ghost is a folder
      if (!p.plan) { p.plan = fs.dragPlan(() => { if (press.current === p) showDrag(); }); if (!p.favOnly) p.plan.start(p.paths); }
      p.moved = true;
      p.last = { target: e.target, x: e.x, y: e.y, alt: !!e.alt, shift: !!e.shift };
      showDrag();
    });
    const up = addListener('pointerup', (e) => {
      if (e.button === 0 && slow.current.release({ t: lord.now(), x: e.x, y: e.y }) !== null) {
        // a second press within the double-click interval cancels it (the double click opens instead)
        if (slowTimer.current) clearTimeout(slowTimer.current);
        slowTimer.current = setTimeout(() => { slowTimer.current = null; const k = slow.current.due(lord.now() + 20); if (k) slowRename.current(k); }, DOUBLE_CLICK_MS + 20);
      }
      const p = press.current;
      press.current = null;
      if (p && p.reorder) {
        // a Favorites item dropped on another: the order is kept (prefs.sideOrder)
        const r = dnd.reorder.get();
        dnd.reorder.set(null);
        if (p.moved && r) { setSideOrder(moveFavorite(favOrderRef.current, r.from, r.to)); sideDragEnd.current = Date.now(); }
        return;
      }
      if (!p) {
        // a Linux app's files released over a folder of this window: copied there once lord-server has read them; a
        // browser's image (one file's bytes and its name, checked in C: dndgate.c) is saved there under a free name
        const into = dropOf(e.target);
        let mine = false;
        for (let n = e.target; n && !mine; n = n.parent) mine = n === root.current;
        if (mine && into && into !== 'fav:' && into !== 'trash:') {
          wayland.takeDrop((paths) => send(paths, into, false, knownNames(into)), { data: ({ name, data }) => {
            let path;
            try {
              const known = knownNames(into);
              path = `${into}/${freeName(into, name, known ? new Set(known) : undefined)}`;
            } catch (err) { report(err); return; }
            fs.writeAsync(path, data).then(() => { if (fs.isRemote(into)) rdirs.refresh(into); bump(); setSelected(new Set([path])); }, report);
          } });
        }
        return;
      }
      if (!p.moved) { if (p.single) setSelected(new Set([p.single])); return; }
      if (p.linux) wayland.endDrag();       // released over a Linux window, lord-server already dropped it there
      const target = dropOf(e.target);
      dnd.ghost.set(null); dnd.target.set(null);
      tellOver(null);
      const other = !target && !p.favOnly ? filesDropOf(e.target) : null;
      if (other) { try { other(p.paths, { alt: !!e.alt, x: e.x, y: e.y }); } catch (err) { console.warn('files drop:', err); } return; }
      if (target === 'fav:') { p.paths.forEach(addFavorite); return; }
      if (p.favOnly || !target || p.paths.includes(target)) return;      // a mounted volume is never moved
      const how = target === 'trash:' ? null : p.plan.plan(p.paths, target, { alt: !!e.alt, shift: !!e.shift });
      if (heldRef.current(p.paths)) return;    // nor an open safe's file, not copied either: a disk in use, whose copy may be broken
      if (target === 'trash:') { trashRef.current(p.paths); return; }       // (cloud paths are asked about and deleted there)
      if (how.paths.length) send(how.paths, target, how.move, knownNames(target));
    });
    return () => { mv(); up(); kd(); ku(); };
  }, []);

  // ---- context menus ----
  // "Let a Flatpak app save here…" (docs/FLATPAK.md, "Folders an app may change"): a local folder, with Flatpak apps
  // installed; the app is picked and the answer confirmed in a person-only sheet (sdk/flatpakfolders.jsx), lord-server
  // checks the folder again
  const fpApps = flatpakFoldersModel.flatpakApps(launcherApps, compareNames);
  const flatpakFolderItem = (dir) => (fpApps.length && dir && dir.startsWith('/') && !fs.isRemote(dir) && loc.type !== 'trash' && loc.type !== 'archive'
    ? [{ label: tr('flathub.folders.menu'), onClick: () => { grantFolder(dir, fpApps); } }] : []);
  const tagSwatches = (paths) => ({ swatches: Object.entries(TAG_COLORS).map(([color, hex]) => ({ color, hex, on: paths.every((p) => (tags[p] || []).includes(color)), onClick: () => toggleTag(paths, color) })) });
  function itemMenu(e) {
    const paths = selected.has(e.path) ? selPaths : [e.path];
    const list = selected.has(e.path) ? sel : [e];
    if (loc.type === 'trash') {
      return [{ label: tr('files.menu.restore'), onClick: () => restore(paths) }, { label: tr('files.menu.deleteNow'), danger: true, final: true, onClick: () => askDelete(paths) }, '-',
        { label: tr('files.menu.quickLook'), hint: '␣', onClick: () => setQuick(true) }, { label: tr('files.menu.getInfo'), hint: '❖I', onClick: () => setInfo(true) }];
    }
    if (e.netWay) return [{ label: tr('files.net.connect'), onClick: () => open(e) }];
    if (e.netPlace) return placeMenu(e.netPlace, e);
    if (e.netHost) {
      return [{ label: tr('files.net.connect'), onClick: () => open(e), disabled: !e.ways.length },
        ...(e.ways.length > 1 ? [{ label: tr('files.net.connectAs'), submenu: e.ways.map((w) => ({ label: w.label, onClick: () => openWay(w, e.netHost) })) }] : []), '-',
        { label: tr('files.net.copyAddress'), onClick: () => { clipboard.set(e.netHost.addr); setMsg(tr('files.net.copied', { text: e.netHost.addr })); } }];
    }
    if (e.app) return [{ label: tr('files.menu.open'), onClick: () => open(e) }];
    if (e.arc) {
      // inside an archive: open, view and extract (it cannot be modified)
      return [{ label: tr('files.menu.open'), onClick: () => open(e) }, { label: tr('files.menu.quickLook'), hint: '␣', onClick: () => setQuick(true) }, '-',
        { label: tr('docs.extractSelected', { count: list.length }), onClick: () => { const dir = fs.parent(e.arc.file); const name = freeName(dir, archive.stem(fs.basename(e.arc.file)));
          setMsg(tr('docs.extracting', { name: fs.basename(e.arc.file) }));
          archive.extract(e.arc.file, `${dir}/${name}`, { only: list.map((x) => x.arc.inner) }).then((r) => { bump(); setMsg(tr('docs.extracted', { name, count: r.files })); }).catch((err) => setMsg(tr('docs.extractError', { name, error: err.message }))); } }];
    }
    const openers = openersFor(e, launcherApps, tr);
    // no provider opens it yet but one says why (a Windows program, a Windows machine with older LordOS tools): a note
    // at the end of Open with, so the menu doesn't just leave it out
    const hints = e.dir ? [] : openHintsFor(e);
    // the apps, then the providers (a machine…); the person's "Always open .ext files with …" one can be forgotten here
    const openWithItems = (f, list) => {
      const items = [];
      list.forEach((o, i) => {
        if (o.provider && !o.isDefault && i > 0 && !(list[i - 1].provider && !list[i - 1].isDefault)) items.push('-');
        items.push({ label: o.label, onClick: o.run });
      });
      if (list.some((o) => o.provider && o.isDefault)) items.push('-', { label: tr('files.openWith.forget', { ext: openExtOf(f.name) }), onClick: () => setDefaultProvider(f, null) });
      hints.forEach((h, i) => { if (items.length && !i) items.push('-'); items.push({ note: h }); });
      return items;
    };
    // where Compress and New Folder with Selection put what they make: next to the item (a deeper column's own folder,
    // an unfolded folder's in the list)
    const here = wDir && (colItems || listItems) ? fs.parent(e.path) || wDir : wDir;
    return [
      { label: tr('files.menu.open'), hint: '❖↓', onClick: () => openSel(list), ...(withSafes && list.some(safeModel.isSafeEntry) ? { handsDeny: 'never' } : null) },
      ...(withSafes && list.length === 1 && safeModel.isSafeEntry(e) ? [...safeMenu(e.path, safeModel.isOpenState(safeMap[e.path]), safeActs), '-'] : []),
      ...(e.dir ? [prefs.favoriteFolders.some((f) => f.path === e.path) ? { label: tr('files.fav.remove'), onClick: () => removeFavoriteFolder(e.path) } : { label: tr('files.fav.add'), disabled: safes.names(e.path), onClick: () => addFavorite(e.path) }, { label: tr('files.menu.openTab'), onClick: () => newTabAt({ type: 'dir', path: e.path }) }, { label: tr('files.menu.openTerminal'), onClick: () => openTerminal(e.path) }, ...flatpakFolderItem(e.path)] : []),
      ...(!e.dir && (openers.length || hints.length) ? [{ label: tr('files.menu.openWith'), submenu: openWithItems(e, openers) }] : []),
      // pictures: ✨ Alma (Enhance image ×4) and Quick actions (wallpaper, rotate); apps/files/imageactions.js
      ...(() => { const ir = !e.arc && !e.trash ? imageMenuItems(list, { writable: !!wDir, say: setMsg, changed: bump }) : []; return ir.length ? ['-', ...ir] : []; })(),
      ...(() => { const ci = cloudMenuItems(list, cf, { onShare: setSharing, onMsg: setMsg, onUnkept: askFreeUp, onKeptWith: askKeptWith }); return ci.length ? ['-', ...ci] : []; })(),
      // files to an Android app's own share screen (copies made by lord-server; sdk/androidsharepick.jsx); the person's only
      ...(canShareWithAndroid(list, launcherApps) ? [{ label: tr('files.androidShare.menu'), handsDeny: 'never', onClick: () => setDroidShare(paths) }] : []),
      '-',
      { label: tr('files.menu.trash'), hint: '❖⌫', onClick: () => toTrash(paths), disabled: readOnly && !roWhy },
      '-',
      // compress and extract (M9, lord-doc)
      ...(wDir && list.length === 1 && isArchiveFile(e) ? [{ label: tr('docs.extractHere'), onClick: () => extractHere(e, arcReport, tr) }] : []),
      ...(wDir ? [{ label: list.length === 1 ? tr('docs.compressOne', { name: e.name }) : tr('docs.compressMany', { count: list.length }), onClick: () => compress(topmost(paths), here, arcReport, tr) }] : []),
      '-',
      { label: tr('files.menu.getInfo'), hint: '❖I', onClick: () => setInfo(true) },
      { label: tr('files.menu.rename'), hint: '↵', onClick: () => startRename(e), disabled: paths.length > 1 || (!wDir && !roWhy) },
      { label: tr('files.menu.duplicate'), hint: '❖D', onClick: () => duplicate(paths), disabled: !wDir && !roWhy },
      { label: tr('files.menu.quickLook'), hint: '␣', onClick: () => setQuick(true) },
      '-',
      { label: tr('files.menu.copy'), hint: '❖C', onClick: () => copySel(paths) },
      { label: tr('files.menu.cut'), hint: '❖X', onClick: () => cutSel(paths), disabled: readOnly && !roWhy },
      { label: tr('files.menu.copyPath'), onClick: () => clipboard.set(paths.join('\n')) },
      // the split view: the other pane's folder (splitmodel.js transferPlan leaves out an item already there)
      ...(split ? [{ label: tr('files.split.copy'), hint: 'F5', onClick: () => toOther(false, paths), disabled: !transferPlan(split, paths) },
        { label: tr('files.split.move'), hint: 'F6', onClick: () => toOther(true, paths), disabled: !transferPlan(split, paths) || (readOnly && !roWhy) },
        ...(e.dir && list.length === 1 ? [{ label: tr('files.split.openOther'), onClick: () => openInOther(e.path) }] : [])] : []),
      ...(wDir ? [{ label: tr('files.menu.newFolderWith', { count: paths.length }), onClick: () => newFolder(paths, here) }] : []),
      '-',
      ...(paths.some((p) => !safes.names(p)) ? [{ header: tr('files.menu.tags') }, tagSwatches(paths)] : []),      // tags are kept outside a safe
    ].filter((x, i, a) => x !== '-' || (i < a.length - 1 && a[i + 1] !== '-'));
  }
  function bgMenu() {
    const viewItems = VIEWS.map((v, i) => ({ label: tr(`files.view.${v}`), hint: `❖${i + 1}`, checked: tab.view === v, onClick: () => setView(v) }));
    const sortItems = ['name', 'kind', 'date', 'size'].map((k) => ({ label: tr(`files.sort.${k}`), checked: tab.sort.by === k, onClick: () => setSort(k) }));
    const groupItems = ['none', 'kind', 'date', 'size'].map((k) => ({ label: tr(`files.groupBy.${k}`), checked: tab.group === k, onClick: () => patchTab({ group: k }) }));
    if (loc.type === 'network') {
      return [{ label: tr('files.net.search'), onClick: searchLan, disabled: netState.running }, { label: tr('files.menu.connect'), hint: '❖K', onClick: () => setSheet('connect') }, '-',
        { label: tr('files.net.allDevices'), checked: !!prefs.netAllDevices, onClick: () => setPrefs({ netAllDevices: !prefs.netAllDevices }) }, '-',
        { label: tr('files.menu.view'), submenu: viewItems }];
    }
    if (loc.type === 'trash') return [{ label: tr('files.menu.emptyTrash'), danger: true, final: true, onClick: askEmpty, disabled: !entries.length }, '-', { label: tr('files.menu.view'), submenu: viewItems }];
    return [
      // on the empty space: the folder shown (the selection the click cleared doesn't count); the last column's in columns
      ...(wDir || roWhy ? [{ label: tr('files.menu.newFolder'), hint: '❖⇧N', onClick: () => newFolder(null, shownView === 'columns' ? undefined : curDir) }, ...(withSafes && wDir ? [{ label: tr('safes.menu.new'), handsDeny: 'never', onClick: newSafe }] : []), { label: tr('files.menu.paste'), hint: 'Ctrl+V', onClick: doPaste, disabled: !canPaste(clip) }, '-'] : []),
      ...(loc.type === 'dir' ? [{ label: tr('files.menu.refresh'), hint: '❖R', onClick: refresh, disabled: !!asked }] : []),
      { label: tr('files.menu.view'), submenu: viewItems },
      { label: tr('files.menu.sortBy'), submenu: sortItems },
      { label: tr('files.menu.groupBy'), submenu: groupItems },
      '-',
      { label: tr('files.menu.showHidden'), hint: '❖⇧.', checked: hidden, onClick: () => setHidden((h) => !h) },
      ...(curDir ? [{ label: tr('files.menu.getInfo'), onClick: () => { setSelected(new Set()); setInfo(true); } }, { label: tr('files.menu.openTerminal'), onClick: () => openTerminal() }, ...flatpakFolderItem(curDir)] : []),
    ];
  }
  const onContext = (e, ev) => {
    if (!selected.has(e.path)) setSelected(new Set([e.path]));
    const p = local(ev);
    setMenu({ x: p.x, y: p.y, items: itemMenu(e) });
  };
  // a server in Locations: stays there, dim, when it isn't connected; a click connects again
  const pinMenu = (ev, v) => {
    ev.stopPropagation?.();
    const address = originOf(v.path, v.fs, v.name);
    if (!address) return;
    const pinned = prefs.pins.some((p) => p.path === v.path);
    const at = local(ev);
    setMenu({ x: at.x, y: at.y, items: [{ label: tr(pinned ? 'files.pin.remove' : 'files.pin.add'), onClick: () => togglePin({ address, path: v.path, name: v.name }) }] });
  };
  const reconnect = (p) => { const r = connectTo(p.address); if (r?.error) setMsg(r.error); };
  // a connected place on the Network page: open it, and what its sidebar entry offers
  function placeMenu(p, e) {
    if (p.kind === 'pin') return [{ label: tr('files.net.connect'), onClick: () => open(e) }, '-', { label: tr('files.pin.remove'), onClick: () => togglePin(p.pin) }];
    const items = [{ label: tr('files.menu.open'), onClick: () => open(e) }, { label: tr('files.menu.openTab'), onClick: () => newTabAt(dirLoc(p.path)) }];
    if (p.kind === 'cloud') return [...items, '-', { label: tr('cloud.settingsMenu'), onClick: () => wm.open('settings', { args: { section: 'cloud', page: p.id, nonce: Date.now() } }) }];
    const rel = volumeRelease(diskList, p.path, p.fs);
    const address = originOf(p.path, p.fs, p.name);
    const pinned = prefs.pins.some((x) => x.path === p.path);
    return [...items, '-',
      ...(address ? [{ label: tr(pinned ? 'files.pin.remove' : 'files.pin.add'), onClick: () => togglePin({ address, path: p.path, name: p.name }) }] : []),
      ...(rel ? [{ label: tr('files.net.disconnect'), onClick: () => release(rel, p.path) }] : [])];
  }
  const onBgContext = (ev) => { setSelected(new Set()); const p = local(ev); setMenu({ x: p.x, y: p.y, items: bgMenu() }); };

  // ---- keyboard ----
  // the cards per line: the grid's own width as laid out (a scroll bar's room changes it), else the window's
  const gridNode = useRef(null);
  const cols = () => {
    const w = gridNode.current ? lord.getLayout(gridNode.current.id)[2] : 0;
    return iconColumns(w > 0 ? w + 24 : paneWidth(root.current ? lord.getLayout(root.current.id)[2] - sideInW : 600), zoom);
  };
  // Select All: the column the selection is in (not the first one, GitHub #170), every row the list shows (an unfolded
  // folder's items too), else the folder's items
  const selectAll = () => setSelected(new Set((colItems ? columnAll(colItems, anchor.current, selected) : listItems || flat).map((x) => x.path)));
  // The keys: step is what selmodel.js stepIndex takes; from: the item to start at (else the lead's). In the column view
  // they stay in the column they are in, and what they land on is picked there, as a click does (without a step in Back).
  const columnTimer = useRef(0);
  useEffect(() => () => clearTimeout(columnTimer.current), []);
  const goTo = (rows, at, to, extend) => {
    const s = selectTo(rows, at, ends(), to, extend);
    if (!s) return;
    select(s);
    setFollow({ path: s.lead, index: to, move: ++followed.current, dir: colItems ? fs.parent(s.lead) : null });
    if (!colItems) return;
    clearTimeout(columnTimer.current);
    const level = tab.chain.findIndex((p) => fs.parent(p) === fs.parent(s.lead));
    const chain = tab.chain.slice(0, level < 0 ? tab.chain.length : level);
    patchTab({ chain });
    // the folder landed on opens beside once the key rests on it: a held arrow doesn't list every folder on its way
    columnTimer.current = setTimeout(() => patchTab((x) => (x.chain === chain ? { chain: [...chain, s.lead] } : {})), 150);
  };
  const keyRows = () => { const rows = colItems ? columnRows(colItems, shownAt, ends(), tab.chain) : shownItems; return [rows, colItems ? indexRows(rows) : shownAt]; };
  const moveSel = (step, ev, from, times = 1) => {
    const [rows, at] = keyRows();
    let i = from !== undefined ? at.get(from) ?? -1 : endsOf(at, ends()).lead;
    for (let k = 0; k < times; k++) i = stepIndex(i, rows.length, step);
    goTo(rows, at, i, !!ev?.shift);
  };
  // an arrow, `times` at once when it is held down (selmodel.js heldSteps)
  const arrow = (key, shift, times = 1) => {
    const ev = { shift };
    if (quick) { moveSel(key === 'ArrowRight' || key === 'ArrowDown' ? 1 : -1, null, first?.path, times); return; }
    const line = (d) => (tab.view === 'icons' ? { rows: d, cols: cols(), groups: groups.map((g) => g.items.length) } : d);
    // (a folder with a disclosure in the list: not the Trash's, an app or an archive's)
    const folds = (e) => !!e && e.dir && !e.trash && !e.app && !e.arc;
    if (key === 'ArrowRight') { if (tab.view === 'list') { if (folds(first)) setExpanded((x) => new Set([...x, first.path])); } else moveSel(1, ev, undefined, times); return; }
    if (key === 'ArrowLeft') { if (tab.view === 'list') { if (first?.dir) setExpanded((x) => { const n = new Set(x); n.delete(first.path); return n; }); } else moveSel(-1, ev, undefined, times); return; }
    moveSel(line(key === 'ArrowDown' ? 1 : -1), ev, undefined, times);
  };
  // a rename, a menu, a sheet or a question has the keyboard: the view takes none, and nothing a held arrow had pending
  // moves the selection under it
  const keysOff = !!(renaming || confirm || menu || sheet || connAsk || remoteAsk || sharing || offlineAsk || droidShare);
  const arrowNow = useRef(null);
  arrowNow.current = keysOff ? null : arrow;
  // (a click in between moved the lead: what the key had pending was for the item before it)
  const held = useMemo(() => heldSteps((p) => { if (lead.current === p.lead) arrowNow.current?.(p.key, p.shift, p.n); }, (fn) => (typeof requestAnimationFrame === 'function' ? requestAnimationFrame(fn) : setTimeout(fn, 16))), []);
  useEffect(() => () => held.drop(), []);
  const goDir = (label) => { const d = dirs.find((x) => x.label === label); if (d) navigate({ type: 'dir', path: d.path }); };
  const GO_KEYS = { h: () => navigate(homeLoc()), d: () => goDir('desktop'), o: () => goDir('documents'), c: () => navigate(computerLoc()), a: () => navigate({ type: 'apps' }),
    f: () => navigate({ type: 'recent' }), k: () => { if (lan.available()) navigate({ type: 'network' }); }, g: () => setSheet('goto') };
  useKeyboard((e) => {
    cancelSlow();                 // a key while a slow click waits: no rename by itself (Enter still renames)
    if (keysOff) return;
    const mod = e.meta || e.ctrl;
    const b = (e.base || e.char || '').toLowerCase();
    const space = e.char === ' ' || e.key === ' ' || b === ' ';
    const isArrow = ['ArrowRight', 'ArrowLeft', 'ArrowDown', 'ArrowUp'].includes(e.key);
    if (isArrow && e.repeat && !mod && !e.alt) { held.add(e.key, !!e.shift, lead.current); return; }
    held.drop();
    if (quick) {
      if (e.key === 'Escape' || space) { setQuick(false); return; }
      if (isArrow) arrow(e.key, false);
      return;
    }
    if (e.meta && e.ctrl) return;                 // ❖⌃K and the like belong to the shell
    // the split view (splitmodel.js splitKey): F3 splits, Tab goes to the other pane (unless the keyboard is moving
    // through the controls, its ring showing), F5 copies and F6 moves the selection there
    const sk = splitKey(e, { split: !!split, ringed: !!keyFocused() });
    if (sk === 'toggle') { toggleSplit(); return; }
    if (sk === 'switch') { e.preventDefault?.(); activatePane(); return; }
    if (sk === 'copy' || sk === 'move') { toOther(sk === 'move'); return; }
    if ((e.key === 'F5' && !mod && !e.alt && !e.shift) || (mod && !e.shift && !e.alt && b === 'r')) { refresh(); return; }   // (F5 in the split view copies)
    if (mod && e.shift && GO_KEYS[b]) { GO_KEYS[b](); return; }
    if (mod && e.alt && b === 'l') { goDir('downloads'); return; }
    if (mod && !e.shift && b === 'k') { setSheet('connect'); return; }
    if (mod && !e.shift && b === ',') { setSheet('settings'); return; }
    if (mod && e.key === 'Tab') { setActive((a) => (a + (e.shift ? tabs.length - 1 : 1)) % tabs.length); return; }
    if (mod && e.shift && b === 'n') { newFolder(null); return; }
    if (mod && b === 'n') { wm.open('files', { new: true }); return; }
    if (mod && b === 't') { newTabAt(); return; }
    if (mod && b === 'w') { closeTab(active); return; }
    if (mod && e.shift && (b === '.' || b === '>' || b === ':')) { setHidden((h) => !h); return; }
    if (mod && ['1', '2', '3', '4'].includes(b)) { setView(VIEWS[Number(b) - 1]); return; }
    // Ctrl and + (= on most layouts, without Shift), -, 0: the zoom of the icon and list views
    if (mod && (b === '+' || b === '=' || e.char === '+' || e.key === '+')) { zoomStep(1); return; }
    if (mod && (b === '-' || b === '_' || e.key === '-')) { zoomStep(-1); return; }
    if (mod && b === '0') { setZoom(0); return; }
    if (mod && b === 'i') { setInfo((v) => !v); return; }
    if (mod && b === 'd') { duplicate(); return; }
    if (mod && b === 'c') { copySel(selPaths); return; }
    if (mod && b === 'x') { cutSel(); return; }
    if (e.ctrl && b === 'v') { doPaste(); return; }
    if (e.ctrl && !e.alt && b === 'z') { undoRun(e.shift ? 'redo' : 'undo'); return; }
    if (mod && b === 'a') { selectAll(); return; }
    // [ and ] need a modifier on many layouts: the character itself counts, and ⌥← and ⌥→ work on all of them
    if ((mod && (b === '[' || e.key === '[')) || (e.alt && e.key === 'ArrowLeft')) { goBack(); return; }
    if ((mod && (b === ']' || e.key === ']')) || (e.alt && e.key === 'ArrowRight')) { goForward(); return; }
    if (mod && e.key === 'ArrowUp') { goUp(); return; }
    if (mod && e.key === 'ArrowDown') { openSel(); return; }
    if (mod && (e.key === 'Backspace' || e.key === 'Delete')) { toTrash(); return; }
    if (e.key === 'Delete') { toTrash(); return; }
    if (e.key === 'Enter') { if (first?.netHost || first?.netWay || first?.netPlace) open(first); else startRename(); return; }
    // F2 renames too (as on Windows and most Linux file managers); Enter stays the main key
    if (e.key === 'F2' && !mod && !e.alt && !e.shift) { if (!first?.netHost && !first?.netWay && !first?.netPlace) startRename(); return; }
    if (e.key === 'Escape') { setSelected(new Set()); setInfo(false); return; }
    if (space) { if (sel.length && !first?.netHost && !first?.netWay && !first?.netPlace) setQuick(true); return; }
    if (isArrow) { arrow(e.key, !!e.shift); return; }
    if (e.key === 'Home') { moveSel('home', e); return; }
    if (e.key === 'End') { moveSel('end', e); return; }
    // typing the start of a name selects it
    if (e.char && !mod && e.char.trim()) {
      const now = Date.now();
      const txt = (now - typed.current.at < 900 ? typed.current.text : '') + e.char.toLowerCase();
      typed.current = { text: txt, at: now };
      const [rows, at] = keyRows();
      const hit = typedIndex(rows, txt);
      if (hit >= 0) goTo(rows, at, hit, false);
    }
  });

  // ---- app menus (the theme's menu bar) ----
  useEffect(() => {
    wm.setMenus(wid, localKeys([
      { label: tr('files.menu.file'), items: [
        { label: tr('files.menu.newWindow'), hint: '❖N', onClick: () => wm.open('files', { new: true }) },
        { label: tr('files.menu.newTab'), hint: '❖T', onClick: () => newTabAt() },
        { label: tr('files.menu.newFolder'), hint: '❖⇧N', onClick: () => newFolder(null), disabled: !wDir && !roWhy },
        ...(withSafes ? [{ label: tr('safes.menu.new'), handsDeny: 'never', onClick: newSafe }] : []), '-',
        { label: tr('files.menu.open'), hint: '❖↓', onClick: () => openSel(), disabled: !sel.length },
        { label: tr('files.menu.getInfo'), hint: '❖I', onClick: () => setInfo(true) },
        { label: tr('files.menu.rename'), hint: '↵', onClick: () => startRename(), disabled: sel.length !== 1 || (!wDir && !roWhy) },
        { label: tr('files.menu.duplicate'), hint: '❖D', onClick: () => duplicate(), disabled: !sel.length || (!wDir && !roWhy) },
        { label: tr('files.menu.trash'), hint: '❖⌫', onClick: () => toTrash(), disabled: !sel.length || (readOnly && !roWhy) }, '-',
        { label: tr('files.menu.closeTab'), hint: '❖W', onClick: () => closeTab(active) },
      ] },
      { label: tr('files.menu.edit'), items: [
        { label: undoLabel('undo'), hint: 'Ctrl+Z', onClick: () => undoRun('undo'), disabled: !undo.next('undo') },
        { label: undoLabel('redo'), hint: 'Ctrl+⇧Z', onClick: () => undoRun('redo'), disabled: !undo.next('redo') }, '-',
        { label: tr('files.menu.copy'), hint: '❖C', onClick: () => copySel(selPaths), disabled: !sel.length },
        { label: tr('files.menu.cut'), hint: '❖X', onClick: () => cutSel(), disabled: !sel.length || (readOnly && !roWhy) },
        { label: tr('files.menu.paste'), hint: 'Ctrl+V', onClick: doPaste, disabled: !canPaste(clip) || (!wDir && !roWhy) },
        { label: tr('files.menu.selectAll'), hint: '❖A', onClick: () => selectAll() },
        ...(split ? ['-',
          { label: tr('files.split.copy'), hint: 'F5', onClick: () => toOther(false), disabled: !sel.length || !otherTarget },
          { label: tr('files.split.move'), hint: 'F6', onClick: () => toOther(true), disabled: !sel.length || !otherTarget || (readOnly && !roWhy) }] : []),
      ] },
      { label: tr('files.menu.view'), items: [
        ...VIEWS.map((v, i) => ({ label: tr(`files.view.${v}`), hint: `❖${i + 1}`, checked: tab.view === v, onClick: () => setView(v) })), '-',
        { label: tr('files.menu.refresh'), hint: '❖R', onClick: refresh, disabled: !canRefresh || !!asked }, '-',
        { label: tr('files.zoom.in'), hint: 'Ctrl++', onClick: () => zoomStep(1), disabled: !zoomable || zoom >= ZOOM_MAX },
        { label: tr('files.zoom.out'), hint: 'Ctrl+-', onClick: () => zoomStep(-1), disabled: !zoomable || zoom <= ZOOM_MIN },
        { label: tr('files.zoom.reset'), hint: 'Ctrl+0', onClick: () => setZoom(0), disabled: !zoomable || zoom === 0 }, '-',
        { label: tr('files.menu.showHidden'), hint: '❖⇧.', checked: hidden, onClick: () => setHidden((h) => !h) },
        { label: tr('files.menu.showSidebar'), checked: sideOn, onClick: () => setSidebarShown(!sideOn) }, '-',
        { label: tr('files.split.toggle'), hint: 'F3', checked: !!split, onClick: toggleSplit },
        { label: tr('files.split.switch'), hint: 'Tab', onClick: () => activatePane(), disabled: !split },
      ] },
      { label: tr('files.menu.go'), items: [
        { label: tr('files.menu.back'), hint: '⌥←', onClick: goBack, disabled: !tab.back.length },
        { label: tr('files.menu.forward'), hint: '⌥→', onClick: goForward, disabled: !tab.fwd.length },
        { label: tr('files.menu.up'), hint: '❖↑', onClick: goUp, disabled: !curDir || curDir === fs.home() }, '-',
        { label: tr('files.place.recent'), hint: '❖⇧F', onClick: () => navigate({ type: 'recent' }) },
        ...dirs.filter((d) => ['documents', 'desktop', 'downloads'].includes(d.label)).map((d) => ({ label: tr(`files.place.${d.label}`), hint: { documents: '❖⇧O', desktop: '❖⇧D', downloads: '❖⌥L' }[d.label], onClick: () => navigate({ type: 'dir', path: d.path }) })),
        { label: tr('files.place.home'), hint: '❖⇧H', onClick: () => navigate(homeLoc()) },
        { label: computerName(), hint: '❖⇧C', onClick: () => navigate(computerLoc()) },
        ...(lan.available() ? [{ label: tr('files.place.network'), hint: '❖⇧K', onClick: () => navigate({ type: 'network' }) }] : []),
        { label: tr('files.place.apps'), hint: '❖⇧A', onClick: () => navigate({ type: 'apps' }) },
        { label: tr('files.place.trash'), onClick: () => navigate({ type: 'trash' }) }, '-',
        { label: tr('files.menu.recentFolders'), disabled: !prefs.recentFolders.length, submenu: prefs.recentFolders.map((p) => ({ label: fs.basename(p) || '/', onClick: () => navigate({ type: 'dir', path: p }) })) }, '-',
        { label: tr('files.menu.goToFolder'), hint: '❖⇧G', onClick: () => setSheet('goto') },
        ...(lan.available() ? [{ label: tr('files.menu.connect'), hint: '❖K', onClick: () => setSheet('connect') }] : []),
      ] },
      { label: tr('files.settings.title'), items: [{ label: tr('files.settings.open'), hint: '❖,', onClick: () => setSheet('settings') }] },
    ]));
  }, [tab.view, tab.back.length, tab.fwd.length, tab.loc, tab.chain, flat, colItems, listItems, hidden, selected, sel.length, clip, curDir, readOnly, roWhy, active, tabs.length, prefs.recentFolders.length, zoom, zoomable, split, undoTick, sideOn, safeMap]);

  // ---- view ----
  const columns = columnsOf(prefs);
  // the column view's widths, per folder (GitHub #99)
  const onColWidth = (dir, w) => !safes.holds(dir) && setPrefs({ colWidths: colWidthsWith(filesPrefs().colWidths, dir, w) });
  const onHeaderMenu = (ev) => {
    const p = local(ev);
    setMenu({ x: p.x, y: p.y, items: ALL_COLUMNS.map((k) => ({ label: tr(`files.col.${k}`), checked: columns.shown.includes(k), onClick: () => setPrefs({ columns: toggleColumn(columnsOf(filesPrefs()), k) }) })) });
  };
  const content = (rootWidthRef.current || 960) - sideInW;
  // split: each pane gets half the files' area, or all its width when the panes go one above the other (a narrow window)
  const paneWidth = (w) => (split && !splitStacked(w) ? Math.floor(w / 2) : w);
  const paneW = paneWidth(content);
  const stacked = !!split && splitStacked(content);
  const toggleExpanded = (p) => setExpanded((x) => { const n = new Set(x); if (n.has(p)) n.delete(p); else n.add(p); return n; });
  const cut = new Set(clip?.mode === 'cut' ? clip.paths : []);
  // a cloud account waiting for a new sign-in is not tried again by itself: its folder says so instead of "empty", with
  // the way to Sign In Again in Settings and, for a provider with a known problem in rclone, why and rclone's issue
  const waitAcc = curAcc && loc.type === 'dir' && curAcc.state === 'signin' ? curAcc : null;
  // whose computer it is: the share by its own name, a Cloud account's folder by the account's
  const reachVol = reach ? volumes.find((v) => loc.path === v.path || loc.path.startsWith(`${v.path}/`)) : null;
  const reachName = !reach ? '' : reachVol ? placeTitle({ type: 'dir', path: reachVol.path }) : listAcc ? listAcc.name : title;
  const reachText = !reach || waitAcc ? null : tr(reach === 'gone' ? 'files.reach.gone' : 'files.reach.trying', { name: reachName });
  const reachPage = reachText && (reach === 'gone' || !entries.length) ? (
    <EmptyState title={reachText} hint={reach === 'gone' ? tr(stopped === loc.path ? 'files.reach.hintStopped' : 'files.reach.hint') : null}
      action={reach === 'gone' ? <Button primary label={tr('files.reach.again')} onClick={tryAgain} /> : <Button label={tr('files.cancel')} onClick={stopTrying} />} />
  ) : null;
  const known = waitAcc ? cloudModel.knownIssue(waitAcc.kind) : null;
  // #407: each tab's list opens where it was left (scrollmemo.js), a new place at the top
  const placeK = placeKey(loc);
  const viewCtx = {
    scrollAt: scrollFor(scrollMemo.current, tab.id, placeK),
    onScrollAt: (y) => noteScroll(scrollMemo.current, tab.id, placeK, y),
    // a new place opens at the top; the split view's side is in it, so a swap of two panes at one place still takes each
    // pane's own offset (the views move with their side, scrollmemo.js swapScroll)
    scrollKey: `${tab.id}|${loc.type}|${loc.path || ''}|${loc.inner || ''}|${loc.color || ''}|${loc.root || ''}|${loc.query || ''}|${split ? split.side : ''}`,
    reveal: revealed, follow, gridNode,
    selected, lead: lead.current, cut, renaming, dnd, hidden, expanded, showFolder: loc.type === 'search' || loc.type === 'recent' || loc.type === 'tag',
    emptyText: waitAcc ? tr('cloud.files.signin', { name: waitAcc.name }) : reachText || (error === 'archive-invalid' ? tr('docs.err.invalid') : error) || (entries.loading ? (loc.type === 'search' ? tr('files.searching') : waitShown ? tr('files.loading') : ' ') : null) || (loc.type === 'archive' && archiveState(loc.path)?.state === 'loading' ? tr('docs.loading') : null) || (loc.type === 'network' && netState.running ? lanStatus(netState, 0) : null) || (loc.type === 'trash' ? tr('files.trashEmpty') : loc.type === 'search' ? tr('files.noResults') : tr('files.empty')),
    emptyHint: known ? tr(known.key) : null,
    emptyAction: waitAcc ? (
      <View style={{ flexDirection: 'row', gap: 8, flexWrap: 'wrap', justifyContent: 'center' }}>
        <Button primary label={tr('cloud.files.signinOpen')} onClick={() => wm.open('settings', { args: { section: 'cloud', page: waitAcc.id, nonce: Date.now() } })} />
        {known ? <Button label={tr('cloud.known.open')} onClick={() => openUrl(known.url)} /> : null}
      </View>
    ) : null,
    onItemDown, onOpen: (e) => { cancelSlow(); open(e); }, onContext, statOf, zoom, onZoomWheel,
    onMarquee: (next) => { setSelected(next); if (next.size) anchor.current = lead.current = [...next][next.size - 1]; },     // the rubber band (views.jsx, #233)
    cloud: { on: !!curAcc && loc.type === 'dir', status: cf.status }, cloudOnly: cf.cloudOnly,
    kidsOf: (e) => (e.netHost ? netKids(e) : null), sortOpts, columns, contentW: paneW,
    onColumns: (c) => setPrefs({ columns: c }), onHeaderMenu,
    shownName: (e) => shownFileName(e, prefs.showExtensions),     // never the raw name: bidi controls reorder it (names.js)
    onRenameChange: (v) => setRenaming((r) => (r ? { ...r, value: v } : r)), onRenameCommit: commitRename, onRenameCancel: () => setRenaming(null),
    onToggleExpand: (p) => {
      // a computer that shows its folders only after signing in: the chevron asks first
      const e = p.startsWith('net:') ? byPath.get(p) : null;
      if (e?.netHost?.smb && !e.netHost.shares.length && !expanded.has(p)) { openWay(e.ways[0], e.netHost); return; }
      toggleExpanded(p);
    },
    listOf: (dir) => listOf(dir),
    entriesOf: (dir) => entriesOf(dir),
    isDir: (p) => { const e = byPath.get(p); if (e) return e.dir; try { return lord.fs.stat(p).dir; } catch (err) { return false; } },
    entryAt: (p) => byPath.get(p) || (() => { try { const s = lord.fs.stat(p); return { name: s.name, path: s.path, dir: s.dir, size: s.size, disk: s.disk, mtime: s.mtime }; } catch (err) { return null; } })(),
  };
  // columns only in folders; elsewhere, the list
  const view = shownView;
  // not in a cloud account: its status bar tells its own space, and statfs there waits for the provider (rclone asks it)
  const freeSpace = useMemo(() => {
    if (curRemote) return remoteInfo && remoteInfo.path === curDir ? remoteInfo.free || null : null;
    try { return curDir && !curAcc && !curDir.includes('/.local/share/lordos/remote/') ? fs.free(curDir) : null; } catch (e) { return null; }
  }, [curDir, version, !!curAcc, curRemote, remoteInfo, freeTick]);
  freeLook.current = freeSpace && !curRemote ? { dir: curDir, text: formatBytes(freeSpace.free) } : null;
  const quickEntry = quick ? (first || flat[0]) : null;
  const infoEntry = info ? (first || (curDir ? { name: fs.basename(curDir), path: curDir, dir: true, size: 0 } : null)) : null;
  const job = jobs[0];
  const bar = jobBarOf(job, tr);          // its texts and how far it is (sdk/jobbar.js)
  const crumbs = (() => {
    if (loc.type !== 'dir') return [{ label: title, loc }];
    return pathCrumbs(loc.path, fs.home()).map((c) => ({ label: c.home ? tr('files.place.home') : shareRootTitle(c.path, volumes) || c.label, loc: { type: 'dir', path: c.path } }));
  })();
  const sideSel = (l) => sameLoc(l, baseLoc) && !debounced;
  const dirLoc = (p) => ({ type: 'dir', path: p });

  // toolbar menus open under their button, aligned to its trailing edge
  const menuUnder = (ref, items) => {
    if (!ref.current || !root.current) return;
    const [bx, by, bw, bh] = lord.getLayout(ref.current.id);
    const [rx, ry] = lord.getLayout(root.current.id);
    const rtl = direction() === 'rtl';
    setMenu({ x: rtl ? bx - rx : bx - rx + bw - 220, y: by - ry + bh + 4, items });
  };
  const visibleSort = () => ALL_COLUMNS.filter((k) => columns.shown.includes(k));
  const sortLabel = (k) => tr(['name', 'kind', 'date', 'size'].includes(k) ? `files.sort.${k}` : `files.col.${k}`);
  const groupSortItems = () => [
    { header: tr('files.menu.groupBy') }, ...['none', 'kind', 'date', 'size'].map((k) => ({ label: tr(`files.groupBy.${k}`), checked: tab.group === k, onClick: () => patchTab({ group: k }) })), '-',
    { header: tr('files.menu.sortBy') }, ...['name', ...visibleSort()].map((k) => ({ label: sortLabel(k), checked: tab.sort.by === k, onClick: () => setSort(k) })),
    { label: tab.sort.desc ? tr('files.sort.desc') : tr('files.sort.asc'), onClick: () => { const sort = { ...tab.sort, desc: !tab.sort.desc }; patchTab({ sort }); keepView(tab.view, sort); } },
  ];
  const viewMenuItems = () => VIEWS.map((v, i) => ({ label: tr(`files.view.${v}`), hint: `❖${i + 1}`, checked: tab.view === v, onClick: () => setView(v) }));
  const tagItems = () => (sel.length && selPaths.some((p) => !safes.names(p)) ? [{ header: tr('files.menu.tags') }, tagSwatches(selPaths)] : [{ header: tr('files.menu.tags') }, { label: tr('files.noSelection'), disabled: true }]);
  const actionItems = () => (sel.length && first ? itemMenu(first) : bgMenu());
  // narrow windows: one view button with a menu, tags inside "⋯", a shorter search field
  const width = useWidth(root, 960);
  rootWidthRef.current = width;
  const narrow = content < 600;
  const tight = content < 520;
  const viewBtn = useRef(null), sortBtn = useRef(null), tagBtn = useRef(null), moreBtn = useRef(null);
  const side = (id) => !prefs.hiddenSide.includes(id);
  // Favorites (#303): the built-ins and the person's folders in the person's order; a built-in comes out with a right
  // click (Settings → Sidebar brings it back), any of them moves by dragging it
  const favBuiltins = FAV_BUILTIN.filter((id) => id === 'recent' || id === 'home' || id === 'apps' || dirs.some((d) => d.label === id));
  const favOrder = favoritesOrder(prefs.sideOrder, favBuiltins, prefs.favoriteFolders.map((f) => f.path));
  favOrderRef.current = favOrder;
  const sideClick = (fn) => () => { if (Date.now() - sideDragEnd.current < 300) return; fn(); };
  const sidePress = (key) => (ev) => { if (ev.button === undefined || ev.button === 0) press.current = { reorder: key, paths: [], x: ev.x, y: ev.y }; };
  const sideMenu = (ev, items) => { ev.stopPropagation?.(); const at = local(ev); setMenu({ x: at.x, y: at.y, items }); };
  const builtinMenu = (id, l) => (ev) => sideMenu(ev, [
    ...(l ? [{ label: tr('files.menu.openTab'), onClick: () => newTabAt(l) }, '-'] : []),
    { label: tr('files.side.remove'), onClick: () => hideSideItem(id) },
  ]);
  const favRow = (key) => {
    const fp = favPath(key);
    if (fp) {
      const f = prefs.favoriteFolders.find((x) => x.path === fp);
      if (!f) return null;
      return (
        <DropSideItem key={key} sideKey={key} dnd={dnd} t={t} dim={offline(f)} label={shareTitle(f.name)} icon={<PlaceIcon kind={folderKindAt(f.path) || 'folder'} color={offline(f) ? t.textDim : t.accent} />}
          selected={sideSel(dirLoc(f.path))} onClick={sideClick(() => openFavorite(f))} onPress={sidePress(key)} drop={offline(f) ? undefined : { dropPath: f.path }}
          onContext={(ev) => sideMenu(ev, [...(offline(f) ? [] : [{ label: tr('files.menu.openTab'), onClick: () => newTabAt(dirLoc(f.path)) }, '-']), { label: tr('files.fav.remove'), onClick: () => removeFavoriteFolder(f.path) }])} />
      );
    }
    const d = dirs.find((x) => x.label === key);
    const l = key === 'recent' ? { type: 'recent' } : key === 'apps' ? { type: 'apps' } : key === 'home' ? homeLoc() : d ? dirLoc(d.path) : null;
    if (!l) return null;
    const dropAt = key === 'home' ? fs.home() : d ? d.path : null;
    return (
      <DropSideItem key={key} sideKey={key} dnd={dnd} t={t} label={tr(`files.place.${key}`)} icon={<PlaceIcon kind={key} color={t.accent} />}
        selected={sideSel(l)} onClick={sideClick(() => navigate(l))} onPress={sidePress(key)} drop={dropAt ? { dropPath: dropAt } : undefined}
        onContext={builtinMenu(key, l.type === 'dir' ? l : null)} />
    );
  };
  // the Trash's quick menu (#303, sdk/trashmenumodel.js): counted on the workers, the menu fills in when it knows
  const trashMenuAt = (ev) => {
    const make = (info, full) => trashMenuItems({
      t: tr, full, info, formatBytes,
      open: () => navigate({ type: 'trash' }), openNew: () => newTabAt({ type: 'trash' }),
      empty: askEmpty, restoreAll: askRestoreAll, settings: () => setSheet('settings:advanced'),
    });
    sideMenu(ev, make(null, false));
    const shown = Date.now();
    setMenu((m) => (m ? { ...m, trashAt: shown } : m));
    Promise.all([countTrash(), fs.trashFull().catch(() => false)]).then(([info, full]) => {
      setMenu((m) => (m && m.trashAt === shown ? { ...m, items: make(info, !!full || info.count > 0) } : m));
    }, () => {});
  };
  // #411 point 2: a section with nothing in it has no title either (rows that render nothing don't count)
  const favRows = visibleFavorites(favOrder, prefs.hiddenSide).map(favRow).filter(Boolean);
  const locRows = [
    side('computer') && <SideItem key="computer" t={t} label={computerName()} icon={<DriveGlyph color={t.accent} />} selected={sideSel(computerLoc())} onClick={() => navigate(computerLoc())} />,
    lan.available() && side('network') && <SideItem key="network" t={t} label={tr('files.place.network')} icon={<NetGlyph color={t.accent} />} selected={sideSel({ type: 'network' })} onClick={() => navigate({ type: 'network' })} />,
    ...(side('volumes') ? volumes.filter((v) => !cloudModel.isCloudVolume(v, fs.home()) && !openMounts.includes(v.path)).map((v) => {
      const rel = volumeRelease(diskList, v.path, v.fs);
      return (
        <DropSideItem key={v.path} dnd={dnd} t={t} label={isShareFs(v.fs) ? shareTitle(v.name) : v.name} icon={<DriveGlyph color={t.accent} />} selected={sideSel(dirLoc(v.path))} onClick={() => navigate(dirLoc(v.path))}
          drop={{ dropPath: v.path }} trail={rel ? { glyph: '⏏', onClick: () => release(rel, v.path) } : null}
          onContext={isShareFs(v.fs) ? (ev) => pinMenu(ev, v) : undefined}
          onPress={(ev) => { press.current = { paths: [v.path], x: ev.x, y: ev.y, favOnly: true }; }} />
      );
    }) : []),
    ...(side('volumes') ? prefs.pins.filter((p) => !volumes.some((v) => v.path === p.path)).map((p) => (
      <SideItem key={p.path} t={t} dim label={shareTitle(p.name)} icon={<DriveGlyph color={t.textDim} />} onClick={() => reconnect(p)}
        onContext={(ev) => { ev.stopPropagation?.(); const at = local(ev); setMenu({ x: at.x, y: at.y, items: [{ label: tr('files.pin.remove'), onClick: () => togglePin(p) }] }); }} />
    )) : []),
    ...(side('volumes') ? unmountedDisks(diskList).map((p) => (
      <SideItem key={p.name} t={t} dim label={p.label || tr('files.disk.unnamed', { size: formatBytes(p.size) })} icon={<DriveGlyph color={t.textDim} />}
        onClick={() => mount(p)} />
    )) : []),
    // the safes opened from this computer: an open one is a disk with an open lock and ⏏, a closed one asks. A closed row is
    // the person's alone, as what it opens is (docs/HANDS.md)
    ...(side('volumes') ? safeRows.map((r) => {
      const working = safeModel.isWorking(safeMap[r.path]);
      const lock = working ? <Spinner size={11} color={t.textDim} /> : <LockGlyph color={t.textDim} size={11} open={r.open} />;
      const label = r.where ? `${r.name} (${r.where})` : r.name;
      const menu = (ev) => sideMenu(ev, [
        { label: tr('files.menu.open'), onClick: () => openSafe(r.path), handsDeny: r.open ? undefined : 'never' },
        ...(r.open ? [{ label: tr('files.menu.openTab'), onClick: () => newTabAt(dirLoc(r.mount)) }] : []), '-',
        ...safeMenu(r.path, r.open, safeActs), '-',
        { label: tr('safes.menu.show'), onClick: () => { navigate(dirLoc(fs.parent(r.path) || '/')); setSelected(new Set([r.path])); } },
        ...(r.open ? [] : [{ label: tr('files.side.remove'), onClick: () => forgetSafe(r.path) }]),
        ...(safesKnown.length > 1 && safesKnown.some((p) => !safeModel.isOpenState(safeMap[p])) ? [{ label: tr('safes.menu.forgetAll'), onClick: forgetSafes }] : []),
      ]);
      return (
        <DenyView key={r.path} handsDeny={r.open ? undefined : 'never'}>
          {r.open ? <DropSideItem dnd={dnd} t={t} label={label} icon={<SafeGlyph color={t.accent} />} accessory={lock} selected={sideSel(dirLoc(r.mount))} onClick={() => openSafe(r.path)}
            drop={{ dropPath: r.mount }} trail={working ? null : { glyph: '⏏', onClick: () => closeSafe(r.path), handsDeny: 'never', label: tr('safes.menu.close') }} onContext={menu} />
            : <SideItem t={t} dim label={label} icon={<SafeGlyph color={t.textDim} />} accessory={lock} onClick={() => openSafe(r.path)} onContext={menu} />}
          {r.open ? <SafeSideMeter path={r.path} /> : null}
        </DenyView>
      );
    }) : []),
    // the Trash stays the last of Locations, where people look for it (#303); right click: its quick menu
    side('trash') && <DropSideItem key="trash" dnd={dnd} t={t} label={tr('files.place.trash')} icon={<TrashGlyph color={t.accent} />} selected={sideSel({ type: 'trash' })} onClick={() => navigate({ type: 'trash' })}
      drop={{ dropTrash: true }} onContext={trashMenuAt} />,
  ].filter(Boolean);
  const tagRows = side('tags') ? Object.entries(TAG_COLORS).filter(([color]) => !prefs.hiddenTags.includes(color)) : [];
  const sections = shownSections({ favorites: favRows.length, locations: locRows.length, tags: tagRows.length });
  const sideScroll = (
    <ScrollView style={{ flex: 1 }}>
      <View style={{ paddingHorizontal: 10, paddingBottom: 12 }}>
        {sections.includes('favorites') ? <SideTitle t={t} first>{tr('files.favorites')}</SideTitle> : null}
        {favRows}
        {/* with no Favorites shown, the title comes back with the drop slot while a folder is dragged */}
        <FavDropSlot dnd={dnd} t={t} label={tr('files.fav.add')} icon={<PlaceGlyph ch="+" t={t} />} title={sections.includes('favorites') ? null : tr('files.favorites')} />
        {sections.includes('locations') ? <SideTitle t={t} first={!sections.includes('favorites')}>{tr('files.locations')}</SideTitle> : null}
        {locRows}
        {/* the cloud accounts after the local places: further away (#303) */}
        {side('cloud') && <CloudSection t={t} accounts={cf.accounts} hidden={userSettings.cloudHidden || []} sideSel={(p) => sideSel(dirLoc(p))} navigate={(p) => navigate(dirLoc(p))} dnd={dnd}
          onContext={(ev, it) => { ev.stopPropagation?.(); const at = local(ev); setMenu({ x: at.x, y: at.y, items: [
            { label: tr('files.menu.openTab'), onClick: () => newTabAt(dirLoc(it.path)) },
            { label: tr('cloud.settingsMenu'), onClick: () => wm.open('settings', { args: { section: 'cloud', page: it.id, nonce: Date.now() } }) },
            // #265: the sheet is Settings → Cloud's (person-only); Files only opens it
            ...(cloudModel.encryptOffered((cf.accounts || []).find((x) => x.id === it.id)) ? [{ label: tr('cloud.crypt.new'), onClick: () => wm.open('settings', { args: { section: 'cloud', page: it.id, sheet: 'encrypt', nonce: Date.now() } }) }] : [])] }); }} />}
        {/* #303 point 6: a right click on the section's title takes it out, like a built-in item; Settings → Sidebar brings it back */}
        {sections.includes('tags') && <View onContextMenu={(ev) => sideMenu(ev, [{ label: tr('files.side.remove'), onClick: () => hideSideItem('tags') }])}><SideTitle t={t}>{tr('files.tags')}</SideTitle></View>}
        {tagRows.map(([color, hex]) => (
          <SideItem key={color} t={t} label={tagName(color)} icon={<Dot color={hex} />} selected={sideSel({ type: 'tag', color })} onClick={() => navigate({ type: 'tag', color })} />
        ))}
      </View>
    </ScrollView>
  );

  // ---- app skins (docs/THEMES-GUIDE.md, "App skins → Files") ----
  // A theme may draw the toolbar, the address bar, the sidebar, the items, the status bar and the context menu; it gets
  // this view model and asks for these actions, which do exactly what Files' own buttons do, with the same checks.
  // a list cut at any cap (a folder past 50 000 entries, a trash past 5000, a search's 300 results, a huge archive):
  // a bar over the items says so, in every kind of place and under every skin (it looked as if files had vanished)
  const cappedText = cappedNotice(entries, loc.type, tr, formatNumber);
  // (the cap notice has its own bar over the items, outside every skin region: in the status bar it ran into the zoom
  // slider mid-sentence, RC1-02)
  const statusText = msg || (loc.type === 'network' ? netStatus(netState, entries.foundCount || 0, entries.hiddenDevices || 0) : [sel.length ? tr('files.status.selected', { count: formatNumber(sel.length), total: formatNumber(shownItems.length), plural: sel.length }) : reachPage ? '' : tr('files.items', { count: formatNumber(flat.length), plural: flat.length }),
    waitShown && loc.type !== 'search' && !reach ? tr('files.status.waiting') : '',
    sel.length === 1 && withSafes && safeModel.isSafeEntry(sel[0]) ? fileSizeText(sel[0]) : '',
    curAcc ? footerLine(curAcc) : inSafe ? spaceText(inSafe) : freeSpace ? tr('files.status.free', { free: formatBytes(freeSpace.free) }) : ''].filter(Boolean).join(curAcc ? ' · ' : ', '));
  const skinned = useSkinned('files');
  const iconRef = useRef(null);
  if (!iconRef.current) {
    // the file's own icon for a skin (a folder, a thumbnail, a document by kind, or the style pack's), by the item's key
    iconRef.current = function FileIcon({ item, size = 32 }) {
      const tt = useTheme();
      const e = item && byPathRef.current.get(item.key);
      return e ? <EntryIcon e={e} size={size} dark={tt.mode === 'dark'} /> : null;
    };
  }
  const placeLoc = (id) => {
    if (id === 'home') return homeLoc();
    if (id === 'computer') return computerLoc();
    if (id === 'network') return lan.available() ? { type: 'network' } : null;
    if (id === 'recent' || id === 'trash') return { type: id };
    const d = dirs.find((x) => x.label === id);
    return d ? dirLoc(d.path) : null;
  };
  const skinPlaces = () => SKIN_PLACES.map((id) => ({ id, l: placeLoc(id) })).filter((p) => p.l).map(({ id, l }) => ({
    id, kind: id === 'computer' || id === 'network' || id === 'trash' || id === 'recent' ? id : 'folder', selected: sideSel(l),
    folder: l.type === 'dir' ? folderKindAt(l.path) : null,     // #303: home, desktop, documents… (sdk/folderkinds.js)
    label: id === 'computer' ? computerName() : tr(`files.place.${id}`),
  }));
  const skinActions = useRef({});
  // the actions read the current render's state through this ref: the object a skin holds stays the same (made only
  // while a theme skins Files)
  if (skinned) skinActions.current.now = {
    back: goBack, forward: goForward, up: goUp,
    goPlace: (id) => { const l = placeLoc(id); if (l) navigate(l); },
    goCrumb: (i) => { if (crumbs[i]) navigate(crumbs[i].loc); },
    // a typed address: a folder Files can open, else the status bar says it isn't there
    goAddress: (text) => {
      const p = addressPath(text, fs.home(), curDir);
      if (!p) return false;
      if (fs.isRemote(p)) { navigate(dirLoc(p)); return true; }
      try { if (fs.stat(p).dir) { navigate(dirLoc(p)); return true; } } catch (e) { /* below */ }
      setMsg(tr('files.fav.gone', { name: String(text).trim() }));
      return false;
    },
    open: (key) => { const e = byPath.get(key); if (e) { cancelSlow(); open(e); } },
    openSelection: () => openSel(),
    select: (key, how = {}) => { const e = byPath.get(key); if (e) onItemDown(e, { button: 0, shift: !!how.range, ctrl: !!how.add, x: 0, y: 0, noDrag: true }); press.current = null; },
    selectAll: () => selectAll(),
    clearSelection: () => { if (renaming) commitRename(); setSelected(new Set()); },
    // the context menu at the event's place (a skin's own row or background was right-clicked); Files builds the items
    menu: (key, ev) => {
      const at = ev && typeof ev.local === 'function' ? ev : { x: 0, y: 0, local: () => ({ x: 40, y: 40 }) };
      if (key == null) onBgContext(at); else { const e = byPath.get(key); if (e) onContext(e, at); }
    },
    newFolder: () => newFolder(null),
    refresh: () => refresh(),
    rename: (key) => { const e = key ? byPath.get(key) : first; if (e) startRename(e); },
    renameChange: (v) => setRenaming((r) => (r ? { ...r, value: String(v) } : r)),
    renameCommit: () => commitRename(),
    renameCancel: () => setRenaming(null),
    copy: () => copySel(selPaths),
    cut: () => cutSel(),
    paste: () => doPaste(),
    cancelJob: () => { if (job) cancelJob(job.id); },
    trash: () => toTrash(),
    duplicate: () => duplicate(),
    info: () => setInfo(true),
    quickLook: () => { if (sel.length) setQuick(true); },
    terminal: () => openTerminal(),
    emptyTrash: () => askEmpty(),
    setView: (v) => { if (VIEWS.includes(v)) setView(v); },
    sortBy: (by) => { if (['name', 'kind', 'date', 'size'].includes(by)) setSort(by); },
    zoom: (d) => zoomStep(d > 0 ? 1 : -1),
    search: (q) => setQuery(String(q || '')),
    newWindow: () => wm.open('files', { new: true }),
    // the split view (splitmodel.js): the skin's item view is the active pane's; the other pane is drawn by Files
    toggleSplit: () => toggleSplit(),
    switchPane: () => activatePane(),
    copyToOther: () => toOther(false),
    moveToOther: () => toOther(true),
  };
  if (skinned && !skinActions.current.stable) {
    const stable = {};
    for (const k of Object.keys(skinActions.current.now)) stable[k] = (...args) => skinActions.current.now[k](...args);
    skinActions.current.stable = Object.freeze(stable);
  }
  const vm = skinned ? filesViewModel({
    loc: baseLoc, title, crumbs: crumbs.map((c) => ({ label: c.label, folder: c.loc.type === 'dir' })), readOnly, readOnlyText: roWhy && loc.type === 'dir' ? tr(`files.readOnly.${roWhy}`) : null,
    writable: !!wDir, canBack: !!tab.back.length, canForward: !!tab.fwd.length, canUp: (!!curDir && curDir !== '/' && curDir !== fs.home()) || baseLoc.type === 'archive',
    view: shownView, views: VIEWS, sort: sortBy, zoom, query, items: flat, selected, cut, renaming, shownName: viewCtx.shownName, follow,
    places: skinPlaces(), statusText, message: msg, job: bar ? { label: [bar.label, bar.detail].filter(Boolean).join(' '), fraction: bar.fraction, cancelling: bar.cancelling } : null,
    emptyText: viewCtx.emptyText, loading: !!entries.loading, canPaste: canPaste(clip), FileIcon: iconRef.current, folderKindOf: folderKindAt,
    split: split ? { side: split.side, title: placeTitle(split.other.loc), loc: split.other.loc, canTransfer: !!otherTarget } : null,
  }, skinActions.current.stable) : null;

  return (
    <View ref={root} style={{ flex: 1, flexDirection: 'row' }}>
      {/* sidebar (source list) */}
      {sb.narrow || !sideOn ? null : <View style={{ width: sideW, backgroundColor: t.sidebarBg }}>
        <Hairline edge="end" />
        <SkinRegion app="files" region="sidebar" model={vm}>{sideScroll}</SkinRegion>
        <View onMouseDown={startSide} accessibilityLabel={tr('files.sidebar.resize')} style={{ position: 'absolute', top: 0, bottom: 0, ...(direction() === 'rtl' ? { left: 0 } : { right: 0 }), width: 6, cursor: 'ew-resize' }} />
      </View>}

      <View style={{ flex: 1, minWidth: 0 }}>
        {/* toolbar */}
        <SkinRegion app="files" region="toolbar" model={vm}>
        <Toolbar>
          {sb.narrow && sideOn ? <SidebarToggle shown={sb.shown} onClick={sb.toggle} /> : null}
          <ToolbarGroup>
            <ToolbarButton icon={direction() === 'rtl' ? '›' : '‹'} iconName="back" iconSize={20} small title={tr('files.menu.back')} onClick={goBack} disabled={!tab.back.length} />
            <ToolbarButton icon={direction() === 'rtl' ? '‹' : '›'} iconName="forward" iconSize={20} small title={tr('files.menu.forward')} onClick={goForward} disabled={!tab.fwd.length} />
          </ToolbarGroup>
          <ToolbarButton icon={<NewFolderGlyph />} iconName="newFolder" title={tr('files.menu.newFolder')} onClick={() => newFolder(null)} disabled={!wDir && !roWhy} />
          {/* a narrow window has it in its menus; the Network page has its own, which looks for computers again */}
          {loc.type === 'dir' && !tight ? <ToolbarButton icon={askSlow ? <Spinner size={14} /> : '↻'} iconName={askSlow ? undefined : 'refresh'} title={tr('files.menu.refresh')} onClick={refresh} disabled={askSlow} /> : null}
          {/* the folder's name is in the window's title bar, every theme draws it there */}
          <View style={{ flex: 1, minWidth: 0 }} />
          {curAcc && !tight ? <TransfersPill t={t} accounts={cf.accounts} acc={curAcc} /> : null}
          {narrow ? (
            <View ref={viewBtn}><ToolbarButton icon={VIEW_GLYPH[tab.view]} iconName="views" title={tr('files.menu.view')} onClick={() => menuUnder(viewBtn, viewMenuItems())} /></View>
          ) : (
            <ToolbarGroup style={{ direction: 'ltr' }}>
              {VIEWS.map((v) => <ToolbarButton key={v} small icon={VIEW_GLYPH[v]} iconName={v} iconSize={14} title={tr(`files.view.${v}`)} active={tab.view === v} onClick={() => setView(v)} />)}
            </ToolbarGroup>
          )}
          <View ref={sortBtn}><ToolbarButton icon="⇅" iconName="sort" title={tr('files.groupSort')} onClick={() => menuUnder(sortBtn, groupSortItems())} /></View>
          {!narrow && <View ref={tagBtn}><ToolbarButton icon="●" iconName="tags" iconSize={11} color={t.textDim} title={tr('files.menu.tags')} disabled={!sel.length} onClick={() => menuUnder(tagBtn, tagItems())} /></View>}
          {loc.type === 'network' && <ToolbarButton icon="↻" iconName="refresh" iconSize={13} title={tr('files.net.search')} disabled={netState.running} onClick={searchLan} />}
          {!tight && <ToolbarButton icon=">_" iconName="terminal" iconSize={12} title={tr('files.menu.openTerminal')} disabled={!curDir} onClick={() => openTerminal()} />}
          <View ref={moreBtn}><ToolbarButton icon="⋯" iconName="more" title={tr('files.actions')} onClick={() => menuUnder(moreBtn, actionItems())} /></View>
          <SearchField value={query} onChange={setQuery} placeholder={tr('files.search')} width={tight ? 120 : narrow ? 150 : 180} />
        </Toolbar>
        </SkinRegion>
        {/* Files has no address bar of its own (the path bar is at the bottom); a skin may draw one here */}
        <SkinRegion app="files" region="addressBar" model={vm} />
        {query.trim() !== '' && (
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: spacing.xs, paddingHorizontal: spacing.m, minHeight: 32, paddingVertical: 2 }}>
            <Hairline edge="bottom" />
            <Text style={{ fontSize: typeScale.callout, color: t.textDim, marginHorizontal: spacing.xs }}>{tr('files.searchIn')}</Text>
            {(baseLoc.type === 'dir' ? ['home', 'here'] : ['home']).map((sc) => (
              <ScopeChip key={sc} t={t} on={scope === sc || baseLoc.type !== 'dir'} onClick={() => { setScope(sc); setPrefs({ lastScope: sc }); }}
                label={sc === 'here' ? `“${locTitle(baseLoc, dirs, volumes)}”` : tr('files.place.home')} />
            ))}
            {/* the notices wrap: at the default width a long one was cut (QA 0.8.10.3) */}
            {searchAcc && cs && (cs.busy || !cs.complete) ? (
              <Text key={cs.busy ? 'busy' : 'partial'} style={{ flex: 1, minWidth: 0, fontSize: typeScale.callout, color: t.textDim, textAlign: 'end' }}>
                {cs.busy ? tr('cloud.search.running', { name: searchAcc.name }) : tr('cloud.search.partial', { count: cs.hits.length })}</Text>
            ) : null}
            {!searchAcc && localBase && ls && ls.base === localBase && searchNotice(ls, tr, formatNumber) ? (
              <Text key={ls.busy ? 'busy' : 'end'} style={{ flex: 1, minWidth: 0, fontSize: typeScale.callout, color: t.textDim, textAlign: 'end' }}>
                {searchNotice(ls, tr, formatNumber)}</Text>
            ) : null}
          </View>
        )}
        {/* a folder Files only browses says so, and how to change it (GitHub #139) */}
        {roWhy && loc.type === 'dir' ? (
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: spacing.s, paddingHorizontal: spacing.m, paddingVertical: 5, minHeight: 32,
            backgroundColor: t.mode === 'dark' ? 'rgba(255,214,10,0.10)' : 'rgba(255,204,0,0.13)' }}>
            <Hairline edge="bottom" />
            <Text style={{ flex: 1, minWidth: 0, fontSize: typeScale.callout, color: t.text, textAlign: 'start' }}>{tr(`files.readOnly.${roWhy}`)}</Text>
            {!tight ? <Button label={tr('files.menu.openTerminal')} onClick={() => openTerminal()} /> : null}
          </View>
        ) : null}
        {/* a list cut at a cap says so (remotedirs.js cappedNotice) */}
        {cappedText ? (
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: spacing.s, paddingHorizontal: spacing.m, paddingVertical: 5, minHeight: 32,
            backgroundColor: t.mode === 'dark' ? 'rgba(255,214,10,0.10)' : 'rgba(255,204,0,0.13)' }}>
            <Hairline edge="bottom" />
            <Text style={{ flex: 1, minWidth: 0, fontSize: typeScale.callout, color: t.text, textAlign: 'start' }}>{cappedText}</Text>
          </View>
        ) : null}
        {/* a share that hasn't answered yet, over what was in it the last time */}
        {reachText && !reachPage ? (
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: spacing.s, paddingHorizontal: spacing.m, paddingVertical: 5, minHeight: 32,
            backgroundColor: t.mode === 'dark' ? 'rgba(255,255,255,0.05)' : 'rgba(0,0,0,0.035)' }}>
            <Hairline edge="bottom" />
            <Text style={{ flex: 1, minWidth: 0, fontSize: typeScale.callout, color: t.text, textAlign: 'start' }}>{reachText}</Text>
            <Button small label={tr('files.cancel')} onClick={stopTrying} />
          </View>
        ) : null}
        {/* tabs */}
        {tabs.length > 1 && (
          <View style={{ flexDirection: 'row', height: 28, backgroundColor: t.mode === 'dark' ? 'rgba(0,0,0,0.18)' : 'rgba(0,0,0,0.045)' }}>
            <Hairline edge="bottom" />
            {tabs.map((x, i) => (
              <DropHot key={x.id} dnd={dnd} path={x.loc.type === 'dir' && i !== active ? x.loc.path : null}>{(hot) => (
              <View onClick={() => { setActive(i); setSelected(new Set()); }} {...(x.loc.type === 'dir' ? { dropPath: x.loc.path } : {})}
                style={{ flex: 1, flexDirection: 'row', alignItems: 'center', paddingHorizontal: spacing.s, gap: 6,
                  backgroundColor: hot ? t.accent : i === active ? t.windowBg : 'transparent' }}>
                {i > 0 && <Hairline edge="start" />}
                <View onClick={(ev) => { ev.stopPropagation(); closeTab(i); }} style={{ width: 16, height: 16, borderRadius: 4, alignItems: 'center', justifyContent: 'center' }}>
                  <Text style={{ fontSize: 9, color: t.textDim }}>✕</Text>
                </View>
                <Text style={{ flex: 1, fontSize: typeScale.callout, fontWeight: i === active ? 600 : 400, color: i === active ? t.text : t.textDim, textAlign: 'center', whiteSpace: 'nowrap', overflow: 'hidden' }}>{locTitle(x.loc, dirs, volumes)}</Text>
                <View style={{ width: 16 }} />
              </View>
              )}</DropHot>
            ))}
            <View onClick={() => newTabAt()} style={{ width: 32, alignItems: 'center', justifyContent: 'center' }}>
              <Hairline edge="start" />
              <Text style={{ fontSize: 15, color: t.textDim }}>+</Text>
            </View>
          </View>
        )}
        {/* content: one pane, or two side by side (the split view, splitmodel.js; one above the other when narrow) */}
        {(() => {
          const body = (
            <View key="active-body" style={{ flex: 1 }} onMouseDown={() => { if (renaming) commitRename(); setSelected(new Set()); }} onContextMenu={onBgContext}
              {...(curDir ? { dropPath: curDir } : {})}>
              <SkinRegion app="files" region="itemView" model={vm}>
                {reachPage}
                {!reachPage && view === 'icons' && <IconView groups={groups} ctx={viewCtx} />}
                {!reachPage && view === 'list' && <ListView groups={groups} ctx={viewCtx} sort={sortBy} onSort={setSort} />}
                {!reachPage && view === 'columns' && <ColumnView root={curDir || fs.home()} chain={tab.chain} setChain={(chain) => patchTab((x) => chainStep(x, chain, viewCtx.isDir))} entriesOf={entriesOf} ctx={viewCtx} sort={tab.sort}
                  widths={prefs.colWidths} onWidth={onColWidth} />}
                {!reachPage && view === 'gallery' && <GalleryView entries={flat} ctx={viewCtx} />}
              </SkinRegion>
            </View>
          );
          if (!split) return body;
          const order = paneOrder(split);
          const otherTitle = placeTitle(split.other.loc);
          const panes = {
            active: (
              <View key="active" style={{ flex: 1, minWidth: 0, minHeight: 0 }}>
                <PaneStrip title={title} active />
                {body}
              </View>
            ),
            other: (
              <View key="other" style={{ flex: 1, minWidth: 0, minHeight: 0 }}>
                <Hairline edge={stacked ? (order[0] === 'other' ? 'bottom' : 'top') : (order[0] === 'other' ? 'end' : 'start')} />
                <PaneStrip title={otherTitle} active={false} onPress={() => activatePane()} />
                <OtherPane pane={split.other} sel={split.sel} dnd={dnd} hidden={hidden} safeTop={withSafes && split.other.loc.type === 'dir' && isSafeTop(safeMap, split.other.loc.path)} launcherApps={launcherApps} foldersFirst={prefs.foldersFirst}
                  showExtensions={prefs.showExtensions} columns={columns} contentW={paneW} cut={cut} statOf={statOf} onActivate={activatePane}
                  remote={(dir) => (fs.isRemote(dir) ? rdirs.get(dir) : null)} placeName={otherTitle}
                  side={split.side} scrollAt={scrollFor(scrollMemo.current, OTHER, placeKey(split.other.loc))}
                  onScrollAt={(y) => noteScroll(scrollMemo.current, OTHER, placeKey(split.other.loc), y)}
                  emptyText={split.other.loc.type === 'network' || split.other.loc.type === 'search' ? tr('files.split.clickToShow') : split.other.loc.type === 'trash' ? tr('files.trashEmpty') : tr('files.empty')} />
              </View>
            ),
          };
          return (
            <View style={{ flex: 1, minHeight: 0, flexDirection: stacked ? 'column' : 'row' }}>
              {order.map((k) => panes[k])}
            </View>
          );
        })()}
        {/* the copies and moves that failed, until the person puts them away: a line that went after 4 s, or under another
            copy's bar, wasn't seen (2026-12-24). Above the bars, so with a skin's too */}
        {errs.length ? (
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: spacing.s, paddingHorizontal: spacing.m, paddingVertical: 6 }}>
            <Hairline edge="top" />
            <View style={{ flex: 1, minWidth: 0, gap: 2 }}>
              {errs.map((e, i) => <Text key={i} style={{ fontSize: typeScale.caption, color: '#ff453a', textAlign: 'start' }}>{e}</Text>)}
            </View>
            <View onClick={() => jobErrors.set([])} style={{ width: 16, height: 16, alignItems: 'center', justifyContent: 'center' }}><Text style={{ fontSize: 10, color: t.textDim }}>✕</Text></View>
          </View>
        ) : null}
        {/* path bar and status bar */}
        <SkinRegion app="files" region="statusBar" model={vm}>
        <View style={{ height: 26, flexDirection: 'row', alignItems: 'center', gap: spacing.xs, paddingHorizontal: spacing.m, overflow: 'hidden' }}>
          <Hairline edge="top" />
          <PathCrumbs t={t} crumbs={crumbs.map((c) => ({ label: c.label, folder: c.loc.type === 'dir', drop: c.loc.type === 'dir' ? { dropPath: c.loc.path } : null }))} onGo={(i) => navigate(crumbs[i].loc)} />
        </View>
        <View style={{ height: 24, flexDirection: 'row', alignItems: 'center', justifyContent: 'center', gap: 10, paddingHorizontal: spacing.m,
          backgroundColor: t.mode === 'dark' ? 'rgba(0,0,0,0.12)' : 'rgba(0,0,0,0.025)' }}>
          <Hairline edge="top" />
          {zoomable && (
            <ZoomControl t={t} zoom={zoom} slider={!narrow} onStep={zoomStep} onSet={setZoom} style={ZOOM_AT} />
          )}
          {job ? (
            <View style={{ flexShrink: 1, minWidth: 0, flexDirection: 'row', alignItems: 'center', gap: spacing.s }}>
              <Text style={{ flexShrink: 1, minWidth: 40, fontSize: typeScale.caption, color: t.textDim, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis' }}>{bar.label}</Text>
              <View style={{ width: 120, height: 5, borderRadius: 3, backgroundColor: t.control, direction: 'ltr' }}>
                <View style={{ width: Math.round(120 * bar.fraction), height: 5, borderRadius: 3, backgroundColor: bar.cancelling ? t.textDim : t.accent }} />
              </View>
              {bar.detail ? <Text style={{ flexShrink: 1, minWidth: 40, fontSize: typeScale.caption, color: t.textDim, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis' }}>{bar.detail}</Text> : null}
              {jobs.length + waiting > 1 && <Text style={{ fontSize: typeScale.caption, color: t.textDim, whiteSpace: 'nowrap' }}>{tr('files.job.more', { count: jobs.length - 1 + waiting })}</Text>}
              {bar.cancelling ? null : <View onClick={() => cancelJob(job.id)} style={{ width: 16, height: 16, alignItems: 'center', justifyContent: 'center' }}><Text style={{ fontSize: 10, color: t.textDim }}>✕</Text></View>}
            </View>
          ) : (
            <Text style={{ flexShrink: 1, minWidth: 0, fontSize: typeScale.caption, color: msg ? t.accent : t.textDim, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis',
              // kept clear of the zoom control at the bar's end (both sides, so the text stays centred)
              marginHorizontal: zoomable ? (narrow ? 40 : 128) + spacing.s : 0 }}>
              {statusText}
            </Text>
          )}
        </View>
        </SkinRegion>
      </View>

      {sb.narrow && sb.shown && sideOn ? <SidebarOverlay width={sideW} onClose={sb.close}>{sideScroll}</SidebarOverlay> : null}
      {/* what is being dragged (dnd.jsx): above every window, following the pointer into another app */}
      <DragGhost dnd={dnd} root={root} t={t} />
      {quickEntry && <QuickLook e={quickEntry} index={shownItems.indexOf(quickEntry)} count={shownItems.length} onClose={() => setQuick(false)} />}
      {infoEntry && <InfoPanel e={infoEntry} onClose={() => setInfo(false)} openers={infoEntry.dir || infoEntry.app ? [] : openersFor(infoEntry, launcherApps, tr)}
        extra={cf.accountOf(infoEntry.path) ? <CloudInfo e={infoEntry} cf={cf} onShare={(x) => { setInfo(false); setSharing(x); }} /> : null} />}
      {sharing && cf.accountOf(sharing.path) && <ShareSheet e={sharing} cf={cf} onClose={() => setSharing(null)} />}
      {droidShare && <AndroidShareSheet paths={droidShare} onClose={() => setDroidShare(null)} />}
      {offlineAsk && <OfflineDialog e={offlineAsk} onClose={() => setOfflineAsk(null)} />}
      {providerAsk && (
        <ConfirmDialog title={tr('files.openWith.askTitle', { name: providerAsk.e.name, app: providerAsk.p.label })}
          detail={[providerAsk.offerAlways ? tr('files.openWith.askDetail', { app: providerAsk.p.label }) : '', providerAsk.start ? tr('files.openWith.startNote') : ''].filter(Boolean).join(' ')}
          okLabel={tr(providerAsk.start ? 'files.openWith.startOk' : 'files.openWith.ok')} cancelLabel={tr('files.cancel')}
          onCancel={() => setProviderAsk(null)}
          onOk={() => { const a = providerAsk; setProviderAsk(null); if (a.always) setDefaultProvider(a.e, a.p.id); a.p.open(a.e); }}>
          {providerAsk.offerAlways && openExtOf(providerAsk.e.name) ? (
            <Checkbox checked={providerAsk.always} onChange={(v) => setProviderAsk((a) => (a ? { ...a, always: !!v } : a))}
              label={tr('files.openWith.always', { ext: openExtOf(providerAsk.e.name), app: providerAsk.p.label })} />
          ) : null}
        </ConfirmDialog>
      )}
      {conflict && (
        <ConflictDialog ask={conflict} onAll={(v) => setConflict((k) => (k ? { ...k, all: v } : k))}
          onAnswer={(answer) => { const k = conflict; setConflict(null); k.resolve({ answer, all: k.all }); }} />
      )}
      <FlatpakFolderSheets />
      {confirm && <Confirm text={confirm.text} detail={confirm.detail} okLabel={confirm.ok} cancelLabel={confirm.cancel} destructive={!!confirm.destructive} cautious={!!confirm.cautious} onCancel={() => setConfirm(null)} onOk={() => { const c = confirm; setConfirm(null); c.run(); }} />}
      {sheet === 'goto' && <GoToFolder start={curDir ? `${curDir}/` : ''} onClose={() => setSheet(null)} onGo={(p) => { setSheet(null); navigate(dirLoc(p)); }} />}
      {sheet === 'connect' && <ConnectServer onClose={() => setSheet(null)} onConnect={connectTo} onBrowse={() => { setSheet(null); navigate({ type: 'network' }); }} />}
      {sheet && sheet.startsWith('settings') && <FilesSettings start={sheet.split(':')[1]} onClose={() => setSheet(null)} />}
      {withSafes && <SafeSheets ask={safeAsk} onAsk={setSafeAsk} onOpened={(p, mount) => { setVolumes(fs.volumes()); if (mount) navigate(dirLoc(mount)); }}
        onClosed={(p) => { setVolumes(fs.volumes()); safeClosed(p); }} onMade={() => bump()} />}
      {connAsk && <ConnectSheet ask={connAsk} onClose={() => setConnAsk(null)} onMounted={(at, note, name) => { if (at.startsWith('/')) noteOrigin(at, `${connAsk.kind}://${connAsk.host || connAsk.addr}/${String(name).replace(/^\/+/, '')}`); setConnAsk(null); setVolumes(fs.volumes()); setMsg(note); if (at.startsWith('/')) navigate(dirLoc(at)); }} />}
      {remoteAsk && <RemoteSheet ask={remoteAsk} onClose={() => setRemoteAsk(null)} onMounted={(at) => { const a = remoteAsk; noteOrigin(at, `${a.kind}://${a.user ? `${a.user}@` : ''}${a.host}${a.port ? `:${a.port}` : ''}${a.path ? `/${a.path.replace(/^\/+/, '')}` : ''}`); setRemoteAsk(null); setVolumes(fs.volumes()); navigate(dirLoc(at)); }}
        onStore={(pkg) => { setRemoteAsk(null); wm.open('store', { args: { search: pkg, package: pkg } }); }}
        onTerminal={remoteAsk.ssh ? () => { const typed = remoteAsk.ssh; setRemoteAsk(null); wm.open('terminal', { new: true, args: { typed } }); } : null} />}
      {menu && (
        <SkinRegion app="files" region="contextMenu" model={{ x: menu.x, y: menu.y, items: localKeys(menu.items), close: () => setMenu(null), bounds: bounds() }}>
          <ContextMenu x={menu.x} y={menu.y} items={localKeys(menu.items)} onClose={() => setMenu(null)} bounds={bounds()} />
        </SkinRegion>
      )}
    </View>
  );
}
