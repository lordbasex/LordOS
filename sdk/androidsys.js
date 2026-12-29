// androidsys.js — the person's Android as a system piece: its state, turning it on, the lifecycle, removal
// (LordOS-bridge docs/ANDROID.md §2, docs/PHASES.md A1 and "Android lifecycle", approved 2026-12-07; AGENTS.md "Android
// (stage A1)"). Everything privileged is one of the admin helper's closed android-* actions (server/src/droid/
// droid_admin.h); the state is lord.android.state() (read-only). The rules of the lifecycle are in androidsysmodel.js.
//
//   androidSys                  store: { known (lord.android.state() was read), offered, installed, images, data (the
//                               person's Android data is there: androidsysmodel.js androidEntriesShown), running, frozen, memoryMiB, tasks, shared, net, ready, androidBusy,
//                               microg, mic (the microphone choice root saved, X28), version ({ android, lineage, build } of
//                               the installed images, or null), busy, error }
//   setAndroidJobsBusy(on)      the Store's Android install or removal jobs run: Android is not frozen or stopped meanwhile
//   setAndroidJobsProbe(fn)     how to read them again (the tick asks: a busy flag never goes stale)
//   androidInfo(pkg)            Android's App info screen for an installed app (lord.android.info; person-only)
//   androidSettingsNow()        what Android gets of LordOS's settings now
//   refreshAndroidSys()         reads lord.android.state() again
//   androidNetRow()             Settings' "Network" row: 'on', 'starting', 'off', 'blocked', 'offline' or '' (none)
//   ensureAndroid()             starts (or thaws) it for an app being opened; resolves when the admin action answered
//   noteAndroidLaunch(pkg) / endAndroidLaunch(pkg)   that app's launch is pending (Android isn't frozen under it) / ended
//   holdAndroidAwake()          (SH-3) a share the person started: Android isn't frozen or stopped until the returned
//                               release() (HOLD_MAX_MS at most); never starts it
//   wakeAndroidForShare()       (SH-3) thaws a paused Android for the person's own share; never starts a stopped one,
//                               never for an AI agent's input; a promise of whether it thawed
//   whenAndroidReady()          resolves 'ready', 'stopped' or 'timeout' (androidsysmodel.js launchWait): when an app may
//                               be launched
//   stopAndroid() / setAndroidMic(on) / restartAndroid()
//   androidAdbReady(onStep) / setAndroidAdb(handle)   Debugging (adb) (docs/ANDROID-ADB.md): Debian's adb package installed
//                               when it is missing and Android started or thawed ('install' | 'start' to onStep), then
//                               on with the password in a secret field, or off with handle 0. The person's only
//   syncAndroidNow() / androidSyncs()   lord.android.sync now / when the asks that reached lord-droid-wm were made
//   setAndroidBeforeStop(fn)    fn() → a promise Android's stop waits for, at most STOP_HOLD_MS (the Store's new entries)
//   setAndroidMicrog(on)        android-microg on|off: the person's microG choice, saved root-side (M7; microg.js runs
//                               the whole switch: the apps, the choice, the restart)
//   androidSupported()          this computer can run Android (x86-64 only for now; androidsysmodel.js androidArchOk)
//   androidOfferNow()           what Settings → Android offers: 'on', 'soon' (no source carries lordos-bridge-android and
//                               it isn't installed: Android is in development here), 'needsPc' or 'off' (androidOffer)
//   androidTurnOnSize()         { download, installed } bytes turning it on takes (the package engine's plan), or null
//   turnOnAndroid(onStep)       the "Turn on Android apps" switch: lordos-bridge-android and lordos-android-image (the
//                               images, a package of their own: docs/ANDROID-IMAGE-PACKAGE.md) in one pkg-install, after a
//                               free-space check, then the binder modules
//   removeAndroid(all)          android-remove data|all; "all" then removes both packages (pkg-remove); the person's
//                               ~/Android folder stays (it holds the protected From LordOS)
//   androidGpuPlan() / setAndroidGpu(choice) / retryAndroidGpu()   the graphics card Android draws on: what the next start
//                               gives it, the person's choice ('card' | 'cpu'), and a card that failed tried again
//                               (androidgpumodel.js, docs/ANDROID-GPU.md)
//   androidPrefs()              settings.android: { idleMinutes, background: [package…], stopOnClose: [package…], microgPush, gpu, gpuFailed, gpuTry, gamepads, gamepadSwap, camera }
//   carryMicChoice()            hands an older version's saved microphone choice (settings migration 12) to root once
//                               (android-mic on), at the desktop's start
//   startAndroidSys()           the lifecycle (windows → freeze → stop) and the menu bar item (androidstatus.jsx)
//
// Settings → Android is where the person turns it on and off; nothing here runs before Android is installed.
import { createStore } from './store.js';
import { admin } from './admin.js';
import { settings, saveSettingsNow, takeAndroidMicCarry } from './settings.js';
import { windows } from './windows.js';
import { step, initial, idleMinutesOf, gamepadSwapList, gamepadSwapped, backgroundList, isAndroidWindowId, sharedNotice, volumeNotice, androidVolumeOf, volumeMoving, androidNetOf, computerOnline, netNotice, netRow, androidArchOk, androidSettingsOf, launchWait, launchWaitStart, startArgOf, startRetryArg, launchGate, freezeOrdered, launchFailedOf, androidVersionOf, sameAndroidVersion, androidOffer, androidRoom, androidSizeOf, androidRemoveNames, androidEntriesShown, ANDROID_IMAGE_PACKAGE, REMOVE_PKG_TRIES, REMOVE_PKG_WAIT_MS, pkgBusyCode, settingsPushAllowed, SETTINGS_SETTLE_MS } from './androidsysmodel.js';
import { androidRenderOk, androidGpuChoice, gpuMark, gpuPlan, gpuTryNext, gpuWatch, gpuWatchStart, gpuRefused } from './androidgpumodel.js';
import { keepsAndroidRunning } from './microgmodel.js';
import { androidEntries } from './androidentries.js';
import { androidLook } from './androidlook.js';
import { locale } from './i18n.js';
import { notify } from './notify.js';
import { t } from './i18n.js';
import { codeError } from './errors.js';
import { firewall } from './monitor.js';
import { refuseAgentInput } from './handsdeny.js';
import { cameraName } from './androidcammodel.js';

