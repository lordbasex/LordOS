// gtk_menus_model_test.mjs — a GTK app's menus in LordOS's menu bar (sdk/gtkmenusmodel.js): the curated
// map is clean, every action and shortcut it names is in lord-server's closed tables (server/src/hw/gtkmenu.h), every
// label is in every language's catalog, and the checker drops what doesn't fit. Run: node tests/gtk_menus_model_test.mjs
import { readFileSync, readdirSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const repo = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..');
const M = await import(path.join(repo, 'sdk/gtkmenusmodel.js'));
let ok = 0, bad = 0;
const check = (name, c) => { if (c) ok++; else { bad++; console.log(`FAIL ${name}`); } };

const header = readFileSync(path.join(repo, 'server/src/hw/gtkmenu.h'), 'utf8');
const cKeys = new Set([...header.matchAll(/\{ "([A-Za-z]+)", [^}]*KEY_/g)].map((m) => m[1]));
const cActions = new Set([...header.matchAll(/\{ "([A-Za-z0-9.]+)", "([a-z-]+)" \}/g)].map((m) => `${m[1]} ${m[2]}`));

check('the shortcut names are lord-server\'s, both ways', cKeys.size === M.SHORTCUT_NAMES.length && M.SHORTCUT_NAMES.every((k) => cKeys.has(k)));
const ephy = M.gtkMenusFor('org.gnome.Epiphany');
check('GNOME Web has menus', Array.isArray(ephy) && ephy.length === 5);
check('the map is already clean', JSON.stringify(M.cleanAppMenus(M.APP_MENUS)) === JSON.stringify(M.APP_MENUS));
const rows = Object.entries(M.APP_MENUS).flatMap(([app, ms]) => ms.flatMap((m) => m.items.filter((x) => x !== '-').map((x) => ({ app, ...x }))));
check('every action is in gtkmenu.h for its app', rows.filter((r) => r.action).every((r) => cActions.has(`${r.app} ${r.action}`)));
check('every action in gtkmenu.h is used', [...cActions].every((a) => rows.some((r) => r.action && `${r.app} ${r.action}` === a)));
// every action row against the app's own description (org.gtk.Actions.DescribeAll, tests/data/gtkmenu/<app>.json):
// it must exist, take no parameter (Activate sends none) and not be one only a notification may run (QA ws231: GNOME
// Web's app.show-downloads from the menu bar crashed it)
const described = (app) => { try { return JSON.parse(readFileSync(path.join(repo, 'server/tests/data/gtkmenu', `${app}.json`), 'utf8')); } catch { return null; } };
const actionProblem = (app, action) => {
  const d = described(app);
  if (!d || d.app !== app) return 'no DescribeAll for the app';
  const a = d.actions[action];
  if (!Array.isArray(a)) return 'not one of its actions';
  if (a[1] !== '') return `takes a parameter (${a[1]})`;
  if (d.notificationOnly && Object.hasOwn(d.notificationOnly, action)) return 'a notification\'s action';
  return null;
};
for (const a of cActions) {
  const [app, action] = a.split(' ');
  const why = actionProblem(app, action);
  check(`gtkmenu.h ${a}: ${why || 'ok'}`, why === null);
}
check('the audit refuses a row with a parameter', actionProblem('org.gnome.Epiphany', 'launch-app') === 'takes a parameter (s)');
check('the audit refuses a notification\'s action', actionProblem('org.gnome.Epiphany', 'show-downloads') === 'a notification\'s action');
check('the audit refuses an unknown action or app', actionProblem('org.gnome.Epiphany', 'nope') !== null && actionProblem('org.example.X', 'new-window') !== null);
check('Downloads is Ctrl+Shift+Y now', rows.some((r) => r.key === 'downloads' && r.shortcut === 'showDownloads' && !r.action));
check('every row has a hint or none, never an empty one', rows.every((r) => M.HINTS[r.key] === undefined || M.HINTS[r.key].length > 0));
check('an unknown app has none', M.gtkMenusFor('org.example.Nothing') === null && M.gtkMenusFor('__proto__') === null && M.gtkMenusFor(undefined) === null);

// the checker
const dirty = { 'org.gnome.Epiphany': [{ key: 'file', items: ['-', { key: 'a', action: 'new-window' }, '-', '-', { key: 'b', action: 'app.quit' },
  { key: 'c', shortcut: 'rm-rf' }, { key: 'd', shortcut: 'copy', action: 'quit' }, { key: 'e', shortcut: 'copy' }, '-'] }],
  'not an id': [{ key: 'x', items: [{ key: 'y', shortcut: 'copy' }] }], 'org.x.Empty': [{ key: 'z', items: ['-'] }] };
const c = M.cleanAppMenus(dirty);
check('the checker keeps only good rows, tidied', JSON.stringify(c) === JSON.stringify({ 'org.gnome.Epiphany': [{ key: 'file',
  items: [{ key: 'a', action: 'new-window' }, '-', { key: 'e', shortcut: 'copy' }] }] }));
check('the checker refuses junk', JSON.stringify(M.cleanAppMenus(null)) === '{}' && JSON.stringify(M.cleanAppMenus([])) === '{}');

// the switch: on by default (0.8.10), off only when the person turns it off
check('on by default', M.gtkMenusOn({}) === true && M.gtkMenusOn(null) === true && M.gtkMenusOn({ gtkAppMenus: true }) === true);
check('off when turned off', M.gtkMenusOn({ gtkAppMenus: false }) === false);
const settingsSrc = readFileSync(path.join(repo, 'sdk/settings.js'), 'utf8');
check('settings.js: the default is on', /\n\s*gtkAppMenus: true,/.test(settingsSrc));

// only a theme whose window menu opens from a menu bar (Flow) shows them, by its theme.json
const themeJson = (id) => JSON.parse(readFileSync(path.join(repo, 'themes', id, 'theme.json'), 'utf8'));
check('Flow shows them', M.gtkMenusTheme(themeJson('default')) === true);
for (const id of ['classic', 'luna', 'workspaces']) check(`${id} doesn't`, M.gtkMenusTheme(themeJson(id)) === false);
check('a theme that says nothing doesn\'t', M.gtkMenusTheme({}) === false && M.gtkMenusTheme(null) === false);
check('menuBar without "windowMenu" in supports doesn\'t', M.gtkMenusTheme({ supports: [], windowMenu: { opener: ['menuBar'] } }) === false);

// which windows get them
const web = { appId: 'org.gnome.Epiphany' };
check('GNOME Web\'s window', JSON.stringify(M.menusForWindow(web)) === JSON.stringify(ephy));
for (const k of ['x11', 'pkg', 'web', 'notice']) check(`not a ${k} window`, M.menusForWindow({ ...web, [k]: true }) === null);
check('not an isolated app\'s own window', M.menusForWindow({ ...web, own: 'files' }) === null);
check('no args, none', M.menusForWindow(null) === null && M.menusForWindow({}) === null);
const fp = M.menusForWindow({ ...web, flatpak: true });
const fpRows = fp.flatMap((m) => m.items);
check('a Flatpak window keeps only shortcut rows', fpRows.length > 0 && fpRows.every((x) => x === '-' || (x.shortcut && !x.action)));
check('a Flatpak window: separators tidy', fp.every((m) => m.items[0] !== '-' && m.items[m.items.length - 1] !== '-' &&
  m.items.every((x, i) => !(x === '-' && m.items[i + 1] === '-'))));
check('a Flatpak window keeps Edit whole', JSON.stringify(fp.find((m) => m.key === 'edit').items.filter((x) => x !== '-').map((x) => x.key)) ===
  JSON.stringify(['undo', 'redo', 'cut', 'copy', 'paste', 'selectAll', 'find']));

// the switch's label in every catalog
for (const l of readdirSync(path.join(repo, 'assets/locales'))) {
  const cat = JSON.parse(readFileSync(path.join(repo, 'assets/locales', l, 'settings.json'), 'utf8'));
  check(`${l}: the switch's label and hint`, typeof cat['dock.gtkMenus.label'] === 'string' && typeof cat['dock.gtkMenus.footer'] === 'string');
}

// labels in every catalog
const langs = readdirSync(path.join(repo, 'assets/locales'));
const keys = new Set();
for (const ms of Object.values(M.APP_MENUS)) for (const m of ms) { keys.add(M.menuLabelKey(m.key)); for (const it of m.items) if (it !== '-') keys.add(M.itemLabelKey(it.key)); }
for (const l of langs) {
  const cat = JSON.parse(readFileSync(path.join(repo, 'assets/locales', l, 'shell.json'), 'utf8'));
  const missing = [...keys].filter((k) => typeof cat[k.replace(/^shell\./, '')] !== 'string');
  check(`${l}: every label (${missing.join(', ')})`, missing.length === 0);
}

console.log(`gtk-menus-model-test: ${ok} ok, ${bad} failed`);
process.exit(bad ? 1 : 0);
