// androidsysmodel.js — the Android lifecycle's rules, pure (LordOS-bridge docs/PHASES.md "Android lifecycle", approved
// by the maintainer 2026-12-07; sdk/androidsys.js runs them; tests: server/tests/android_sys_model_test.mjs).
//
//   on demand   Android starts only when an Android app is opened (Dock, launcher, Search) or installed: 'start'
//   idle        when the last Android window closes it is frozen (memory kept, no CPU) after FREEZE_GRACE_MS, so a
//               window closed and opened again doesn't freeze it; reopening thaws it ('thaw')
//   stop        frozen for idleMinutes (default 10) → stopped, its memory freed
//   background  an app the person lets run in the background keeps Android running (never frozen or stopped by idle)
//   booting     never frozen before Android's launcher is up (lord.android.state().ready) and START_GRACE_MS more, so a
//               fresh start (the app's own window not mapped yet) isn't frozen half-way; a launcher never seen up
//               counts as up BOOT_LIMIT_MS (10 min) after the start, so Android is never kept running for ever; a launcher seen up
//               and then down is a new start
//   launching   an app being opened keeps Android awake until its window maps or the launch gives up ('launch-end'),
//               LAUNCH_HOLD_MS at most: a thawed Android whose app took more than FREEZE_GRACE_MS to show its window was
//               frozen again under it, and Android's `am start` hung in the frozen cgroup (ws237 e2e, twice). Each app's
//               launch is held on its own (launches: package → when): one app's launch ending never ends another's
//   sharing     (QA Round 15 SH-3) a share the person started (Files' "Share with an Android app" sheet open, its pick
//               being sent and SHARE_SETTLE_MS after it) keeps Android awake: started from Settings with no window it
//               froze itself 35 s after its launcher came up, and a pick made after that only said "Android is paused".
//               Each hold on its own ('hold' / 'hold-end', holds: key → when), HOLD_MAX_MS at most. A hold never starts
//               Android, nor wakes it by itself: the share thaws a paused Android (sdk/androidsys.js wakeAndroidForShare)
//   no window   a start that never maps a window (Settings' Start, a failed launch) idles like a closed window: the
//               idle clock starts at the first tick without a window
//   busy        never frozen or stopped while Android is busy (state().busy, e.g. "install", or an install job of the
//               Store's): an install must not be frozen half-way; and not for BUSY_SETTLE_MS after it ends either, so
//               Android finishes what the install or removal set off (its launcher entry written or taken away, a
//               system service it restarts after a crash) and a removal tried again finds it awake (ws235 e2e: frozen
//               3 s after a Store removal ended, while Android restarted its services)
//
// step(state, event) → { state, action }   action: null | 'start' | 'thaw' | 'freeze' | 'stop'
//   state  { phase: 'stopped' | 'running' | 'frozen', windows, idleSince }
//   state  … readySince: when the launcher was first seen up in this run (0: not yet)
//   events { type: 'sync', running, frozen, ready, now }   what lord.android.state() says now
//          { type: 'windows', count, now }           Android windows on screen
//          { type: 'open', now }                     an Android app is being opened (Android started or thawed)
//          { type: 'launch', pkg, now }              an app's launch is pending (also when Android was awake)
//          { type: 'launch-end', pkg, now }          that app's launch ended (its window mapped, it gave up)
//          { type: 'hold', key, now }                a share the person started holds Android awake (SH-3)
//          { type: 'hold-end', key }                 that hold ended
//          { type: 'busy', now }                     the Store's job started or runs (between two ticks: a short
//                                                          job's settle time counts from it too)
//          { type: 'tick', now, idleMinutes, background, busy }   background: some app may run in the background;
//                                                          busy: Android is installing something
//          { type: 'refused', action, idleSince }    the lifecycle's own freeze or stop was refused (Hands refused it
//                                                          while an AI agent's input was the last: QA Round 7, R-1):
//                                                          the phase and idle clock before it come back, so the next
//                                                          tick asks again instead of waiting the idle minutes anew
import { androidRenderOk } from './androidgpumodel.js';

export const FREEZE_GRACE_MS = 5000;
export const START_GRACE_MS = 30000;     // after the launcher is up, before Android may be frozen
export const BOOT_LIMIT_MS = 600000;  
export const BUSY_LIMIT_MS = 15 * 60000;   // busy for longer than this (a stuck install, a stale busy=): no longer keeps Android from idling     // a launcher never seen up (an older image): treated as up this long after the start
export const BUSY_SETTLE_MS = 60000;
// a pending launch keeps Android awake at most this long: the launcher's wait for Android's own launcher
// (LAUNCH_READY_MS) and its tries after it (LAUNCH_RETRY_MS each, LAUNCH_TRIES in all), with room to spare
export const LAUNCH_READY_MS = 180000;
export const LAUNCH_RETRY_MS = 15000;
export const LAUNCH_TRIES = 3;
export const LAUNCH_HOLD_MS = LAUNCH_READY_MS + LAUNCH_TRIES * LAUNCH_RETRY_MS + 30000;     // after the last (counted) busy tick, before Android may be frozen or stopped again
// a share's hold keeps Android awake at most this long (a sheet left open, a hold whose end was never told)
export const HOLD_MAX_MS = 10 * 60000;
// after a share was sent, its hold stays this long: the app's share screen maps a window in that time, which then keeps
// Android awake by itself
export const SHARE_SETTLE_MS = 30000;
export const IDLE_DEFAULT_MIN = 10;
export const IDLE_CHOICES = [5, 10, 15, 30, 60];

