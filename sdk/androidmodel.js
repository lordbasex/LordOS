// androidmodel.js — the plain rules of Android apps on LordOS (LordOS-bridge docs/ANDROID.md §3.1, §3.2 and §4; the
// mockups approved by the maintainer on 2026-12-07). No `lord`, no React: node tests in server/tests/android_model_test.mjs.
//
// How Android apps reach the desktop today, with no new native call: LordOS-bridge's lord-droid-wm writes one
// `waydroid.<package>.desktop` per app into ~/.local/share/applications (Categories=X-LordOS-Android, an Icon= path to
// a PNG it checked) plus `lordos-android.desktop` (the whole Android UI). lord.apps.linux lists them like any Linux app;
// Android's composer maps one Wayland window per app with the app id `waydroid.<package>` and the app's label as its
// title. These rules turn that into LordOS's own surfaces:
//   - which launcher entries and windows are Android apps (androidOfEntry, androidPackageOfAppId),
//   - the launcher's "Android apps" section (launcherSections),
//   - the icon's geometry: LordOS's squircle and the green "A" badge in the bottom end corner (iconGeometry),
//   - a window's name, never "Waydroid" (androidWindowLabel),
//   - the loading window shown while Android starts (needsLoading, loadingStep, progressAt),
//   - the Store's "Android apps" cards (packageOk, parseAnswer, compatOf, actionOf, dedupe, storeCards; ported from
//     LordOS-bridge store/js/androidstoremodel.js, whose answers have the same shapes).
import { LAUNCH_READY_MS, LAUNCH_TRIES, LAUNCH_RETRY_MS, SHOWN_MIN_MS } from './androidsysmodel.js';
import { pickWindow } from './desktopmodel.js';
// an app's window counts as shown after this long on screen (the loading window waits for it; androidsysmodel.js)
export { SHOWN_MIN_MS };

// ---- identity ----

// Android's package-name grammar (lord-droid-wm and the bridge's store check it again; this keeps junk out of the UI)
const PKG_RE = /^[A-Za-z][A-Za-z0-9_]*(\.[A-Za-z][A-Za-z0-9_]*)+$/;
// at most 200 bytes, as lord-server's droidicon_pkg_ok and lord-droid-wm's DW_PKG_MAX (a longer one would ask for an
// icon lord-server never answers)
export const PKG_MAX = 200;
export const packageOk = (s) => typeof s === 'string' && s.length <= PKG_MAX && PKG_RE.test(s);

export const ANDROID_CATEGORY = 'X-LordOS-Android';
export const ANDROID_PREFIX = 'waydroid.';
// the entry lord-droid-wm writes for the whole Android UI (its window's app id is "Waydroid")
export const ANDROID_MAIN_ENTRY = 'lordos-android';
// Android's own on-screen keyboard maps as a window of its own; it is never an app
const NOT_APPS = new Set(['InputMethod']);

// The package of a Wayland app id "waydroid.<package>", or null.
export function androidPackageOfAppId(appId) {
  const s = String(appId || '');
  if (!s.startsWith(ANDROID_PREFIX)) return null;
  const pkg = s.slice(ANDROID_PREFIX.length);
  return packageOk(pkg) && !NOT_APPS.has(pkg) ? pkg : null;
}

// Any window of Android's composer: an app's, the keyboard's or the whole UI's ("Waydroid").
export function isAndroidAppId(appId) {
  const s = String(appId || '');
  return s.toLowerCase() === 'waydroid' || (s.startsWith(ANDROID_PREFIX) && s.length > ANDROID_PREFIX.length);
}

const categoryList = (a) => String(a?.categories || '').split(';').map((c) => c.trim()).filter(Boolean);

// (QA Round 10 SV-1) Whether a new read of the launcher entries (sdk/apps.js refreshApps, lord.apps.linux's rows as
// readLinux makes them) changes nothing that is shown: the same entries, names, icons and terminal mark, and for an Android
// app the same version, notification and push state. An Update rewrites only the entry's X-LordOS-Android-Version; the
// list was kept as it was, and Settings > Android showed the old version until the theme reloaded.
const ENTRY_KEYS = ['id', 'name', 'icon', 'terminal', 'androidVersion', 'androidNotifications', 'androidPush'];
export function launcherEntriesSame(next, now) {
  if (!Array.isArray(next) || !Array.isArray(now) || next.length !== now.length) return false;
  return next.every((a, i) => !!a && !!now[i] && ENTRY_KEYS.every((k) => a[k] === now[i][k]));
}

// A launcher entry (lord.apps.linux's shape: id = the desktop id) that is Android's: { pkg } for an app, { main: true }
// for the whole Android UI, else null. The desktop id decides (the grammar keeps a stray file's name out); the category
// alone never makes an entry Android's.
export function androidOfEntry(a) {
  if (!a) return null;
  const id = String(a.desktopId ?? a.id ?? '');
  const pkg = androidPackageOfAppId(id);
  if (pkg) return { pkg };
  if (id === ANDROID_MAIN_ENTRY && categoryList(a).includes(ANDROID_CATEGORY)) return { main: true };
  return null;
}

// lord-droid-wm's own English Comment= lines (an app's "Android app (<package>)", the whole UI's): LordOS says them in the
// person's language instead (ws235 e2e: Store → Installed showed the English line). Any other comment is the app's
// own and stays. → { key, vars } for t(), or null.
export function androidCommentKey(comment, android) {
  if (!android) return null;
  const c = String(comment || '').trim();
  if (android.pkg) return !c || c === `Android app (${android.pkg})` ? { key: 'android.app.comment', vars: { pkg: android.pkg } } : null;
  if (android.main) return !c || /^Android apps on \S+$/.test(c) ? { key: 'android.app.mainComment', vars: {} } : null;
  return null;
}

// ---- the launcher ----

// The launcher's list split in two, each in the order it came: { apps, android } (the "Android apps" section after the
// person's other apps, mockup 3). isAndroid: whether an entry is Android's (apps.js marks them with `android`).
export function launcherSections(list, isAndroid = (a) => !!(a && a.android)) {
  const apps = [], android = [];
  for (const a of Array.isArray(list) ? list : []) (isAndroid(a) ? android : apps).push(a);
  return { apps, android };
}

// ---- the icon (docs/ANDROID.md §3.2) ----

// LordOS's native app icon: the squircle (corner radius 0.225 of the size, as LetterIcon and the bundled icons), the
// shadow of LordOSLogo, a gloss over the top half; the badge like withTerminalMark's and webProfileIcon's marks: about 0.42
// of the size, in the bottom end corner (the left one in right to left), a little outside the plate. legacy: an old
// bitmap icon sits inside the safe zone on a white plate instead of filling the squircle.
export function iconGeometry(size, { rtl = false, legacy = false } = {}) {
  const s = Math.max(8, Math.round(Number(size) || 32));
  const badge = Math.max(10, Math.round(s * 0.42));
  const out = -Math.round(badge * 0.15);
  return {
    size: s,
    radius: s * 0.225,
    inset: legacy ? Math.round(s * 0.12) : 0,
    shadow: s > 24 ? `0 ${Math.round(s * 0.04)}px ${Math.round(s * 0.12)}px rgba(0,0,0,0.3)` : 'none',
    badge: { size: badge, side: rtl ? 'left' : 'right', offset: out, border: Math.max(1, Math.round(badge / 12)), font: Math.round(badge * 0.62) },
  };
}

// ---- window names ----

