// app_search_scene.mjs — (QA round 14 SR-1) an app is found by its name in the person's language, its English name and
// the catalogs' words for it (shell.spotlight.keywords.<id>), in the system search (sdk/spotlight.js searchEverything)
// and in a launcher grid's filter (sdk/apps.js appMatchesQuery: Flow's Launchpad, Cube's launcher), over a whole theme
// with the real catalogs (assets/locales). Run by tests/workspaces_test.mjs:
//   node tests/workspaces_test.mjs app_search_scene.mjs <default|classic|workspaces>
// "correo" in Spanish found nothing before (SR-1), nor "maquinas" for Máquinas (Round 15, LS-1). The themes' own launcher
// filter (Flow's Launchpad, Cube's launcher, in LordOS-themes-official) is checked as it is written there: the entry's
// texts lower-cased, `keywords` among them. Also the name a question about a permission gives a program (sdk/hardware.jsx). Prints "ok <name>" or "FAIL <name> <detail>".
const fs = await import('node:fs');
const path = await import('node:path');
const sdk = await import('@lordos/sdk');
const { launcherAppsNow, appMatchesQuery } = await import('../../sdk/apps.js');
const { searchEverything } = await import('../../sdk/spotlight.js');
const theme = globalThis.__themeUnderTest;
if (theme === 'default') await import('../../themes/default/index.jsx');
else if (theme === 'classic') await import('../../themes/classic/index.jsx');
else await import('../../themes/workspaces/index.jsx');
const check = (name, got, want) => {
  const g = JSON.stringify(got), w = JSON.stringify(want);
  console.log(g === w ? `ok ${theme}: ${name}` : `FAIL ${theme}: ${name} got ${g}, want ${w}`);
};

// the real catalogs (run from server/, as tests/run_suites.sh does)
const LOCALES = path.resolve(process.cwd(), '..', 'assets', 'locales');
lord.locale.catalog = (lang, ns) => { try { return fs.readFileSync(path.join(LOCALES, lang, `${ns}.json`), 'utf8'); } catch (e) { return null; } };
lord.locale.languages = () => fs.readdirSync(LOCALES);
sdk.reloadCatalogs();
lord.fs = { home: () => '/home/qa', search: () => [], listAsync: async () => [], list: () => [], read: () => '', recent: () => [] };

// every native app as tools/build-theme.mjs registers it (its manifest, system: true)
const APPS = path.resolve(process.cwd(), '..', 'apps');
const Icon = () => null, Component = () => null;
const manifests = fs.readdirSync(APPS).filter((d) => fs.existsSync(path.join(APPS, d, 'manifest.json')))
  .map((d) => JSON.parse(fs.readFileSync(path.join(APPS, d, 'manifest.json'), 'utf8')))
  .filter((m) => !m.live);
// Machines and Databases with their packages installed (sdk/optionalapps.js)
sdk.configureWindows({ apps: manifests.map((m) => ({ ...m, system: true, Icon, Component, ...(m.id === 'machines' || m.id === 'databases' ? { available: () => true } : {}) })) });

const firstApp = (q) => {
  const s = searchEverything.results(q, launcherAppsNow()).find((x) => x.id === 'apps');
  return s && s.items[0] ? s.items[0].key : null;
};
const grid = (q) => launcherAppsNow().filter((a) => appMatchesQuery(a, q)).map((a) => a.id);
const inGrid = (q, id) => grid(q).includes(id);
// themes/default/components/Launchpad.jsx and themes/cube/components/Launcher.jsx, as written there
const themeMatch = (a, query) => { const q = query.trim().toLowerCase(); return [sdk.appName(a), a.name, a.id, a.genericName, a.keywords, a.comment].some((v) => v && String(v).toLowerCase().includes(q)); };
const themeGrid = (q) => launcherAppsNow().filter((a) => themeMatch(a, q)).map((a) => a.id);
const inThemeGrid = (q, id) => themeGrid(q).includes(id);

