// apps.js — every app that can be opened, for the app launcher, the start menu and the Store:
//   - the LordOS apps bundled with the theme (apps/),
//   - the LordOS apps installed as a package (.lpk, see docs/NATIVE-APPS.md),
//   - the installed Linux apps (.desktop files; they open as Wayland windows),
//   - the installed web apps (lord.webapps, docs/WEBAPPS.md; kind 'web', id "web:<app>"): each one opens
//     with its first profile, through lord.webapps.launch,
//   - the apps of a Machines guest that isn't running (kind 'machine', id "vmapp:<machine id>:<hash>", sdk/guestappsmodel.js;
//     docs/VIRTUALIZATION.md 6.12): set by the Machines app in guestLauncherApps; choosing one starts that machine and
//     opens the app in apps mode (the guest's own token, only once its fresh list holds it). Never pinned to the Dock.
//
//   const list = useLauncherApps();      // [{ id, name, Icon, kind, comment, categories }]
//   launchApp(list[0].id);
//
// Linux apps are launched with lord.apps.launch(id): the server only accepts the id of an
// installed .desktop and runs its Exec line with no arguments and no shell (see server/src/apps.c).
// A terminal app (Terminal=true: htop, mc…) is not run by it: the server keeps its command and answers
// { terminal: token }, a one-shot token that opens it in a Terminal tab (lord.term.create({ app: token })).
import { createElement as h, useEffect } from 'react';
import { View, Text, Image } from '@lordos/runtime';
import { createStore, useStore } from './store.js';
import { settings } from './settings.js';
import { locale, appName, t, tOptional, tEnglish, direction } from './i18n.js';
import { appSearchScore, foldText, launcherKeywords } from './appsearchmodel.js';
import { errorText } from './errors.js';
import { notify } from './notify.js';
import { launchIsolated, isStarting, tellNoLaunch } from './isolatedlaunch.js';
import { sortByName } from './collate.js';
import { iconSrc } from './iconsrc.js';
import { noteOpening } from './launching.js';
import { listApps, wm, windows, appRegistry, getApp as registryApp, openAllowed, setTransientNamer, agentLaunchRefused } from './windows.js';
import { appsOff } from './appsoff.js';
import { launchable } from './appsoffmodel.js';
import { launcherGrid } from './launchergridmodel.js';
import { refreshOptionalApps } from './optionalapps.js';
import { webApps, refreshWebApps, launchWebApp, webAppOfWindow } from './webapps.js';
import { isGuestAppId } from './guestappsmodel.js';
import { launcherItem, webAppOfKey, windowLabel, profileColor, profileHex, profileInitial, profileOf } from './webappsmodel.js';
import { androidPackageOfDesktop } from './androidsysmodel.js';
import { androidEntries } from './androidentries.js';
import { androidOfEntry, androidCommentKey, launcherEntriesSame, isAndroidAppId, androidPackageOfAppId, androidWindowLabel, launcherSections } from './androidmodel.js';
import { androidIcon } from './androidicon.js';
import { openAndroidApp, launchAndroidEntry, raiseAndroidWindow, LOADING_APP } from './android.js';

const DESKTOP = 'desktop:';
export const isLinuxApp = (id) => String(id).startsWith(DESKTOP);
// A Flatpak app (docs/FLATPAK.md): "flatpak:<Flatpak id>", the same identity the firewall, the Monitor and Privacy use.
const FLATPAK = 'flatpak:';
export const isFlatpakApp = (id) => String(id).startsWith(FLATPAK);

// Fallback icon: the initial over a color derived from the name (apps without a PNG).
export function LetterIcon({ size: s = 32, name = '?' }) {
  let hsh = 0;
  for (const ch of String(name)) hsh = (hsh * 31 + ch.codePointAt(0)) >>> 0;
  const hue = hsh % 360;
  const hex = (l) => {             // hsl(hue, 55%, l) → #rrggbb (the engine doesn't understand hsl())
    const a = 0.55 * Math.min(l, 1 - l), f = (n) => { const k = (n + hue / 30) % 12; return l - a * Math.max(-1, Math.min(k - 3, 9 - k, 1)); };
    return '#' + [0, 8, 4].map((n) => Math.round(f(n) * 255).toString(16).padStart(2, '0')).join('');
  };
  const letter = (String(name).replace(/^.*\./, '')[0] || '?').toUpperCase();
  return h(View, { style: { width: s, height: s, borderRadius: s * 0.225, alignItems: 'center', justifyContent: 'center',
    background: `linear-gradient(180deg, ${hex(0.52)}, ${hex(0.36)})` } },
  h(Text, { style: { fontSize: s * 0.5, fontWeight: 700, color: '#fff' } }, letter));
}

