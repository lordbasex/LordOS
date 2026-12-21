// windows.js — window manager for LordOS apps (independent of the theme).
// The theme decides how they look; the SDK decides which windows exist, their order and geometry.
//
// Each window has its own `id` and the `app` that shows it. An app can have several
// windows (wm.open('terminal', { new: true }) → id 'terminal#2'), a dynamic title
// (wm.setTitle), confirmation on close (wm.setCloseGuard) and its own menus (wm.setMenus)
// that the theme shows in its menu bar.
import { screen, onScreenChange, addListener, mainDisplay, displayAt, displayFor, shellHasKeyboard } from '@lordos/runtime';
import { createStore, useStore } from './store.js';
import { appName, t } from './i18n.js';
import { webAppOfWindow } from './webapps.js';
import { webWindowTitles, profileHex } from './webappsmodel.js';
import { SNAP_ZONES, snapRect, zoneAt, snapNext, dwellZone, SNAP_DWELL_MS, snapAllowed, ARRANGE_ZONES } from './snap.js';
import { protectOnOpen, protectOnReopen, protectPatch } from './protectmodel.js';
import { settings } from './settings.js';
import { agentInputNow } from './placemodel.js';
import { stableMenus, appMenuPlan, appMenuWire } from './appmenusmodel.js';
import { packAppIcon } from './appskins.jsx';
import { hiddenBars, withBarStrip, fullscreenBars } from './menubarmodel.js';
import { runningTheme } from './runningtheme.js';
import { FIRST_DESKTOP, onDesktop, visibleOn, mountedOn, focusedOn, keyboardWindow, windowHidden, addDesktop, removeDesktop, withName, moveDesktopTo, cleanLayer, outOfSight,
  isTransient, nextTransientId, homeOf, stripOrder, rehome, setTransientViews, MAX_TRANSIENT, cascadeSpot } from './desktopmodel.js';

export { SNAP_ZONES, snapRect };

let registry = new Map();
let builtins = [];
let themeApps = [];
let packageApps = [];
// Changes when an app is installed or removed (to redraw the app launcher).
export const appRegistry = createStore(0);
const rebuild = () => {
  // a style pack's app icons (appskins.jsx): each native app's icon draws the pack's when it has one
  for (const a of themeApps) if (a && a.Icon && !a.Icon.__packed) a.Icon = packAppIcon(a.id, a.Icon);
  registry = new Map([...themeApps, ...packageApps, ...builtins].map((a) => [a.id, a]));
  appRegistry.set((v) => v + 1);
};
// Work area of each display (docs/DISPLAYS.md): the theme gives a function display → rect (menu bar
// and Dock margins), or the main display's rect as before; other displays then use all of theirs.
let areaFn = null;
let area = { x: 0, y: 0, w: screen.width, h: screen.height };
let chrome = { w: 0, h: 0 };
// The display under the pointer: new windows open there.
const pointer = { x: -1, y: -1 };
addListener('pointermove', (e) => { pointer.x = e.x; pointer.y = e.y; });
addListener('pointerdown', (e) => { pointer.x = e.x; pointer.y = e.y; });
export function workAreaOf(d) {
  d = d || mainDisplay();
  if (areaFn) return areaFn(d);
  return d.main ? area : { x: d.x, y: d.y, w: d.w, h: d.h };
}
// The display under the pointer (the main one before the pointer moves): Classic opens the start menu there
// from the keyboard.
export const pointerDisplay = () => (pointer.x >= 0 ? displayAt(pointer.x, pointer.y) : mainDisplay());
// Work area of the display under the pointer (where a new window opens).
export const pointerWorkArea = () => workAreaOf(pointerDisplay());
// A bar that hides over a maximized window (Flow's menu bar, settings.menuBar.hide; sdk/menubarmodel.js). The theme
// says which strip of a display its bar gives up while hidden (configureWindows({ barStrip }): display → { edge, size },
// or null where there is no bar or it never hides). The work area above never changes for it: only a maximized
// window's frame takes the strip (maxAreaOf, used by wm.frame), so nothing else moves when a bar hides or returns.
// The SDK, not the theme, decides which bars are hidden now (hiddenBarIds): the capture indicator's corner pill
// (sdk/capturestatus.jsx) and the theme's bar both read it from here.
let barStripFn = null;
export function barStripOf(d) {
  if (!barStripFn) return null;
  let k = null;
  try { k = barStripFn(d || mainDisplay()); } catch (e) { k = null; }
  return k && k.size > 0 && ['top', 'bottom', 'left', 'right'].includes(k.edge) ? { edge: k.edge, size: k.size } : null;
}
export const maxAreaOf = (d) => withBarStrip(workAreaOf(d), barStripOf(d || mainDisplay()));
export function hiddenBarIds(list) {
  if (!barStripFn) return [];
  return hiddenBars(screen.displays, barStripOf, list || windows.get(), activeDesktop.get(), overviewShowing.get());
}
// (a hook) the ids of the displays whose bar is hidden now, joined by commas: redraws only when the answer changes
export function useHiddenBars() {
  useStore(settings, (s) => JSON.stringify([s && s.menuBar && s.menuBar.hide, s && s.menuBarAllDisplays]));
  useStore(activeDesktop);
  useStore(overviewShowing);
  return useStore(windows, (l) => hiddenBarIds(l).join(','));
}
// (full screen in its own desktop) The ids of the displays a full-screen desktop covers now: the desktop in view is a
// transient one and its window is there, so that display's bars (the menu bar, the Dock, a taskbar) hide and come back
// over it at their edge (sdk/barreveal.js useEdgeReveal; a theme that declares "fullscreenDesktops" does this). Empty in
// the Overview, which shows every bar, and for a window full screen in place (drawn above every bar anyway).
export function fullscreenBarIds(list) {
  return fullscreenBars(screen.displays, list || windows.get(), activeDesktop.get(), transientDesktops.get(), overviewShowing.get());
}
// (a hook) the same, joined by commas: redraws only when the answer changes
export function useFullscreenBars() {
  useStore(activeDesktop);
  useStore(overviewShowing);
  useStore(transientDesktops);
  return useStore(windows, (l) => fullscreenBarIds(l).join(','));
}
// The display an app's new windows open on: the one the user assigned it to in the Dock (Options ›
// Assign to, sdk/dock.js sets the hook), else the one under the pointer.
let assignHook = null;
export function setDisplayAssignment(fn) { assignHook = fn; }
export function openingArea(appKey) {
  const id = appKey && assignHook ? assignHook(appKey) : null;
  const d = id != null ? screen.displays.find((x) => x.id === id) : null;
  return workAreaOf(d || pointerDisplay());
}
export function assignedDisplayOf(appKey) {
  const id = appKey && assignHook ? assignHook(appKey) : null;
  return id != null ? screen.displays.find((x) => x.id === id) || null : null;
}
// Where an app was the last time (sdk/windowmemory.js)
let memory = null;
export function setWindowMemory(fn) { memory = fn; }
const areaOfWindow = (w) => workAreaOf(displayFor(w));
// Window id → the node of its frame inside WindowShell (the Desktops animation, sdk/desktops.js).
export const fxNodes = new Map();
// window id → the node of the app's content inside the theme's frame (AppHost): its area on screen, without the title
// bar (apps mode's guest side, sdk/guestwin.js)
export const appContentNodes = new Map();
// Window id → the corner radius its frame is drawn with (WindowShell's borderRadius; 0 when square):
// a window capture leaves the corners outside it transparent (apps/screenshots, issue #70).
export const frameRadii = new Map();
// Window id → the nodes of its sheets in a shell layer (a <Layer name="modal"> drawn inside the window's app; sdk/layers.js;
// an app's own sheets are <WindowSheet>s, inside the window): a window capture paints them over the window (issue #58).
const sheets = new Map();
// Session restore (sdk/sessionrestore.jsx): a new Linux window of a Dock id may have a saved place.
let linuxPlacement = null;
export function setLinuxPlacement(fn) { linuxPlacement = fn; }
export const placeLinuxWindow = (dockId) => (linuxPlacement ? linuxPlacement(dockId) : null);
let seq = 2;
const guards = new Map();
// Window id → { dirty, carry }: what a theme switch asks each LordOS app window (wm.setUnsavedWork; themecarrymodel.js)
const unsavedWork = new Map();
export const unsavedWorkOf = (id) => unsavedWork.get(id) || null;
// the windows that said something about their unsaved work (sdk/index.js carryAcrossRemount: a change of language)
export const unsavedWorkIds = () => [...unsavedWork.keys()];
// Called once just before a theme switch discards this JS context (themes.use): a store that saves itself a moment
// after the last change (Notes) writes now. Each runs on its own; one that throws doesn't stop the others.
const beforeSwitch = new Set();
export function onBeforeThemeSwitch(fn) { beforeSwitch.add(fn); return () => beforeSwitch.delete(fn); }
export function runBeforeThemeSwitch() { for (const fn of [...beforeSwitch]) { try { fn(); } catch (e) { console.error('before theme switch:', e); } } }

