// deskicons.js — the runtime of the desktop's icons (docs/drafts/DESKTOP-ICONS.md): which folder is the Desktop
// folder, its listing kept up to date, the places, the launchers and the choices in settings.json. The rules are in
// sdk/deskiconsmodel.js (pure, node-tested); the component is sdk/deskicons.jsx.
//
//   deskTheme()                 { id, desktopIcons } of the running theme (its theme.json "desktopIcons", thememeta.js)
//   deskIconsPrefs() / useDeskIconsPrefs()   the effective choices for this theme (on, size, arrange, sortBy, places,
//                               display, previews, launchers, cells)
//   setDeskIconsPrefs(change, themeId?)      { on } and { places } apply to that theme only, the rest to every theme
//   deskFolder / useDeskFolder()             { dir, want, state, entries, error }: the folder shown (null when none),
//                               where it would be created, why it isn't shown ('ok' | 'missing' | 'home' | 'invalid' |
//                               'outside' | 'protected' | 'notDir' | 'pending'), its entries (lord.fs.listAsync's)
//   ensureDeskFolder()          the folder, created on the first drop, paste or New Folder (Promise → path | null)
//   refreshDeskFolder()         list again now (after the desktop's own operations; watching does the rest)
//   addToDesktop(id) / removeFromDesktop(ids)   launchers: typed launcher ids (sdk/dockmodel.js), never files
//   launcherIdOfApp(app)        a launcher app (useLauncherApps) → its typed id, or null
//
// Watching: lord.fs.watch(path, cb) → id and lord.fs.unwatch(id) (read-only inotify, coalesced, no names) on the folder
// and on ~/.config (user-dirs.dirs); where lord.fs.watch doesn't exist (an older lord-server), or refuses the folder (a
// network mount), the folder is listed again every POLL_MS while some desktop shows it. Nothing runs while no
// <DesktopIcons /> is mounted.
//
// Security (docs/drafts/DESKTOP-ICONS.md §6): the folder must resolve inside the home or the user's disks, never be the
// home itself nor a protected or hidden folder; nothing listed is ever run; launchers are typed ids that launchApp
// alone opens; JS never writes a .desktop file.
import { useMemo } from 'react';
import { createStore, useStore } from './store.js';
import { settings } from './settings.js';
import * as fs from './fs.js';
import { parseDockId } from './dockmodel.js';
import { cleanThemeMeta } from './thememeta.js';
import { locale } from './i18n.js';
import { parseDesktopDir, desktopDirState, deskPrefsFor, deskPrefsPatch, addLauncher, removeLaunchers, pruneLaunchers } from './deskiconsmodel.js';

export const POLL_MS = 2000;

// ---- the theme and the choices ----
let themeOnce = null;
export function deskTheme() {
  if (themeOnce) return themeOnce;
  let out = { id: '', desktopIcons: null };
  try {
    const t = lord.themes.list().find((x) => x.current);
    if (t) {
      let meta = {};
      try { meta = t.meta ? JSON.parse(t.meta) : {}; } catch (e) { meta = {}; }
      out = { id: t.id, desktopIcons: cleanThemeMeta(meta).desktopIcons };
    }
  } catch (e) { /* no lord.themes (an isolated app, a test) */ }
  themeOnce = out;                       // a theme switch starts a new JS context
  return out;
}
export const deskIconsPrefs = (theme = deskTheme()) => deskPrefsFor(settings.get().desktopIcons, theme, parseDockId);
export function useDeskIconsPrefs(theme = deskTheme()) {
  const raw = useStore(settings, (s) => s.desktopIcons);
  return useMemo(() => deskPrefsFor(raw, theme, parseDockId), [raw, theme]);
}
export function setDeskIconsPrefs(change, themeId = deskTheme().id) {
  settings.set({ desktopIcons: deskPrefsPatch(settings.get().desktopIcons, themeId, change, parseDockId) });
}

