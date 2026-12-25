// sessionrestore.jsx — the apps that were open come back at the next login (docs/SESSIONS.md, "Session
// restore"). Settings → Session: off, ask, always.
//
// A power cut gives no warning and a crash runs nothing, so what is open is saved as it changes, not
// at the end: a debounced snapshot of the windows store goes to settings.sessionSaved (settings.json, already on lord.fs's deny list; the format is in
// sessionmodel.js). Its "clean" field is the unclean-exit marker: false while a session runs, true only
// after a logout, a Restart or Shut Down confirmed here, or a stop that reached __lordBeforeExit.
//
// Everything reopens through the paths a Dock click uses (launchDockItem: launchApp → wm.open,
// lord.apps.launchPackage, lord.apps.launch(desktop id)), so a saved list can't run anything the Dock
// couldn't. A Linux window has no state to give back: the app starts again and its new window takes
// the saved frame by Dock id, first match wins.
//
// Never on a live system, the login screen or in an isolated app's process.
import { createElement as h, useEffect } from 'react';
import { View, Text, screen, mainDisplay, addListener } from '@lordos/runtime';
import { createStore, useStore } from './store.js';
import { t } from './i18n.js';
import { useTheme } from './theme.js';
import { spacing, typeScale, controlSize } from './controls.jsx';
import { settings, saveSettingsNow } from './settings.js';
import { windows, wm, getApp, isLiveSystem, workAreaOf, setLinuxPlacement, SNAP_ZONES, activeDesktop, desktopList, setActiveDesktop } from './windows.js';
import { desktopAt, indexOfDesktop, activeIndex, desktopName } from './desktops.js';
import { cleanIndex } from './desktopmodel.js';
import { dockIdOfWindow, launchDockItem } from './dock.js';
import { parseDockId } from './dockmodel.js';
import { isAppOff } from './appsoff.js';
import { appInstalled } from './optionalapps.js';
import { useLauncherApps, shortAppName } from './apps.js';
import { admin } from './admin.js';
import { syncStep, syncDone, SYNC_START, agentInput } from './adminsyncmodel.js';
import { clipboard } from './clipboard.js';
import { safes } from './safe.js';
import { tellSavesWait, tellUnsaved } from './savenotes.js';
import { RESTORE_MODES, RESTORE_DEFAULT, MAX_WINDOWS, NEVER, cleanArgs, cleanFrame, cleanList, restoreDecision, sameSession, markerSave, restoreSplit, openedAtLogin, planRestore, fitFrame, launchesOnce } from './sessionmodel.js';

const AUTOSAVE_MS = 2000;     // a dragged window or a new one reaches the disk this long after
const START_MS = 1500;        // after the theme's first frames
const STAGGER_MS = 450;       // between launches: a login must not start everything at once
const SETTLE_MS = 10000;      // after the last launch, the slow apps' windows may still arrive
const FRAME_TTL_MS = 90000;   // a saved frame nobody claimed by then is dropped

export const restoreMode = (s = settings.get()) => (RESTORE_MODES.includes(s.sessionRestore) ? s.sessionRestore : RESTORE_DEFAULT);
export const restoreBrowsers = (s = settings.get()) => s.sessionBrowsers !== false;

let armed = false;         // this session keeps the list (startSessionRestore ran)
let hold = true;           // the saved list is not ours yet: restoring, or waiting for the answer
let frozen = false;        // a logout or a shutdown took the last snapshot: closing windows don't count
let timer = 0;
let lastJson = '';

const allowed = () => typeof lord !== 'undefined' && typeof lord.appId !== 'string' && typeof lord.greeter === 'undefined' && !isLiveSystem();

// ---- what is open now ----