// Icon from a PNG or an SVG drawn at the size shown (or the initial if there is none).
export function iconFromFile(path, name) {
  if (!path) return ({ size }) => h(LetterIcon, { size, name });
  return ({ size = 32 }) => h(Image, { src: iconSrc(path, size), style: { width: size, height: size, objectFit: 'contain' } });
}

// A terminal app's icon: its own, with the Terminal's icon small in the corner (it opens in a Terminal tab).
export function withTerminalMark(Icon) {
  return ({ size = 32 }) => {
    const Mark = registryApp('terminal')?.Icon;
    const m = Math.max(10, Math.round(size * 0.42));
    return h(View, { style: { width: size, height: size } },
      h(Icon, { size }),
      Mark ? h(View, { style: { position: 'absolute', right: -Math.round(m * 0.15), bottom: -Math.round(m * 0.15), width: m, height: m } }, h(Mark, { size: m })) : null);
  };
}

// A web app's icon: the site's own (cached by lord.webapps.iconResult) or its registry PNG or SVG (an SVG is drawn by
// lord-media), else its initial. One component per app and file, so a list that renders again keeps its pictures.
const webIcons = new Map();
export function webAppIcon(entry) {
  const path = entry && /\.(png|svg)$/.test(String(entry.iconPath || '')) ? entry.iconPath : '';
  const key = `${entry?.id}|${path}|${entry?.name}`;
  if (!webIcons.has(key)) webIcons.set(key, iconFromFile(path, entry?.name || '?'));
  return webIcons.get(key);
}
// A profile's icon: the app's (or Base) with the profile's color as a small dot holding its initial, in the bottom end
// corner; the app's own icon when the profile has no color.
const profileIcons = new Map();
export function webProfileIcon(entry, profileId, Base = null) {
  const color = profileHex(profileColor(entry, profileId));
  const Icon = Base || webAppIcon(entry);
  if (!color) return Icon;
  const letter = profileInitial(profileOf(entry, profileId));
  const key = `${entry.id}|${profileId}|${color}|${letter}|${entry.iconPath}|${Base ? 'b' : ''}`;
  if (!Base && profileIcons.has(key)) return profileIcons.get(key);
  const Marked = ({ size = 32 }) => {
    const d = Math.max(10, Math.round(size * 0.44));
    return h(View, { style: { width: size, height: size } },
      h(Icon, { size }),
      h(View, { style: { position: 'absolute', [direction() === 'rtl' ? 'left' : 'right']: -Math.round(d * 0.12), bottom: -Math.round(d * 0.12), width: d, height: d, borderRadius: d / 2,
        backgroundColor: color, border: `${Math.max(1, Math.round(d / 10))}px solid #ffffff`, alignItems: 'center', justifyContent: 'center' } },
      letter ? h(Text, { style: { fontSize: Math.round(d * 0.55), fontWeight: 700, color: '#ffffff' } }, letter) : null));
  };
  if (!Base) profileIcons.set(key, Marked);
  return Marked;
}
const webItems = (list) => list.map((e) => { const it = launcherItem(e); return it && { ...it, Icon: webAppIcon(e) }; }).filter(Boolean);

const linux = createStore([]);
const flatpak = createStore([]);