export const ANDROID_PACKAGE = 'lordos-bridge-android';
const EMPTY = { known: false, offered: false, installed: false, images: false, data: false, running: false, frozen: false, memoryMiB: 0, tasks: 0, shared: '', volume: '', volumeSupported: false, volumeWanted: false, net: '', ready: false, androidBusy: '', microg: false, microgSupported: false, adb: false, adbSupported: false, version: null, render: '', gpu: null, imageId: '', busy: null, error: null };
export const androidSys = createStore({ ...EMPTY });

const native = () => (typeof lord !== 'undefined' && lord.android && typeof lord.android.state === 'function' ? lord.android : null);
// Android is offered on this system (QA RC1-01): lord.android.store.available() is true only on x86-64 with the store's
// helpers and with lordos-bridge-android installed or carried by a configured source (server/src/ui/js_androidstore.c).
// Without it Android is "in development" here: Settings and the Store say "Soon" and nothing is downloaded.
const storeOffered = () => { try { return !!(lord.android.store && lord.android.store.available() === true); } catch (e) { return false; } };

// Android's network (lord-droid's net=; androidsysmodel.js netNotice, netRow). Its firewall row is its own scope's,
// lordos-net-android.scope: the person may have turned it off there on purpose
const FW_ANDROID = 'lordos:android';
let netTold = null;
const online = () => { try { return computerOnline(lord.net.routes()); } catch (e) { return true; } };
const androidNetBlocked = () => firewall.available() && (firewall.appRule(FW_ANDROID) === 'deny'
  || firewall.blocks(FW_ANDROID, 'no-internet') || firewall.blocks(FW_ANDROID, 'no-network'));
export function androidNetRow(st = androidSys.get()) {
  return st.running && st.net ? netRow({ st, online: online(), blocked: androidNetBlocked() }) : '';
}

export function refreshAndroidSys() {
  const n = native();
  let st = {}, read = false;
  // known: the state was really read (a realm that refuses lord.android throws: the launcher then shows Android's entries)
  try { const o = n ? n.state() : null; if (o && typeof o === 'object') { st = o; read = true; } } catch (e) { st = {}; }
  const cur = androidSys.get();
  const next = { ...cur, known: read, offered: !!st.installed || storeOffered(), installed: !!st.installed, images: !!st.images, data: st.data === true, running: !!st.running, frozen: !!st.frozen,
    memoryMiB: Number(st.memoryMiB) || 0, tasks: Number(st.tasks) || 0, shared: typeof st.shared === 'string' ? st.shared : '', net: androidNetOf(st.net),
    volume: st.running ? androidVolumeOf(st.volume) : '', volumeSupported: st.volumeSupported === true, volumeWanted: st.volumeWanted === true,
    // the launcher is up (never frozen before), and what Android itself says it is busy with (lord-droid's busy=)
    ready: st.ready === true, androidBusy: st.busy === 'install' ? 'install' : '',
    microg: st.microg === true, microgSupported: st.microgSupported === true, mic: st.mic === true,
    // debugging with adb is on now (never saved), and this lord-droid has it
    adb: st.adb === true, adbSupported: st.adbSupported === true,
    // the card it draws on ('' the processor), the one a start could be given, the installed images' stamp (js_droidsys.c)
    render: androidRenderOk(st.render) ? st.render : '', systemUi: Number(st.systemUi) || 0, refused: Number(st.refused) || 0, gpu: st.gpu && typeof st.gpu === 'object' ? st.gpu : null, imageId: typeof st.imageId === 'string' ? st.imageId : '',
    // the last launched app closed as it opened (lord-droid-wm's launch_failed=, C-1): { pkg, at } (at: unix seconds)
    launchFailed: launchFailedOf(st.launchFailed) };
  // the installed images' version, Android running or not (null: no images, or not recorded since they changed); the
  // same object kept while it says the same, so the store doesn't change every tick
  const ver = androidVersionOf(st.version);
  next.version = sameAndroidVersion(cur.version, ver) ? cur.version || null : ver;
  // ~/Android stopped being shared (lord-droid refused or undid the bind, its sweep failed closed): told once
  const sn = sharedNotice(cur.shared, next.shared);
  if (sn) notify({ app: 'settings', title: t(sn.title || 'android.shared.title'), body: t(sn.key), sticky: !sn.calm });
  // the folders its apps save in aren't ~/Android's this time (androidsysmodel.js volumeNotice): told once per reason
  const vn = volumeNotice(cur.volume, next.volume, next.shared);
  if (vn) notify({ app: 'settings', title: t(vn.title), body: t(vn.key), sticky: true });
  // Android has no network (its network process ended): told once per run, with what to do. The computer and the firewall
  // are asked only then
  const off = next.running && next.net === 'off';
  if (read) {
    const nn = netNotice({ told: netTold, st: next, online: off ? online() : true, blocked: off && androidNetBlocked() });
    netTold = nn.told;
    if (nn.say) notify({ app: 'settings', title: t('android.net.title'), body: t('android.net.off'), sticky: true });
  }
  if (JSON.stringify(next) !== JSON.stringify(cur)) androidSys.set(next);
  // the launcher's Android entries (sdk/apps.js): out while this person's Android is removed or not started since
  const shown = androidEntriesShown(next);
  if (androidEntries.get() !== shown) androidEntries.set(shown);
  return next;
}