export const initial = () => ({ phase: 'stopped', windows: 0, idleSince: 0, readySince: 0, runningSince: 0, busySince: 0, busyAt: 0, launches: {} });
// a launch's key in launches (a launch without a package has one of its own)
const launchKey = (pkg) => `p:${typeof pkg === 'string' ? pkg : ''}`;
const launchesOf = (s) => (s.launches && typeof s.launches === 'object' ? s.launches : {});
const holdsOf = (s) => (s.holds && typeof s.holds === 'object' ? s.holds : {});
const holdKeyOk = (k) => typeof k === 'string' && /^[A-Za-z0-9:._-]{1,64}$/.test(k);

// the controllers whose A/B and X/Y the person swapped, by model ("057e:2009"; docs/ANDROID-CONTROLLERS.md): what
// lord.android.gamepads takes, at most 16
export function gamepadSwapList(v) {
  return Array.isArray(v) ? [...new Set(v.filter((x) => typeof x === 'string' && /^[0-9a-f]{4}:[0-9a-f]{4}$/.test(x)))].slice(-16) : [];
}
export function gamepadSwapped(list, id, on) {
  const l = gamepadSwapList(list).filter((x) => x !== id);
  return gamepadSwapList(on ? [...l, id] : l);
}

export function idleMinutesOf(v) {
  const n = Number(v);
  return IDLE_CHOICES.includes(n) ? n : IDLE_DEFAULT_MIN;
}

// an Android window: app id "waydroid.<package>", or Android's own "Waydroid" window
export function isAndroidWindowId(appId) {
  const s = String(appId || '');
  return s === 'Waydroid' || (s.startsWith('waydroid.') && s.length > 9);
}

// the package of a launcher entry's desktop id "waydroid.<package>" (Android's package grammar), or null
const PKG = /^[A-Za-z][A-Za-z0-9_]*(\.[A-Za-z0-9_]+)+$/;
export function androidPackageOfDesktop(desktopId) {
  const s = String(desktopId || '');
  if (!s.startsWith('waydroid.')) return null;
  const p = s.slice(9);
  return p.length <= 200 && PKG.test(p) ? p : null;
}

// Whether an Android app may notify (plan A, 2026-12-14): LordOSIconExport's "notifications:" and "push:" words, read
// by lord-droid-wm into the launcher entry (androidNotifications 'granted'|'denied', androidPush true|false). Only an
// app that says both "denied" and no push is known not to notify; an entry without the words (an older image) may.
// Used once the default flips to "stop unless it notifies" (a separate change, not yet confirmed).
export function mayNotify(app) {
  const a = app || {};
  return !(a.androidNotifications === 'denied' && a.androidPush === false);
}

// the background exception list, cleaned: grammar-checked packages, no repeats, at most 64
export function backgroundList(v) {
  const out = [];
  for (const p of Array.isArray(v) ? v : []) if (typeof p === 'string' && p.length <= 200 && PKG.test(p) && !out.includes(p) && out.length < 64) out.push(p);
  return out;
}

