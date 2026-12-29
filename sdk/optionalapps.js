// optionalapps.js — optional LordOS apps in the session (0.8.9.6.3; the rules are in optionalappsmodel.js, docs/PACKAGES.md
// "Optional LordOS apps"). Machines and Databases are part of every desktop's bundle, but their programs come in their own
// packages (lordos-machines, lordos-databases) that a new system doesn't install.
//
//   appInstalled(id)            false for an optional app whose programs aren't here (any other app: whether it exists)
//   refreshOptionalApps()       probes them again (after the Store installs or removes a package; refreshApps calls it):
//                               the launcher, the Dock and search follow
//   whenAppInstalled(id, fn)    fn() now if the app is installed, else once it is (its background work starts then)
//   installableApps()           the optional apps not installed: search's "Install from the Store"
//   offerInstall(id)            the notice "<App> is not installed" with Install, which opens its Store page
//   openStorePage(id)           that page
import { createStore } from './store.js';
import { t, appName } from './i18n.js';
import { notify, dismissNotification, onScreen } from './notify.js';
import { toast } from './clipboard.js';
import { wm, getApp, appRegistry, registeredApps } from './windows.js';
import { optionalOf, isPresent, installable, storeArgs, presence, presenceChanged } from './optionalappsmodel.js';

// { id: installed } of the optional apps, as last probed
export const optionalPresence = createStore({});
let probed = false;

export function refreshOptionalApps() {
  const next = presence(registeredApps());
  probed = true;
  if (!presenceChanged(optionalPresence.get(), next)) return false;
  optionalPresence.set(next);
  appRegistry.set((v) => v + 1);            // the launcher's list (apps.js launcherList), the Dock and search are made again
  return true;
}

export function appInstalled(id) {
  const a = getApp(id);
  if (!a) return false;
  if (!optionalOf(a)) return true;
  // before the first probe (refreshApps, at the shell's first list) the app is asked directly: no store changes here,
  // since this may run while something renders (search's results)
  const p = optionalPresence.get();
  return probed && id in p ? !!p[id] : isPresent(a);
}

export function whenAppInstalled(id, fn) {
  if (appInstalled(id)) { fn(); return () => {}; }
  let done = false;
  const off = optionalPresence.subscribe(() => {
    if (done || !appInstalled(id)) return;
    done = true;
    off();
    fn();
  });
  return off;
}

export const installableApps = () => installable(registeredApps(), (a) => appInstalled(a.id));

export function openStorePage(id) {
  const args = storeArgs(getApp(id));
  if (args) wm.open('store', { args });
}

// The notice shown instead of opening an optional app that isn't installed (apps/appsoffactions.js's gate asks here)
const shown = new Map();
export function offerInstall(id) {
  const a = getApp(id);
  if (!a || !optionalOf(a)) return;
  if (shown.has(id)) dismissNotification(shown.get(id));
  const name = appName(a);
  const nid = notify({
    app: 'store', title: t('shell.optional.notice', { name }), body: t('shell.optional.noticeBody'), sound: false, timeout: 8000,
    actions: [{ id: 'install', label: t('shell.optional.install'), primary: true, run: () => openStorePage(id) }],
    onClose: () => shown.delete(id),
  });
  if (nid) shown.set(id, nid);
  if (!onScreen(nid)) toast.set(t('shell.optional.notice', { name }));      // the Store's notices are off: the click still gets an answer
}