// A machine's guest apps before it runs (sdk/guestappsmodel.js guestLauncherItems), set by the Machines app:
// [{ id: "vmapp:…", name, machine, kind: 'machine', launch() }]. The guest's names are untrusted text, already cleaned
// there; they are shown as text only, under the machine's mark and name.
export const guestLauncherApps = createStore([]);
const guestIcons = new Map();
function guestAppIcon(name) {
  if (!guestIcons.has(name)) {
    if (guestIcons.size > 512) guestIcons.clear();
    guestIcons.set(name, ({ size = 32 }) => {
      const Mark = registryApp('machines')?.Icon;
      const m = Math.max(10, Math.round(size * 0.46));
      return h(View, { style: { width: size, height: size } },
        h(LetterIcon, { size, name }),
        Mark ? h(View, { style: { position: 'absolute', [direction() === 'rtl' ? 'left' : 'right']: -Math.round(m * 0.15), bottom: -Math.round(m * 0.15), width: m, height: m } }, h(Mark, { size: m })) : null);
    });
  }
  return guestIcons.get(name);
}
const guestItems = (list) => list.map((a) => ({ id: a.id, name: a.name, kind: 'machine', machine: a.machine,
  comment: t('shell.guestApps.inMachine', { machine: a.machine }), categories: '', Icon: guestAppIcon(a.name) }));

// The installed Flatpak apps (lord.apps.flatpak, from their exported .desktop files; never their Exec line).
function readFlatpak() {
  if (typeof lord.apps === 'undefined' || typeof lord.apps.flatpak !== 'function') return [];
  return lord.apps.flatpak(locale.get().lang).map((a) => ({ ...a, id: FLATPAK + a.id, flatpakId: a.id, kind: 'flatpak',
    Icon: iconFromFile(a.icon, a.name) }));
}

// An Android app (LordOS-bridge's lord-droid-wm writes its "waydroid.<package>" entry; sdk/androidmodel.js) stays a Linux
// entry, marked `android`: its icon is LordOS's squircle with the green "A" badge (sdk/androidicon.js), in the launcher,
// the Dock and its window's title bar alike.
// Android's entries are left out while the person's Android is removed or never started since (androidentries.js: a
// removal can't delete them, ~/.local/share/applications is protected; lord-droid-wm's next sync sweeps them).
function readLinux() {
  if (typeof lord.apps === 'undefined' || typeof lord.apps.linux !== 'function') return [];   // not in app mode
  const androidShown = androidEntries.get() !== false;
  return lord.apps.linux(locale.get().lang).map((a) => {
    const android = androidOfEntry({ desktopId: a.id, categories: a.categories });
    if (android && !androidShown) return null;
    // icon: '' — the exported file is never a picture as it is (a theme drawing `icon` would decode it); only the
    // re-encoded one, through Icon (sdk/androidicon.js)
    if (android) {
      const item = { ...a, id: DESKTOP + a.id, desktopId: a.id, kind: 'linux', terminal: false, android, icon: '', Icon: androidIcon(android.pkg || '', a.name) };
      // lord-droid-wm's English "Android app (<package>)": said in the person's language, read when shown (a language
      // change needs no new list)
      const ck = androidCommentKey(a.comment, android);
      if (ck) Object.defineProperties(item, { comment: { get: () => t(ck.key, ck.vars), enumerable: true }, commentLocal: { value: true, enumerable: true } });
      return item;
    }
    const Icon = iconFromFile(a.icon, a.name);
    return { ...a, id: DESKTOP + a.id, desktopId: a.id, kind: 'linux', terminal: !!a.terminal, Icon: a.terminal ? withTerminalMark(Icon) : Icon };
  }).filter(Boolean);
}

// Re-reads the .desktop files (after installing or removing packages; it's cheap: the server
// only re-reads if the folders changed).
export function refreshApps() {
  refreshOptionalApps();            // an optional app's package installed or removed (Machines, Databases): in or out of the list
  const fp = readFlatpak(), fpNow = flatpak.get();
  if (fp.length !== fpNow.length || fp.some((a, i) => a.id !== fpNow[i].id || a.name !== fpNow[i].name || a.icon !== fpNow[i].icon)) flatpak.set(fp);
  const next = readLinux();
  if (launcherEntriesSame(next, linux.get())) return;
  linux.set(next);
}
// The installed Linux apps' ids, or null if the list can't be read or came back empty.
export function linuxIds() { refreshApps(); const l = linux.get(); return l.length ? new Set(l.map((a) => a.desktopId)) : null; }
locale.subscribe(refreshApps);
// fn() after each change of the installed Linux and Android apps' list (androidstore.js)
export const onLinuxApps = (fn) => linux.subscribe(fn);
// the person's Android removed, turned on again or started for the first time since: its entries out of or into the list
androidEntries.subscribe(refreshApps);

