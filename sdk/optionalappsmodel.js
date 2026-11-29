// optionalappsmodel.js — optional LordOS apps (0.8.9.6.3; docs/PACKAGES.md, "Optional LordOS apps"). Machines and
// Databases are built into the desktop like every app in apps/, but the programs they run (lord-vm, lord-vmdisplay,
// lord-sql…) are packages of their own, lordos-machines and lordos-databases, which a new system doesn't install. The
// manifest says so:
//
//   "optional": { "package": "lordos-machines", "store": "machines" }
//
// package: the Debian package of LordOS's repository that brings the app's programs; store: its card in Store → Apps
// LordOS (assets/store/lordos-apps.json). The app's index.jsx exports available(): whether those programs are there.
// Not installed, the app is left out of the launcher, the Dock and "Open With"; search offers it as "Install from the
// Store", and anything that opens it (a .lordvm folder in Files, Monitor's "Show in Machines"…) gets a notice with
// Install instead of a window.
//
// Pure rules: no `lord`, no React (node tests: server/tests/optional_apps_test.mjs). sdk/optionalapps.js applies them.

const PKG = /^lordos-[a-z0-9][a-z0-9-]{0,40}$/;
const STORE = /^[a-zA-Z][a-zA-Z0-9]{1,40}$/;

// An app's "optional" field, checked: { package, store } or null (not an optional app, or a malformed field, which
// leaves the app an ordinary one: a hand-edited manifest never hides an app it can't offer again). Only LordOS's own
// apps (apps/, built into the desktop) can be optional: an .lpk's manifest saying so is ignored.
export function optionalOf(app) {
  if (!app || app.package) return null;        // an installed .lpk is never one of LordOS's optional apps
  const o = app.optional;
  if (!o || typeof o !== 'object' || Array.isArray(o)) return null;
  if (typeof o.package !== 'string' || !PKG.test(o.package) || typeof o.store !== 'string' || !STORE.test(o.store)) return null;
  return { package: o.package, store: o.store };
}

// Whether an app is there to open. available: the app's own available() (undefined: always there). One that throws
// is not there. Only an optional app (or Studio, which declares available() alone) can be missing.
export function isPresent(app, available = app && app.available) {
  if (!app) return false;
  if (typeof available !== 'function') return true;
  try { return !!available(); } catch (e) { return false; }
}

// The optional apps that aren't installed here: what search offers from the Store. apps: the registry's apps.
export function installable(apps, present = (a) => isPresent(a)) {
  return (apps || []).filter((a) => a && !a.builtin && !a.hidden && optionalOf(a) && !present(a));
}

// What opening an app does: 'open', 'install' (an optional app whose package isn't there: the notice with Install) or
// 'off' (deactivated in Store → Installed: the notice with Activate). Installing comes first: Activate would open nothing.
export function openDecision(app, { present, off }) {
  if (!app) return 'open';
  if (optionalOf(app) && !present) return 'install';
  if (off) return 'off';
  return 'open';
}

// The Store's page for an optional app: wm.open('store', { args }) (apps/store/index.jsx args.native).
export const storeArgs = (app) => { const o = optionalOf(app); return o ? { native: o.store } : null; };

// The presence of every optional app, { id: bool }, and whether it changed since the last one (the launcher's list and
// the Dock are made again only then).
export function presence(apps, present = (a) => isPresent(a)) {
  const out = {};
  for (const a of apps || []) if (a && optionalOf(a)) out[a.id] = !!present(a);
  return out;
}
export function presenceChanged(prev, next) {
  const a = prev || {}, b = next || {};
  const keys = new Set([...Object.keys(a), ...Object.keys(b)]);
  for (const k of keys) if (!!a[k] !== !!b[k]) return true;
  return false;
}