// State: list in the order the windows were brought forward (the last one is in front and has the keyboard). It is
// also the drawing order inside each layer: always-on-top windows (w.layer) are drawn over the rest (desktopmodel.js
// stackOrder; useWindows().mounted is already in that order).
export const windows = createStore([]);

// Desktops (docs/DESKTOPS.md, the rules are in desktopmodel.js): each window has w.desktop, and only
// the windows of activeDesktop show, take the front place and get the keyboard. All displays switch
// together. desktopList is the order on screen; sdk/desktops.js switches, persists and animates.
export const activeDesktop = createStore(FIRST_DESKTOP);

// The desktop itself has the keyboard (its icons, sdk/deskicons.jsx: a click on the wallpaper or an icon, Show Desktop).
// While it does no window is the focused one: wm.focused() is null, no window is drawn focused, and neither a LordOS
// app nor a Linux app gets keys (the compositor's keyboard focus goes as for a shell surface, sdk/wayland.js). Any
// window brought forward, clicked or opened takes it back. It gives nothing to anyone: it only takes the keys away
// from the windows.
export const desktopFocus = createStore(false);
// Counts wm.focus calls: each one is a window asked for, even one already in front (sdk/wayland.js tells lord-server again).
export const focusAsked = createStore(0);
let frontWhenTaken = null;
export function setDesktopFocus(on) {
  const v = !!on;
  if (v === desktopFocus.get()) return;
  frontWhenTaken = v ? focusedOn(windows.get(), activeDesktop.get())?.id ?? null : null;
  desktopFocus.set(v);
  windows.set((ws) => [...ws]);           // what reads wm.focused() from the windows' store looks again
}
// a window opened, raised or closed (a new front window), or the desktop in view changed: the desktop lets go
windows.subscribe(() => {
  if (!desktopFocus.get()) return;
  const top = focusedOn(windows.get(), activeDesktop.get())?.id ?? null;
  if (top !== frontWhenTaken) setDesktopFocus(false);
});
activeDesktop.subscribe(() => setDesktopFocus(false));
export const desktopList = createStore([FIRST_DESKTOP]);
// The names given to desktops: id → name, none for a desktop with its default name ("Desktop 2", by position).
export const desktopNames = createStore({});
export const onActiveDesktop = (w) => onDesktop(w, activeDesktop.get());
const desktopState = () => ({ list: desktopList.get(), active: activeDesktop.get() });
// The overview shows this desktop's minimized windows too (sdk/overview.jsx sets it).
export const overviewShowing = createStore(false);

// Full screen in its own desktop (docs/DESKTOPS.md "Full screen"; the rules are desktopmodel.js "transient desktops"):
// [{ id, win, home }] in the order they were made. desktopList keeps only the kept desktops, so the count, the names,
// session restore, a theme switch and Settings never see these; desktopStrip is the order on screen with them.
export const transientDesktops = createStore([]);
export const desktopStrip = createStore([FIRST_DESKTOP]);
export const homeDesktop = (id) => homeOf(transientDesktops.get(), id);
export const transientOf = (id) => transientDesktops.get().find((r) => r.id === id) || null;
export const isTransientDesktop = (id) => isTransient(id) && !!transientOf(id);
function syncStrip() {
  const s = stripOrder(desktopList.get(), transientDesktops.get());
  const cur = desktopStrip.get();
  if (s.length !== cur.length || s.some((x, i) => x !== cur[i])) desktopStrip.set(s === desktopList.get() ? [...s] : s);
}
// what each transient desktop shows on the other displays (desktopmodel.js views): its home's windows there
function syncViews() {
  const m = new Map();
  for (const r of transientDesktops.get()) {
    const w = windows.get().find((x) => x.id === r.win);
    const d = w ? displayFor(w) : null;
    // a Linux window's full screen covers the display lord-server put it on (args.fullscreenRect)
    const fr = r.linux && w?.args?.fullscreenRect;
    const rect = fr ? { x: fr.x, y: fr.y, w: fr.w, h: fr.h } : d ? { x: d.x, y: d.y, w: d.w, h: d.h } : null;
    m.set(r.id, { home: r.home, rect, win: r.win });
  }
  setTransientViews(m);
}
desktopList.subscribe(syncStrip);
transientDesktops.subscribe(() => { syncViews(); syncStrip(); });
// the theme declares it (theme.json "supports": "fullscreenDesktops", sdk/runningtheme.js) and the person didn't turn it
// off (Settings → Desktop & Dock → Desktops, settings.fullscreenDesktops). configureWindows({ fullscreenDesktops }) is a
// test's way to say it without a theme.json.
let fsDesktopsOverride = null;
export const fullscreenDesktopsOn = () => settings.get().fullscreenDesktops !== false &&
  (fsDesktopsOverride != null ? fsDesktopsOverride : runningTheme().fullscreenDesktops === true);

// The desktop the CPU path's cube is turning away, for the quarter of a second it shows (sdk/cubeflat.js sets it): its
// windows stay drawn, folding away, and take no input. Null otherwise.
export const leavingDesktop = createStore(null);
export function setActiveDesktop(id) {
  if (desktopList.get().includes(id) || isTransientDesktop(id)) activeDesktop.set(id);
}
export function createDesktop() {
  const { state, id } = addDesktop(desktopState());
  if (id != null) desktopList.set(state.list);
  return id;
}
// Closes a desktop: its windows move to the next one. false for the last desktop.
export function closeDesktop(id) {
  const { state, target } = removeDesktop(desktopState(), id);
  if (target == null) return false;
  if (transientDesktops.get().some((r) => r.home === id)) transientDesktops.set(rehome(transientDesktops.get(), id, target));
  windows.set((ws) => ws.map((w) => ((w.desktop ?? FIRST_DESKTOP) === id ? { ...w, desktop: target } : w)));
  if (desktopNames.get()[id]) desktopNames.set(withName(desktopNames.get(), id, ''));
  desktopList.set(state.list);
  activeDesktop.set(state.active);
  return true;
}
// Exactly `list`, in that order (a new session, sdk/desktops.js): no window is on any other desktop yet.
export function setDesktops(list, active, names = {}) {
  if (transientDesktops.get().length) transientDesktops.set([]);
  desktopNames.set(names);
  desktopList.set(list);
  activeDesktop.set(active);
}
// Its own name, or the default by position. An empty name goes back to the default.
// A transient desktop is named after its window's app (a web app's or a Linux app's title when it has no app name).
// a Linux window's app name (sdk/apps.js windowAppName sets it: that module imports this one, and may run before this
// module's own variables exist in the bundle's import cycle, so it is kept on the function, which exists from the start)
export function setTransientNamer(fn) { setTransientNamer.fn = typeof fn === 'function' ? fn : null; }
export const desktopName = (id) => {
  const r = isTransient(id) ? transientOf(id) : null;
  if (r) {
    const w = windows.get().find((x) => x.id === r.win);
    if (!w) return '';
    return (r.linux && setTransientNamer.fn ? setTransientNamer.fn(w) : appName(getApp(w.id))) || windowTitle(w) || '';
  }
  return desktopNames.get()[id] || t('shell.desktops.name', { n: desktopList.get().indexOf(id) + 1 });
};
export function renameDesktop(id, name) {
  if (desktopList.get().includes(id)) desktopNames.set(withName(desktopNames.get(), id, name));
}
// To another position in the list; its windows go with it (they name the desktop, not a position).
export function moveDesktop(id, index) {
  const list = desktopList.get(), next = moveDesktopTo(list, id, index);
  if (next !== list) desktopList.set(next);
}

// The screen size changed: the work area keeps the theme's margins (menu
// bar, dock) and the windows are rearranged to stay in view.
onScreenChange((now, old) => {
  if (!areaFn && (old.displays || []).length <= 1 && screen.displays.length <= 1) {
    area = { ...area, w: Math.max(200, area.w + now.width - old.width), h: Math.max(150, area.h + now.height - old.height) };
  }
  keepWindowsInWorkAreas();
  if (transientDesktops.get().length) syncViews();
});