export function step(state, ev) {
  const s = { ...(state || initial()) };
  if (!ev) return { state: s, action: null };
  if (ev.type === 'sync') {
    s.phase = ev.running ? (ev.frozen ? 'frozen' : 'running') : 'stopped';
    const now = Number(ev.now) || 0;
    if (s.phase === 'stopped') { s.idleSince = 0; s.readySince = 0; s.runningSince = 0; }
    else {
      // a launcher seen up and now down: Android started again between two looks (a stop and start this side didn't
      // see): its boot is a new one
      if (!ev.ready && s.readySince) s.runningSince = now;
      if (!s.runningSince) s.runningSince = now;
      if (!ev.ready) s.readySince = 0;                            // (still) booting
      else if (!s.readySince) s.readySince = now;
    }
    return { state: s, action: null };
  }
  if (ev.type === 'launch') {
    s.launches = { ...launchesOf(s), [launchKey(ev.pkg)]: Number(ev.now) || 0 };
    s.idleSince = 0;
    return { state: s, action: null };
  }
  if (ev.type === 'launch-end') {
    // only that app's: another app's launch still pending keeps its hold
    const l = { ...launchesOf(s) };
    delete l[launchKey(ev.pkg)];
    s.launches = l;
    return { state: s, action: null };
  }
  if (ev.type === 'hold') {
    if (!holdKeyOk(ev.key)) return { state: s, action: null };
    s.holds = { ...holdsOf(s), [ev.key]: Number(ev.now) || 0 };
    s.idleSince = 0;
    return { state: s, action: null };
  }
  if (ev.type === 'hold-end') {
    const hs = { ...holdsOf(s) };
    delete hs[ev.key];
    s.holds = hs;
    return { state: s, action: null };
  }
  if (ev.type === 'open') {
    s.idleSince = 0;
    if (s.phase === 'stopped') { s.readySince = 0; s.runningSince = Number(ev.now) || 0; }
    if (s.phase === 'stopped') { s.phase = 'running'; return { state: s, action: 'start' }; }
    if (s.phase === 'frozen') { s.phase = 'running'; return { state: s, action: 'thaw' }; }
    return { state: s, action: null };
  }
  if (ev.type === 'windows') {
    const n = Math.max(0, Number(ev.count) || 0);
    if (n > 0) {
      // a window mapping doesn't end a launch: its watcher does once the app's own window stayed SHOWN_MIN_MS (an app
      // that closes as it opens showed one for 30 ms, QA ws248), or gives up (launch-end)
      s.idleSince = 0;
      s.windows = n;
      if (s.phase === 'frozen') { s.phase = 'running'; return { state: s, action: 'thaw' }; }   // a window came back (Android woke it)
      return { state: s, action: null };
    }
    if (s.windows > 0 || !s.idleSince) s.idleSince = Number(ev.now) || 0;
    s.windows = 0;
    return { state: s, action: null };
  }
  if (ev.type === 'refused') {
    // only over the state that action left (nothing else happened since): a stop or a freeze that didn't happen
    // the idle clock only if nothing restarted it since (a launch or a window zeroes it: a fresh idle period then)
    const idle = () => { if (!s.idleSince && !s.windows && !Object.keys(s.launches || {}).length) s.idleSince = Number(ev.idleSince) || 0; };
    if (ev.action === 'stop' && s.phase === 'stopped') { s.phase = 'frozen'; idle(); }
    else if (ev.action === 'freeze' && s.phase === 'frozen') { s.phase = 'running'; idle(); }
    return { state: s, action: null };
  }
  if (ev.type === 'busy') {
    // the same limit as a busy tick: busy for BUSY_LIMIT_MS in a row no longer renews the settle time
    const now = Number(ev.now) || 0;
    if (!s.busySince) s.busySince = now;
    if (now - s.busySince < BUSY_LIMIT_MS) s.busyAt = Math.max(Number(s.busyAt) || 0, now);
    return { state: s, action: null };
  }
  if (ev.type === 'tick') {
    const now = Number(ev.now) || 0;
    // busy (an install): kept from idling, but only for BUSY_LIMIT_MS in a row
    if (!ev.busy) s.busySince = 0;
    else if (!s.busySince) s.busySince = now;
    const busy = !!ev.busy && now - s.busySince < BUSY_LIMIT_MS;
    // and until BUSY_SETTLE_MS after it was last counted busy (a stale busy past the limit doesn't renew it)
    if (busy) s.busyAt = now;
    const settling = !!s.busyAt && now - s.busyAt < BUSY_SETTLE_MS;
    // an app being opened (its window not mapped yet), for LAUNCH_HOLD_MS at most
    // any app's: each launch younger than LAUNCH_HOLD_MS holds; older ones are dropped
    const l = {};
    for (const [k, at] of Object.entries(launchesOf(s))) if (now - (Number(at) || 0) < LAUNCH_HOLD_MS) l[k] = at;
    s.launches = l;
    const launching = Object.keys(l).length > 0;
    // a share the person started (SH-3): each hold younger than HOLD_MAX_MS holds; older ones are dropped
    const hs = {};
    for (const [k, at] of Object.entries(holdsOf(s))) if (now - (Number(at) || 0) < HOLD_MAX_MS) hs[k] = at;
    if (Object.keys(holdsOf(s)).length) s.holds = hs;
    const holding = Object.keys(hs).length > 0;
    if (holding) s.idleSince = 0;          // the idle grace counts from the hold's end
    if (s.windows > 0 || ev.background || busy || settling || launching || holding || s.phase === 'stopped') return { state: s, action: null };
    if (!s.idleSince) { s.idleSince = now; return { state: s, action: null }; }   // running with no window: the clock starts
    if (s.phase === 'running') {
      // not before the launcher is up and START_GRACE_MS more (or BOOT_LIMIT_MS after the start, if it never shows up);
      // the idle grace counts from then at the earliest
      const upAt = s.readySince ? s.readySince + START_GRACE_MS : s.runningSince ? s.runningSince + BOOT_LIMIT_MS : 0;
      if (!upAt || now < upAt) return { state: s, action: null };
      if (now - Math.max(s.idleSince, upAt - FREEZE_GRACE_MS) >= FREEZE_GRACE_MS) { s.phase = 'frozen'; return { state: s, action: 'freeze' }; }
    }
    if (s.phase === 'frozen' && now - s.idleSince >= idleMinutesOf(ev.idleMinutes) * 60000) {
      s.phase = 'stopped';
      s.idleSince = 0;
      return { state: s, action: 'stop' };
    }
  }
  return { state: s, action: null };
}

