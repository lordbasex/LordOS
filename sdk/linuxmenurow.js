// linuxmenurow.js — (0.8.9.6.3) "Linux apps: one menu bar": does LordOS's menu row (Edit with Speech, Window, Help)
// show under a window's title bar? A Linux app has its own menus, so in a theme that declares "windowMenu"
// (sdk/runningtheme.js) it doesn't, unless the person brought it back for that app from the window menu
// (settings.linuxMenuRow, by the app's launcher key). The rule itself is sdk/windowmenumodel.js.
//
//   linuxMenuKey(w)            the app a window belongs to, as the setting keys it (sdk/dock.js launcherIdOf)
//   linuxMenuRowShown(w)       the row shows in this window (every LordOS window: true)
//   useLinuxMenuRow(w)         the same, drawn again when the setting changes
//   offersRowToggle(w)         the window menu has "Show LordOS's menu row in this app" for this window
//   setLinuxMenuRow(w, on)     that checkbox
import { useStore } from './store.js';
import { settings } from './settings.js';
import { runningTheme } from './runningtheme.js';
import { launcherIdOf } from './dock.js';
import { linuxRowShown, linuxRowPatch, cleanRowPrefs, ownMenusWindow } from './windowmenumodel.js';

export function linuxMenuKey(w) {
  try { return w ? String(launcherIdOf(w) || '') : ''; } catch (e) { return ''; }
}
export function linuxMenuRowShown(w, s = settings.get()) {
  if (!ownMenusWindow(w)) return true;
  return linuxRowShown(w, linuxMenuKey(w), runningTheme().windowMenu, cleanRowPrefs(s && s.linuxMenuRow));
}
export function useLinuxMenuRow(w) {
  useStore(settings, (s) => s.linuxMenuRow);
  return linuxMenuRowShown(w);
}
export function offersRowToggle(w) {
  const m = runningTheme().windowMenu;
  return ownMenusWindow(w) && !!m && m.declared && !m.linuxMenuRow;
}
export function setLinuxMenuRow(w, on) {
  const p = linuxRowPatch(settings.get(), linuxMenuKey(w), on);
  if (p.linuxMenuRow) settings.set(p);
}
