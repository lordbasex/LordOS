// window_menu_model_test.mjs — (0.8.9.6.3) "Linux apps: one menu bar" (sdk/windowmenumodel.js): which windows lose
// LordOS's menu row, the per-app "Show LordOS's menu row in this app", the window menu's entries in each flavor, who
// draws a menu asked from the keyboard or by an app's own bar (xdg_toplevel.show_window_menu), where Alt+Space opens it,
// the keyboard Move and Size, theme.json "windowMenu", and what each official theme declares.
//
//   node tests/window_menu_model_test.mjs        (from server/; run_suites.sh runs it when node exists)
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const root = path.join(here, '../..');
const M = await import(path.join(root, 'sdk/windowmenumodel.js'));
const { cleanThemeMeta, SUPPORTS } = await import(path.join(root, 'sdk/thememeta.js'));

let n = 0, bad = 0;
const eq = (name, got, want) => {
  n++;
  const a = JSON.stringify(got), b = JSON.stringify(want);
  if (a !== b) { bad++; console.log(`FAIL ${name}: got ${a}, want ${b}`); }
};

// ---- theme.json "windowMenu" ----
eq('windowMenu is a SUPPORTS name', SUPPORTS.includes('windowMenu'), true);
eq('clean: known openers in OPENERS order, each once', M.cleanWindowMenu({ opener: ['altSpace', 'icon', 'wobbly', 'icon', 3], linuxMenuRow: false }),
  { opener: ['icon', 'altSpace'], linuxMenuRow: false });
eq('clean: one opener as a string', M.cleanWindowMenu({ opener: 'button' }), { opener: ['button'], linuxMenuRow: false });
eq('clean: linuxMenuRow only true is true', [M.cleanWindowMenu({ linuxMenuRow: true }).linuxMenuRow, M.cleanWindowMenu({ linuxMenuRow: 'yes' }).linuxMenuRow], [true, false]);
eq('clean: not an object', [M.cleanWindowMenu(null), M.cleanWindowMenu([]), M.cleanWindowMenu('icon')], [null, null, null]);
eq('cleanThemeMeta reads it', cleanThemeMeta({ supports: ['windowMenu'], windowMenu: { opener: ['menuBar'] } }).windowMenu, { opener: ['menuBar'], linuxMenuRow: false });
eq('cleanThemeMeta: none is null', cleanThemeMeta({}).windowMenu, null);

// ---- what the running theme does ----
const undeclared = M.themeWindowMenu(cleanThemeMeta({ supports: ['accent'] }));
eq('a theme that says nothing keeps the row, Alt+Space only', undeclared, { declared: false, openers: ['altSpace'], linuxMenuRow: true });
eq('no meta at all: the same', M.themeWindowMenu(null), undeclared);
eq('declared without "windowMenu": the default openers', M.themeWindowMenu(cleanThemeMeta({ supports: ['windowMenu'] })),
  { declared: true, openers: ['icon', 'titlebarRightClick', 'altSpace'], linuxMenuRow: false });
eq('declared openers, Alt+Space always added', M.themeWindowMenu(cleanThemeMeta({ supports: ['windowMenu'], windowMenu: { opener: ['button'] } })).openers, ['altSpace', 'button']);
eq('"windowMenu" without the supports name does nothing', M.themeWindowMenu(cleanThemeMeta({ windowMenu: { opener: ['icon'] } })).declared, false);
eq('a theme may keep the row for Linux apps', M.themeWindowMenu(cleanThemeMeta({ supports: ['windowMenu'], windowMenu: { linuxMenuRow: true } })).linuxMenuRow, true);

// ---- which windows have menus of their own ----
const libre = { id: 'linux#12', app: 'linux', args: { surface: 12, appId: 'libreoffice-writer' } };
const gtk = { id: 'linux#13', app: 'linux', args: { surface: 13, csd: true, appId: 'org.gnome.TextEditor' } };
const xw = { id: 'linux#14', app: 'linux', args: { surface: 14, x11: true, appId: 'xterm' } };
const web = { id: 'linux#15', app: 'linux', args: { surface: 15, web: { app: 'whatsapp', profile: 'default' } } };
const lpk = { id: 'linux#16', app: 'linux', args: { surface: 16, pkg: true, appId: 'org.example.app' } };
const notice = { id: 'linux#17', app: 'linux', args: { surface: 17, notice: true } };
const notes = { id: 'notes#1', app: 'notes' };
eq('Linux apps (GTK, Qt, XWayland) have their own menus', [libre, gtk, xw].map(M.ownMenusWindow), [true, true, true]);
eq('a web app, an isolated LordOS app, a notice, a native app: not', [web, lpk, notice, notes, null].map(M.ownMenusWindow), [false, false, false, false, false]);

