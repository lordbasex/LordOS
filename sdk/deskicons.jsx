// deskicons.jsx — the icons on the desktop: the files and folders of the Desktop folder, the places (Home, Trash, disks,
// network places) and the apps added to the desktop, handled the way Files handles them (docs/DESKTOP-ICONS.md).
// The rules are in sdk/deskiconsmodel.js (pure, node-tested), the folder, the watching and the choices in
// sdk/deskicons.js. Every theme uses this one component; a theme only places it and styles it.
//
// ==== API for theme authors ====
//
//   <DesktopIcons display={d} area={rect | (d) => rect} obstacles={[rect] | (d) => [rect]} look={{…} | (theme) => {…}}
//     menuItems={(ctx) => items} onChangeWallpaper={fn | null} onDesktopSettings={fn} onShowInLauncher={(id) => …}
//     onDrop={(info) => bool} dropPath={true} />
//
//   Where: one element per display, between the wallpaper (and the motion wallpaper) and <DesktopWidgets layer="below" />:
//       {all.map((d) => <DesktopIcons key={d.id} display={d} />)}
//     Without `display` it draws one for every display shown (the main one only while mirrored).
//   display         the display (runtime displays() entry). It draws nothing when the person turned the icons off for
//                   this theme (Settings → Desktop & Dock → Desktop icons; the default is theme.json's
//                   "desktopIcons": { "default": true, "places": [...] }), or when the icons go on the main display only.
//   area            the rectangle the icons may use, in screen (logical) pixels; default workAreaOf(display) (the menu
//                   bar, Dock and taskbar already out). A function gets the display.
//   obstacles       rectangles icons must flow around, besides the desktop widgets (which are added by themselves):
//                   Lord Workspaces' empty-activity card, Lord Celeste's hover edges… A function gets the display.
//   look            styling hooks, merged over the defaults (each optional): label, labelShadow, labelSel (text of a
//                   selected label), selFill (its fill), selRadius, iconSel (the fill behind a selected icon), iconRadius,
//                   hover, dropFill (a folder under a drag), bandFill, bandBorder, tileFill, tileText, font (px; default
//                   per icon size). A function gets the theme's tokens (useTheme()).
//   menuItems       the theme's own items for the empty-space menu ({ x, y, display } → ContextMenu items): they go after
//                   the SDK's (New Folder, Paste, Sort By, Keep Arranged, Clean Up, Icon Size, Show in Files) and before
//                   Change Wallpaper… and Desktop Settings… (decision D5). desktopIconsMenuItems() gives the SDK's part
//                   for a theme that builds its whole wallpaper menu itself.
//   onChangeWallpaper   Change Wallpaper… (default: Settings → Wallpaper); null leaves the item out (the theme's own
//                   menuItems has one)
//   onDesktopSettings   Desktop Settings… (default: Settings → Desktop & Dock)
//   onShowInLauncher    (launcher id) → shows that app in the theme's app launcher; without it the item is left out
//   onDrop          icons dragged off the desktop and released somewhere nothing takes them: ({ paths, keys, launchers,
//                   x, y, alt, shift }) → true when taken. The desktop already handles (deskiconsmodel.js deskDropAction):
//                   its folder icons, Home and disks (the same disk moves, another copies; ⌥ copies, Shift moves), the Trash place and any dropTrash
//                   node (the Dock's Trash), cells of a desktop arranged by hand (another display's too), any dropPath
//                   node (Files' folders, tabs and sidebar, the same way), a LordOS app's onFilesDrop (with
//                   onFilesOver while over it), and Linux windows (wayland.dragFiles from the drag's start; lord-server
//                   drops there). A Linux app's files released over the desktop are claimed with wayland.takeDrop and
//                   copied into the folder icon under the pointer or the Desktop folder (not over the Trash place).
//   dropPath        true (the default): the empty desktop carries dropPath = the Desktop folder, each folder icon its own
//                   path and the Trash place dropTrash, so Files' drags (apps/files/index.jsx dropOf) land there with no
//                   extra code
//
//   Also exported: desktopIconsMenuItems({ display, x, y }), deskDropTarget(x, y) → { dir, display } (the folder under a
//   point, for wayland.takeDrop), dropOnDesktop(paths, { x, y, move }) (copies or moves files there, making the folder
//   on the first drop), deskIconDrag (a store: the icons being dragged, { keys, paths, x, y } | null), deskSelection (the
//   selection, read only: { dk, keys, anchor }), deskIconsShown (read only, by display id: { count, more }),
//   addToDesktop(id) / removeFromDesktop(ids) (launchers), DeskIconsSettings (the Settings section), desktopFocus /
//   setDesktopFocus (windows.js: the desktop has the keyboard).
//
// What the person can do here (as in Files): click selects, Ctrl/❖+click toggles, ⇧+click selects the range in the flow
// order, a drag from empty space draws a rubber band (⇧ adds, Ctrl toggles), arrows move by cell (mirrored in right to
// left), Home/End, typing a name's start jumps to it, ❖A selects all, Esc clears; double click, ❖↓ or ❖O open;
// Enter, F2 or the slow second click on the name rename (sdk/slowclick.js); ❖C / ❖X / Ctrl+V copy, cut and paste on
// Files' own clipboard (sdk/fileops.js); ❖D duplicates; Del or ❖⌫ moves to the Trash (a launcher is only removed from
// the desktop); ❖⇧N makes a folder; Ctrl + wheel changes the icon size. Nothing here runs a file: opening goes through
// sdk/sysopen.js (a program or script is shown in Files instead), a launcher through launchDockItem → launchApp.
import { memo, useEffect, useMemo, useRef, useState } from 'react';
import { View, Text, addListener, displays as screenDisplays, mainDisplay, screen, shellHasKeyboard, onScreenChange } from '@lordos/runtime';
import { createStore, useStore } from './store.js';
import { settings } from './settings.js';
import { useTheme } from './theme.js';
import { Layer } from './layers.js';
import { ContextMenu } from './contextmenu.jsx';
import { TextInput, hasTextFocus } from './components.jsx';
import { ConfirmDialog } from './controls.jsx';
import { EntryIcon } from './fileglyphs.jsx';
import { DesktopPlaceIcon } from './placeicons.jsx';
import { workAreaOf, wm, windows, desktopFocus, setDesktopFocus } from './windows.js';
import { desktopWidgets } from './widgets.js';
import { t, direction } from './i18n.js';
import * as fs from './fs.js';
import { openFileWithApps, revealPath, openFolder } from './sysopen.js';
import { useLauncherApps } from './apps.js';
import { useTrash, openTrash, emptyTrash, launchDockItem } from './dock.js';
import { dockId } from './dockmodel.js';
import { slowClick } from './slowclick.js';
import { rectOf as bandRectOf, hitPaths, modeOf, combine, sameSet, DRAG_MIN, frameGate } from './marquee.js';
import { renameSelection } from './filenames.js';
import { copyFiles, cutFiles, canPaste, pastePlan, paste, transfer, fileClipboard, fsVersion, freeName, setFailTeller } from './fileops.js';
import { pasteAsk } from './clipfiles.js';
import { notify } from './notify.js';
import { errorText } from './errors.js';
import { compareNames } from './collate.js';
import { admin } from './admin.js';
import { disks } from './disks.js';
import { diskRelease } from './diskplaces.js';
import { diskIconOf } from './diskicon.js';
import { lan } from './lan.js';
import { wayland } from './wayland.js';
import {
  deskGridOf, layoutIcons, assignDisplays, nearestFreeCell, freeCells, blockedCells, cellAtPoint, nearestCellToPoint, keyTarget, rangeKeys,
  typeAheadTarget, TYPE_AHEAD_MS, withCells, renamedCells, packedMoves, dropMoves, sortItems, desktopFileApp, displayName, renameTarget,
  sizeOf, stepSize, deskDisplayKey, placeKey, appKey, isFileKey, SELECTED_LINES, SORT_KEYS, SIZE_ORDER,
  dropTargetOf, dropIntoOf, deskDropAction, crossMoves, movedAcross, linuxDropDir, isDeskCallback, sameDeskProps,
} from './deskiconsmodel.js';
import {
  useDeskIconsPrefs, deskIconsPrefs, setDeskIconsPrefs, useDeskFolder, deskFolder, holdDeskFolder, ensureDeskFolder, refreshDeskFolder,
  addToDesktop, removeFromDesktop, pruneDeskLaunchers,
} from './deskicons.js';