// ---- opening an app while Android starts (sdk/android.js launchAndroidEntry) ----
// Its entry runs only once Android runs, not frozen, with its launcher up (lord.android.state().ready): lord-droid-wm
// exits at once ("Android is not running (or paused)") when it runs earlier, and nothing tried again (ws237 e2e: the
// launch ran when android-start answered, 23 s before Android's launcher was up; the loading window ended in "couldn't
// start"). The wait ends:
//   'ready'    Android can take the launch
//   'stopped'  it was seen running and then not for LAUNCH_GONE_MS (the person stopped it), or never seen running
//              LAUNCH_START_MS after the wait began: the launch gives up at once
//   'timeout'  LAUNCH_READY_MS passed without a launcher (an older image that never says so): tried anyway
//   'wait'     look again
export const LAUNCH_GONE_MS = 3000;
export const LAUNCH_START_MS = 60000;
export const launchWaitStart = (now) => ({ since: Number(now) || 0, seen: false, goneAt: 0 });
export function launchWait(w, st, now, limitMs = LAUNCH_READY_MS) {
  const s = { ...(w || launchWaitStart(now)) };
  const t = Number(now) || 0;
  const a = st || {};
  if (a.running && !a.frozen && a.ready) return { w: s, verdict: 'ready' };
  // its files are being moved to ~/Android before it starts: as long as that takes
  if (a.running && volumeMoving(a.volume) !== null) { s.seen = true; s.goneAt = 0; s.since = t; return { w: s, verdict: 'wait' }; }
  // the start with the graphics card is being judged, or made again without it (androidsys.js): stopped now, not for good
  if (a.running || a.switching) { s.seen = true; s.goneAt = 0; }
  else if (s.seen) {
    if (!s.goneAt) s.goneAt = t;
    else if (t - s.goneAt >= LAUNCH_GONE_MS) return { w: s, verdict: 'stopped' };
  } else if (t - s.since >= LAUNCH_START_MS) return { w: s, verdict: 'stopped' };
  if (t - s.since >= limitMs) return { w: s, verdict: 'timeout' };
  return { w: s, verdict: 'wait' };
}
// ---- whether a launched app really opened (QA ws248, C-1) ----
// An app's window counts as shown once it has been on screen SHOWN_MIN_MS: VLC's first window lived 30 ms and closed
// with the app, which ended the launch as opened and let Android pause.
export const SHOWN_MIN_MS = 1000;
// after the window first showed, lord-droid-wm's launch_failed (the process gone within 3 s of it) is still looked for
export const LAUNCH_FAIL_WATCH_MS = 6000;
// An app's window as watched: { since: when it showed (0: not on screen), seen: on screen SHOWN_MIN_MS once }.
// present: it is on screen now. A window that goes away before SHOWN_MIN_MS was never seen.
export function windowSeen(w, present, now) {
  const s = w && typeof w === 'object' ? w : { since: 0, seen: false };
  if (s.seen) return s;
  const t = Number(now) || 0;
  if (!present) return { since: 0, seen: !!s.since && t - s.since >= SHOWN_MIN_MS };
  const since = s.since || t;
  return { since, seen: t - since >= SHOWN_MIN_MS };
}
// lord.android.state()'s launchFailed, checked: { pkg, at } with a package name (droidicon_pkg_ok's grammar: every part
// starts with a letter) and a positive whole number, else null
export function launchFailedOf(v) {
  if (!v || typeof v !== 'object') return null;
  const pkg = typeof v.pkg === 'string' ? v.pkg : '';
  const at = typeof v.at === 'number' ? v.at : NaN;
  if (!/^[A-Za-z][A-Za-z0-9_]*(\.[A-Za-z][A-Za-z0-9_]*)+$/.test(pkg) || pkg.length > 200 || !Number.isSafeInteger(at) || at <= 0) return null;
  return { pkg, at };
}
// lord.android.state()'s version (js_droidsys.c, droida_image_version: what lord-droid recorded from the installed
// system image at its last start), checked: { android, build } with Android's version of digits and dots and LordOS's
// own image build number (digits with at most one lowercase letter after them, 8 characters at most: '26', '25b'; ''
// for an image built before it), else null. The image is ours: it is named LordOS, never after its base.
const VERSION_RE = /^[0-9]+(\.[0-9]+)*$/;
const BUILD_RE = /^[0-9]+[a-z]?$/;
export function androidVersionOf(v) {
  if (!v || typeof v !== 'object') return null;
  const str = (x) => (typeof x === 'string' ? x : '');
  const android = str(v.android), build = str(v.build);
  if (!VERSION_RE.test(android) || android.length > 12) return null;
  return { android, build: BUILD_RE.test(build) && build.length <= 8 ? build : '' };
}
export const sameAndroidVersion = (a, b) => (!a && !b) || (!!a && !!b && a.android === b.android && a.build === b.build);
// Settings → Android's "Version" row: the catalog key and its variables for t(), e.g. "Android 17 · LordOS (build 26)",
// or "Android 17 · LordOS" without a build number; null when the version isn't known (the row says "—")
export function androidVersionLabel(v) {
  const o = androidVersionOf(v);
  if (!o) return null;
  return o.build ? { key: 'android.version.lordosBuild', vars: o } : { key: 'android.version.lordos', vars: { android: o.android } };
}
// whether it is about this package's launch made at launchedAt (ms) or later: its time (whole seconds) is not before it
export function launchFailedFor(lf, pkg, launchedAt) {
  const v = launchFailedOf(lf);
  return !!v && !!pkg && v.pkg === pkg && v.at >= Math.floor((Number(launchedAt) || 0) / 1000);
}

