// dock.js — Dock and taskbar: pinned apps, windows grouped by app, the right-click menu, dragging
// to add, reorder and remove, and the Trash. Every theme uses it; each one draws it its own way.
//
//   const entries = useDockEntries(['files', 'terminal'], { launcher: { Icon } })   // the theme's defaults
//   // entry = { id, kind, name, Icon, windows: [window…], pinned, running, opening, focused, attention, locked, movable }
//   dockActivate(entry)        // click: opens the app or brings up its window (with "Minimize on click", #427: also
//                              // minimizes the app in front and brings it back); dockActivate(entry, { toggle: false })
//                              // for what isn't a click on the item (a menu's Open, a shortcut): never minimizes
//   dockMenu(entry)            // items for the context menu: [{ label, onClick, checked, submenu, header } | '-']
//   dock.pin(id, index) · dock.move(id, index) · dock.unpin(id) · dock.reset()
//
// Pinned items are typed ids (sdk/dockmodel.js): "app:files", "lpk:<id>", "desktop:<desktop id>",
// "web:<web app>", "flatpak:<Flatpak id>" and "shell:launcher". The methods also take a plain launcher id ("files", "desktop:firefox").
// A web app's windows (lordos-web.<app>.<profile>, docs/WEBAPPS.md) group under its "web:<app>" item, whose
// menu opens its other profiles ("New window: Work").
// The Trash is always last; Files, Settings and the launcher can't be removed but move like any
// other app (docs/DOCK.md, "Rules").
//
// An app can add its own items to the menu (the Terminal: New Window, New Tab…):
//   registerDockMenu('terminal', (entry) => [{ label: '…', onClick }])
// and quick actions at the top of it (Settings: one per section), from its module or its manifest
// ("dockActions": [{ id, label: 'i18n.key', args }]); choosing one opens the app with those args:
//   registerDockActions('settings', () => [{ id: 'network', label: 'settings.section.network', args: { section: 'network' } }])
// and decide what a click on its Dock item does while it has windows (Machines: its library when only machines are open):
//   registerDockActivate('machines', (entry) => true when it handled the click, false for the usual)
import { LOADING_APP as ANDROID_LOADING } from './android.js';
import { createElement as h } from 'react';
import { useEffect, useMemo } from 'react';
import { addListener } from '@lordos/runtime';
import { settings, useSettings } from './settings.js';
import { createStore, useStore } from './store.js';
import { useWindows, wm, windowMenuTitle, windowAccent, appIdOf, getApp, windows, setDisplayAssignment, isLiveSystem, activeDesktop, onActiveDesktop } from './windows.js';
import { pickWindow } from './desktopmodel.js';
import { runningTheme } from './runningtheme.js';
import { desktopSuffix } from './desktops.js';
import { cleanWindowLabel } from './windowlistmodel.js';
import { windowProfile } from './browserprofiles.js';
import { screen, onScreenChange, displayFor } from '@lordos/runtime';
import { useLauncherApps, launchApp, windowLinuxApp, shortAppName, windowAppName, LetterIcon, windowIcon } from './apps.js';
import { t, locale } from './i18n.js';
import { webAppOfWindow, webAppEntry, webRunning, launchWebApp, webBadges } from './webapps.js';
import { profileMenu, webDockId, webPrefs, dockBadge, badgeTotal, badgeLabel, parseWindowAppId } from './webappsmodel.js';
import { errorText } from './errors.js';
import { notify } from './notify.js';
import { restoredIds } from './sessionrestore.jsx';
import { loginItems } from './loginonce.js';
import * as fs from './fs.js';
import { formatBytes } from './system.js';
import { openingApps, openingWindows } from './launching.js';
import { openingIcon } from './openingicon.js';
import { trashMenuItems } from './trashmenumodel.js';
import { defaultOpenerId } from './defaults.js';
import {
  parseDockId, toTypedId, normalizePinned, ensureItems, moveItem, pinItem, unpinItem, isLocked, isMovable, cleanActions,
  LAUNCHER, LOCKED, FIRST, withDefaultBrowser, dockClickAction, dockHideMode, dockHideSettings, dockCovered, DOCK_HIDE_MODES, dockSizes, dockBadgeMetrics, dockTipLeft,
  DOCK_SIZE_MIN, DOCK_SIZE_MAX, DOCK_MAGNIFY_MAX, withoutLoginApp, recentsOn, nextRecents,
} from './dockmodel.js';

export { LAUNCHER as DOCK_LAUNCHER, dockHideSettings, DOCK_HIDE_MODES, DOCK_SIZE_MIN, DOCK_SIZE_MAX, DOCK_MAGNIFY_MAX, dockBadgeMetrics, dockTipLeft };

const menuProviders = new Map();
export function registerDockMenu(appId, fn) { menuProviders.set(appId, fn); return () => menuProviders.delete(appId); }
const actionProviders = new Map();
export function registerDockActions(appId, fn) { actionProviders.set(appId, fn); return () => actionProviders.delete(appId); }
const activateProviders = new Map();
export function registerDockActivate(appId, fn) { activateProviders.set(appId, fn); return () => activateProviders.delete(appId); }

