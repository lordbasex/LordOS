// thememeta.js — what a theme's theme.json may tell Settings besides its name (0.8.9, Workspaces), as plain data
// (tested by server/tests/theme_meta_test.mjs). Settings uses it instead of knowing each theme by its id; the bundled
// Flow and Classic declare only their author, email, organization and license (0.8.9.6.2) and keep their own pictures and pages.
//
//   sketch         { rail, pills, frame, menubar, dock, taskbar }: booleans for Settings → Appearance's drawn picture
//   options        [{ key, label, hint, choices: [[value, label]] | toggle: true, default }]: the theme's own choices,
//                  shown under Desktop style while it is the current theme and stored in
//                  settings.themeOptions[<theme id>][key] (one key for every theme: a theme's id can't reach another
//                  setting)
//   desktopArrows  true: the theme follows Settings → Keyboard's ⌃ arrows for desktops (as Flow does)
//   wallpaper      { id: <id>, slideshow: true }: (0.8.9.6.3) the picture of a user who never chose one (settings.wallpaper
//                  null): a built-in picture's id or a catalog picture's (Settings → Wallpaper's collections; the SDK
//                  makes it cat:<id>, sdk/wallpapers.js themeWallpaperRef), and Settings → Wallpaper's slideshow
//                  (sdk/slideshowmodel.js). "default" is the same as "id" (0.8.9 to 0.8.9.6.2). Read as wallpaperId
//                  (and wallpaperDefault, its old name) and wallpaperSlideshow.
//   mode           "light" | "dark": (0.8.9.6.3) the mode the theme starts in when the person switches to it and never
//                  used it in another mode (Luna: light). Read as defaultMode; applied by themes.use through
//                  themeModePatch, never while Settings → Appearance → Mode is Automatic.
//   displayApps    true: the theme offers the apps used on each display (sdk/displayapps.js); Settings shows, with its
//                  options, the switch that records them and "Clear"
//   community      true: a theme LordOS didn't make; Settings → Appearance marks it "Community · unofficial"
//   author         who made it (plain text, at most 80 characters; "author pending" or none reads as an unknown author)
//   license        its license as an SPDX expression ("MIT", "GPL-3.0-or-later", "MIT OR Apache-2.0")
//   version        its own version ("1.2.0", "0.3.1-beta"); the official themes have none and show LordOS's
//   minLordOS      (0.8.9.6.2) the oldest LordOS release it runs on ("0.8.9.6.2": two to six numbers, nothing else);
//                  on an older one Settings → Appearance says "Needs LordOS ‹version› or later" instead of Apply and
//                  themes.use refuses it (lordosAtLeast, themeNeedsNewer)
//   email          (0.8.9.6.2) the author's contact address: one address, at most 120 characters, checked by its shape
//   organization   (0.8.9.6.2) who the author works for or publishes as: plain text, one line, at most 60 characters
//   windowButtonsDefault  (0.8.9.6.3) "left" or "right": where the theme puts its window buttons when the person
//                  didn't choose (left-to-right; mirrored right to left); with "windowButtonSide" in "supports",
//                  Settings → Appearance → Windows lets the person move them, per style (sdk/windowbuttons.js)
//   windowMenu     (0.8.9.6.3) { opener: ["icon", "titlebarRightClick", "altSpace", "button", "menuBar"], linuxMenuRow }:
//                  with "windowMenu" in "supports", where the theme opens the window menu and whether a Linux app keeps
//                  LordOS's menu row anyway (false when not said: the app's own menus are the only row). Read as
//                  windowMenu (cleanWindowMenu, sdk/windowmenumodel.js), null when absent or not an object
//   supports       (0.8.9.6.3) which of LordOS's own appearance settings the theme follows (SUPPORTS, below): Settings
//                  shows a style's General and Windows tabs and Desktop & Dock with only those, plus the ones every theme
//                  follows (lord-server or the SDK applies them: UNIVERSAL_SETTINGS). Read as `supports`: the list,
//                  without unknown or repeated names, or null when theme.json has no such field (then only the
//                  universal ones are shown: themeSupports)
//   desktopIcons   { default: bool, places: ['home' | 'trash' | 'drives' | 'internal' | 'network'] }: whether the desktop shows the
//                  Desktop folder's icons for a user who never chose (sdk/deskiconsmodel.js), and which places. Settings
//                  → Desktop & Dock shows the switch for a style that draws them ("desktopIcons" in "supports")
//
// theme.json is data (at most 4 KB, read by lord-server), never code: every field is checked here, labels must be
// locale keys of the shell catalog or (0.8.9.6.2) of the theme's own namespace "theme-<id>" (themeNamespace: a
// community theme's locales/<lang>.json, never another theme's), values short plain strings, and anything else is
// dropped. The texts behind a theme's own keys are the theme's, so they are shown through themeText (one line, no
// control or bidi-override characters, cut at a fixed length).
import { cleanWindowMenu } from './windowmenumodel.js';
import { cleanThemeDeskIcons } from './deskiconsmodel.js';

