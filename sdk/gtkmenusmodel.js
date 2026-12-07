// gtkmenusmodel.js — (0.8.10, approved 2026-12-06; AGENTS.md "GTK apps' menus in the menu bar") the menus
// LordOS's menu bar shows for a GTK app that has none to export, as plain data (tested by
// server/tests/gtk_menus_model_test.mjs; sdk/gtkmenus.js turns it into the bar's menus).
//
// GNOME apps keep their commands in a header bar and a ☰ popover; GTK 4 exports no menu bar for them and GNOME Web's
// window actions are never on the bus. So LordOS keeps a curated map per app id, and each row is one of:
//   { key, action }    one of the app's own application actions ("app." left out), activated by lord-server over D-Bus
//                      only if the bus name's owner is the window's own process (server/src/hw/gtkact.c)
//   { key, shortcut }  one of LordOS's named shortcuts, sent to that window while it has the keyboard (wl.c)
//   '-'                a separator
// Names only: both lists are closed in C too (server/src/hw/gtkmenu.h), and the test checks that every action and
// shortcut here is there.
//
//   APP_MENUS                     app id → [{ key, items }]
//   SHORTCUT_NAMES                every shortcut a row may name (gtkmenu.h GTKMENU_KEYS)
//   gtkMenusFor(appId)            the app's menus, checked, or null
//   menuLabelKey(key) / itemLabelKey(key)   the catalog keys of a menu's title and a row's label (shell.json)
//   cleanAppMenus(v)              a map checked: rows with an unknown kind, name or label are dropped
//   gtkMenusTheme(meta)           a theme (theme.json, cleaned) opens its window menu from a menu bar (Flow): only such a
//                                 theme shows the menus and the switch in Settings → Appearance → Window options
//   gtkMenusOn(settings)          the switch (settings.gtkAppMenus; on unless false)
//   menusForWindow(args)          a window's menus from its args: none for X11, isolated, web and notice windows; a
//                                 Flatpak window keeps only its shortcut rows (lord-server refuses a sandboxed app's
//                                 D-Bus actions: its bus goes through a proxy, and it could name another app)

import { themeWindowMenu } from './windowmenumodel.js';

export const SHORTCUT_NAMES = ['undo', 'redo', 'cut', 'copy', 'paste', 'selectAll', 'find', 'newTab', 'closeTab', 'openLocation',
  'print', 'savePage', 'reload', 'stop', 'zoomIn', 'zoomOut', 'actualSize', 'readerMode', 'viewSource', 'fullScreen', 'back',
  'forward', 'home', 'bookmarkPage', 'showBookmarks', 'showDownloads'];

const ACTION = /^[a-z][a-z0-9-]{0,62}$/;
const KEY = /^[a-z][A-Za-z]{0,40}$/;
const APP = /^[A-Za-z][A-Za-z0-9_-]*(\.[A-Za-z0-9_-]+)+$/;

// Rows whose label is already in the catalog keep it (Edit's from shell.edit.*, Reload, Enter Full Screen)
const SHARED_LABELS = {
  undo: 'shell.edit.undo', redo: 'shell.edit.redo', cut: 'shell.edit.cut', copy: 'shell.edit.copy', paste: 'shell.edit.paste',
  selectAll: 'shell.edit.selectAll', reload: 'shell.edit.reload', fullScreen: 'shell.window.enterFullScreen',
};
export const menuLabelKey = (key) => (key === 'edit' ? 'shell.menu.edit' : `shell.gtkMenu.${key}`);
export const itemLabelKey = (key) => SHARED_LABELS[key] || `shell.gtkMenu.${key}`;

// the hints are shown as the menu shows LordOS's own (⌃ for Control: the key the app gets, not Flow's ❖)
export const HINTS = {
  undo: '⌃Z', redo: '⌃⇧Z', cut: '⌃X', copy: '⌃C', paste: '⌃V', selectAll: '⌃A', find: '⌃F', newTab: '⌃T', closeTab: '⌃W',
  openLocation: '⌃L', print: '⌃P', savePage: '⌃S', reload: '⌃R', stop: 'Esc', zoomIn: '⌃+', zoomOut: '⌃−', actualSize: '⌃0',
  readerMode: '⌃⌥R', viewSource: '⌃U', fullScreen: 'F11', back: '⌥←', forward: '⌥→', home: '⌥Home', bookmarkPage: '⌃D',
  showBookmarks: '⌃⇧O', newWindow: '⌃N', newPrivateWindow: '⌃⇧N', reopenTab: '⌃⇧T', showHistory: '⌃H', preferences: '⌃,',
  downloads: '⌃⇧Y',
};

