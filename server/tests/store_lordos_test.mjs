// store_lordos_test.mjs — Store → Apps LordOS, LordOS's own store (apps/store/lordosmodel.js): the catalog file
// (assets/store/lordos-apps.json) as the shop reads it, what a hand-edited entry may not do, which items are installed,
// the cards' action, the second column's categories (none while the list is short), the search, the Installed rows'
// ids; and that every entry of the shipped file has its two texts in every language.
//
//   node tests/store_lordos_test.mjs        (from server/; run_suites.sh runs it when node exists)
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const root = path.join(here, '../..');
const M = await import(path.join(root, 'apps/store/lordosmodel.js'));
const DATA = JSON.parse(fs.readFileSync(path.join(root, 'assets/store/lordos-apps.json'), 'utf8'));

let n = 0, bad = 0;
const eq = (name, got, want) => {
  n++;
  const g = JSON.stringify(got), w = JSON.stringify(want);
  if (g !== w) { bad++; console.log(`✗ ${name}: want ${w}, got ${g}`); }
};

// the shipped list
const items = M.nativeItems(DATA);
eq('every shipped entry is read', items.length, DATA.apps.length);
eq('in the file\'s order', items.map((a) => a.id), ['machines', 'databases', 'studioCamera', 'diskFormats', 'webRuntime', 'voices', 'aiImage']);
const byId = (id) => items.find((a) => a.id === id);
// (0.8.9.6.3) the optional apps first: their packages, their own icons, Open opens the app (docs/PACKAGES.md "Optional LordOS apps")
eq('Machines: lordos-machines, its own icon, Open opens Machines', [byId('machines').kind, byId('machines').package, byId('machines').icon, byId('machines').open],
  ['deb', 'lordos-machines', 'app:machines', { app: 'machines', args: null }]);
eq('Databases: lordos-databases, its own icon, Open opens Databases', [byId('databases').kind, byId('databases').package, byId('databases').icon, byId('databases').open],
  ['deb', 'lordos-databases', 'app:databases', { app: 'databases', args: null }]);
eq('installed when their package is', [byId('machines').installed, byId('databases').installed], ['package', 'package']);
// each optional app's manifest names this card and its package (sdk/optionalappsmodel.js optionalOf)
for (const id of ['machines', 'databases']) {
  const mf = JSON.parse(fs.readFileSync(path.join(root, 'apps', id, 'manifest.json'), 'utf8'));
  eq(`apps/${id}/manifest.json "optional" is this card`, mf.optional, { package: byId(id).package, store: id });
}
eq('Studio Camera: its package, Open shows the LordOS Studio app', [byId('studioCamera').kind, byId('studioCamera').package, byId('studioCamera').open], ['deb', 'lordos-studio-camera', { app: 'studio', args: null }]);
eq('Disk Formats keeps its catalog page (licenses first)', [byId('diskFormats').kind, byId('diskFormats').package], ['catalog', 'lordos-disk-formats']);
eq('the Web Runtime opens the Web apps section', byId('webRuntime').open, { page: 'src:web' });
eq('the voices: Settings → AI, installed when a model is there', [byId('voices').kind, byId('voices').package, byId('voices').installed, byId('voices').open],
  ['settings', null, 'voices', { app: 'settings', args: { section: 'ai' } }]);
eq('the AI image tools: Settings → AI → Image, installed when a Real-ESRGAN model is there', [byId('aiImage').kind, byId('aiImage').package, byId('aiImage').installed, byId('aiImage').open],
  ['settings', null, 'upscale', { app: 'settings', args: { section: 'ai', page: 'img' } }]);
// a Disk Formats entry must still be in the catalog, with the drivers' page
const catalog = JSON.parse(fs.readFileSync(path.join(root, 'apt/catalog.json'), 'utf8'));
eq('every catalog entry is in apt/catalog.json', items.filter((a) => a.kind === 'catalog').every((a) => catalog.apps.some((c) => c.package === a.package)), true);

