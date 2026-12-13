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
//   androidInstall(app) / androidLaunch(pkg)   the Store's buttons, through the source
//
// The source is the bridge's side of LordOS: { phase(): 'off'|'starting'|'running'|'failed', store(): { on, catalog,
// installed, jobs, repoOrder }, install(repo, pkg, versionCode), launch(pkg), turnOn() }, every member optional. The real
// one is sdk/androidstore.js over lord.android.store (approved 2026-12-08), set at session start only when
// lord.android.store.available(); it gives no phase, so the container's phase stays unknown (the loading window then
// shows while no Android window is on screen and closes when the app's own window maps). Without it the Store's
// "Android apps" section stays "Soon". Some tests and headless scenes set a made-up source.
import { createStore } from './store.js';
import { wm, windows } from './windows.js';
import { bootPhase, needsLoading, isAndroidAppId } from './androidmodel.js';
import { storeJobsRunning } from './androidsysmodel.js';
import { ensureAndroid, androidLaunchGate, refreshAndroidSys, setAndroidJobsBusy, setAndroidJobsProbe, noteAndroidLaunch, endAndroidLaunch, whenAndroidReady } from './androidsys.js';
import { androidPackageOfDesktop, relaunchStep, LAUNCH_RETRY_MS } from './androidsysmodel.js';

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
// frozen meanwhile (noteAndroidLaunch). LAUNCH_RETRY_MS after each launch whose window hasn't mapped, it runs again
// (relaunchStep). lord.apps.launch only says that lord-droid-wm started, not that it reached Android: an early one
// exits with "Android is not running (or paused)" and nobody sees it, so a missing window is the only sign.
// One launch per app at a time: clicked again while it waits for Android, the same promise (no second launch, no second
// wait); clicked again while its window hasn't mapped yet, nothing more runs (its watcher tries again itself).
// → true, false, or a promise of either (rejected when Android couldn't be started: the admin action's error).
const pending = new Map();        // pkg → the promise of its launch while it waits for Android
export function launchAndroidEntry(desktopId, launch) {
  const pkg = androidPackageOfDesktop(desktopId);
  // an AI agent's launch runs only while Android can take it at once (androidsys.js androidLaunchGate): starting or
  // waking it is refused to an agent's input, so nothing is started, held or waited for
  if (androidLaunchGate() !== 'go') return false;
  if (pkg && pending.has(pkg)) return pending.get(pkg);
  noteAndroidLaunch(pkg);
  const st = refreshAndroidSys();
  if (st.running && !st.frozen && st.ready) return waiting(pkg) ? true : launched(pkg, launch, launch(), 1);
  const first = st.running && !st.frozen ? Promise.resolve() : ensureAndroid();
  const p = first.then(() => whenAndroidReady()).then((verdict) => {
    if (pkg) pending.delete(pkg);
    // stopped meanwhile (the person did, or it failed): the loading window says it couldn't start
    if (verdict === 'stopped') { endAndroidLaunch(pkg); return false; }
    // 'ready', or 'timeout' (an image that never says its launcher is up): the entry runs
    return waiting(pkg) ? true : launched(pkg, launch, launch(), 1);
  }, (e) => { if (pkg) pending.delete(pkg); endAndroidLaunch(pkg); throw e; });
  if (pkg) pending.set(pkg, p);
  return p;
}
const windowOf = (pkg) => windows.get().some((w) => (w.args?.appId || w.appId) === `waydroid.${pkg}`);
const watching = new Map();       // pkg → its watcher { stop(), seen() }: one per app, however many times it is clicked
// launched already and its window not seen yet: its watcher tries again itself (checked once Android can take a launch,
// so a click after Android stopped still starts it)
const waiting = (pkg) => !!pkg && watching.has(pkg) && !watching.get(pkg).seen();
function launched(pkg, launch, ok, tries) {
  if (ok !== true) { endAndroidLaunch(pkg); return ok; }
  if (!pkg) { endAndroidLaunch(pkg); return true; }
  if (watching.has(pkg)) return true;
  // its window mapped at any time since the launch counts (closed again before the check: never launched again)
  let seen = windowOf(pkg);
  const unsub = windows.subscribe(() => { if (!seen && windowOf(pkg)) seen = true; });
  // ends this app's launch hold only (another app's pending launch keeps its own)
  const stop = () => { unsub(); watching.delete(pkg); endAndroidLaunch(pkg); };
  watching.set(pkg, { stop, seen: () => seen || windowOf(pkg) });
  const check = (n) => setTimeout(() => {
    const step = relaunchStep({ shown: seen || windowOf(pkg), tries: n, st: refreshAndroidSys() });
    if (step === 'done') { stop(); return; }
    // no window after every try (an app whose first screen is Android's own dialog): the loading window says so now,
    // not when its own wait runs out (a window that maps later still closes it)
    if (step === 'give-up') { stop(); loadingFailed(pkg); return; }
    let again = true;
    if (step === 'again') { try { again = launch() === true; } catch (e) { again = false; } }
    if (again) check(n + 1); else { stop(); loadingFailed(pkg); }
  }, LAUNCH_RETRY_MS);
  check(tries);
  return true;
}
function loadingFailed(pkg) {
  for (const w of windows.get()) if (w.app === LOADING_APP && w.args?.pkg === pkg) wm.setArgs(w.id, { launchFailed: true });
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