export { addToDesktop, removeFromDesktop, setDeskIconsPrefs, deskIconsPrefs, useDeskIconsPrefs } from './deskicons.js';
export { desktopFocus, setDesktopFocus } from './windows.js';

const SHARE_FS = ['cifs', 'smb3', 'nfs', 'nfs4', 'fuse.rclone'];     // apps/files/netplaces.js
const isShare = (v) => SHARE_FS.includes(v?.fs);

// ---- shared state (one selection for every display: a click on one display clears the others) ----
const deskSel = createStore({ dk: null, keys: [], anchor: null });
const deskRenaming = createStore(null);                // { dk, key, value }
export const deskIconDrag = createStore(null);         // { dk, keys, paths, lead, x, y, dx, dy, takes, copy, over }
const deskBand = createStore(null);                    // { dk, x, y, w, h }
// read-only for themes and tests: { dk, keys, anchor } (keys: file names, PLACE_PREFIX…, APP_PREFIX…)
export const deskSelection = { get: () => deskSel.get(), subscribe: (fn) => deskSel.subscribe(fn) };
const setSel = (dk, keys, anchor) => deskSel.set(() => ({ dk, keys: [...keys], anchor: anchor === undefined ? deskSel.get().anchor : anchor }));

// The mounted desktops, by display key: what each shows now (for drops across displays and deskDropTarget)
const mounted = new Map();                             // dk → { grid, layout, items, display, area, obstacles, root }
// What each mounted desktop shows, read only, by display id: { [id]: { count, more } } (count: the icons that belong
// on that display, more: how many didn't fit, 0 when all did). A theme reads it to give room back (Lord Workspaces hides
// its empty-activity card when the icons fill the grid, decision D10).
const shownStore = createStore({});
export const deskIconsShown = { get: () => shownStore.get(), subscribe: (fn) => shownStore.subscribe(fn) };
function noteShown(id, v) {
  shownStore.set((s) => {
    const o = s[id];
    if (v ? o && o.count === v.count && o.more === v.more : !o) return s;
    const n = { ...s };
    if (v) n[id] = v; else delete n[id];
    return n;
  });
}
// the mounted desktops' own root nodes (the runtime's instances), so a node under the pointer is known to be a desktop's
const deskRoots = new Set();
const isDeskRoot = (n) => deskRoots.has(n);
// A LordOS app's onFilesOver(paths, how) while the desktop's drag is over its window, and null once it leaves or drops
// (the Terminal says where the files will go), as Files does
let overNow = null;
function tellOver(fn, paths, how) {
  if (overNow && overNow !== fn) { try { overNow(null); } catch (e) { /* its app is gone */ } }
  overNow = fn || null;
  if (fn) { try { fn(paths, how); } catch (e) { overNow = null; } }
}
// the item of a mounted desktop under (x, y), leaving out the dragged keys
const itemAt = (m, x, y, skip) => {
  const hit = m.layout.placed.find((p) => x >= p.x && x < p.x + p.w && y >= p.y && y < p.y + p.h && !(skip && skip.includes(p.key)));
  return hit ? m.items.find((i) => i.key === hit.key) || null : null;
};

// A press on a desktop takes the keyboard for it; a press anywhere else (a window, the Dock, a menu bar) gives it back.
let pressedDesk = false, focusWired = false;
function wireFocus() {
  if (focusWired) return;
  focusWired = true;
  addListener('pointerdown', () => {
    if (!pressedDesk && desktopFocus.get()) setDesktopFocus(false);
    pressedDesk = false;
  });
}

// ---- the look ----
function lookOf(look, th) {
  const accent = th?.accent || '#0a84ff';
  const base = {
    label: '#ffffff', labelShadow: '0 1px 3px rgba(0,0,0,0.85)', labelSel: '#ffffff', selFill: accent, selRadius: 5,
    iconSel: 'rgba(255,255,255,0.20)', iconRadius: 8, hover: 'rgba(255,255,255,0.10)', dropFill: 'rgba(255,255,255,0.28)',
    bandFill: 'rgba(120,170,255,0.18)', bandBorder: accent, tileFill: 'rgba(0,0,0,0.38)', tileText: '#ffffff', font: 0,
  };
  const own = typeof look === 'function' ? look(th || {}) : look;
  return { ...base, ...(own && typeof own === 'object' ? own : {}) };
}

// ---- items ----
function placeItems(places, home, volumes) {
  const out = [];
  if (places.home && home) out.push({ key: placeKey('home'), fixed: true, place: 'home', path: home, label: t('shell.deskIcons.place.home') });
  if (places.trash) out.push({ key: placeKey('trash'), fixed: true, place: 'trash', label: t('shell.deskIcons.place.trash') });
  for (const v of volumes || []) {
    if (!v || typeof v.path !== 'string') continue;
    const share = isShare(v);
    const disk = share ? null : v.disk;
    if (share ? !places.network : disk?.internal ? !places.internal : !places.drives) continue;
    const name = displayName(v.name || fs.basename(v.path));
    // the system by name too, unless the disk's own name says it
    const sys = disk?.name && !name.toLowerCase().includes(disk.name.toLowerCase()) ? disk.name : '';
    out.push({ key: placeKey(`${share ? 'net' : 'disk'}:${v.path}`), fixed: true, place: share ? 'network' : 'drive', path: v.path, fs: v.fs, disk,
      label: sys ? t('shell.deskIcons.diskSystem', { name, system: sys }) : name });
  }
  return out;
}

// each volume with what its icon shows (diskicon.js); its free space isn't kept, so a disk being written to draws nothing
// (cur: the last answer, kept when the same volumes are mounted: the 5 s look asks lord.disks nothing then)
const readVolumes = (cur) => {
  let vols = [], list = [];
  try { vols = fs.volumes() || []; } catch (e) { return []; }
  vols = vols.filter((v) => v && typeof v.path === 'string');
  if (cur && cur.length === vols.length && vols.every((v, i) => v.path === cur[i].path && v.fs === cur[i].fs)) return cur;
  if (vols.some((v) => !isShare(v))) { try { list = disks.list(); } catch (e) { list = []; } }
  return vols.map((v) => ({ path: v.path, name: v.name, fs: v.fs, disk: isShare(v) ? null : diskIconOf(list, v.path, v.fs) }));
};
function useVolumes(on) {
  const [v, setV] = useState(() => (on ? readVolumes() : []));
  useEffect(() => {
    if (!on) return undefined;
    setV(readVolumes());
    const off = disks.watch(() => setV((cur) => { const n = readVolumes(); return JSON.stringify(n) === JSON.stringify(cur) ? cur : n; }));
    const id = setInterval(() => setV((cur) => readVolumes(cur)), 5000);
    return () => { off(); clearInterval(id); };
  }, [on]);
  return v;
}