// What lord-server said about an app's icon ("androidIcon" media event: { pkg, ok }) into the package → ok map:
// true only for ok === true (the icon lord-media re-encoded is ready), false for anything else; a bad package or a
// value that changes nothing gives the same map back. At most ICON_STATE_MAX packages are kept (the oldest go).
export const ICON_STATE_MAX = 2048;
export function iconStateAfter(map, data) {
  const m = map && typeof map === 'object' ? map : {};
  const pkg = data && data.pkg;
  if (!packageOk(pkg)) return m;
  const ok = data.ok === true;
  if (Object.prototype.hasOwnProperty.call(m, pkg) && m[pkg] === ok) return m;
  const next = { ...m };
  delete next[pkg];
  next[pkg] = ok;
  const keys = Object.keys(next);
  for (let k = 0; k < keys.length - ICON_STATE_MAX; k++) delete next[keys[k]];
  return next;
}

// A window's name: the app's own label (its launcher entry), else the title Android gave it, else the package's last
// part; the whole UI is "Android" (fallback). Never "Waydroid": that is the container's name, not something the person
// opened.
export function androidWindowLabel({ appId = '', title = '', entryName = '', fallback = 'Android' } = {}) {
  const clean = (s) => String(s || '').replace(/[\u0000-\u001f\u007f‪-‮⁦-⁩]/g, '').trim().slice(0, 120);
  const name = clean(entryName);
  if (name && !/^waydroid$/i.test(name)) return name;
  const tt = clean(title);
  if (tt && !/\bwaydroid\b/i.test(tt) && tt !== appId) return tt;
  const pkg = androidPackageOfAppId(appId);
  if (pkg) {
    const last = pkg.split('.').pop().replace(/_+/g, ' ').trim();
    if (last) return last[0].toUpperCase() + last.slice(1);
  }
  return fallback;
}

// ---- the loading window (mockup 1) ----

// How long Android usually takes to start (the bar's pace) and the most the window waits before saying it didn't: as long
// as the launch itself waits for Android's launcher and tries again (androidsysmodel.js; ws237: 120 s here, 180 s there)
export const BOOT = Object.freeze({ expectMs: 20000, timeoutMs: LAUNCH_READY_MS + LAUNCH_TRIES * LAUNCH_RETRY_MS });
const PHASES = new Set(['off', 'starting', 'running', 'failed']);
// What the bridge says about the container, checked: off, starting, running, failed or unknown (no source, or junk).
export const bootPhase = (p) => (PHASES.has(p) ? p : 'unknown');

// ---- which Android window comes to the front (QA Round 8, Android 17: L-1, Z-1, Z-2) ----
// Android's composer asks LordOS to raise a window only when Android's own focus moves to its task. An app opened
// again while its task already has Android's focus (it is the last Android app used, under a LordOS window) moves
// nothing, so nothing came forward (L-1, and Z-2 for a share into an app already open); and Android's focus bouncing
// between the new task and the previous one as a new app opens left a late raise of the previous window (Z-1). So
// LordOS decides itself: a raise it adds always starts from the person's own action (opening the app, sharing with
// it), never from an Android event; the rule against Android's late raises only ever drops one (an app that crashed
// still raises no other app: hwc patch 0028 and androidRaiseDropped together).

// The window an Android app (its entry "waydroid.<package>") already shows, the one opening it again brings to the
// front: as the Dock's click (desktopmodel.js pickWindow), only its real windows (never a floating notice). null: none.
export function androidWindowToRaise(wins, desktopId, active) {
  const pkg = androidPackageOfAppId(desktopId);
  if (!pkg) return null;
  const own = (wins || []).filter((w) => w && w.args?.surface && !w.args?.notice && !w.pip && w.args?.appId === `${ANDROID_PREFIX}${pkg}`);
  return own.length ? pickWindow(own, active) : null;
}

// How long after an Android window showed, while it is in front, a raise of another Android window is Android's
// focus bouncing back (QA saw it 0.26 s and 0.67 s after the map); how long after the person opened an Android app a
// raise of another app's window is the same (the new window may not have shown yet).
export const FRESH_WINDOW_MS = 1500, LAUNCH_QUIET_MS = 4000;

// Z-1: an 'activate' (xdg-activation, granted) of Android window `target` that is dropped: no raise, no attention.
// ctx: { front: the window in front now, frontMappedAt: when it showed (ms), launch: { pkg, at } the last Android app
// the person (or Hands) opened, now }. Only Android's own windows are ever dropped; any other app's raise, and an
// Android raise with no new window and no launch a moment ago (an app opening another app), goes on as before.
export function androidRaiseDropped(target, ctx = {}) {
  const appId = target?.args?.appId;
  if (!target || !isAndroidAppId(appId)) return false;
  const now = Number(ctx.now) || 0;
  const f = ctx.front;
  // a new Android window holds the front: a raise of any other Android window (another app's, or an older window of
  // the same app) is the focus Android had a moment before
  if (f && f.id !== target.id && isAndroidAppId(f.args?.appId) && Number(ctx.frontMappedAt) > 0 && now - ctx.frontMappedAt >= 0 &&
      now - ctx.frontMappedAt < FRESH_WINDOW_MS) return true;
  // the person just opened another Android app: its window comes (or came) to the front, not this one
  const l = ctx.launch;
  if (l && l.pkg && Number(l.at) > 0 && now - l.at >= 0 && now - l.at < LAUNCH_QUIET_MS && androidPackageOfAppId(appId) !== l.pkg) return true;
  return false;
}

// Whether opening an app shows the loading window first. With no word from the bridge, an Android window already on
// screen means Android is up.
export function needsLoading(phase, androidWindowOpen) {
  const p = bootPhase(phase);
  if (p === 'running') return false;
  if (p === 'unknown') return !androidWindowOpen;
  return true;
}

// The loading window's state: { status: 'waiting' | 'done' | 'failed', startedAt }. Events:
//   { type: 'window' }            the app's own window stayed SHOWN_MIN_MS: done (the loading window closes), even after a failure
//   { type: 'phase', phase }      the bridge's word: 'failed' fails; anything else keeps waiting for the window
//   { type: 'launch-failed' }     lord.apps.launch refused: failed
//   { type: 'tick', now }         past BOOT.timeoutMs: failed
//   { type: 'retry', now }        Try Again: waiting from now
export function loadingStep(state, ev, { timeoutMs = BOOT.timeoutMs } = {}) {
  const s = state || { status: 'waiting', startedAt: 0 };
  if (!ev) return s;
  if (ev.type === 'retry') return { status: 'waiting', startedAt: ev.now || 0 };
  // the app's window ends it whatever was said before (a boot slower than the timeout, a Try Again that worked)
  if (ev.type === 'window') return { ...s, status: 'done' };
  if (s.status !== 'waiting') return s;
  if (ev.type === 'launch-failed') return { ...s, status: 'failed' };
  if (ev.type === 'phase' && bootPhase(ev.phase) === 'failed') return { ...s, status: 'failed' };
  if (ev.type === 'tick' && ev.now - s.startedAt >= timeoutMs) return { ...s, status: 'failed' };
  return s;
}

// The loading window's failure texts: Android running (lord.android.state()'s running, or the bridge's phase), its window
// never came (QA ws243), says the app didn't open; closed: lord-droid-wm saw the app close as it opened (launch_failed,
// C-1), which the hint says; otherwise Android apps couldn't start. → { title, hint } shell.json keys.
export function failedKeys(running, phase, closed = false) {
  const p = bootPhase(phase);
  // the bridge saying Android failed wins over a container still up
  if (p === 'failed' || !(running === true || p === 'running')) return { title: 'shell.android.loadingFailed', hint: 'shell.android.loadingFailedHint' };
  return { title: 'shell.android.appNotOpened', hint: closed === true ? 'shell.android.appClosedHint' : 'shell.android.appNotOpenedHint' };
}

