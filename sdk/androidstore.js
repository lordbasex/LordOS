// androidstore.js — the Store's Android apps over lord.android.store (server/src/ui/js_androidstore.c, the contract of
// 2026-12-08: F-Droid and IzzyOnDroid, each catalog verified by its signature in lord-server; every APK checked against
// it before the admin helper's android-app-install). The rules are androidmodel.js's; the pages apps/store/androidpages.js.
//
//   state                       store: { available, loaded, device, repos, list, byId, names, record, launcher, gone,
//                               pending, labels, jobs, refreshing, msg }   gone: removed apps whose launcher entry may
//                               still be listed (androidmodel.js goneAdd): their rows are hidden at once, here and in
//                               Store → Installed; pending: installed, launcher entry not written yet (pendingAfter);
//                               labels: the launcher entries' names seen this session (shownName)
//   nameOf(pkg)                 the app's one name in the Store (androidmodel.js shownName)
//   assets                      store: { "repo|pkg|kind|n": file ('' failed, null asked) }
//   startAndroidStore()         at session start: sets the source of sdk/android.js when lord.android.store is available
//   load({ fetch })             reads the catalog (fetching it first when a day old or asked)
//   refresh({ updates })        fetches every repository that is on (and the signed "Comerciales" list); updates: also asks
//                               the vendors of the apps installed from that list for their latest version (the person's
//                               Refresh; checkUpdates() when Store → Updates opens, at most every UPDATES_EVERY)
//   install(app) / remove(pkg)  ONLY from a person's click handler, synchronously: lord-server refuses them outside the
//                               dispatch of a real person's input (and under an agent). Android is started right after.
//   open(pkg)                   the same path as the launcher (launchApp of its desktop entry)
//   setRepo(id, on)             a repository on or off (person-only)
//   microg(on)                  microG's switch (true, false or 'update'), its one job (lord.android.store.microg: microG's own repository, its two
//                               packages; person-only, from the click handler like install); state.microg follows it:
//                               { job, state: 'progress'|'done'|'failed', phase, pkg, error } (sdk/microg.js waits on it)
//   requestAsset(repo, pkg, kind, n, { page })   an icon or a screenshot, verified by lord-server, into `assets`; answers
//                               its release (an effect's cleanup: a card no longer shown leaves the queue)
//
// One pump reads lord.android.store.take() while anything runs (installs, removals, the refresh, assets) and dispatches
// every event, also of jobs started before the Store was opened.
import { createStore } from './store.js';
import { settings } from './settings.js';
import { wm } from './windows.js';
import { setAndroidSource, refreshAndroid } from './android.js';
import { androidSys, refreshAndroidSys, ensureAndroid, whenAndroidReady, syncAndroidNow, androidSyncs, setAndroidBeforeStop, noteAndroidLaunch, endAndroidLaunch } from './androidsys.js';
import { launchApp, launcherAppsNow, onLinuxApps } from './apps.js';
import { locale } from './i18n.js';
import * as M from './androidmodel.js';

const api = () => (typeof lord !== 'undefined' && lord.android && lord.android.store && typeof lord.android.store.available === 'function' ? lord.android.store : null);
const call = (fn, ...a) => { try { return fn(...a); } catch (e) { return undefined; } };
export function available() { const n = api(); return !!n && call(n.available) === true; }

const EMPTY = { available: false, loaded: false, device: M.DEVICE, repos: [], list: [], byId: new Map(), names: {}, record: {}, launcher: [], gone: [], pending: [], labels: {}, opening: [], jobs: {}, refreshing: 0, msg: null, microg: null };
export const state = createStore({ ...EMPTY });
export const assets = createStore({});
const patch = (p) => state.set((s) => ({ ...s, ...p }));
let raw = [];        // the last catalog() rows (re-read after a refresh or a load), adapted once into state.list
// lord-server reads the catalog from its cache on a worker (catalog() and repos() only queue that job, then answer what
// it has: [] at the session's start, the old language's rows after a switch); its "load" event (or the refresh's it
// waits for) says the rows are there. ws237 e2e: the Store showed no Android apps after login until a manual refresh.
let loadAt = 0;      // when a load was expected (0: none); the pump runs until its event, or LOAD_WAIT_MS
let loadEnded = false;   // a load ended (or its wait ran out) since the catalog was last asked for anew
const LOAD_WAIT_MS = 60000;

