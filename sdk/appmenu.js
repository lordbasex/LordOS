// App menus of X11 Linux apps in the theme's menu bar (docs/WAYLAND.md, "App menus"). lord-server owns
// com.canonical.AppMenu.Registrar (server/src/ui/sni.c): Electron, Chromium, Qt and GTK 3 apps with appmenu-gtk-module
// register the menu bar of each X window there, and their layout comes as the "appmenu" event { win, xid, items } for
// LordOS window linux#<win> ("appmenu-gone" { win } when it goes). The menus are set on that window (wm.setMenus), so the
// bar shows them as it shows a LordOS app's; a choice goes back to the app (lord.sni.appMenuClicked) and the app's own
// menu row in its window is gone, as the app draws none while its menus are exported. The rules without a screen are in
// appmenumodel.js.
import { windows, wm } from './windows.js';
import { appMenuGroups, appMenuWindowId as idOf } from './appmenumodel.js';

const menus = new Map();             // win → { xid, items }
const CLICK_DELAY_MS = 120;          // the menu closes and the keyboard goes back to the window first

function apply(win) {
  const m = menus.get(win);
  const id = idOf(win);
  if (!m || !windows.get().some((w) => w.id === id)) return;
  // The choice goes once the menu has closed and the window has the keyboard again: VS Code runs a menu's command in
  // its focused window, and while the bar's menu is open none of its windows has the keyboard (the command did nothing).
  const pick = (entry) => {
    try { wm.focus(id); } catch (e) { /* gone */ }
    setTimeout(() => { try { lord.sni.appMenuClicked(m.xid, entry); } catch (e) { /* the bus went away */ } }, CLICK_DELAY_MS);
  };
  wm.setMenus(id, appMenuGroups(m.items, pick));
}

export function appMenuEvent(kind, data) {
  const win = data && Number(data.win);
  if (!win) return;
  if (kind === 'appmenu') {
    menus.set(win, { xid: Number(data.xid) || 0, items: data.items });
    apply(win);
  } else if (kind === 'appmenu-gone') {
    menus.delete(win);
    if (windows.get().some((w) => w.id === idOf(win))) wm.setMenus(idOf(win), null);
  }
}

// At the theme's start (and after a theme switch): the menus there are already, then the events.
export function startAppMenus() {
  if (typeof lord === 'undefined' || !lord.sni || typeof lord.sni.appMenus !== 'function') return;
  menus.clear();
  let list = [];
  try { list = lord.sni.appMenus() || []; } catch (e) { list = []; }
  for (const m of list) appMenuEvent('appmenu', m);
  let known = new Set();
  windows.subscribe(() => {
    // a window that came after its menus (registered before the map): set them now
    const ids = new Set(windows.get().map((w) => w.id));
    for (const win of menus.keys()) if (ids.has(idOf(win)) && !known.has(idOf(win))) apply(win);
    known = ids;
  });
}