export function androidPrefs(s = settings.get()) {
  const a = (s && s.android) || {};
  // the microphone choice is root's (android-mic, X28; lord.android.state().mic), never a setting; so is whether apps
  // save in ~/Android (android-volume; volumeWanted)
  return { idleMinutes: idleMinutesOf(a.idleMinutes), background: backgroundList(a.background), stopOnClose: backgroundList(a.stopOnClose),
    microgPush: a.microgPush === true, gpu: androidGpuChoice(a.gpu), gpuFailed: gpuMark(a.gpuFailed), gpuTry: gpuMark(a.gpuTry),
    gamepadSwap: gamepadSwapList(a.gamepadSwap),
    camera: cameraName(a.camera),                    // which of the computer's cameras Android gets, '' the first (androidcam.js)
    gamepads: a.gamepads !== false };             // game controllers: on unless the person turned them off
}
export function setAndroidPrefs(patch) {
  settings.set((s) => ({ ...s, android: { ...androidPrefs(s), ...patch } }));
}

const busy = (b, error = null) => androidSys.set((s) => ({ ...s, busy: b, error }));

let life = initial();
let jobsBusy = false;
let jobsProbe = null;
export function setAndroidJobsBusy(on) {
  jobsBusy = !!on;
  // seen now, even if no tick sees it (a removal that ends within a second): the settle time counts from here
  if (jobsBusy) life = step(life, { type: 'busy', now: Date.now() }).state;
}
// android.js gives a probe that reads the Store's jobs again: the tick asks it, so a busy flag never goes stale
export function setAndroidJobsProbe(fn) { jobsProbe = typeof fn === 'function' ? fn : null; }
const jobsBusyNow = () => { if (jobsProbe) { try { jobsBusy = !!jobsProbe(); } catch (e) { jobsBusy = false; } } return jobsBusy; };

// ---- Android follows LordOS (decision B, 2026-12-08): the launcher entries and icons (lord.android.sync, every 20 s
// while Android runs and once its launcher is up), and the language, region, time zone, mode and accent
// (lord.android.applySettings: when the launcher comes up and on every change). Both through lord-droid-wm and the
// person's control socket; applySettings is the person's own (refused while an AI agent's input is delivered: it is
// sent again on the next change or start). ----
const nativeCall = (name, ...a) => { const n = native(); try { return n && typeof n[name] === 'function' ? n[name](...a) : null; } catch (e) { return null; } };
const zoneNow = () => { try { return lord.time.zone(); } catch (e) { return ''; } };
let lastSync = 0, sentSettings = '', wasReady = false;
// the person's "Game controllers" switch, told to lord-server (docs/ANDROID-CONTROLLERS.md; droid/pads.c, off until told).
// Refused while an AI agent's input is delivered: told at the next look
let sentPads = '';
function tellGamepads() {
  const p = androidPrefs(), json = JSON.stringify([p.gamepads, p.gamepadSwap]);
  if (sentPads !== json && nativeCall('gamepads', p.gamepads, p.gamepadSwap) === true) sentPads = json;
}
// the models plugged in now: [{ id, name }]; null when the installed lord-droid has no controllers yet
export function androidGamepadsPresent() {
  const l = nativeCall('gamepadsPresent');
  return Array.isArray(l) ? l : null;
}
// (QA Round 14 N-9R) no look change for Android across a theme switch (androidsysmodel.js settingsPushAllowed): held
// from just before themes.use changes the mode until this context is discarded (released when the switch didn't
// happen), and a new context sends its first one SETTINGS_SETTLE_MS after its tick first ran, from the tick
let settingsHeld = false, settleUntil = Infinity;
export function holdAndroidSettings(on) {
  settingsHeld = !!on;
  if (!settingsHeld) follow(androidSys.get());
}
export function androidSettingsNow() {
  const l = locale.get(), look = androidLook.get();
  return androidSettingsOf({ lang: l.lang, region: l.region, zone: zoneNow(), dark: look.dark, accent: look.accent });
}
function follow(st, force) {
  tellGamepads();
  if (!st.running || !st.ready || st.frozen) { if (!st.running) { wasReady = false; sentSettings = ''; } return; }
  const now = Date.now();
  const first = !wasReady;
  wasReady = true;
  if (first || force || now - lastSync >= 20000) { lastSync = now; syncAndroidNow(); }
  // held or settling: nothing is marked sent, so the tick after it sends what is wanted then
  if (!settingsPushAllowed({ held: settingsHeld, now, settleUntil })) return;
  const want = androidSettingsNow();
  const json = JSON.stringify(want);
  if (Object.keys(want).length && (first || json !== sentSettings)) {
    const r = nativeCall('applySettings', want);
    if (r && r.req) sentSettings = json;
  }
}
// lord-droid-wm asked to bring Android's launcher entries up to date (lord.android.sync); the asks queued while Android
// ran, was ready and not frozen are kept (the last few, newest last): the Store reads them (androidmodel.js goneSettled)
// to tell a removed app's entry still listed from an app installed again outside the Store
const syncs = [];
export function syncAndroidNow() {
  const st = refreshAndroidSys();
  const r = nativeCall('sync');
  const ok = !!(r && r.req);
  if (ok && st.running && st.ready && !st.frozen) { syncs.push(Date.now()); if (syncs.length > 4) syncs.shift(); }
  return ok;
}
export const androidSyncs = () => syncs.slice();