// ---- ids ----

// What an old untyped id is now: a package or a LordOS app (null if unknown).
const classify = (id) => { const a = getApp(id); return !a || a.builtin ? null : a.package ? 'lpk' : 'app'; };

// A launcher app object or any id → its typed Dock id (null if it can't be pinned).
export function dockIdOf(x) {
  if (x && typeof x === 'object') {
    if (x.kind === 'machine') return null;          // a machine's guest app (sdk/guestappsmodel.js): never pinned
    if (x.kind === 'linux') return x.desktopId ? `desktop:${x.desktopId}` : null;
    if (x.kind === 'web' || x.kind === 'flatpak') return toTypedId(x.id);
    return toTypedId(x.package ? `lpk:${x.id}` : `app:${x.id}`);
  }
  return toTypedId(String(x ?? ''), classify);
}
// The kinds launchApp knows by their typed id ("desktop:firefox", "web:mail", "flatpak:org.gnome.Calculator").
const OUTSIDE = ['desktop', 'web', 'flatpak'];
// Typed id → the id launchApp knows ("files", "desktop:firefox"); null for the launcher.
const launcherKey = (id) => {
  const p = parseDockId(id);
  if (!p || p.kind === 'shell') return null;
  return OUTSIDE.includes(p.kind) ? `${p.kind}:${p.key}` : p.key;
};

// ---- pinned (in ~/.config/lordos/settings.json → dockPinned) ----

let themeDefaults = [FIRST, LAUNCHER];
const dockOpened = new Map();         // running unpinned and pinned groups, in the order they opened
let shownFn = () => true;            // which pinned ids the Dock shows (installed), from the last render
const fromSettings = () => {
  const raw = settings.get().dockPinned;
  const base = raw == null ? themeDefaults : normalizePinned(raw, classify).list;
  return ensureItems(base, LOCKED, themeDefaults);
};
const save = (list) => settings.set({ dockPinned: list });

export const dock = {
  pinned: fromSettings,
  isPinned: (id) => fromSettings().includes(dockIdOf(id)),
  canRemove: (id) => { const d = dockIdOf(id); return !!d && !isLocked(d); },
  canMove: (id) => { const d = dockIdOf(id); return !!d && isMovable(d); },
  // index: position among the items the Dock shows (0: the first one)
  pin(id, index) {
    const d = dockIdOf(id);
    if (!d) return false;
    const cur = fromSettings(), next = pinItem(cur, d, index, shownFn);
    if (next !== cur) save(next);
    return true;
  },
  move(id, index) {
    const d = dockIdOf(id), cur = fromSettings();
    const next = d ? moveItem(cur, d, index, shownFn) : cur;
    if (next !== cur) save(next);
    return next !== cur;
  },
  unpin(id) {
    const d = dockIdOf(id), cur = fromSettings();
    const next = d ? unpinItem(cur, d) : cur;
    if (next !== cur) save(next);
    return next !== cur;
  },
  // the theme's defaults again (Files first; the locked items present)
  reset: () => settings.set({ dockPinned: null }),
};

// ---- Dock and taskbar preferences (Settings → Desktop & Dock) ----
// Stored in settings.json. Left and right are physical sides of the screen, even with a
// right-to-left language.
export const DOCK_DEFAULTS = {
  dockPosition: 'bottom',     // 'bottom' | 'left' | 'right' (Flow theme)
  dockSize: 54,               // px of each icon (20–80: DOCK_SIZE_MIN/MAX in dockmodel.js)
  dockMagnify: true,          // magnification
  dockMagnifySize: 86,        // px of the largest icon when magnified (more than dockSize)
  dockAutohide: false,        // hides and comes back when the edge is touched
  dockIntellihide: false,     // with dockAutohide: hides only while a window covers it (dockmodel.js, #46)
  dockRecents: false,        // remembers and shows the last apps used, here and in Classic's Start menu (dockmodel.js recentsOn: the default follows the theme)
  dockMinimized: false,      // (GitHub #314, 0.8.10) minimized windows get their own section next to the Trash; off:
                             // a window minimizes into its app's icon, as always
  dockClickMinimize: false,  // (GitHub #427, 0.8.10.3) a click on the item of the app in front minimizes its windows and
                             // another brings them back (dockmodel.js dockClickAction); off: a click only brings it up
  taskbarPosition: 'bottom',  // 'bottom' | 'top' | 'left' | 'right' (Classic theme)
};
export function dockPrefs(s = settings.get()) {
  const p = { ...DOCK_DEFAULTS };
  for (const k of Object.keys(DOCK_DEFAULTS)) if (s[k] !== undefined && s[k] !== null) p[k] = s[k];
  if (!['bottom', 'left', 'right'].includes(p.dockPosition)) p.dockPosition = 'bottom';
  if (!['bottom', 'top', 'left', 'right'].includes(p.taskbarPosition)) p.taskbarPosition = 'bottom';
  Object.assign(p, dockSizes(p.dockSize, p.dockMagnifySize));
  p.dockRecents = recentsOn(s, runningTheme().id) === true;
  p.dockAutohide = p.dockAutohide === true;
  p.dockIntellihide = p.dockIntellihide === true;
  p.dockMinimized = p.dockMinimized === true;
  p.dockClickMinimize = p.dockClickMinimize === true;
  p.dockHide = dockHideMode(p);   // 'never' | 'overlap' | 'always'
  return p;
}