// Every window inside its display's work area: one left on a display that is gone (or outside every display) moves
// to the main one; the others stay on their display, below its bar and within reach. Run when the screen changes and
// when a theme changes what the work areas reserve (Flow's menu bar on every display turned on).
export function keepWindowsInWorkAreas() {
  // a window left on a display that is gone (or outside every display) moves to the main one; the
  // others stay on their display, inside its work area
  const onSome = (w) => screen.displays.some((d) => w.x < d.x + d.w - 48 && w.x + w.w > d.x + 48 && w.y < d.y + d.h - 24 && w.y + 24 > d.y);
  windows.set((ws) => ws.map((w) => {
    const a = onSome(w) ? areaOfWindow(w) : workAreaOf(mainDisplay());
    const ww = Math.min(w.w, a.w), hh = Math.min(w.h, a.h);
    const keep = onSome(w) && w.x + ww > a.x && w.x < a.x + a.w;
    return {
      ...w, w: ww, h: hh,
      x: Math.round(keep ? Math.min(Math.max(w.x, a.x - ww + 96), a.x + a.w - 96) : a.x + (a.w - ww) / 2),
      y: Math.round(keep ? Math.min(Math.max(w.y, a.y), a.y + a.h - Math.min(hh, 48)) : a.y + Math.max(0, (a.h - hh) / 2)),
    };
  }));
}
// Menus of each window: id → [{ label, items: [{ label, hint, onClick, disabled, checked } | '-'] }]
export const appMenus = createStore({});
const menuRecs = new Map();          // window id → what its menu bar entry is made from (appmenusmodel.js stableMenus)

// chrome: what the theme's frame adds around the content (borders and title bar), { w, h, menu }, or a function that
// returns it now (the title bar's height follows Settings → Appearance → Window options → Window buttons, windowbuttons.js);
// used to open Linux app windows at the size they requested.
// snap: true turns on window snapping (dragging a window to an edge of the screen, see "Snapping"
// below); Flow, Classic and Workspaces do. The person can still turn it off (settings.windowSnap).
// locked: (window) => true for a window the person has locked in place (Workspaces' padlock): the person's own
// ways to move, resize, maximize, minimize, snap or close it refuse (see "Locked windows" below).
// snapThirds: true (Workspaces) turns a left or right half into a third after the pointer rests on that edge for
// SNAP_DWELL_MS while dragging; off, nothing changes for the other themes.
// barStrip: (display) => { edge, size } | null, the strip a bar that hides over a maximized window gives it (see barStripOf).
// fullscreenDesktops: true or false says whether full screen gets a desktop of its own without asking runningTheme() (a
// test; a theme says it in theme.json "supports").
export function configureWindows({ apps, workArea, chrome: c, snap, locked, snapThirds, barStrip, fullscreenDesktops }) {
  themeApps = apps;
  rebuild();
  if (typeof workArea === 'function') areaFn = workArea;
  else if (workArea) { area = workArea; areaFn = null; }
  if (c) chrome = c;
  if (typeof barStrip === 'function') barStripFn = barStrip;
  if (typeof fullscreenDesktops === 'boolean') fsDesktopsOverride = fullscreenDesktops;
  if (snap != null) snapOn = !!snap;
  if (typeof locked === 'function') lockedFn = locked;
  if (snapThirds != null) thirdsOn = !!snapThirds;
}

// ---- Locked windows ----
// The theme decides which windows are locked (configureWindows({ locked })). wm.beginMove/beginResize, move, resize,
// minimize, toggleMaximize, snap, snapKey, center, arrange and close (unless forced) leave a locked window as it is;
// what a program does to it (setFrame, the tiler, a forced close, the app closing its own window) still applies.
let lockedFn = null;
// bumped by the theme when what is locked changes without a window changing (a padlock turned): the Wayland side
// tells the apps again (sdk/wayland.js)
export const windowLocks = createStore(0);
export const locksChanged = () => windowLocks.set(windowLocks.get() + 1);
export const isWindowLocked = (id) => {
  if (!lockedFn) return false;
  const w = windows.get().find((x) => x.id === id);
  try { return !!(w && lockedFn(w)); } catch (e) { return false; }
};

// SDK internal apps (they don't appear in the app launcher): 'linux' = Wayland windows.
export function registerBuiltinApp(app) {
  builtins = [...builtins.filter((a) => a.id !== app.id), app];
  registry.set(app.id, app);
}
// Apps installed as a package (packages.js). They don't override the theme's.
export function setPackageApps(list) {
  // a package is never a system app, whatever its manifest says (only apps/ built into the theme)
  packageApps = list.filter((a) => !themeApps.some((t) => t.id === a.id)).map((a) => ({ ...a, system: false }));
  rebuild();
}
export const windowChrome = () => (typeof chrome === 'function' ? chrome() : chrome);

// Every app the registry holds (the theme's, the packages', the SDK's own), for sdk/optionalapps.js
export const registeredApps = () => [...registry.values()];
export const appIdOf = (id) => String(id ?? '').split('#')[0];
export const getApp = (id) => registry.get(appIdOf(id));
// A system app: built into LordOS (apps/), verified with it and not removable (docs/SIGNING.md,
// "Verified system code"). Packages (.lpk) and Linux apps never are.
export const isSystemApp = (id) => { const a = getApp(id); return !!(a && a.system && !a.package); };
// Live system (ISO) or the OVA's first boot: apps with "live": true in their manifest (the installer) only exist there.
// "hidden": true (System Information's Sandbox Probe) keeps an app out of the launcher and search.
let live = null;
export const isLiveSystem = () => {
  if (live === null) { try { const i = lord.system.info(); live = !!(i.live || i.firstAccount); } catch (e) { live = false; } }
  return live;
};
// An app may export available() (apps/studio: LordOS Studio installed; an optional app such as Machines: its package
// installed, sdk/optionalappsmodel.js): false keeps it out of the launcher and the Dock on this computer.
const availableHere = (a) => { if (typeof a.available !== 'function') return true; try { return !!a.available(); } catch (e) { return false; } };
export const listApps = () => [...registry.values()].filter((a) => !a.builtin && !a.hidden && (!a.live || isLiveSystem()) && availableHere(a));
export const workArea = (d) => workAreaOf(d);

// others: the windows that show now (a new window is never put exactly on one of them: desktopmodel.js cascadeSpot)
function place(appId, count, frame, others) {
  if (frame) return { ...frame, ownSize: true, minimized: false, maximized: false };
  const kept = memory && appId !== 'linux' ? memory(appId) : null;
  if (kept) return { ...kept, minimized: false };
  const [sw, sh] = registry.get(appId)?.size || [640, 420];
  const area = openingArea(appId);                 // its assigned display, or where the pointer is (docs/DISPLAYS.md)
  // the whole window stays inside the work area: a cascaded window must not slide under the
  // Dock, which would cover (and take the clicks of) its bottom edge
  const w = Math.min(sw, area.w), h = Math.min(sh, area.h);
  const spot = cascadeSpot({ x: area.x + (area.w - w) / 2 - 60, y: Math.max(area.y + 16, area.y + (area.h - h) / 2 - 40), w, h }, count,
    (others || []).filter((o) => !o.minimized && !o.pip), area, 30, 6);
  return { w, h, minimized: false, maximized: false, x: spot.x, y: spot.y };
}

const raise = (ws, id) => {
  const w = ws.find((x) => x.id === id);
  return w ? [...ws.filter((x) => x.id !== id), { ...w, minimized: false, attention: false }] : ws;
};
const raiseUnlessTop = (ws, id) => (ws[ws.length - 1]?.id === id && !ws[ws.length - 1].minimized ? ws : raise(ws, id));
// Bringing a window forward shows its desktop, except picture-in-picture, which is on all of them.
function showDesktopOf(id) {
  const w = windows.get().find((x) => x.id === id);
  if (w && !onActiveDesktop(w)) setActiveDesktop(w.desktop);
}
const patch = (id, p) => windows.set((ws) => ws.map((w) => (w.id === id ? { ...w, ...p } : w)));