const KEY = /^[A-Za-z][A-Za-z0-9]{0,31}$/;
const LABEL = /^shell\.[A-Za-z0-9_.-]{1,80}$/;
const VALUE = /^[a-z][a-z0-9-]{0,23}$/;
const SKETCH = ['rail', 'pills', 'frame', 'menubar', 'dock', 'taskbar'];
// (0.8.9.6.3) theme.json "supports": the LordOS settings a theme may say it follows, each one a row (or a group of rows)
// in Settings that does nothing in a theme that ignores it. docs/THEMES-GUIDE.md "supports" says what each one asks of
// the theme's code.
//   accent            its colours follow Appearance → Accent color (settings.accent)
//   transparency      its surfaces follow Appearance → Transparency (settings.effects: false is opaque)
//   windowButtonSize  its title bar follows Window buttons Small / Normal / Large / Extra large and Title bar height (useWindowButtons().px, titleBarPx)
//   windowButtonSide  its window buttons follow Desktop & Dock → Title bars (useWindowButtons().order / atStart)
//   windowMenuTiling  its window menu is the SDK's (windowMenuItems), with the tiling options Windows can hide
//   snap              dragging a window to an edge snaps it (configureWindows({ snap: true })), with its switch
//   browserTabs       it gives a window that draws its own title bar (win.args.csd) only its content, so Chromium,
//                     Brave and Firefox can put their tabs in the title bar
//   dock              it has Flow's Dock and follows its position, size, magnification, hiding and recent apps (dockPrefs)
//   taskbar           it has Classic's taskbar and follows its position and alignment (taskbarPosition, taskbarAlign)
//   menuBar           its bar follows Desktop & Dock → Menu Bar's items (menuBarPrefs)
//   controlCenter     its Control Center follows the items chosen for it (menuBarPrefs cc*)
//   barOpacity        (0.8.10, GitHub #313) its bar follows Menu Bar → Bar opacity, the usual look under a window
//                     and the text's tone (barLookPrefs, barSurface); not listed: those rows are hidden for it
//   dockMinimized     (0.8.10, GitHub #314) its Dock shows minimized windows in a section of their own when the
//                     person asks for it (dockPrefs().dockMinimized, minimizedSection)
//   dockClickMinimize (0.8.10.3, GitHub #427) a click on its Dock or taskbar item goes through dockActivate(entry), so
//                     Desktop & Dock → "Minimize on click" applies (the SDK minimizes and brings back; the theme does
//                     nothing more); not listed: that row is hidden for it
//   windowMenu        (0.8.9.6.3, "Linux apps: one menu bar") it opens the SDK's window menu (systemMenuItems) for every
//                     window, from the openers its "windowMenu" field names, so a Linux app's window gets no LordOS menu
//                     row (sdk/windowmenumodel.js); not a row in Settings: a theme without it keeps the row
//   desktopIcons      (#307) it draws the Desktop folder's icons (<DesktopIcons />, docs/DESKTOP-ICONS.md) and
//                     follows Desktop & Dock → Desktop icons; not listed: that section is hidden for it
//   fullscreenDesktops  (0.8.10) full screen gets a desktop of its own (Settings → Desktop & Dock → Desktops → "Full
//                     screen in its own desktop"): its bars hide over a full-screen desktop and come back at their edge
//                     (useFullscreenBars with useEdgeReveal); without it full screen stays in place, above its bars. Official
//                     themes only for now (sdk/runningtheme.js): the community API has neither hook
//   cube              (the desktop cube, AGENTS.md "The desktop cube") desktops switch on lord-server's 3D cube when the
//                     person picks Desktop & Dock → Switch effect → Cube, and the cube's rows show (sdk/cube.js). Open to
//                     community themes too since 2026-12-06 (maintainer's decision): lord-server's guards are the
//                     protection (the cube opens only right after the person's own key, click or gesture, checked in C:
//                     server/src/cube/gate.c; snapshots never readable; Esc always closes), not the theme's origin
//   accentCustom      (0.8.10.3, GitHub #481) its colours follow an accent of the person's own (Accent color → "+",
//                     settings.accentCustom): the SDK's ThemeProvider gives it to the apps; an official theme's chrome
//                     takes it through themeStyleTokens, a community theme's reads settings.accentCustom
//   focusBorder       (0.8.10.3, #481) the SDK's WindowShell draws a border in the accent around the active window when
//                     the person turns it on (Windows → "Accent border on the active window"); nothing to do in the
//                     theme's code but frame its windows with WindowShell
//   widgetColor       (0.8.10.3, #481) the desktop widgets' cards take the colour of General → Widgets color and of each
//                     widget's own right-click menu (sdk/deskwidgets.jsx); nothing to do in the theme's code
export const SUPPORTS = ['accent', 'transparency', 'windowButtonSize', 'windowButtonSide', 'windowMenuTiling', 'snap', 'browserTabs',
  'dock', 'taskbar', 'menuBar', 'controlCenter', 'windowMenu', 'barOpacity', 'dockMinimized', 'desktopIcons',
  'fullscreenDesktops', 'cube', 'dockClickMinimize', 'accentCustom', 'focusBorder', 'widgetColor'];