// Does a window on the showing desktop cover rect ({ x0, y0, x1, y1 }: where the Dock is when shown)?
// Redraws the caller when windows open, close, move or change desktop. Off: always false, no work.
export function useDockCovered(rect, on = true) {
  const list = useStore(windows);
  const active = useStore(activeDesktop);
  return on && dockCovered(list, active, rect, { frameOf: wm.frame, displayOf: (w) => displayFor(w) });
}

// Recently used apps (the Dock's and Classic's Start menu's): each app that opens a window moves to the front. Only while
// the switch is on (dockmodel.js recentsOn); off, the saved list is emptied, whoever wrote it.
const isShell = () => typeof lord !== 'undefined' && typeof lord.appId !== 'string' && typeof lord.greeter === 'undefined';
function saveRecents(fresh) {
  if (!isShell()) return;
  const cur = settings.get().dockRecentApps || [];
  const next = nextRecents(cur, fresh, recentsOn(settings.get(), runningTheme().id));
  if (next.join('\n') !== cur.join('\n')) settings.set({ dockRecentApps: next });
}
settings.subscribe(() => { if ((settings.get().dockRecentApps || []).length) saveRecents([]); });
if (isShell()) setTimeout(() => saveRecents([]), 0);
let openIds = new Set();
windows.subscribe(() => {
  const now = new Set();
  for (const w of windows.get()) if (!(getApp(w.id)?.builtin && !String(w.id).startsWith('linux#'))) now.add(launcherIdOf(w));
  const came = [...now].filter((id) => !openIds.has(id));
  openIds = now;
  openingWindows([...now], came);          // what was being opened has its window now (launching.js)
  const fresh = came.filter((id) => !id.startsWith('linux:') && !id.startsWith('vm:'));
  if (!fresh.length) return;
  saveRecents(fresh);
});

// Which launcher app a window belongs to: its LordOS app, or the Linux app from its .desktop.
export function launcherIdOf(w) {
  // a guest's window (Machines' apps mode): one icon per app of that machine, never a launcher entry of this computer
  if (w.args?.guest) return `vm:${w.args.guest.mid || ''}:${w.args.guest.key || w.args.guest.app || w.id}`;
  // the loading window while Android starts (sdk/android.js) is under its Android app's own entry
  if (w.app === ANDROID_LOADING && w.args?.desktopId) return `desktop:${w.args.desktopId}`;
  if (!String(w.id).startsWith('linux#')) return appIdOf(w.id);
  const web = webAppOfWindow(w);
  if (web) return `web:${web.entry.id}`;            // every profile's windows under the app
  const appId = w.args?.appId || '';
  if (w.args?.pkg && appId && (getApp(appId)?.package || getApp(appId)?.isolated)) return appId;   // isolated app (.lpk or built-in): grouped under its own entry
  const a = windowLinuxApp(appId);
  return a ? a.id : `linux:${appId || w.id}`;
}
// The Dock entry a window belongs to (a typed id, or "linux:…" for a window with no .desktop).
export function dockIdOfWindow(w) {
  // a web app with "Each profile has its own Dock icon": a profile other than the first on an icon of its own
  const web = String(w.id).startsWith('linux#') ? webAppOfWindow(w) : null;
  if (web) return webDockId(web.entry, web.profile, webPrefs(settings.get(), web.entry.id).dockPerProfile);
  const k = launcherIdOf(w);
  return k.startsWith('linux:') || k.startsWith('vm:') ? k : dockIdOf(k) || k;
}