// ---- full screen in its own desktop (transient desktops) ----
// A window the shell can put full screen: a LordOS app's own window (a Linux app's or an isolated app's surface has its
// full screen in lord-server, phase C of the plan), not picture-in-picture, not the theme's panels.
export const canFullScreen = (w) => !!w && !w.args?.surface && !String(w.id).startsWith('linux#') && !w.pip && !getApp(w.id)?.builtin;
const ownDesktopFor = (w) => canFullScreen(w) && fullscreenDesktopsOn() && !isTransient(w.desktop) && transientDesktops.get().length < MAX_TRANSIENT;
// The record first (what the other displays show, and that its window is on it whatever its w.desktop says yet:
// desktopmodel.js onDesktop), then the desktop in view, then the window: a Linux window is never parked in between, which
// would take its full screen away and give it back (lord-server's wl_set_parked).
function enterTransient(w, shell, linux = false) {
  const home = homeDesktop(w.desktop ?? FIRST_DESKTOP);
  const inView = onActiveDesktop(w);
  const id = nextTransientId(transientDesktops.get());
  transientDesktops.set([...transientDesktops.get(), { id, win: w.id, home, ...(linux ? { linux: true } : null) }]);
  if (inView) activeDesktop.set(id);
  windows.set((ws) => raiseUnlessTop(ws.map((x) => (x.id !== w.id ? x : linux ? { ...x, desktop: id, minimized: false }
    : { ...x, desktop: id, fullscreen: true, capture: false, shellFull: !!shell, minimized: false })), w.id));
  return id;
}
// (phase C) A Linux window lord-server shows full screen (sdk/wayland.js, its "fullscreen" event; the app's own F11, a
// video): a desktop of its own as for a LordOS window, when fullscreenDesktopsOn(). Its full screen stays lord-server's
// (args.fullscreenRect); the shell only moves it and tells lord-server to draw its bars over it (lord.wayland
// .fullscreenDesktop, set from wayland.js). Returns the desktop, or null when it stays in place.
export function linuxFullscreenDesktop(id) {
  const w = windows.get().find((x) => x.id === id);
  const rec = transientDesktops.get().find((r) => r.win === id);
  if (rec) return rec.id;
  if (!w || !w.args?.surface || w.pip || w.minimized || w.args?.notice || !fullscreenDesktopsOn() || isTransient(w.desktop) ||
    transientDesktops.get().length >= MAX_TRANSIENT) return null;
  return enterTransient(w, false, true);
}
// sdk/wayland.js: how the person takes a Linux window out of full screen from LordOS (lord.wayland.exitFullscreen)
let linuxExit = null;
export function setLinuxFullscreenExit(fn) { linuxExit = typeof fn === 'function' ? fn : null; }
// The transient desktop goes: its window (if still there and on it) leaves full screen and is back on its home desktop,
// which comes into view if the transient one was. The desktop in view changes first, so a window on another display
// that both show is never hidden in between.
let dissolving = false;
function dissolveTransient(rec) {
  if (dissolving) return;
  dissolving = true;
  try {
    // the window home first (still shown: its record says it is on the transient desktop), then the desktop in view,
    // then the record: no window on another display both show is ever hidden in between, and no Linux window parked
    const w = windows.get().find((x) => x.id === rec.win);
    if (w && (w.desktop === rec.id || w.fullscreen)) {
      patch(rec.win, { ...(rec.linux ? { args: { ...(w.args || {}), fsAway: false } } : { fullscreen: false, capture: false, shellFull: false }),
        ...(w.desktop === rec.id ? { desktop: rec.home } : null) });
    }
    if (activeDesktop.get() === rec.id) activeDesktop.set(rec.home);
    transientDesktops.set(transientDesktops.get().filter((r) => r.id !== rec.id));
  } finally { dissolving = false; }
}
// Whatever ends it: the window closed, left full screen, minimized, picture-in-picture or sent to another desktop by
// any path (an app's own windows.set, the Window menu, Esc).
windows.subscribe(() => {
  if (dissolving) return;
  const rs = transientDesktops.get();
  if (!rs.length) return;
  const ws = windows.get();
  for (const r of rs) {
    const w = ws.find((x) => x.id === r.win);
    // a Linux window keeps it while lord-server shows it full screen, or holds its full screen while away (parked on
    // another desktop or under the Overview: wayland.js sets args.fsAway)
    const full = r.linux ? !!(w?.args?.fullscreenRect || w?.args?.fsAway) : !!w?.fullscreen;
    if (!w || w.desktop !== r.id || !full || w.minimized || w.pip) dissolveTransient(r);
  }
});

// ---- dragging in C (lord.wm, docs/WINDOWS.md) ----
// The theme marks each window's node with ref={wm.frameRef(id, inset)}; inset = how much the
// node extends past the frame on each side (the invisible borders for resizing). Moving or resizing is tracked
// by lord-server with no JS per frame; on release __lordWm('end') arrives and the new geometry is saved.
const frameNodes = new Map();         // window id → { node, inset }
const frameRefs = new Map();
let grab = null;
function frameRef(id, inset = 0) {
  const key = `${id}\u0000${inset}`;
  let fn = frameRefs.get(key);
  if (!fn) {
    fn = (inst) => {
      if (inst && inst.id) frameNodes.set(id, { node: inst.id, inset });
      else if (frameNodes.get(id)?.inset === inset) frameNodes.delete(id);
    };
    frameRefs.set(key, fn);
  }
  return fn;
}
// ---- Snapping (docs/WINDOWS.md, "Snapping") ----
// A window dragged to the left or right edge of a display takes that half of its work area; near the
// top or bottom of that edge, a quarter; to the top edge, the whole area (maximized). The theme turns
// it on (configureWindows({ snap: true })), draws the preview from `snapPreview` and may offer the
// layouts with wm.snap(id, zone). The person turns dragging to the edges off in Settings → Desktop & Dock →
// Windows (settings.windowSnap, GitHub #182); wm.snap, wm.snapKey and the menus' layouts keep working. While a window is moved in C, the SDK only reads the pointer a few
// times per second (lord.wm.pointer), never per frame.
let snapOn = false;
let thirdsOn = false;
export { SNAP_DWELL_MS };
// { id, edges } while a window is moved (edges 0) or resized by the person in C, else null: a theme may follow the
// pointer meanwhile (lord.wm.pointer), as Workspaces does to show where a tiled window will land
export const moveGrab = createStore(null);
// { id, zone, rect: { x, y, w, h } } while a dragged window would snap, else null
export const snapPreview = createStore(null);
// the theme snaps and the person didn't turn it off (snap.js snapAllowed)
export const snapEnabled = () => snapAllowed(snapOn, settings.get());
// The zone under the pointer at (x, y), or null (the rules are in snap.js, zoneAt); always null with snapping off.
export function snapZoneAt(x, y) {
  if (!snapEnabled()) return null;
  const d = displayAt(x, y);
  return d ? zoneAt(x, y, workAreaOf(d)) : null;
}
// Snaps window `id` to `zone` in the work area of its display (or of `display`).
function snapTo(id, zone, display) {
  if (agentRestoreRefused(id)) return;   // (QA round 8 review) a snap or Maximize brings a minimized window back too
  windows.set((ws) => ws.map((w) => {
    if (w.id !== id) return w;
    const restore = w.snapped ? w.restore : { x: w.x, y: w.y, w: w.w, h: w.h };
    if (zone === 'max') return { ...w, maximized: true, minimized: false, snapped: null, restore: null, ...(w.snapped ? restore : null) };
    const a = workAreaOf(display || displayFor(w));
    const [minW, minH] = registry.get(w.app)?.minSize || [160, 100];
    const r = snapRect(zone, a);
    return { ...w, ...r, w: Math.max(r.w, Math.min(minW, a.w)), h: Math.max(r.h, Math.min(minH, a.h)), maximized: false, minimized: false, snapped: zone, restore };
  }));
}
function unsnap(id) {
  windows.set((ws) => ws.map((w) => {
    if (w.id !== id) return w;
    if (w.maximized) return { ...w, maximized: false };
    if (!w.snapped) return w;
    return { ...w, ...(w.restore || {}), snapped: null, restore: null };
  }));
}
let previewTimer = 0;
function watchSnap(id) {
  clearInterval(previewTimer);
  previewTimer = 0;
  if (!snapEnabled() || typeof lord === 'undefined' || !lord.wm || typeof lord.wm.pointer !== 'function') return;
  let dwell = null;                 // { side, t }: the pointer on a left or right edge since t (snapThirds)
  previewTimer = setInterval(() => {
    const p = lord.wm.pointer();
    let zone = p.active && p.edges === 0 ? snapZoneAt(p.x, p.y) : null;
    if (thirdsOn) ({ zone, dwell } = dwellZone(zone, dwell, Date.now()));
    if (!p.active) { clearInterval(previewTimer); previewTimer = 0; }
    const cur = snapPreview.get();
    if ((cur ? cur.zone : null) === zone) return;
    if (!zone) { snapPreview.set(null); return; }
    snapPreview.set({ id, zone, rect: snapRect(zone, workAreaOf(displayAt(p.x, p.y))) });
  }, 90);
}