// ---- reading ----

function readRepos() {
  const n = api();
  const r = n ? call(n.repos) : null;
  return (Array.isArray(r) ? r : []).filter((x) => x && M.repoOk(x.id)).map((x) => ({ id: x.id, name: typeof x.name === 'string' ? x.name : x.id,
    on: x.on === true, updated: Number(x.updated) || 0, apps: Number(x.apps) || 0, error: typeof x.error === 'string' ? x.error : '' }));
}
function adapt(device, repos) {
  const list = M.storeList(raw, device, repos);
  return { list, byId: new Map(list.map((a) => [a.id, a])) };
}
// the Android apps the launcher lists (sdk/apps.js marks them `android`), read again from their .desktop files (this also
// re-reads sdk/apps.js's list, so Store → Installed follows); a removed app's entry still there is left out (gone)
let stale = [];       // reinstalled while the old launcher entry is still listed (androidmodel.js staleAfter)
let allPkgs = [];     // every package the launcher lists, the removed ones' too
function syncLauncher() {
  let all = [];
  try { all = launcherAppsNow().filter((a) => a.android && a.android.pkg).map((a) => ({ pkg: a.android.pkg, name: a.name, desktopId: a.desktopId })); } catch (e) { all = []; }
  const s = state.get();
  const pkgs = all.map((e) => e.pkg);
  const gone = M.goneAfter(s.gone, pkgs, Date.now(), androidSyncs());
  const l = gone.length ? all.filter((e) => !M.isGone(gone, e.pkg)) : all;
  const cur = s.launcher;
  const p = {};
  if (gone !== s.gone) {
    p.gone = gone;
    // a removed app listed again (installed again outside the Store): "<name> was removed" no longer holds (ws242 e2e)
    if (s.msg && s.msg.ok && s.msg.key === 'android.done.removed' && M.isGone(s.gone, s.msg.pkg) && !M.isGone(gone, s.msg.pkg) && pkgs.includes(s.msg.pkg)) p.msg = null;
  }
  stale = M.staleAfter(stale, pkgs);
  allPkgs = pkgs;
  const pending = M.pendingAfter(s.pending, M.freshPkgs(pkgs, stale), Date.now());
  if (pending !== s.pending) p.pending = pending;
  const labels = M.labelsAfter(s.labels, l);
  if (labels !== s.labels) p.labels = labels;
  if (l.length !== cur.length || l.some((e, i) => e.pkg !== cur[i].pkg || e.name !== cur[i].name)) p.launcher = l;
  if (Object.keys(p).length) patch(p);
}
function readRecord() {
  const n = api();
  patch({ record: M.installedRecord(n ? call(n.installed) : null) });
}
function readCatalog() {
  const n = api();
  if (!n) return;
  const rows = call(n.catalog);
  raw = Array.isArray(rows) ? rows : [];
  const names = call(n.categories);
  const device = M.deviceOf(call(n.device));
  const repos = readRepos();
  // no rows yet, though a repository that is on was fetched before: lord-server is reading its cache (its load event
  // re-reads it here); with nothing to read, or once that load ended, an empty catalog is the answer
  if (M.awaitLoad(raw.length, repos, !!loadAt, loadEnded)) expectLoad();
  const loaded = raw.length > 0 || !loadAt;
  patch({ device, repos, names: names && typeof names === 'object' && !Array.isArray(names) ? names : {}, loaded, ...adapt(device, repos) });
}
function expectLoad() { loadAt = Date.now(); pumpOn(); }
// the catalog asked for anew (another language, a repository switched): lord-server reads its cache again
function reloadCatalog() { loadEnded = false; expectLoad(); readCatalog(); }

const prefs = () => (settings.get().androidStore && typeof settings.get().androidStore === 'object' ? settings.get().androidStore : {});
const setPrefs = (p) => settings.set((s) => ({ ...s, androidStore: { ...(s.androidStore && typeof s.androidStore === 'object' ? s.androidStore : {}), ...p } }));

// Reads what lord-server has (its own cache: cheap), then fetches again when the last fetch is a day old.
export function load({ fetch = false } = {}) {
  if (!available()) return;
  readRecord();
  syncLauncher();
  if (!state.get().loaded) readCatalog();
  else patch({ repos: readRepos() });
  if (fetch || M.refreshDue(state.get().repos, prefs().refreshedAt, Date.now())) refresh();
}