// Before the person stops Android (the menu bar's or Settings' Stop; the lifecycle stops it only once frozen, when
// lord-droid-wm can't answer): the Store's apps installed a moment ago get their launcher entries first (androidstore.js; ws240 e2e: stopped 6 s after an install, the entry came only at the next
// start). Bounded: never more than STOP_HOLD_MS.
export const STOP_HOLD_MS = 9000;
let beforeStop = null;
export function setAndroidBeforeStop(fn) { beforeStop = typeof fn === 'function' ? fn : null; }
function holdStop() {
  if (!beforeStop) return Promise.resolve();
  let p, timer = 0;
  try { p = Promise.resolve(beforeStop()); } catch (e) { p = Promise.resolve(); }
  return Promise.race([p.catch(() => {}), new Promise((res) => { timer = setTimeout(res, STOP_HOLD_MS); })]).finally(() => clearTimeout(timer));
}
// an Android app opened while the Stop waited: the stop is dropped (it would close the app just opened)
let opened = 0;

// the lifecycle's own pause or stop refused (QA Round 7, R-1: Hands refused android-stop while an agent's input was the
// last): the state before it comes back (androidsysmodel.js 'refused'), so the next tick asks again
const refusedBy = (e) => !!e && typeof e === 'object' && e.code === 'hands.refused';
let refusedSaid = '';
function lifeRefused(action, idleSince) {
  return (e) => {
    if (!refusedBy(e)) return;
    if (refusedSaid !== action) console.log(`android: the idle ${action} was refused (an AI agent's input was the last); asked again at each tick`);
    refusedSaid = action;
    life = step(life, { type: 'refused', action, idleSince }).state;
  };
}

function apply(ev) {
  const idleBefore = life ? life.idleSince : 0;
  const r = step(life, ev);
  life = r.state;
  if (r.action === 'start') return start();
  if (r.action === 'thaw') return admin.run('android-freeze', 'off', null, { quiet: true }).catch(() => {}).finally(refreshAndroidSys);
  if (r.action === 'freeze') {
    const at = Date.now();
    freezeAt = at;    // ordered and not in the state yet: an agent's launch must not take Android for running (launchGate)
    return admin.run('android-freeze', 'on', null, { quiet: true }).then(() => { refusedSaid = ''; }, lifeRefused('freeze', idleBefore)).finally(() => { if (freezeAt === at) freezeAt = 0; refreshAndroidSys(); });
  }
  if (r.action === 'stop') gpuEnd();
  if (r.action === 'stop') return admin.run('android-stop', '', null, { quiet: true }).then(() => { refusedSaid = ''; }, lifeRefused('stop', idleBefore)).finally(refreshAndroidSys);
  return Promise.resolve();
}

function startArg(gpu) {
  let set = {};
  try { set = androidSettingsNow(); } catch (e) { set = {}; }
  return startArgOf({ set, gpu });
}
const askStart = (arg) => admin.run('android-start', arg, null, { quiet: true })
  // refused as an invalid argument with the language or time zone in it: a root helper older than this bundle; once
  // more without them (androidsysmodel.js startRetryArg)
  .catch((e) => {
    const again = startRetryArg(arg, e);
    if (again === null) throw e;
    console.log('android: android-start refused the language and time zone words (an older root helper?): started without them');
    return admin.run('android-start', again, null, { quiet: true });
  });