// what a hand-edited file may not do
const odd = M.nativeItems({ apps: [
  { id: 'ok', kind: 'deb', package: 'lordos-x' },
  { id: 'ok', kind: 'deb', package: 'lordos-y' },                    // the same id again
  { id: 'bad kind', kind: 'deb', package: 'lordos-z' },             // not an id the texts can use
  { id: 'script', kind: 'exec', package: 'lordos-z' },              // not a kind
  { id: 'noPkg', kind: 'deb' },
  { id: 'evilPkg', kind: 'deb', package: 'lordos-x; rm -rf /' },
  { id: 'setNoApp', kind: 'settings' },
  { id: 'setOk', kind: 'settings', open: { app: 'settings', args: { section: 'ai' } } },
  { id: 'badOpen', kind: 'deb', package: 'lordos-q', open: { app: '../../bin/sh' } },
  { id: 'pageOpen', kind: 'deb', package: 'lordos-r', open: { page: 'src:web' } },
  null, 'x',
] });
eq('only the well-formed entries', odd.map((a) => a.id), ['ok', 'setOk', 'badOpen', 'pageOpen']);
eq('a bad open target is dropped, not the entry', odd[2].open, null);
eq('no data, no items', [M.nativeItems(null), M.nativeItems({}), M.nativeItems({ apps: 'x' })], [[], [], []]);

// installed
const probe = { pkg: (p) => p === 'lordos-studio-camera' || p === 'lordos-databases', voices: () => true, upscale: () => true };
eq('installed: a package, the voices, the image models', M.installedItems(items, probe).map((a) => a.id), ['databases', 'studioCamera', 'voices', 'aiImage']);
eq('a new system: Machines and Databases are offered, not installed', ['machines', 'databases'].map((id) => M.isInstalled(byId(id), { pkg: () => false })), [false, false]);
eq('nothing without the index', M.installedItems(items, { pkg: () => false, voices: () => false, upscale: () => false }), []);
eq('an old probe without upscale: not installed', M.isInstalled(byId('aiImage'), { pkg: () => true, voices: () => true }), false);
eq('no probe, nothing', M.isInstalled(byId('studioCamera'), null), false);

// the card's action
eq('actions', [M.actionOf(byId('machines'), false), M.actionOf(byId('machines'), true), M.actionOf({ open: null }, true)], ['get', 'open', 'view']);

// the second column
const five = items.filter((a) => a.id !== 'machines' && a.id !== 'databases');
eq('five entries: no categories', M.nativeCats(five), { cats: [], counts: {} });
eq('the shipped seven: each category once, in order, with counts', M.nativeCats(items),
  { cats: ['system', 'development', 'media', 'voice'], counts: { system: 3, development: 1, media: 2, voice: 1 } });
eq('a category keeps its entries', M.inCategory(items, 'system').map((a) => a.id), ['machines', 'diskFormats', 'webRuntime']);
eq('no category keeps all', M.inCategory(items, null).length, items.length);

// the search, in the person's language
const text = (k) => ({ 'store.native.studioCamera.name': 'LordOS Studio Camera', 'store.native.studioCamera.summary': 'La cámara en todas las apps',
  'store.native.voices.name': 'Voces de LordOS' }[k] || '');
eq('by name', M.searchNative(items, 'studio', text).map((a) => a.id), ['studioCamera']);
eq('accents and case ignored', M.searchNative(items, 'CAMARA', text).map((a) => a.id), ['studioCamera']);
eq('by package', M.searchNative(items, 'lordos-web', text).map((a) => a.id), ['webRuntime']);
eq('every word', M.searchNative(items, 'voces lordos', text).map((a) => a.id), ['voices']);
eq('an empty query keeps all', M.searchNative(items, '  ', text).length, items.length);

// the Installed rows
eq('row ids', [M.rowId(byId('studioCamera')), M.fromRowId('native:studioCamera'), M.fromRowId('files'), M.fromRowId(null)], ['native:studioCamera', 'studioCamera', null, null]);
eq('the row kind', M.NATIVE_KIND, 'native');

