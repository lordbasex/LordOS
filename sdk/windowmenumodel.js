// windowmenumodel.js — (0.8.9.6.3) "Linux apps: one menu bar", as plain data (tested by
// server/tests/window_menu_model_test.mjs). sdk/windowmenu.js turns it into the menu every theme shows.
//
// A Linux app (GTK, Qt, Electron, XWayland, Flatpak or .deb: every window of the Wayland server that isn't one of
// LordOS's own) has its own menus. LordOS used to add its own row under the title bar for them (Edit with Speech,
// Window, Help), so LibreOffice showed two rows of menus. In a theme that declares "windowMenu" (theme.json
// "supports"), that row is gone for those apps, and what it offered moves to the window menu: the one menu of the
// window's own, opened from the app's icon in the title bar, a right click on the title bar, Alt+Space, the theme's
// own button (Workspaces' ⋯, Meridian's ≡) or the menu bar (Flow's Window), and from the app's own bar
// (xdg_toplevel.show_window_menu: a GNOME header bar, Chrome's tab strip).
//
//   OPENERS                       the openers a theme may name in theme.json "windowMenu": { "opener": [...] }
//   cleanWindowMenu(v)            theme.json "windowMenu", checked: { opener: [...], linuxMenuRow } or null
//   themeWindowMenu(meta)         what the running theme does (a cleanThemeMeta result): { declared, openers, linuxMenuRow }
//   ownMenusWindow(w)             a Linux app's window, with menus of its own (not a web app, an isolated LordOS app)
//   cleanRowPrefs(v)              settings.linuxMenuRow, checked: { <app key>: true } (the apps that bring the row back)
//   linuxRowShown(w, key, theme, prefs)  does LordOS's row show in this window
//   linuxRowPatch(settings, key, on)     the settings patch for "Show LordOS's menu row in this app"
//   windowMenuModel(state)        the window menu's entries, in order (keys and separators)
//   windowMenuRoute(theme, win)   who draws a window menu asked from the keyboard: the theme or the SDK
//   windowMenuAnchor(frame, top, rtl)  where Alt+Space opens it: under the start of the title bar
//   keyStep(frame, mode, key, fine, area, min)  one arrow key of the keyboard Move or Size (the window menu's)
//
// A theme that doesn't declare "windowMenu" keeps today's behaviour: LordOS's row stays, so no Linux app loses the
// window's options. Alt+Space works in every theme (lord-server keeps it from the app, server/src/wl/keygrab.c).

export const OPENERS = ['icon', 'titlebarRightClick', 'altSpace', 'button', 'menuBar'];
// a theme that declares "windowMenu" without saying how it opens: the app's icon, a right click and Alt+Space
export const DEFAULT_OPENERS = ['icon', 'titlebarRightClick', 'altSpace'];

export function cleanWindowMenu(v) {
  if (!v || typeof v !== 'object' || Array.isArray(v)) return null;
  const list = Array.isArray(v.opener) ? v.opener.slice(0, 16) : typeof v.opener === 'string' ? [v.opener] : [];
  const seen = new Set(list.filter((x) => typeof x === 'string'));
  return { opener: OPENERS.filter((k) => seen.has(k)), linuxMenuRow: v.linuxMenuRow === true };
}

// meta: { supports, windowMenu } as cleanThemeMeta gives them. Alt+Space is always an opener.
export function themeWindowMenu(meta) {
  const m = meta && typeof meta === 'object' ? meta : {};
  const declared = Array.isArray(m.supports) && m.supports.includes('windowMenu');
  if (!declared) return { declared: false, openers: ['altSpace'], linuxMenuRow: true };
  const wmn = m.windowMenu && typeof m.windowMenu === 'object' ? m.windowMenu : null;
  const own = wmn && Array.isArray(wmn.opener) && wmn.opener.length ? wmn.opener : DEFAULT_OPENERS;
  const openers = OPENERS.filter((k) => own.includes(k) || k === 'altSpace');
  return { declared: true, openers, linuxMenuRow: !!(wmn && wmn.linuxMenuRow === true) };
}

// A window of the Wayland server (linux#<surface>) that is an app with its own menus: not a web app (lord-web: its
// page has no menus, LordOS's Edit menu is its only one) and not an isolated LordOS app (its menus are LordOS's).
export function ownMenusWindow(w) {
  if (!w || !String(w.id || '').startsWith('linux#')) return false;
  const a = w.args || {};
  return !a.web && !a.pkg && !a.notice;
}

