// android.js — Android apps in the session (LordOS-bridge docs/ANDROID.md §3.1; the rules are in androidmodel.js).
//
//   androidState                 store: { phase, available, on, catalog, installed, jobs, repoOrder }
//   setAndroidSource(src)        what the bridge says (below); null: nothing (the default)
//   refreshAndroid()             reads the source again
//   openAndroidApp(entry, run)   opens an Android app: the loading window first while Android starts, then run()
//                                (lord.apps.launch of its .desktop, the same path as any Linux app)
//   launchAndroidEntry(desktopId, launch)   runs an Android app's entry (launch()) once Android can take it: started or
//                                thawed first, then its launcher up; tried again while its window doesn't map
//   relaunchAndroidApp(desktopId)   the loading window's Try Again
//   raiseAndroidWindow(desktopId)   an Android app already showing a window: that window to the front (QA Round 8 L-1)
//   lastAndroidLaunch()          { pkg, at } of the last Android app launched (sdk/wayland.js drops Android's late raises
//                                of another app's window meanwhile: androidmodel.js androidRaiseDropped, Z-1)
//   androidInstall(app) / androidLaunch(pkg)   the Store's buttons, through the source
//
// The source is the bridge's side of LordOS: { phase(): 'off'|'starting'|'running'|'failed', store(): { on, catalog,
// installed, jobs, repoOrder }, install(repo, pkg, versionCode), launch(pkg), turnOn() }, every member optional. The real
// one is sdk/androidstore.js over lord.android.store (approved 2026-12-08), set at session start only when
// lord.android.store.available(); it gives no phase, so the container's phase stays unknown (the loading window then
// shows while no Android window is on screen and closes when the app's own window maps). Without it the Store's
// "Android apps" section stays "Soon". Some tests and headless scenes set a made-up source.
import { createStore } from './store.js';
import { wm, windows, activeDesktop } from './windows.js';
import { bootPhase, needsLoading, isAndroidAppId, androidWindowToRaise } from './androidmodel.js';
import { storeJobsRunning } from './androidsysmodel.js';
import { ensureAndroid, thawAndroid, androidLaunchGate, androidLaunchByAgent, refreshAndroidSys, setAndroidJobsBusy, setAndroidJobsProbe, noteAndroidLaunch, endAndroidLaunch, whenAndroidReady } from './androidsys.js';
import { androidPackageOfDesktop, relaunchStep, windowSeen, launchFailedFor, LAUNCH_RETRY_MS, LAUNCH_HOLD_MS, LAUNCH_FAIL_WATCH_MS } from './androidsysmodel.js';

export const LOADING_APP = 'androidstart';

const EMPTY = { phase: 'unknown', available: false, on: false, catalog: [], installed: {}, jobs: {}, repoOrder: ['fdroid', 'izzyondroid', 'commercial'] };
export const androidState = createStore({ ...EMPTY });
let source = null;

const call = (fn, ...a) => { try { return typeof fn === 'function' ? fn(...a) : undefined; } catch (e) { return undefined; } };
const obj = (v) => (v && typeof v === 'object' && !Array.isArray(v) ? v : {});

// the lifecycle's tick reads the jobs again through this (androidsys.js): a job that ended is never left "busy"
const jobsRunning = storeJobsRunning;   // a Store job, or microG's (QA M-1)
setAndroidJobsProbe(() => { if (!source) return false; return jobsRunning(obj(call(source.store))); });

export function refreshAndroid() {
  if (!source) { androidState.set({ ...EMPTY }); setAndroidJobsBusy(false); return; }
  const st = obj(call(source.store));
  // an install or removal running: the lifecycle doesn't freeze or stop Android under it (androidsysmodel.js, busy)
  setAndroidJobsBusy(jobsRunning(st));
  androidState.set({
    phase: bootPhase(call(source.phase)),
    available: true,
    on: !!st.on,
    catalog: Array.isArray(st.catalog) ? st.catalog : [],
    installed: obj(st.installed),
    jobs: obj(st.jobs),
    repoOrder: Array.isArray(st.repoOrder) ? st.repoOrder : EMPTY.repoOrder,
  });
}

export function setAndroidSource(src) {
  source = src && typeof src === 'object' ? src : null;
  refreshAndroid();
}

// The container's phase now (asked again each time: it changes without telling the session)
export function androidPhase() {
  if (!source) return 'unknown';
  const p = bootPhase(call(source.phase));
  if (p !== androidState.get().phase) androidState.set((s) => ({ ...s, phase: p }));
  return p;
}

const androidWindowOpen = () => windows.get().some((w) => isAndroidAppId(w.args?.appId));