function start() {
  const plan = androidGpuPlan(refreshAndroidSys());
  const g = plan.render ? gpuBegin(plan) : gpuEnd();
  busy('starting');
  return askStart(startArg(plan.render))
    .then(() => { if (g && gw === g) g.w = gpuWatchStart(Date.now(), plan.render, g.refused); busy(null); refreshAndroidSys(); })
    .catch((e) => { if (g && gw === g) { gpuEnd(); setAndroidPrefs({ gpuTry: null }); } life = initial(); busy(null, e); refreshAndroidSys(); throw e; });
}

// ---- the graphics card (androidgpumodel.js; docs/ANDROID-GPU.md) ----
export function androidGpuPlan(st = androidSys.get()) {
  const p = androidPrefs();
  return gpuPlan({ offer: st.gpu, imageId: st.imageId, choice: p.gpu, failed: p.gpuFailed, tried: p.gpuTry });
}
// the person's choice, for the next start (Settings offers to restart a running Android)
export function setAndroidGpu(choice) { setAndroidPrefs({ gpu: androidGpuChoice(choice) }); }
// a card that didn't work is tried again at the next start
export function retryAndroidGpu() { setAndroidPrefs({ gpu: 'card', gpuFailed: null, gpuTry: null }); }

// The start being watched: { plan, name, w: gpuWatch's state (null until android-start answered), step: 'card' (started
// with it), 'back' (being started again without it) or 'cpu' (that start being watched), timer }. The timer is set in the
// start itself, so its runs have the start's own origin (js_prelude.h): the person's, or the desktop's.
let gw = null;
// the start that worked and still runs on the card: its first window may open much later, and its buffers be refused then
let cardRun = null;
function gpuEnd() {
  cardRun = null;
  if (gw) clearInterval(gw.timer);
  gw = null;
  return null;
}
function gpuBegin(plan, adopted) {
  gpuEnd();
  const g = { plan, name: (androidSys.get().gpu || {}).name || '', refused: androidSys.get().refused || 0, w: null, step: 'card', timer: 0 };
  // on the disk before Android touches the card: a computer that hangs with it finds the count at the next start
  if (!adopted) { setAndroidPrefs({ gpuTry: gpuTryNext(androidPrefs().gpuTry, plan) }); try { saveSettingsNow('queued'); } catch (e) { /* saved in 300 ms */ } }
  g.timer = setInterval(() => gpuTick(g), 1000);
  gw = g;
  return g;
}
function gpuTick(g) {
  if (gw !== g || !g.w || g.step === 'back') return;
  // the person's files are being moved first (volume=moving): Android hasn't begun to start, nothing to judge yet
  if (volumeMoving(refreshAndroidSys().volume) !== null) { g.w = gpuWatchStart(Date.now(), g.step === 'card' ? g.plan.render : undefined, g.refused); return; }
  const r = gpuWatch(g.w, refreshAndroidSys(), Date.now());
  g.w = r.w;
  if (r.verdict === 'wait') return;
  if (g.step === 'cpu') {
    gpuEnd();
    if (r.verdict === 'ok') {
      // Android works without the card: the card is what failed. Remembered, and said once
      setAndroidPrefs({ gpuFailed: { card: g.plan.card, image: g.plan.image }, gpuTry: null });
      notify({ app: 'settings', title: t('android.gpu.fellBackTitle'), body: t('android.gpu.fellBack', { card: g.name || t('android.gpu.card') }), sticky: true });
    } else {
      setAndroidPrefs({ gpuTry: null });         // it doesn't start either way: nothing learnt about the card
      if (r.verdict === 'failed') busy(null, codeError('android.startFailed'));
    }
    return;
  }
  if (r.verdict !== 'failed') {
    // it works, or what runs is another start's: either way this one got its answer
    gpuEnd();
    setAndroidPrefs({ gpuTry: null });
    if (r.verdict === 'ok') cardRun = g;
    return;
  }
  console.log(`android: it didn't finish starting on ${g.plan.render} (${g.plan.card}, ${r.why}); started once more without the graphics card`);
  gpuBack(g);
}
// the lifecycle's tick: Android running on the card since a start that worked, and lord-server can't take its buffers
function gpuLate(st) {
  const g = cardRun;
  if (!g || gw) return;
  if (!st.running || st.render !== g.plan.render) { cardRun = null; return; }
  if (!gpuRefused(st, g.refused)) return;
  gpuBegin(g.plan, true).w = gpuWatchStart(Date.now(), g.plan.render, g.refused);     // judged at its next look: 'buffers'
}
// stopped, then started without the card. An answer that comes after the person's Stop (gw is another's) changes nothing
async function gpuBack(g) {
  g.step = 'back';
  busy('starting');
  try {
    if (refreshAndroidSys().running) await admin.run('android-stop', '', null, { quiet: true });
    if (gw !== g) return;
    await askStart(startArg(''));
    if (gw !== g) return;
    g.w = gpuWatchStart(Date.now());
    g.step = 'cpu';
    busy(null);
  } catch (e) {
    if (gw !== g) return;
    // refused while an AI agent's input is the last (as the lifecycle's own stop): asked again at the next tick
    if (refusedBy(e)) { g.step = 'card'; return; }
    gpuEnd();
    setAndroidPrefs({ gpuTry: null });
    busy(null, e);
  } finally { refreshAndroidSys(); }
}