// every item of the desktop, in the order of a fresh placement (places first)
function useDeskItems(prefs) {
  const folder = useDeskFolder();
  const apps = useLauncherApps();
  const showExt = useStore(settings, (s) => s.files?.showExtensions !== false);
  const anyVolumes = prefs.places.drives || prefs.places.internal || prefs.places.network;
  const volumes = useVolumes(anyVolumes);
  let home = '';
  try { home = fs.home(); } catch (e) { home = ''; }
  const installed = useMemo(() => ({
    desktop: new Set(apps.filter((a) => a.kind === 'linux' && a.desktopId).map((a) => a.desktopId)),
    flatpak: new Set(apps.filter((a) => a.kind === 'flatpak' && a.flatpakId).map((a) => a.flatpakId)),
  }), [apps]);
  const byLauncher = useMemo(() => {
    const m = new Map();
    for (const a of apps) {
      const id = a.kind === 'linux' ? (a.desktopId ? `desktop:${a.desktopId}` : null) : a.kind === 'web' || a.kind === 'flatpak' ? a.id : a.package ? `lpk:${a.id}` : `app:${a.id}`;
      if (id) m.set(id, a);
    }
    return m;
  }, [apps]);
  // launchers whose app is gone are hidden, and dropped after 30 days (checked when the apps change; a kind of app
  // whose list isn't read yet, or is empty, counts as installed, so a slow start never marks them all gone)
  const shownIds = useMemo(() => prefs.launchers.filter((x) => byLauncher.has(x.id)).map((x) => x.id), [byLauncher, prefs.launchers]);
  useEffect(() => {
    const kinds = new Set([...byLauncher.keys()].map((id) => id.slice(0, id.indexOf(':'))));
    pruneDeskLaunchers((id) => byLauncher.has(id) || !kinds.has(id.slice(0, id.indexOf(':'))));
  }, [byLauncher]);
  return useMemo(() => {
    const out = placeItems(prefs.places, home, volumes);
    const dir = folder.dir;
    if (dir) {
      for (const e of folder.entries) {
        if (!e || typeof e.name !== 'string' || !e.name || e.name.startsWith('.')) continue;
        const path = `${dir}/${e.name}`;
        const app = desktopFileApp(e, installed, dockId);
        const a = app ? byLauncher.get(app) : null;
        out.push({ key: e.name, name: e.name, dir: !!e.dir, mtime: e.mtime, size: e.size, path,
          entry: { name: e.name, path, dir: !!e.dir, link: !!e.link, locked: !!e.locked, size: e.size || 0, mtime: e.mtime || 0 },
          app, Icon: a?.Icon || null,
          // a matched .desktop shows the INSTALLED app's name, never the file's
          label: a ? displayName(a.name) : displayName(e.name, { hideExtension: !showExt, dir: !!e.dir }) });
      }
    }
    for (const id of shownIds) {
      const a = byLauncher.get(id);
      if (a) out.push({ key: appKey(id), launcher: id, label: displayName(a.name), Icon: a.Icon || null });
    }
    return out;
  }, [folder, prefs.places, volumes, installed, byLauncher, shownIds, showExt, home]);
}

// ---- opening ----
function openItem(it) {
  if (!it) return;
  if (it.place === 'trash') { openTrash(); return; }
  if (it.place) { openFolder(it.path); return; }
  if (it.launcher) { launchDockItem(it.launcher); return; }
  if (it.app) { launchDockItem(it.app); return; }                 // a .desktop named after an installed app: that app
  if (it.dir) { openFolder(it.path); return; }
  // the Desktop folder is anyone's to write: a program or a script is shown in Files, never run (sysopen.js untrusted)
  openFileWithApps(it.path, it.name, { untrusted: true });
}

function say(title) { try { notify({ app: 'files', title }); } catch (e) { /* no notifications */ } }
// a copy or a move that failed later, with no Files window to show it
setFailTeller((lines) => { if ((windows.get() || []).some((w) => w.app === 'files')) return false; say(lines.slice(0, 3).join('\n')); return true; });

// ---- the SDK's part of the empty-space menu ----
// ctx: { display, x, y, cell?, onNewFolder?, onPaste? } (the component passes its own handlers; a theme calling it for
// its own menu gets working defaults)
export function desktopIconsMenuItems(ctx = {}) {
  const prefs = deskIconsPrefs();
  if (!prefs.on) return [];
  const f = deskFolder.get();
  const canFolder = !!(f.dir || f.want);
  const dk = deskDisplayKey(ctx.display || mainDisplay());
  const sortItem = (by) => ({ label: t(`files.sort.${by}`), checked: prefs.arrange === 'keep' && prefs.sortBy === by,
    onClick: () => {
      if (prefs.arrange === 'keep') { setDeskIconsPrefs({ sortBy: by }); return; }
      // arranged by hand: sorted once, then left where they are
      const m = mounted.get(dk);
      if (!m) return;
      const keys = sortItems(m.items.filter((it) => m.layout.order.includes(it.key) && !it.fixed), by, compareNames).map((it) => it.key);
      const fixed = m.layout.order.filter((k) => !isFileKey(k) && k.startsWith('/place/'));
      setDeskIconsPrefs({ cells: withCells(deskIconsPrefs().cells, dk, packedMoves(m.layout, m.grid, m.obstacles, [...fixed, ...keys]), Date.now()) });
    } });
  return [
    { label: t('files.menu.newFolder'), hint: '❖⇧N', disabled: !canFolder, onClick: () => (ctx.onNewFolder ? ctx.onNewFolder() : newFolderOn(dk, ctx.cell)) },
    { label: t('files.menu.paste'), hint: 'Ctrl+V', disabled: !canFolder || !canPaste(fileClipboard.get()), onClick: () => (ctx.onPaste ? ctx.onPaste() : pasteOnDesktop()) },
    '-',
    { label: t('files.menu.sortBy'), submenu: SORT_KEYS.map(sortItem) },
    { label: t('shell.deskIcons.keepArranged'), checked: prefs.arrange === 'keep', onClick: () => setDeskIconsPrefs({ arrange: prefs.arrange === 'keep' ? 'manual' : 'keep' }) },
    ...(prefs.arrange === 'manual' ? [{ label: t('shell.deskIcons.cleanUp'), onClick: () => {
      const m = mounted.get(dk);
      if (m) setDeskIconsPrefs({ cells: withCells(deskIconsPrefs().cells, dk, packedMoves(m.layout, m.grid, m.obstacles), Date.now()) });
    } }] : []),
    { label: t('shell.deskIcons.iconSize'), submenu: SIZE_ORDER.map((s) => ({ label: t(`shell.deskIcons.size.${s}`), checked: prefs.size === s, onClick: () => setDeskIconsPrefs({ size: s }) })) },
    ...(f.dir ? ['-', { label: t('shell.deskIcons.showInFiles'), onClick: () => openFolder(f.dir) }] : []),
  ];
}

// ---- operations on the folder ----
const namesIn = () => new Set((deskFolder.get().entries || []).map((e) => e.name));
async function newFolderOn(dk, cell) {
  const dir = await ensureDeskFolder();
  if (!dir) { say(t('shell.deskIcons.noFolder')); return null; }
  const name = freeName(dir, t('files.newFolder'), namesIn());
  try { await fs.mkdirAsync(`${dir}/${name}`); } catch (e) { say(t('shell.deskIcons.newFolderFailed', { error: errorText(e) })); return null; }
  const prefs = deskIconsPrefs();
  if (prefs.arrange === 'manual' && cell) setDeskIconsPrefs({ cells: withCells(prefs.cells, dk, [{ key: name, col: cell.col, row: cell.row }], Date.now()) });
  await refreshDeskFolder();
  setSel(dk, [name], name);
  deskRenaming.set(() => ({ dk, key: name, value: name }));
  return name;
}
// asks first when the files come from another app (as Files): the confirmation is drawn by the component
const pasteAsking = createStore(null);                 // { plan, ask, dir } while the question is open
async function pasteOnDesktop() {
  const dir = await ensureDeskFolder();
  if (!dir) { say(t('shell.deskIcons.noFolder')); return; }
  const plan = pastePlan();
  if (!plan) return;
  const ask = pasteAsk(plan);
  if (ask) { pasteAsking.set(() => ({ plan, ask, dir })); return; }
  paste(dir, [...namesIn()], plan);
}
function trashItems(items) {
  const launchers = items.filter((it) => it.launcher).map((it) => it.launcher);
  if (launchers.length) removeFromDesktop(launchers);
  const files = items.filter((it) => isFileKey(it.key) && it.path);
  Promise.all(files.map((it) => fs.trashAsync(it.path).then(() => null, (e) => `${displayName(it.name)}: ${errorText(e)}`))).then((errs) => {
    const bad = errs.filter(Boolean);
    if (bad.length) say(t('shell.deskIcons.trashFailed', { error: bad.slice(0, 3).join('; ') }));
    refreshDeskFolder();
  });
}
function duplicateItems(items) {
  const dir = deskFolder.get().dir;
  const paths = items.filter((it) => isFileKey(it.key) && it.path).map((it) => it.path);
  if (dir && paths.length) transfer(paths, dir, false, [...namesIn()]);
}
// Files dropped on the desktop from somewhere else (a theme's own drop, a test; the desktop's own drags, Files' drags
// and Linux apps' drops are handled by the component): copied or moved into the folder under (x, y) or the Desktop
// folder, made on the first drop. → Promise of the errors.
export async function dropOnDesktop(paths, { x, y, move = false } = {}) {
  const target = Number.isFinite(x) && Number.isFinite(y) ? deskDropTarget(x, y) : null;
  return dropInto(paths, target?.dir || null, move);
}
// into `dir`, or the Desktop folder (made on the first drop) when dir is null; never overwriting (free names)
async function dropInto(paths, dir, move) {
  const list = (paths || []).filter((p) => typeof p === 'string' && p.startsWith('/'));
  if (!list.length) return [];
  const into = dir || await ensureDeskFolder();
  if (!into) { say(t('shell.deskIcons.noFolder')); return [t('shell.deskIcons.noFolder')]; }
  let errs;
  try { errs = transfer(list, into, move, into === deskFolder.get().dir ? [...namesIn()] : undefined); } catch (e) { errs = [errorText(e)]; }
  if (errs.length) say(t('shell.deskIcons.dropFailed', { error: errs.slice(0, 3).join('; ') }));
  return errs;
}
// The folder a drop at (x, y) goes into: a folder icon there, else the Desktop folder of the desktop there; null when
// (x, y) isn't on a desktop with icons.
export function deskDropTarget(x, y) {
  for (const m of mounted.values()) {
    const a = m.area;
    if (!(x >= a.x && x < a.x + a.w && y >= a.y && y < a.y + a.h)) continue;
    const into = dropIntoOf(itemAt(m, x, y));
    if (into && into !== 'trash') return { dir: into, display: m.display };
    return { dir: deskFolder.get().dir || null, display: m.display };
  }
  return null;
}