// ---- launchers ----
// → { added, full }
export function addToDesktop(id) {
  const r = addLauncher(deskIconsPrefs().launchers, id, parseDockId);
  if (r.added) setDeskIconsPrefs({ launchers: r.list });
  return { added: r.added, full: r.full };
}
export function removeFromDesktop(ids) {
  const list = removeLaunchers(deskIconsPrefs().launchers, ids, parseDockId);
  setDeskIconsPrefs({ launchers: list });
}
// installed now (isInstalled(id)): a launcher whose app went is hidden, and dropped after 30 days (deskiconsmodel.js)
export function pruneDeskLaunchers(isInstalled) {
  const r = pruneLaunchers(deskIconsPrefs().launchers, isInstalled, Date.now(), parseDockId);
  if (r.changed) setDeskIconsPrefs({ launchers: r.list });
  return r.shown;
}
// A launcher app object (useLauncherApps) → its typed id, the Dock's rule (sdk/dock.js dockIdOf), or null
export function launcherIdOfApp(a) {
  if (!a || typeof a !== 'object' || a.kind === 'machine') return null;
  const id = a.kind === 'linux' ? (a.desktopId ? `desktop:${a.desktopId}` : null)
    : a.kind === 'web' || a.kind === 'flatpak' ? a.id
      : a.package ? `lpk:${a.id}` : `app:${a.id}`;
  return id && parseDockId(id) ? id : null;
}

// ---- the Desktop folder ----
export const deskFolder = createStore({ dir: null, want: null, state: 'pending', entries: [], error: null });
export const useDeskFolder = () => useStore(deskFolder);

const normPath = (p) => {
  const out = [];
  for (const s of String(p).split('/')) {
    if (!s || s === '.') continue;
    if (s === '..') out.pop(); else out.push(s);
  }
  return `/${out.join('/')}`;
};
const statOrNull = (p) => fs.statAsync(p).then((st) => st || null, () => null);

// Where the Desktop folder is and whether it may be shown: { dir, want, state }
export async function resolveDeskFolder() {
  let home = '';
  try { home = fs.home(); } catch (e) { return { dir: null, want: null, state: 'invalid' }; }
  let conf = '';
  try { conf = fs.read('.config/user-dirs.dirs'); } catch (e) { conf = ''; }
  const p = parseDesktopDir(conf, home);
  if (p.none) return { dir: null, want: null, state: p.none === 'home' ? 'home' : 'invalid' };
  let real = p.path;
  let st = await statOrNull(real);
  // the folder itself a link: followed once, to where it points; a chain of links isn't
  if (st && st.link) {
    const tgt = typeof st.target === 'string' ? st.target : '';
    if (!tgt) return { dir: null, want: null, state: 'invalid' };
    real = normPath(tgt.startsWith('/') ? tgt : `${fs.parent(p.path)}/${tgt}`);
    st = await statOrNull(real);
    if (st && st.link) return { dir: null, want: null, state: 'invalid' };
  }
  const state = desktopDirState(real, st, home);
  return { dir: state === 'ok' ? real : null, want: state === 'missing' && !st && real === p.path ? p.path : null, state };
}

// The folder, made on the first drop, paste or New Folder (only the one user-dirs.dirs names, in the home); null when
// there can't be one.
export async function ensureDeskFolder() {
  const f = deskFolder.get();
  if (f.dir) return f.dir;
  if (!f.want) return null;
  try { await fs.mkdirAsync(f.want); } catch (e) { return null; }
  await reload(true);
  return deskFolder.get().dir;
}

let users = 0, folderWatch = null, confWatch = null, pollTimer = 0, listing = null, again = false;
const watchApi = () => (typeof lord !== 'undefined' && lord.fs && typeof lord.fs.watch === 'function' && typeof lord.fs.unwatch === 'function' ? lord.fs : null);
function unwatch(id) { const w = watchApi(); if (w && id != null) { try { w.unwatch(id); } catch (e) { /* gone */ } } }
function watch(path, fn) {
  const w = watchApi();
  if (!w) return null;
  try { return w.watch(path, fn); } catch (e) { return null; }       // refused (a network mount, too many): polling
}