export function refresh({ updates = false } = {}) {
  const n = api();
  if (!n) return false;
  if (state.get().refreshing && !updates) return true;
  const id = Number(call(n.refresh, !!updates)) || 0;
  if (updates && id > 0) setPrefs({ updatesAt: Date.now() });
  if (!(id > 0)) {
    // 0: it can't start (lastError says why; a refresh that already runs answers its own id instead)
    const code = call(n.lastError) || '';
    if (code) patch({ msg: { pkg: '', ok: false, key: M.errorKey(code), code } });
    return !code;
  }
  patch({ refreshing: id, msg: null });
  pumpOn();
  return true;
}

// Store → Updates opened: the vendors of the commercial apps the Store installed are asked again, at most every
// UPDATES_EVERY (their pages are vendors' servers: never in the background, never at login)
export const UPDATES_EVERY = 6 * 3600 * 1000;
export function checkUpdates() {
  const s = state.get();
  const comm = s.repos.find((r) => r.id === M.COMMERCIAL && r.on);
  const any = Object.values(s.record).some((r) => r && r.repo === M.COMMERCIAL);
  if (!comm || !any || Date.now() - (Number(prefs().updatesAt) || 0) < UPDATES_EVERY) return false;
  return refresh({ updates: true });
}

// ---- the person's actions (call them in the click handler itself: nothing may come before the native call) ----

const lastErrorMsg = (pkg) => { const n = api(); const code = (n && call(n.lastError)) || ''; return { pkg, ok: false, key: M.errorKey(code), code }; };
function startAndroid() {
  // Android starts (or thaws) while the APK downloads; lord-server waits for it in the job's `waiting` phase
  try { const p = ensureAndroid(); if (p && typeof p.catch === 'function') p.catch(() => {}); } catch (e) { /* the job says so */ }
}

export function install(app) {
  const n = api();
  if (!n || !app || !M.packageOk(app.id)) return false;
  const id = Number(call(n.install, app.repo, app.id, app.versionCode)) || 0;
  if (!(id > 0)) { patch({ msg: lastErrorMsg(app.id) }); return false; }
  // installed again: its launcher entry counts once more; an old entry still listed is not the new install's
  if (M.isGone(state.get().gone, app.id) && allPkgs.includes(app.id) && !stale.includes(app.id)) stale = [...stale, app.id].slice(-32);
  state.set((s) => ({ ...s, msg: null, gone: M.goneDrop(s.gone, app.id), pending: M.pendingDrop(s.pending, app.id), jobs: { ...s.jobs, [app.id]: { job: id, kind: 'install', phase: 'download', pct: 0 } } }));
  pumpOn();
  startAndroid();
  return true;
}

export function remove(pkg) {
  const n = api();
  if (!n || !M.packageOk(pkg)) return false;
  const id = Number(call(n.remove, pkg)) || 0;
  if (!(id > 0)) { patch({ msg: lastErrorMsg(pkg) }); return false; }
  state.set((s) => ({ ...s, msg: null, jobs: { ...s.jobs, [pkg]: { job: id, kind: 'remove', phase: 'waiting', pct: 0 } } }));
  pumpOn();
  startAndroid();
  return true;
}

export function microg(on) {
  const n = api();
  if (!n || typeof n.microg !== 'function') return 0;
  const id = Number(call(n.microg, on === 'update' ? 'update' : !!on)) || 0;
  if (!(id > 0)) { patch({ microg: { job: 0, state: 'failed', phase: '', pkg: '', error: (call(n.lastError) || 'android.busy') } }); return 0; }
  patch({ microg: { job: id, state: 'progress', phase: 'waiting', pkg: '', error: '' } });
  pumpOn();
  startAndroid();
  return id;
}
export const microgAvailableNative = () => { const n = api(); return !!n && typeof n.microg === 'function' && call(n.available) === true; };

export function setRepo(id, on) {
  const n = api();
  if (!n || !M.repoOk(id)) return false;
  const ok = call(n.setRepo, id, !!on) === true;
  if (!ok) patch({ msg: lastErrorMsg('') });
  const repos = readRepos();
  patch({ repos, ...adapt(state.get().device, repos) });
  // lord-server reads its cache again (asj_set_repo): an already fetched repository's apps come with that load
  if (ok) { loadEnded = false; expectLoad(); }
  // a repository turned on that has nothing yet: its catalog now
  if (ok && on && repos.some((r) => r.id === id && !(r.updated > 0))) refresh();
  return ok;
}