// entry: the launcher entry ({ android: { pkg }, name, desktopId, icon }); run(): starts it, true when it started (or a
// promise of that).
export function openAndroidApp(entry, run) {
  const pkg = entry?.android?.pkg;
  // an AI agent's launch with Android stopped or paused: nothing opens (no loading window that could only fail)
  if (androidLaunchGate() !== 'go') return false;
  if (!pkg || !needsLoading(androidPhase(), androidWindowOpen())) { const r = run(); return r === true || !!(r && typeof r.then === 'function'); }
  // one loading window per app: opening it again brings the same one forward
  const id = wm.open(LOADING_APP, { instance: pkg, args: { pkg, name: entry.name || pkg, desktopId: entry.desktopId, startedAt: Date.now() } });
  const ok = run();
  // run() may answer later (Android started on demand first): a promise of whether it started
  if (ok && typeof ok.then === 'function') {
    ok.then((r) => { if (!r && id) wm.setArgs(id, { launchFailed: true }); }, () => { if (id) wm.setArgs(id, { launchFailed: true }); });
    return true;
  }
  if (!ok && id) wm.setArgs(id, { launchFailed: true });
  return ok;
}

// An Android app's launcher entry (desktopId "waydroid.<package>") run by launch() (true when it started) only once
// Android can take it (androidsysmodel.js launchWait): started or thawed on demand, then its launcher up; Android isn't
// frozen meanwhile (noteAndroidLaunch). Then its watcher (launched below) follows it every WATCH_TICK_MS:
//   - its window counts as shown only after SHOWN_MIN_MS on screen (an app that closes as it opens showed one for 30 ms);
//   - lord-droid-wm's launch_failed for this launch (lord.android.state().launchFailed) ends it at once: the loading
//     window (opened for it if there was none) says the app didn't open, with Try Again;
//   - LAUNCH_RETRY_MS after each launch with no window, the entry runs again (relaunchStep); Android paused meanwhile is
//     woken first for the person's own launch, never a reason to give up.
// lord.apps.launch only says that lord-droid-wm started, not that it reached Android: an early one exits with
// "Android is not running (or paused)" and nobody sees it, so a missing window is the only sign besides launch_failed.
// One launch per app at a time: clicked again while it waits for Android, the same promise (no second launch, no second
// wait); clicked again while its window hasn't shown yet, nothing more runs (its watcher tries again itself).
// name: the app's name, for a loading window opened only to say it didn't open.
// → true, false, or a promise of either (rejected when Android couldn't be started: the admin action's error).
const pending = new Map();        // pkg → the promise of its launch while it waits for Android
export function launchAndroidEntry(desktopId, launch, name) {
  const pkg = androidPackageOfDesktop(desktopId);
  // an AI agent's launch runs only while Android can take it at once (androidsys.js androidLaunchGate): starting or
  // waking it is refused to an agent's input, so nothing is started, held or waited for
  if (androidLaunchGate() !== 'go') return false;
  if (pkg && pending.has(pkg)) return pending.get(pkg);
  const info = { desktopId: String(desktopId || ''), name: typeof name === 'string' ? name : '', agent: androidLaunchByAgent() };
  noteAndroidLaunch(pkg);
  const st = refreshAndroidSys();
  if (st.running && !st.frozen && st.ready) return waiting(pkg) ? true : launched(pkg, launch, info);
  const first = st.running && !st.frozen ? Promise.resolve() : ensureAndroid();
  const p = first.then(() => whenAndroidReady()).then((verdict) => {
    if (pkg) pending.delete(pkg);
    // stopped meanwhile (the person did, or it failed): the loading window says it couldn't start
    if (verdict === 'stopped') { endAndroidLaunch(pkg); return false; }
    // 'ready', or 'timeout' (an image that never says its launcher is up): the entry runs
    return waiting(pkg) ? true : launched(pkg, launch, info);
  }, (e) => { if (pkg) pending.delete(pkg); endAndroidLaunch(pkg); throw e; });
  if (pkg) pending.set(pkg, p);
  return p;
}
const windowOf = (pkg) => windows.get().some((w) => (w.args?.appId || w.appId) === `waydroid.${pkg}`);
// (QA Round 8 L-1, Android 17) opening an Android app whose window is already there, under a LordOS window: Android sees
// its task as visible and focused already ("onActivityRestartAttempt ... wasVisible=true"), so its composer asks for no
// raise and nothing came forward. LordOS brings that window forward itself, as the Dock's click does; the launch still
// runs after it (the entry's own bookkeeping). Asked by launchApp only after its agent gate (sdk/windows.js
// agentLaunchRefused: a person-only app is still refused to an agent here) and only while Android takes this launch.
// → whether a window came forward.
export function raiseAndroidWindow(desktopId) {
  if (androidLaunchGate() !== 'go') return false;
  const w = androidWindowToRaise(windows.get(), desktopId, activeDesktop.get());
  if (!w) return false;
  wm.focus(w.id);
  return true;
}
let lastLaunch = null;            // { pkg, at }: the last Android app this session launched
export const lastAndroidLaunch = () => lastLaunch;
const watching = new Map();       // pkg → its watcher { stop(), seen() }: one per app, however many times it is clicked
// launched already and its window not shown yet: its watcher tries again itself (checked once Android can take a launch,
// so a click after Android stopped still starts it)
const waiting = (pkg) => !!pkg && watching.has(pkg) && !watching.get(pkg).seen();
export const WATCH_TICK_MS = 1000;
function launched(pkg, launch, info) {
  const run = () => { try { return launch(); } catch (e) { return false; } };
  const t0 = Date.now();
  const ok = run();
  if (ok !== true) { endAndroidLaunch(pkg); return ok; }
  if (!pkg) { endAndroidLaunch(pkg); return true; }
  lastLaunch = { pkg, at: t0 };
  // clicked again after its window showed (its watcher only looks for launch_failed now): that watcher takes this
  // launch over, its hold and its time, so the hold is ended by it and a failure of this launch is still seen
  if (watching.has(pkg)) { watching.get(pkg).renew(t0); return true; }
  let at = t0;                    // the last launch: a launch_failed older than it is about an earlier one
  let tries = 1;
  let next = t0 + LAUNCH_RETRY_MS;
  let wokeAt = 0;
  let held = true;                // this launch still holds Android awake (noteAndroidLaunch)
  let failUntil = 0;              // once shown: launch_failed is looked for until then
  // its window as watched: shown once it stayed SHOWN_MIN_MS (also when it closed again before a check)
  let win = windowSeen(null, windowOf(pkg), t0);
  const look = () => { win = windowSeen(win, windowOf(pkg), Date.now()); };
  const unsub = windows.subscribe(look);
  const release = () => { if (held) { held = false; endAndroidLaunch(pkg); } };
  let timer = 0;
  const stop = () => { clearTimeout(timer); unsub(); watching.delete(pkg); release(); };
  const renew = (now) => { held = true; at = now; failUntil = Math.max(failUntil, now + LAUNCH_FAIL_WATCH_MS); };
  watching.set(pkg, { stop, renew, seen: () => { look(); return win.seen; } });
  const tick = () => {
    const now = Date.now();
    look();
    const st = refreshAndroidSys();
    const failed = launchFailedFor(st.launchFailed, pkg, at);
    // shown: the hold ends (Android may idle again), but lord-droid-wm's verdict is still looked for a moment
    if (win.seen && !failed) {
      release();
      if (!failUntil) failUntil = (win.since || now) + LAUNCH_FAIL_WATCH_MS;
      if (now >= failUntil || now - t0 >= LAUNCH_HOLD_MS) { stop(); return; }
      timer = setTimeout(tick, WATCH_TICK_MS);
      return;
    }
    const step = failed || now >= next ? relaunchStep({ shown: false, young: win.since > 0, failed, tries, st }) : 'tick';
    // the whole watch never outlasts the launch's hold; a pause met by an AI agent's launch is not woken
    if (step === 'failed' || step === 'give-up' || (step !== 'tick' && now - t0 >= LAUNCH_HOLD_MS) || (step === 'wake' && info.agent)) {
      stop();
      loadingFailed(pkg, info, step === 'failed');
      return;
    }
    if (step === 'wake') {
      // paused meanwhile: thawed (never started: stopped meanwhile, nothing), counted as a try; the entry runs again
      // once Android can take it
      if (!wokeAt || now - wokeAt >= LAUNCH_RETRY_MS) { wokeAt = now; tries++; thawAndroid().catch(() => {}); }
      next = now + WATCH_TICK_MS;
    } else if (step === 'again') {
      at = now;
      tries++;
      if (run() !== true) { stop(); loadingFailed(pkg, info, false); return; }
      next = now + LAUNCH_RETRY_MS;
    } else if (step === 'wait') {
      tries++;
      next = now + LAUNCH_RETRY_MS;
    }
    timer = setTimeout(tick, WATCH_TICK_MS);
  };
  timer = setTimeout(tick, WATCH_TICK_MS);
  return true;
}
// the loading window of pkg says the app didn't open (Try Again); open: lord-droid-wm saw it close as it opened, which the
// window says, and one is opened for it when there is none (Android was already up, so no loading window was shown)
function loadingFailed(pkg, info, open) {
  let found = false;
  const args = { launchFailed: true, launchClosed: !!open };
  for (const w of windows.get()) if (w.app === LOADING_APP && w.args?.pkg === pkg) { found = true; wm.setArgs(w.id, args); }
  if (!found && open && info) {
    wm.open(LOADING_APP, { instance: pkg, args: { pkg, name: info.name || pkg, desktopId: info.desktopId || `waydroid.${pkg}`, startedAt: Date.now(), ...args } });
  }
}

export function relaunchAndroidApp(desktopId) {
  if (typeof lord === 'undefined' || !lord.apps || typeof lord.apps.launch !== 'function') return false;
  const id = String(desktopId || '');
  // as launchApp: Android started (or thawed) on demand first, then the app's entry once its launcher is up
  if (lord.android && typeof lord.android.state === 'function') {
    const r = launchAndroidEntry(id, () => lord.apps.launch(id) === true);
    return r && typeof r.then === 'function' ? r.catch(() => false) : r;
  }
  return lord.apps.launch(id) === true;
}

export function androidInstall(app) {
  if (!source || !app) return false;
  const ok = call(source.install, app.repo, app.id, app.versionCode) !== false;
  refreshAndroid();
  return ok;
}
export function androidLaunch(pkg) { return !!source && call(source.launch, pkg) !== false; }
export function androidTurnOn() { const ok = !!source && call(source.turnOn) !== false; refreshAndroid(); return ok; }