// whose input is being handled: an AI agent's (lord.hands.injecting; false without Hands, or when it can't be asked)
// or the shell is answering a call made for one (Hands' open_app and open_path run their launch inside agentTurn)
let agentTurns = 0;
export function agentTurn(fn) { agentTurns++; try { return fn(); } finally { agentTurns--; } }
export const agentInput = () => { if (agentTurns > 0) return true; try { return typeof lord !== 'undefined' && typeof lord.hands?.injecting === 'function' && lord.hands.injecting() === true; } catch (e) { return false; } };
// whether the input being handled now is an AI agent's (a launch's watcher remembers it: a pause met later is woken
// only for the person's own launch, since waking Android is an administrator action refused to an agent)
export const androidLaunchByAgent = () => agentInput();
let freezeAt = 0;         // when the lifecycle's last pause was ordered, 0 once it was answered
// 'go', or 'android-off': the launch being asked now is an AI agent's and Android is stopped, paused or being paused
// (androidsysmodel.js launchGate). Read and answered in one turn; sdk/android.js asks it before anything is opened.
export function androidLaunchGate() {
  const agent = agentInput();
  if (!agent) return 'go';
  let st = null;
  try { st = refreshAndroidSys(); } catch (e) { st = null; }
  return launchGate({ agent, st, freezing: freezeOrdered(freezeAt, Date.now()), stopping: androidSys.get().busy === 'stopping' });
}

// an Android app is being opened (sdk/apps.js launchApp for a waydroid.<package> entry)
export function ensureAndroid() {
  opened++;
  const st = refreshAndroidSys();
  life = step(life, { type: 'sync', running: st.running, frozen: st.frozen, ready: st.ready, now: Date.now() }).state;
  return apply({ type: 'open', now: Date.now() });
}

// a launch's watcher found Android paused (sdk/android.js): thawed, never started (stopped meanwhile: nothing); a promise
export function thawAndroid() {
  const st = refreshAndroidSys();
  if (!st.running || !st.frozen) return Promise.resolve(false);
  life = step(life, { type: 'sync', running: st.running, frozen: st.frozen, ready: st.ready, now: Date.now() }).state;
  if (life.phase !== 'frozen') return Promise.resolve(false);
  return apply({ type: 'open', now: Date.now() });
}

// (QA Round 15, SH-3) a share the person started keeps Android awake (androidsysmodel.js 'hold'): the share sheet while
// it is open, and the pick being sent. Returns release(); calling it again does nothing.
let holdSeq = 0;
export function holdAndroidAwake() {
  const key = `share${++holdSeq}`;
  life = step(life, { type: 'hold', key, now: Date.now() }).state;
  let held = true;
  return () => { if (!held) return; held = false; life = step(life, { type: 'hold-end', key }).state; };
}
// the person's share found Android paused (the sheet opened, or a pick is sent): thawed, as their own launch thaws it.
// Never for an AI agent's input (the sheet and lord.android.share are the person's only anyway), never a start.
export function wakeAndroidForShare() {
  if (agentInput()) return Promise.resolve(false);
  return thawAndroid().then((r) => r !== false, () => false);
}

// an app's launch is pending until its window maps (the windows event), it gives up, or LAUNCH_HOLD_MS: the lifecycle
// doesn't freeze Android under it (ws237 e2e: frozen 5 s after a thaw, the app's window not mapped yet)
export function noteAndroidLaunch(pkg) { life = step(life, { type: 'launch', pkg, now: Date.now() }).state; }
export function endAndroidLaunch(pkg) { life = step(life, { type: 'launch-end', pkg, now: Date.now() }).state; }

// Resolves when an app may be launched: 'ready' (running, not frozen, its launcher up), 'stopped' (it stopped, or never
// started) or 'timeout' (no launcher after LAUNCH_READY_MS); lord.android.state() read every half second meanwhile.
export function whenAndroidReady(everyMs = 500) {
  return new Promise((resolve) => {
    let w = launchWaitStart(Date.now());
    const look = () => {
      const r = launchWait(w, { ...refreshAndroidSys(), switching: !!gw }, Date.now());
      w = r.w;
      if (r.verdict === 'wait') setTimeout(look, everyMs);
      else resolve(r.verdict);
    };
    look();
  });
}

export function stopAndroid() {
  gpuEnd();
  // stopped by the person before the start was judged: not a start that never got an answer
  if (androidPrefs().gpuTry) setAndroidPrefs({ gpuTry: null });
  busy('stopping');
  const at = opened;
  return holdStop().then(() => (opened !== at ? null : admin.run('android-stop', ''))).then(() => { if (opened === at) life = initial(); busy(null); refreshAndroidSys(); },
    (e) => { busy(null, e); refreshAndroidSys(); throw e; });
}

// M7: the choice only; it applies at the next start (ro.lordos.microg is read at boot)
export function setAndroidMicrog(on) {
  return admin.run('android-microg', on ? 'on' : 'off').finally(refreshAndroidSys);
}

// stop, then start again (the microG choice is read at boot)
export async function restartAndroid() {
  if (refreshAndroidSys().running) await stopAndroid();
  await start();
}