// ---- LordOS's row ----
const flow = M.themeWindowMenu(cleanThemeMeta({ supports: ['windowMenu'], windowMenu: { opener: ['menuBar', 'titlebarRightClick', 'altSpace'] } }));
const key = 'desktop:libreoffice-writer';
eq('declaring theme: no row for a Linux app', M.linuxRowShown(libre, key, flow, {}), false);
eq('…unless the person brought it back for that app', M.linuxRowShown(libre, key, flow, { [key]: true }), true);
eq('…only for that app', M.linuxRowShown(libre, key, flow, { 'desktop:gimp': true }), false);
eq('native apps keep their menus', M.linuxRowShown(notes, 'notes', flow, {}), true);
eq('a web app keeps LordOS\'s Edit menu (its only one)', M.linuxRowShown(web, 'web:whatsapp', flow, {}), true);
eq('a theme that says nothing: the row as before', M.linuxRowShown(libre, key, undeclared, {}), true);
eq('no theme known (a test, the login screen): the row', M.linuxRowShown(libre, key, null, {}), true);

// ---- the per-app checkbox ----
const s0 = { linuxMenuRow: { 'desktop:gimp': true, 'bad key with spaces': true, 'desktop:x': 'yes' } };
eq('cleanRowPrefs keeps true entries with a key', M.cleanRowPrefs(s0.linuxMenuRow), { 'desktop:gimp': true });
eq('cleanRowPrefs: not an object', [M.cleanRowPrefs(null), M.cleanRowPrefs([1])], [{}, {}]);
const on = M.linuxRowPatch(s0, key, true);
eq('turning it on adds the app, keeps the others', on, { linuxMenuRow: { 'desktop:gimp': true, [key]: true } });
eq('turning it off removes only that app', M.linuxRowPatch({ linuxMenuRow: on.linuxMenuRow }, key, false), { linuxMenuRow: { 'desktop:gimp': true } });
eq('a key that isn\'t one: no patch', [M.linuxRowPatch(s0, '', true), M.linuxRowPatch(s0, 'a b', true), M.linuxRowPatch(s0, 42, true)], [{}, {}, {}]);
eq('a missing setting (every settings.json before 0.8.9.6.3): no app keeps it', M.cleanRowPrefs(undefined), {});
{
  const many = {};
  for (let i = 0; i < 500; i++) many[`desktop:a${i}`] = true;
  eq('at most ROW_PREFS_MAX apps', Object.keys(M.cleanRowPrefs(many)).length, M.ROW_PREFS_MAX);
}

// ---- the window menu's entries ----
const keys = (list) => list.map((e) => (e === '-' ? '-' : e.key));
const dis = (list) => Object.fromEntries(list.filter((e) => e !== '-').map((e) => [e.key, e.disabled]));
const base = { has: true, tiling: true, displays: 1, desktops: true, rowToggle: true, speech: true };
eq('windows flavor (Classic, Luna, Workspaces): the system menu', keys(M.windowMenuModel({ ...base, flavor: 'windows' })),
  ['restore', 'move', 'size', 'minimize', 'maximize', '-', 'tiling', 'display', 'desktop', 'above', '-', 'speech', 'row', '-', 'close']);
eq('mac flavor (Flow\'s Window menu)', keys(M.windowMenuModel({ ...base, flavor: 'mac' })),
  ['minimize', 'maximize', 'move', 'size', '-', 'tiling', 'display', 'desktop', 'above', '-', 'speech', 'row', '-', 'close']);
eq('a native app\'s window: no row toggle, no speech', keys(M.windowMenuModel({ has: true, tiling: true })),
  ['restore', 'move', 'size', 'minimize', 'maximize', '-', 'tiling', 'desktop', 'above', '-', 'close']);