// The names only LordOS's own themes may declare: a community theme's "supports" never keeps them. Empty since
// 2026-12-06 ("cube" was the only one, and community themes may support the cube now); kept as the place for the next.
export const OFFICIAL_ONLY = Object.freeze([]);
// What every theme follows without saying so, never hidden: the mode (apps get it whatever the theme draws; the Mode
// cards stay in a style's General tab), Reduce motion and the scroll bars (the SDK's controls in every app), the
// wallpaper (Settings → Wallpaper), ❖ + drag (lord-server moves the window; startShell starts it) and the desktops
// (sdk/desktops.js).
export const UNIVERSAL_SETTINGS = ['mode', 'reduceMotion', 'scrollBars', 'wallpaper', 'windowDrag', 'desktops'];
const WALLPAPER = /^[a-z][a-z0-9-]{0,47}$/;
const LICENSE = /^[A-Za-z0-9.+-]{1,40}( (OR|AND|WITH) [A-Za-z0-9.+-]{1,40}){0,3}$/;
const VERSION = /^[0-9]{1,5}(\.[0-9]{1,5}){0,3}([-+][0-9A-Za-z.-]{1,20})?$/;
// A LordOS release, as package.json writes it without a suffix: "0.8.9.6.2", "0.9", "1.0.0".
const LORDOS_VERSION = /^[0-9]{1,5}(\.[0-9]{1,5}){1,5}$/;
// A theme id that has a namespace of its own: "theme-" + id fits lord.locale.catalog's 32 characters (valid_id_dot in
// server/src/ui/js_sys.c), so at most 26.
const NS_ID = /^[A-Za-z0-9_-]{1,26}$/;
const OWN_KEY = /^[A-Za-z0-9_.-]{1,80}$/;
// Plain text on one line: no control or bidi-override characters, at most `max` characters; '' otherwise.
// eslint-disable-next-line no-control-regex
const UNSAFE = /[\u0000-\u001f\u007f-\u009f\u200e\u200f\u202a-\u202e\u2066-\u2069]/;
function plainText(v, max) {
  if (typeof v !== 'string') return '';
  if (UNSAFE.test(v)) return '';
  const s = v.trim().replace(/ +/g, ' ');
  return s && [...s].length <= max ? s : '';
}
// A theme.json author: '' when missing, invalid or still the placeholder "author pending".
export function themeAuthor(v) {
  const s = plainText(v, 80);
  return /^author pending$/i.test(s) ? '' : s;
}