sdk.setLanguage('es');
check('es: "correo" finds Mail first', firstApp('correo'), 'app:mail');
check('es: "Correo" (capital) finds Mail first', firstApp('Correo'), 'app:mail');
check('es: "email" (English word) finds Mail first', firstApp('email'), 'app:mail');
check('es: "mail" finds Mail first', firstApp('mail'), 'app:mail');
check('es: "configuracion" (no accent) finds Settings first', firstApp('configuracion'), 'app:settings');
check('es: "configuración" finds Settings first', firstApp('configuración'), 'app:settings');
check('es: "preferencias" finds Settings first', firstApp('preferencias'), 'app:settings');
check('es: "ajustes" finds Settings first', firstApp('ajustes'), 'app:settings');
check('es: "archivos" finds Files first', firstApp('archivos'), 'app:files');
check('es: "explorador" finds Files first', firstApp('explorador'), 'app:files');
check('es: "agenda" finds Contacts or Calendar first', ['app:contacts', 'app:calendar'].includes(firstApp('agenda')), true);
check('es: "tareas" finds Reminders or Monitor first', ['app:reminders', 'app:monitor'].includes(firstApp('tareas')), true);
check('es: "settings" (English name) finds Settings first', firstApp('settings'), 'app:settings');
check('es: "text editor" (English name) finds the editor first', firstApp('text editor'), 'app:editor');
check('es grid: "correo" shows Mail', inGrid('correo', 'mail'), true);
check('es grid: "correo" shows nothing else', grid('correo'), ['mail']);
check('es grid: "configuracion" shows Settings', inGrid('configuracion', 'settings'), true);
check('es grid: "calendario" shows Calendar', inGrid('calendario', 'calendar'), true);
check('es grid: "contactos" shows Contacts', inGrid('contactos', 'contacts'), true);
check('es grid: "zzqx" shows nothing', grid('zzqx'), []);
check('es: "maquinas" (no accent) finds Machines first', firstApp('maquinas'), 'app:machines');
check('es: "MÁQUINAS" finds Machines first', firstApp('MÁQUINAS'), 'app:machines');
check('es: "camara" finds Camera first', firstApp('camara'), 'app:camera');
check('es grid: "maquinas" shows Machines', inGrid('maquinas', 'machines'), true);
check('es grid: "Máquinas" shows Machines', inGrid('Máquinas', 'machines'), true);
check('es theme launcher: "maquinas" shows Machines', inThemeGrid('maquinas', 'machines'), true);
check('es theme launcher: "MAQUINAS" shows Machines', inThemeGrid('MAQUINAS', 'machines'), true);
check('es theme launcher: "máquinas" shows Machines', inThemeGrid('máquinas', 'machines'), true);
check('es theme launcher: "correo" shows Mail', inThemeGrid('correo', 'mail'), true);
check('es theme launcher: "correo" shows nothing else', themeGrid('correo'), ['mail']);
check('es theme launcher: "configuracion" shows Settings', inThemeGrid('configuracion', 'settings'), true);
check('es theme launcher: "email" shows Mail', inThemeGrid('email', 'mail'), true);
check('es theme launcher: "zzqx" shows nothing', themeGrid('zzqx'), []);

sdk.setLanguage('pt');
check('pt: "correio" finds Mail first', firstApp('correio'), 'app:mail');
check('pt: "e-mail" finds Mail first', firstApp('e-mail'), 'app:mail');
check('pt: "configuracoes" finds Settings first', firstApp('configuracoes'), 'app:settings');
check('pt: "arquivos" finds Files first', firstApp('arquivos'), 'app:files');
check('pt grid: "correio" shows Mail', inGrid('correio', 'mail'), true);
check('pt theme launcher: "correio" shows Mail', inThemeGrid('correio', 'mail'), true);
check('pt theme launcher: "camera" shows Camera (Câmera)', inThemeGrid('camera', 'camera'), true);
check('pt theme launcher: "senhas" shows Passwords', inThemeGrid('senhas', 'passwords'), true);

sdk.setLanguage('en');
check('en: "email" finds Mail first', firstApp('email'), 'app:mail');
check('en: "preferences" finds Settings first', firstApp('preferences'), 'app:settings');
check('en: "webcam" finds Camera first', firstApp('webcam'), 'app:camera');
check('en grid: "correo" (another language\'s word) shows nothing', grid('correo'), []);

sdk.setLanguage('fr');
check('fr: "courriel" finds Mail first', firstApp('courriel'), 'app:mail');
check('fr: "parametres" finds Settings first', firstApp('parametres'), 'app:settings');
check('fr theme launcher: "reglages" shows Settings (Réglages)', inThemeGrid('reglages', 'settings'), true);
check('fr theme launcher: "editeur" shows the editor (Éditeur de texte)', inThemeGrid('editeur', 'editor'), true);