function entryOf(open) {
  if (open.pip || !open.id) return null;
  // moved or shrunk for the on-screen keyboard: what is saved is the window as the person left it
  const w = open.oskFrame ? { ...open, ...open.oskFrame } : open;
  const isLinux = String(w.id).startsWith('linux#');
  const app = isLinux ? (w.args?.pkg ? getApp(w.args.appId) : null) : getApp(w.id);
  if (!isLinux && (!app || app.builtin)) return null;
  if (app && (app.hidden || app.live)) return null;
  // a single-window app (manifest "singleWindow") comes back as its main window only: its other windows show
  // something that isn't restored (a Machines window would come back as a second library, without its machine)
  if (app && app.singleWindow && String(w.id).includes('#')) return null;
  const id = dockIdOfWindow(w);
  const p = parseDockId(id);                      // "linux:…": a window with no .desktop can't be launched
  if (!p || p.kind === 'shell' || NEVER.includes(p.key)) return null;
  const f = cleanFrame(w.snapped && w.restore ? w.restore : w);
  if (!f) return null;
  const e = { id, f };
  if (w.maximized) e.max = 1;
  if (w.minimized) e.min = 1;
  if (w.snapped) e.snap = w.snapped;
  const desk = indexOfDesktop(w.desktop);
  if (desk) e.desk = desk;
  const args = isLinux ? null : cleanArgs(app.id, w.args);
  if (args && !safes.names(args)) e.args = args;      // what is open inside a safe isn't written down outside it
  return e;
}
const snapshot = () => windows.get().map(entryOf).filter(Boolean).slice(-MAX_WINDOWS);

// ---- autosave ----

// clean (the session's last word: logout, power, the end of lord-server): on the disk before this returns. Otherwise (the
// autosave after each window change, GitHub #250, QA 0.8.9.6.2 BUG-I) durable too, but written and synced on
// lord-server's save worker: the fsync of settings.json took 94 to 145 ms of the interface's thread under disk load.
function write(list, clean, quitting = false) {
  settings.set({ sessionSaved: { clean, windows: list, active: activeIndex() } });
  saveSettingsNow(markerSave(clean, quitting));
}
function fire() {
  timer = 0;
  if (!armed || hold || frozen || restoreMode() === 'off') return;
  const list = snapshot(), json = JSON.stringify([list, activeIndex()]);
  if (json === lastJson) return;
  lastJson = json;
  write(list, false);
}
function schedule() { if (armed && !hold && !frozen && !timer) timer = setTimeout(fire, AUTOSAVE_MS); }

const savedList = () => settings.get().sessionSaved?.windows || [];

export function setRestoreMode(mode) {
  if (!RESTORE_MODES.includes(mode)) return;
  settings.set({ sessionRestore: mode, ...(mode === 'off' ? { sessionSaved: null } : null) });
  lastJson = '';
  schedule();
}

// The last word of a session whose JS is still in control: session.quit and the power dialog. Taken
// before anything closes; the windows closing afterwards are not the user closing them. quitting: a log out, whose
// save main.c waits for before the session ends (sessionmodel.js markerSave).
export function flushSession(quitting = false) {
  if (!armed || frozen || restoreMode() === 'off') return;
  frozen = true;
  clearTimeout(timer);
  timer = 0;
  write(hold ? savedList() : snapshot(), true, quitting);
}
// Every logout in the shell comes through here (session.quit, Search).
export function logOut() {
  // never on an AI agent's click or key (Hands, docs/HANDS.md): logging out is the person's own
  if (typeof lord !== 'undefined' && typeof lord.hands?.injecting === 'function' && lord.hands.injecting()) { console.log('hands: log out refused'); return; }
  // lord-server has the last word, and it knows more: lord.quit refuses in a timer or a promise job that an agent's
  // click set too (the run's origin), where injecting() is already false. Asked first, so a refusal leaves the session's
  // saving as it was; the main loop only ends after this run, with the saves below queued.
  try { lord.quit(); } catch (e) { console.log('hands: log out refused'); return; }
  flushSession(true);
  clipboard.beforeLogout();
  tellSavesWait();
}
// lord-sessiond refused the Restart or Shut Down: the session goes on.
export function resumeSession() {
  if (!armed || !frozen) return;
  frozen = false;
  write(savedList(), false);
  schedule();
}

// main.c, once, after the main loop and before the Wayland apps are closed. On a stop from outside
// (systemctl, the login screen's Restart) the apps may be going down at the same moment, so a shorter
// list than the saved one doesn't replace it.
globalThis.__lordBeforeExit = () => {
  if (!armed || frozen || restoreMode() === 'off') return;
  frozen = true;
  const list = hold ? savedList() : snapshot();
  write(list.length >= savedList().length ? list : savedList(), true);
};