export function open(pkg) {
  if (!M.packageOk(pkg)) return false;
  const e = state.get().launcher.find((x) => x.pkg === pkg);
  if (e) return launchApp(`desktop:${e.desktopId}`);
  // installed by the Store, its launcher entry not written yet (Android stopped right after the install: ws240 e2e):
  // Android starts, lord-droid-wm writes the entry, and the app opens through it as from the launcher
  if (state.get().record[pkg]) { openWhenListed(pkg); return true; }
  return launchApp(`desktop:${M.ANDROID_PREFIX}${pkg}`);
}
const listed = (pkg) => state.get().launcher.find((x) => x.pkg === pkg);
// polls the launcher's entries until pkg's is there (asking lord-droid-wm once a second) or ms pass; resolves it or null
function entryOf(pkg, ms) {
  return new Promise((resolve) => {
    const until = Date.now() + ms;
    const look = (n) => {
      syncLauncher();
      const e = listed(pkg);
      if (e || Date.now() >= until) { resolve(e || null); return; }
      if (n % 2 === 0) syncAndroidNow();
      setTimeout(() => look(n + 1), 500);
    };
    look(0);
  });
}
export const OPEN_ENTRY_MS = 20000;
// state.opening: the packages whose Open waits for Android or for their launcher entry (the button says "Opening…": QA
// round 2 N-1, Open within ~20 s of an install did nothing and said nothing)
const setOpening = (pkg, on) => state.set((s) => ({ ...s, opening: on ? [...s.opening.filter((p) => p !== pkg), pkg] : s.opening.filter((p) => p !== pkg) }));
function openWhenListed(pkg) {
  if (state.get().opening.includes(pkg)) return;
  setOpening(pkg, true);
  // a launch for the lifecycle: Android isn't frozen under the wait (launchApp below holds it again for the app itself)
  noteAndroidLaunch(pkg);
  let p, stopped = false, launched = false;
  try { p = Promise.resolve(ensureAndroid()); } catch (err) { p = Promise.resolve(); }
  p.catch(() => {}).then(() => whenAndroidReady()).then((v) => { stopped = v === 'stopped'; return stopped ? null : entryOf(pkg, OPEN_ENTRY_MS); })
    .then((e) => {
      // the launch holds Android itself (its watcher ends that hold): this wait's hold is not ended under it
      if (e) { launched = launchApp(`desktop:${e.desktopId}`) !== false; return; }
      // stopped meanwhile: says so (and goes once Android runs again); else the entry never came: the general message
      const code = stopped ? 'android.notRunning' : 'android.noLauncherEntry';
      // never over another action's message that came meanwhile
      const cur = state.get().msg;
      if (!cur || cur.pkg === pkg) patch({ msg: { pkg, ok: false, key: M.errorKey(code), code } });
    })
    .catch(() => {}).finally(() => { setOpening(pkg, false); if (!launched) endAndroidLaunch(pkg); });
}

// Before the person's Stop: the apps installed a moment ago get their launcher entries (androidsys.js holdStop; the
// lifecycle stops Android only once it is frozen, after its windows closed, when lord-droid-wm can't answer). Resolves when
// none is pending any more or ENTRY_HOLD_MS passed; at once when nothing is pending or Android can't answer.
export const ENTRY_HOLD_MS = 8000;
function entriesBeforeStop() {
  syncLauncher();
  if (!state.get().pending.length) return Promise.resolve();
  const st = androidSys.get();
  if (!st.running || st.frozen) return Promise.resolve();
  return new Promise((resolve) => {
    const until = Date.now() + ENTRY_HOLD_MS;
    // asked again every second: Android's package manager lists a new app a moment after the install (ws242 e2e: one ask
    // 0.9 s after the install found nothing, and nothing asked again before the stop)
    const look = (n) => {
      syncLauncher();
      if (!state.get().pending.length) { resolve(); return; }
      // out of time: what is still pending won't hold the next stop (an app with no launcher screen)
      if (Date.now() >= until) { patch({ pending: [] }); resolve(); return; }
      if (n % 2 === 0) syncAndroidNow();
      setTimeout(() => look(n + 1), 500);
    };
    look(0);
  });
}
// the person's own name for it in the Store (androidmodel.js shownName)
export const nameOf = (pkg) => { const s = state.get(); return M.shownName(pkg, s.labels, s.byId.get(pkg)); };