// opts.recents: how many recent apps (neither pinned nor open) are appended at the end, with recent: true.
// opts.launcher: { Icon } draws the app launcher as a Dock item (without it, the theme has its own
// button and the launcher item is left out).
export function useDockEntries(defaults = [], opts = {}) {
  const [s] = useSettings();
  const badges = useStore(webBadges);
  const opening = useStore(openingApps);
  const { windows: wins, focused } = useWindows();
  const apps = useLauncherApps();
  // the browser links open in (sysopen.js) joins the defaults; looked up again only when the installed apps change.
  // A Dock the person arranged keeps its own list (fromSettings: settings.dockPinned)
  const fresh = s.dockPinned == null;
  const browser = useMemo(() => {
    if (!fresh) return null;
    try { return defaultOpenerId('x-scheme-handler/https'); } catch (e) { return null; }
  }, [apps, fresh]);
  let typedDefaults = [FIRST, ...defaults.map((d) => dockIdOf(d)).filter(Boolean)].filter((x, i, a) => a.indexOf(x) === i);
  if (!typedDefaults.includes(LAUNCHER)) typedDefaults.splice(1, 0, LAUNCHER);
  typedDefaults = withDefaultBrowser(typedDefaults, browser);
  themeDefaults = typedDefaults;
  const byId = new Map(apps.map((a) => [a.id, a]));
  const appFor = (id) => {
    const p = parseDockId(id);
    if (!p) return null;
    if (OUTSIDE.includes(p.kind)) return byId.get(`${p.kind}:${p.key}`) || null;
    const a = byId.get(p.key);
    if (!a || a.kind === 'linux' || a.kind === 'flatpak') return null;
    return (p.kind === 'lpk') === !!a.package ? a : null;
  };
  const shown = (id) => (id === LAUNCHER ? !!opts.launcher : !!appFor(id));
  shownFn = shown;
  const pinned = fromSettings();
  // an older settings file (untyped ids, a locked item missing) is rewritten once
  useEffect(() => {
    const raw = s.dockPinned;
    if (raw != null && JSON.stringify(raw) !== JSON.stringify(pinned)) save(pinned);
  }, [JSON.stringify(s.dockPinned)]);
  const groups = new Map();
  for (const w of wins) {
    if (getApp(w.id)?.builtin && !String(w.id).startsWith('linux#')) continue;
    if (w.args?.notice) continue;          // a browser's own notification popup (sdk/wayland.js) is no app in the Dock
    if (w.args?.skipTaskbar) continue;     // an X window that asks for no taskbar entry (_NET_WM_STATE_SKIP_TASKBAR)
    const k = dockIdOfWindow(w);
    if (!groups.has(k)) groups.set(k, []);
    groups.get(k).push(w);
  }
  const isOpening = (id, ws) => !ws.length && !!opening[launcherKey(id)];
  const iconOf = (id, a, ws) => a?.Icon || (ws[0] ? windowIcon(ws[0], getApp) : ({ size }) => h(LetterIcon, { size, name: id }));
  const entry = (id, a, ws) => ({
    id, kind: parseDockId(id)?.kind || 'linux', launcherId: launcherKey(id),
    name: (a?.kind === 'linux' ? shortAppName(a) : a?.name) || (ws[0] ? windowAppName(ws[0]) : '') || id,
    // started, and no window yet (launching.js): its icon says so in every style
    opening: isOpening(id, ws), Icon: isOpening(id, ws) ? openingIcon(iconOf(id, a, ws)) : iconOf(id, a, ws),
    windows: ws, pinned: pinned.includes(id), running: ws.length > 0, focused: ws.some((w) => w.id === focused), app: a,
    attention: ws.some((w) => w.attention && w.id !== focused),   // a window asked to come forward (xdg-activation)
    locked: isLocked(id), movable: isMovable(id),
    // a web app's unread count (SetBadge): the app's sum, or a profile's on its own icon ('' when none or turned off)
    badge: dockBadge(badges, id, (app) => webPrefs(s, app), (app, p) => groups.has(`linux:lordos-web.${app}.${p}`)),
  });
  const out = [];
  for (const id of pinned) {
    if (id === LAUNCHER) {
      if (opts.launcher) out.push({ id, kind: 'shell', launcher: true, name: t('shell.menu.apps'), Icon: opts.launcher.Icon, windows: [],
        pinned: true, running: false, focused: false, locked: true, movable: true, onOpen: opts.launcher.onOpen });
      continue;
    }
    const a = appFor(id);
    if (!a) continue;                          // pinned but uninstalled: hidden, keeps its place
    out.push(entry(id, a, groups.get(id) || []));
  }
  // an unpinned app keeps its place in the order it opened: wins is the stacking order, which every raise changes
  for (const id of dockOpened.keys()) if (!groups.has(id)) dockOpened.delete(id);
  for (const id of groups.keys()) if (!dockOpened.has(id)) dockOpened.set(id, true);
  for (const id of dockOpened.keys()) if (!pinned.includes(id)) out.push(entry(id, appFor(id), groups.get(id)));
  // an app being opened that isn't pinned: where its window will put it, after the running ones
  for (const k of Object.keys(opening)) {
    const id = dockIdOf(k), a = id && appFor(id);
    if (a && !out.some((e) => e.id === id)) out.push(entry(id, a, []));
  }
  if (opts.recents) {
    const have = new Set(out.map((e) => e.id));
    const rec = (s.dockRecentApps || []).map((x) => dockIdOf(x)).filter((x) => x && !have.has(x) && appFor(x)).slice(0, opts.recents);
    for (const id of rec) out.push({ ...entry(id, appFor(id), []), recent: true });
  }
  return out;
}

// Opens a Dock item through the existing safe paths only: wm.open / launchPackage(id) /
// lord.apps.launch(desktop id), all inside launchApp. No other way to run anything.
export function launchDockItem(id) {
  const p = parseDockId(id);
  if (!p || p.kind === 'shell') return false;
  if (OUTSIDE.includes(p.kind)) return launchApp(`${p.kind}:${p.key}`);
  const a = getApp(p.key);
  if (!a || a.builtin || (p.kind === 'lpk') !== !!a.package) return false;
  return launchApp(p.key);
}