// Deactivated built-in apps (Store → Installed, sdk/appsoffmodel.js) are left out; { all: true } keeps
// them, marked off: true (the Store's Installed page, which turns them back on).
// { grid: true } (0.8.10): the list an app launcher's grid, its category chips and its own search box show, every
// theme's: terminal programs (Terminal=true entries, other terminal emulators; sdk/launchergridmodel.js) are left out
// unless Settings → Desktop & Dock → App launcher turns them on (settings.launcherTerminalApps). They still launch, and
// the system search still finds them (it is given the whole list).
export function useLauncherApps({ all = false, grid = false } = {}) {
  const lin = useStore(linux);
  const fps = useStore(flatpak);
  useStore(settings, (s) => s.appsOff);
  const showTerminal = useStore(settings, (s) => s.launcherTerminalApps === true);
  useEffect(refreshApps, []);    // an app installed outside the Store (a terminal, another app's installer) shows the next time a list opens
  useStore(locale);
  useStore(appRegistry);
  const web = useStore(webApps);
  useEffect(refreshWebApps, []);
  useStore(guestLauncherApps);
  return launcherList(lin, fps, web, all, grid && !showTerminal, grid);
}

// An installed Flatpak app the shell lists (its id, without "flatpak:"), from the list already read: no native call
// (a community theme's launchFlatpak asks it under the theme's policy, sdk/themeapi.js)
export const flatpakListed = (fid) => flatpak.get().some((a) => a.flatpakId === fid);

// The same list outside React (Hands' open_app): the .desktop files read again if their folders changed.
export function launcherAppsNow() {
  refreshApps();
  return launcherList(linux.get(), flatpak.get(), webApps.get(), false);
}

// The list is made once for what it depends on and shared by every caller: the Dock, the launcher, the Store's
// cards (each one asked) and the start menu used to make and sort it on every render, ~1600 names with Linux
// apps installed. Kept: the inputs it was made from (stores' values, which change identity when they change).
let made = { deps: null, every: [], views: new Map() };
function launcherList(lin, fps, web, all, noTerminal = false, grid = false) {
  const deps = [lin, fps, web, appRegistry.get(), locale.get(), guestLauncherApps.get()];
  if (!made.deps || deps.some((d, i) => d !== made.deps[i])) {
    const own = listApps().map((a) => ({ ...a, kind: a.package ? 'package' : 'lordos', name: appName(a) }));
    // "go-link Desk" among the G's (#64); every entry carries its search words (withSearchWords)
    made = { deps, every: sortByName([...own, ...lin, ...fps, ...webItems(web), ...guestItems(guestLauncherApps.get())].map(withSearchWords), (a) => a.name), views: new Map() };
  }
  const off = appsOff();
  const key = `${all ? 1 : 0}${noTerminal ? 1 : 0}${grid ? 1 : 0}\n${off.join('\n')}`;
  let out = made.views.get(key);
  if (!out) {
    const every = made.every;
    out = all ? (off.length ? every.map((a) => (a.kind === 'lordos' && off.includes(a.id) ? { ...a, off: true } : a)) : every) : launchable(every, off);
    if (noTerminal) out = launcherGrid(out, false);
    // a launcher's grid: the Android apps after the person's other apps, together (LordOS-bridge docs/ANDROID.md §3.1)
    if (grid) { const p = launcherSections(out); if (p.android.length) out = [...p.apps, ...p.android]; }
    if (made.views.size > 8) made.views.clear();
    made.views.set(key, out);
  }
  return out;
}

// Main freedesktop standard categories (the same as AppStream's in the Store).
// A Linux app takes it from the Categories field of its .desktop; a LordOS one, from "category" in its
// manifest.
// 'Android' (LordOS-bridge docs/ANDROID.md §3.1): the Android apps' own chip in every launcher that lists these (Flow's, Cube's),
// named shell.category.Android ("Android apps"); an Android app is in it and in no other.
export const APP_CATEGORIES = ['AudioVideo', 'Development', 'Education', 'Game', 'Graphics', 'Network', 'Office', 'Science', 'Settings', 'System', 'Utility', 'Android'];
const ALIASES = { Audio: 'AudioVideo', Video: 'AudioVideo', TerminalEmulator: 'System', FileManager: 'System', WebBrowser: 'Network', TextEditor: 'Utility' };
export function appCategory(a) {
  if (a.android) return 'Android';
  if (a.category && APP_CATEGORIES.includes(a.category)) return a.category;
  const list = String(a.categories || '').split(';').filter(Boolean);
  for (const c of list) if (c !== 'Android' && APP_CATEGORIES.includes(c)) return c;
  for (const c of list) if (ALIASES[c]) return ALIASES[c];
  return 'Utility';
}