// The bar's fill (0…0.95): fast at first, slower as it nears the end, never full until the window comes.
export function progressAt(startedAt, now, expectMs = BOOT.expectMs) {
  const t = Math.max(0, (Number(now) || 0) - (Number(startedAt) || 0));
  return Math.min(0.95, 1 - Math.exp(-t / Math.max(1, expectMs)));
}

// ---- the Store (mockup 4; ported from LordOS-bridge store/js/androidstoremodel.js) ----

// One answer of the backend: {ok:true,…} or {ok:false,error,detail}; anything else is a "bad-answer" failure.
export function parseAnswer(text) {
  let j;
  try { j = typeof text === 'string' ? JSON.parse(text) : text; } catch (e) { return { ok: false, error: 'bad-answer', detail: '' }; }
  if (!j || typeof j !== 'object' || Array.isArray(j) || typeof j.ok !== 'boolean') return { ok: false, error: 'bad-answer', detail: '' };
  if (!j.ok) return { ok: false, error: typeof j.error === 'string' ? j.error : 'failed', detail: typeof j.detail === 'string' ? j.detail.slice(0, 300) : '' };
  return j;
}

// compat → its t() key, its tone and whether Install is offered
const COMPAT = {
  native: { key: 'android.compat.native', tone: 'ok', installable: true },
  translation: { key: 'android.compat.translation', tone: 'warn', installable: true },
  'needs-translation': { key: 'android.compat.needsTranslation', tone: 'warn', installable: false },
  'wont-run': { key: 'android.compat.wontRun', tone: 'bad', installable: false },
  'too-new': { key: 'android.compat.tooNew', tone: 'bad', installable: false },
  'too-big': { key: 'android.compat.tooBig', tone: 'bad', installable: false },
};
export const compatOf = (c) => COMPAT[c] || COMPAT['wont-run'];

// An app's main button: what it does and its t() key. installed: { versionCode } or null; job: its running job or null;
// androidOn: Android is turned on.
export function actionOf(app, installed, job, androidOn) {
  if (!androidOn) return { id: 'turn-on', key: 'android.action.turnOn' };
  if (job) return { id: 'busy', key: job.kind === 'remove' ? 'android.action.removing' : 'android.action.installing', pct: job.pct || 0 };
  const c = compatOf(app && app.compat);
  if (installed) {
    // installed from another origin than this row's, and the row carries none of that origin (a chip's row, or an app
    // only one origin lists now): never an Install or Update lord-server refuses (android.otherOrigin), only Open
    const from = otherOrigin(app, installed);
    if (from) return { id: 'other', key: 'android.action.open', from };
    if (app && typeof installed.versionCode === 'number' && c.installable && (installed.repo ? hasUpdate(app, installed) : app.versionCode > installed.versionCode)) return { id: 'update', key: 'android.action.update' };
    return { id: 'open', key: 'android.action.open' };
  }
  if (!c.installable) return { id: 'unavailable', key: c.key };
  return { id: 'install', key: 'android.action.install' };
}

// One card per package: the first repository in the person's order wins (F-Droid before the others), the others are
// named in alsoIn.
export function dedupe(apps, order) {
  const rank = new Map((order || []).map((id, i) => [id, i]));
  const best = new Map();
  for (const a of Array.isArray(apps) ? apps : []) {
    if (!a || !packageOk(a.id)) continue;
    const cur = best.get(a.id);
    if (!cur) { best.set(a.id, { ...a, alsoIn: [], alt: [] }); continue; }
    const ra = rank.has(a.repo) ? rank.get(a.repo) : 99, rc = rank.has(cur.repo) ? rank.get(cur.repo) : 99;
    // the other origins' rows stay in alt: an installed app is updated from its own origin (forOrigin)
    const { alsoIn: _x, alt: _y, ...curRow } = cur;
    if (ra < rc) best.set(a.id, { ...a, alsoIn: [cur.repo, ...cur.alsoIn], alt: [curRow, ...(cur.alt || [])] });
    else { cur.alsoIn.push(a.repo); cur.alt = [...(cur.alt || []), a]; }
  }
  return [...best.values()];
}

// The section's cards: deduped, matching the query (name, summary or package), each with its action.
//   state: { on, catalog, installed: { pkg: { versionCode } }, jobs: { pkg: job }, repoOrder }
export function storeCards(state, query = '') {
  const s = state || {};
  const q = String(query || '').trim().toLowerCase();
  const list = dedupe(s.catalog, s.repoOrder || ['fdroid', 'izzyondroid']);
  const hit = (a) => !q || [a.name, a.summary, a.id].some((v) => v && String(v).toLowerCase().includes(q));
  return list.filter(hit).map((a) => ({
    app: a,
    action: actionOf(a, (s.installed || {})[a.id] || null, (s.jobs || {})[a.id] || null, !!s.on),
  }));
}

// ---- the Store over lord.android.store (the shared contract of 2026-12-08; sdk/androidstore.js is the source) ----
//
// lord.android.store.catalog() gives one row per app and repository, every field checked in lord-server:
//   { repo, id, name, summary, icon: bool, categories: [ids], license, author, added, updated, source, web,
//     versions: [{ code, name, minSdk, targetSdk, abis: [], size, added, anti: [], beta, permissions: [] }] }  (newest first)
// The rules below turn that into the shape the cards and actionOf use ({ compat, versionCode, … }).

// The origins, in the order a package's card prefers them (F-Droid first; the others are named in alsoIn): the two
// repositories LordOS ships and (C8, approved by the maintainer on 2026-12-08) "commercial", the official vendor APKs of
// the list LordOS signs (lord-server's droidstore/acomm.h). No other source exists.
export const REPOS = Object.freeze(['fdroid', 'izzyondroid', 'commercial']);
export const COMMERCIAL = 'commercial';
const GMS = ['none', 'push', 'required'];
const HEX64 = /^[0-9a-f]{64}$/;
export const repoOk = (r) => REPOS.includes(r);
// what LordOS's Android image is when lord-server doesn't say (Android 17, LineageOS 24.0, on x86-64)
export const DEVICE = Object.freeze({ arch: 'x86_64', sdk: 37 });
// the largest APK lord-fetch downloads (lord-server refuses a bigger one as android.tooBig)
export const APK_MAX = 2 * 1024 * 1024 * 1024;
// the catalog is fetched again when the last fetch is a day old
export const REFRESH_EVERY = 24 * 3600 * 1000;

const str = (v, max = 4000) => (typeof v === 'string' ? v.slice(0, max) : '');
const num = (v) => (typeof v === 'number' && Number.isFinite(v) ? v : 0);
const strList = (v, max = 200) => (Array.isArray(v) ? v.filter((x) => typeof x === 'string').slice(0, max) : []);

export function deviceOf(d) {
  const o = d && typeof d === 'object' ? d : {};
  return { arch: typeof o.arch === 'string' && o.arch ? o.arch : DEVICE.arch, sdk: num(o.sdk) > 0 ? num(o.sdk) : DEVICE.sdk };
}

// One version on this device: 'native' (no native code, or code for this computer's processor), 'wont-run' (only code
// for another processor; translation isn't offered yet), 'too-new' (needs a newer Android), 'too-big' (over 2 GiB).
export function versionCompat(v, device = DEVICE) {
  const d = deviceOf(device);
  if (!v || typeof v !== 'object') return 'wont-run';
  if (num(v.size) > APK_MAX) return 'too-big';
  const abis = strList(v.abis, 16);
  if (abis.length && !abis.includes(d.arch)) return 'wont-run';
  if (num(v.minSdk) > d.sdk) return 'too-new';
  return 'native';
}

