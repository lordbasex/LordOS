// settings_menu_test.mjs — Settings' menus (apps/settings/menumodel.js, docs/SETTINGS-MENUS.md): every section has its
// icon and every row its page, its icon and its name in every UI language; the row a place, a link, a visit and a search
// open; and every link to a section with a menu, anywhere in LordOS, names a row that is there.
//   node tests/settings_menu_test.mjs        (from server/; run_suites.sh runs it when node exists)
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { MENUS, SECTION_ICON, sectionIcon, hasMenu, menuOf, menuRows, rowOf, rowNever, linkPlace, visitOf } from '../../apps/settings/menumodel.js';
import { PRIVACY_ROWS, privacyRow, privacyExtras, privacySlots } from '../../apps/settings/privacymodel.js';
import { HANDS_PAGES } from '../../apps/settings/handspagemodel.js';
import { SECTION_KEYS, ROW_KEYS } from '../../apps/settings/searchkeys.js';
import { foldSearch, rowWords, searchPlace, sectionWords } from '../../apps/settings/searchmodel.js';
import { SETTINGS_GROUPS } from '../../apps/settings/skinmodel.js';

const root = path.join(path.dirname(fileURLToPath(import.meta.url)), '..', '..');
let n = 0, bad = 0;
const ok = (name, v) => { n++; if (!v) { bad++; console.log(`✗ ${name}`); } };
const eq = (name, a, b) => ok(`${name}: ${JSON.stringify(a)} (want ${JSON.stringify(b)})`, JSON.stringify(a) === JSON.stringify(b));
const read = (p) => fs.readFileSync(path.join(root, p), 'utf8');