const grabAreas = () => screen.displays.map((d) => workAreaOf(d)).map((a, i) => ({ x: screen.displays[i].x, w: screen.displays[i].w, y: a.y }));
function beginGrab(id, edges) {
  const w = windows.get().find((x) => x.id === id);
  const f = frameNodes.get(id);
  if (!w || !f || w.maximized || w.fullscreen || isWindowLocked(id) || typeof lord === 'undefined' || !lord.wm) return false;
  const [minW, minH] = registry.get(w.app)?.minSize || [160, 100];
  const areas = grabAreas();
  if (!lord.wm.grab(f.node, edges, { inset: f.inset, minW, minH, minTop: areaOfWindow(w).y, areas })) return false;
  grab = { id, node: f.node, edges, f: { x: w.x, y: w.y, w: w.w, h: w.h } };
  moveGrab.set({ id, edges });
  if (!edges) watchSnap(id);
  return true;
}
// A move or resize the person made: a drag or a resize in C that they started with the pointer (wm.beginMove/
// beginResize, the app's own xdg_toplevel.move/resize), or Super+arrow (wm.snapKey). Window memory listens (an Android app's place is only the person's,
// sdk/windowmemory.js); a frame the theme, a tiler or the app sets is never one.
const personListeners = new Set();
export function onPersonMove(fn) { personListeners.add(fn); return () => personListeners.delete(fn); }
// (also a JS drag the person made with the pointer, where the C one wasn't possible: sdk/wayland.js)
// An AI agent's drag, resize or Super+arrow (lord.hands.injecting: the input being handled is Hands') is never the
// person's: an Android app's size is kept only from the person's own hands (ws239 e2e).
export function personMoved(id) {
  if (agentInputNow(typeof lord !== 'undefined' ? lord : null)) return;
  for (const fn of personListeners) { try { fn(id); } catch (e) { console.warn('person move:', e); } }
}
globalThis.__lordWm = (type, d) => {
  if (type !== 'end' || !grab || grab.node !== d.node) return;
  const id = grab.id;
  if (grabEnd(d) && windows.get().some((x) => x.id === id)) personMoved(id);
};
// the end of a grab: true when it changed the window (not a click on its bar)
function grabEnd(d) {
  const { id, f, edges } = grab;
  grab = null;
  moveGrab.set(null);
  clearInterval(previewTimer);
  previewTimer = 0;
  // a third chosen by resting on the edge (snapThirds) is the zone the preview showed
  const shown = snapPreview.get();
  if (shown) snapPreview.set(null);
  if (!d.dx && !d.dy && !d.dw && !d.dh) return false;      // it was a click on the bar
  const nx = Math.round(f.x + d.dx), ny = Math.round(f.y + d.dy);
  if (snapEnabled() && !edges && typeof lord !== 'undefined' && lord.wm && typeof lord.wm.pointer === 'function') {
    const p = lord.wm.pointer();
    const at = snapZoneAt(p.x, p.y);
    const zone = thirdsOn && at && shown && shown.id === id && /third/.test(shown.zone) && at === shown.zone.replace('-third', '') ? shown.zone : at;
    const w = windows.get().find((x) => x.id === id);
    if (zone && w) {
      if (!w.snapped) patch(id, { x: nx, y: ny, w: f.w, h: f.h });   // the size to go back to: from before the first snap
      snapTo(id, zone, displayAt(p.x, p.y));
      return true;
    }
    if (w && w.snapped && w.restore) {
      // dragged out of a snapped place: back to its size, under the pointer where it was grabbed
      const rel = f.w ? Math.min(1, Math.max(0, (p.x - nx) / f.w)) : 0.5;
      const r = w.restore;
      patch(id, { x: Math.round(p.x - rel * r.w), y: ny, w: r.w, h: r.h, maximized: false, snapped: null, restore: null });
      return true;
    }
  }
  patch(id, { x: nx, y: ny, w: Math.round(f.w + d.dw), h: Math.round(f.h + d.dh), maximized: false,
    ...(edges ? { snapped: null, restore: null } : null) });
  return true;
}

// when each window was opened (lord.now()), for the developer timing log (settings "debugTiming")
export const openedAt = new Map();

// Asked before wm.open makes a window: (appId, opts) → false to refuse. Set once by the session
// (appsoffactions.js startAppsOff: deactivated apps); null in an isolated app's process.
let openGate = null;
export function setOpenGate(fn) { openGate = typeof fn === 'function' ? fn : null; }
// (QA Round 7 review) an AI agent's click or key on a launcher's tile, the Dock, a desktop icon or a menu never opens an
// app that open_app refuses it (a person-only app, by the Hands level): sdk/hands.jsx registers that same test. Asked by
// apps.js launchApp and by wm.open for a new window or one given arguments (the exact window already open, the one the
// person lent among them, still comes forward without them). A test that throws refuses.
let agentLaunchGate = null;
export function setAgentLaunchGate(fn) { agentLaunchGate = typeof fn === 'function' ? fn : null; }
export const agentLaunchRefused = (id, args) => { try { return !!agentLaunchGate && !!agentLaunchGate(String(id), args && typeof args === 'object' ? args : null); } catch (e) { return true; } };
// (QA round 8, HL-3) a minimized window brought back (the Dock's icon, its minimized tile, the switcher) is an opening as
// far as an agent's input goes: an app only the person opens isn't restored for it, as open_app and a launch refuse it.
// A window that already shows is raised as before.
// The app is the window record's own: an isolated app's window is linux#N, its app in args.own (sdk/wayland.js), never the
// id. A modal dialog brings its parent back too, and a parent its dialogs (dialogmodel.js followParents, at any depth):
// every minimized window of that family, up the args.parent chain and down to the dialogs of dialogs, is asked; a cycle
// or a family past 64 windows refuses (fail closed).
const windowAppOf = (w) => (w.args?.surface && typeof w.args.own === 'string' && w.args.own) || w.app || String(w.id).split('#')[0];
export function restoreFamily(ws, id, max = 64) {
  const byId = new Map(ws.map((w) => [w.id, w]));
  const parentOf = (w) => (typeof w?.args?.parent === 'string' ? byId.get(w.args.parent) : null);
  const seen = new Set();
  let root = byId.get(id);
  if (!root) return [];
  for (let p = parentOf(root); p; p = parentOf(p)) { if (seen.has(p.id) || seen.size >= max) return null; seen.add(p.id); root = p; }
  seen.clear();
  const out = [], todo = [root];
  while (todo.length) {
    const w = todo.pop();
    if (seen.has(w.id)) continue;
    if (seen.size >= max) return null;
    seen.add(w.id);
    out.push(w);
    for (const c of ws) if (c.args?.parent === w.id && !seen.has(c.id)) todo.push(c);
  }
  return out;
}
const agentRestoreRefused = (id) => {
  const ws = windows.get();
  const w = ws.find((x) => x.id === id);
  if (!w || !w.minimized) return false;
  if (agentLaunchRefused(windowAppOf(w), null)) return true;
  const fam = restoreFamily(ws, id);
  if (fam === null) { try { return typeof lord !== 'undefined' && !!lord.hands?.injecting?.(); } catch (e) { return true; } }
  return fam.some((x) => x.id !== id && x.minimized && agentLaunchRefused(windowAppOf(x), null));
};
export const openAllowed = (appId, opts = {}) => !openGate || openGate(appId, opts) !== false;