// The version the Store offers: the newest that isn't a beta and runs here; null when none does.
export function bestVersion(row, device = DEVICE) {
  const vs = Array.isArray(row && row.versions) ? row.versions : [];
  return vs.find((v) => v && !v.beta && num(v.code) > 0 && versionCompat(v, device) === 'native') || null;
}

// A catalog row in the cards' shape: the offered version's code, name, size, anti-features and permissions, and the
// app's compat (with no version that runs here: why the newest one doesn't). null for a row that can't be shown.
export function adaptRow(row, device = DEVICE) {
  if (!row || typeof row !== 'object' || !packageOk(row.id) || !repoOk(row.repo)) return null;
  if (row.repo === COMMERCIAL) return adaptCommercial(row);
  const vs = (Array.isArray(row.versions) ? row.versions : []).filter((v) => v && typeof v === 'object' && num(v.code) > 0);
  const best = bestVersion({ versions: vs }, device);
  const shown = best || vs.find((v) => !v.beta) || vs[0] || null;
  const cats = strList(row.categories, 20);
  return {
    repo: row.repo, id: row.id, name: str(row.name, 200) || row.id, summary: str(row.summary, 400), icon: row.icon === true,
    categories: cats, category: cats[0] || '', license: str(row.license, 120), author: str(row.author, 200),
    added: num(row.added), updated: num(row.updated), source: str(row.source, 2048), web: str(row.web, 2048),
    compat: best ? 'native' : shown ? versionCompat(shown, device) : 'wont-run',
    versionCode: shown ? num(shown.code) : 0, versionName: shown ? str(shown.name, 80) : '', size: shown ? num(shown.size) : 0,
    // every version's name by its code (the installed one's name in Installed, when it isn't the one offered)
    names: Object.fromEntries(vs.slice(0, 64).map((v) => [num(v.code), str(v.name, 80)])),
    minSdk: shown ? num(shown.minSdk) : 0, anti: shown ? strList(shown.anti, 32) : [], permissions: shown ? strList(shown.permissions, 400) : [],
  };
}

// A "Comerciales" row (lord-server: the verified list's entry, no URL, the download host only): always the latest (versionCode
// 0: the version is the verified APK's, known after the download), runnable here (the list is per architecture; the APK's
// ABIs are checked again before it is installed), no permissions, licence or screenshots to show.
//   commercial: { vendor, trademark, host, gms, gmsReason, fixed, latest, update, installedSha, installedHost }
function adaptCommercial(row) {
  const c = row.commercial && typeof row.commercial === 'object' ? row.commercial : {};
  return {
    repo: COMMERCIAL, id: row.id, name: str(row.name, 200) || row.id, summary: str(row.summary, 400), icon: row.icon === true,
    categories: [], category: '', license: '', author: str(c.vendor, 200) || str(row.author, 200), added: 0, updated: num(row.updated),
    source: '', web: '', compat: 'native', versionCode: 0, versionName: str(c.latest, 80), size: 0, names: {}, minSdk: 0, anti: [], permissions: [],
    commercial: {
      vendor: str(c.vendor, 200), trademark: str(c.trademark, 200), host: /^[a-z0-9.-]{1,253}$/.test(str(c.host, 253)) ? c.host : '',
      gms: GMS.includes(c.gms) ? c.gms : 'none', gmsReason: str(c.gmsReason, 300), fixed: c.fixed === true, latest: str(c.latest, 80),
      update: c.update === true, installedSha: HEX64.test(str(c.installedSha, 64)) ? c.installedSha : '',
      installedHost: /^[a-z0-9.-]{1,253}$/.test(str(c.installedHost, 253)) ? c.installedHost : '',
    },
  };
}
export const isCommercial = (app) => !!(app && app.repo === COMMERCIAL && app.commercial);

// The card of an app as one origin offers it: the card itself, or the row of that origin dedupe kept aside (alt). An app
// is updated only from the origin it was installed from (its signer may differ between origins).
export function forOrigin(app, repo) {
  if (!app || !repo) return app || null;
  if (app.repo === repo || app.repo == null) return app;
  return (Array.isArray(app.alt) ? app.alt : []).find((a) => a && a.repo === repo) || null;
}
// Whether the origin's row offers an update over what the Store installed (record: { versionCode, repo })
export function hasUpdate(app, record) {
  if (!app || !record || !(record.versionCode > 0)) return false;
  const a = record.repo ? forOrigin(app, record.repo) : app;
  if (!a || a.compat !== 'native') return false;
  return isCommercial(a) ? a.commercial.update : a.versionCode > record.versionCode;
}
// Whether an ended job changes a "Comerciales" row (its commercial.update and commercial.latest are lord-server's answer
// when the catalog was read: meta.tsv against latest.tsv): an install or removal of a package the vendor list has. The
// Store reads the catalog again then; before, a finished update kept offering "Update" for the build just installed
// (ST-2, QA Round 15: Signal 179701 = 8.39.5 still offered 8.39.5). rows: the catalog() rows; event: { kind, ok, pkg }.
export function commercialRowChanged(event, rows) {
  if (!event || event.ok !== true || (event.kind !== 'install' && event.kind !== 'remove') || !packageOk(event.pkg)) return false;
  return (Array.isArray(rows) ? rows : []).some((r) => r && r.repo === COMMERCIAL && r.id === event.pkg);
}
// The origin an app was installed from when this row can't update it (the record names another origin and the row
// keeps no row of it in alt), else ''. record: { repo } (the Store's own record; a launcher-only entry has none).
export function otherOrigin(app, record) {
  const r = record && record.repo;
  if (!app || !r || !app.repo || app.repo === r) return '';
  return (Array.isArray(app.alt) ? app.alt : []).some((a) => a && a.repo === r) ? '' : r;
}
// The cards under an origin's chip: each package as that origin lists it, alone (alsoIn and alt dropped), so a card
// installs from the chip's origin and an app installed from another one says so (otherOrigin) instead of updating
export function originRows(list, origin) {
  if (!origin) return list || [];
  return inOrigin(list, origin).map((a) => { const o = forOrigin(a, origin); return o ? { ...o, alsoIn: [], alt: [] } : null; }).filter(Boolean);
}
// What Update installs: the row of the origin the app came from
export const updateTarget = (app, record) => (record && record.repo ? forOrigin(app, record.repo) : app);

// The commercial page's lines, each a t() key and its values: the vendor, where the file comes from, and the trademark
// line when the list names an owner
export function commercialLines(app) {
  if (!isCommercial(app)) return [];
  const c = app.commercial;
  const out = [];
  if (c.vendor) out.push({ key: 'android.comm.vendor', vars: { vendor: c.vendor } });
  if (c.host) out.push({ key: 'android.comm.host', vars: { host: c.host } });
  if (c.trademark) out.push({ key: 'android.comm.trademark', vars: { name: app.name, owner: c.trademark } });
  return out;
}
// "Needs Google services": none → null; push → notifications only; required → needed (with microG on: it may provide them)
export function gmsBadge(app, microgOn = false) {
  if (!isCommercial(app)) return null;
  const g = app.commercial.gms;
  if (g === 'push') return { key: 'android.comm.gmsPush', tone: 'warn' };
  if (g === 'required') return { key: microgOn ? 'android.comm.gmsMicrog' : 'android.comm.gmsRequired', tone: 'bad' };
  return null;
}
// The version line: the rule's latest (display only), a fixed URL's "known after download", or no information
export function commercialVersion(app) {
  if (!isCommercial(app)) return null;
  const c = app.commercial;
  if (c.latest) return { key: 'android.comm.latest', vars: { version: c.latest } };
  return { key: c.fixed ? 'android.comm.afterDownload' : 'android.comm.noInfo', vars: {} };
}
// The home's origin chips: how many cards each origin has (a card counts for every origin that lists it)
export function originCounts(list) {
  const out = {};
  for (const a of Array.isArray(list) ? list : []) for (const r of [a.repo, ...(a.alsoIn || [])]) out[r] = (out[r] || 0) + 1;
  return out;
}
export const inOrigin = (list, origin) => (origin ? (Array.isArray(list) ? list : []).filter((a) => a.repo === origin || (a.alsoIn || []).includes(origin)) : list || []);