// Android isn't turned on yet: Settings → Android, where its switch is
export const openSettings = () => wm.open('settings', { args: { section: 'android', nonce: Date.now() } });
export const clearMsg = () => patch({ msg: null });
// an installed version's name, from the catalog (androidmodel.js versionLabel)
export const versionLabel = (pkg, code) => M.versionLabel(state.get().byId.get(pkg), code);

export function description(repo, pkg) {
  const n = api();
  if (!n || !M.repoOk(repo) || !M.packageOk(pkg)) return '';
  const d = call(n.description, repo, pkg);
  return typeof d === 'string' ? d : '';
}
export function screenshots(repo, pkg) {
  const n = api();
  if (!n || !M.repoOk(repo) || !M.packageOk(pkg)) return 0;
  return Math.max(0, Math.min(8, Number(call(n.screenshots, repo, pkg)) || 0));
}

// ---- assets: the cards' icons ASSET_RUN at a time, an open page's pictures first (androidmodel.js assetEnqueue); each
// asked once a session. requestAsset answers a release function (a component's effect cleanup): a key nobody shows any
// more leaves the queue, so the icons of a search's earlier keystrokes don't hold up the page opened after them.
const assetJobs = new Map();       // job id → key
const assetRunning = new Set();    // keys asked of lord-server
const assetRefs = new Map();       // key → how many components show it
let assetQueue = [];
export const assetKey = (repo, pkg, kind, n = 0) => `${repo}|${pkg}|${kind}|${n}`;
function assetStart(key) {
  const n = api();
  const [repo, pkg, kind, idx] = key.split('|');
  const id = n ? Number(call(n.asset, repo, pkg, kind, Number(idx))) || 0 : 0;
  if (id > 0) { assetJobs.set(id, key); assetRunning.add(key); pumpOn(); } else assets.set((m) => ({ ...m, [key]: '' }));
}
function assetsNext() {
  while (M.assetMayStart(assetQueue, assetJobs.size)) {
    const { key } = assetQueue[0];
    assetQueue = assetQueue.slice(1);
    assetStart(key);
  }
}
function releaseAsset(key) {
  const c = (assetRefs.get(key) || 0) - 1;
  if (c > 0) { assetRefs.set(key, c); return; }
  assetRefs.delete(key);
  assetQueue = M.assetDequeue(assetQueue, key);       // asked again if it is shown again
}
const NOOP = () => {};
// { page: true }: an app's page (its icon and screenshots)
export function requestAsset(repo, pkg, kind, n = 0, { page = false } = {}) {
  if (!M.repoOk(repo) || !M.packageOk(pkg) || (kind !== 'icon' && kind !== 'shot')) return NOOP;
  const key = assetKey(repo, pkg, kind, n);
  assetRefs.set(key, (assetRefs.get(key) || 0) + 1);
  let released = false;
  const release = () => { if (!released) { released = true; releaseAsset(key); } };
  const m = assets.get();
  if (key in m || assetRunning.has(key)) return release;        // there (or failed), or on its way
  if (Object.keys(m).length > 3000) assets.set(() => ({}));
  assetQueue = M.assetEnqueue(assetQueue, key, page);
  assetsNext();
  return release;
}