// How well a typed search matches a launcher entry (sdk/appsearchmodel.js), the same in the system search and every
// theme's launcher: its name in the person's language and in English, its id, a Linux entry's GenericName, Keywords and
// Comment, and the catalogs' words for it (shell.spotlight.keywords.<id>, in the person's language and in English:
// "correo" finds Mail in Spanish, "email" too). { fuzzy: false }: the name only matches as written (a launcher's grid).
export function appSearchFields(a) {
  if (!a) return null;
  const key = `shell.spotlight.keywords.${a.id}`;
  const localKeywords = tOptional(key);
  const english = localKeywords != null ? tEnglish(key) : null;      // (tEnglish gives the key back when English lacks it)
  const own = a.kind === 'linux' ? null : registryApp(a.id);
  return { name: a.name || appName(a), enName: own && own.name !== a.name ? own.name : null, genericName: a.genericName, keywords: a.keywords,
    localKeywords, englishKeywords: english && english !== key ? english : null, id: a.id, comment: a.comment };
}
// (QA Round 14 SR-1, Round 15 LS-1) a launcher entry with its search words in `keywords`, which every theme's own
// launcher filter already reads (Flow's Launchpad, Cube's launcher; the themes are LordOS-themes-official's): the
// catalogs' words for it in the person's language and in English, and the folded name, so "correo" finds Mail and
// "maquinas" finds Máquinas there too. A copy with the same properties (getters and hidden ones kept: an Android
// entry's comment is read in the language of the moment); the entry itself when there is nothing to add.
function withSearchWords(a) {
  if (!a || !a.id) return a;
  const key = `shell.spotlight.keywords.${a.id}`;
  const local = tOptional(key);
  const en = local != null ? tEnglish(key) : null;
  const words = launcherKeywords(a, local, en && en !== key ? en : null);
  const own = Array.isArray(a.keywords) ? a.keywords.join(' ') : String(a.keywords || '');
  if (!words || words === own) return a;
  const copy = Object.defineProperties({}, Object.getOwnPropertyDescriptors(a));
  Object.defineProperty(copy, 'keywords', { value: words, enumerable: true, writable: true, configurable: true });
  return copy;
}
export const appSearch = (a, query, opts) => appSearchScore(foldText(String(query ?? '').trim()), appSearchFields(a), opts);
// A launcher grid's filter: shown when what was typed appears in one of its texts
export const appMatchesQuery = (a, query) => appSearch(a, query, { fuzzy: false }) > 0;