// A theme switch discards this JS context in a running session: not an exit (themes.use).
export function markThemeSwitch() {
  if (!armed || frozen) return;
  clearTimeout(timer);
  timer = 0;
  settings.set({ sessionSaved: { windows: savedList(), clean: 'theme', active: activeIndex() } });
}
// The switch didn't happen (themes.use got false): this context goes on, and so does its autosave.
export function unmarkThemeSwitch() {
  if (!armed || frozen) return;
  settings.set({ sessionSaved: { windows: savedList(), clean: false, active: activeIndex() } });
  lastJson = '';
  schedule();
}

// ---- restoring ----

const claims = [];         // { id, entry, at }: frames waiting for their Linux window
let topEntry = null, topWin = null;

function afterOpen(id, e) {
  if (e.snap) wm.snap(id, e.snap);
  else if (e.max) wm.toggleMaximize(id);
  if (e.min) wm.minimize(id);
  if (e === topEntry) topWin = id;
  else if (topWin && windows.get().some((w) => w.id === topWin)) wm.raise(topWin);   // the front window stays in front
}
const fit = (f) => fitFrame(f, screen.displays, (d) => workAreaOf(d), Math.max(0, screen.displays.findIndex((d) => d.main)));

// sdk/wayland.js: a new Linux window of this Dock id. Gives its saved frame; then() finishes the job.
setLinuxPlacement((dockId) => {
  const now = Date.now();
  while (claims.length && now - claims[0].at > FRAME_TTL_MS) claims.shift();
  const i = claims.findIndex((c) => c.id === dockId);
  if (i < 0) return null;
  const [c] = claims.splice(i, 1);
  return { frame: fit(c.entry.f), desktop: desktopAt(c.entry.desk || 0), then: (id) => afterOpen(id, c.entry) };
});

// Brought back by a restore: Open at Login leaves these alone (sdk/dock.js), also the ones whose turn hasn't come yet (the
// restore opens one every STAGGER_MS, and Open at Login runs in the middle of a long one).
export const restoredIds = new Set();

// A browser brings back its own windows from one launch (the action below); with that off, each
// window is a launch of its own. A Flatpak app always runs once (launchesOnce).
const isBrowser = (id) => /^desktop:(chromium|firefox|firefox-esr)$/.test(id);
const runsOnce = (id) => {
  const p = parseDockId(id);
  if (p?.kind === 'lpk' || (p?.kind === 'app' && getApp(p.key)?.isolated) || launchesOnce(id)) return true;
  return isBrowser(id) && restoreBrowsers();
};

function restore(list, active = 0) {
  hold = true;
  // the desktops first: a window that comes back never takes the front of a desktop it isn't on
  for (const e of list) desktopAt(e.desk || 0);
  if (active != null) setActiveDesktop(desktopAt(cleanIndex(active)));
  const open = new Map();
  for (const w of windows.get()) { const k = dockIdOfWindow(w); open.set(k, (open.get(k) || 0) + 1); }
  const steps = planRestore(list, open, runsOnce);
  topEntry = [...steps].reverse().find((s) => !s.entry.min && (s.entry.desk || 0) === activeIndex())?.entry || null;
  topWin = null;
  // still waiting for the answer about the ask-first apps: the saved list stays as it was until then
  const finish = () => { if (askStore.get()) return; hold = false; lastJson = ''; schedule(); };
  if (!steps.length) { finish(); return; }
  for (const s of steps) restoredIds.add(s.entry.id);
  let i = 0;
  const step = () => {
    const { entry: e, launch } = steps[i++];
    const p = parseDockId(e.id);
    try {
      // a Linux app (desktop:), a web app (web:) or a Flatpak app (flatpak:) isn't a LordOS app: it is launched as a
      // Dock click, and its window takes its saved place, activity and state when it arrives (setLinuxPlacement above)
      const outside = p.kind === 'desktop' || p.kind === 'web' || p.kind === 'flatpak';
      const a = outside ? null : getApp(p.key);
      if (a && !a.package && (isAppOff(p.key) || !appInstalled(p.key))) {
        // deactivated in Store → Installed (appsoffactions.js), or an optional app whose package was removed
        // (optionalapps.js): it stays closed, without a notice
      } else if (a && !a.isolated && !a.package) {
        if (!a.builtin && !a.hidden && !a.live) {
          const first = !windows.get().some((w) => w.app === p.key);
          if (!first && a.singleWindow) { if (i < steps.length) setTimeout(step, STAGGER_MS); else setTimeout(finish, SETTLE_MS); return; }
          const id = wm.open(p.key, { ...(first ? null : { new: true }), ...(e.args ? { args: e.args } : null), frame: fit(e.f), desktop: desktopAt(e.desk || 0) });
          if (id) afterOpen(id, e);
        }
      } else if (a || outside) {
        claims.push({ id: e.id, entry: e, at: Date.now() });
        if (launch) launchDockItem(e.id);
      }
    } catch (err) { /* uninstalled: nothing to bring back */ }
    if (i < steps.length) setTimeout(step, STAGGER_MS);
    else setTimeout(finish, SETTLE_MS);
  };
  step();
}

