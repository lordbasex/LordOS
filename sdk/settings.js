// settings.js — user settings, stored in ~/.config/lordos/settings.json.
import { useRef, useSyncExternalStore } from 'react';
import { createStore } from './store.js';
import { markExistingUser } from './firststartmodel.js';
import { withWidgetCities } from './weathermodel.js';
import { moveRetiredTheme } from './themesmovedmodel.js';
import { safeGate } from './insafe.js';

const DEFAULTS = {
  searchHistory: true,   // #638, Settings → Privacy → History: Search remembers what was opened from it (sdk/spotlight.js); new key, no migration
  mode: 'dark',          // 'dark' | 'light'
  modeAuto: false,       // 0.8.9.6.3, Settings → Appearance → Mode → Automatic: dark from sunset to sunrise (sdk/automode.js); new key, no migration
  themeModes: {},        // 0.8.9.6.3, the mode last used in each theme, by id: themes.use brings it back, else the theme's theme.json "mode" (sdk/thememeta.js themeModePatch); new key, no migration
  accent: null,          // 0.8.9: null = the theme's default (azul; Workspaces: rosa, to go with its wallpaper), migration 7
  accentCustom: null,    // 0.8.10.3 (#481), Style settings → General → Accent color → "+": '#rrggbb', the person's own accent, only in a theme
                         // that lists "accentCustom" in its theme.json "supports" (sdk/stylecolorsmodel.js); null = the preset; new key, no migration
  focusBorder: null,     // 0.8.10.3 (#481), Style settings → Windows: { on, width } the accent border on the active window ("focusBorder"
                         // in "supports", sdk/stylecolorsmodel.js focusBorderPrefs); null = off; new key, no migration
  widgetColor: null,     // 0.8.10.3 (#481), Style settings → General → Widgets color: null automatic | 'accent' | a WIDGET_COLORS name
                         // ("widgetColor" in "supports"); a widget's own opts.color comes first; new key, no migration
  effects: true,         // transparency with blur
  reduceMotion: false,   // decorative animations off (Settings → Appearance)
  browserTabsInTitlebar: true,   // 0.8.4, Settings → Appearance: Chromium and Firefox draw their own bar (browserframe.js)
  browserFramePending: false,    // that switch is still waiting for Chromium to quit
  scrollBars: 'auto',    // 0.8.3, Settings → Appearance → Show scroll bars: 'auto' | 'scrolling' | 'always'
  motion: {},            // moving wallpaper per display: { '*': id, <display id>: id } (sdk/motion.jsx)
  motionFiles: {},       // id → the variant on disk
  motionUser: [],        // added videos: [{ id: 'user:…', name, path }]
  motionFpsCap: 0,       // 0.8.9.7, Settings → Wallpaper: 0 the video's own frame rate, 30 or 15 (sdk/motionmodel.js); new key, no migration
  motionBattery: 'pause',  // on battery: 'pause' | 'lower' (15 fps, pause at 20 %) | 'keep'; new key, no migration
  motionCacheMb: 1024,   // GPU memory for the loop cache (docs/MOVING-WALLPAPERS.md), 0 off; new key, no migration
  wallpaperImages: [],   // the user's own pictures, newest first: ids 'image:<name>' (sdk/wallpapers.js)
  wallpaper: null,       // 0.8.9: null = the theme's default (Alma Celestial; Workspaces: Cyberpunk City HD's panorama),
                         // migration 5. 0.8.2–0.8.8: 'lumo-celestial' saved for everyone; before: 'aurora', still available
  slideshow: null,       // 0.8.9, Settings → Wallpaper in Workspaces: { on, category, every, perDisplay } (sdk/slideshowmodel.js); new key, no migration
  weather: { on: false },  // { on, unit, city }: city is the default (0.8.9.1: each widget has its own, opts.city; weathermodel.js)
  playerStreams: [],        // 0.8.8.10: the Player's saved streams [{ name, url, user }] (no password: the keyring has it)   // 0.8.8.10: the weather widget asks Open-Meteo only once turned on (sdk/weathermodel.js)
  deskWidgets: [],      // 0.8.8.10: Workspaces' desktop widgets, [{ id, type, x, y }] (sdk/deskwidgets.jsx)
  wallpapers: {},       // 0.8.8.10: a display's own picture, { [connector]: id } (sdk/wallpapers.js wallpaperIdFor)
  wallpaperQuality: 'auto',   // 0.8.9.6.2, Settings → Wallpaper → Quality of the catalog's still pictures: 'auto' (4K only on a display
                              // above 1920 × 1080) | 'hd' | '4k' (sdk/wallpapergallery.js); new key, no migration
  keyboard: null,        // before M5; now keyboards (see keyboard.js). It was 'latam' until 0.8.8.6 (#55)
  keyboards: null,       // [{ layout, variant }] from xkb-data
  keyboardIndex: 0,
  imeWords: true,        // 0.8.10.6 (#537), Settings → Keyboard: the Japanese input method remembers the words chosen (sdk/ime.js); new key, no migration
  language: null,        // interface language ('es', 'en', 'pt', 'fr', 'it', 'zh-Hant'…); null = the region's
  loginLanguage: null,   // the login screen's own settings only (themes/greeter/language.js, #341): the language picked in its menu; null = the computer's
  languages: null,       // preferred languages in order, the first is `language` (Settings → Language & Region); null = en, es, pt
  region: '',            // formats region ('es_AR'…); '' = the language's
  theme: null,           // id of the chosen theme (folder in themes/)
  desktopCount: 1,            // 0.8.7, how many desktops (sdk/desktops.js)
  desktopNames: null,         // 0.8.8.3, their names by position, '' for the default (sdk/desktops.js)
  fullscreenDesktops: true,   // 0.8.10, full screen gets a desktop of its own where the style supports it (sdk/windows.js)
  desktopArrows: false,       // 0.8.7, Settings → Desktop & Dock: Flow's ⌃ arrows are the Desktops keys; off by default
  desktopEffect: 'slide',     // the desktop cube: Settings → Desktop & Dock → Switch effect, 'slide' | 'cube' (sdk/cubemodel.js;
                              // only a theme that lists "cube" offers it; with any other theme it is never read)
  cube: null,                 // the cube's own values { quality, glass, fish } (sdk/cubemodel.js cubePrefs; null: the defaults)
                              // since 0.8.9.1 (#201: apps keep them for moving by word), migration 8
  switcher: null,             // 0.8.7.1, Settings → Keyboard: the app switcher (switchermodel.js)
  sessionRestore: 'always',   // 0.8.7, Settings → Session: 'off' | 'ask' | 'always' (sessionrestore.jsx)
  sessionBrowsers: true,      // browsers reopen their tabs too (the browser-restore admin action)
  remoteDesks: null,          // 0.8.7, the RDP and VNC apps' saved computers (no passwords)
  databases: null,            // 0.8.8.7, Databases: { history, recent, safeMode, servers, importOffered } (apps/databases)
  logs: null,                 // 0.8.9.1 (#199), Logs: { collapsed } the sidebar groups folded (sdk/logfile.js toggleGroup); new key, no migration
  mailView: null,             // Mail roadmap stage 1: Mail's view choices when it runs in the theme's process (a test scene; apps/mail/prefs.js);
                              // isolated, Mail keeps them in its own data folder instead; new key, no migration
  camera: null,               // Camera: { key, keyName, mic, micName, mirror } which camera ('' the first) and its videos' microphone ('' the system's) (apps/camera/source.js, sdk/sourcemodel.js); migration 14
  recorder: null,             // 0.8.10.5, Voice Recorder: { mic, micName, format } its microphone ('' the system's) and export format (apps/recorder/micmodel.js); new key, no migration
  editor: null,               // 0.8.8.8 (#113), Text Editor: { recent } File → Open Recent (apps/editor/recent.js); new key, no migration
  machinesView: null,         // 0.8.8.7, Machines' library: { view, sort, show } (apps/machines/model.js libView)
  machinesSeen: null,         // after 0.8.9.5, what that library showed last: { count, shown } (model.js libSeen): its first frame's placeholders
  machinesDefaults: null,     // 0.8.9, Machines' defaults: { profile, bridge, logos, toolsAuto } (apps/machines/store.js defaultsOf; logos: the official-logos switch, off unless the person turns it on; toolsAuto: the LordOS tools in machines updated by themselves, on unless false)
  files: null,                // 0.8.7, Files → Settings (apps/files/prefs.js)
  pickerView: null,           // 0.8.8.3, the system file dialog's List / Thumbnails: { files, images } (sdk/filepickermodel.js viewFor)
  sessionSaved: null,         // { clean, windows } what was open; written by sessionrestore.jsx only
  bluetoothOff: false,        // 0.8.8.6 (#75), the user's last Bluetooth switch: applied again at login (btpowermodel.js)
  windowButtons: 'auto',      // 0.8.8.7 (#58), Settings → Desktop & Dock → Title bars: 'auto' | 'left' | 'right' (windowbuttons.js); since 0.8.9.6.3 the side of a style with no choice of its own
  windowButtonsByTheme: {},   // 0.8.9.6.3, Style settings → Windows → Window buttons: 'left' | 'right' by theme id (windowbuttons.js windowButtonsFor); new key, no migration
  launcherTerminalApps: false, // 0.8.10, Settings → Desktop & Dock → App launcher: terminal programs (Terminal=true entries, other
                              // terminal emulators) in the launcher's grid (sdk/launchergridmodel.js); off by default; new key, no migration
  appShortcuts: [],           // 0.8.10 (#310), Settings → Keyboard → App shortcuts: [{ id, kind, name, keys, focus }] (sdk/appshortcutsmodel.js);
                              // none until the person adds one; new key, no migration
  windowButtonSize: 'normal', // (#151, #219) Settings → Appearance → Window options: 'small' (0.8.10) | 'normal' | 'large' | 'xlarge', the bar and its buttons (windowbuttons.js); new key, no migration (an older LordOS reads 'small' as 'normal')
  titleBarHeightByTheme: {},  // 0.8.10, Style settings → Windows → Title bar height: px by theme id, none = the size's default (windowbuttons.js titleBarHeight); new key, no migration
  windowMaximizeMenu: true,   // 0.8.10, Style settings → Windows: the tiling menu on the maximize button (sdk/maximizemenu.jsx); new key, no migration
  windowDragModifier: 'off',  // (#219) Settings → Appearance → Window options: 'off' | 'super' | 'alt', the key held to move or resize a window from anywhere in it (moddragmodel.js); new key, no migration
  windowMenuTiling: true,     // (#151) Settings → Appearance → Window options: the Window menu's tiling layouts (windowmenu.js); new key, no migration
  linuxMenuRow: {},           // 0.8.9.6.3, the window menu's "Show LordOS's menu row in this app": { <app key>: true } for the Linux apps
                              // that keep LordOS's row in a theme that declares "windowMenu" (windowmenumodel.js); new key, no migration
  gtkAppMenus: true,          // 0.8.10, Settings → Appearance → Window options "Menus for GNOME apps in the menu bar": GTK apps' menus in
                              // Flow's bar from LordOS's curated map (gtkmenus.js); migration 11 turns the prototype's saved false on
  windowSnap: true,           // 0.8.8.10 (#182), Settings → Desktop & Dock → Windows: dragging a window to an edge snaps it (snap.js snapAllowed); new key, no migration
  x11Scaling: 'self',         // 0.8.8.8, Settings → Displays → X11 apps: 'self' (they scale themselves, sharp) | 'lordos' (wayland.js)
  appsOff: [],                // 0.8.8.8, Store → Installed → Deactivate: built-in apps turned off (appsoff.js, appsoffmodel.js)
  webAppPrefs: {},            // 0.8.8.8, Settings → Web apps: per app { badge, dockPerProfile } (webappsmodel.js webPrefs); new key, no migration
  guestLauncherKept: null,    // 0.8.9.6.2, the launcher's guest apps of machines that are off (sdk/guestappsmodel.js keptGuestItems; apps/machines/guestlaunch.js): kept so the shell asks Machines nothing at login; null: never read, read once; new key, no migration
  appsOffKept: null,         // what deactivating changed, to put back on Activate: { backupInterval } (appsoffactions.js)
  flathub: null,              // 0.8.9.3, Store → Flathub: { on, showAll, appstreamAt } (flathubmodel.js prefsOf); new key, no migration
  openWithDefaults: {},       // 0.8.9.5, Files: "Always open .exe files with …" per extension → an "Open with" provider's id (sdk/openwith.js); new key, no migration
  androidStore: null,         // 0.8.10.x, Store → Android apps: { refreshedAt } (androidstore.js; when the catalog was last fetched); new key, no migration
  storeSideWidth: null,       // 0.8.9.5, the Store's sidebar width (dragged at its edge; null: the default); new key, no migration
  cloudColors: {},            // 0.8.8.10 (#184), Settings → Cloud: a color chosen per account id (cloudmodel.js accountColor); new key, no migration
  themeOptions: {},           // 0.8.9, a theme's own choices from its theme.json "options", by theme id (thememeta.js); new key, no migration
  desktopIcons: null,         // icons on the desktop: { on: { [theme]: bool }, size, arrange, sortBy, places, display, previews, launchers, cells } (sdk/deskiconsmodel.js cleanDeskPrefs; theme.json "desktopIcons" gives the defaults); new key, no migration
  displayApps: null,          // 0.8.9.5, the apps used on each display, by connector: { v, off, displays } (sdk/displayappsmodel.js); new key, no migration
  workspaces: null,           // 0.8.9, Workspaces' activities: { v, activities } (themes/workspaces/model/activities.js); new key, no migration
  desktopChosen: false,       // 0.8.9, the first-start desktop chooser was finished (sdk/firststart.jsx); migration 5 sets it for existing users
  firstStart: null,           // 0.8.9, that chooser's step while it is open, across its live theme switches (sdk/firststartmodel.js cleanState)
};

