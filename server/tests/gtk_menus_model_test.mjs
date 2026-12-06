// gtk_menus_model_test.mjs — (prototype) a GTK app's menus in LordOS's menu bar (sdk/gtkmenusmodel.js): the curated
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