// ---- the question ----

// null, or { list, active, unclean, partial (the rest already reopened), off: Set of the entries left out, login: Set of
// the ones Open at Login opens (sessionmodel.js openedAtLogin) }
const askStore = createStore(null);

function answer(yes) {
  const a = askStore.get();
  askStore.set(null);
  if (!a) return;
  const chosen = yes ? a.list.filter((e, i) => !a.off.has(i)) : [];
  if (chosen.length) { restore(chosen, a.partial ? null : a.active); return; }
  hold = false;
  lastJson = '';
  write(snapshot(), false);
}
const toggleEntry = (i) => askStore.set((a) => { if (!a) return a; const off = new Set(a.off); if (off.has(i)) off.delete(i); else off.add(i); return { ...a, off }; });

function Button({ th, label, onClick, primary }) {
  return h(View, {
    onClick,
    style: { height: controlSize.regular, paddingHorizontal: 14, borderRadius: th.controlRadius ?? controlSize.radius, justifyContent: 'center', alignItems: 'center',
      backgroundColor: primary ? th.accent : th.control },
  }, h(Text, { style: { fontSize: typeScale.body, fontWeight: 500, color: primary ? '#fff' : th.text, whiteSpace: 'nowrap' } }, label));
}

export function RestorePrompt() {
  const ask = useStore(askStore);
  const th = useTheme();
  const apps = useLauncherApps();
  useEffect(() => {
    if (!ask) return undefined;
    return addListener('keydown', (e) => {
      if (e.key === 'Escape') answer(false);
      else if (e.key === 'Enter') answer(true);
    });
  }, [!!ask]);
  if (!ask) return null;
  const nameOf = (e) => {
    const p = parseDockId(e.id);
    const a = apps.find((x) => (p.kind === 'desktop' ? x.desktopId === p.key : x.id === p.key));
    return a ? (a.kind === 'linux' ? shortAppName(a) : a.name) : null;
  };
  // each window with its desktop (its activity in Workspaces), and a box to leave it closed; not one Open at Login opens
  const rows = ask.list.map((e, i) => ({ i, name: nameOf(e), desk: desktopList.get().length > 1 || e.desk ? desktopName(desktopAt(e.desk || 0)) : '' })).filter((r) => r.name && !ask.login.has(r.i));
  const d = mainDisplay();
  const line = (key, s) => h(Text, { key, style: { fontSize: typeScale.body, color: th.textDim, lineHeight: 1.4, textAlign: 'start' } }, s);
  return h(View, { style: { position: 'absolute', left: d.x, top: d.y, width: d.w, height: d.h, backgroundColor: 'rgba(0,0,0,0.3)', alignItems: 'center', justifyContent: 'center' } },
    h(View, { style: { width: 400, padding: spacing.xl, gap: spacing.s, borderRadius: (th.groupRadius ?? 10) + 2, backgroundColor: th.windowBg,
      border: `1px solid ${th.separator}`, boxShadow: '0 14px 36px rgba(0,0,0,0.45)' } },
    h(Text, { style: { fontSize: typeScale.headline, fontWeight: 600, color: th.text, textAlign: 'start' } }, t('shell.restore.title')),
    ask.unclean ? line('why', t('shell.restore.unclean')) : null,
    ask.partial ? line('why', t('shell.restore.askFirst')) : null,
    ...rows.map((r) => h(View, { key: `r${r.i}`, onClick: () => toggleEntry(r.i), style: { flexDirection: 'row', alignItems: 'center', gap: spacing.s, paddingVertical: 3 } },
      h(View, { style: { width: 16, height: 16, borderRadius: 4, alignItems: 'center', justifyContent: 'center', backgroundColor: ask.off.has(r.i) ? th.control : th.accent } },
        ask.off.has(r.i) ? null : h(Text, { style: { fontSize: 11, fontWeight: 700, color: '#fff' } }, '✓')),
      h(Text, { style: { flex: 1, fontSize: typeScale.body, color: th.text, whiteSpace: 'nowrap', textOverflow: 'ellipsis', textAlign: 'start' } }, r.name),
      r.desk ? h(Text, { style: { fontSize: typeScale.caption ?? 11, color: th.textDim, whiteSpace: 'nowrap' } }, r.desk) : null)),
    h(View, { style: { flexDirection: 'row', justifyContent: 'flex-end', gap: spacing.s, marginTop: spacing.m } },
      h(Button, { th, label: t('shell.restore.no'), onClick: () => answer(false) }),
      h(Button, { th, primary: true, label: t('shell.restore.yes'), onClick: () => answer(true) }))));
}