export const wm = {
  // opts: { new: true } another window of the same app; { instance: 'x' } named window;
  //       { frame: { x, y, w, h } } initial geometry; { args: {...} } data for the app
  //       (e.g. wm.open('files', { args: { path: '/home/lord/Documentos' } }));
  //       { desktop: n } a new window on that desktop, not the showing one (session restore: it
  //       doesn't take the front or the keyboard from the desktop in view).
  //       { pip: { x, y, w, h } } a new window that opens floating (wm.setPip): it never takes the front
  //       or the keyboard (a Linux app's own notification popup, sdk/wayland.js).
  //       { protected: true } a protected window from its first frame (as the app's manifest "protected": true): it
  //       looks normal on the screen and is a neutral fill with a lock in every capture (screenshots, recordings,
  //       the remote desktop, sharing); locked, so wm.setProtected can't turn it off (sdk/protectmodel.js).
  //       An open window given it becomes protected; it never becomes less protected by opening again.
  // Returns the window id.
  open(appId, opts = {}) {
    if (!registry.has(appId)) {
      // inside an isolated system app (lord-server --app): another system app is opened by the
      // session, through the broker (Mail → Calendar, Contacts → a new message; sec/brokermail.c)
      if (typeof lord !== 'undefined' && typeof lord.appId === 'string' && lord.broker && typeof lord.broker.openApp === 'function') {
        lord.broker.openApp(String(appId), JSON.stringify(opts.args || {}), !!opts.new);
        return null;
      }
      console.warn('unknown app:', appId);
      return null;
    }
    // a deactivated built-in app (sdk/appsoffactions.js) doesn't open: the gate shows its notice
    if (openGate && !openGate(appId, opts)) return null;
    const id = opts.instance ? `${appId}#${opts.instance}` : opts.new ? `${appId}#${seq}` : appId;
    // only the exact window already open, raised without arguments, needs no asking (a new instance, or arguments that
    // take an open one elsewhere, a deep link to another page or action, are an opening)
    // one copy of the arguments, read once: the gate is asked about the very values the window gets (a getter can't answer
    // the gate one section and the app another)
    const given = opts.args && typeof opts.args === 'object' ? { ...opts.args } : opts.args ? {} : null;
    if ((given || !windows.get().some((w) => w.id === id)) && agentLaunchRefused(appId, given)) return null;
    if (!given && agentRestoreRefused(id)) return null;   // the exact window, but minimized: brought back is an opening
    if (opts.new && !opts.instance) seq++;
    const args = given ? { ...given, nonce: seq++ } : null;
    if (globalThis.__lordTiming && typeof lord !== 'undefined' && lord.now) openedAt.set(id, lord.now());
    // a transient desktop holds its full-screen window only: a window opened while it shows goes to its home desktop
    const desktop = desktopList.get().includes(opts.desktop) ? opts.desktop : homeDesktop(activeDesktop.get());
    showDesktopOf(id);                                 // already open: its desktop comes into view
    const app = registry.get(appId);
    windows.set((ws) => (ws.some((w) => w.id === id)
      ? raise(ws, id).map((w) => (w.id !== id ? w : { ...w, ...(args ? { args } : null), ...protectOnReopen(w, opts, app) }))
      : [...ws, { id, app: appId, title: null, args, desktop, ...place(appId, ws.length, opts.frame, ws), ...(opts.pip ? { pip: { ...opts.pip } } : null),
        ...protectOnOpen(opts, app) }]));
    // opened from a full-screen desktop: shown where it went, unless it is in view there already (another display)
    if (opts.desktop == null && isTransient(activeDesktop.get())) showDesktopOf(id);
    return id;
  },
  // Closes the window; if the app set a guard and it returns false, it doesn't close.
  close(id, force = false) {
    if (!force && isWindowLocked(id)) return false;
    const guard = guards.get(id);
    if (!force && guard && guard() === false) {
      // it stays, and it may be asking something (unsaved changes): on another desktop that must be seen.
      // A Linux window always answers false here: its app closes it, or asks in a window of its own.
      const w = windows.get().find((x) => x.id === id);
      // (RC1-07) a minimized one too: its question would be drawn in a window nobody sees (the Dock's Close)
      if (w && !w.args?.surface && (w.minimized || !onActiveDesktop(w))) wm.focus(id);
      return false;
    }
    guards.delete(id);
    unsavedWork.delete(id);
    menuRecs.delete(id);
    appMenus.set((m) => { if (!(id in m)) return m; const n = { ...m }; delete n[id]; return n; });
    windows.set((ws) => ws.filter((w) => w.id !== id));
    return true;
  },
  // To the front of its desktop, and that desktop comes into view.
  focus(id) {
    if (agentRestoreRefused(id)) return;
    focusAsked.set(focusAsked.get() + 1);
    setDesktopFocus(false);
    showDesktopOf(id);
    windows.set((ws) => raiseUnlessTop(ws, id));
  },
  // To the front of its own desktop, whichever is showing.
  raise: (id) => { if (!agentRestoreRefused(id)) windows.set((ws) => raiseUnlessTop(ws, id)); },
  // To another desktop: the window leaves, and the desktop in view stays.
  // A transient desktop takes no other window: sent there, the window goes to that desktop's home.
  moveToDesktop(id, desktop) {
    const d = homeDesktop(desktop);
    if (desktopList.get().includes(d)) patch(id, { desktop: d });
  },
  // allowed on a locked display (the padlock keeps the layout, not the app in a slot): minimizing leaves the slot to
  // the window brought back or opened there
  minimize: (id) => patch(id, { minimized: true }),
  toggleMaximize: (id) => isWindowLocked(id) || windows.set((ws) => ws.map((w) => (w.id !== id ? w : w.snapped && w.restore
    ? { ...w, ...w.restore, snapped: null, restore: null, maximized: true }
    : { ...w, maximized: !w.maximized }))),
  // Snapping (see "Snapping" above): zone is one of SNAP_ZONES; 'restore' goes back to the size
  // and place from before the first snap (or un-maximizes).
  snap: (id, zone) => { if (isWindowLocked(id)) return; if (zone === 'restore') unsnap(id); else if (SNAP_ZONES.includes(zone)) snapTo(id, zone); },
  // The Window menu (sdk/windowmenu.js, 0.8.5): centered in its display's work area at its own size.
  center(id) {
    const w = windows.get().find((x) => x.id === id);
    if (!w || isWindowLocked(id)) return;
    const a = workAreaOf(displayFor(w)), r = w.snapped && w.restore ? w.restore : w;
    const ww = Math.min(r.w, a.w), hh = Math.min(r.h, a.h);
    patch(id, { x: Math.round(a.x + (a.w - ww) / 2), y: Math.round(a.y + (a.h - hh) / 2), w: ww, h: hh, maximized: false, snapped: null, restore: null });
  },
  // To another display: the same place relative to the work area (a snapped window keeps its zone, a
  // maximized one stays maximized), its size kept inside the new area.
  moveToDisplay(id, displayId) {
    const w = windows.get().find((x) => x.id === id);
    const d = screen.displays.find((x) => x.id === displayId);
    if (!w || !d) return;
    if (w.snapped) { snapTo(id, w.snapped, d); return; }
    const from = workAreaOf(displayFor(w)), to = workAreaOf(d);
    const ww = Math.min(w.w, to.w), hh = Math.min(w.h, to.h);
    const fx = from.w > w.w ? (w.x - from.x) / (from.w - w.w) : 0, fy = from.h > w.h ? (w.y - from.y) / (from.h - w.h) : 0;
    const clamp = (v) => Math.max(0, Math.min(1, v));
    patch(id, { x: Math.round(to.x + clamp(fx) * (to.w - ww)), y: Math.round(to.y + clamp(fy) * (to.h - hh)), w: ww, h: hh });
  },
  // Several windows at once on the display of the first: 'left-right', 'right-left', 'top-bottom',
  // 'bottom-top' (two windows) or 'quarters' (up to four).
  arrange(ids, layout) {
    const zones = ARRANGE_ZONES[layout];
    const first = windows.get().find((x) => x.id === ids[0]);
    if (!zones || !first) return;
    const d = displayFor(first);
    ids.slice(0, zones.length).forEach((id, i) => { if (!isWindowLocked(id)) snapTo(id, zones[i], d); });
    for (const id of [...ids.slice(0, zones.length)].reverse()) wm.focus(id);
  },
  // Super+arrow (dir: 'left' | 'right' | 'up' | 'down'): snap.js snapNext.
  snapKey(id, dir) {
    const w = windows.get().find((x) => x.id === id);
    if (!w || w.fullscreen || w.pip || isWindowLocked(id)) return;
    const to = snapNext(w.maximized ? 'max' : w.snapped, dir);
    if (!to) return;
    if (to === 'minimize') wm.minimize(id);
    else { wm.snap(id, to); personMoved(id); }
  },
  move: (id, x, y) => isWindowLocked(id) || patch(id, { x: Math.round(x), y: Math.round(Math.max(workAreaOf(displayAt(x, y)).y, y)), maximized: false, snapped: null, restore: null, oskFrame: null }),
  resize: (id, w, h) => isWindowLocked(id) || patch(id, { w: Math.round(w), h: Math.round(h) }),
  // a new size and place together, with nothing else touched (snapped, restore and the keyboard's lift stay): an app's
  // own size that had to be fitted into the work area (sdk/wayland.js 'geometry'). A locked window stays as it is.
  fit: (id, f) => isWindowLocked(id) || patch(id, { x: Math.round(f.x), y: Math.round(f.y), w: Math.round(f.w), h: Math.round(f.h) }),
  setFrame: (id, f) => patch(id, { ...f, maximized: false, snapped: null, restore: null, oskFrame: null }),
  // The on-screen keyboard moves the window with the field out of its way, and puts it back as it was
  // (sdk/osk.js). A window the person moves meanwhile stays where they left it.
  liftForKeyboard(id, f) {
    const w = windows.get().find((x) => x.id === id);
    if (!w) return;
    const oskFrame = w.oskFrame || { x: w.x, y: w.y, w: w.w, h: w.h, maximized: w.maximized, snapped: w.snapped, restore: w.restore };
    patch(id, { ...f, maximized: false, snapped: null, restore: null, oskFrame });
  },
  dropFromKeyboard(id) {
    const w = windows.get().find((x) => x.id === id);
    if (w?.oskFrame) patch(id, { ...w.oskFrame, oskFrame: null });
  },
  setTitle: (id, title) => {
    const w = windows.get().find((x) => x.id === id);
    if (w && w.title !== title) patch(id, { title });
  },
  setCloseGuard(id, fn) {
    guards.set(id, fn);
    return () => { if (guards.get(id) === fn) guards.delete(id); };
  },
  // What a theme switch asks this window (themes.use; sdk/themecarrymodel.js), never a close guard (a guard may ask the
  // person or close a Linux app): hooks = { dirty: () => true while it holds work saved nowhere, carry: () => a JSON-able
  // state the same app gets back in the new theme with takeCarried(id), or null }. Returns the unregister.
  setUnsavedWork(id, hooks) {
    const h = hooks && typeof hooks === 'object' ? hooks : null;
    if (h) unsavedWork.set(id, h); else unsavedWork.delete(id);
    return () => { if (unsavedWork.get(id) === h) unsavedWork.delete(id); };
  },
  setMenus: (id, menus) => {
    // In an isolated app (lord-server --app) the menus go to the system menu bar through the
    // broker: they are serialized (no onClick, with an id per item) and clicks come back as an event.
    if (typeof lord !== 'undefined' && typeof lord.appId === 'string') { sendAppMenus(menus); return; }   // only in the app process
    // told to the menu bar only when what it draws changed; a click still runs the app's newest handler
    // (appmenusmodel.js stableMenus)
    const r = stableMenus(menuRecs.get(id), menus);
    if (r.rec) menuRecs.set(id, r.rec); else menuRecs.delete(id);
    if (r.changed || !(id in appMenus.get())) appMenus.set((m) => ({ ...m, [id]: r.shown }));
  },
  get: (id) => windows.get().find((w) => w.id === id) || null,
  // The window in front of the showing desktop.
  focused: () => (desktopFocus.get() ? null : focusedOn(windows.get(), activeDesktop.get())?.id ?? null),
  // Whether the keys typed now are window `id`'s: it is in front of the showing desktop and no shell surface (search,
  // the launcher, a sheet, a system prompt) has the keyboard (desktopmodel.js keyboardWindow). A key listener is the
  // whole session's, so whatever sends keys out of LordOS (Machines' guest) asks this at each key.
  hasKeyboard: (id) => id != null && keyboardWindow(windows.get(), activeDesktop.get(), desktopFocus.get() || (typeof shellHasKeyboard === 'function' && shellHasKeyboard())) === id,
  // Protected window (capture protection, docs/PRIVACY.md "Protected windows"): it looks normal on the screen, and is an
  // opaque neutral fill with a lock in every capture: screenshots, recordings, the remote desktop, screen sharing,
  // portal stills. A window opened protected (wm.open's `protected`, a manifest's "protected") stays so.
  setProtected: (id, on = true, { lock = false } = {}) => windows.set((ws) => ws.map((w) => {
    const p = w.id === id ? protectPatch(w, on, lock) : null;
    return p ? { ...w, ...p } : w;
  })),
  // the app asked to come forward without the person asking (xdg-activation): the Dock and the taskbar
  // mark it until it is brought to the front
  setAttention: (id, on = true) => patch(id, { attention: !!on }),
  // Merges into a window's args (a Linux app switching between the theme's frame and its own, args.csd).
  setArgs: (id, a) => windows.set((ws) => ws.map((w) => (w.id === id ? { ...w, args: { ...(w.args || {}), ...a } } : w))),
  // The window menu at a screen point (a Linux app with its own bar asked for it, xdg_toplevel.show_window_menu; the
  // title bar's icon, a right click or Alt+Space: sdk/windowmenu.js openWindowMenu): the theme draws it from
  // w.windowMenu; null closes it. keys: opened from the keyboard, its first row highlighted.
  showWindowMenu: (id, x, y, keys = false) => patch(id, { windowMenu: { x: Math.round(x), y: Math.round(y), ...(keys ? { keys: true } : null) } }),
  closeWindowMenu: (id) => patch(id, { windowMenu: null }),
  // Fullscreen for a LordOS app (Player, Photos): the SDK draws it above everything,
  // without the theme's frame. Esc or wm.setFullscreen(id, false) goes back.
  // { capture: true }: Screenshots' area selection, a still of the screen. It goes in the capture layer,
  // above every other one (sheets, menus, prompts, Live Speech), and Esc is the selection's own.
  // Going full screen brings the window to the front: the keyboard is the front window's (wm.hasKeyboard, AppHost).
  // { shell: true } (0.8.10): the person asked from the maximize button's menu, for an app that has no way out of
  // its own: the SDK shows "Exit Full Screen" at the top edge of the display (FloatingWindows), besides Esc.
  // (0.8.10, full screen in its own desktop) With fullscreenDesktopsOn(), a LordOS window going full screen (not a
  // capture, not a Linux window, whose full screen is lord-server's) gets a transient desktop right after its own and
  // that desktop comes into view; leaving full screen (or closing the window) removes it and the window is back on its
  // desktop with its frame. Without it, or for a capture, full screen is in place as before.
  setFullscreen: (id, on = true, { capture = false, shell = false } = {}) => {
    if (on && agentRestoreRefused(id)) return;      // full screen brings a minimized window back too
    const w = windows.get().find((x) => x.id === id);
    const rec = transientDesktops.get().find((r) => r.win === id);
    if (!on && rec) { if (rec.linux && linuxExit) linuxExit(id); dissolveTransient(rec); return; }
    if (on && w && rec) { if (w.shellFull !== !!shell && shell) patch(id, { shellFull: true }); return; }
    if (on && w && !capture && !w.fullscreen && ownDesktopFor(w)) { enterTransient(w, shell); return; }
    windows.set((ws) => {
      const next = ws.map((x) => (x.id === id ? { ...x, fullscreen: !!on, capture: !!(on && capture), shellFull: !!(on && shell), minimized: false } : x));
      return on && next.some((x) => x.id === id) ? raiseUnlessTop(next, id) : next;
    });
  },
  // Enter or leave full screen from the shell (the Window menu, ❖⌃F, the maximize button's menu): wm.setFullscreen with
  // { shell: true }, for a LordOS window only (canFullScreen).
  toggleFullScreen(id) {
    const w = windows.get().find((x) => x.id === id);
    if (!w || !canFullScreen(w)) return false;
    wm.setFullscreen(id, !w.fullscreen, { shell: true });
    return true;
  },
  // Always on top (docs/WINDOWS.md, "Always on top"; the rules are desktopmodel.js stackOrder): layer 'above' keeps the
  // window over every normal one, 'below' under them, null is normal. It changes only what is drawn over what: the
  // keyboard stays with the window brought forward last, which may be a normal one under it. An X11 window is told
  // (_NET_WM_STATE_ABOVE / _BELOW, sdk/wayland.js), and its own request arrives here the same way.
  setLayer: (id, layer) => {
    const w = windows.get().find((x) => x.id === id), l = cleanLayer(layer);
    if (w && (w.layer || null) !== l) patch(id, { layer: l });
  },
  layer: (id) => cleanLayer(windows.get().find((x) => x.id === id)?.layer),
  isAbove: (id) => wm.layer(id) === 'above',
  // the window menu's Always on Top: on, it also comes forward (the person is looking at it)
  toggleAbove(id) {
    const on = !wm.isAbove(id);
    wm.setLayer(id, on ? 'above' : null);
    if (on) wm.raise(id);
  },
  // Picture-in-picture: a small frameless window, always on top (frame = { x, y, w, h } or null).
  // It shows on every desktop; back from it, the window stays on the one in view.
  desktop: () => activeDesktop.get(),
  setPip: (id, frame) => patch(id, { pip: frame ? { ...frame } : null, fullscreen: false, ...(frame ? null : { desktop: homeDesktop(activeDesktop.get()) }) }),
  // Dragging in C (see frameRef above). beginMove/beginResize return false if it wasn't possible (no
  // marked node, maximized, or no button held): the theme can continue with its own JS drag.
  // edges as in xdg_toplevel.resize: 1 top, 2 bottom, 4 left, 8 right (5 = top-left…).
  frameRef,
  // the native node of a window's outer frame (WindowShell's own View: lordWin, handsDeny, the resize grips), or 0. A
  // lent window's root (sdk/hands.jsx grant): a person-only app's handsDeny is on it, so its root must be this node, not
  // frameNode's inner one below (ws186 QA: everything in a lent Backups window was refused as hidden-from-agent)
  shellNode: (id) => frameNodes.get(id)?.node || 0,
  beginMove: (id) => beginGrab(id, 0),
  // ends a move or resize of this window still under way, where it is (minimizing it: GitHub #189)
  cancelGrab: (id) => {
    if (!grab || grab.id !== id) return;
    grab = null;
    moveGrab.set(null);
    clearInterval(previewTimer);
    previewTimer = 0;
    if (snapPreview.get()) snapPreview.set(null);
    try { lord.wm.cancel(); } catch (e) { /* no compositor */ }
  },
  beginResize: (id, edges) => beginGrab(id, edges & 15),
  // LordBench's desktop scene (apps/sysinfo/scene.jsx): lord-server moves the window along a figure of
  // eight (rx × ry px, one turn every periodMs) through the drag's own path, one step per frame, until
  // stopScript() or pointer input. The store keeps the old place: the scene's window is closed after.
  scriptMove(id, { rx, ry, periodMs }) {
    const w = windows.get().find((x) => x.id === id);
    const f = frameNodes.get(id);
    if (!w || !f || w.maximized || w.fullscreen || typeof lord === 'undefined' || !lord.wm || typeof lord.wm.script !== 'function') return false;
    return !!lord.wm.script(f.node, { rx, ry, periodMs, inset: f.inset, minTop: areaOfWindow(w).y, areas: grabAreas() });
  },
  stopScript: () => { if (typeof lord !== 'undefined' && lord.wm) lord.wm.cancel(); },
  // Effective geometry (a maximized window takes the work area).
  // a maximized window fills its display's work area, and the strip of a bar that hides over it (maxAreaOf)
  frame: (w) => { if (!w.maximized) return w; const a = maxAreaOf(displayFor(w)); return { x: a.x, y: a.y, w: a.w, h: a.h }; },
  // The radius of the frame's corners in logical px, as the theme draws it now (0: square, or not drawn).
  cornerRadius: (id) => frameRadii.get(id) || 0,
  // The node of the window's frame (WindowShell), 0 when the theme doesn't draw one: media.screenshot's
  // `until`, a capture of the window alone with nothing above it (apps/screenshots, issue #70).
  frameNode: (id) => fxNodes.get(id) || frameNodes.get(id)?.node || 0,
  // The window's sheets (wm.addSheet): media.screenshot's `also`, painted over the window in its capture.
  sheetNodes: (id) => [...(sheets.get(id) || [])],
  // A sheet of the window enters (sdk/layers.js); the function returned takes it out.
  addSheet(id, node) {
    if (!id || !node) return () => {};
    let set = sheets.get(id);
    if (!set) sheets.set(id, set = new Set());
    set.add(node);
    return () => { const s = sheets.get(id); if (s) { s.delete(node); if (!s.size) sheets.delete(id); } };
  },
};