export function launchApp(id) {
  // (QA Round 7 review) an app open_app refuses an AI agent: neither does its click on a tile, the Dock or an icon
  if (!windows.get().some((w) => w.id === id) && agentLaunchRefused(id)) return false;
  // a machine's guest app: the Machines app starts the machine and opens it there
  if (isGuestAppId(id)) {
    const g = guestLauncherApps.get().find((a) => a.id === id);
    try { return !!g && typeof g.launch === 'function' && g.launch() !== false; } catch (e) { return false; }
  }
  const web = webAppOfKey(id);
  if (web) {
    // a web app: its first profile (the Dock's menu offers the others)
    try { return launchWebApp(web); } catch (e) { notify({ app: 'settings', title: errorText(e) }); return false; }
  }
  if (isFlatpakApp(id)) {
    const ok = typeof lord.apps.launchFlatpak === 'function' && lord.apps.launchFlatpak(String(id).slice(FLATPAK.length));
    const code = !ok && typeof lord.apps.lastError === 'function' ? lord.apps.lastError() : '';
    if (code) tellRefused(code, flatpakAppFor(String(id).slice(FLATPAK.length))?.name);
    if (ok === true) noteOpening(id);
    return ok === true;
  }
  if (isLinuxApp(id)) {
    const desktopId = String(id).slice(DESKTOP.length);
    // an Android app (waydroid.<package>): Android starts on demand, or is thawed, before its entry runs
    // (androidsys.js); while it starts, LordOS's loading window shows first (sdk/android.js). The app itself opens
    // through its .desktop like any Linux app.
    if (androidPackageOfDesktop(desktopId)) {
      // once Android can take it: started or thawed, its launcher up, tried again while no window maps (android.js)
      const droid = linux.get().find((a) => a.desktopId === desktopId && a.android?.pkg);
      // already open (under a LordOS window, say): its window comes forward, as from the Dock (QA Round 8 L-1)
      raiseAndroidWindow(desktopId);
      const run = () => {
        const r = launchAndroidEntry(desktopId, () => launchLinux(desktopId), droid?.name);
        return r && typeof r.then === 'function' ? r.catch((e) => { notify({ app: 'settings', title: errorText(e) }); return false; }) : r;
      };
      if (droid) return openAndroidApp(droid, run);
      const ok = run();
      return ok === true || !!(ok && typeof ok.then === 'function');
    }
    return launchLinux(desktopId);
  }
  // An installed .lpk app runs as its own isolated process (lord-server --app <id>), if the
  // server supports it; it reaches the desktop as a Wayland window with app_id = its id. Otherwise it
  // falls back to in-process mode (compatibility). See docs/PRIVACY.md.
  // a deactivated built-in app doesn't start: a notice offers to activate it (appsoffactions.js)
  if (!openAllowed(id)) return false;
  const app = registryApp(id);
  if (app && app.package && typeof lord.apps !== 'undefined' && typeof lord.apps.launchPackage === 'function')
    return launchIsolated(id) === 'started';
  // a built-in app that runs as its own sandboxed process (manifest "process": "isolated")
  if (app && app.isolated && typeof lord.apps !== 'undefined' && typeof lord.apps.launchPackage === 'function') {
    const running = windows.get().filter((w) => w.args?.pkg && w.args?.appId === id);
    if (running.length) { wm.focus(running[running.length - 1].id); return true; }
    if (globalThis.__lordTiming && lord.now) console.log(`timing: ${id} isolated launch at ${lord.now().toFixed(1)} ms (monotonic)`);
    if (app.singleWindow && isStarting(id)) return true;
    const r = launchIsolated(id);
    if (r !== 'no') return r === 'started';
  }
  return wm.open(id) != null;
}

// Why a Linux app didn't open. The session's folder is gone: a long text with what to do, under the app's name.
function tellRefused(code, name) {
  if (code === 'apps.sessionFolder' && name) tellNoLaunch(name, code);
  else notify({ app: 'settings', title: errorText(code) });
}

function launchLinux(desktopId) {
  const ok = lord.apps.launch(desktopId);
  // a terminal app: a new Terminal window whose tab runs it (the token is all the Terminal gets), named after it
  if (ok && typeof ok === 'object' && typeof ok.terminal === 'string') {
    const app = linux.get().find((a) => a.desktopId === desktopId);
    return wm.open('terminal', { new: true, args: { app: ok.terminal, title: app ? app.name : desktopId } }) != null;
  }
  // refused for a reason the user can act on (e.g. its restrictions need a newer kernel)
  const code = !ok && typeof lord.apps.lastError === 'function' ? lord.apps.lastError() : '';
  if (code) tellRefused(code, linux.get().find((a) => a.desktopId === desktopId)?.name || desktopId);
  if (ok === true) noteOpening(DESKTOP + desktopId);
  return ok === true;
}

// The app of a Linux window: its .desktop's, else the Flatpak app with that id.
export const windowLinuxApp = (appId) => linuxAppFor(appId) || flatpakAppFor(appId);