// the person's "Game controllers" switch (Settings → Android, person-only): never an AI agent's input
export function setAndroidGamepads(on) {
  if (agentInput()) throw codeError(refuseAgentInput('person-only'));
  setAndroidPrefs({ gamepads: !!on });
  tellGamepads();
}
export function setAndroidGamepadSwap(id, on) {
  if (agentInput()) throw codeError(refuseAgentInput('person-only'));
  setAndroidPrefs({ gamepadSwap: gamepadSwapped(androidPrefs().gamepadSwap, id, on) });
  tellGamepads();
}

// the person's microphone switch (Settings → Android, handsDeny 'never'): never an AI agent's input at any Hands level,
// `full` included (Claude Security F1, 2026-12-21). The choice is root's (android-mic saves DROIDA_VAR/.<uid>.mic whether
// Android runs or not and applies it to a running one; android-start reads it itself), so nothing of it is saved here.
export function setAndroidMic(on) {
  if (agentInput()) return Promise.reject(codeError(refuseAgentInput('person-only')));
  return admin.run('android-mic', on ? 'on' : 'off').finally(refreshAndroidSys);
}

// the person's "Save in ~/Android" switch (Settings → Android, handsDeny 'never'): what apps save there is
// readable by every Android app allowed to see files, so never an AI agent's input. The choice is root's
// (android-volume saves it and android-start reads it itself), so no setting and no start argument turns it back on. For
// the next start; no file is moved or deleted by the switch.
export function setAndroidVolume(on) {
  if (agentInput()) return Promise.reject(codeError(refuseAgentInput('person-only')));
  return admin.run('android-volume', on ? 'on' : 'off').finally(refreshAndroidSys);
}

// Debugging with adb (docs/ANDROID-ADB.md): never an AI agent's, at any Hands level. Everything that can take a while or
// fail comes before the password is asked for. While it is on Android isn't paused or stopped for being idle (the tick).
export async function androidAdbReady(onStep = () => {}) {
  if (agentInput()) throw codeError(refuseAgentInput('person-only'));
  if (!lord.pkg.info('adb')?.installed) { onStep('install'); await admin.run('pkg-install', 'adb'); }
  onStep('start');
  await ensureAndroid();
  if (await whenAndroidReady() !== 'ready') throw codeError('android.notRunning');
}
export function setAndroidAdb(handle) {
  if (agentInput()) return Promise.reject(codeError(refuseAgentInput('person-only')));
  let id = 0;
  try { id = handle ? lord.android.adbOn(handle) : lord.android.adbOff(); } catch (e) { return Promise.reject(e); }
  return admin.sent(id, 'android-adb').finally(refreshAndroidSys);
}

// X28 (2026-12-21): a microphone choice an older version saved in settings.android.mic is handed to root once, at the
// desktop's start: android-mic on. settings.js migration 12 removed it from the settings and remembers it only for this
// session (takeAndroidMicCarry, taken here once), so nothing in the settings can turn the microphone on later; if the ask
// fails it stays off (fail closed). Never for an AI agent's input.
export function carryMicChoice(take = takeAndroidMicCarry) {
  if (agentInput() || !take()) return Promise.resolve(false);
  return admin.run('android-mic', 'on', null, { quiet: true }).then(() => true, () => false).finally(refreshAndroidSys);
}

const planOf = (o) => { try { return lord.pkg.plan(o) || {}; } catch (e) { return {}; } };
const freeOf = (path) => { try { return lord.fs.free(path).free; } catch (e) { return null; } };

export function androidSupported() {
  try { return androidArchOk(lord.system.info().arch); } catch (e) { return false; }
}
// what Settings → Android shows (androidsysmodel.js androidOffer): 'on', 'soon', 'needsPc' or 'off'
export const androidOfferNow = (st = androidSys.get()) => androidOffer({ supported: androidSupported(), offered: st.offered, on: st.installed && st.images });

// What turning Android on takes now (the switch's hint): { download, installed } in bytes from the package engine's plan
// of both packages, or null (already on, or the plan can't say)
export function androidTurnOnSize() {
  const st = androidSys.get();
  if (st.installed && st.images) return null;
  return androidSizeOf(planOf({ install: [ANDROID_PACKAGE, ANDROID_IMAGE_PACKAGE] }));
}

// The switch: the images, the package, the binder modules. onStep(key) names the step for the page.
export async function turnOnAndroid(onStep = () => {}, onLog) {
  // nothing is downloaded or installed on a computer the images aren't built for (Settings shows why)
  if (!androidSupported()) throw new Error(t('android.settings.needsPc'));
  // a system no source offers Android to (a release without it): nothing is downloaded (RC1-01: the images' 404, then
  // "no package named lordos-bridge-android")
  if (!refreshAndroidSys().offered) throw new Error(t('android.settings.soon'));
  busy('turningOn');
  try {
    // the launcher and the images, one package each (lordos-bridge-android depends on the image versions it runs), in
    // one plan of the package engine: checked against the signed repository, installed by dpkg
    const now = refreshAndroidSys();
    if (!now.installed || !now.images) {
      onStep('system');
      const names = [ANDROID_PACKAGE, ANDROID_IMAGE_PACKAGE];
      const room = androidRoom({ plan: planOf({ install: names }), free: freeOf('/var/lib') });
      if (!room.ok) throw codeError(`android.noSpace need=${room.needGb}`);
      await admin.run('pkg-install', names.join(' '), onLog);
    }
    onStep('binder');
    await admin.run('android-binder', '', onLog);
    busy(null);
  } catch (e) {
    busy(null, e);
    throw e;
  } finally { refreshAndroidSys(); }
}