// ---- browsers ----
// The closed admin action browser-restore (server/src/hw/hw_admin.c, docs/SESSIONS.md): each browser's
// own "continue where you left off" as a fixed policy, on or off. It is a machine-wide file.
// what was applied, and a failed attempt not tried again for a while (adminsyncmodel.js)
let browserSync = SYNC_START;
function applyBrowsers() {
  if (!lord.admin?.available()) return;
  // never from an AI agent's input: lord-server refuses administrator requests then (docs/HANDS.md); the person's next
  // change, or the next start, applies it
  if (agentInput()) return;
  const arg = restoreBrowsers() && restoreMode() !== 'off' ? 'on' : 'off';
  const step = syncStep(browserSync, arg, Date.now());
  browserSync = step.state;
  if (!step.run) return;
  admin.run('browser-restore', arg, undefined, { quiet: true }).then(() => { browserSync = syncDone(browserSync, arg, true, Date.now()); },
    () => { browserSync = syncDone(browserSync, arg, false, Date.now()); });
}

export function setRestoreBrowsers(on) { settings.set({ sessionBrowsers: !!on }); }

// ---- start (startShell, once per JS context) ----

// lord.themes.fellBack() answers true only once (js_theme.c): read here for both startShell (sdk/index.js, which keeps
// the theme lord-server fell back to) and the restore below
let fellBackSeen = null;
export function themeFellBack() {
  if (fellBackSeen === null) {
    try { fellBackSeen = typeof lord.themes?.fellBack === 'function' && !!lord.themes.fellBack(); } catch (e) { fellBackSeen = false; }
  }
  return fellBackSeen;
}

export function startSessionRestore() {
  if (!allowed()) return;
  settings.subscribe(applyBrowsers);
  applyBrowsers();
  const saved = settings.get().sessionSaved;
  const mode = restoreMode();
  armed = true;
  windows.subscribe(schedule);
  activeDesktop.subscribe(schedule);
  desktopList.subscribe(schedule);                      // desktops reordered: each window's position changed
  if (mode === 'off') { if (saved) settings.set({ sessionSaved: null }); hold = false; return; }
  // the same session in a new theme (themeReopen), or back in this one after the theme before failed or was left
  // (lord-server's watchdog, Ctrl+Alt+Shift+Backspace): that theme's "unclean" marker is no crash (QA 0.8.9.6.2)
  const switched = sameSession(saved, themeFellBack());
  const list = cleanList(saved?.windows, SNAP_ZONES);
  const now = switched ? 'none' : restoreDecision(mode, saved?.clean === true, list.length);
  // from here on this session is the one that must end well; written now, so that a crash during
  // the restore itself is an unclean end and asks next time
  write(now === 'none' && !switched ? [] : list, false);
  if (now === 'none') { hold = false; schedule(); return; }
  const { run, ask } = restoreSplit(now, list);
  const login = openedAtLogin(ask, settings.get().loginApps);
  const asks = ask.length > login.size;                 // nothing to ask when Open at Login opens them all
  if (asks) setTimeout(() => askStore.set({ list: ask, active: saved?.active, unclean: saved?.clean !== true, partial: run.length > 0, off: new Set(), login }), START_MS);
  else if (!run.length) { hold = false; schedule(); }
  if (run.length) setTimeout(() => restore(run, saved?.active), START_MS);
}