// ---- the component ----
// (0.8.10) A style draws its desktop again whenever any window changes (a terminal's spinning title four times a
// second); the icons only when what they show changed (sameDeskProps, deskiconsmodel.js). Their callbacks are called
// through the newest props, so a closure kept by the memo never acts on an old desktop.
export function DesktopIcons(props) {
  const live = useRef(props);
  live.current = props;
  const fwd = useRef({});
  const out = {};
  for (const k of Object.keys(props)) {
    if (isDeskCallback(k) && typeof props[k] === 'function') {
      if (!fwd.current[k]) fwd.current[k] = (...a) => { const f = live.current[k]; return typeof f === 'function' ? f(...a) : undefined; };
      out[k] = fwd.current[k];
    } else out[k] = props[k];
  }
  return <DesktopIconsSame {...out} />;
}
const DesktopIconsSame = memo(function DesktopIconsDrawn(props) {
  const prefs = useDeskIconsPrefs();
  useStore(screenStamp);
  if (!prefs.on) return null;
  const main = mainDisplay();
  // icons on the main display only (the default), or mirrored displays: the other displays keep the theme's own wallpaper
  const gets = (d) => !!d && (!main || d.id === main.id || (prefs.display === 'all' && !screen.mirror));
  if (props.display) return gets(props.display) ? <DeskIconsOn {...props} prefs={prefs} /> : null;
  const ds = (screenDisplays() || []).filter(gets);
  return <>{ds.map((d) => <DeskIconsOn key={`${d.id}:${d.connector || ''}`} {...props} display={d} prefs={prefs} />)}</>;
}, sameDeskProps);
const screenStamp = createStore(0);
onScreenChange(() => setTimeout(() => screenStamp.set((n) => n + 1), 0));

const rectsEqual = (a, b) => a.length === b.length && a.every((r, i) => r.x === b[i].x && r.y === b[i].y && r.w === b[i].w && r.h === b[i].h);
function useWidgetRects() {
  const all = useStore(desktopWidgets);
  const ref = useRef([]);
  const next = [];
  for (const list of Object.values(all || {})) for (const w of list || []) if (w && w.w > 0 && w.h > 0) next.push({ x: w.x, y: w.y, w: w.w, h: w.h });
  if (!rectsEqual(ref.current, next)) ref.current = next;
  return ref.current;
}