// What the watcher of a launch does next:
//   'failed'   lord-droid-wm says the app closed as it opened (launch_failed for this launch): no more tries, the
//              loading window says the app didn't open, with Try Again
//   'done'     its window has been on screen SHOWN_MIN_MS
//   'soon'     its window is on screen but younger than that: looked at again shortly, no try counted
//   'give-up'  Android stopped, or LAUNCH_TRIES launches made
//   'wake'     Android paused meanwhile: woken (only a pause is undone, never a stop), then the entry runs again; it
//              counts as a try, so a pause that keeps coming back ends in 'give-up' (a pause is no reason to give up
//              at once)
//   'again'    the entry runs again (the launch came too early, or was lost in a restart of Android's framework)
//   'wait'     Android still starting its launcher: the try is counted without a launch
// tries: the launches made so far (1 after the first)
export function relaunchStep({ shown, young, failed, tries, st }) {
  if (failed) return 'failed';
  if (shown) return 'done';
  if (young) return 'soon';
  const a = st || {};
  if (!a.running || (Number(tries) || 0) >= LAUNCH_TRIES) return 'give-up';
  if (a.frozen) return 'wake';
  return a.ready ? 'again' : 'wait';
}

// The menu bar's item: shown while Android runs or is paused; its first line
// more: { windows, playing, quietMs, starting } — how many Android windows are open; whether a stream of Android's plays
// in LordOS's own sound state (androidPlaying over sdk/sound.js soundState().inputs); for how long Android has run with
// no window; whether an Android app's loading window is up. Android running, not paused, with no window open for
// NO_WINDOW_NOTICE_MS: the person has nothing on screen to stop it from, so the item says so and asks to be seen
// (`attention`): "Android is playing sound" when its stream plays (the sound relay's client is "Android"; nothing is
// asked of Android), else "Android is running with no window open" (QA 2026-12-13 O-1: VLC went on playing after its
// window closed). Not while it starts, stops, installs or an app is on its way, and not in the time Android takes to
// pause by itself after its last window closes (FREEZE_GRACE_MS, a young run's 30 s, a tick): the notice is for an
// Android that stays up.
export const ANDROID_SOUND_APP = 'Android';
export const NO_WINDOW_NOTICE_MS = 45000;
export const androidPlaying = (inputs) => Array.isArray(inputs) && inputs.some((i) => !!i && i.app === ANDROID_SOUND_APP && i.corked !== true && i.mute !== true);
export function itemState(st, more) {
  if (!st || !st.running) return { shown: false };
  const memoryMiB = Math.max(0, Number(st.memoryMiB) || 0);
  if (st.frozen) return { shown: true, key: 'android.status.paused', memoryMiB };
  const quiet = !!more && Number(more.windows) === 0 && !more.starting && st.ready === true && !st.busy && !st.androidBusy
    && Number(more.quietMs) >= NO_WINDOW_NOTICE_MS;
  if (quiet) return { shown: true, key: more.playing === true ? 'android.status.playing' : 'android.status.noWindow', memoryMiB, attention: true };
  return { shown: true, key: 'android.status.running', memoryMiB };
}

// ---- whether ~/Android is shared with Android (lord.android.state().shared, lord-droid's state file) ----
export const SHARED_OFF = ['limit', 'refused', 'mapfail', 'firstboot', 'lost'];
// The reason word of a shared value ("off limit" → "limit"), '' for "on", none, or anything else
export function sharedOffWhy(v) {
  const m = /^off (limit|refused|mapfail|firstboot|lost)$/.exec(typeof v === 'string' ? v : '');
  return m ? m[1] : '';
}
// The notice to show when the state moves from prev to cur: once per Android run (a new reason, or after "on" or a
// stop), never for "on" or when nothing changed. "on readonly": shared, but Android apps can't write there (the
// person's group is shared with other accounts). "off firstboot": Android's first start has no bind by design (the
// next start shares it): its own title and a calm text, not a sticky warning (QA 2026-12-13, B4: the notice blamed the
// disk). "off lost": the bind went away while Android runs (it restarted its system services, B3).
// { key, title?, calm? } or null.
export function sharedNotice(prev, cur) {
  if (cur === 'on readonly') return prev === cur ? null : { key: 'android.shared.readonly', title: 'android.shared.readonlyTitle' };
  const why = sharedOffWhy(cur);
  if (!why || sharedOffWhy(prev) === why) return null;
  if (why === 'firstboot') return { key: 'android.shared.off.firstboot', title: 'android.shared.firstbootTitle', calm: true };
  return { key: `android.shared.off.${why}` };
}