const entryKey = (e) => `${e.name}\u0000${e.dir ? 1 : 0}${e.link ? 1 : 0}${e.locked ? 1 : 0}\u0000${e.mtime || 0}\u0000${e.size || 0}`;
const sameListing = (a, b) => a.length === b.length && a.every((e, i) => entryKey(e) === entryKey(b[i]));
function setFolder(patch) { deskFolder.set((s) => ({ ...s, ...patch })); }
// List the folder (one listing at a time; one more if asked meanwhile)
function relist() {
  const dir = deskFolder.get().dir;
  if (!dir) {
    const cur = deskFolder.get();
    if (cur.entries.length || cur.error) setFolder({ entries: [], error: null });
    return Promise.resolve();
  }
  if (listing) { again = true; return listing; }
  listing = fs.listAsync(dir).then(
    (entries) => {
      const cur = deskFolder.get();
      if (cur.dir !== dir) return;
      const list = Array.isArray(entries) ? entries : [];
      // the same listing (a poll, a change in a file the desktop doesn't show): nothing is drawn again
      if (!cur.error && sameListing(cur.entries, list)) return;
      setFolder({ entries: list, error: null });
    },
    (e) => { if (deskFolder.get().dir === dir) setFolder({ entries: [], error: e && (e.code || e.message) ? (e.code || e.message) : 'error' }); },
  ).finally(() => {
    listing = null;
    if (again) { again = false; relist(); }
  });
  return listing;
}
// where the folder is, asked again; listed again when it changed (or always, unless onlyMoved)
async function reload(force, onlyMoved = false) {
  const r = await resolveDeskFolder();
  const cur = deskFolder.get();
  const moved = force || r.dir !== cur.dir || r.state !== cur.state || r.want !== cur.want;
  if (moved) {
    if (r.state !== 'ok' && r.state !== 'missing' && r.state !== cur.state) console.log(`desktop icons: no Desktop folder shown (${r.state})`);
    setFolder({ ...r, entries: r.dir === cur.dir ? cur.entries : [] });
    rewatch();
  }
  return moved || !onlyMoved ? relist() : undefined;
}
function rewatch() {
  unwatch(folderWatch);
  folderWatch = null;
  clearInterval(pollTimer);
  pollTimer = 0;
  if (!users) return;
  const dir = deskFolder.get().dir;
  // an overflow, or the folder itself removed or moved: where it is is asked again; any other change: listed again
  if (dir) folderWatch = watch(dir, (ev) => { if (ev && (ev.overflow || ev.gone)) reload(true); else relist(); });
  // no watch (an older lord-server, a share, no folder yet): listed again every POLL_MS, and where the folder is asked
  // again with it while it can't be watched
  if (!folderWatch || confWatch == null) {
    pollTimer = setInterval(() => {
      if (!folderWatch) reload(false);                   // asked where it is, and listed
      else reload(false, true);                          // the folder is watched: only where it is
    }, POLL_MS);
  }
}
export const refreshDeskFolder = () => (users ? relist() : Promise.resolve());

// Kept while any <DesktopIcons /> is mounted (a count): the first starts resolving, listing and watching, the last stops.
let offLocale = null;
export function holdDeskFolder() {
  if (!users++) {
    let home = '';
    try { home = fs.home(); } catch (e) { home = ''; }
    // ~/.config: user-dirs.dirs changed (Settings → Language renamed the folders, xdg-user-dirs-update ran)
    confWatch = home ? watch(`${home}/.config`, () => reload(false, true)) : null;
    offLocale = locale.subscribe(() => reload(false, true));
    reload(true);
  }
  return () => {
    if (--users) return;
    unwatch(folderWatch); unwatch(confWatch);
    folderWatch = null; confWatch = null;
    clearInterval(pollTimer); pollTimer = 0;
    if (offLocale) { offLocale(); offLocale = null; }
  };
}