// (0.8.9.6.2) The namespace of a theme's own texts: "theme-<id>" ('' for an id too long or with other characters).
// lordos-theme-kit copies a theme's locales/<lang>.json to assets/locales/<lang>/theme-<id>.json of a development tree.
export function themeNamespace(id) {
  return typeof id === 'string' && NS_ID.test(id) ? `theme-${id}` : '';
}

// A label key a theme may use: one of the shell catalog's, or one of its own namespace's (never another theme's).
function labelKey(s, ns) {
  if (typeof s !== 'string') return false;
  if (LABEL.test(s)) return true;
  return !!ns && s.startsWith(`${ns}.`) && OWN_KEY.test(s.slice(ns.length + 1));
}

// The most characters a theme's own text may show (themeText); the shell catalog's are LordOS's and shown whole.
export const THEME_TEXT_MAX = { name: 48, description: 240, label: 48, hint: 160, choice: 24 };

// A text a theme brought (its translations, its theme.json name): one line, without control or bidi-override
// characters, at most `max` characters (cut with "…"); '' for anything that isn't a string.
// eslint-disable-next-line no-control-regex
const UNSAFE_ALL = /[\u0000-\u001f\u007f-\u009f‎‏‪-‮⁦-⁩]/g;
export function themeText(v, max) {
  if (typeof v !== 'string') return '';
  const s = v.replace(UNSAFE_ALL, ' ').replace(/\s+/g, ' ').trim();
  const chars = [...s];
  return chars.length <= max ? s : `${chars.slice(0, Math.max(1, max - 1)).join('').trimEnd()}…`;
}

// The text of an option's label, hint or choice: `translate` is t(); a theme's own key (theme-<id>.…) goes through
// themeText with the length for its kind (THEME_TEXT_MAX), a shell.* key is shown as LordOS translates it.
export function themeLabel(translate, key, kind = 'label') {
  const s = translate(key);
  if (typeof key !== 'string' || !key.startsWith('theme-')) return s;
  return themeText(String(s ?? ''), THEME_TEXT_MAX[kind] || THEME_TEXT_MAX.label);
}