// Per-user settings migrations (docs/UPDATES.md, "Migrations"): when an update changes the shape or
// meaning of a setting, it appends [schema, (settings) => newSettings] here. Each runs once per user,
// in order, when the session loads the file; "schema" records the last one applied. The system-wide
// migrations (as root) are the lordos package's (packaging/migrations).
export const SETTINGS_SCHEMA = 14;
// A Terminal key mapping that sends what a US keyboard's key types anyway (keys.js names keys by their
// US position): on a US keyboard it does nothing, on any other it types the wrong character. The iTerm2
// importer made them from keypad entries before 0.8.8.6 ("-" typed "/" on a Latin American keyboard).
const US_SHIFTED = { 8: '*', '=': '+' };
export function usNoopMapping(m) {
  if (!m || m.action !== 'text' || typeof m.combo !== 'string') return false;
  const k = m.combo.startsWith('Shift+') ? US_SHIFTED[m.combo.slice(6)] : /^[0-9./*+=-]$/.test(m.combo) ? m.combo : null;
  return k != null && m.param === k;
}
function dropUsNoops(list) { return Array.isArray(list) ? list.filter((m) => !usNoopMapping(m)) : list; }
const MIGRATIONS = [
  [1, (s) => s],          // 0.8.1: the schema number starts being recorded; nothing changes
  [2, (s) => {            // 0.8.8.6: Terminal mappings imported from iTerm2's keypad (usNoopMapping)
    const t = s.terminal;
    if (!t || typeof t !== 'object') return s;
    const profiles = Array.isArray(t.profiles) ? t.profiles.map((p) => (p && p.keyMap ? { ...p, keyMap: dropUsNoops(p.keyMap) } : p)) : t.profiles;
    return { ...s, terminal: { ...t, profiles, keyMap: dropUsNoops(t.keyMap) } };
  }],
  [3, (s) => {            // 0.8.8.6: a Terminal default profile that types a command when it opens (an imported
    // profile's initial text, made the default): every new tab ran it. A plain profile becomes the default, a new
    // one if there is none; the imported profile stays, a menu away (New Tab with Profile).
    const t = s.terminal;
    if (!t || typeof t !== 'object' || !Array.isArray(t.profiles) || !t.profiles.length) return s;
    const def = t.profiles.find((p) => p && p.id === t.defaultProfile) || t.profiles[0];
    if (!def || !String(def.initialText || '').trim()) return s;
    const plain = t.profiles.find((p) => p && !String(p.initialText || '').trim());
    if (plain) return { ...s, terminal: { ...t, defaultProfile: plain.id } };
    const id = t.profiles.some((p) => p && p.id === 'default') ? `default-${t.profiles.length}` : 'default';
    return { ...s, terminal: { ...t, profiles: [{ id, name: '' }, ...t.profiles], defaultProfile: id } };
  }],
  [4, (s) => {            // 0.8.8.6: 'latam' was every user's default keyboard and was saved with the rest of the
    // settings, so it reads as a choice. Nobody made it: without a list of keyboards (Settings → Keyboard) the
    // computer's layout is used (/etc/default/keyboard, sdk/keyboard.js; #55).
    if ((Array.isArray(s.keyboards) && s.keyboards.length) || s.keyboard !== 'latam') return s;
    return { ...s, keyboard: null };
  }],
  [5, (s) => {            // 0.8.9: the default wallpaper became the theme's (null), so Workspaces can have its own
    // (Cyberpunk City HD's panorama). Alma Celestial was every user's default since 0.8.2 and was saved with the rest
    // of the settings, so it reads as a choice; nobody can tell it from one. Flow and Classic show it all the
    // same (their default); only Workspaces, new in 0.8.9, shows its own. Any other picture stays.
    return s.wallpaper === 'lumo-celestial' ? { ...s, wallpaper: null } : s;
  }],
  [6, markExistingUser],  // 0.8.9: someone who already used LordOS never sees the first-start desktop chooser (firststartmodel.js)
  [7, (s) => {            // 0.8.9: the default accent became the theme's (null), so Workspaces can have its own (rosa,
    // which goes with Cyberpunk City HD). Azul was every user's default and was saved with the rest of the settings,
    // like the wallpaper in migration 5: Flow and Classic show it all the same; any other accent stays.
    return s.accent === 'azul' ? { ...s, accent: null } : s;
  }],
  [8, (s) => {            // 0.8.9.1 (#201): Flow's ⌃ arrows became off by default, so apps get ⌃← ⌃→ for moving by
    // word (❖⌃← ❖⌃→ still switch desktops). On was every user's default since 0.8.7 and was saved with the rest of the
    // settings, so it reads as a choice; nobody can tell it from one. Someone who turned them off keeps that.
    return s.desktopArrows === true ? { ...s, desktopArrows: false } : s;
  }],
  [9, withWidgetCities],  // 0.8.9.1 (#193): each weather widget keeps its own city (opts.city); the one it showed, the
                          // shared settings.weather.city, becomes its own, so choosing one on another widget never moves it
  [10, (s) => moveRetiredTheme(s, userThemeInstalled)], // 0.8.9.6.3: Celeste left LordOS (a community theme now): its
                          // users get Flow, everything else kept, and one notification (themesmovedmodel.js,
                          // themeswitch.jsx noticeMovedTheme); not someone who installed the community Celeste already
  [11, (s) => {           // 0.8.10: GTK apps' menus in Flow's bar became on by default (approved 2026-12-06). The prototype
    // before it kept gtkAppMenus false, saved with the rest of the settings, and nothing in the UI could change it, so
    // a saved false is never a choice: it turns on. The switch in Settings → Appearance → Window options is the choice.
    return s.gtkAppMenus === false ? { ...s, gtkAppMenus: true } : s;
  }],
  [12, (s) => {           // (Android release, 2026-12-21) the Android microphone choice became root's (android-mic, X28)
    if (s && s.android && s.android.mic === true) androidMicCarried = true;
    return dropAndroidMic(s);
  }],
  [13, (s) => {           // 0.8.10.3 (#405): es_ES.UTF-8 now means Spanish (Spain), es-ES. The login screen follows the
    // computer's language (themes/greeter/language.js), so one that showed Spanish on an es_ES computer would switch to
    // es-ES after the update while the desktop, whose language is saved, stays in Spanish. A screen that showed Spanish
    // without a pick of its own keeps Spanish once: the carry becomes its pick only if the computer is es_ES
    // (loginLanguage carryEs). In a person's settings the key does nothing (only the login screen reads it).
    return s && s.language === 'es' && !s.loginLanguage ? { ...s, loginCarryEs: true } : s;
  }],
  [14, moveCameraDevice], // 0.8.10.6: the Camera keeps its camera by where it is plugged in, not by /dev/videoN
];
// Migration 12: settings.android.mic leaves the settings. A true one is remembered for this session only
// (takeAndroidMicCarry), never written back: sdk/androidsys.js carryMicChoice hands it to root once (android-mic on) at
// the desktop's start. Nothing in the settings stays to turn the microphone on later; if that one ask fails, the
// microphone stays off (the person turns it on again). Anything else in settings.android stays.
let androidMicCarried = false;
// Migration 14: settings.camera.device ('/dev/video2') named another camera after a restart or once one was unplugged. It
// becomes settings.camera { key, keyName }: the port and the name (sdk/sourcemodel.js). There is no list of cameras here, so
// the number waits in settings.camera.was until the Camera's first list says which one it is (apps/camera/source.js, once).
// LordOS Studio's camera is the same everywhere.
export function moveCameraDevice(s) {
  const c = s && s.camera;
  if (!c || typeof c !== 'object' || !('device' in c)) return s;
  const { device, ...rest } = c;
  if (device === 'studio') return { ...s, camera: { ...rest, key: 'studio' } };
  return { ...s, camera: /^\/dev\/video\d{1,2}$/.test(device) ? { ...rest, was: device } : rest };
}
export function takeAndroidMicCarry() { const v = androidMicCarried; androidMicCarried = false; return v; }
export function dropAndroidMic(s) {
  const a = s && s.android;
  if (!a || typeof a !== 'object' || !('mic' in a)) return s;
  const { mic, ...rest } = a;
  return { ...s, android: rest };
}
// a theme the person installed from a file (lord.themes.list's user entries; none without lord.themes, as in tests)
function userThemeInstalled(id) {
  try { return typeof lord !== 'undefined' && !!lord.themes && lord.themes.list().some((t) => t && t.id === id && t.user === true); } catch (e) { return false; }
}
export function migrateSettings(s) {
  let out = s;
  for (const [to, fn] of MIGRATIONS) if ((out.schema || 0) < to) out = { ...fn(out), schema: to };
  return out;
}

function load() {
  try {
    const txt = lord.settings.load();
    return txt ? migrateSettings({ ...DEFAULTS, ...JSON.parse(txt) }) : { ...DEFAULTS, schema: SETTINGS_SCHEMA };
  } catch (e) {
    console.warn('unreadable settings, using the defaults:', e);
    return { ...DEFAULTS };
  }
}

// What LordOS notes down by itself: session restore's list and each window's last place while windows open, move and close,
// and the packaged apps seen, when they change. Nobody draws it: sessionrestore.jsx, windowmemory.js and packages.js read it
// from settings.get(), and so must anyone else.
const QUIET = ['sessionSaved', 'windowPlaces', 'packagedSeen'];
const all = createStore(load());         // every change: only the file's save below hears it
let heard = all.get();                   // the settings as of the last change that wasn't only those
let looked = heard;                      // the settings last looked at
export function heardSettings() {
  const s = all.get();
  if (s === looked) return heard;
  looked = s;
  for (const k of new Set([...Object.keys(heard), ...Object.keys(s)])) if (!QUIET.includes(k) && !Object.is(heard[k], s[k])) return (heard = s);
  return heard;
}
// subscribe doesn't tell of a change of only those, and the hooks below don't render for it. Each window opened wrote two of
// them about 0.75 s later: every bar item, the menu bar and the theme's root (through useDockEntries) drew the whole desktop
// again twice, and then, with nothing drawn, some 90 subscribers (the menus, the cube, the keyboard, the widgets…) still looked at
// all their settings twice: a frame 44 to 53 ms late for the window just opened, on a slow or a busy computer
// (server/tests/settings_quiet_scene.mjs).
const told = createStore(heard);
all.subscribe(() => told.set(heardSettings));
export const settings = { get: all.get, set: all.set, subscribe: told.subscribe };
// Developer timing (settings.json "debugTiming": true, no UI): opening an app logs how long its
// first window took (sdk/components.jsx AppHost, sdk/packages.js isolatedApp, docs/PRIVACY.md).
globalThis.__lordTiming = !!settings.get().debugTiming;

// the file's text: everything but the paths that may be inside a safe, whoever put them in the settings (insafe.js)
const gate = safeGate(settings.get());
export const settingsText = () => gate.text(settings.get());

let pending = 0;
all.subscribe(() => {
  clearTimeout(pending);
  pending = setTimeout(() => lord.settings.save(settingsText()), 300);
});

// Now, not in 300 ms. durable true: on the disk before this returns (session restore's last word must survive a power
// cut); it blocks the frame for that write, so it's only for that. 'queued': as durable (synced, then the folder
// synced), but on lord-server's save worker, never the frame's (session restore's autosave, #250); a later plain save
// never drops the sync.
export function saveSettingsNow(durable = false) {
  clearTimeout(pending);
  const text = settingsText();
  return durable === 'queued' ? lord.settings.save(text, false, true) : lord.settings.save(text, durable);
}

// [settings, set]: the component renders again on every change to any setting (but the QUIET ones).
export function useSettings() {
  return [useSyncExternalStore(settings.subscribe, heardSettings), settings.set];
}

// [settings, set] for a component that renders often and reads few settings (a theme's root, which holds the whole
// desktop): it renders again only when a setting it read changed. The object it gets records the keys read from it
// (while rendering, or later in a handler or an effect); spreading or listing it ({ ...s }, Object.keys,
// JSON.stringify) counts as reading every key. Values are read live: a handler sees the current setting. Whatever the
// component shows must come from this object: a helper that reads settings.get() itself is not followed (pass it
// the object instead). Before 0.8.9.5 a theme's root rendered again, synchronously, on any change to any setting:
// the session's saved windows, the Store's sidebar width, a switch in Settings.
export function useTrackedSettings() {
  const ref = useRef(null);
  if (!ref.current) ref.current = { keys: new Set(), all: false, state: null, view: null };
  const r = ref.current;
  const view = useSyncExternalStore(settings.subscribe, () => settingsView(r));
  return [view, settings.set];
}
function settingsView(r) {
  const s = settings.get();
  if (r.state === s && r.view) return r.view;
  const old = r.state;
  r.state = s;
  const heardNow = heardSettings(), heardWas = r.heard;
  r.heard = heardNow;
  if (!r.view || !old || (r.all && heardNow !== heardWas)) r.view = trackingView(r);
  else for (const k of r.keys) if (!QUIET.includes(k) && !Object.is(old[k], s[k])) { r.view = trackingView(r); break; }
  return r.view;
}
function trackingView(r) {
  return new Proxy({}, {
    get(_, k) { if (typeof k === 'string') r.keys.add(k); return settings.get()[k]; },
    has(_, k) { if (typeof k === 'string') r.keys.add(k); return k in settings.get(); },
    ownKeys() { r.all = true; return Reflect.ownKeys(settings.get()); },
    getOwnPropertyDescriptor(_, k) {
      if (typeof k === 'string') r.keys.add(k);
      const d = Reflect.getOwnPropertyDescriptor(settings.get(), k);
      return d ? { ...d, configurable: true } : undefined;
    },
    set() { return false; },
    deleteProperty() { return false; },
  });
}