// The whole catalog in the cards' shape, one card per package (F-Droid first, "also in IzzyOnDroid"), only from the
// repositories that are on (repos: lord.android.store.repos(); missing: all of them).
export function storeList(catalog, device = DEVICE, repos = null) {
  const on = Array.isArray(repos) ? new Set(repos.filter((r) => r && r.on).map((r) => r.id)) : null;
  const rows = [];
  for (const r of Array.isArray(catalog) ? catalog : []) {
    const a = adaptRow(r, device);
    if (a && (!on || on.has(a.repo))) rows.push(a);
  }
  return dedupe(rows, REPOS);
}

// The search box: every word in the name, the summary, the package or the author (any case).
export function searchApps(list, query) {
  const words = String(query || '').toLowerCase().split(/\s+/).filter(Boolean);
  const all = Array.isArray(list) ? list : [];
  if (!words.length) return all;
  return all.filter((a) => {
    const hay = `${a.name} ${a.summary} ${a.id} ${a.author}`.toLowerCase();
    return words.every((w) => hay.includes(w));
  });
}

// The search's results in the order to show them (QA ws243: "org.schabi.newpipe" listed LocalTube before NewPipe): an
// exact package id or name first, then names or ids that start with the query, then the rest in the order given (stable).
export function rankSearch(list, query) {
  const q = String(query || '').trim().toLowerCase();
  const all = Array.isArray(list) ? list : [];
  if (!q) return all;
  const tier = (a) => {
    const id = String(a.id || '').toLowerCase(), name = String(a.name || '').toLowerCase();
    if (id === q || name === q) return 0;
    if (name.startsWith(q) || id.startsWith(q)) return 1;
    return 2;
  };
  return all.map((a, i) => [tier(a), i, a]).sort((x, y) => x[0] - y[0] || x[1] - y[1]).map((x) => x[2]);
}

export const inCategory = (list, cat) => (cat ? (Array.isArray(list) ? list : []).filter((a) => Array.isArray(a.categories) && a.categories.includes(cat)) : list || []);

// How many apps each category has ({ id: count }) and the categories in the order of their names (names: the
// translated names lord-server gives, { id: name }; a category with no name sorts by its id).
export function categoryCounts(list) {
  const out = {};
  for (const a of Array.isArray(list) ? list : []) for (const c of a.categories || []) out[c] = (out[c] || 0) + 1;
  return out;
}
// F-Droid's classic category ids (IzzyOnDroid's whole list, which its index gives in English only, and two of F-Droid's
// newer ones it may give untranslated) → LordOS's own name, android.cat.<key> in every language. Ids, never shown.
export const CATEGORY_KEYS = Object.freeze({ Automation: 'automation', Connectivity: 'connectivity', Development: 'development', Food: 'food',
  Games: 'games', Graphics: 'graphics', Internet: 'internet', Messaging: 'messaging', Money: 'money', Multimedia: 'multimedia',
  Navigation: 'navigation', Office: 'office', 'Phone & SMS': 'phoneSms', Reading: 'reading', Religion: 'religion',
  'Science & Education': 'scienceEducation', Security: 'security', 'Social Network': 'socialNetwork', 'Sports & Health': 'sportsHealth',
  System: 'system', Theming: 'theming', Time: 'time', Weather: 'weather', Writing: 'writing', Xposed: 'xposed', Push: 'push',
  'Digital Wellbeing': 'digitalWellbeing' });
// A category's name: the index's own in the person's language; when the index has none for it (its name is the id
// itself, ws235 e2e: Automation, Food, Games, Money, Push, Office in Spanish), LordOS's for a known id; else the index's
// English (or the id). own(key) → LordOS's text or '' (t() without a fallback).
export function categoryName(id, names, lang, own) {
  const given = names && typeof names[id] === 'string' && names[id] ? names[id] : '';
  const k = Object.prototype.hasOwnProperty.call(CATEGORY_KEYS, id) ? CATEGORY_KEYS[id] : '';
  const notEnglish = !String(lang || 'en').toLowerCase().startsWith('en');
  if (k && notEnglish && (!given || given.toLowerCase() === String(id).toLowerCase())) {
    const s = typeof own === 'function' ? own(`android.cat.${k}`) : '';
    if (s) return s;
  }
  return given || String(id);
}
// Every category's name (the index's ids and the ones the apps use), resolved once for the whole section
export function categoryNames(names, ids, lang, own) {
  const out = {};
  for (const id of new Set([...Object.keys(names && typeof names === 'object' ? names : {}), ...(ids || [])])) out[id] = categoryName(id, names, lang, own);
  return out;
}

export function categoryOrder(counts, names = {}, collate = (x, y) => (x < y ? -1 : x > y ? 1 : 0)) {
  const nm = (c) => (names && typeof names[c] === 'string' && names[c]) || c;
  return Object.keys(counts || {}).filter((c) => counts[c] > 0).sort((x, y) => collate(nm(x), nm(y)));
}

export const byName = (list, collate = (x, y) => (x < y ? -1 : x > y ? 1 : 0)) => [...(list || [])].sort((x, y) => collate(x.name.toLowerCase(), y.name.toLowerCase()));
// the home's "Recently updated" shelf: newest first, only apps that run here (not the commercial list's: its date is the
// list's, not the app's)
export const recentlyUpdated = (list, n = 8) => [...(list || [])].filter((a) => a.compat === 'native' && a.repo !== COMMERCIAL).sort((x, y) => y.updated - x.updated).slice(0, n);

// F-Droid's and IzzyOnDroid's anti-features → warning rows (shown plainly on the app's page); KnownVuln is a danger and
// asks again before installing. Every id the two indexes define (their repo.antiFeatures, checked 2026-12-08:
// IzzyOnDroid adds NonFreeComp and SourceArchived; ws237 showed Tubular's SourceArchived as the generic line).
export const ANTI = ['Ads', 'Tracking', 'NonFreeNet', 'NonFreeAdd', 'NonFreeDep', 'NonFreeAssets', 'NonFreeComp', 'NSFW',
  'UpstreamNonFree', 'KnownVuln', 'DisabledAlgorithm', 'NoSourceSince', 'SourceArchived', 'TetheredNet', 'ApplicationDebuggable'];
export function antiFeatureRows(list) {
  const seen = new Set();
  const rows = [];
  for (const a of Array.isArray(list) ? list : []) {
    if (typeof a !== 'string' || seen.has(a)) continue;
    seen.add(a);
    rows.push({ id: a, key: ANTI.includes(a) ? `android.anti.${a}` : 'android.anti.other', danger: a === 'KnownVuln' });
  }
  return rows;
}
export const needsConfirm = (app) => antiFeatureRows(app && app.anti).some((r) => r.danger);

