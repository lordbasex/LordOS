// windowmenu.js — the Window menu for the window in front, the same in every theme (0.8.5):
//
//   Minimize · Zoom · Fill · Center · Always on Top
//   Move & Resize ›  halves, quarters, thirds, arrangements of two or four windows, previous size (left out while
//                    Settings → Appearance → Window options → Show tiling options is off, GitHub #151)
//   Move to <display>  (one item per other display)
//   Move to Desktop ›  the other desktops and a new one
//   Overview
//   Bring All to Front
//   Inspect (developer tools)  a web app's window, while Settings → Web Apps → Developer mode is on (webapps.js)
//   the open windows, the one in front checked
//
// Flow shows it under Window in its menu bar; Classic in each window's Window menu.
import { windows, wm, getApp, windowTitle, onActiveDesktop } from './windows.js';
import { screen, displayFor } from '@lordos/runtime';
import { t } from './i18n.js';
import { moveToDesktopItems, desktopSuffix } from './desktops.js';
import { openOverview } from './overview.jsx';
import { webInspectItem, webRestartItems } from './webapps.js';
import { settings } from './settings.js';
import { windowMenuTiling } from './windowbuttons.js';
import { createStore } from './store.js';
import { direction } from './i18n.js';
import { windowChrome, isWindowLocked, canFullScreen } from './windows.js';
import { speechMenu } from './voice.js';
import { runningTheme } from './runningtheme.js';
import { linuxMenuRowShown, offersRowToggle, setLinuxMenuRow } from './linuxmenurow.js';
import { windowMenuModel, windowMenuRoute, windowMenuAnchor } from './windowmenumodel.js';

// An app's own items at the top of its windows' Window menu (Machines: its library):
//   registerWindowMenuItems('machines', (window) => [{ label, hint, onClick }])
const itemProviders = new Map();
export function registerWindowMenuItems(appId, fn) { itemProviders.set(appId, fn); return () => itemProviders.delete(appId); }

const own = (w) => !(getApp(w.id)?.builtin && !String(w.id).startsWith('linux#'));   // not the theme's panels

// the visible app windows of this desktop, the front one last (windows.get() is in the order they came forward)
const stack = () => windows.get().filter((w) => own(w) && !w.minimized && onActiveDesktop(w));

function displayName(d, i) {
  return screen.displays.length > 1 ? t('shell.window.displayN', { n: i + 1, name: d.name || '' }).trim() : d.name;
}

// The other visible windows of window `id`'s desktop, the most recent first: what an arrangement takes besides it.
export const tilingOthers = (id) => stack().filter((w) => w.id !== id).reverse();
// One of wm.arrange's layouts with window `id` first and the others after it (the Window menu's Arrange rows and the
// maximize button's menu, sdk/maximizemenu.jsx).
export const arrangeWith = (id, layout) => wm.arrange([id, ...tilingOthers(id).map((w) => w.id)], layout);

export function moveResizeItems(id) {
  const header = (k) => ({ label: t(`shell.window.section.${k}`), disabled: true });
  const z = (zone, k) => ({ label: t(`shell.window.zone.${k || zone}`), onClick: () => wm.snap(id, zone) });
  const others = tilingOthers(id);
  const two = others.length >= 1, four = others.length >= 2;
  const arrange = (layout) => () => arrangeWith(id, layout);
  const w = wm.get(id);
  return [
    header('halves'), z('left'), z('right'), z('top'), z('bottom'),
    '-', header('quarters'), z('top-left'), z('top-right'), z('bottom-left'), z('bottom-right'),
    '-', header('thirds'), z('left-third'), z('center-third'), z('right-third'), z('left-two-thirds'), z('right-two-thirds'),
    '-', header('arrange'),
    { label: t('shell.window.arrange.leftRight'), disabled: !two, onClick: arrange('left-right') },
    { label: t('shell.window.arrange.rightLeft'), disabled: !two, onClick: arrange('right-left') },
    { label: t('shell.window.arrange.topBottom'), disabled: !two, onClick: arrange('top-bottom') },
    { label: t('shell.window.arrange.bottomTop'), disabled: !two, onClick: arrange('bottom-top') },
    { label: t('shell.window.arrange.quarters'), disabled: !four, onClick: arrange('quarters') },
    '-',
    { label: t('shell.window.previousSize'), disabled: !(w && (w.snapped || w.maximized)), onClick: () => wm.snap(id, 'restore') },
  ];
}

// Always on Top, checked while it is (wm.toggleAbove; desktopmodel.js stackOrder): the same item in the Window menu and
// in every theme's title-bar menu, so each theme offers it in both places.
export function alwaysOnTopItem(id) {
  const w = id ? wm.get(id) : null;
  return { label: t('shell.window.alwaysOnTop'), checked: !!w && w.layer === 'above', disabled: !w || !!w.pip || !!w.fullscreen,
    onClick: () => wm.toggleAbove(id) };
}