// The Flatpak app of a Wayland window: its app_id is the Flatpak id (or the export's StartupWMClass).
// An id it doesn't know may be an app installed since the list was read (a Store install refreshes it, a terminal
// doesn't): the list is read again, once per id.
const flatpakMissed = new Set();
export function flatpakAppFor(appId) {
  if (!appId) return null;
  const want = String(appId).toLowerCase();
  const find = () => flatpak.get().find((a) => a.flatpakId.toLowerCase() === want || String(a.wmClass || '').toLowerCase() === want) || null;
  let a = flatpak.get().length ? find() : null;
  if (!a && !flatpakMissed.has(want)) {
    if (flatpakMissed.size > 256) flatpakMissed.clear();
    flatpakMissed.add(want);
    refreshApps();
    a = find();
  }
  return a;
}

// Linux app of a Wayland window (by its app_id: the .desktop name or StartupWMClass).
export function linuxAppFor(appId) {
  if (!appId) return null;
  const want = String(appId).toLowerCase();
  if (!linux.get().length) refreshApps();
  return linux.get().find((a) => a.desktopId.toLowerCase() === want || a.wmClass.toLowerCase() === want ||
    a.desktopId.toLowerCase().endsWith(`.${want}`)) || null;
}

// The names of who asks for a permission (lord-server's verified id): only the system's entry with exactly this id, never
// one of the home folder, that any program writes, nor by a window class or the end of an id, that any entry claims. null:
// it goes by its id. linuxAppFor and flatpakAppFor are for windows.
export function linuxAppOf(id) {
  if (!linux.get().length) refreshApps();
  return linux.get().find((a) => a.desktopId === id && a.user !== true) || null;
}
export function flatpakAppOf(id) {
  if (!flatpak.get().length) refreshApps();
  return flatpak.get().find((a) => a.flatpakId === id) || null;
}

// Short label of a Linux app, for the shell (menu bar, Dock, notifications). If the (translated)
// Name contains, as whole words, the untranslated Name or the app's id, only those words:
// "Navegador web Chromium" and "Chromium Web Browser" (chromium.desktop) → "Chromium". Otherwise
// the translated Name as is, so a real translation ("Archivos") still shows. The window class counts before a reverse-DNS
// id's last word, which can be a word of any app's name: "OBS Studio" (com.obsproject.Studio, class obs) is "OBS", not "Studio".
export function shortAppName(app) {
  if (!app) return '';
  const name = String(app.name || app.nameC || '');
  const id = String(app.desktopId || '');
  // a reverse-DNS id ("org.gnome.TextEditor") is named by its last part; "python3.13" is not one
  const idName = /^[a-z]{2,}\.[^.]+\./i.test(id) ? id.slice(id.lastIndexOf('.') + 1) : id;
  for (const c of idName === id ? [app.nameC, id, app.wmClass] : [app.nameC, app.wmClass, idName]) {
    const want = String(c || '').trim();
    if (want.length < 3 || !/\p{L}/u.test(want) || want.toLowerCase() === name.toLowerCase()) continue;
    const pat = want.replace(/[.*+?^${}()|[\]\\]/g, '\\$&').replace(/[-_\s]+/g, '[-_\\s]+');
    const m = new RegExp(`(?:^|[^\\p{L}\\p{N}])(${pat})(?=$|[^\\p{L}\\p{N}])`, 'iu').exec(name);
    if (m) return m[1];
  }
  return name;
}

// A Wayland app_id as a label when no .desktop matches: "org.example.Foo" → "Foo", "foot" → "Foot".
function prettyAppId(appId) {
  const last = String(appId || '').split('.').filter(Boolean).pop() || '';
  const s = last.replace(/[-_]+/g, ' ').trim();
  return s ? s[0].toUpperCase() + s.slice(1) : '';
}

// The app name of a window, never its title: a LordOS app's name; for a Linux window, the isolated
// app's package name, its .desktop's short name or its app_id.
// Icons an app hands for its own windows as pixels: window id → { width, height, data } (RGBA). Machines' apps mode
// (docs/VIRTUALIZATION.md 7.2): a guest's window shows its app's icon in the Dock, the taskbar and the switcher.
export const windowPixelIcons = createStore({});
const pixelIconOf = new Map();
function guestIcon(w) {
  let C = pixelIconOf.get(w.id);
  if (!C) {
    const id = w.id, name = w.args?.guest?.app || w.title || '?';
    C = ({ size = 32 }) => {
      const px = useStore(windowPixelIcons, (m) => m[id] || null);
      return px ? h(Image, { pixels: px, style: { width: size, height: size } }) : h(LetterIcon, { size, name });
    };
    pixelIconOf.set(id, C);
    if (pixelIconOf.size > 256) pixelIconOf.delete(pixelIconOf.keys().next().value);
  }
  return C;
}