// the texts of every shipped entry, in every language
const locales = path.join(root, 'assets/locales');
const missing = [];
for (const l of fs.readdirSync(locales)) {
  const f = path.join(locales, l, 'store.json');
  if (!fs.existsSync(f)) continue;
  const cat = JSON.parse(fs.readFileSync(f, 'utf8'));
  for (const a of items) for (const k of [M.nameKey(a), M.summaryKey(a)]) if (!cat[k.replace(/^store\./, '')]) missing.push(`${l}:${k}`);
}
eq('every entry has its name and summary in every language', missing, []);
// the second column's titles: each shipped category in every language (store.native.cat.<category>)
const noCat = [];
for (const l of fs.readdirSync(locales)) {
  const f = path.join(locales, l, 'store.json');
  if (!fs.existsSync(f)) continue;
  const cat = JSON.parse(fs.readFileSync(f, 'utf8'));
  for (const c of M.nativeCats(items).cats) if (!cat[`native.cat.${c}`]) noCat.push(`${l}:native.cat.${c}`);
}
eq('every category has its title in every language', noCat, []);

// (ws216 QA) Installed counts what its page lists: an optional app and the packaged .lpk its package brings are one row
{
  const all = () => true;
  const s1 = M.installedSplit(items, all, [{ id: 'machines', packaged: true }]);
  eq('all seven installed with Machines\' packaged app: seven, not eight', [s1.count, s1.rest.length, items.length], [7, 0, 7]);
  eq('the packaged app goes under its own entry', s1.owned.filter((x) => x.pkg).map((x) => [x.item.id, x.pkg.id]), [['machines', 'machines']]);
  const s2 = M.installedSplit(items, all, [{ id: 'machines' }, { id: 'databases' }, { id: 'someapp' }]);
  eq('an .lpk that is no entry\'s is its own row', [s2.count, s2.rest.map((p) => p.id)], [8, ['someapp']]);
  const s3 = M.installedSplit(items, (a) => a.id === 'voices', [{ id: 'machines' }]);
  eq('a packaged app whose entry is not installed still counts once', [s3.count, s3.owned.length, s3.rest.length], [2, 1, 1]);
  eq('only an entry a package installs (kind deb) owns a packaged app', M.installedSplit(items, all, [{ id: 'settings' }, { id: 'disks' }]).count, 9);
  eq('nothing installed', M.installedSplit(items, () => false, null), { owned: [], rest: [], count: 0 });
}

// QA RC2-02: an Apps LordOS item's package page in another language (Disk Formats: "0 B", the English package text)
{
  eq('a package that declares no size: unknown, left out', [M.knownSize(0), M.knownSize(undefined), M.knownSize(-4), M.knownSize('x')], [0, 0, 0, 0]);
  eq('a size above zero is kept', M.knownSize(4096), 4096);
  const text = 'Mounts and formats NTFS, exFAT, FAT and HFS+ volumes on the desktop.';
  eq('the English package text in an English session', M.ownDescription(` ${text} `, 'en'), text);
  eq('… and in en-GB', M.ownDescription(text, 'en-GB'), text);
  eq('left out in Spanish (the summary in Spanish is under the name)', M.ownDescription(text, 'es'), '');
  eq('left out in pt-BR and zh-Hans', [M.ownDescription(text, 'pt-BR'), M.ownDescription(text, 'zh-Hans')], ['', '']);
  eq('no text', M.ownDescription(null, 'en'), '');
  // the Disk Formats item is a catalog entry whose page takes its name from look.title (store.native.diskFormats.name)
  const df = M.nativeItems(DATA).find((a) => a.package === 'lordos-disk-formats');
  eq('Disk Formats is an Apps LordOS catalog item', df && [df.kind, M.nameKey(df)], ['catalog', 'store.native.diskFormats.name']);
  const items = M.nativeItems(DATA);
  eq('the catalog package opens as its Apps LordOS item', M.nativeOfPackage(items, 'lordos-disk-formats')?.id, 'diskFormats');
  eq('a catalog package that is no item: none', [M.nativeOfPackage(items, 'steam'), M.nativeOfPackage(items, ''), M.nativeOfPackage(null, 'lordos-disk-formats')], [null, null, null]);
  eq('a deb item is not matched by the catalog door', M.nativeOfPackage(items, 'lordos-machines'), null);
}

console.log(`store-lordos-test: ${n} checks, ${bad} failures`);
process.exit(bad ? 1 : 0);