function DeskIconsOn({ display, area: areaProp, obstacles: obstaclesProp, look: lookProp, menuItems, onChangeWallpaper, onDesktopSettings,
  onShowInLauncher, onDrop, dropPath = true, prefs }) {
  const th = useTheme() || {};
  const L = useMemo(() => lookOf(lookProp, th), [lookProp, th]);
  const dk = deskDisplayKey(display);
  const main = mainDisplay();
  const isMain = !main || main.id === display.id;
  useEffect(() => holdDeskFolder(), []);
  useEffect(wireFocus, []);
  const items = useDeskItems(prefs);
  const folder = useDeskFolder();
  const ver = useStore(fsVersion);                       // a copy or move finished: listed again
  useEffect(() => { if (ver) refreshDeskFolder(); }, [ver]);
  const trash = useTrash();
  const widgetRects = useWidgetRects();
  const rtl = direction() === 'rtl';
  const area = useMemo(() => (typeof areaProp === 'function' ? areaProp(display) : areaProp) || workAreaOf(display),
    [areaProp, display.x, display.y, display.w, display.h, display.id]);
  const own = typeof obstaclesProp === 'function' ? obstaclesProp(display) : obstaclesProp;
  const obstacles = useMemo(() => [...widgetRects, ...(Array.isArray(own) ? own : [])], [widgetRects, own]);
  const grid = useMemo(() => deskGridOf(area, prefs.size, rtl), [area.x, area.y, area.w, area.h, prefs.size, rtl]);

  // which items are on this display ('main': all of them on the main display; 'all': spread, deskiconsmodel.js)
  const mine = useMemo(() => {
    const ds = (screenDisplays() || []).filter((d) => !screen.mirror || d.main).map((d) => ({ key: deskDisplayKey(d), main: !!d.main, d }));
    const cap = (key) => { const x = ds.find((d) => d.key === key); return x ? Math.max(0, freeCells(deskGridOf(workAreaOf(x.d), prefs.size, rtl), blockedCells(deskGridOf(workAreaOf(x.d), prefs.size, rtl), widgetRects)).length - 1) : 0; };
    const by = assignDisplays(items, ds.length ? ds : [{ key: dk, main: true }], { mode: prefs.display, cells: prefs.cells, capacity: cap });
    return by[dk] || [];
  }, [items, prefs.display, prefs.cells, prefs.size, dk, rtl, widgetRects]);
  const layout = useMemo(() => layoutIcons({ items: mine, grid, obstacles, arrange: prefs.arrange, saved: prefs.cells[dk] || {}, sortBy: prefs.sortBy, compare: compareNames }),
    [mine, grid, obstacles, prefs.arrange, prefs.cells, dk, prefs.sortBy]);
  const byKey = useMemo(() => new Map(mine.map((it) => [it.key, it])), [mine]);
  const latest = useRef(null);
  latest.current = { layout, byKey, grid, obstacles, items: mine, display, area, prefs, dk };
  const rootRef = useRef(null);
  useEffect(() => {
    mounted.set(dk, { grid, layout, items: mine, display, area, obstacles, root: rootRef.current });
    noteShown(String(display.id), { count: mine.length, more: layout.more ? layout.more.count : 0 });
    return () => { if (mounted.get(dk)?.layout === layout) mounted.delete(dk); };
  }, [dk, grid, layout, mine, display, area, obstacles]);
  useEffect(() => () => noteShown(String(display.id), null), [display.id]);
  useEffect(() => {
    const n = rootRef.current;
    if (n) deskRoots.add(n);
    return () => { if (n) deskRoots.delete(n); };
  }, []);

  const sel = useStore(deskSel);
  const selected = useMemo(() => new Set(sel.dk === dk ? sel.keys : []), [sel, dk]);
  const renaming = useStore(deskRenaming);
  const [menu, setMenu] = useState(null);              // { x, y, items }
  const [askEmpty, setAskEmpty] = useState(false);
  const [askTrashFile, setAskTrashFile] = useState(null);      // a matched .desktop just added as a launcher: its file
  const asking = useStore(pasteAsking);
  const slow = useRef(null);
  if (!slow.current) slow.current = slowClick();
  const press = useRef(null);                          // { kind: 'icon' | 'band', … }
  const typed = useRef({ text: '', at: 0 });

  // a selection of items that are gone (renamed or removed meanwhile) shrinks to what is left
  useEffect(() => {
    if (sel.dk !== dk) return;
    const keep = sel.keys.filter((k) => byKey.has(k));
    if (keep.length !== sel.keys.length) setSel(dk, keep);
  }, [byKey]);

  const selItems = () => { const s = deskSel.get(); return s.dk === dk ? s.keys.map((k) => latest.current.byKey.get(k)).filter(Boolean) : []; };
  const startRename = (key) => {
    const it = latest.current.byKey.get(key);
    if (!it || !isFileKey(key) || !it.path) return;
    setSel(dk, [key], key);
    deskRenaming.set(() => ({ dk, key, value: it.name }));
  };
  const commitRename = () => {
    const r = deskRenaming.get();
    deskRenaming.set(null);
    if (!r || r.dk !== dk) return;
    const it = latest.current.byKey.get(r.key);
    const to = it ? renameTarget(it.name, r.value) : null;
    if (!it || !to) return;
    fs.renameAsync(it.path, `${fs.parent(it.path)}/${to}`).then(() => {
      setDeskIconsPrefs({ cells: renamedCells(deskIconsPrefs().cells, it.name, to) });
      setSel(dk, [to], to);
      refreshDeskFolder();
    }, (e) => say(t('shell.deskIcons.renameFailed', { name: it.label, error: errorText(e) })));
  };

  // ---- pointer: icons ----
  const onIconDown = (key, ev) => {
    pressedDesk = true;
    const had = desktopFocus.get();
    setDesktopFocus(true);
    const r = deskRenaming.get();
    if (r && r.key !== key) commitRename();
    const s = deskSel.get();
    const cur = s.dk === dk ? s.keys : [];
    const it = byKey.get(key);
    slow.current.press({ key, t: lord.now(), x: ev.x, y: ev.y, button: ev.button, mods: !!(ev.shift || ev.alt || ev.ctrl || ev.meta), onName: !!ev.onName,
      focused: had, sole: cur.length === 1 && cur[0] === key, canRename: !!it && isFileKey(key) && !!it.path });
    if (ev.button === 2) { if (!cur.includes(key)) setSel(dk, [key], key); return; }
    let next;
    if (ev.meta || ev.ctrl) { next = cur.includes(key) ? cur.filter((k) => k !== key) : [...cur, key]; setSel(dk, next, key); }
    else if (ev.shift && s.dk === dk && s.anchor) { next = rangeKeys(layout.order, s.anchor, key); setSel(dk, next); }
    else { next = cur.includes(key) ? cur : [key]; setSel(dk, next, key); }
    // plain: a click without a drag on one of several selected icons leaves it alone selected at the release (as Files)
    if (ev.button === 0) press.current = { kind: 'icon', lead: key, keys: next.includes(key) ? next : [key], x: ev.x, y: ev.y, moving: false,
      plain: !(ev.meta || ev.ctrl || ev.shift) };
  };
  const onIconOpen = (key) => {
    slow.current.cancel();
    const keys = deskSel.get().dk === dk && deskSel.get().keys.includes(key) ? deskSel.get().keys : [key];
    for (const k of keys.slice(0, 16)) openItem(byKey.get(k));
  };

  // ---- pointer: empty space ----
  const onEmptyDown = (ev) => {
    pressedDesk = true;
    setDesktopFocus(true);
    if (deskRenaming.get()) commitRename();
    slow.current.cancel();
    if (ev.button !== 0) return;
    const s = deskSel.get();
    const base = new Set(s.dk === dk ? s.keys : []);
    const mode = modeOf(ev);
    press.current = { kind: 'band', x: ev.x, y: ev.y, base, mode, moving: false };
    if (mode === 'replace') setSel(dk, [], null);
  };

  // pointer moves and releases (the session's: a drag may leave the desktop)
  useEffect(() => {
    const bandGate = frameGate((r) => {
      deskBand.set(() => (r ? { dk, ...r } : null));
      const p = press.current;
      if (!r || !p || p.kind !== 'band') return;
      const lay = latest.current.layout;
      const hits = hitPaths(r, lay.placed.map((x) => ({ path: x.key, x: x.x, y: x.y, w: x.w, h: x.h })));
      const next = combine(p.base, hits, p.mode);
      const s = deskSel.get();
      if (!(s.dk === dk && sameSet(new Set(s.keys), next))) setSel(dk, [...next]);
    });
    const dragGate = frameGate((d) => deskIconDrag.set(() => d));
    // the ghost and what the release would do, from the pointer's last event: again when ⌥ or Shift changes with the pointer
    // still, and when it gets known which disk a folder is on
    const showDrag = () => {
      const p = press.current;
      const e = p && p.moving && p.last;
      if (!e) return;
      // over a LordOS app that takes files, or a Linux window that agreed to: the ghost shows a +
      const tg = dropTargetOf(e.target, isDeskRoot);
      const takes = !!p.paths.length && (tg.kind === 'app' || (tg.kind === 'none' && p.linux && !!wayland.dragTaken()));
      tellOver(tg.kind === 'app' && p.paths.length ? tg.over : null, p.paths, { alt: e.alt });
      let over = null;                                   // the desktop under the pointer (not a window above it)
      if (tg.kind === 'desk') for (const [k, x] of mounted) if (x.root === tg.root) over = k;
      const act = p.paths.length ? fns.current.actionAt(p, e, p.linux ? wayland.dragTaken() || '' : '').act : null;
      dragGate.push({ dk, keys: p.keys, paths: p.paths, lead: p.lead, x: e.x, y: e.y, dx: e.x - p.x, dy: e.y - p.y, takes, copy: !!act && act.do === 'transfer' && !act.move, over });
    };
    const modKey = (e) => {
      const l = press.current && press.current.last;
      if (!l || (e.key !== 'Alt' && e.key !== 'Shift')) return;
      l[e.key === 'Alt' ? 'alt' : 'shift'] = !!e.down;
      showDrag();
    };
    const offDown = addListener('keydown', modKey), offKeyUp = addListener('keyup', modKey);
    const offMove = addListener('pointermove', (e) => {
      slow.current.move(e.x, e.y);
      const p = press.current;
      if (!p) return;
      if (!p.moving && Math.abs(e.x - p.x) + Math.abs(e.y - p.y) < DRAG_MIN) return;
      if (p.kind === 'band') { p.moving = true; bandGate.push(bandRectOf({ x: p.x, y: p.y }, { x: e.x, y: e.y })); return; }
      if (!p.moving) {
        // the drag starts: its files (never a launcher or a place) go with it, so a Linux window it goes over is offered
        // them as text/uri-list by lord-server (docs/WAYLAND.md, "Drag and drop")
        const { byKey: bk } = latest.current;
        p.paths = p.keys.map((k) => bk.get(k)).filter((it) => it && isFileKey(it.key) && it.path).map((it) => it.path);
        p.linux = p.paths.length ? !!wayland.dragFiles(p.paths) : false;
        p.plan = fs.dragPlan(() => { if (press.current === p) showDrag(); });
        p.plan.start(p.paths);
      }
      p.moving = true;
      p.last = { target: e.target, x: e.x, y: e.y, alt: !!e.alt, shift: !!e.shift };
      showDrag();
    });
    const offUp = addListener('pointerup', (e) => {
      const p = press.current;
      press.current = null;
      const at = slow.current.release({ t: lord.now(), x: e.x, y: e.y });
      if (at != null) setTimeout(() => { const k = slow.current.due(lord.now()); if (k) fns.current.startRename(k); }, Math.max(0, at - lord.now()) + 5);
      if (!p) { fns.current.linuxRelease(e); return; }
      if (p.kind === 'band') { bandGate.cancel(); deskBand.set(null); return; }
      dragGate.cancel();
      deskIconDrag.set(null);
      tellOver(null);
      if (!p.moving) { if (p.plain && p.keys.length > 1) setSel(dk, [p.lead], p.lead); return; }
      // what a Linux window under the pointer agreed to, read before the drag is ended (lord-server already dropped there)
      const taken = p.linux ? wayland.dragTaken() || '' : '';
      if (p.linux) wayland.endDrag();
      fns.current.dropIcons(p, e, taken);
    });
    return () => {
      offMove(); offUp(); offDown(); offKeyUp();
      const p = press.current;
      if (p && p.linux) wayland.endDrag();                // unmounted mid-drag: nothing is left offered
      press.current = null;
      tellOver(null);
    };
  }, [dk]);

  // icons released after a drag (deskiconsmodel.js deskDropAction): onto a folder icon (moved there on the same disk,
  // copied from another; ⌥ copies, Shift moves: sdk/dragmodel.js), onto the
  // Trash place or the Dock's Trash, onto a cell of a desktop (arranged by hand: they stay there, on another display
  // too), into Files (a node with dropPath, the same way), onto a LordOS app that takes files (its
  // onFilesDrop), onto a Linux window (already dropped there by lord-server), or elsewhere (the theme's onDrop)
  // what a release at the event's place does: also asked while dragging, for the +
  const actionAt = (p, e, taken) => {
    const { byKey: bk } = latest.current;
    const items = p.keys.map((k) => bk.get(k)).filter(Boolean);
    let tg = dropTargetOf(e.target, isDeskRoot);
    let m = null, mdk = null;
    if (tg.kind === 'desk') {
      for (const [k, x] of mounted) if (x.root === tg.root) { m = x; mdk = k; }
      if (!m) tg = { kind: 'none' };
    } else if (!e.target && !taken) {
      // no node under the release (a test, a gap): the desktop whose area holds the point
      for (const [k, x] of mounted) {
        const a = x.area;
        if (e.x >= a.x && e.x < a.x + a.w && e.y >= a.y && e.y < a.y + a.h) { m = x; mdk = k; tg = { kind: 'desk', root: x.root }; }
      }
    }
    const pr = deskIconsPrefs();
    const act = deskDropAction({ items, target: tg, hit: m ? itemAt(m, e.x, e.y, p.keys) : null, dk: mdk, fromDk: dk,
      arrange: pr.arrange, displayMode: pr.display, plan: (paths, dir) => p.plan.plan(paths, dir, { alt: !!e.alt, shift: !!e.shift }), taken });
    return { act, items, m, mdk, pr };
  };
  const dropIcons = (p, e, taken) => {
    const { act, items, m, mdk, pr } = actionAt(p, e, taken);
    switch (act.do) {
      case 'trash':
        trashItems(items.filter((it) => (it.launcher && act.launchers.includes(it.launcher)) || (it.path && act.paths.includes(it.path))));
        return;
      case 'transfer': {
        let errs;
        try { errs = transfer(act.paths, act.dir, act.move, act.dir === deskFolder.get().dir ? [...namesIn()] : undefined); } catch (err) { errs = [errorText(err)]; }
        if (errs.length) say(t('shell.deskIcons.dropFailed', { error: errs.slice(0, 3).join('; ') }));
        return;
      }
      case 'cells': {
        const cell = nearestCellToPoint(m.grid, e.x, e.y);
        if (cell) setDeskIconsPrefs({ cells: withCells(pr.cells, dk, dropMoves(m.grid, m.obstacles, m.layout, p.keys, p.lead, cell), Date.now()) });
        return;
      }
      case 'cross': {
        // to another display: they live there now (their cells here are forgotten)
        const cell = nearestCellToPoint(m.grid, e.x, e.y);
        if (cell) setDeskIconsPrefs({ cells: movedAcross(pr.cells, dk, mdk, crossMoves(m.grid, m.obstacles, m.layout, p.keys, cell), Date.now()) });
        return;
      }
      case 'app':
        try { act.fn(act.paths, { alt: !!e.alt, x: e.x, y: e.y }); } catch (err) { console.warn('desktop icons drop:', err); }
        return;
      case 'appsOnly': say(t('shell.deskIcons.appsOnlyHere')); return;
      case 'hook':
        if (typeof onDrop === 'function') {
          onDrop({ paths: items.filter((it) => isFileKey(it.key) && it.path).map((it) => it.path), keys: p.keys,
            launchers: items.filter((it) => it.launcher).map((it) => it.launcher), x: e.x, y: e.y, alt: !!e.alt, shift: !!e.shift });
        }
        return;
      default:                                             // 'linux' (lord-server dropped them), 'none' (they spring back)
    }
  };

  // A Linux app's files (a Thunderbird message, a Chromium download, a GTK file chooser's selection) released over this
  // desktop: claimed at the release (wayland.takeDrop: only the UI's handling of that very release may claim it) and
  // copied, never moved, into the folder icon under the pointer or the Desktop folder, made on the first drop. The
  // source may lie outside the home (Thunderbird's /tmp/dnd_file/…): lord.fs.copy takes only a regular file there
  // (fsops_resolve_copy_source). Over the Trash place it is not claimed, so the drop is cancelled.
  const linuxRelease = (e) => {
    const tg = dropTargetOf(e.target, isDeskRoot);
    if (tg.kind !== 'desk' || tg.root !== rootRef.current || !rootRef.current) return;
    const m = mounted.get(dk);
    const dir = linuxDropDir(m ? itemAt(m, e.x, e.y) : null, deskFolder.get().dir);
    if (dir === null) return;
    wayland.takeDrop((paths) => { dropInto(paths, dir || null, false); });
  };

  const fns = useRef(null);
  fns.current = { startRename, dropIcons, actionAt, linuxRelease };

  // ---- keyboard (while the desktop has it and this display holds the selection, or the main one when none does) ----
  useEffect(() => addListener('keydown', (e) => {
    if (!desktopFocus.get() || hasTextFocus() || shellHasKeyboard()) return;
    const s = deskSel.get();
    if (s.dk ? s.dk !== dk : !isMain) return;
    if (deskRenaming.get() || menu) return;
    slow.current.cancel();
    const { layout: lay, byKey: bk, grid: g } = latest.current;
    const mod = e.meta || e.ctrl;
    const b = (e.base || e.char || '').toLowerCase();
    const cur = s.dk === dk ? s.keys : [];
    const first = cur.length ? cur[cur.length - 1] : null;
    if (e.meta && e.ctrl) return;                       // ❖⌃… belongs to the shell
    if (mod && e.shift && b === 'n') { newFolderOn(dk, null); return; }
    if (mod && b === 'c') { const ps = selItems().filter((it) => isFileKey(it.key) && it.path).map((it) => it.path); if (ps.length) copyFiles(ps); return; }
    if (mod && b === 'x') { const ps = selItems().filter((it) => isFileKey(it.key) && it.path).map((it) => it.path); if (ps.length) cutFiles(ps); return; }
    if (e.ctrl && b === 'v') { pasteOnDesktop(); return; }
    if (mod && b === 'a') { setSel(dk, lay.order, lay.order[0] || null); return; }
    if (mod && b === 'd') { duplicateItems(selItems()); return; }
    if ((mod && e.key === 'ArrowDown') || (mod && b === 'o')) { for (const it of selItems().slice(0, 16)) openItem(it); return; }
    if ((mod && (e.key === 'Backspace' || e.key === 'Delete')) || e.key === 'Delete') { trashItems(selItems()); return; }
    if ((e.key === 'Enter' || (e.key === 'F2' && !mod && !e.alt && !e.shift)) && cur.length === 1) {
      const it = bk.get(cur[0]);
      if (it && isFileKey(it.key)) startRename(it.key); else if (e.key === 'Enter') openItem(it);
      return;
    }
    if (e.key === 'Escape') { setSel(dk, [], null); return; }
    if (['ArrowUp', 'ArrowDown', 'ArrowLeft', 'ArrowRight', 'Home', 'End'].includes(e.key)) {
      const to = keyTarget(lay, first, e.key, g.rtl);
      if (!to) return;
      if (e.shift && s.anchor && s.dk === dk) setSel(dk, rangeKeys(lay.order, s.anchor, to));
      else setSel(dk, [to], to);
      return;
    }
    if (e.char && !mod && !e.alt && e.char.trim()) {
      const now = Date.now();
      const txt = (now - typed.current.at < TYPE_AHEAD_MS ? typed.current.text : '') + e.char.toLowerCase();
      typed.current = { text: txt, at: now };
      const hit = typeAheadTarget(lay.order, (k) => bk.get(k)?.label || '', txt, first);
      if (hit) setSel(dk, [hit], hit);
    }
  }), [dk, isMain, menu]);

  // ---- menus ----
  const cellAt = (x, y) => cellAtPoint(grid, x, y);
  const emptyMenu = (x, y) => {
    const cell = cellAt(x, y);
    const own = typeof menuItems === 'function' ? (menuItems({ x, y, display }) || []) : [];
    const wall = onChangeWallpaper === null ? [] : [{ label: t('shell.deskIcons.changeWallpaper'),
      onClick: () => (onChangeWallpaper ? onChangeWallpaper() : wm.open('settings', { args: { section: 'wallpaper', nonce: Date.now() } })) }];
    return [
      ...desktopIconsMenuItems({ display, x, y, cell, onNewFolder: () => newFolderOn(dk, cell), onPaste: () => pasteOnDesktop() }),
      ...(own.length ? ['-', ...own] : []),
      '-',
      ...wall,
      { label: t('shell.deskIcons.settings'), onClick: () => (onDesktopSettings ? onDesktopSettings() : wm.open('settings', { args: { section: 'dock', nonce: Date.now() } })) },
    ];
  };
  const itemMenu = (key) => {
    const it = byKey.get(key);
    if (!it) return [];
    const s = deskSel.get();
    const group = (s.dk === dk && s.keys.includes(key) ? s.keys : [key]).map((k) => byKey.get(k)).filter(Boolean);
    const files = group.filter((x) => isFileKey(x.key) && x.path);
    const open = { label: t('files.menu.open'), onClick: () => group.slice(0, 16).forEach(openItem) };
    if (it.place === 'trash') {
      // final, as the Dock's and Files' "Empty Trash…" is (sdk/trashmenumodel.js): never an AI agent's click or key
      return [open, '-', { label: t('shell.trash.empty'), final: true, disabled: !trash.full, onClick: () => setAskEmpty(true) }];
    }
    if (it.place === 'home') return [open];
    if (it.place === 'drive' || it.place === 'network') {
      return [open, '-', { label: t(it.place === 'drive' ? 'shell.deskIcons.eject' : 'shell.deskIcons.disconnect'), onClick: () => releaseVolume(it) }];
    }
    if (it.launcher && group.length === 1) {
      return [open,
        ...(typeof onShowInLauncher === 'function' ? [{ label: t('shell.deskIcons.showInLauncher'), onClick: () => onShowInLauncher(it.launcher) }] : []),
        '-', { label: t('shell.deskIcons.removeFromDesktop'), onClick: () => removeFromDesktop([it.launcher]) }];
    }
    const single = group.length === 1 && isFileKey(it.key);
    return [
      open,
      ...(single ? [{ label: t('shell.deskIcons.showInFiles'), onClick: () => revealPath(it.path) }] : []),
      ...(single && it.app ? [{ label: t('shell.deskIcons.addAsLauncher'), onClick: () => {
        const r = addToDesktop(it.app);
        if (r.full) { say(t('shell.deskIcons.full')); return; }
        setAskTrashFile(it);
      } }] : []),
      '-',
      ...(single ? [{ label: t('files.menu.rename'), hint: 'F2', onClick: () => startRename(it.key) }] : []),
      { label: t('files.menu.copy'), hint: '❖C', disabled: !files.length, onClick: () => copyFiles(files.map((x) => x.path)) },
      { label: t('files.menu.cut'), hint: '❖X', disabled: !files.length, onClick: () => cutFiles(files.map((x) => x.path)) },
      { label: t('files.menu.duplicate'), hint: '❖D', disabled: !files.length, onClick: () => duplicateItems(files) },
      '-',
      group.some((x) => x.launcher) && !files.length
        ? { label: t('shell.deskIcons.removeFromDesktop'), onClick: () => trashItems(group) }
        : { label: t('files.menu.trash'), hint: '❖⌫', onClick: () => trashItems(group) },
    ];
  };
  const openMenu = (x, y, items) => setMenu({ x, y, items });

  const r = renaming && renaming.dk === dk ? renaming : null;
  const z = sizeOf(prefs.size);
  const font = L.font || z.font;
  const drag = useStore(deskIconDrag);
  const dragging = drag && drag.dk === dk ? new Set(drag.keys) : null;
  const dropHotKey = useMemo(() => {
    if (!drag || (drag.over !== undefined && drag.over !== dk)) return null;
    const hit = layout.placed.find((p) => drag.x >= p.x && drag.x < p.x + p.w && drag.y >= p.y && drag.y < p.y + p.h);
    const it = hit ? byKey.get(hit.key) : null;
    return it && !drag.keys.includes(it.key) && (it.dir || it.place) ? it.key : null;
  }, [drag, layout, byKey]);

  return (
    <>
      <View ref={rootRef} onMouseDown={onEmptyDown} onMouseDownCapture={() => { pressedDesk = true; }}
        onContextMenu={(e) => { openMenu(e.x, e.y, emptyMenu(e.x, e.y)); }}
        onWheel={(e) => { if (!e.ctrl || (e.precise && !e.notches)) return; e.stopPropagation(); setDeskIconsPrefs({ size: stepSize(prefs.size, e.deltaY < 0 ? 1 : -1) }); }}
        {...(dropPath && folder.dir ? { dropPath: folder.dir } : {})}
        style={{ position: 'absolute', left: area.x, top: area.y, width: area.w, height: area.h }}>
        {layout.placed.map((p) => {
          const it = byKey.get(p.key);
          if (!it) return null;
          return (
            <DeskIcon key={p.key} it={it} x={p.x - area.x} y={p.y - area.y} w={p.w} h={p.h} icon={z.icon} font={font} L={L}
              selected={selected.has(p.key)} faded={!!dragging && dragging.has(p.key)} hot={dropHotKey === p.key}
              previews={prefs.previews} dark={th.mode !== 'light'} trashFull={it.place === 'trash' && trash.full} dropPath={dropPath}
              renaming={r && r.key === p.key ? r.value : null}
              onDown={onIconDown} onOpen={onIconOpen}
              onMenu={(key, e) => openMenu(e.x, e.y, itemMenu(key))}
              onRenameChange={(v) => deskRenaming.set((x) => (x ? { ...x, value: v } : x))}
              onRenameCommit={commitRename} onRenameCancel={() => deskRenaming.set(null)} />
          );
        })}
        {layout.more ? (
          <View onMouseDown={(e) => { e.stopPropagation(); pressedDesk = true; setDesktopFocus(true); }}
            onClick={() => { if (folder.dir) openFolder(folder.dir); }}
            style={{ position: 'absolute', left: layout.more.x - area.x + 6, top: layout.more.y - area.y + 6, width: layout.more.w - 12, height: layout.more.h - 12,
              borderRadius: L.iconRadius, backgroundColor: L.tileFill, alignItems: 'center', justifyContent: 'center', gap: 2, paddingHorizontal: 4 }}>
            <Text style={{ fontSize: Math.round(z.icon * 0.42), fontWeight: 700, color: L.tileText }}>{t('shell.deskIcons.more', { n: layout.more.count })}</Text>
            <Text style={{ fontSize: Math.max(10, font - 1), color: L.tileText, textAlign: 'center', numberOfLines: 2, textOverflow: 'ellipsis' }}>{t('shell.deskIcons.moreHint')}</Text>
          </View>
        ) : null}
        <Band dk={dk} area={area} L={L} />
      </View>
      {drag && drag.dk === dk ? <Ghost drag={drag} layout={layout} byKey={byKey} icon={z.icon} font={font} L={L} previews={prefs.previews} dark={th.mode !== 'light'} trashFull={trash.full} /> : null}
      {menu ? (
        // inside this display: near an edge it opens inwards, never onto the next monitor
        <Layer name="popover">
          <View style={{ position: 'absolute', left: display.x, top: display.y, width: display.w, height: display.h, pointerEvents: 'box-none' }}>
            <ContextMenu x={menu.x - display.x} y={menu.y - display.y} items={menu.items} bounds={{ w: display.w, h: display.h }} onClose={() => setMenu(null)} />
          </View>
        </Layer>
      ) : null}
      {askEmpty ? (
        <Layer name="modal">
          <ConfirmDialog title={t('shell.trash.confirmTitle')} detail={t('shell.trash.confirmDetail')} okLabel={t('shell.trash.empty')} cancelLabel={t('shell.trash.cancel')}
            destructive area={display} onCancel={() => setAskEmpty(false)} onOk={() => { setAskEmpty(false); emptyTrash(); }} />
        </Layer>
      ) : null}
      {askTrashFile ? (
        <Layer name="modal">
          <ConfirmDialog title={t('shell.deskIcons.trashOriginal')} detail={t('shell.deskIcons.trashOriginalDetail', { name: askTrashFile.label })}
            okLabel={t('files.menu.trash')} cancelLabel={t('shell.deskIcons.keepFile')} area={display}
            onCancel={() => setAskTrashFile(null)} onOk={() => { const it = askTrashFile; setAskTrashFile(null); trashItems([it]); }} />
        </Layer>
      ) : null}
      {asking && isMain ? (
        <Layer name="modal">
          <ConfirmDialog title={t('files.confirm.pasteFrom', { count: asking.ask.count, app: asking.ask.from || t('files.confirm.pasteAnotherApp') })}
            detail={[...asking.ask.names.map((n) => displayName(n)), ...(asking.ask.more ? [t('files.confirm.pasteMore', { count: asking.ask.more })] : [])].join('\n')}
            okLabel={t('files.menu.paste')} cancelLabel={t('shell.trash.cancel')} cautious area={display}
            onCancel={() => pasteAsking.set(null)} onOk={() => { const a = pasteAsking.get(); pasteAsking.set(null); if (a) paste(a.dir, [...namesIn()], a.plan); }} />
        </Layer>
      ) : null}
    </>
  );
}