eq('tiling options off (Settings → Window options) and one display', keys(M.windowMenuModel({ has: true, tiling: false, displays: 0, desktops: false })),
  ['restore', 'move', 'size', 'minimize', 'maximize', '-', 'above', '-', 'close']);
// (0.8.9.6.4) Enter / Exit Full Screen for a LordOS window (canFullscreen): after Zoom (mac) or Maximize (windows)
{
  const dis = (l, k) => l.find((e) => e !== '-' && e.key === k)?.disabled;
  eq('mac: full screen after Zoom', keys(M.windowMenuModel({ has: true, flavor: 'mac', canFullscreen: true, desktops: false, close: false })).slice(0, 4), ['minimize', 'maximize', 'fullscreen', 'move']);
  eq('windows: full screen after Maximize', keys(M.windowMenuModel({ has: true, flavor: 'windows', canFullscreen: true, desktops: false, close: false })).slice(4, 6), ['maximize', 'fullscreen']);
  eq('no row without canFullscreen (a Linux app)', keys(M.windowMenuModel({ has: true, flavor: 'mac' })).includes('fullscreen'), false);
  eq('full screen: the row stays enabled (Exit Full Screen)', dis(M.windowMenuModel({ has: true, flavor: 'mac', canFullscreen: true, fullscreen: true }), 'fullscreen'), false);
  eq('locked or picture-in-picture: disabled', [dis(M.windowMenuModel({ has: true, canFullscreen: true, locked: true }), 'fullscreen'), dis(M.windowMenuModel({ has: true, canFullscreen: true, pip: true }), 'fullscreen')], [true, true]);
}
eq('the theme\'s own rows before Always on Top', keys(M.windowMenuModel({ has: true, extra: 2, desktops: false, close: false })),
  ['restore', 'move', 'size', 'minimize', 'maximize', '-', 'extra', 'extra', 'above']);
eq('extra rows keep their index', M.windowMenuModel({ has: true, extra: 2 }).filter((e) => e.key === 'extra').map((e) => e.index), [0, 1]);
eq('normal window: Restore off, Move and Size on', dis(M.windowMenuModel({ has: true })),
  { restore: true, move: false, size: false, minimize: false, maximize: false, desktop: false, above: false, close: false });
eq('maximized: Restore on, Maximize, Move and Size off', dis(M.windowMenuModel({ has: true, maximized: true })),
  { restore: false, move: true, size: true, minimize: false, maximize: true, desktop: false, above: false, close: false });
eq('snapped: Restore on', dis(M.windowMenuModel({ has: true, snapped: 'left' })).restore, false);
eq('locked display (Workspaces\' padlock): no tiling, display or desktop rows', keys(M.windowMenuModel({ has: true, locked: true, tiling: true, displays: 2 })),
  ['restore', 'move', 'size', 'minimize', 'maximize', '-', 'above', '-', 'close']);
eq('no window: everything off', Object.values(dis(M.windowMenuModel({ has: false }))).every(Boolean), true);