// (0.8.9.6.4) Enter Full Screen, or Exit Full Screen while it is: the same path as ❖⌃F and the maximize button's menu
// (wm.toggleFullScreen); a full-screen desktop of its own with Settings → Desktop & Dock → "Full screen in its own
// desktop". Only for a LordOS app's window (canFullScreen): a Linux app's full screen is its own.
export const FULLSCREEN_HINT = '❖⌃F';
export function fullScreenItem(id) {
  const w = id ? wm.get(id) : null;
  return { label: t(w?.fullscreen ? 'shell.window.exitFullScreen' : 'shell.window.enterFullScreen'), hint: FULLSCREEN_HINT,
    disabled: !canFullScreen(w), onClick: () => wm.toggleFullScreen(id) };
}

export function windowMenuItems(id, { close = true } = {}) {
  const w = id ? wm.get(id) : null;
  let mine = [];
  try { mine = (w && itemProviders.get(w.app)?.(w)) || []; } catch (err) { mine = []; }
  const items = [
    ...(mine.length ? [...mine, '-'] : []),
    { label: t('shell.window.minimize'), hint: '❖M', disabled: !w, onClick: () => wm.minimize(id) },
    { label: t('shell.window.zoom'), disabled: !w, onClick: () => wm.toggleMaximize(id) },
    { label: t('shell.window.fill'), disabled: !w, onClick: () => wm.snap(id, 'max') },
    { label: t('shell.window.center'), disabled: !w, onClick: () => wm.center(id) },
    fullScreenItem(id),
    alwaysOnTopItem(id),
    ...(windowMenuTiling(settings.get()) ? ['-', { label: t('shell.window.moveResize'), disabled: !w, submenu: w ? moveResizeItems(id) : [] }] : []),
  ];
  if (w && screen.displays.length > 1) {
    const here = displayFor(wm.frame(w));
    items.push('-');
    screen.displays.forEach((d, i) => {
      if (d.id !== here?.id) items.push({ label: t('shell.window.moveTo', { display: displayName(d, i) }), onClick: () => wm.moveToDisplay(id, d.id) });
    });
  }
  items.push('-', { label: t('shell.desktops.moveTo'), disabled: !w, submenu: w ? moveToDesktopItems(id) : [] },
    { label: t('shell.desktops.overview'), onClick: () => openOverview() });
  items.push('-', { label: t('shell.window.bringAll'), onClick: () => { for (const x of stack()) wm.raise(x.id); if (id) wm.raise(id); } });
  // a web app's window: Restart… and Force Quit… (each asks first), then Inspect while developer mode is on
  const restart = w ? webRestartItems(w) : [];
  if (restart.length) items.push('-', ...restart);
  const inspect = w ? webInspectItem(w) : null;
  if (inspect) items.push(...(restart.length ? [] : ['-']), inspect);
  if (close) items.push('-', { label: t('shell.window.close'), hint: 'Alt+F4', disabled: !w, onClick: () => wm.close(id) });
  const list = windows.get().filter(own);
  if (list.length) {
    items.push('-');
    for (const x of list) items.push({ label: `${windowTitle(x) || x.app}${desktopSuffix(x)}`, checked: x.id === id, onClick: () => wm.focus(x.id) });
  }
  return items;
}