function releaseVolume(it) {
  if (it.fs === 'fuse.rclone') { try { lan.disconnect(it.path); } catch (e) { say(errorText(e)); } return; }
  const r = isShare(it) ? { action: 'share-unmount', name: it.path } : diskRelease(disks.list(), it.path);
  if (!r) return;
  admin.run(r.action, r.name, null, { quiet: true }).then(() => say(t(r.action === 'disk-eject' ? 'disks.ejected' : 'disks.unmounted')), (e) => say(e.message));
}

// the rubber band: its own component, so a pointer move redraws only it
function Band({ dk, area, L }) {
  const b = useStore(deskBand);
  if (!b || b.dk !== dk) return null;
  return <View style={{ position: 'absolute', left: b.x - area.x, top: b.y - area.y, width: b.w, height: b.h, backgroundColor: L.bandFill, border: `1px solid ${L.bandBorder}`, pointerEvents: 'none' }} />;
}

// the icons being dragged, following the pointer
function Ghost({ drag, layout, byKey, icon, font, L, previews, dark, trashFull }) {
  return (
    <Layer name="drag">
      <View style={{ position: 'absolute', left: drag.dx, top: drag.dy, width: 0, height: 0, opacity: 0.7, pointerEvents: 'none' }}>
        {layout.placed.filter((p) => drag.keys.includes(p.key)).slice(0, 24).map((p) => {
          const it = byKey.get(p.key);
          return it ? (
            <View key={p.key} style={{ position: 'absolute', left: p.x, top: p.y, width: p.w, height: p.h, alignItems: 'center', paddingTop: 6 }}>
              <ItemGlyph it={it} size={icon} previews={previews} dark={dark} trashFull={trashFull} />
              <Text style={{ marginTop: 4, fontSize: font, color: L.label, textShadow: L.labelShadow, textAlign: 'center', numberOfLines: 1, textOverflow: 'ellipsis', maxWidth: p.w - 8 }}>{it.label}</Text>
            </View>
          ) : null;
        })}
      </View>
      {drag.takes || drag.copy ? (
        // a window that takes the files, or a release that copies: a + by the pointer, as Files' ghost
        <View style={{ position: 'absolute', left: drag.x + 14, top: drag.y + 12, width: 18, height: 18, borderRadius: 9, backgroundColor: '#30d158',
          alignItems: 'center', justifyContent: 'center', pointerEvents: 'none' }}>
          <Text style={{ fontSize: 13, fontWeight: 700, color: '#ffffff', lineHeight: 13 }}>+</Text>
        </View>
      ) : null}
    </Layer>
  );
}