// ---- who draws it: show_window_menu and Alt+Space ----
// An app's own bar (xdg_toplevel.show_window_menu, server/src/wl/wl.c top_menu → sdk/wayland.js 'menu' → wm.showWindowMenu)
// comes from a window that draws its own title bar: every theme draws its window menu there. Alt+Space on a window with
// the theme's frame: the theme when it declares "windowMenu", else the SDK's own menu.
eq('declaring theme draws every window menu', [M.windowMenuRoute(flow, libre), M.windowMenuRoute(flow, gtk), M.windowMenuRoute(flow, notes)], ['theme', 'theme', 'theme']);
eq('a theme that says nothing: its own for an app with its own bar', M.windowMenuRoute(undeclared, gtk), 'theme');
eq('…the SDK\'s for a framed window (Alt+Space works in every theme)', [M.windowMenuRoute(undeclared, libre), M.windowMenuRoute(undeclared, notes), M.windowMenuRoute(null, libre)], ['sdk', 'sdk', 'sdk']);
{
  const wl = fs.readFileSync(path.join(root, 'sdk/wayland.js'), 'utf8');
  eq('wayland.js: show_window_menu opens the window menu at the point', /case 'menu':[^\n]*wm\.showWindowMenu\(id, d\.x, d\.y\)/.test(wl), true);
  const c = fs.readFileSync(path.join(root, 'server/src/wl/wl.c'), 'utf8');
  eq('wl.c: xdg_toplevel.show_window_menu is answered', /\.show_window_menu = top_menu/.test(c) && /emit\(s, "menu"/.test(c), true);
  const sc = fs.readFileSync(path.join(root, 'sdk/shortcuts.js'), 'utf8');
  eq('shortcuts.js: Alt+Space opens the focused window\'s menu', /keys: \['Alt\+Space'\], run: openFocusedWindowMenu/.test(sc), true);
}

// ---- where Alt+Space opens it ----
eq('under the start of the title bar', M.windowMenuAnchor({ x: 100, y: 50, w: 800, h: 600 }, 34, false), { x: 106, y: 86 });
eq('right to left: under its end', M.windowMenuAnchor({ x: 100, y: 50, w: 800, h: 600 }, 34, true), { x: 894, y: 86 });
eq('a window with its own bar: at its top', M.windowMenuAnchor({ x: 0, y: 0, w: 400, h: 300 }, 0, false), { x: 6, y: 2 });

// ---- keyboard Move and Size ----
const f = { x: 100, y: 100, w: 400, h: 300 }, area = { x: 0, y: 30, w: 1280, h: 770 };
eq('Move: an arrow moves by KEY_STEP', M.keyStep(f, 'move', 'ArrowRight', false, area), { ...f, x: 100 + M.KEY_STEP });
eq('Move: Shift moves by KEY_FINE', M.keyStep(f, 'move', 'ArrowUp', true, area), { ...f, y: 100 - M.KEY_FINE });
eq('Move: never above the work area', M.keyStep({ ...f, y: 32 }, 'move', 'ArrowUp', false, area).y, 30);
eq('Move: a corner of the bar stays on screen', M.keyStep({ ...f, x: 1250 }, 'move', 'ArrowRight', false, area).x, 1280 - 48);
eq('Size: right and down grow the end and bottom edges', M.keyStep(f, 'size', 'ArrowDown', false, area), { ...f, h: 300 + M.KEY_STEP });
eq('Size: never under the app\'s minimum', M.keyStep({ ...f, w: 170 }, 'size', 'ArrowLeft', false, area, [160, 100]).w, 160);
eq('Size: never past the work area', M.keyStep({ ...f, x: 1000, w: 270 }, 'size', 'ArrowRight', false, area).w, 280);
eq('another key: the frame as it was', M.keyStep(f, 'move', 'a', false, area), f);

// ---- every official theme declares it, with its openers (docs/THEMES-GUIDE.md) ----
const WANT = {
  default: ['titlebarRightClick', 'altSpace', 'menuBar'],
  classic: ['icon', 'titlebarRightClick', 'altSpace'],
  workspaces: ['icon', 'titlebarRightClick', 'altSpace', 'button'],
  luna: ['icon', 'titlebarRightClick', 'altSpace'],
};
for (const [id, want] of Object.entries(WANT)) {
  const meta = cleanThemeMeta(JSON.parse(fs.readFileSync(path.join(root, 'themes', id, 'theme.json'), 'utf8')), id);
  const wmn = M.themeWindowMenu(meta);
  eq(`${id}: declares windowMenu, no LordOS row for Linux apps`, [wmn.declared, wmn.linuxMenuRow], [true, false]);
  eq(`${id}: openers`, wmn.openers, want);
  // its frame draws the window menu (w.windowMenu) from the SDK's items, for its own frame and for an app's own bar
  const src = fs.readFileSync(path.join(root, 'themes', id, 'components', 'Window.jsx'), 'utf8');
  eq(`${id}: the window menu is the SDK's`, /systemMenuItems\(win\.id/.test(src), true);
  eq(`${id}: a right click on the title bar opens it`, /onContextMenu=/.test(src) && /openWindowMenu\(win\.id, \{ x: e\.x, y: e\.y \}\)/.test(src), true);
}
{
  const bar = fs.readFileSync(path.join(root, 'themes/default/components/MenuBar.jsx'), 'utf8');
  eq('Flow: the menu bar\'s Window menu is the window menu for a Linux app', /linuxOnly \? systemMenuItems\(focused, \{ flavor: 'mac' \}\)/.test(bar), true);
}

console.log(`window-menu-model-test: ${n - bad}/${n} ok${bad ? `, ${bad} FAILED` : ''}`);
process.exit(bad ? 1 : 0);