// ---- (0.8.9.6.3) the window menu of one window: "Linux apps: one menu bar" ----
//
// A Linux app's window gets no LordOS menu row in a theme that declares "windowMenu" (sdk/linuxmenurow.js): what the
// row offered is here, in one menu every opener shows (the app's icon in the title bar, a right click on it,
// Alt+Space, a theme's own button, Flow's Window menu, the app's own bar through xdg_toplevel.show_window_menu).
// The entries and their order are sdk/windowmenumodel.js windowMenuModel; a theme picks the flavor:
//   'windows'  Restore, Move, Size, Minimize, Maximize │ Snap ›, Move to another display ›, Move to Desktop ›, (extra),
//              Always on Top │ Speech ›, Show LordOS's menu row in this app │ Close  Alt+F4
//   'mac'      Minimize, Zoom, Move, Size │ Tiling ›, Move to <display> (or ›), Move to Desktop ›, (extra), Always on
//              Top │ Speech ›, Show LordOS's menu row in this app │ Close Window
// opts.extra: the theme's own rows before Always on Top (Workspaces: Move to another activity, Pin to this activity);
// opts.desktops: false leaves out Move to Desktop (a theme with its own, as Workspaces' activities); opts.close.
export function systemMenuItems(id, { flavor = 'windows', extra = [], desktops = true, close = true } = {}) {
  const w = id ? wm.get(id) : null;
  const mac = flavor === 'mac';
  const here = w ? displayFor(wm.frame(w)) : null;
  const others = w ? screen.displays.map((d, i) => ({ d, i })).filter(({ d }) => d.id !== here?.id) : [];
  const rowHidden = !!w && !linuxMenuRowShown(w);
  const speech = rowHidden ? speechMenu(null) : null;
  const own = (extra || []).filter((x) => x && x !== '-');
  const model = windowMenuModel({
    flavor, has: !!w, maximized: !!w?.maximized, snapped: !!w?.snapped, fullscreen: !!w?.fullscreen, pip: !!w?.pip,
    locked: !!w && isWindowLocked(id), tiling: windowMenuTiling(settings.get()), displays: others.length, desktops,
    extra: own.length, speech: !!speech, rowToggle: !!w && offersRowToggle(w), close, canFullscreen: canFullScreen(w),
  });
  const item = (e) => {
    const base = { disabled: e.disabled };
    switch (e.key) {
      case 'restore': return { ...base, label: t('shell.classic.restore'), onClick: () => wm.snap(id, 'restore') };
      case 'move': return { ...base, label: t('shell.window.move'), onClick: () => startKeyMove(id, 'move') };
      case 'size': return { ...base, label: t('shell.window.size'), onClick: () => startKeyMove(id, 'size') };
      case 'minimize': return { ...base, label: t(mac ? 'shell.window.minimize' : 'shell.classic.minimize'), hint: mac ? '❖M' : undefined, onClick: () => wm.minimize(id) };
      case 'maximize': return mac
        ? { ...base, label: t('shell.window.zoom'), checked: !!w?.maximized, onClick: () => wm.toggleMaximize(id) }
        : { ...base, label: t('shell.classic.maximize'), onClick: () => wm.snap(id, 'max') };
      case 'fullscreen': return { ...fullScreenItem(id), disabled: e.disabled };
      case 'tiling': return { ...base, label: t(mac ? 'shell.window.tiling' : 'shell.window.snap'), submenu: w ? moveResizeItems(id) : [] };
      case 'display': {
        const to = ({ d, i }) => ({ label: t('shell.window.moveTo', { display: displayName(d, i) }), onClick: () => wm.moveToDisplay(id, d.id) });
        if (mac && others.length === 1) return { ...base, ...to(others[0]) };
        return { ...base, label: t('shell.window.otherDisplay'), submenu: others.map(to) };
      }
      case 'desktop': return { ...base, label: t('shell.desktops.moveTo'), submenu: w ? moveToDesktopItems(id) : [] };
      case 'extra': return own[e.index];
      case 'above': return alwaysOnTopItem(id);
      case 'speech': return speech;
      case 'row': return { ...base, label: t('shell.window.showMenuRow'), checked: !rowHidden, onClick: () => setLinuxMenuRow(w, rowHidden) };
      case 'close': return { ...base, label: t(mac ? 'shell.window.close' : 'shell.classic.close'), hint: 'Alt+F4', onClick: () => wm.close(id) };
      default: return null;
    }
  };
  return model.map((e) => (e === '-' ? '-' : item(e))).filter(Boolean);
}

// ---- opening it ----

// What the SDK draws itself: a window menu asked from the keyboard in a theme that doesn't declare "windowMenu", for a
// window with the theme's frame (windowMenuRoute); sdk/windowmenuui.jsx WindowMenuFallback draws it. { id, x, y } | null
export const sdkWindowMenu = createStore(null);

// Opens the window menu of window `id` at a screen point: the theme draws it from w.windowMenu (or the SDK, above).
// keys: opened from the keyboard (its first row highlighted).
export function openWindowMenu(id, at, { keys = false } = {}) {
  const w = id ? wm.get(id) : null;
  if (!w || !own(w) || isWindowLocked(id)) return false;
  const p = at && Number.isFinite(at.x) && Number.isFinite(at.y) ? at : windowMenuAnchor(wm.frame(w), w.args?.csd ? 0 : (windowChrome()?.h || 0), direction() === 'rtl');
  wm.focus(id);
  if (windowMenuRoute(runningTheme().windowMenu, w) === 'sdk') { sdkWindowMenu.set({ id, x: p.x, y: p.y, keys }); return true; }
  wm.showWindowMenu(id, p.x, p.y, keys);
  return true;
}
// Alt+Space (sdk/shortcuts.js): the focused window's menu, under the start of its title bar
export function openFocusedWindowMenu() { return openWindowMenu(wm.focused(), null, { keys: true }); }
export const canOpenFocusedWindowMenu = () => { const id = wm.focused(); const w = id ? wm.get(id) : null; return !!w && own(w) && !w.minimized; };

// ---- Move and Size from the keyboard (the window menu's): the arrows move the window or its end and bottom edges,
// Shift for small steps, Enter (or a click) keeps it, Escape puts it back (sdk/windowmenuui.jsx KeyMoveOverlay) ----
export const keyMove = createStore(null);          // { id, mode: 'move' | 'size', start: { x, y, w, h } } | null
export function startKeyMove(id, mode) {
  const w = id ? wm.get(id) : null;
  if (!w || w.maximized || w.fullscreen || w.pip || isWindowLocked(id)) return false;
  const f = wm.frame(w);
  wm.focus(id);
  keyMove.set({ id, mode: mode === 'size' ? 'size' : 'move', start: { x: f.x, y: f.y, w: f.w, h: f.h } });
  return true;
}