function ItemGlyph({ it, size, previews, dark, trashFull }) {
  if (it.place) return <DesktopPlaceIcon place={it.place} size={size} full={it.place === 'trash' && trashFull} disk={it.disk} />;
  if ((it.launcher || it.app) && it.Icon) {
    const I = it.Icon;
    return (
      <View style={{ width: size, height: size }}>
        <I size={size} />
        {it.app ? <ShortcutBadge size={size} /> : null}
      </View>
    );
  }
  if (it.entry) {
    return (
      <View style={{ width: size, height: size }}>
        <EntryIcon e={it.entry} size={size} dark={dark} thumb={previews} />
        {it.entry.link ? <ShortcutBadge size={size} /> : null}
      </View>
    );
  }
  return <View style={{ width: size, height: size }} />;
}
// the small arrow of a link and of a .desktop shown as its installed app
function ShortcutBadge({ size }) {
  const s = Math.max(10, Math.round(size * 0.3));
  return (
    <View style={{ position: 'absolute', left: 0, bottom: 0, width: s, height: s, borderRadius: 3, backgroundColor: '#ffffff', border: '1px solid rgba(0,0,0,0.25)', alignItems: 'center', justifyContent: 'center', direction: 'ltr' }}>
      <Text style={{ fontSize: Math.round(s * 0.8), color: '#1c1c1f', fontWeight: 700 }}>↗</Text>
    </View>
  );
}