// windows: all of them, every desktop. visible: what shows on this desktop. focused: its front window.
// mounted: what the theme draws, in stacking order: visible, plus the LordOS apps of hidden desktops
// (WindowShell keeps those display: none so they keep their state) and, in the overview, the minimized.
export function useWindows() {
  const list = useStore(windows);
  const desktop = useStore(activeDesktop);
  const overview = useStore(overviewShowing);
  // fullscreen and picture-in-picture windows are drawn by the SDK (FloatingWindows)
  const visible = visibleOn(list, desktop);
  const onDesk = useStore(desktopFocus);
  // the front window, a full-screen one included (on a full-screen desktop the menu bar brought back at the top edge
  // shows that app's menus, as the keyboard is its: desktopmodel.js focusedOn); none while the desktop has the keys
  const top = onDesk ? null : (focusedOn(list, desktop)?.id ?? null);
  const leaving = useStore(leavingDesktop);
  return { windows: list, visible, mounted: mountedOn(list, desktop, overview, leaving), focused: top, desktop };
}
// The window is out of sight (minimized or on a hidden desktop): what animates in it should stop.
export function useWindowHidden(id) {
  const desktop = useStore(activeDesktop);
  return useStore(windows, (ws) => windowHidden(ws.find((w) => w.id === id), desktop));
}

