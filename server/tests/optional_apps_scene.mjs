// optional_apps_scene.mjs — (0.8.9.6.3) Machines and Databases as optional apps in a whole theme (docs/PACKAGES.md,
// "Optional LordOS apps"; sdk/optionalapps.js), run by tests/workspaces_test.mjs:
//   node tests/workspaces_test.mjs optional_apps_scene.mjs <default|classic|workspaces>
// With their packages missing (lord.vm.available() and lord.sql.available() false): neither is in the launcher's list
// (the Dock and Hands' open_app read the same one), search offers each as "Install from the Store", opening one makes no
// window and shows the notice with Install, which opens its Store page, a deactivated-and-missing app asks to install
// (not to activate), and their background work waits. Installed during the session (the Store's job ends with
// refreshApps): they are back in the launcher, open, and the waiting work starts once. Prints "ok <name>" or "FAIL ...".
const sdk = await import('@lordos/sdk');
const { startAppsOff } = await import('../../sdk/appsoffactions.js');
const { launcherAppsNow, refreshApps } = await import('../../sdk/apps.js');
const theme = globalThis.__themeUnderTest;
if (theme === 'default') await import('../../themes/default/index.jsx');
else if (theme === 'classic') await import('../../themes/classic/index.jsx');
else await import('../../themes/workspaces/index.jsx');
const MACHINES = (await import('../../apps/machines/manifest.json')).default;
const DATABASES = (await import('../../apps/databases/manifest.json')).default;
const flush = async () => { for (let i = 0; i < 10; i++) await new Promise((res) => setImmediate(res)); };
const check = (name, got, want) => {
  const g = JSON.stringify(got), w = JSON.stringify(want);
  console.log(g === w ? `ok ${theme}: ${name}` : `FAIL ${theme}: ${name} got ${g}, want ${w}`);
};

// the two apps as tools/build-theme.mjs registers them: the manifest, system: true, and the index.jsx's available()
let vmHere = false, sqlHere = false;
lord.vm = { available: () => vmHere, list: () => [] };
lord.sql = { available: () => sqlHere };
lord.fs = { home: () => '/home/qa', search: () => [], listAsync: async () => [], list: () => [], read: () => '', recent: () => [] };
lord.pkg = { available: () => false };
const Icon = () => null, Component = () => null;
const avail = { machines: () => !!lord.vm.available(), databases: () => !!lord.sql.available() };
const own = sdk.listApps().filter((a) => a.id !== 'machines' && a.id !== 'databases');
if (!own.some((a) => a.id === 'clock')) own.push({ id: 'clock', name: 'Clock', system: true, Icon, Component });
sdk.configureWindows({ apps: [...own, ...[MACHINES, DATABASES].map((m) => ({ ...m, system: true, Icon, Component, available: avail[m.id] }))] });
startAppsOff();

const ids = () => launcherAppsNow().map((a) => a.id);
const opened = (id) => sdk.windows.get().some((w) => w.app === id);
const noticeTitles = () => sdk.notifications.get().map((n) => n.title);
let started = 0;
sdk.whenAppInstalled('databases', () => { started++; });

// ---- a new system: neither package ----
refreshApps();
check('the manifests name their packages', [sdk.optionalOf(MACHINES), sdk.optionalOf(DATABASES)],
  [{ package: 'lordos-machines', store: 'machines' }, { package: 'lordos-databases', store: 'databases' }]);
