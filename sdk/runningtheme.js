// runningtheme.js — (0.8.9.6.3) what the window frames need to know about the theme running in this session, read once
// from its theme.json (lord.themes.list, checked by sdk/thememeta.js): its id (the per-style window button side,
// settings.windowButtonsByTheme), its own side for the buttons ("windowButtonsDefault") and whether it lets the person
// move them ("windowButtonSide" in "supports"). A theme switch starts a new session of the theme's code, so it is
// never stale. Without lord.themes (a test, the login screen) the theme's code decides, as before 0.8.9.6.3.
import { cleanThemeMeta } from './thememeta.js';
import { themeWindowMenu } from './windowmenumodel.js';

let cached = null;
export function runningTheme() {
  if (cached) return cached;
  // windowMenu (sdk/windowmenumodel.js themeWindowMenu): whether the theme opens the SDK's window menu, from where, and
  // whether a Linux app keeps LordOS's menu row; unknown: LordOS's row stays, as before 0.8.9.6.3
  const none = { id: '', buttonsDefault: '', followsSide: true, windowMenu: themeWindowMenu(null), fullscreenDesktops: false, supports: null, cube: false, background: '' };
  try {
    const t = typeof lord !== 'undefined' && lord.themes && typeof lord.themes.list === 'function' ? lord.themes.list().find((x) => x.current) : null;
    if (!t) return none;                  // not known yet: asked again next time
    let meta = {};
    try { meta = t.meta ? JSON.parse(t.meta) : {}; } catch (e) { meta = {}; }
    const m = cleanThemeMeta(meta, t.id);
    cached = { id: String(t.id), buttonsDefault: m.windowButtonsDefault,
      // a theme that says nothing about its settings (supports null) keeps its own side, as Settings offers no choice
      followsSide: Array.isArray(m.supports) && m.supports.includes('windowButtonSide'), windowMenu: themeWindowMenu(m),
      // (0.8.10) it hides its bars over a full-screen desktop (sdk/windows.js useFullscreenBars), so full screen may get
      // a desktop of its own (fullscreenDesktopsOn). An official theme only: a community theme's code has no
      // useFullscreenBars or FullscreenEdge (sdk/themeapi.js), so its bars would stay over the window
      fullscreenDesktops: !m.community && Array.isArray(m.supports) && m.supports.includes('fullscreenDesktops'),
      // the cleaned "supports" list (sdk/thememeta.js), null when the theme says nothing: what the SDK's own effects ask
      supports: Array.isArray(m.supports) ? m.supports : null,
      // the desktop cube (sdk/cube.js): any theme that lists it, community themes too since 2026-12-06 (lord-server's
      // guards decide when it opens: server/src/cube/gate.c, guard.c)
      cube: Array.isArray(m.supports) && m.supports.includes('cube'),
      // its desktop's background instead of a wallpaper (sdk/thememeta.js themeBackground): 'aquarium' or ''
      background: m.background };
    return cached;
  } catch (e) {
    return none;
  }
}