const A = (key, action) => ({ key, action });
const K = (key, shortcut = key) => ({ key, shortcut });

export const APP_MENUS = {
  // GNOME Web 48 (Debian's epiphany-browser): app.* from its D-Bus export (only those that take no parameter and aren't a
  // notification's: app.show-downloads crashed it, so Downloads is its own Ctrl+Shift+Y), the rest its own accelerators
  'org.gnome.Epiphany': [
    { key: 'file', items: [A('newWindow', 'new-window'), A('newPrivateWindow', 'new-incognito'), K('newTab'), K('openLocation'), '-',
      K('closeTab'), '-', K('savePage'), K('print')] },
    { key: 'edit', items: [K('undo'), K('redo'), '-', K('cut'), K('copy'), K('paste'), K('selectAll'), '-', K('find'), '-',
      A('preferences', 'preferences')] },
    { key: 'view', items: [K('reload'), K('stop'), '-', K('zoomIn'), K('zoomOut'), K('actualSize'), '-', K('readerMode'), K('viewSource'), '-',
      K('downloads', 'showDownloads'), '-', K('fullScreen')] },
    { key: 'history', items: [K('back'), K('forward'), K('home'), '-', A('reopenTab', 'reopen-closed-tab'), A('showHistory', 'history'), '-',
      A('clearData', 'clear-data-view')] },
    { key: 'bookmarks', items: [K('bookmarkPage'), K('showBookmarks'), '-', A('importBookmarks', 'import-bookmarks'),
      A('exportBookmarks', 'export-bookmarks')] },
  ],
};

function cleanItem(it) {
  if (it === '-') return '-';
  if (!it || typeof it !== 'object' || typeof it.key !== 'string' || !KEY.test(it.key)) return null;
  if (typeof it.action === 'string' && !('shortcut' in it)) return ACTION.test(it.action) ? { key: it.key, action: it.action } : null;
  if (typeof it.shortcut === 'string' && !('action' in it)) return SHORTCUT_NAMES.includes(it.shortcut) ? { key: it.key, shortcut: it.shortcut } : null;
  return null;
}

// separators only between rows: none first, last or twice in a row
function tidy(items) {
  const out = [];
  for (const it of items) {
    if (it === '-' && (!out.length || out[out.length - 1] === '-')) continue;
    out.push(it);
  }
  while (out.length && out[out.length - 1] === '-') out.pop();
  return out;
}

export function cleanAppMenus(v) {
  const out = {};
  if (!v || typeof v !== 'object' || Array.isArray(v)) return out;
  for (const [app, menus] of Object.entries(v)) {
    if (!APP.test(app) || app.length > 200 || !Array.isArray(menus)) continue;
    const list = [];
    for (const m of menus.slice(0, 12)) {
      if (!m || typeof m.key !== 'string' || !KEY.test(m.key) || !Array.isArray(m.items)) continue;
      const items = tidy(m.items.slice(0, 40).map(cleanItem).filter(Boolean));
      if (items.length) list.push({ key: m.key, items });
    }
    if (list.length) out[app] = list;
  }
  return out;
}

const CLEAN = cleanAppMenus(APP_MENUS);
export function gtkMenusFor(appId) {
  return typeof appId === 'string' && Object.prototype.hasOwnProperty.call(CLEAN, appId) ? CLEAN[appId] : null;
}

export function gtkMenusTheme(meta) {
  const m = themeWindowMenu(meta);
  return !!(m.declared && m.openers.includes('menuBar'));
}
export const gtkMenusOn = (s) => !(s && s.gtkAppMenus === false);

export function menusForWindow(a) {
  if (!a || typeof a !== 'object' || a.x11 || a.pkg || a.web || a.notice || a.own) return null;
  const menus = gtkMenusFor(a.appId);
  if (!menus || !a.flatpak) return menus;
  const out = [];
  for (const m of menus) {
    const items = tidy(m.items.filter((it) => it === '-' || !it.action));
    if (items.length) out.push({ key: m.key, items });
  }
  return out.length ? out : null;
}