const DeskIcon = memo(function DeskIcon({ it, x, y, w, h, icon, font, L, selected, faded, hot, previews, dark, trashFull, dropPath, renaming,
  onDown, onOpen, onMenu, onRenameChange, onRenameCommit, onRenameCancel }) {
  const [hover, setHover] = useState(false);
  const lines = selected ? SELECTED_LINES : 2;
  const takesDrop = dropPath && ((it.dir && it.path) || (it.place && it.place !== 'trash' && it.path));
  return (
    <View onMouseDown={(ev) => { ev.stopPropagation(); onDown(it.key, ev); }}
      onDoubleClick={(ev) => { ev.stopPropagation(); onOpen(it.key); }}
      onContextMenu={(ev) => { ev.stopPropagation(); onMenu(it.key, ev); }}
      onMouseEnter={() => setHover(true)} onMouseLeave={() => setHover(false)}
      {...(takesDrop ? { dropPath: it.path } : dropPath && it.place === 'trash' ? { dropTrash: true } : {})}
      style={{ position: 'absolute', left: x, top: y, width: w, minHeight: h, alignItems: 'center', paddingTop: 6, opacity: faded ? 0.45 : 1,
        ...(selected ? { zIndex: 2 } : null) }}>
      <View style={{ padding: 3, borderRadius: L.iconRadius, backgroundColor: hot ? L.dropFill : selected ? L.iconSel : hover ? L.hover : 'transparent' }}>
        <ItemGlyph it={it} size={icon} previews={previews} dark={dark} trashFull={trashFull} />
      </View>
      {renaming != null ? (
        <View onMouseDown={(ev) => ev.stopPropagation()} style={{ marginTop: 3, width: Math.max(w + 24, 120), height: 22 }}>
          <TextInput autoFocus selectAll select={renameSelection(renaming, !!it.dir)} value={renaming} onChange={onRenameChange} onSubmit={onRenameCommit} onCancel={onRenameCancel}
            onKeyDown={(k) => { if (k.key !== 'Tab' || k.ctrl || k.alt || k.meta) return false; onRenameCommit(); return true; }}
            style={{ height: 22, paddingHorizontal: 4 }} size={font} />
        </View>
      ) : (
        <View onMouseDown={(ev) => { ev.onName = true; }}
          style={{ marginTop: 3, maxWidth: w - 6, paddingHorizontal: 4, paddingVertical: 1, borderRadius: L.selRadius, backgroundColor: selected ? L.selFill : 'transparent' }}>
          <Text style={{ fontSize: font, lineHeight: Math.round(font * 1.3), color: selected ? L.labelSel : L.label, textShadow: selected ? undefined : L.labelShadow,
            textAlign: 'center', whiteSpace: 'normal', overflow: 'hidden', numberOfLines: lines, textOverflow: 'ellipsis', maxHeight: lines * Math.round(font * 1.3) }}>{it.label}</Text>
        </View>
      )}
    </View>
  );
});
