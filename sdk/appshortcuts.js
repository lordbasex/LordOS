// appshortcuts.js — the person's own shortcuts that open an app (Settings → Keyboard → App shortcuts, GitHub #310;
// the rules in appshortcutsmodel.js, docs/SHORTCUTS.md "App shortcuts"). In the SDK, so they work in every theme.
//
//   startAppShortcuts()        called once by startShell: the dispatcher (sdk/shortcuts.js) asks this module last,
//                              after the theme's and LordOS's own keys, about a key nobody took
//   useAppShortcuts()          the bindings, for Settings
//   checkAppShortcut(i)        combo → a problem (appshortcutsmodel.js comboProblem) or null, for a KeyComboField
//   addAppShortcut(app) …      Settings' changes, kept in settings.json → appShortcuts ([] until the person adds one)
//
// What a binding can do: open one app the launcher lists, through launchApp (the Dock's own path: wm.open,
// lord.apps.launchPackage, lord.apps.launch, lord.apps.launchFlatpak, a web app's launch). It stores no command, no
// argument and no path, and it is resolved again at every press: an app that is gone opens nothing.
// An AI agent's key never runs one (lord.hands.injecting): an agent opens apps through Hands' own open_app, with its
// checks, and gets no second way in. The login screen has no dispatcher (it never calls startShell), and a locked
// session gets no keys.
import { settings, useSettings } from './settings.js';
import { t } from './i18n.js';
import { notify } from './notify.js';
import { windows } from './windows.js';
import { launchApp, launcherAppsNow } from './apps.js';
import { dockActivate, dockIdOf, launcherIdOf } from './dock.js';
import { setLastShortcut, shortcutReserved } from './shortcuts.js';
import { comboOfKey } from './globalshortcutsmodel.js';
import { cleanBindings, comboProblem, resolveBinding, bindingFor, actionFor, withBinding, withoutBinding, withKeys, withFocus } from './appshortcutsmodel.js';

export const appShortcutsOf = (s = settings.get()) => cleanBindings(s.appShortcuts);
export function useAppShortcuts() { const [s] = useSettings(); return appShortcutsOf(s); }
const save = (list) => settings.set({ appShortcuts: list });

const agentKey = () => {
  try { return typeof lord !== 'undefined' && typeof lord.hands?.injecting === 'function' && !!lord.hands.injecting(); } catch (e) { return false; }
};

// The windows of an app, as the Dock groups them
const windowsOf = (app) => windows.get().filter((w) => launcherIdOf(w) === app.id);

export function runAppShortcut(b) {
  const app = resolveBinding(b, launcherAppsNow());
  if (!app) { notify({ app: 'settings', title: t('settings.kb.appshort.missing', { app: b.name }) }); return false; }
  const wins = windowsOf(app);
  if (actionFor(b, wins.length) === 'focus') { dockActivate({ id: dockIdOf(app) || app.id, windows: wins, launcherId: app.id }, { toggle: false }); return true; }
  return launchApp(app.id) !== false;
}

// A key nobody took (sdk/shortcuts.js): true when it was an app shortcut's
function onKey(e) {
  const raw = settings.get().appShortcuts;
  if (!Array.isArray(raw) || !raw.length) return false;
  const b = bindingFor(cleanBindings(raw), comboOfKey(e));
  if (!b) return false;
  if (agentKey()) return false;                 // not an agent's: the key goes on as if there were no shortcut
  runAppShortcut(b);
  return true;
}

export function startAppShortcuts() { setLastShortcut(onKey); }

// ---- Settings → Keyboard ----

export function checkAppShortcut(i) {
  return (combo) => comboProblem(combo, { reserved: shortcutReserved, others: appShortcutsOf().filter((_, j) => j !== i).map((b) => b.keys).filter(Boolean) });
}
// A binding whose keys the theme in use, or LordOS, has for something else now (chosen under another theme): told in its row
export const appShortcutShadowed = (b) => !!b.keys && shortcutReserved(b.keys);
export const addAppShortcut = (app) => save(withBinding(appShortcutsOf(), app));
export const removeAppShortcut = (i) => save(withoutBinding(appShortcutsOf(), i));
export const setAppShortcutKeys = (i, keys) => save(withKeys(appShortcutsOf(), i, keys));
export const setAppShortcutFocus = (i, focus) => save(withFocus(appShortcutsOf(), i, focus));