check('not installed', [sdk.appInstalled('machines'), sdk.appInstalled('databases')], [false, false]);
check('neither is in the launcher (nor the Dock, which lists the same)', ['machines', 'databases'].filter((id) => ids().includes(id)), []);
check('the other apps are', ids().includes('files') && ids().includes('settings'), true);
check('search offers both from the Store', sdk.installableApps().map((a) => a.id).sort(), ['databases', 'machines']);
const store = (q) => (sdk.searchEverything.results(q, launcherAppsNow()).find((s) => s.id === 'store')?.items || []).map((x) => [x.key, x.subtitle]);
check('searching "machines": its Store entry, "Install from the Store"', store('machines'), [['install:machines', sdk.t('shell.optional.searchHint')]]);
check('searching "datab": Databases\' Store entry', store('datab').map((x) => x[0]), ['install:databases']);
check('no app result for them', (sdk.searchEverything.results('machines', launcherAppsNow()).find((s) => s.id === 'apps')?.items || []).map((x) => x.key), []);
check('opening Machines makes no window', [sdk.wm.open('machines', { args: { show: 'x' } }), opened('machines')], [null, false]);
await flush();
check('it says so, with Install', noticeTitles().includes(sdk.t('shell.optional.notice', { name: sdk.appName(sdk.getApp('machines')) })), true);
const n = sdk.notifications.get().find((x) => x.title === sdk.t('shell.optional.notice', { name: sdk.appName(sdk.getApp('machines')) }));
check('the notice\'s action is Install', (n?.actions || []).map((a) => a.id), ['install']);
n?.actions?.[0]?.run();
await flush();
check('Install opens Machines\' page in the Store', sdk.windows.get().find((w) => w.app === 'store')?.args?.native, 'machines');
sdk.launchApp('databases');
await flush();
check('launchApp(Databases) makes no window either', opened('databases'), false);
// deactivated as well (an older settings file): installing comes first, Activate would open nothing
sdk.settings.set({ appsOff: ['databases'] });
sdk.wm.open('databases');
await flush();
const dbName = sdk.appName(sdk.getApp('databases'));
check('deactivated and missing: the notice asks to install, not to activate',
  [noticeTitles().includes(sdk.t('shell.optional.notice', { name: dbName })), noticeTitles().includes(sdk.t('store.off.notice', { name: dbName }))], [true, false]);
// the Store's notifications denied, without a banner or under Do Not Disturb: the click still gets an answer, a short toast
const quiet = { denied: { apps: { store: { allow: false } } }, 'style None': { apps: { store: { style: 'none' } } }, 'Do Not Disturb': { dnd: true, apps: {} } };
const say = async (what, id, text) => {
  sdk.toast.set(null);
  sdk.wm.open(id);
  await flush();
  check(what, [sdk.toast.get(), opened(id)], [text, false]);
};
sdk.settings.set({ appsOff: ['clock'] });
for (const [name, notifications] of Object.entries(quiet)) {
  sdk.notifications.set([]);
  sdk.settings.set({ notifications });
  await say(`${name}: an app that isn't installed says so`, 'databases', sdk.t('shell.optional.notice', { name: dbName }));
  await say(`${name}: a deactivated one too`, 'clock', sdk.t('store.off.notice', { name: sdk.appName(sdk.getApp('clock')) }));
}
sdk.settings.set({ notifications: undefined });
await say('with the notice on the screen, no toast', 'databases', null);
sdk.toast.set(null);
sdk.settings.set({ appsOff: [] });
check('Databases\' background work waits', started, 0);
check('nothing changed: refreshing again is no change', sdk.refreshOptionalApps(), false);

// ---- the Store installs lordos-databases, then lordos-machines (its job ends with refreshApps) ----
sqlHere = true;
refreshApps();
await flush();
check('Databases is installed', [sdk.appInstalled('databases'), sdk.appInstalled('machines')], [true, false]);
check('and back in the launcher', [ids().includes('databases'), ids().includes('machines')], [true, false]);
check('its waiting work started once', started, 1);
check('search no longer offers it from the Store', sdk.installableApps().map((a) => a.id), ['machines']);
check('it opens', [sdk.wm.open('databases'), opened('databases')], ['databases', true]);
vmHere = true;
refreshApps();
await flush();
check('Machines too', [ids().includes('machines'), sdk.installableApps().length, sdk.wm.open('machines'), opened('machines')], [true, 0, 'machines', true]);
check('started only once', started, 1);

// ---- removed again: out of the launcher (its open windows are the person's to close) ----
sqlHere = false;
refreshApps();
await flush();
check('removed: out of the launcher, offered again', [ids().includes('databases'), sdk.installableApps().map((a) => a.id)], [false, ['databases']]);