// ---- the folders Android apps save in are ~/Android's (lord.android.state().volume, lord-droid's state file) ----
// 'on'; 'moving 0'…'moving 99' (what Android had in its own folders goes to ~/Android before it starts, in per cent);
// 'off <why>': Android's own folders, as before, and why; '' for anything else (stopped, an older lord-droid).
// choice: the person's switch. firstboot: Android's first start. mapfail: that disk (an encrypted or network home).
// group: the person's group is shared with other accounts. space, move: the move didn't finish. limit, refused: as the
// ~/Android bind's. lost, gone: it went away while Android runs (its services restarted; the folder was deleted).
export const VOLUME_OFF = ['choice', 'firstboot', 'mapfail', 'space', 'move', 'limit', 'refused', 'lost', 'gone'];
export const volumeOffWhy = (v) => { const m = /^off ([a-z]+)$/.exec(typeof v === 'string' ? v : ''); return m && VOLUME_OFF.includes(m[1]) ? m[1] : ''; };
export const volumeMoving = (v) => { const m = /^moving (\d|[1-9]\d)$/.exec(typeof v === 'string' ? v : ''); return m ? Number(m[1]) : null; };
export const androidVolumeOf = (v) => (v === 'on' || volumeOffWhy(v) || volumeMoving(v) !== null ? v : '');
// The notice when it goes from prev to cur, once per reason. None when the whole ~/Android isn't shared (sharedNotice
// tells that one: a bind lost or refused takes both), nor for what is so by design (the switch, the first start).
export function volumeNotice(prev, cur, shared) {
  const why = volumeOffWhy(cur);
  if (!why || volumeOffWhy(prev) === why || why === 'choice' || why === 'firstboot' || sharedOffWhy(shared)) return null;
  return { key: `android.volume.off.${why}`, title: 'android.volume.title' };
}
// What Settings says under the switch: { moving: % } | { key } | null. on: the person's switch; off says where what is
// already in ~/Android is, and where new files go
export function volumeNote({ st, on } = {}) {
  const a = st || {}, moving = a.running ? volumeMoving(a.volume) : null, why = a.running ? volumeOffWhy(a.volume) : '';
  if (moving !== null) return { moving };
  if (on === false) return { key: 'android.volume.stays' };
  return on && why && why !== 'choice' ? { key: `android.volume.off.${why}` } : null;
}
// The switch says something else than the Android that runs: it applies at the next start
export function volumeRestartNeeded({ st, on } = {}) {
  const a = st || {}, why = volumeOffWhy(a.volume);
  if (!a.running || !a.volume || volumeMoving(a.volume) !== null) return false;
  return on ? why === 'choice' : a.volume === 'on';
}

// ---- whether Android has a network (lord.android.state().net, lord-droid's state file) ----
// 'on', 'starting', 'off' (its network process ended: none until Android's next start), '' for anything else (stopped, or
// an older lord-droid). Android's own piece only: a computer that is offline or the firewall leave it 'on'.
export const androidNetOf = (v) => (v === 'on' || v === 'starting' || v === 'off' ? v : '');
// The computer has a way out: a default route in lord.net.routes(). Unknown (no list) counts as yes.
export const computerOnline = (routes) => !Array.isArray(routes) || routes.some((r) => !!r && r.dst === 'default');
// "Android has no network", once per Android run. st: the state just read; told: what the last call gave (null: the first
// look of this desktop). Said only once Android is up and awake, the computer is online and the firewall doesn't block
// Android; until then it waits. A desktop that finds it already off (a theme switch) doesn't say it again.
// → { told, say }
export function netNotice({ told, st, online, blocked } = {}) {
  const a = st || {}, off = !!a.running && androidNetOf(a.net) === 'off';
  if (!a.running) return { told: false, say: false };
  if (told === null) return { told: off, say: false };
  if (told || !off || !a.ready || a.frozen || online === false || blocked) return { told: !!told, say: false };
  return { told: true, say: true };
}
// Settings → Android's "Network" row while it runs: 'on' | 'starting' | 'off' | 'blocked' (the firewall) | 'offline' (the
// computer), or '' (no row: stopped, or an older lord-droid)
export function netRow({ st, online, blocked } = {}) {
  const net = st && st.running ? androidNetOf(st.net) : '';
  return !net ? '' : blocked ? 'blocked' : online === false ? 'offline' : net;
}

// ---- an AI agent's launch (Hands' open_app, open_path, a click on a launcher entry) ----
// Starting or thawing Android is an administrator action, refused to an agent's input (hands.c hands_admin_allowed): a
// launch that needs one would only leave the loading window ending in "couldn't start". So an agent's launch runs only
// while Android can take it at once: running, not paused, and no pause ordered that the state doesn't show yet (the
// lifecycle's own android-freeze, still on its way to the root side). The look and the launch are one turn of the
// shell, and the launch itself holds the lifecycle's pause (noteAndroidLaunch), so nothing pauses it in between (the
// review's race of 2026-12-13). The person's own launch always goes on (Android starts or wakes for them).
// stopping: the person's Stop or Restart is on its way (the state still says running).
export function launchGate({ agent, st, freezing, stopping } = {}) {
  if (!agent) return 'go';
  const a = st || {};
  return a.running && !a.frozen && !freezing && !stopping ? 'go' : 'android-off';
}
// a pause ordered at `since` (ms; 0 none) still counts at `now`: until the order is answered, and no longer than
// FREEZE_ORDER_MS (an answer that never came must not keep an agent's launches refused for the whole session)
export const FREEZE_ORDER_MS = 20000;
// (a clock set back meanwhile counts as ordered: closed, not open)
export const freezeOrdered = (since, now) => Number(since) > 0 && Number(now) - Number(since) < FREEZE_ORDER_MS;