sdk.setLanguage('de');
check('de: "e-mail" finds Mail first', firstApp('e-mail'), 'app:mail');
check('de: "einstellungen" finds Settings first', firstApp('einstellungen'), 'app:settings');
check('de theme launcher: "passworter" shows Passwords (Passwörter)', inThemeGrid('passworter', 'passwords'), true);

sdk.setLanguage('ja');
check('ja: "メール" finds Mail first', firstApp('メール'), 'app:mail');
check('ja: "設定" finds Settings first', firstApp('設定'), 'app:settings');

// a Linux app's short label (menu bar, Dock): never the last word of a reverse-DNS id when the window class names it
const short = (name, desktopId, wmClass = '', nameC = name) => sdk.shortAppName({ name, nameC, desktopId, wmClass });
check('short name: OBS Studio is not "Studio"', short('OBS Studio', 'com.obsproject.Studio', 'obs'), 'OBS');
check('short name: Chromium without its description', short('Navegador web Chromium', 'chromium', 'chromium', 'Chromium Web Browser'), 'Chromium');
check('short name: Chrome, by either of its entries', [short('Google Chrome', 'google-chrome', 'Google-chrome'), short('Google Chrome', 'com.google.Chrome', 'Google-chrome')], ['Google Chrome', 'Google Chrome']);
check('short name: a reverse-DNS id with no class', short('Firefox Web Browser', 'org.mozilla.firefox'), 'Firefox');
check('short name: a real translation stays', short('Archivos', 'org.gnome.Nautilus', '', 'Files'), 'Archivos');

// ---- who asks for a permission: the system's entry with exactly that id, and nothing else ----
// The home folder's entries (user: true) and the window class are what any program writes; the list is sorted by name.
const { castAppName, castEvent } = await import('../../sdk/screencast.jsx');
const { linuxAppOf, flatpakAppOf, linuxAppFor } = await import('../../sdk/apps.js');
const { notifications } = await import('../../sdk/notify.js');
const entry = (id, name, more = {}) => ({ id, name, wmClass: '', icon: '', comment: '', categories: '', user: false, terminal: false, ...more });
lord.apps = { ...lord.apps, linux: () => [
  entry('a-forged', 'Google Chrome', { user: true, wmClass: 'recorder' }), entry('b.forged.recorder', 'Google Chrome'), entry('c-forged', 'Google Chrome', { wmClass: 'recorder' }),
  entry('google-chrome', 'Google Chrome', { user: true }), entry('recorder', 'Screen Recorder'), entry('com.obsproject.Studio', 'OBS Studio', { wmClass: 'obs' }),
], flatpak: () => [entry('org.forged.App', 'Firefox', { wmClass: 'org.example.Real' }), entry('org.example.Real', 'Real')] };
sdk.setLanguage('en');
sdk.refreshApps?.();
const named = (who) => castAppName({ who });
check('asker: the exact entry, not one with its id as a window class or an ending', named('desktop:recorder'), 'Screen Recorder');
check('asker: its whole name', named('desktop:com.obsproject.Studio'), 'OBS Studio');
check('asker: no entry of the home folder, though its id is that one: the id', [named('desktop:google-chrome'), linuxAppOf('google-chrome')], ['google-chrome', null]);
check('asker: nor by the end of an id, by a class or by its capitals', ['Studio', 'obs', 'Recorder'].map((x) => linuxAppOf(x)), [null, null, null]);
check('asker: a window still finds its app by its class', linuxAppFor('obs')?.desktopId, 'com.obsproject.Studio');
check('asker: a Flatpak app by its own export', [named('flatpak:org.example.Real'), flatpakAppOf('org.example.Real')?.name, flatpakAppOf('org.example.real')], ['Real \u00b7 org.example.Real', 'Real', null]);
// two refused programs that take turns: one notice each
const before = notifications.get().length;
for (const who of ['desktop:recorder', 'desktop:com.obsproject.Studio', 'desktop:recorder', 'desktop:com.obsproject.Studio']) castEvent('portal-cast-refused', { who });
check('refused: one notice for each program', notifications.get().length - before, 2);