// Click on the icon: with no windows it opens the app; with windows it brings up the most recent one (if it
// was already in front and there are several, it moves to the next, like ❖`). A window on this desktop
// comes first; with none here it jumps to the desktop of the app's latest window. A window that asked for
// attention (xdg-activation) comes before all of them.
// With Settings → Desktop & Dock → "Minimize on click" (GitHub #427, off by default), a click on the app in front
// minimizes all its windows on this desktop instead of moving to the next one, and a click on an app whose windows here
// are all minimized brings back the ones that click minimized (dockmodel.js dockClickAction). Only wm.minimize and
// wm.focus, the paths the window buttons and the switcher use, so LordOS apps, isolated apps and Linux windows take the
// same path and every guard of it still applies. opts.toggle: false for callers
// that aren't a click on the item (the menu's Open, keyboard shortcuts): they only bring the app up.
// Only in a theme whose theme.json lists "dockClickMinimize" in "supports" (Flow, Classic, Luna, Cube; a community theme
// that opts in): the switch shows only there, so a theme where it is hidden never minimizes on a click.
const clickMinimized = new Map();   // entry id → the window ids its last minimizing click hid
export const dockClickMinimizeOn = () => dockPrefs().dockClickMinimize && (runningTheme().supports || []).includes('dockClickMinimize');
export function dockActivate(e, opts = {}) {
  if (e.launcher) { e.onOpen?.(); return; }
  if (!e.windows.length) { if (!launchDockItem(e.id) && e.launcherId) launchApp(e.launcherId); return; }
  const top = wm.focused();
  const wants = e.windows.find((w) => w.attention);
  const act = opts.toggle === false || wants ? null
    : dockClickAction(e.windows, { on: dockClickMinimizeOn(), focused: top, active: activeDesktop.get(), remembered: clickMinimized.get(e.id) });
  if (act?.action === 'minimize') { clickMinimized.set(e.id, act.ids); for (const id of act.ids) wm.minimize(id); return; }
  if (act?.action === 'restore') { clickMinimized.delete(e.id); for (const id of act.ids) wm.focus(id); return; }
  const own = parseDockId(e.id);
  const custom = own?.kind === 'app' ? activateProviders.get(own.key) : null;
  try { if (custom && custom(e)) return; } catch (err) { /* the usual click */ }
  if (wants) { wm.focus(wants.id); return; }
  const here = e.windows.filter(onActiveDesktop);
  const idx = here.findIndex((w) => w.id === top);
  const next = idx >= 0 && here.length > 1 ? here[(idx + here.length - 1) % here.length] : pickWindow(e.windows, activeDesktop.get());
  wm.focus(next.id);
}

// Quits an app: every window of its Dock entry closes, and each close guard still applies (it can
// keep a window with unsaved changes open). An isolated app (its own process) is asked through
// the broker, so its process closes its own windows and then ends.
export function quitApp(wins) {
  const iso = wins.find((w) => w.args?.pkg && w.args?.appId);
  if (iso && typeof lord !== 'undefined' && lord.broker && typeof lord.broker.quit === 'function' && lord.broker.quit(iso.args.appId)) return;
  for (const w of [...wins]) wm.close(w.id);
}

// ❖Q quits the app in front (sdk/shortcuts.js: only in the session, an isolated app never receives ❖Q).
export function quitFrontApp() {
  const top = wm.get(wm.focused());
  if (!top) return;
  const key = launcherIdOf(top);
  quitApp(windows.get().filter((w) => launcherIdOf(w) === key));
}

// ---- quick actions ----

// Can the session hand args and «new window» to an isolated built-in app's process?
const isolatedArgs = () => typeof lord !== 'undefined' && !!lord.broker && typeof lord.broker.openArgs === 'function';

// The quick actions of a Dock item: a LordOS app's (manifest "dockActions" + registerDockActions),
// or a Linux app's desktop actions (Actions= in its .desktop, run by lord.apps.launchAction).
export function dockQuickActions(e) {
  const p = parseDockId(e.id);
  if (!p) return [];
  if (p.kind === 'desktop') {
    if (typeof lord === 'undefined' || typeof lord.apps?.actions !== 'function') return [];
    let list = [];
    try { list = lord.apps.actions(p.key, locale.get().lang) || []; } catch (err) { list = []; }
    return list.filter((a) => a && a.id && a.name).map((a) => ({ label: a.name, onClick: () => lord.apps.launchAction(p.key, a.id) }));
  }
  // a web app: a window of each of its other profiles (the click opens the first one)
  if (p.kind === 'web') {
    return profileMenu(webAppEntry(p.key), webRunning()).map((r) => ({
      // an action, never a choice: no check mark (only the window list marks the window in front)
      label: t('webapps.dock.newWindow', { profile: r.name }),
      onClick: () => { try { launchWebApp(p.key, r.profile); } catch (err) { notify({ app: 'settings', title: errorText(err) }); } },
    }));
  }
  if (p.kind !== 'app') return [];                          // .lpk: launchPackage takes no arguments
  const app = getApp(p.key);
  // an isolated built-in app (its own process) gets the action's args through the session
  // (sdk/packages.js isolatedApp → lord.broker.openArgs)
  if (!app || (app.isolated && !isolatedArgs())) return [];
  let fromModule = [];
  try { fromModule = actionProviders.get(p.key)?.() || []; } catch (err) { fromModule = []; }
  return cleanActions([...(Array.isArray(app.dockActions) ? app.dockActions : []), ...fromModule]).map((a) => ({
    label: t(a.label),
    onClick: () => wm.open(p.key, { args: { ...a.args, action: a.id }, new: a.new }),
  }));
}

