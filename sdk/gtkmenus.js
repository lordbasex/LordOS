// gtkmenus.js — (prototype, 0.8.10) a GTK app's menus in a theme's menu bar (Flow), from the curated map in
// sdk/gtkmenusmodel.js. OFF unless settings.gtkAppMenus is true: activating another app's D-Bus actions waits for the
// maintainer's approval (AGENTS.md; the proposed wording is in the branch's report). Only a theme whose window menu
// opens from a menu bar ("menuBar" opener: Flow) gets them; a theme that draws a window's menus inside its frame would
// add a row to the window, which the Linux window menu (0.8.9.6.3) took away.
//
//   startGtkMenus()      follows the windows and the setting
//   gtkMenuGroups(win)   the menus for one window, ready for wm.setMenus (null: none)
import { windows, wm } from './windows.js';
import { settings } from './settings.js';
import { t, locale } from './i18n.js';
import { runningTheme } from './runningtheme.js';
import { surfaceOf } from './wayland.js';
import { gtkMenusFor, menuLabelKey, itemLabelKey, HINTS } from './gtkmenusmodel.js';

const on = (s = settings.get()) => s.gtkAppMenus === true;
const barTheme = () => { const m = runningTheme().windowMenu; return !!(m && m.declared && m.openers.includes('menuBar')); };

// the row's effect; a shortcut goes to the window once the menu has closed and the window has the keyboard again
function run(id, it) {
  const sid = surfaceOf(id);
  if (!sid || typeof lord === 'undefined' || !lord.wayland) return;
  if (it.action) { try { lord.wayland.appAction(sid, it.action); } catch (e) { /* server without it */ } return; }
  wm.focus(id);
  setTimeout(() => { try { lord.wayland.shortcut(sid, it.shortcut); } catch (e) { /* server without it */ } }, 30);
}

export function gtkMenuGroups(win) {
  const a = win && win.args;
  if (!a || a.x11 || a.pkg || a.web || !surfaceOf(win.id)) return null;
  const menus = gtkMenusFor(a.appId);
  if (!menus) return null;
  return menus.map((m) => ({
    label: t(menuLabelKey(m.key)),
    items: m.items.map((it) => (it === '-' ? '-' : { label: t(itemLabelKey(it.key)), hint: HINTS[it.key], onClick: () => run(win.id, it) })),
  }));
}

const given = new Set();      // windows whose menus came from here
let lastLocale = null;
function sync() {
  const want = on() && barTheme();
  const loc = locale.get ? locale.get() : null;
  const relabel = loc !== lastLocale;
  lastLocale = loc;
  const live = new Set();
  for (const w of windows.get()) {
    if (!String(w.id).startsWith('linux#')) continue;
    live.add(w.id);
    const groups = want ? gtkMenuGroups(w) : null;
    if (groups && (!given.has(w.id) || relabel)) { given.add(w.id); wm.setMenus(w.id, groups); }
    else if (!groups && given.has(w.id)) { given.delete(w.id); wm.setMenus(w.id, undefined); }
  }
  for (const id of [...given]) if (!live.has(id)) given.delete(id);
}

export function startGtkMenus() {
  windows.subscribe(sync);
  settings.subscribe(sync);
  if (locale.subscribe) locale.subscribe(() => setTimeout(sync, 0));
  sync();
}