// android-start's argument when the first try was refused as an invalid argument: the same without the language and
// the time zone, once. A root helper older than this bundle (the session's lord-server started before an update, a
// bundle loaded after it) knows only "" and "mic=on" and would refuse every start until the next login; Android then
// starts in the language it had (lord.android.applySettings sets them once it is up). null: no
// second try (another error, or nothing to leave out).
export function startRetryArg(arg, err) {
  const code = err && typeof err === 'object' ? String(err.code || err.message || '') : String(err || '');
  if (code !== 'admin.invalidArgument') return null;
  const words = String(arg || '').split(' ').filter(Boolean);
  const kept = words.filter((w) => !w.startsWith('locale=') && !w.startsWith('tz='));
  return kept.length === words.length ? null : kept.join(' ');
}

// ---- android-start's argument (droid_admin.c droida_start_parse) ----
// The language and time zone Android follows (set: what
// androidSettingsOf gave) as "locale=<tag>" and "tz=<Area/City>", so Android's very first boot comes up in them (QA
// 2026-12-13, B12: the first session was in English until Android was started again). Only values the root side's
// grammar takes (androidSettingsOf left the others out); the root side checks them again and passes them only to a
// lord-droid that knows the options. The microphone is never in it (2026-12-21, Claude Security F1): root reads the
// person's saved choice (android-mic) itself and refuses "mic=on". gpu: the render node Android draws on ("renderD129",
// androidgpumodel.js gpuPlan), as "gpu=renderD129"; none: the processor. Nor is whether apps save in ~/Android
// (android-volume): root reads that choice itself too.
export function startArgOf({ set, gpu } = {}) {
  const words = [];
  if (androidRenderOk(gpu)) words.push(`gpu=${gpu}`);
  const s = set && typeof set === 'object' ? set : {};
  if (typeof s.locale === 'string' && s.locale && androidLocaleTagOk(s.locale)) words.push(`locale=${s.locale}`);
  if (typeof s.tz === 'string' && TZ_RE.test(s.tz) && s.tz.length <= 64) words.push(`tz=${s.tz}`);
  return words.join(' ');
}

// ---- which computers can turn Android on ----
// LordOS's Android images and lordos-bridge-android are built for x86-64 only for now (LordOS-bridge
// docs/ANDROID-IMAGE.md: lordos_android_x86_64); an arm64 computer (a Raspberry Pi) gets the switch off with a note.
// arch: lord.system.info().arch (uname's machine). An unknown arch is not supported.
export const ANDROID_ARCHES = ['x86_64'];
export const androidArchOk = (arch) => ANDROID_ARCHES.includes(String(arch || ''));

// ---- what Settings → Android offers (QA RC1-01, 2026-12-21) ----
// supported: androidArchOk; offered: lordos-bridge-android is installed or a configured source carries it (androidSys.offered,
// lord.android.store.available()); on: installed and its images there. An Android already on keeps its page; a release
// without Android ('soon': no switch, the "in development" note) never offers a switch that could only fail; arm64 says why.
export function androidOffer({ supported, offered, on } = {}) {
  if (on === true) return 'on';
  if (supported !== true) return 'needsPc';
  return offered === true ? 'off' : 'soon';
}

// ---- the image is a package (0.8.10.3; docs/ANDROID-IMAGE-PACKAGE.md) ----
// lordos-android-image carries /var/lib/lordos/android/images/{system,vendor}.img; lordos-bridge-android depends on the
// versions its lord-droid runs. Turning Android on installs both through the package engine (pkg-install).
export const ANDROID_IMAGE_PACKAGE = 'lordos-android-image';
export const ANDROID_FREE_KEEP = 1024 ** 3;          // left free after the install, as the old download kept
// Whether the install fits: plan is lord.pkg.plan({ install }) ({ ok, download, installedDelta } in bytes), free the
// bytes free where the images go (lord.fs.free('/var/lib').free). Unknown numbers never block: the engine and dpkg
// still fail on a full disk. needGb: what must be free, in GB rounded up (android.noSpace's {need}).
export function androidRoom({ plan, free } = {}) {
  const num = (v) => (typeof v === 'number' && Number.isFinite(v) && v >= 0 ? v : null);
  if (!plan || plan.ok !== true) return { ok: true, needGb: 0 };
  const dl = num(plan.download), add = num(plan.installedDelta), fr = num(free);
  if (dl === null || fr === null) return { ok: true, needGb: 0 };
  const need = dl + (add === null ? 0 : add) + ANDROID_FREE_KEEP;
  return { ok: fr >= need, needGb: Math.ceil(need / 1024 ** 3) };
}
// What the switch's hint says turning Android on takes (0.8.10.3: it said "about 2 GB"; the image package is ~0.6 GB to
// download and ~2.6 GB once installed): the package engine's plan of both packages → { download, installed } in bytes,
// or null when the plan isn't ok or either number is unknown or zero (the hint then says it without numbers).
export function androidSizeOf(plan) {
  const pos = (v) => typeof v === 'number' && Number.isFinite(v) && v > 0;
  if (!plan || plan.ok !== true || !pos(plan.download) || !pos(plan.installedDelta)) return null;
  return { download: plan.download, installed: plan.installedDelta };
}
// What "Remove Android completely" hands to pkg-remove: the bridge and the image, those of them installed. canRemove(names)
// says whether the engine can plan removing exactly those (lord.pkg.plan({ remove }).ok). [] when neither is installed.
export function androidRemoveNames(canRemove, bridge = 'lordos-bridge-android') {
  const ok = (names) => { try { return canRemove(names) === true; } catch (e) { return false; } };
  const both = [bridge, ANDROID_IMAGE_PACKAGE];
  if (ok(both)) return both;
  return both.filter((n) => ok([n]));
}