// None of these windows is on screen (desktopmodel.js outOfSight): minimized, on a hidden desktop or wholly under an
// opaque window. Opaque as for the Linux windows' pacing (wayland.js): a web app's window, or a LordOS window whose app
// isn't transparent.
const opaqueWindow = (w) => !!w.args?.web || (!w.args?.surface && !getApp(w.id)?.transparent);
// What a memoized window frame (the themes' Window) must draw again for besides its own props: a maximized window's
// work area (the Dock or a bar moved), '' for any other window, whose frame is its own x, y, w, h.
export function windowFrameKey(w) {
  if (!w || !w.maximized) return '';
  const f = wm.frame(w);
  return `${f.x},${f.y},${f.w},${f.h}`;
}
export const windowsOutOfSight = (ids, list = windows.get()) => outOfSight(list, activeDesktop.get(), overviewShowing.get(), ids, (w) => wm.frame(w), opaqueWindow);
export function useWindowsOutOfSight(ids) {
  const desktop = useStore(activeDesktop);
  const overview = useStore(overviewShowing);
  const key = (ids || []).join('\n');
  return useStore(windows, (ws) => outOfSight(ws, desktop, overview, key ? key.split('\n') : [], (w) => wm.frame(w), opaqueWindow));
}

// ---- menus of an isolated app: serialize to the broker and receive the clicks ----
const appMenuHandlers = new Map();
let appMenuSeq = 1;
// The ids of the last send stay while what the menu bar shows is the same (appmenusmodel.js appMenuPlan): the handlers
// are replaced by the newest ones under the same ids, and neither the broker nor the shell hears of it. An app that
// gives its menus on every render (Mail) made the session's menu bars draw again each time (ws216 QA, bug L).
let appMenuKey = null, appMenuIds = [];
function sendAppMenus(menus) {
  const plan = appMenuPlan(menus);
  const same = plan.key === appMenuKey && appMenuIds.length === plan.slots.length;
  if (!same) appMenuIds = plan.slots.map(() => `m${appMenuSeq++}`);
  appMenuHandlers.clear();
  plan.slots.forEach((fn, i) => { if (fn) appMenuHandlers.set(appMenuIds[i], fn); });
  if (same) return;
  appMenuKey = plan.key;
  try { lord.broker.menus(JSON.stringify(appMenuWire(plan.ser, (i) => appMenuIds[i]))); } catch (e) { appMenuKey = null; /* server without broker: tried again next time */ }
}
// Called by the app host when the user picks an item in the system menu bar.
export function appMenuClick(itemId) { const fn = appMenuHandlers.get(itemId); if (fn) try { fn(); } catch (e) { console.error('menu:', e); } }

// Menus of window `id` (for the theme's menu bar).
export const useAppMenus = (id) => useStore(appMenus, (m) => (id ? m[id] : null)) || null;

// Display name of a window: its title or the app's name. A web app's window with more than one profile says
// "<app> — <profile>" (webappsmodel.js webWindowTitles), so two accounts' windows are told apart.
const webTitles = (w) => {
  if (!w?.args?.web) return null;
  const web = webAppOfWindow(w);
  return web ? webWindowTitles(web.entry, web.profile, w.title) : null;
};
export const windowTitle = (w) => webTitles(w)?.frame || w?.title || appName(getApp(w?.id)) || '';
// The title in the Dock's window list ("<page title> — <profile>" for a web app with several profiles).
export const windowMenuTitle = (w) => webTitles(w)?.menu || windowTitle(w);
// The profile's color of a web app's window (#rrggbb), or null: the frame's thin strip and the menu's dot.
export const windowAccent = (w) => profileHex(webTitles(w)?.color);