// Android's permissions → the few groups a person understands; the rest is counted.
const PERM_GROUPS = [
  ['camera', /\.CAMERA$/], ['microphone', /\.RECORD_AUDIO$/], ['location', /LOCATION/], ['contacts', /CONTACTS/],
  ['storage', /(EXTERNAL_STORAGE|READ_MEDIA_|MANAGE_EXTERNAL)/], ['network', /\.INTERNET$/], ['phone', /(CALL_PHONE|READ_PHONE|SMS)/],
  ['bluetooth', /BLUETOOTH/], ['install', /REQUEST_INSTALL_PACKAGES/],
];
// (QA Round 9 ST-1) An app whose permissions are all outside those groups showed only "and 1 more": then the others are
// named instead (at most PERM_NAMED_MAX; "and N more" counts only the rest). A few common ones in words; the app's own
// (its package's, or the DYNAMIC_RECEIVER_NOT_EXPORTED_PERMISSION AndroidX gives every app) as "its own"; any other by its
// short name from the catalog, letters, digits and '_' only (shown as an identifier, left to right), else counted.
export const PERM_NAMED_MAX = 3;
const PERM_WORDS = [
  ['notifications', /\.POST_NOTIFICATIONS$/], ['wakeLock', /\.WAKE_LOCK$/], ['vibrate', /\.VIBRATE$/],
  ['startAtBoot', /\.RECEIVE_BOOT_COMPLETED$/], ['background', /\.FOREGROUND_SERVICE(_[A-Z_]+)?$/],
  ['networkState', /\.(ACCESS|CHANGE)_(NETWORK|WIFI)_STATE$/],
];
function namedPermission(p, pkg) {
  if (/\.DYNAMIC_RECEIVER_NOT_EXPORTED_PERMISSION$/.test(p) || (pkg && p.startsWith(`${pkg}.`))) return { id: 'own', key: 'android.perm.own' };
  const w = PERM_WORDS.find(([, re]) => re.test(p));
  if (w) return { id: w[0], key: `android.perm.${w[0]}` };
  const short = p.slice(p.lastIndexOf('.') + 1);
  return /^[A-Za-z0-9_]{1,64}$/.test(short) ? { id: `name:${short}`, text: short } : null;
}
export function permissionGroups(perms, pkg) {
  const got = new Set(), rest = [];
  for (const p of new Set(strList(perms, 400))) {
    const g = PERM_GROUPS.find(([, re]) => re.test(p));
    if (g) got.add(g[0]); else rest.push(p);
  }
  const groups = PERM_GROUPS.map(([id]) => id).filter((id) => got.has(id)).map((id) => ({ id, key: `android.perm.${id}` }));
  const named = [];
  let other = rest.length;
  if (!groups.length) {
    const own = typeof pkg === 'string' && /^[A-Za-z][A-Za-z0-9_]*(\.[A-Za-z][A-Za-z0-9_]*)+$/.test(pkg) ? pkg : '';
    for (const p of rest) {
      const n = namedPermission(p, own);
      if (!n) continue;
      if (!named.some((x) => x.id === n.id)) {
        if (named.length >= PERM_NAMED_MAX) continue;
        named.push(n);
      }
      other--;
    }
  }
  return { groups, named, other };
}

// A description (plain text from lord-server: paragraphs apart by an empty line, list items after "• ") → blocks.
export function descriptionBlocks(text) {
  const out = [];
  for (const para of String(text || '').split(/\n{2,}/)) {
    const lines = para.split('\n').map((l) => l.trim()).filter(Boolean);
    if (!lines.length) continue;
    if (lines.every((l) => l.startsWith('• '))) out.push({ kind: 'list', items: lines.map((l) => l.slice(2)) });
    else out.push({ kind: 'text', text: lines.join('\n') });
  }
  return out;
}

// The app's source code link: only an https:// address with a host, no spaces or control characters, opened in the
// person's browser; anything else is not offered.
export function sourceLink(url) {
  const s = typeof url === 'string' ? url : '';
  if (s.length > 2048 || !/^https:\/\/[A-Za-z0-9.-]+(:\d{1,5})?(\/[^\s]*)?$/.test(s) || /[\u0000-\u001f\u007f]/.test(s)) return null;
  return s;
}

// What Android itself refuses to remove (lord-droid app remove: its system packages and these prefixes); the Store
// offers Remove only for the apps it installed.
const SYSTEM_PREFIXES = ['com.android.', 'org.lineageos.', 'org.lordos.', 'android.'];
// Under the prefixes Android refuses to remove (lord-droid; asjobs.c system_pkg): the Store never offers Remove for them
export const systemPkg = (pkg) => pkg === 'android' || SYSTEM_PREFIXES.some((p) => String(pkg || '').startsWith(p));
export const removable = (pkg, record) => packageOk(pkg) && !systemPkg(pkg) && !!(record && record[pkg]);
// The apps of LordOS's Android image itself that have a launcher entry: exact ids, never a prefix (a person's own app may
// be named com.android.keepass), the same as LordOS-bridge's lord-droid-wm names or hides (android/wm/droidwm.c named[]
// and dw_pkg_hidden: keep both lists the same; an image app missing here shows as installed outside the Store). Store →
// Installed never lists them as installed apps.
const IMAGE_APPS = new Set(['com.android.settings', 'com.android.calculator2', 'com.android.camera2', 'com.android.contacts',
  'com.android.deskclock', 'com.android.documentsui', 'com.android.email', 'com.android.gallery3d', 'com.android.inputmethod.latin',
  'com.android.privatespace', 'com.google.android.gms', 'org.lineageos.aperture', 'org.lineageos.eleven', 'org.lineageos.etar',
  'org.lineageos.jelly', 'org.lineageos.recorder']);
export const imageApp = (pkg) => IMAGE_APPS.has(pkg);

// The Store's record of what it installed (lord.android.store.installed(): { pkg: { versionCode, repo, at } }), checked.
export function installedRecord(raw) {
  const out = {};
  if (!raw || typeof raw !== 'object' || Array.isArray(raw)) return out;
  for (const [pkg, r] of Object.entries(raw)) {
    if (!packageOk(pkg) || !r || typeof r !== 'object') continue;
    out[pkg] = { versionCode: num(r.versionCode), repo: repoOk(r.repo) ? r.repo : '', at: num(r.at) };
  }
  return out;
}

// What the cards' actionOf sees as installed: the Store's record, plus the Android apps the launcher lists that the
// Store didn't install (their version isn't known: Open, never Update). launcherPkgs: packages of the launcher's entries.
export function installedJoin(record, launcherPkgs = []) {
  const out = {};
  for (const pkg of launcherPkgs || []) if (packageOk(pkg)) out[pkg] = { versionCode: null, repo: '', at: 0, store: false };
  for (const [pkg, r] of Object.entries(record || {})) out[pkg] = { ...r, store: true };
  return out;
}

// The apps with an update: the Store installed them and the catalog's offered version (the newest that runs here and
// isn't a beta) is newer than the one installed.
export function updatesOf(list, record) {
  const rec = record || {};
  return (Array.isArray(list) ? list : []).filter((a) => rec[a.id] && hasUpdate(a, rec[a.id]));
}

// The Installed list: one row per installed Android app, the Store's own and the launcher's, by name. The image's own
// apps the launcher lists (its Settings: QA ws243 counted "Android settings" as an installed app) are left out, by
// exact id (imageApp); one the Store installed keeps its row.
//   launcher: [{ pkg, name, desktopId }], byId: Map of the catalog's cards
export function installedRows(record, launcher, byId, collate, labels = null) {
  const rows = new Map();
  for (const e of Array.isArray(launcher) ? launcher : []) {
    if (!e || !packageOk(e.pkg) || imageApp(e.pkg)) continue;
    rows.set(e.pkg, { pkg: e.pkg, name: e.name || e.pkg, desktopId: e.desktopId || '', store: false, versionCode: null, repo: '' });
  }
  for (const [pkg, r] of Object.entries(record || {})) {
    const cur = rows.get(pkg);
    rows.set(pkg, { ...(cur || { pkg, name: '', desktopId: '' }), store: true, versionCode: r.versionCode, repo: r.repo });
  }
  const out = [];
  for (const row of rows.values()) {
    const app = byId && byId.get ? byId.get(row.pkg) || null : null;
    const name = row.name || shownName(row.pkg, labels, app);
    const rec = (record || {})[row.pkg];
    const own = app && row.store ? updateTarget(app, rec) : null;
    out.push({ ...row, name, app, target: own, update: !!(own && hasUpdate(app, rec)), removable: removable(row.pkg, record) });
  }
  return byName(out, collate);
}