// A Linux window with no installed app: the icon it set itself (windowPixelIcons, filled by sdk/wayland.js), else a letter
const ownIconOf = new Map();
function linuxOwnIcon(w, name) {
  const key = `${w?.id}\u0000${name}`;
  let C = ownIconOf.get(key);
  if (!C) {
    const id = w?.id;
    C = ({ size = 32 }) => {
      const px = useStore(windowPixelIcons, (m) => m[id] || null);
      return px ? h(Image, { pixels: px, style: { width: size, height: size } }) : h(LetterIcon, { size, name });
    };
    ownIconOf.set(key, C);
    if (ownIconOf.size > 256) ownIconOf.delete(ownIconOf.keys().next().value);
  }
  return C;
}

// a Linux window full screen in its own desktop: that desktop is named after its app (sdk/windows.js desktopName)
setTransientNamer(windowAppName);
export function windowAppName(w) {
  if (!w) return '';
  // a guest's window (Machines' apps mode): its app's name as the guest said it, and the machine's
  if (w.args?.guest) return t('shell.guestWindowName', { app: w.args.guest.app || w.title || '', machine: w.args.guest.machine || '' });
  // the loading window while Android starts carries the app's own name (sdk/android.js)
  if (w.app === LOADING_APP && w.args?.name) return String(w.args.name);
  if (!String(w.id).startsWith('linux#')) return appName(registryApp(w.id));
  if (isAndroidAppId(w.args?.appId)) return androidTitle(w.args.appId, w.title);
  const web = webAppOfWindow(w);
  if (web) {
    const l = windowLabel(web.entry, web.profile);
    return l.profile ? t('webapps.windowName', { app: l.name, profile: l.profile }) : l.name;
  }
  const appId = w.args?.appId || '';
  const pkg = appId ? registryApp(appId) : null;
  if (pkg && (pkg.package || pkg.isolated)) return pkg.isolated ? appName(pkg) : pkg.name;
  return shortAppName(windowLinuxApp(appId)) || prettyAppId(appId) || appName(registryApp('linux'));
}

// The name of an Android window (its title bar, the menu bar, the Dock): its app's label, never "Waydroid"
// (sdk/androidmodel.js androidWindowLabel). sdk/wayland.js sets it as the window's title too.
export function androidTitle(appId, title) {
  const a = linuxAppFor(appId);
  return androidWindowLabel({ appId, title, entryName: a ? a.name : '', fallback: t('shell.android.name') });
}

// Icon of a window: its app's; for a Linux window, its .desktop's if one is found.
export function windowIcon(w, getApp = registryApp) {
  if (w?.args?.guest) return guestIcon(w);
  if (w?.app === LOADING_APP && w.args?.pkg) return androidIcon(w.args.pkg, w.args.name || w.args.pkg);
  const appId = w?.args?.appId;
  if (String(w?.id).startsWith('linux#')) {
    // an Android app's window: its entry's icon, else its name in LordOS's squircle with the badge (never a Waydroid one)
    if (isAndroidAppId(appId)) return windowLinuxApp(appId)?.Icon || androidIcon(androidPackageOfAppId(appId) || '', androidTitle(appId, w.title));
    const web = webAppOfWindow(w);
    if (web) return webProfileIcon(web.entry, web.profile);
    // an isolated .lpk app (lord-server --app) arrives as a Wayland window with app_id = its id
    const pkg = appId ? registryApp(appId) : null;
    if (pkg && (pkg.package || pkg.isolated) && pkg.Icon) return pkg.Icon;
    const a = windowLinuxApp(appId);
    // the installed app's icon always wins; only a window whose app has none (an AppImage, Wine, a game) shows the
    // icon it set itself (xdg-toplevel-icon, sdk/wayland.js), else a letter
    return a ? a.Icon : linuxOwnIcon(w, appId || w?.title || 'Linux');
  }
  return getApp(w?.id)?.Icon || (({ size }) => h(LetterIcon, { size, name: w?.id }));
}

refreshApps();