// ---- the pump ----
let timer = 0;
function pumpOn() { if (!timer) timer = setInterval(pump, 250); }
const relaunch = [];
let goneTimer = 0, goneAsked = 0;
// while a removed app's launcher entry is still listed: read the entries again (sdk/apps.js re-reads the .desktop files
// only when their folder changed: cheap) every 2 s in the first minute, then every 5 s, until it goes or GONE_MS passes;
// in that first minute lord-droid-wm is asked again every 2 s too (androidmodel.js goneAskDue: R-2, the removal's own
// ask comes before Android's list drops the app)
function watchGone() {
  if (goneTimer) return;
  const again = () => {
    goneTimer = 0;
    syncLauncher();
    const s = state.get(), now = Date.now();
    // only to an Android that can answer (a paused one would only make lord-droid-wm wait)
    const sys = refreshAndroidSys();
    if (sys.running && sys.ready && !sys.frozen && M.goneAskDue(s.gone, allPkgs, goneAsked, now)) { goneAsked = now; askSync(); }
    if (s.gone.length) goneTimer = setTimeout(again, s.gone.some((g) => now - g.at < M.GONE_ASK_FOR_MS) ? M.GONE_ASK_MS : 5000);
  };
  goneTimer = setTimeout(again, M.GONE_ASK_MS);
}
// Android's launcher entries brought up to date now (lord.android.sync: lord-droid-wm sync over the person's control
// socket, PR #389; asynchronous: watchGone and recheck read the entries again), as well as by androidsys.js's 20 s pass
function askSync() { syncAndroidNow(); }
const unconfirmed = new Map();     // pkg → whether its launcher entry was there when Android didn't confirm the install
// the launcher's entries again (lord-droid-wm writes one a moment after Android installed an app), and an unconfirmed
// install that now has one reads as installed
function recheck() {
  syncLauncher();
  if (!unconfirmed.size) return;
  const s = state.get();
  const pkgs = s.launcher.map((e) => e.pkg);
  for (const [pkg, had] of [...unconfirmed]) {
    const m = s.msg && s.msg.pkg === pkg ? M.unconfirmedSettled(s.msg, had, pkgs) : null;
    if (m) { patch({ msg: m }); unconfirmed.delete(pkg); }
    else if (pkgs.includes(pkg) && had) unconfirmed.delete(pkg);
  }
}
function pump() {
  const n = api();
  const events = n ? call(n.take) : null;
  // microG's job (one at a time): its progress and its end for sdk/microg.js
  for (const e of Array.isArray(events) ? events : []) {
    if (!e || e.kind !== 'microg') continue;
    const cur = state.get().microg;
    if (cur && cur.job && cur.job !== e.job) continue;
    // its end changes what the Store installed (installed.tsv): read again, so the card lists only what is still there
    if (e.state === 'done' || e.state === 'failed') readRecord();
    patch({ microg: { job: e.job, state: e.state === 'done' || e.state === 'failed' ? e.state : 'progress',
      phase: typeof e.phase === 'string' ? e.phase : (cur && cur.phase) || '', pkg: typeof e.pkg === 'string' ? e.pkg : '',
      error: typeof e.error === 'string' ? e.error : '' } });
  }
  const s = state.get();
  const r = M.applyEvents(s.jobs, Array.isArray(events) ? events : []);
  let next = r.jobs !== s.jobs ? { jobs: r.jobs } : null;
  let reread = false, catalog = false;
  for (const e of r.ended) {
    if (e.kind === 'asset') {
      const key = assetJobs.get(e.job);
      if (!key) continue;
      assetJobs.delete(e.job);
      assetRunning.delete(key);
      assets.set((m) => ({ ...m, [key]: e.ok ? e.file : '' }));
      assetsNext();
    } else if (e.kind === 'load') {
      // the catalog read from the cache (the session's first, or in a new language)
      loadAt = 0;
      loadEnded = true;
      catalog = true;
    } else if (e.kind === 'refresh') {
      loadAt = 0;
      next = { ...next, refreshing: 0, msg: e.ok ? null : { pkg: '', ok: false, key: M.errorKey(e.error), code: e.error } };
      setPrefs({ refreshedAt: Date.now() });
      catalog = true;
    } else if (e.kind === 'install' || e.kind === 'remove') {
      reread = true;
      // a vendor-list app: its row's "update available" is lord-server's, from when the catalog was read (ST-2)
      if (M.commercialRowChanged(e, raw)) catalog = true;
      // not confirmed: checked again against the launcher's entries below (unconfirmedSettled)
      if (e.kind === 'install' && !e.ok && e.error === 'android.installUnconfirmed') unconfirmed.set(e.pkg, s.launcher.some((x) => x.pkg === e.pkg));
      next = { ...next, msg: e.ok ? { pkg: e.pkg, ok: true, key: e.kind === 'install' ? 'android.done.installed' : 'android.done.removed' }
        : { pkg: e.pkg, ok: false, key: M.errorKey(e.error), code: e.error } };
      // removed (Android confirmed it; lord-server dropped its record): its rows go now, not when the entry does
      if (e.ok && e.kind === 'remove' && M.packageOk(e.pkg)) { next.gone = M.goneAdd(next.gone || s.gone, e.pkg, Date.now()); next.pending = M.pendingDrop(next.pending || s.pending, e.pkg); }
      // installed: its launcher entry is awaited (Android isn't stopped before it comes, androidsys.js holdStop)
      if (e.ok && e.kind === 'install' && M.packageOk(e.pkg) && !M.freshPkgs(allPkgs, stale).includes(e.pkg)) next.pending = M.pendingAdd(next.pending || s.pending, e.pkg, Date.now());
      if (e.ok) askSync();
    }
  }
  if (next) patch(next);
  // a load that never said so (lord-server answered nothing): what it has is shown, and the pump may stop
  if (loadAt && Date.now() - loadAt > LOAD_WAIT_MS) { loadAt = 0; loadEnded = true; catalog = true; }
  if (catalog) readCatalog();
  if (reread) {
    readRecord();
    syncLauncher();
    // lord-droid-wm writes (or removes) the app's launcher entry a moment after Android installed it
    relaunch.push(setTimeout(recheck, 3000), setTimeout(recheck, 10000), setTimeout(recheck, 30000));
    while (relaunch.length > 8) clearTimeout(relaunch.shift());
    if (state.get().gone.length) watchGone();
  }
  const st = state.get();
  const mgRunning = st.microg && st.microg.state === 'progress';
  if (!Object.keys(st.jobs).length && !st.refreshing && !assetJobs.size && !loadAt && !mgRunning) { clearInterval(timer); timer = 0; }
}