// The installed version's name: the catalog's name for its code, else the code itself ('' when nothing is known).
export function versionLabel(app, versionCode) {
  const c = num(versionCode);
  if (!(c > 0)) return '';
  return (app && app.names && app.names[c]) || String(c);
}

// ---- jobs: lord.android.store.take()'s events ----

// The job phases, in order, and their texts
const PHASES_JOB = { download: 'android.phase.download', verify: 'android.phase.verify', waiting: 'android.phase.waiting', install: 'android.phase.install', remove: 'android.phase.remove',
  fetch: 'android.phase.fetch', check: 'android.phase.check' };
export const phaseKey = (p) => PHASES_JOB[p] || 'android.phase.waiting';

// An error code (lord.android.store.lastError() or a failed event's `error`) → its t() key: the contract's codes have
// their own text (android.err.*); anything else is the general one, with the code shown.
const ERR = ['net', 'signature', 'replay', 'hash', 'apkMismatch', 'tooBig', 'incompatible', 'unknownApp', 'notPerson', 'busy',
  'notRunning', 'installRefused', 'installUnconfirmed', 'installFailed', 'removeRefused', 'removeFailed', 'notInstalled',
  'badArgs', 'noSpace', 'helperMissing', 'noUpdateInfo', 'revoked', 'tooOld', 'otherOrigin'];
export const ERROR_CODES = Object.freeze(ERR.map((c) => `android.${c}`));
export function errorKey(code) {
  const c = typeof code === 'string' ? code : '';
  const tail = c.startsWith('android.') ? c.slice(8) : '';
  return ERR.includes(tail) ? `android.err.${tail}` : 'android.err.other';
}

// An install Android didn't confirm (android.installUnconfirmed: lord-droid stopped or out of time once Android's package
// manager had the APK, which it may still commit) is checked again a moment later against Android's own launcher
// entries: an app that wasn't there before and now is got installed (its message becomes the success one); anything
// else keeps the message. Only for a first install: an update's entry was there already, so it can't say which version
// Android has (the Store's record, installed.tsv, is only ever written for a confirmed install). The new message or null.
export function unconfirmedSettled(msg, hadEntry, launcherPkgs) {
  if (!msg || msg.ok || msg.code !== 'android.installUnconfirmed' || !packageOk(msg.pkg) || hadEntry) return null;
  const now = Array.isArray(launcherPkgs) ? launcherPkgs : [];
  return now.includes(msg.pkg) ? { pkg: msg.pkg, ok: true, key: 'android.done.installed' } : null;
}

// ---- the catalog's pictures, asked of lord.android.store.asset() (sdk/androidstore.js) ----
// A queue of keys waiting, [{ key, page }]: an open app page's pictures (page: true) go before every card's icon, and may
// run even when the cards' share is taken, so a page never waits behind hundreds of icons a search asked for (ws235
// e2e: ~1.2 s each, one at a time). A card that leaves the screen takes its key out (assetDequeue).
export const ASSET_RUN = 3;            // the cards' icons at a time
export const ASSET_RUN_PAGE = 6;       // with an open page's pictures (lord-server fetches 4 at a time: asjobs.c)
export function assetEnqueue(queue, key, page = false) {
  const q = Array.isArray(queue) ? queue : [];
  const at = q.findIndex((x) => x.key === key);
  if (at >= 0 && (!page || q[at].page)) return q;
  const rest = at >= 0 ? [...q.slice(0, at), ...q.slice(at + 1)] : q;
  if (!page) return [...rest, { key, page: false }];
  const firstCard = rest.findIndex((x) => !x.page);
  const k = firstCard < 0 ? rest.length : firstCard;
  return [...rest.slice(0, k), { key, page: true }, ...rest.slice(k)];
}
export const assetDequeue = (queue, key) => ((queue || []).some((x) => x.key === key) ? queue.filter((x) => x.key !== key) : queue || []);
// whether the queue's first key may start with `running` assets under way
export const assetMayStart = (queue, running) => !!(queue && queue.length) && running < (queue[0].page ? ASSET_RUN_PAGE : ASSET_RUN);

// Removed, but its launcher entry may still be listed (ws235 e2e: lord-droid-wm takes the entry away only on its next
// pass over Android's apps, which can be minutes later when Android is paused): the Store hides those rows at once.
// gone: [{ pkg, at }]. Each stays until the launcher no longer lists it (then it isn't needed), until Android's launcher
// entries were brought up to date twice since the removal and the entry is still listed (GONE_SETTLE_MS after the last
// pass: Android has the app again, installed outside the Store; ws240 e2e: hidden 10 minutes), or GONE_MS passed (an
// entry still there after that is shown again: Android may have kept the app after all).
// syncs: when lord-droid-wm was asked to bring the entries up to date (androidsys.js androidSyncs: only asks that reached
// a running, unfrozen Android), newest last.
export const GONE_MS = 10 * 60000;
export const GONE_SETTLE_MS = 5000;
export const GONE_MIN_MS = 20000;     // and never before: lord-droid-wm takes a few seconds to write or remove an entry
export function goneAdd(gone, pkg, now) {
  if (!packageOk(pkg)) return gone || [];
  return [...(gone || []).filter((g) => g.pkg !== pkg), { pkg, at: num(now) }].slice(-64);
}
export const goneDrop = (gone, pkg) => ((gone || []).some((g) => g.pkg === pkg) ? gone.filter((g) => g.pkg !== pkg) : gone || []);
// two passes over Android's apps since `at`, the last one GONE_SETTLE_MS ago or more and at least GONE_MIN_MS since the
// removal: what the launcher lists now is Android's
export function goneSettled(at, syncs, now) {
  const after = (Array.isArray(syncs) ? syncs : []).map(num).filter((t) => t >= num(at));
  return after.length >= 2 && num(now) - Math.max(...after) >= GONE_SETTLE_MS && num(now) - num(at) >= GONE_MIN_MS;
}
// gone after the launcher was read again (launcherPkgs: the packages it lists now); the same array when nothing changed
export function goneAfter(gone, launcherPkgs, now, syncs = []) {
  const list = gone || [];
  const listed = new Set(Array.isArray(launcherPkgs) ? launcherPkgs : []);
  const keep = list.filter((g) => listed.has(g.pkg) && num(now) - num(g.at) < GONE_MS && !goneSettled(g.at, syncs, now));
  return keep.length === list.length ? list : keep;
}
export const isGone = (gone, pkg) => (gone || []).some((g) => g.pkg === pkg);
// R-2 (2026-12-13): a removal's own ask (right after Android confirmed it) usually finds Android's app list not updated
// yet, and the entry then waited for androidsys.js's 20 s pass (QA: still there at 3, 10 and 30 s). So while a removed
// app's entry is still listed, lord-droid-wm is asked again every GONE_ASK_MS, for at most GONE_ASK_FOR_MS after the
// removal. launcherPkgs: what the launcher lists now (the removed ones' too); lastAsk: when this last asked (0 never).
// These asks count for goneSettled too, so an app installed again outside the Store within that minute shows again
// about 65 s after the removal (GONE_ASK_FOR_MS + GONE_SETTLE_MS) instead of about 25 s.
export const GONE_ASK_MS = 2000;
export const GONE_ASK_FOR_MS = 60000;
export function goneAskDue(gone, launcherPkgs, lastAsk, now) {
  const listed = new Set(Array.isArray(launcherPkgs) ? launcherPkgs : []);
  return (gone || []).some((g) => listed.has(g.pkg) && num(now) - num(g.at) < GONE_ASK_FOR_MS) && num(now) - num(lastAsk) >= GONE_ASK_MS;
}