// A theme.json email: one plain address (local@domain.tld), at most 120 characters; '' otherwise. Shown as text, never
// opened by itself.
const EMAIL = /^[A-Za-z0-9._%+-]{1,64}@[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?(?:\.[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?)*\.[A-Za-z]{2,24}$/;
export const themeEmail = (v) => (typeof v === 'string' && v.length <= 120 && !UNSAFE.test(v) && EMAIL.test(v.trim()) ? v.trim() : '');
export const themeOrganization = (v) => plainText(v, 60);

function cleanOption(o, ns) {
  if (!o || typeof o !== 'object' || !KEY.test(o.key) || !labelKey(o.label, ns)) return null;
  const out = { key: o.key, label: o.label };
  if (labelKey(o.hint, ns)) out.hint = o.hint;
  if (o.toggle === true) return { ...out, toggle: true, default: o.default === true };
  if (!Array.isArray(o.choices)) return null;
  const choices = o.choices.filter((c) => Array.isArray(c) && VALUE.test(c[0]) && labelKey(c[1], ns)).slice(0, 6).map((c) => [c[0], c[1]]);
  if (choices.length < 2) return null;
  return { ...out, choices, default: choices.some((c) => c[0] === o.default) ? o.default : choices[0][0] };
}

// `id` is the theme's folder name: with it, labels of its own namespace (themeNamespace) are kept too.
export function cleanThemeMeta(meta, id = '') {
  const m = meta && typeof meta === 'object' && !Array.isArray(meta) ? meta : {};
  const ns = themeNamespace(id);
  const s = m.sketch && typeof m.sketch === 'object' ? m.sketch : null;
  const sketch = s ? Object.fromEntries(SKETCH.filter((k) => s[k] === true).map((k) => [k, true])) : null;
  const options = Array.isArray(m.options) ? m.options.slice(0, 8).map((o) => cleanOption(o, ns)).filter(Boolean) : [];
  const wp = m.wallpaper && typeof m.wallpaper === 'object' && !Array.isArray(m.wallpaper) ? m.wallpaper : {};
  const wpId = [wp.id, wp.default].find((x) => typeof x === 'string' && WALLPAPER.test(x)) || null;
  return { sketch: sketch && Object.keys(sketch).length ? sketch : null, options, desktopArrows: m.desktopArrows === true, displayApps: m.displayApps === true,
    wallpaperId: wpId, wallpaperDefault: wpId, wallpaperSlideshow: wp.slideshow === true,
    defaultMode: m.mode === 'light' || m.mode === 'dark' ? m.mode : '',
    community: m.community === true, author: themeAuthor(m.author), email: themeEmail(m.email), organization: themeOrganization(m.organization),
    license: typeof m.license === 'string' && LICENSE.test(m.license) ? m.license : '',
    version: typeof m.version === 'string' && VERSION.test(m.version) ? m.version : '',
    minLordOS: typeof m.minLordOS === 'string' && LORDOS_VERSION.test(m.minLordOS) ? m.minLordOS : '',
    supports: cleanSupports(m.supports, { community: m.community === true }), windowMenu: cleanWindowMenu(m.windowMenu),
    windowButtonsDefault: m.windowButtonsDefault === 'left' || m.windowButtonsDefault === 'right' ? m.windowButtonsDefault : '',
    desktopIcons: cleanThemeDeskIcons(m.desktopIcons),
    // (2026-12-06) "background": "aquarium": the style has no wallpaper, the desktop's background is the cube's live
    // aquarium (sdk/cube.js CubeBackground, docs/CUBE.md "The live background"). Only with "cube" in supports.
    background: themeBackground(m) };
}
// A theme.json's own background instead of a wallpaper: 'aquarium' (the cube's tank, live) or ''.
export const THEME_BACKGROUNDS = Object.freeze(['aquarium']);
export function themeBackground(m) {
  if (!m || typeof m !== 'object' || !THEME_BACKGROUNDS.includes(m.background)) return '';
  return Array.isArray(m.supports) && m.supports.includes('cube') ? m.background : '';
}

// (0.8.9.6.3) theme.json "supports": the names of SUPPORTS it lists (in SUPPORTS' order, each once; anything else
// dropped), or null when it isn't a list (a theme made before 0.8.9.6.3 says nothing). community: a theme LordOS didn't
// make (its theme.json says so, or it was installed from a file: sdk/index.js themes.list), which never keeps an
// OFFICIAL_ONLY name.
export function cleanSupports(v, { community = false } = {}) {
  if (!Array.isArray(v)) return null;
  const seen = new Set(v.slice(0, 64).filter((x) => typeof x === 'string'));
  return SUPPORTS.filter((k) => seen.has(k) && !(community && OFFICIAL_ONLY.includes(k)));
}
// A themes.list entry's supports with the official-only names taken out for a community theme (installed from a file
// whatever its theme.json says: t.user).
export const communitySupports = (list) => (Array.isArray(list) ? list.filter((k) => !OFFICIAL_ONLY.includes(k)) : list);

// Does Settings show `key` (one of SUPPORTS or UNIVERSAL_SETTINGS) for this theme (a themes.list entry, or anything
// with its cleaned `supports`)? The universal ones always; the others when the theme lists them. A theme that says
// nothing (supports null: every community theme made before 0.8.9.6.3, a style of the catalog not installed here) gets
// only the universal ones: showing a switch that might do nothing is worse than leaving it out.
export function themeSupports(theme, key) {
  if (UNIVERSAL_SETTINGS.includes(key)) return true;
  if (!SUPPORTS.includes(key)) return false;
  // a community theme never has an official-only name, whatever its entry says (belt and braces: cleanSupports drops it)
  if (OFFICIAL_ONLY.includes(key) && theme && (theme.community === true || theme.user === true)) return false;
  const list = theme && Array.isArray(theme.supports) ? theme.supports : null;
  return !!list && list.includes(key);
}
// Of `keys`, the ones Settings leaves out for this theme (for the note under a tab that lost rows).
export const themeHides = (theme, keys) => keys.filter((k) => !themeSupports(theme, k));
// Which of the rows a style's General and Windows tabs can lose (Appearance.jsx), in their order.
export const GENERAL_SUPPORTS = ['accent', 'transparency', 'accentCustom', 'widgetColor'];
export const WINDOWS_SUPPORTS = ['windowButtonSide', 'windowButtonSize', 'windowMenuTiling', 'browserTabs', 'focusBorder'];

// (0.8.9.6.2) Does LordOS `current` (package.json's version: "0.8.9.6.2", "0.9.0-beta", "0.8.9.6.1+ws155") run a
// theme that needs `min`? Numbers are compared one by one, a missing one is 0 and the suffix is ignored; true when
// `min` is '' or invalid (the theme doesn't say) or `current` isn't a version (a build that doesn't know its own).
const numbers = (v) => v.split('.').map((x) => Number(x));
export function lordosAtLeast(current, min) {
  if (typeof min !== 'string' || !LORDOS_VERSION.test(min)) return true;
  const base = typeof current === 'string' ? current.split(/[-+~]/)[0] : '';
  if (!/^[0-9]{1,5}(\.[0-9]{1,5}){0,5}$/.test(base)) return true;
  const a = numbers(base), b = numbers(min);
  for (let i = 0; i < Math.max(a.length, b.length); i++) if ((a[i] || 0) !== (b[i] || 0)) return (a[i] || 0) > (b[i] || 0);
  return true;
}
// The release a theme entry (themes.list) asks for when this LordOS is older than it, else ''.
export function themeNeedsNewer(theme, current) {
  const min = theme && typeof theme.minLordOS === 'string' ? theme.minLordOS : '';
  return min && !lordosAtLeast(current, min) ? min : '';
}

// (0.8.9.6.3) The settings patch for a switch from theme `from` to the theme `to` (its themes.list entry): the mode
// follows the theme. The one being left keeps the mode it had (settings.themeModes[<id>]), so coming back to it brings
// that mode back; the new one gets its own remembered mode, else its theme.json "mode" (defaultMode), else the mode
// stays as it is. With Settings → Appearance → Mode → Automatic the mode is the sun's in every theme: nothing changes.
export function themeModePatch(settings, from, to) {
  const s = settings && typeof settings === 'object' ? settings : {};
  if (s.modeAuto) return {};
  const raw = s.themeModes && typeof s.themeModes === 'object' && !Array.isArray(s.themeModes) ? s.themeModes : {};
  const memo = {};
  for (const [k, v] of Object.entries(raw)) if (/^[a-z][a-z0-9-]{0,31}$/.test(k) && (v === 'light' || v === 'dark')) memo[k] = v;
  const now = s.mode === 'light' ? 'light' : 'dark';
  if (typeof from === 'string' && from) memo[from] = now;
  const id = to && typeof to.id === 'string' ? to.id : '';
  const want = (Object.prototype.hasOwnProperty.call(memo, id) && memo[id]) || (to && (to.defaultMode === 'light' || to.defaultMode === 'dark') ? to.defaultMode : '');
  return want && want !== now ? { themeModes: memo, mode: want } : { themeModes: memo };
}

// The value of a theme option in the settings (its default when unset or not one of its choices).
export function themeOptions(settings, themeId) {
  const all = settings && settings.themeOptions && typeof settings.themeOptions === 'object' && !Array.isArray(settings.themeOptions) ? settings.themeOptions : {};
  const own = Object.prototype.hasOwnProperty.call(all, themeId) ? all[themeId] : null;
  return own && typeof own === 'object' && !Array.isArray(own) ? own : {};
}
export function themeOptionValue(settings, themeId, opt) {
  const own = themeOptions(settings, themeId);
  const v = own[opt.key];
  if (opt.toggle) return typeof v === 'boolean' ? v : opt.default;
  return opt.choices.some((c) => c[0] === v) ? v : opt.default;
}
// The settings patch that sets it (the theme's other values stay).
export function themeOptionPatch(settings, themeId, key, value) {
  const all = settings && settings.themeOptions && typeof settings.themeOptions === 'object' && !Array.isArray(settings.themeOptions) ? settings.themeOptions : {};
  return { themeOptions: { ...all, [themeId]: { ...themeOptions(settings, themeId), [key]: value } } };
}