// ---- the menu ----

// One menu item per window of an app, the most recent first (the Dock's window list; Workspaces' bar reuses it):
// its title as the app set it, cleaned for a one-line label (sdk/windowlistmodel.js: no control or bidi-override
// characters, at most WINDOW_LABEL_MAX), the window in front checked, a web app's profile colour as a dot and its unread
// count, "–" for a minimized one. A click brings that window forward (wm.focus restores a minimized one).
export function appWindowItems(wins, name = '', top = wm.focused()) {
  return [...wins].reverse().map((w) => {
    // a web app's window: "<title> — <profile>", the profile's color as a dot and its own unread count
    const own = parseWindowAppId(w.args?.appId || '');
    const count = own && w.args?.web && webPrefs(settings.get(), own.app).badge ? badgeLabel(badgeTotal(webBadges.get(), own.app, own.profile)) : '';
    const hint = [count, w.minimized ? '–' : ''].filter(Boolean).join(' ');
    // a browser window LordOS launched for a profile: that profile's name and colour (sdk/browserprofiles.js)
    const prof = windowProfile(w, launcherIdOf(w));
    const title = cleanWindowLabel(windowMenuTitle(w)) || name;
    return { id: w.id, label: `${prof ? `${title} · ${prof.name}` : title}${desktopSuffix(w)}`, checked: w.id === top, dot: windowAccent(w) || prof?.color || null, hint, minimized: !!w.minimized,
      onClick: () => wm.focus(w.id) };
  });
}


export function dockMenu(e, opts = {}) {
  if (e.launcher) return [{ label: t('shell.dock.open'), onClick: () => e.onOpen?.() }];
  const top = wm.focused();
  const items = [];
  const quick = dockQuickActions(e);
  if (quick.length) items.push(...quick, '-');
  if (e.windows.length) items.push(...appWindowItems(e.windows, e.name, top), '-');
  const p = parseDockId(e.id);
  const appKey = p && p.kind === 'app' ? p.key : null;
  const custom = appKey && menuProviders.get(appKey) ? menuProviders.get(appKey)(e) : null;
  if (custom && custom.length) items.push(...custom, '-');
  else if (e.windows.length && p && p.kind !== 'web' && !(appKey && getApp(appKey)?.singleWindow)) {
    const iso = appKey && getApp(appKey)?.isolated;
    items.push({ label: t('shell.dock.newWindow'), onClick: () => (appKey && (!iso || isolatedArgs()) ? wm.open(appKey, { new: true }) : launchDockItem(e.id)) }, '-');
  }
  if (p) {
    const options = [];
    if (!dock.isPinned(e.id)) options.push({ label: opts.keepLabel || t('shell.dock.keep'), onClick: () => dock.pin(e.id) });
    else if (!isLocked(e.id)) options.push({ label: opts.removeLabel || t('shell.dock.remove'), onClick: () => dock.unpin(e.id) });
    // where the app lives, when Files can open it (a .lpk's folder; a .desktop of the user's own)
    if (p.kind === 'lpk' && getApp(p.key)?.dir) options.push({ label: t('shell.dock.showInFiles'), onClick: () => wm.open('files', { args: { path: getApp(p.key).dir } }) });
    if (p.kind === 'desktop' && e.app?.user) options.push({ label: t('shell.dock.showInFiles'), onClick: () => wm.open('files', { args: { path: '~/.local/share/applications' } }) });
    // Open at Login (0.8.5): started through the same safe path as a Dock click, once per session
    if (p.kind !== 'shell') {
      const on = loginApps().includes(e.id);
      options.push({ label: t('shell.dock.openAtLogin'), checked: on, onClick: () => settings.set({ loginApps: on ? withoutLoginApp(loginApps(), e.id) : [...loginApps(), e.id] }) });
    }
    // Assign to a display (0.8.5): its new windows open there; by the display's connector (two monitors
    // of the same model share a name), kept across boots
    if (screen.displays.length > 1 && e.launcherId) {
      const cur = assignedDisplay((settings.get().appDisplays || {})[e.launcherId]);
      const set = (name) => { const m = { ...(settings.get().appDisplays || {}) }; if (name) m[e.launcherId] = name; else delete m[e.launcherId]; settings.set({ appDisplays: m }); };
      options.push('-', { label: t('shell.dock.assignTo'), disabled: true });
      screen.displays.forEach((d, i) => options.push({ label: t('shell.dock.assignDisplay', { n: i + 1, name: d.name || '' }).trim(), checked: cur === d, onClick: () => set(displayKey(d)) }));
      options.push({ label: t('shell.dock.assignNone'), checked: !cur, onClick: () => set('') });
    }
    if (options.length) items.push({ label: t('shell.dock.options'), submenu: options }, '-');
  }
  if (e.windows.length) {
    items.push(
      { label: t('shell.dock.showAll'), onClick: () => { for (const w of e.windows) wm.focus(w.id); } },
      { label: t('shell.dock.hide'), onClick: () => { for (const w of e.windows) wm.minimize(w.id); } },
      { label: t('shell.dock.quit'), onClick: () => quitApp(e.windows) },
    );
  } else items.push({ label: t('shell.dock.open'), onClick: () => dockActivate(e, { toggle: false }) });
  while (items[items.length - 1] === '-') items.pop();
  return items;
}