// Installed by the Store, its launcher entry not written yet (lord-droid-wm writes it a moment after Android installed
// the app; ws240 e2e: Android stopped 6 s after an install, and the entry, with the Store's Open, came only at the next
// start). pending: [{ pkg, at }]; each stays until the launcher lists it or PENDING_MS passed (an app with no launcher
// screen, a keyboard or a plugin, never gets an entry). The same array when nothing changed. The person's Stop waits for
// them a few seconds at most (androidstore.js entriesBeforeStop).
export const PENDING_MS = 60000;
export function pendingAfter(pending, launcherPkgs, now) {
  const list = Array.isArray(pending) ? pending : [];
  const listed = new Set(Array.isArray(launcherPkgs) ? launcherPkgs : []);
  const keep = list.filter((p) => p && !listed.has(p.pkg) && num(now) - num(p.at) < PENDING_MS);
  return keep.length === list.length ? list : keep;
}
// An app installed again right after the Store removed it: the old launcher entry may still be listed (lord-droid-wm
// takes it away on its next pass), and it must not count as the new install's (ws242 e2e: the person's Stop didn't wait
// and the new entry came only at the next start). stale: packages whose listed entry is the old one, until the launcher
// no longer lists them. What still counts as the new installs' entries: the listed packages that aren't stale.
export function staleAfter(stale, launcherPkgs) {
  const list = Array.isArray(stale) ? stale : [];
  const listed = new Set(Array.isArray(launcherPkgs) ? launcherPkgs : []);
  const keep = list.filter((p) => listed.has(p));
  return keep.length === list.length ? list : keep;
}
export const freshPkgs = (launcherPkgs, stale) => (Array.isArray(launcherPkgs) ? launcherPkgs : []).filter((p) => !(stale || []).includes(p));
export const isPending = (pending, pkg) => (pending || []).some((p) => p && p.pkg === pkg);
export const pendingAdd = (pending, pkg, now) => (!packageOk(pkg) || isPending(pending, pkg) ? pending || [] : [...(pending || []), { pkg, at: num(now) }].slice(-32));
export const pendingDrop = (pending, pkg) => (isPending(pending, pkg) ? pending.filter((p) => p.pkg !== pkg) : pending || []);

// A failed action's message that Android running again makes untrue: "Android isn't running" (ws240 e2e: it stayed at
// the top of the Android pages after Android was started again, until the Store was restarted). The message to keep.
export function msgAfterStart(msg, running) {
  return running && msg && !msg.ok && msg.code === 'android.notRunning' ? null : msg;
}

// One name for an app everywhere in the Store (ws240 e2e: "Bubble", the catalog's, in the messages and Updates; "Nivel",
// Android's own label, in Installed and the launcher): the installed app's own label (its launcher entry's, remembered
// for the session in `labels` so a removed app's message still names it so), else the catalog's name, else the package.
export function shownName(pkg, labels, app) {
  const own = labels && typeof labels === 'object' && typeof labels[pkg] === 'string' ? labels[pkg] : '';
  return own || (app && app.name) || pkg || '';
}
// labels after the launcher was read: every entry's name added (the same object when nothing changed)
export function labelsAfter(labels, entries) {
  const cur = labels && typeof labels === 'object' ? labels : {};
  let next = cur;
  for (const e of Array.isArray(entries) ? entries : []) {
    if (!e || !packageOk(e.pkg) || typeof e.name !== 'string' || !e.name || cur[e.pkg] === e.name) continue;
    if (next === cur) next = { ...cur };
    next[e.pkg] = e.name;
  }
  return next;
}

// The running install and removal jobs ({ pkg: { job, kind, phase, pct } }) after a batch of events, and what ended:
// { jobs, ended: [{ job, kind, pkg, repo, ok, error, file }] }. Refresh and asset events only end (their owners keep
// them); an install or removal event for a package with no job yet (started before the Store opened) adds it.
export function applyEvents(jobs, events) {
  const base = jobs && typeof jobs === 'object' ? jobs : {};
  let next = base;
  const ended = [];
  const own = () => { if (next === base) next = { ...base }; };
  for (const ev of Array.isArray(events) ? events : []) {
    if (!ev || typeof ev !== 'object') continue;
    const kind = ev.kind;
    const pumpEnd = ev.state === 'done' || ev.state === 'failed';
    if ((kind === 'install' || kind === 'remove') && packageOk(ev.pkg)) {
      if (pumpEnd) {
        if (next[ev.pkg]) { own(); delete next[ev.pkg]; }
      } else {
        const cur = next[ev.pkg] || { job: ev.job, kind, phase: kind === 'remove' ? 'waiting' : 'download', pct: 0 };
        const phase = typeof ev.phase === 'string' && PHASES_JOB[ev.phase] ? ev.phase : cur.phase;
        const pct = typeof ev.pct === 'number' && Number.isFinite(ev.pct) ? Math.max(0, Math.min(100, Math.round(ev.pct))) : phase === cur.phase ? cur.pct : 0;
        if (cur.phase !== phase || cur.pct !== pct || cur.job !== ev.job || !next[ev.pkg]) { own(); next[ev.pkg] = { job: ev.job, kind, phase, pct }; }
      }
    }
    if (pumpEnd) ended.push({ job: ev.job, kind, pkg: typeof ev.pkg === 'string' ? ev.pkg : '', repo: typeof ev.repo === 'string' ? ev.repo : '',
      ok: ev.state === 'done', error: typeof ev.error === 'string' ? ev.error : '', file: typeof ev.file === 'string' ? ev.file : '' });
  }
  return { jobs: next, ended };
}

// lord.android.store.catalog() answered no rows though a repository that is on was fetched before (repos(): updated):
// lord-server is still reading its cache (the session's first read, or another language) and says so with a "load"
// event; until then the Store shows "Loading…", not an empty catalog (ws237 e2e).
export function catalogPending(repos) {
  return Array.isArray(repos) && repos.some((r) => r && r.on && num(r.updated) > 0);
}

// Whether the Store waits for lord-server's load event: no rows yet, one is pending (catalogPending), none is awaited
// already, and none ended since the catalog was last asked for anew (a load that ends with no rows, an unreadable cache,
// shows the empty catalog instead of "Loading…" for ever; a language switch or a repository switch asks anew).
export function awaitLoad(rows, repos, awaiting, ended) {
  return !(Number(rows) > 0) && catalogPending(repos) && !awaiting && !ended;
}

// The catalog is fetched again when the last fetch is a day old (or never was), and only with a repository on.
export function refreshDue(repos, lastAt, now) {
  if (!Array.isArray(repos) || !repos.some((r) => r && r.on)) return false;
  // the commercial list never counts as "never fetched": while none is published for this machine it has no date, and
  // every page would start a refresh again
  const neverFetched = repos.some((r) => r && r.on && r.id !== COMMERCIAL && !(num(r.updated) > 0));
  return neverFetched || !(num(lastAt) > 0) || num(now) - num(lastAt) >= REFRESH_EVERY;
}