// ---- the main column ----
const index = read('apps/settings/index.jsx');
const groups = /const GROUPS = \[([\s\S]*?)\n\];/.exec(index)[1].trim().split('\n').map((l) => [...l.matchAll(/\['([a-z]+)', [A-Za-z]+/g)].map((m) => m[1]));
const sections = groups.flat();
eq('a name for each group of the main column', groups.length, SETTINGS_GROUPS.length);
for (const id of sections) ok(`${id} has an icon of its own (menumodel.js SECTION_ICON)`, Object.prototype.hasOwnProperty.call(SECTION_ICON, id));
eq('one without an entry gets the gear', [sectionIcon('nope'), sectionIcon('constructor'), sectionIcon(undefined)], ['gear', 'gear', 'gear']);
const icon = (name) => { try { const s = read(`assets/symbols/${name}-symbolic.svg`); return /^<svg [^>]*viewBox="0 0 24 24"[^>]*stroke-width="1.8"/.test(s) && !/<(script|image|use|style|text|foreignObject)|href|url\(/i.test(s); } catch (e) { return false; } };
for (const [id, name] of [...Object.entries(SECTION_ICON), ['(none)', 'gear'], ['(extra)', 'info']]) ok(`${id}: the icon ${name}`, icon(name));
ok('the icons go in the package', /cp -r [^\n]*\bassets\/symbols\b[^\n]*"\$L\/assets\/"/.test(read('tools/iso/mkdeb.sh')));

// ---- the menus ----
for (const [section, m] of Object.entries(MENUS)) {
  const rows = menuRows(section);
  ok(`${section} is a section`, sections.includes(section));
  ok(`${section}: a row's id is a place of its own`, rows.every((r) => /^[a-z]+(\/[a-z]+)?$/.test(r.id)) && new Set(rows.map((r) => r.id)).size === rows.length);
  ok(`${section}: its home is one of its rows`, !m.home || rows.some((r) => r.id === m.home));
  ok(`${section}: only an overview has no name over it`, m.groups.every((g) => g.title || (g.rows.length === 1 && g.rows[0].id === m.home)));
  for (const r of rows) ok(`${section}/${r.id}: the icon ${r.icon}`, icon(r.icon));
  eq(`${section}: the search knows every row`, Object.keys(ROW_KEYS[section] || {}), rows.map((r) => r.id));
  ok(`${section}: what a row is found by, the section is found by`, Object.values(ROW_KEYS[section]).flat().every((k) => SECTION_KEYS[section].includes(k)));
}
eq('Privacy: every row has its page', Object.keys(PRIVACY_ROWS).sort(), menuRows('privacy').map((r) => r.id).sort());
eq('Hands: its pages are the last group, never an agent\'s, and the only one', MENUS.ai.groups.filter((g) => g.never).map((g) => g.rows.map((r) => r.id)), [HANDS_PAGES.map((p) => `hands/${p}`)]);
// every permission an app can declare has a row (sdk/privacy.js PERMISSIONS), but the ones Privacy never listed
const permsShown = Object.values(PRIVACY_ROWS).flatMap((r) => r.perms);
eq('Privacy: the permissions it lists', [...permsShown].sort(), ['apps', 'bluetooth', 'camera', 'clipboard', 'files', 'idle', 'listen', 'microphone', 'network', 'notifications', 'screen', 'shortcuts', 'status-item', 'usb', 'vr']);
eq('Privacy: the screen-sharing API\'s two', Object.values(PRIVACY_ROWS).map((r) => r.share).filter(Boolean), ['screen-share', 'remote-input']);

// what another part registers in Privacy
const X = () => null;
const reg = [...read('apps/monitor/index.jsx').matchAll(/registerPrivacySection\(\{ id: '([a-z]+)', row: '([a-z]+)'/g)].map((m) => ({ id: m[1], row: m[2], Component: X }));
eq('the Monitor\'s sections and their rows', reg.map((r) => [r.id, r.row]), [['monitor', 'activity'], ['firewall', 'network'], ['fwrules', 'rules'], ['blocklists', 'blocklists']]);
ok('each one is drawn by one row and none is left over', reg.every((r) => menuRows('privacy').filter((m) => privacySlots(reg, m.id).some((s) => s.id === r.id)).length === 1) && privacyExtras(reg).length === 0);
for (const r of menuRows('privacy').filter((x) => x.slot)) ok(`${r.id} has a section registered for it`, reg.some((x) => x.row === r.id));
const extra = privacyExtras([...reg, { id: 'other', Component: X }, { id: 'odd', row: 'nope', group: 'things', icon: 'eye', label: 'a.b', Component: X }]);
eq('a section that names no row gets one of its own', extra.map(({ Component, ...x }) => x), [{ id: 'other', icon: 'info' }, { id: 'odd', group: 'things', icon: 'eye', label: 'a.b' }]);
eq('… and that row draws it', privacySlots([{ id: 'odd', row: 'nope', Component: X }], 'odd').length, 1);
ok('a row is asked for by its own name only', privacyRow('constructor') === null && privacyRow('__proto__') === null && privacyRow(null) === null);

// the scene that walks the rows in the real window (settings_menus_scene) has them all ("vr" only shows with a headset)
{
  const drv = read('server/tests/settings_menus_scene/driver.js');
  const pairs = (name) => [...new RegExp(`const ${name} = (\\[\\[.*\\]\\]);`).exec(drv)[1].matchAll(/\['([a-z/]+)', '([^']+)'\]/g)].map((m) => [m[1], m[2]]);
  eq('the scene has AI\'s rows', [...pairs('AI'), ...pairs('HANDS')], menuRows('ai').map((r) => [r.id, r.label]));
  for (const [s, name] of [['cloud', 'CLOUD'], ['network', 'NET'], ['sharing', 'SHARE']]) eq(`the scene has the rows of ${s}`, pairs(name), menuRows(s).map((r) => [r.id, r.label]));
  eq('the scene has Privacy\'s rows', pairs('PRIV'), menuRows('privacy').filter((r) => r.id !== 'vr').map((r) => [r.id, r.label]));
}

// ---- places ----
const all = (s) => menuOf(s).groups;
const without = (s, id) => all(s).map((g) => ({ ...g, rows: g.rows.filter((r) => r.id !== id) }));
eq('a place shows its row', [rowOf('ai', all('ai'), 'voice'), rowOf('privacy', all('privacy'), 'camera')], ['voice', 'camera']);
eq('no place: AI\'s overview; Privacy\'s first row', [rowOf('ai', all('ai'), null), rowOf('privacy', all('privacy'), null)], ['overview', 'screen']);
eq('no place: the row used last, only where there is no overview', [rowOf('ai', all('ai'), null, 'voice'), rowOf('privacy', all('privacy'), null, 'usb')], ['overview', 'usb']);
eq('a row that isn\'t there now', [rowOf('privacy', without('privacy', 'vr'), 'vr'), rowOf('privacy', without('privacy', 'vr'), 'nope', 'vr'), rowOf('privacy', [], 'camera')], ['screen', 'screen', null]);
ok('Hands\' rows are never an agent\'s, the others are not marked', HANDS_PAGES.every((p) => rowNever(all('ai'), `hands/${p}`)) && !rowNever(all('ai'), 'voice') && !rowNever(all('ai'), null));
eq('a link\'s page', [linkPlace('privacy', 'camera'), linkPlace('ai', 'hands'), linkPlace('ai', 'hands/alma'), linkPlace('ai', 'img')], ['camera', 'hands', 'hands/alma', 'img']);
eq('the person\'s own: an account, an interface', [linkPlace('cloud', 'c0a1b2c3d'), linkPlace('network', 'if:enp5s0'), linkPlace('network', 'if:wlan0.100'), linkPlace('network', 'vpn')], ['c0a1b2c3d', 'if:enp5s0', 'if:wlan0.100', 'vpn']);
eq('… and what isn\'t', [linkPlace('cloud', 'c0a1b2c'), linkPlace('cloud', 'if:enp5s0'), linkPlace('network', 'if:'), linkPlace('network', 'if:a/b'), linkPlace('network', 'if:sixteen-letters!'), linkPlace('sharing', 'c0a1b2c3d')], [null, null, null, null, null, null]);
eq('a page that isn\'t one', [linkPlace('privacy', 'hands'), linkPlace('privacy', '../x'), linkPlace('ai', 'constructor'), linkPlace('ai', ['voice']), linkPlace('ai', undefined), linkPlace('sound', 'camera'), linkPlace('__proto__', 'x')], [null, null, null, null, null, null, null]);
ok('a section without a menu', !hasMenu('sound') && !hasMenu('constructor') && menuRows('sound').length === 0);
eq('one visit for a section and the row it opens on', [visitOf('ai', true, 'overview', null), visitOf('ai', true, 'overview', 'overview'), visitOf('privacy', true, 'screen', null), visitOf('privacy', true, 'screen', 'screen')], [null, null, 'screen', 'screen']);
eq('a narrow window: the menu and each row are visits', [visitOf('ai', false, 'overview', null), visitOf('ai', false, 'overview', 'overview'), visitOf('privacy', false, 'camera', 'camera')], [null, 'overview', 'camera']);

// ---- every link to a section with a menu ----
// [file, what it names]: a literal, or the choice as it is written. A new link has to be added here with the row it is for.
const WANT = {
  privacy: {
    'apps/monitor/Network.jsx': ["'rules'", "'blocklists'", "'blocklists'", "'activity'"],
    'apps/machines/settingswin.jsx': ["'shortcuts'"],
    'apps/machines/configure.jsx': ["'rules'"],
    'apps/screenshots/index.jsx': ['refusalRow(why.code)'],
    'sdk/sourcepicker.jsx': ['row'],
    'sdk/firewallnotice.js': ["'network'"],
    'sdk/hardware.jsx': ["'screen'"],              // the notice that a program may not share the screen
    'sdk/netstatus.jsx': ["'blocklists'"],
    'sdk/capturestatus.jsx': ["rows.some((r) => r.camera) ? 'camera' : 'microphone'"],
  },
  ai: {
    'apps/monitor/Describe.jsx': ["'sentinela'"],
    'apps/monitor/Gpu.jsx': [null],                 // "Local AI": the overview
    'apps/monitor/GpuView.jsx': [null],
    'apps/files/imageactions.js': ["'img'"],
    'sdk/sentinela.js': ["'sentinela'", "'sentinela'"],
  },
};
Object.assign(WANT, {
  cloud: {
    'apps/files/index.jsx': ['p.id', 'waitAcc.id', 'it.id', 'it.id'],     // an account's id
    'sdk/cloudstatus.jsx': ['page'],
  },
  network: {
    'apps/passwords/Detail.jsx': ["'vpn'"],
    'sdk/deskwidgets.jsx': ["'vpn'"],
    'themes/default/components/ControlCenter.jsx': [null, "'vpn'"],
    'themes/cube/components/ControlCenter.jsx': [null, "'vpn'"],
  },
  sharing: { 'sdk/fileshare.js': ["'folders'"], 'sdk/remote.js': ["'people'"] },
});
const got = { privacy: {}, ai: {}, cloud: {}, network: {}, sharing: {} };
const walk = (d) => { for (const e of fs.readdirSync(path.join(root, d), { withFileTypes: true })) {
  const p = `${d}/${e.name}`;
  if (e.isDirectory()) { if (e.name !== 'node_modules' && p !== 'apps/settings') walk(p); continue; }
  if (!/\.(jsx?|mjs)$/.test(e.name) || /\.bundle\.js$/.test(e.name)) continue;
  for (const m of read(p).matchAll(/open\('settings',\s*\{\s*args:\s*\{(.*?)\}\s*\}/gs)) {
    const sec = /\bsection: ('[a-z]*'|[^,}]+)/.exec(m[1]);
    ok(`${p}: a link to Settings names its section: {${m[1]}}`, !!sec || /\bsection\b/.test(m[1]));
    const id = sec && /^'([a-z]+)'$/.exec(sec[1])?.[1];
    if (id) ok(`${p}: "${id}" is a section`, sections.includes(id) || id === 'themes');
    if (!hasMenu(id)) continue;
    const pg = /\bpage: ((?:'[^']*'|[^,'])+?)(?:, (?:nonce|alert|sheet)\b|\s*$)/.exec(m[1]) || /\b(page)(?=,|\s*$)/.exec(m[1]);
    (got[id][p] = got[id][p] || []).push(pg ? pg[1].trim() : null);
  }
} };
for (const d of ['apps', 'sdk', 'themes']) walk(d);
for (const s of Object.keys(WANT)) {
  for (const f of new Set([...Object.keys(WANT[s]), ...Object.keys(got[s])])) eq(`${s}: the links in ${f}`, got[s][f] || [], WANT[s][f] || []);
  for (const [f, list] of Object.entries(WANT[s])) for (const w of list) for (const lit of (w || '').matchAll(/'([a-z/]+)'/g)) eq(`${f}: ${s} › ${lit[1]} is there`, linkPlace(s, lit[1]), lit[1]);
}
// the choices made while it runs
const { refusalRow } = await import('../../apps/screenshots/toolbarmodel.js');
eq('Screenshots: the row of what refused', ['media.denied.screen', 'media.denied.microphone', 'media.denied.camera', 'fw.restricted.microphone', 'x'].map(refusalRow), ['screen', 'microphone', 'camera', 'network', 'screen']);
ok('… and each is there', ['screen', 'microphone', 'camera', 'network'].every((r) => linkPlace('privacy', r) === r));
eq('the sources of the camera and the microphone', [...read('sdk/sourcepicker.jsx').matchAll(/<Denied [^>]*?row="([a-z]+)"/g)].map((m) => linkPlace('privacy', m[1])), ['microphone', 'camera']);
// Help's links open a section, or a row of its menu ("sharing/folders", sdk/help.js): each one is there
for (const l of fs.readdirSync(path.join(root, 'assets/help'))) {
  const d = path.join(root, 'assets/help', l);
  if (fs.statSync(d).isDirectory()) for (const f of fs.readdirSync(d)) for (const m of fs.readFileSync(path.join(d, f), 'utf8').matchAll(/\(settings:([^)]*)\)/g)) { const [sec, page] = m[1].split('/'); ok(`help ${l}/${f}: settings:${m[1]}`, sections.includes(sec) && (page === undefined || linkPlace(sec, page) === page)); }
}

// ---- every language: the names, and the row a search opens ----
const dir = path.join(root, 'assets/locales');
for (const l of fs.readdirSync(dir).filter((x) => fs.existsSync(path.join(dir, x, 'settings.json')))) {
  const cat = {};
  for (const f of fs.readdirSync(path.join(dir, l)).filter((x) => x.endsWith('.json'))) for (const [k, v] of Object.entries(JSON.parse(fs.readFileSync(path.join(dir, l, f), 'utf8')))) cat[`${f.slice(0, -5)}.${k}`] = v;
  const tr = (k) => (k in cat ? (typeof cat[k] === 'string' ? cat[k] : Object.values(cat[k]).join(' ')) : k);
  for (const [section, m] of Object.entries(MENUS)) {
    for (const g of m.groups) ok(`${l}: ${section}'s group ${g.id} has a name`, !g.title || typeof cat[g.title] === 'string');
    const names = menuRows(section).map((r) => tr(r.label));
    ok(`${l}: ${section}'s rows have names, no two the same`, menuRows(section).every((r) => typeof cat[r.label] === 'string') && new Set(names).size === names.length);
    const own = foldSearch(tr(`settings.section.${section}`));
    ok(`${l}: ${section}'s own name opens it as always`, searchPlace(section, own, tr) === null);
    for (const g of m.groups) for (const r of g.rows) {
      const q = foldSearch(tr(r.label));
      ok(`${l}: ${section} is found by "${tr(r.label)}"`, foldSearch(sectionWords(section, tr)).includes(q));
      const at = searchPlace(section, tr(r.label), tr);
      // a name that another row's name or page holds too opens the first of them, and that one has the words
      ok(`${l}: "${tr(r.label)}" opens ${section}/${r.id} (got ${at})`, at === (r.id === m.home ? null : r.id) || own.includes(q)
        || (at === null ? foldSearch(rowWords(section, m.home || '', tr)).includes(q) : foldSearch(rowWords(section, at, tr)).includes(q)));
    }
  }
  // the words of the page that moved into a row open that row
  for (const [k, section, want] of [['firewall.mode', 'privacy', 'network'], ['privacy.perm.camera', 'privacy', 'camera'], ['monitor.privacy.geo', 'privacy', 'activity'], ['settings.dock.recents', 'privacy', 'history'], ['settings.aiStore.cap.voice', 'ai', 'voice']]) {
    const text = tr(k), at = searchPlace(section, text, tr);
    ok(`${l}: "${text}" opens ${section}/${want} (got ${at})`, at === want || (at !== null && foldSearch(rowWords(section, at, tr)).includes(foldSearch(text))) || (at === null && section === 'ai' && foldSearch(rowWords('ai', 'overview', tr)).includes(foldSearch(text))));
  }
}
console.log(`settings-menu-test: ${n} checks, ${bad} failures`);
process.exit(bad ? 1 : 0);
