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

// How long Android usually takes to start (the bar's pace) and the most the window waits before saying it didn't.
export const BOOT = Object.freeze({ expectMs: 20000, timeoutMs: 120000 });
const PHASES = new Set(['off', 'starting', 'running', 'failed']);
// What the bridge says about the container, checked: off, starting, running, failed or unknown (no source, or junk).
export const bootPhase = (p) => (PHASES.has(p) ? p : 'unknown');

// Whether opening an app shows the loading window first. With no word from the bridge, an Android window already on
// screen means Android is up.
export function needsLoading(phase, androidWindowOpen) {
  const p = bootPhase(phase);
  if (p === 'running') return false;
  if (p === 'unknown') return !androidWindowOpen;
  return true;
}

// The loading window's state: { status: 'waiting' | 'done' | 'failed', startedAt }. Events:
//   { type: 'window' }            the app's own window showed: done (the loading window closes), even after a failure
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
    if (app && typeof installed.versionCode === 'number' && app.versionCode > installed.versionCode && c.installable) return { id: 'update', key: 'android.action.update' };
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
    if (!cur) { best.set(a.id, { ...a, alsoIn: [] }); continue; }
    const ra = rank.has(a.repo) ? rank.get(a.repo) : 99, rc = rank.has(cur.repo) ? rank.get(cur.repo) : 99;
    if (ra < rc) best.set(a.id, { ...a, alsoIn: [cur.repo, ...cur.alsoIn] });
    else cur.alsoIn.push(a.repo);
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