// ---- the source of sdk/android.js ----
// No `phase`: the loading window keeps reading Android's own state (androidsys.js), as before.
const source = {
  store: () => {
    const s = state.get();
    // busy: microG's job runs (the lifecycle never freezes or stops Android under it, its downloads included: QA M-1)
    return { on: !!androidSys.get().installed, catalog: s.list, installed: M.installedJoin(s.record, s.launcher.map((e) => e.pkg)), jobs: s.jobs, repoOrder: M.REPOS,
      busy: !!(s.microg && s.microg.state === 'progress') };
  },
  install: (repo, pkg) => { const a = state.get().byId.get(pkg); return a && a.repo === repo ? install(a) : false; },
  launch: (pkg) => open(pkg),
  turnOn: () => { openSettings(); return true; },
};

let started = false, waiting = false;
export function startAndroidStore() {
  if (started) return;
  if (!available()) {
    // not offered yet (QA RC1-01: a release without Android, so the Store says "Soon"); it starts once a source carries
    // lordos-bridge-android or it gets installed (androidsys.js reads that again on its tick: androidSys.offered)
    if (!waiting && api()) { waiting = true; androidSys.subscribe(() => { if (!started && androidSys.get().offered) startAndroidStore(); }); }
    return;
  }
  started = true;
  patch({ available: true });
  setAndroidSource(source);
  state.subscribe(refreshAndroid);
  // Android's entries came or went (androidwatch.js), or all of them at a removal: the Store's own list too
  onLinuxApps(syncLauncher);
  let on = !!androidSys.get().installed;
  let data = !!androidSys.get().data;
  let running = !!androidSys.get().running;
  androidSys.subscribe(() => {
    const st = androidSys.get();
    const now = !!st.installed;
    if (now !== on) { on = now; refreshAndroid(); }
    // the person's Android removed, or a new one started: what the Store installed in it (lord-server forgets a removed one's)
    if (!!st.data !== data) { data = !!st.data; readRecord(); }
    // Android running again: "Android isn't running" is no longer true (androidmodel.js msgAfterStart)
    if (!!st.running !== running) {
      running = !!st.running;
      const msg = state.get().msg;
      const kept = M.msgAfterStart(msg, running);
      if (kept !== msg) patch({ msg: kept });
    }
  });
  setAndroidBeforeStop(entriesBeforeStop);
  // another language: lord-server reads the catalog's texts (names, summaries, categories) in it; asking for the
  // catalog queues that load, and its event shows them (ws237: Spanish categories next to an Arabic Store)
  let lang = locale.get().lang;
  locale.subscribe(() => {
    const now = locale.get().lang;
    if (now === lang) return;
    lang = now;
    // after this change reached lord-server (lord.text.setLanguage, i18n.js's own subscriber)
    if (state.get().loaded || raw.length) setTimeout(reloadCatalog, 0);
  });
}