// ---- the Trash (always the last Dock item) ----
// Full or empty, from ~/.local/share/Trash/files: a stat every 2 s while some Dock shows it (its
// mtime changes when something goes in or out), and whether any trash (disks' trashes too) holds
// something only when it changed or every 30 s, on lord-server's workers (fs.trashFull: never the
// whole list with every folder's size, which held the desktop for 13.7 s once, #291). Never a busy
// loop, and one question at a time.
export const trashState = createStore({ full: false });
let trashSubs = 0, trashTimer = 0, trashMtime = null, trashTicks = 0, trashAsking = false, trashAgain = false;
function trashCheck(force) {
  let m = 0;
  try { m = fs.stat(`${fs.home()}/.local/share/Trash/files`).mtime || 0; } catch (err) { m = 0; }
  if (!force && m === trashMtime && trashTicks++ % 15) return;
  trashMtime = m;
  if (trashAsking) { trashAgain = true; return; }
  trashAsking = true;
  const settle = (full) => {
    trashAsking = false;
    if (full !== trashState.get().full) { trashCounted = 0; trashState.set({ ...trashState.get(), full }); }
    if (trashAgain) { trashAgain = false; trashCheck(true); }
  };
  fs.trashFull().then((full) => settle(!!full), () => settle(false));
}
export function useTrash() {
  useEffect(() => {
    if (!trashSubs++) { trashCheck(true); trashTimer = setInterval(() => trashCheck(false), 2000); }
    return () => { if (!--trashSubs) clearInterval(trashTimer); };
  }, []);
  return useStore(trashState);
}
export const refreshTrash = () => trashCheck(true);
export const openTrash = () => wm.open('files', { args: { place: 'trash' } });
export function emptyTrash() { return fs.emptyTrashAsync().catch(() => 0).finally(() => { trashCheck(true); trashCounted = 0; }); }
// How much the home folder's Trash holds, for the Trash's menu (#303): { count, size }, counted on lord-server's
// workers (a listing and a du of ~/.local/share/Trash/files, never trashList(), which measured every folder on the
// interface's thread, #291). The disks' trashes aren't in it; trashFull() still says whether they hold something.
export function countTrash() {
  const dir = `${fs.home()}/.local/share/Trash/files`;
  return Promise.all([fs.listAsync(dir).catch(() => []), fs.duAsync(dir, 3000).catch(() => null)])
    .then(([list, du]) => ({ count: list.length, size: du && typeof du.size === 'number' ? du.size : null }));
}
// asked again when the menu opens, at most every 3 s; the answer goes into trashState (the menu draws again)
let trashCounted = 0;
function recountTrash() {
  const now = Date.now();
  if (now - trashCounted < 3000) return;
  trashCounted = now;
  countTrash().then((info) => { trashState.set({ ...trashState.get(), info }); }, () => {});
}
// Right-click on the Trash. onEmpty: the theme asks first (an in-app confirmation), then calls emptyTrash(). Put Back
// All and Trash Settings open Files, which asks and shows them (its own confirmation and settings).
export function trashMenu({ onEmpty }) {
  recountTrash();
  const st = trashState.get();
  const files = (args) => () => wm.open('files', { args: { place: 'trash', ...args, nonce: Date.now() } });
  return trashMenuItems({
    t, full: st.full, info: st.info || null, formatBytes,
    open: openTrash,
    openNew: () => wm.open('files', { new: true, args: { place: 'trash' } }), openNewLabel: t('shell.dock.newWindow'),
    empty: onEmpty, restoreAll: files({ ask: 'restoreAll' }), settings: files({ sheet: 'trashSettings' }),
  });
}