const KEY = /^[A-Za-z0-9:._@+#-]{1,200}$/;
export const ROW_PREFS_MAX = 200;
export function cleanRowPrefs(v) {
  if (!v || typeof v !== 'object' || Array.isArray(v)) return {};
  const out = {};
  for (const [k, on] of Object.entries(v).slice(0, ROW_PREFS_MAX)) if (KEY.test(k) && on === true) out[k] = true;
  return out;
}

// key: the app the window belongs to (sdk/dock.js launcherIdOf: "desktop:…", "flatpak:…", "linux:<app id>");
// theme: themeWindowMenu(); prefs: cleanRowPrefs(settings.linuxMenuRow)
export function linuxRowShown(w, key, theme, prefs) {
  if (!ownMenusWindow(w)) return true;                  // LordOS's own windows: their menus are the real ones
  if (!theme || !theme.declared) return true;           // a theme that says nothing: the row as before
  if (theme.linuxMenuRow) return true;
  return !!(prefs && typeof key === 'string' && prefs[key] === true);
}

export function linuxRowPatch(settings, key, on) {
  if (typeof key !== 'string' || !KEY.test(key)) return {};
  const cur = cleanRowPrefs(settings && settings.linuxMenuRow);
  if (on) cur[key] = true;
  else delete cur[key];
  return { linuxMenuRow: cur };
}

// The window menu's entries. state:
//   flavor     'windows' (Classic, Luna, Workspaces, Celeste: a system menu) or 'mac' (Flow's Window menu)
//   has        a window (false: everything disabled)
//   maximized, snapped, fullscreen, pip, locked, above
//   tiling     Settings → Appearance → Window options → Show tiling options
//   displays   the other displays (count); desktops: offer Move to Desktop
//   extra      the theme's own entries (Workspaces: Move to activity, Pin) count, placed before Always on Top
//   speech     reading aloud is on and LordOS's row (which had it) is hidden in this window
//   rowToggle  the window is a Linux app's in a theme that declares "windowMenu": the per-app checkbox shows
//   close      a Close row (Flow's menu-bar menu has one too)
//   canFullscreen  (0.8.9.6.4) the shell can put this window full screen (a LordOS app's): an Enter / Exit Full Screen row
// Entries: 'restore', 'move', 'size', 'minimize', 'maximize', 'fullscreen', 'tiling', 'display', 'desktop', 'extra', 'above',
// 'speech', 'row', 'close' and '-'; each but '-' as { key, disabled }.
export function windowMenuModel(state) {
  const s = state && typeof state === 'object' ? state : {};
  const has = s.has !== false;
  const big = !!(s.maximized || s.fullscreen);
  const fixed = !has || big || !!s.pip || !!s.locked;
  const e = (key, disabled = false) => ({ key, disabled: !has || !!disabled });
  const out = [];
  if (s.flavor === 'mac') {
    out.push(e('minimize'), e('maximize', s.locked));
    if (s.canFullscreen) out.push(e('fullscreen', s.pip || s.locked));
    out.push(e('move', fixed), e('size', fixed));
  } else {
    out.push(e('restore', !(s.maximized || s.snapped) || s.locked), e('move', fixed), e('size', fixed), e('minimize'),
      e('maximize', s.maximized || s.locked));
    if (s.canFullscreen) out.push(e('fullscreen', s.pip || s.locked));
  }
  const mid = [];
  if (s.tiling && !s.locked) mid.push(e('tiling', s.fullscreen || s.pip));
  if ((s.displays || 0) > 0 && !s.locked) mid.push(e('display'));
  if (s.desktops !== false && !s.locked) mid.push(e('desktop'));
  for (let i = 0; i < (s.extra || 0); i++) mid.push({ key: 'extra', index: i, disabled: !has });
  mid.push(e('above', s.pip || s.fullscreen));
  out.push('-', ...mid);
  const opts = [];
  if (s.speech) opts.push(e('speech'));
  if (s.rowToggle) opts.push(e('row'));
  if (opts.length) out.push('-', ...opts);
  if (s.close !== false) out.push('-', e('close'));
  return out;
}

// Who draws a window menu (wm.showWindowMenu) asked for from the keyboard (Alt+Space): a theme that declares
// "windowMenu" draws it for every window, and every theme has drawn it for a window with its own title bar (the app
// asks for it, xdg_toplevel.show_window_menu); for any other window of a theme that says nothing, the SDK does.
export function windowMenuRoute(theme, w) {
  if (theme && theme.declared) return 'theme';
  if (w && w.args && w.args.csd) return 'theme';
  return 'sdk';
}

// Where Alt+Space opens the menu: under the start of the title bar (where the app's icon is), inside the frame.
// top: how tall the frame's title bar is (the theme's chrome; 0 for a window that draws its own).
export function windowMenuAnchor(frame, top, rtl) {
  const f = frame || { x: 0, y: 0, w: 0, h: 0 };
  const y = Math.round(f.y + Math.max(0, Math.min(top || 0, f.h)) + 2);
  return { x: Math.round(rtl ? f.x + f.w - 6 : f.x + 6), y };
}

// The window menu's Move and Size from the keyboard (a system menu's): each arrow moves the window, or its end and
// bottom edges, by STEP px (FINE with Shift), inside the work area; Size never goes under the app's minimum.
export const KEY_STEP = 24, KEY_FINE = 4;
const ARROWS = { ArrowLeft: [-1, 0], ArrowRight: [1, 0], ArrowUp: [0, -1], ArrowDown: [0, 1] };
export function keyStep(frame, mode, key, fine, area, min) {
  const d = ARROWS[key];
  if (!d || !frame) return frame;
  const n = fine ? KEY_FINE : KEY_STEP;
  const a = area || { x: -1e6, y: -1e6, w: 2e6, h: 2e6 };
  const [mw, mh] = Array.isArray(min) ? min : [160, 100];
  const f = { x: frame.x, y: frame.y, w: frame.w, h: frame.h };
  if (mode === 'size') {
    f.w = Math.max(mw, Math.min(f.w + d[0] * n, a.x + a.w - f.x));
    f.h = Math.max(mh, Math.min(f.h + d[1] * n, a.y + a.h - f.y));
  } else {
    // at least a corner of the title bar stays in the work area, so it can always be grabbed again
    f.x = Math.max(a.x - f.w + 48, Math.min(f.x + d[0] * n, a.x + a.w - 48));
    f.y = Math.max(a.y, Math.min(f.y + d[1] * n, a.y + a.h - 32));
  }
  return f;
}