const wait = (ms) => new Promise((res) => setTimeout(res, ms));
// pkg-remove, tried again while another package job holds dpkg (androidsysmodel.js REMOVE_PKG_TRIES); still busy after
// the last try: android.removePending (the data is gone, the packages stay; Remove Android completely again finishes it)
async function removePackages(names, pause = wait) {
  for (let i = 1; ; i++) {
    try { return await admin.run('pkg-remove', names.join(' ')); } catch (e) {
      if (!pkgBusyCode(e && e.code)) throw e;
      if (i >= REMOVE_PKG_TRIES) throw codeError('android.removePending');
    }
    await pause(REMOVE_PKG_WAIT_MS);
  }
}

// { wait }: how pkg-remove's retries wait (tests: android_offer_scene.mjs, without the real 3 s)
export async function removeAndroid(all, { wait: pause = wait } = {}) {
  gpuEnd();
  busy('removing');
  try {
    // "all": refused with android.pkgBusy, before anything is touched, while another package job holds dpkg's locks
    await admin.run('android-remove', all ? 'all' : 'data');
    // the images are the lordos-android-image package's files: android-remove leaves them, the package engine removes them
    if (all) {
      const names = androidRemoveNames((n) => planOf({ remove: n }).ok === true, ANDROID_PACKAGE);
      if (names.length) await removePackages(names, pause);
    }
    // the next Android starts without the camera, as without the microphone (root's choice, cleared by android-remove)
    try { lord.perms.set('android', 'camera', 'ask'); } catch (e) { /* no Android, no camera */ }
    life = initial();
    busy(null);
  } catch (e) { busy(null, e); throw e; } finally { refreshAndroidSys(); }
}

const androidWindows = () => windows.get().filter((w) => isAndroidWindowId(w.args?.appId || w.appId)).length;

let started = false;
export function startAndroidSys(registerItem) {
  if (started) return;
  started = true;
  const st = refreshAndroidSys();
  if (st.installed) carryMicChoice();
  life = step(life, { type: 'sync', running: st.running, frozen: st.frozen, ready: st.ready, now: Date.now() }).state;
  // a start on the card not judged yet when this context began (a theme switch): judged here
  if (st.running && st.render && (!st.ready || androidPrefs().gpuTry)) {
    const p = gpuPlan({ offer: st.gpu, imageId: st.imageId });
    if (p.render === st.render) gpuBegin(p, true).w = gpuWatchStart(Date.now(), p.render, st.refused);
  }
  let last = -1;
  windows.subscribe(() => {
    const n = androidWindows();
    if (n === last) return;
    last = n;
    apply({ type: 'windows', count: n, now: Date.now() });
  });
  // once every 5 s while Android runs (30 s while it doesn't, 60 s while it isn't installed): the grace before freezing,
  // the idle minutes, the menu bar's memory figure. One interval set here, at the desktop's start: its runs are the
  // shell's own (js_prelude.h keeps a timer's origin from when it was set), whatever ran just before them; a chain of
  // timeouts took the origin of each run that set the next (QA Round 7, R-1: the idle stop ran as a callback's and was
  // refused while an agent typed). A refused pause or stop is asked again at the next tick (lifeRefused).
  let nextAt = 0;
  const tick = () => {
    const now = Date.now();
    // the first run is the main loop's, after the theme's first render: Android's look may go SETTINGS_SETTLE_MS later
    if (settleUntil === Infinity) settleUntil = now + SETTINGS_SETTLE_MS;
    if (now < nextAt) return;
    const s = refreshAndroidSys();
    if (!s.installed) { nextAt = now + 60000 - 500; return; }
    if (s.running || life.phase !== 'stopped') {
      life = step(life, { type: 'sync', running: s.running, frozen: s.frozen, ready: s.ready, now }).state;
      const p = androidPrefs();
      apply({ type: 'tick', now, idleMinutes: p.idleMinutes, background: keepsAndroidRunning(p, s.microg) || s.adb, busy: !!s.androidBusy || volumeMoving(s.volume) !== null || jobsBusyNow() });
    }
    follow(s);
    gpuLate(s);
    nextAt = now + (s.running ? 5000 : 30000) - 500;
  };
  setInterval(tick, 5000);
  // a change of language, region, mode or accent goes to Android at once (the time zone is read every tick)
  const changed = () => follow(androidSys.get());
  locale.subscribe(changed);
  androidLook.subscribe(changed);
  if (typeof registerItem === 'function') registerItem();
}

export function androidInfo(pkg) {
  const r = nativeCall('info', String(pkg || ''));
  return !!(r && r.req);
}