// ---- dragging (shared by the Dock and the taskbar) ----
// The theme starts a press with beginDockDrag on mouse down (an icon of the Dock, the app launcher
// or the start menu); past DRAG_START px it becomes a drag. The bar that accepts drops registers
// a target: hit(x, y) → { index } (a position among the shown pinned items) | { trash: true } | null,
// and near(x, y) → is the pointer still close to the bar. Several bars can register at once (Classic's
// taskbar on every display, 0.8.8.6): the first one hit takes the drop, and near is any of them. A Dock item taken more than about 60 px
// away and held there for REMOVE_HOLD ms shows the remove cue; releasing it then unpins it (a
// locked item springs back). dockDrag holds what is happening, for the theme to draw.
const DRAG_START = 6, REMOVE_HOLD = 350;
export const dockDrag = createStore(null);   // { id, Icon, x, y, source, over, out, removing, removable }
export const dockPoof = createStore(null);   // { x, y, Icon, t0 }: the removal animation, drawn by the theme
let press = null, holdTimer = 0, endedAt = 0;
const targets = new Set();
export function registerDockTarget(tg) { targets.add(tg); return () => { targets.delete(tg); }; }
const hitTarget = (x, y) => { for (const tg of targets) { const r = tg.hit(x, y); if (r) return r; } return null; };
const nearTarget = (x, y) => { for (const tg of targets) if (tg.near(x, y)) return true; return false; };
// true just after a drag ended (the click that follows a release must not open the app)
export const dockDragJustEnded = () => Date.now() - endedAt < 250;

export function beginDockDrag({ id, Icon, x, y, source = 'dock', onStart }) {
  const d = dockIdOf(id);
  if (!d) return;
  press = { id: d, Icon, x, y, source, onStart, started: false, outSince: 0 };
}
function dragState(x, y) {
  const over = hitTarget(x, y);
  const removable = press.source === 'dock' && dock.isPinned(press.id) && !isLocked(press.id);
  const out = press.source === 'dock' && !over && !nearTarget(x, y);
  if (out && !press.outSince) {
    press.outSince = Date.now();
    clearTimeout(holdTimer);
    holdTimer = setTimeout(() => { if (press?.started) dockDrag.set(dragState(press.lx, press.ly)); }, REMOVE_HOLD + 10);
  } else if (!out) press.outSince = 0;
  const removing = removable && out && Date.now() - press.outSince >= REMOVE_HOLD;
  return { id: press.id, Icon: press.Icon, x, y, source: press.source, over, out, removing, removable, movable: isMovable(press.id) };
}
addListener('pointermove', (e) => {
  if (!press) return;
  press.lx = e.x; press.ly = e.y;
  if (!press.started) {
    if (Math.hypot(e.x - press.x, e.y - press.y) < DRAG_START) return;
    press.started = true;
    press.onStart?.();
  }
  dockDrag.set(dragState(e.x, e.y));
});
addListener('pointerup', (e) => {
  const p = press;
  press = null;
  clearTimeout(holdTimer);
  if (!p || !p.started) return;
  endedAt = Date.now();
  const over = hitTarget(e.x, e.y);
  const st = dockDrag.get();
  dockDrag.set(null);
  if (over && over.trash) {
    if (p.source === 'dock' && dock.unpin(p.id)) dockPoof.set({ x: e.x, y: e.y, Icon: p.Icon, t0: Date.now() });
    return;
  }
  if (over && over.index != null) {
    if (p.source === 'dock' && dock.isPinned(p.id)) dock.move(p.id, over.index); else dock.pin(p.id, over.index);
    return;
  }
  if (p.source === 'dock' && st?.removing && dock.unpin(p.id)) dockPoof.set({ x: e.x, y: e.y, Icon: p.Icon, t0: Date.now() });
});
// Escape cancels a drag.
addListener('keydown', (e) => {
  if (e.key !== 'Escape' || !press) return;
  press = null;
  clearTimeout(holdTimer);
  if (dockDrag.get()) { endedAt = Date.now(); dockDrag.set(null); }
});

// ---- Open at Login and display assignments (0.8.5) ----
const loginApps = () => (Array.isArray(settings.get().loginApps) ? settings.get().loginApps : []);
// An assignment is the display's connector ("HDMI-A-1"); one saved before by name still works while
// that name belongs to a single display.
const displayKey = (d) => d.connector || d.name;
function assignedDisplay(v) {
  if (!v) return null;
  const byConn = screen.displays.find((x) => x.connector && x.connector === v);
  if (byConn) return byConn;
  const byName = screen.displays.filter((x) => x.name === v);
  return byName.length === 1 ? byName[0] : null;
}
setDisplayAssignment((key) => {
  const d = assignedDisplay((settings.get().appDisplays || {})[key]);
  return d ? d.id : null;
});
// once per session, a few seconds after it starts (never in the live system's first run, never in an
// isolated app's process), each through launchDockItem: the same safe paths as a Dock click. This runs at every
// theme switch too: loginonce.js gives each app only once until the session ends (QA 0.8.10.3 R3)
if (typeof lord !== 'undefined' && typeof lord.appId !== 'string' && typeof lord.greeter === 'undefined' && !isLiveSystem()) {
  setTimeout(() => {
    const next = loginItems('apps', loginApps());
    for (let id = next(); id; id = next()) {
      if (restoredIds.has(id) || !loginApps().includes(id)) continue;
      try { launchDockItem(id); } catch (e) { /* uninstalled */ }
    }
  }, 3000);
}