// "Remove Android completely" (0.8.10.3 VM test): android-remove all refuses while another package job holds dpkg's
// locks (android.pkgBusy, nothing touched); between it and pkg-remove another job may still start, so pkg-remove's
// "busy" answer is tried again REMOVE_PKG_TRIES times, REMOVE_PKG_WAIT_MS apart, before Settings says the removal must
// be finished (android.removePending: pressing Remove Android completely again does it).
export const REMOVE_PKG_TRIES = 5;
export const REMOVE_PKG_WAIT_MS = 3000;
export const pkgBusyCode = (code) => code === 'pkg.dpkgBusy' || code === 'pkg.busy';

// Whether the launcher lists lord-droid-wm's Android entries (~/.local/share/applications/waydroid.*.desktop, which a
// removal can't delete: that folder is protected). They belong to the person's Android: hidden while it isn't installed,
// has no images, or has no data (removed, and not started since: 0.8.10.3 VM test, a stale "Android settings" in
// Settings right after turning Android on again). Before lord.android.state() was first read (known false), shown.
export function androidEntriesShown(st) {
  if (!st || st.known !== true) return true;
  return st.installed === true && st.images === true && st.data === true;
}

// ---- what Android follows of LordOS (decision B, 2026-12-08) ----
// The locale tag Android gets from LordOS's language and formats region: 'es' + 'es_AR' → 'es-AR', 'zh-Hant' + 'zh_TW'
// → 'zh-Hant-TW', a region of another language is left out ('en' + 'es_AR' → 'en'). '' when the language isn't one
// Android's grammar takes (the root side checks it again).
// A language of one country ('es-ES', #405) is already a whole tag: it wins over the formats region.
const LANG_RE = /^([a-z]{2,3})(-[A-Z][a-z]{3})?$/;
export function androidLocaleTag(lang, region) {
  if (/^[a-z]{2,3}-(?:[A-Z]{2}|[0-9]{3})$/.test(String(lang || ''))) return String(lang);
  const m = LANG_RE.exec(String(lang || ''));
  if (!m) return '';
  const r = /^([a-z]{2,3})_([A-Z]{2}|[0-9]{3})$/.exec(String(region || ''));
  return r && r[1] === m[1] ? `${m[0]}-${r[2]}` : m[0];
}
// a whole tag of the shapes the root side takes: ll, lll, ll-Scri, ll-RR, ll-419, ll-Scri-RR
const androidLocaleTagOk = (tag) => /^[a-z]{2,3}(-[A-Z][a-z]{3})?(-([A-Z]{2}|[0-9]{3}))?$/.test(String(tag || '')) && String(tag).length < 16;
const TZ_RE = /^[A-Za-z0-9][A-Za-z0-9_+-]{0,29}(\/[A-Za-z0-9][A-Za-z0-9_+-]{0,29}){0,2}$/;
// What lord.android.applySettings gets: only values the root side's grammar takes; others are left out.
export function androidSettingsOf({ lang, region, zone, dark, accent }) {
  const out = {};
  const tag = androidLocaleTag(lang, region);
  if (tag) out.locale = tag;
  if (TZ_RE.test(String(zone || '')) && String(zone).length <= 64) out.tz = String(zone);
  if (typeof dark === 'boolean') out.dark = dark;
  if (/^[0-9a-f]{6}$/.test(String(accent || ''))) out.accent = accent;
  return out;
}

// Whether lord.android.applySettings may go now (QA Round 14 N-9R). A change of mode or accent makes Android relaunch
// every activity, and each relaunched app draws again at once. A theme switch is when the mode follows the new theme,
// and it is also when lord-server answers no Wayland client for several seconds (the new theme's code loads, then its
// first render: 12 to 15 s on the QA VM). Sent just before that, the relaunched apps filled Android's connection to
// lord-server (its 208 KiB socket was full 6 s into the load), Android's composer got EAGAIN on its next request, took
// the connection for lost and reconnected, and every Android window came back as a new one (new ids, the focus on one
// of them, once another size). So the context being discarded sends nothing once its switch is under way (held), and a
// new context waits until SETTINGS_SETTLE_MS after the first run of its 5 s tick (settleUntil, Infinity before it): that
// run comes from the main loop, after the theme's first render, so its second run sends the look of the theme that now
// runs, to a compositor that answers. Pure: { held, now, settleUntil } → true when it may go.
export const SETTINGS_SETTLE_MS = 4500;
export function settingsPushAllowed({ held, now, settleUntil } = {}) {
  if (held) return false;
  return !(typeof settleUntil === 'number' && !Number.isNaN(settleUntil) && Number.isFinite(now) && now < settleUntil);
}

// The Android source's store (sdk/androidstore.js): Android counts as busy while a Store install or removal runs, or
// microG's job (busy: true; its downloads take minutes with no Android window open, QA ws239 M-1)
export function storeJobsRunning(st) {
  const s = st && typeof st === 'object' ? st : {};
  const jobs = s.jobs && typeof s.jobs === 'object' && !Array.isArray(s.jobs) ? s.jobs : {};
  return Object.keys(jobs).length > 0 || s.busy === true;
}
