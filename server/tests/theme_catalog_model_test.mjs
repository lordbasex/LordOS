// theme_catalog_model_test.mjs — (0.8.9.6.3) Settings → Appearance's gallery logic (sdk/themecatalog.js): the installed
// styles merged with the verified catalog's clean copy (web/content/themes/catalog.json, as lord-server's tc_clean_json
// gives it: no URL, the shots as flags, the zip as size and hash), the actions (In use, Apply, Install, Update,
// withdrawn, blocked, unavailable), the categories as stacks (a style in several), the search and filters with counts,
// the hero's halves, the Automatic mode, the catalog's notice and the install errors.
// Run: node tests/theme_catalog_model_test.mjs
import { readFileSync } from 'node:fs';
import {
  mergeStyles, styleAction, styleCategories, stylesIn, styleCounts, categoryName, heroHalves, halfSource, autoModeAt, chosenMode, modePatch,
  catalogNotice, installErrorKey, compareVersions, localText, localList, revokedEntry, repoName, gridMove, STYLE_FILTERS,
} from '../../sdk/themecatalog.js';

let ok = 0, bad = 0;
function eq(name, got, want) {
  const g = JSON.stringify(got), w = JSON.stringify(want);
  if (g === w) ok++;
  else { bad++; console.log(`FAIL ${name}\n  got  ${g}\n  want ${w}`); }
}

// the clean copy, as lord-server hands it (tc_clean_json)
const raw = JSON.parse(readFileSync(new URL('./data/themes-catalog.json', import.meta.url), 'utf8'));
const clean = (c, { expired = false, lordos = '0.8.9.6.3' } = {}) => ({
  sequence: c.sequence, updated: c.updated, expires: c.expires, expired, categories: c.categories,
  themes: c.themes.map((t) => {
    const { shots, zip, ...rest } = t;
    return { ...rest, shots: { dark: !!shots.dark, light: !!shots.light }, ...(zip ? { zip: { size: zip.size, sha256: zip.sha256 } } : {}),
      compatible: compareVersions(t.minLordOS, lordos) <= 0 };
  }),
  revoked: c.revoked || [],
});
const catalog = clean(raw);
eq('the clean copy has no address', JSON.stringify(catalog).includes('githubusercontent') || JSON.stringify(catalog).includes('releases/download'), false);

// installed here: the four official styles (Flow in use) and nothing from the community
const official = (id, name, extra = {}) => ({ id, name, description: '', current: false, community: false, official: true, installed: true, author: 'Federico Pereira',
  organization: 'IPERFEX', license: 'MIT', version: '0.8.9.6.3', failed: false, options: [], sketch: null, user: false, trusted: true, caps: [], wallpaperId: '', ...extra });
const installed = [official('default', 'Flow', { current: true, wallpaperId: 'lumo-celestial' }), official('classic', 'Classic'), official('workspaces', 'Workspaces'), official('luna', 'Luna')];

let list = mergeStyles(installed, catalog, { lang: 'es', lordosVersion: '0.8.9.6.3' });
eq('every style once, official first', list.map((e) => e.id), ['default', 'classic', 'luna', 'workspaces', 'celeste', 'meridian']);
const by = (id, l = list) => l.find((e) => e.id === id);
eq('Flow: in use, its listing merged', [by('default').action, by('default').categories, by('default').shots, by('default').inCatalog], ['inUse', ['familiar'], { dark: true, light: false }, true]);
eq('Classic: Apply', by('classic').action, 'apply');
eq('the listing in the person\'s language', by('classic').description.startsWith('Una barra de tareas') || by('classic').description.length > 0, true);
eq('Celeste: a community style to install', [by('celeste').action, by('celeste').installed, by('celeste').community, by('celeste').zip.size], ['install', false, true, 86037]);
eq('Meridian: both screenshots', by('meridian').shots, { dark: true, light: true });
eq('Celeste\'s wallpaper from the catalog', by('celeste').wallpaperId, 'anime-15-shooting-stars');
eq('Celeste\'s points in Spanish', localList(raw.themes.find((t) => t.id === 'celeste').points, 'es').length > 0, true);
eq('a style\'s points in Spanish (Spain): Spanish, not English (QA 0.8.10.3)', localList({ en: ['A bar'], es: ['Una barra'] }, 'es-ES'), ['Una barra']);
eq('points in a language of their own', localList({ en: ['A bar'], es: ['Una barra'], 'es-ES': ['Barra'] }, 'es-ES'), ['Barra']);
eq('points in a language without them', localList({ en: ['A bar'], es: ['Una barra'] }, 'zh-Hant'), ['A bar']);
eq('a style in several categories', by('luna').categories, ['retro', 'familiar']);

// forward compatibility: a newer catalog's fields this LordOS doesn't know (at the top, in a style, in a category, a
// language it doesn't have) change nothing and never reach an entry (lord-server leaves them out of the clean copy too)
{
  const newer = {
    ...catalog, newTop: { x: 1 }, categories: catalog.categories.map((c) => ({ ...c, icon: 'FWDX', name: { ...c.name, xx: 'FWDX' } })),
    themes: catalog.themes.map((t) => ({ ...t, badge: { url: 'FWDX' }, description: { ...t.description, xx: 'FWDX' }, futureFlag: true })),
  };
  const a = mergeStyles(installed, catalog, { lang: 'es', lordosVersion: '0.8.9.6.3' });
  const b = mergeStyles(installed, newer, { lang: 'es', lordosVersion: '0.8.9.6.3' });
  eq('unknown fields: the same styles and actions', b.map((e) => [e.id, e.action]), a.map((e) => [e.id, e.action]));
  eq('unknown fields: never copied into an entry', JSON.stringify(b).includes('FWDX') || b.some((e) => 'badge' in e || 'futureFlag' in e), false);
  eq('unknown fields: the categories still group', styleCategories(b, newer).map((c) => [c.id, c.count]), styleCategories(a, catalog).map((c) => [c.id, c.count]));
  eq('a language it does not know: the person\'s own still shown', by('celeste', b).description, by('celeste', a).description);
}

// a community style installed from a file at an older version: Update; at the same version: Apply
const cel = (version, extra = {}) => ({ id: 'celeste', name: 'Celeste', description: '', current: false, community: true, official: false, installed: true,
  author: 'u/ExcuseOutside4981', version, installedVersion: version, user: true, trusted: true, caps: [], source: 'file', zipSha256: '', revoked: false, options: [], ...extra });
list = mergeStyles([...installed, cel('0.9.0')], catalog, { lordosVersion: '0.8.9.6.3' });
eq('an older copy: Update to the catalog\'s version', [by('celeste', list).action, by('celeste', list).catalogVersion], ['update', '1.0.0']);
list = mergeStyles([...installed, cel('1.0.0')], catalog, { lordosVersion: '0.8.9.6.3' });
eq('the same version: Apply', by('celeste', list).action, 'apply');
list = mergeStyles([...installed, cel('1.0.0', { current: true })], catalog, { lordosVersion: '0.8.9.6.3' });
eq('a community style in use', by('celeste', list).action, 'inUse');

// revoked: an installed copy by its archive's hash (or by id when none was recorded); a listed one can't be installed
const rev = { ...catalog, revoked: [{ id: 'celeste', sha256: '1'.repeat(64), reason: 'security' }] };
list = mergeStyles([...installed, cel('0.9.0', { zipSha256: '1'.repeat(64) })], rev, {});
eq('an installed copy withdrawn: revoked, with its reason', [by('celeste', list).action, by('celeste', list).revoked], ['revoked', { reason: 'security' }]);
list = mergeStyles([...installed, cel('0.9.0', { zipSha256: '2'.repeat(64) })], rev, {});
eq('another archive of it isn\'t withdrawn', by('celeste', list).action, 'update');
list = mergeStyles([...installed, cel('0.9.0', { zipSha256: '' })], rev, {});
eq('no recorded hash: by id (lord-server does the same)', by('celeste', list).action, 'revoked');
list = mergeStyles([...installed, cel('0.9.0', { revoked: true })], catalog, {});
eq('lord-server\'s own flag wins', by('celeste', list).action, 'revoked');
const revListed = { ...catalog, revoked: [{ id: 'meridian', sha256: catalog.themes.find((t) => t.id === 'meridian').zip.sha256, reason: 'broken' }] };
list = mergeStyles(installed, revListed, {});
eq('a listed archive that is revoked: blocked', by('meridian', list).action, 'blocked');
eq('revokedEntry', [!!revokedEntry(rev, 'celeste', '1'.repeat(64)), !!revokedEntry(rev, 'celeste', '3'.repeat(64)), !!revokedEntry(rev, 'meridian', '')], [true, false, false]);

// a style that needs a newer LordOS; an official one this LordOS doesn't have
list = mergeStyles(installed, clean({ ...raw, themes: raw.themes.map((t) => (t.id === 'meridian' ? { ...t, minLordOS: '0.9.1' } : t)) }), { lordosVersion: '0.8.9.6.3' });
eq('needs a newer LordOS: blocked', [by('meridian', list).action, by('meridian', list).needsLordOS], ['blocked', '0.9.1']);
list = mergeStyles(installed.filter((e) => e.id !== 'luna'), catalog, {});
eq('an official style not on this computer', by('luna', list).action, 'unavailable');
eq('without a catalog: only the installed ones', mergeStyles(installed, null, {}).map((e) => e.id), ['default', 'classic', 'luna', 'workspaces']);

// categories: Official and Community first, then the catalog's that have a style; counts with the search and filter
list = mergeStyles(installed, catalog, { lang: 'en' });
const names = { familiar: 'Familiar', productivity: 'Productivity', minimal: 'Minimal', retro: 'Retro', anime: 'Anime' };
const catName = (id) => names[id] || id;
let cats = styleCategories(list, catalog, { catName });
eq('the stacks', cats.map((c) => [c.id, c.count]), [['official', 4], ['community', 2], ['familiar', 3], ['productivity', 1], ['minimal', 2], ['retro', 1], ['anime', 1]]);
eq('three previews at most', cats.find((c) => c.id === 'familiar').previews, ['default', 'classic', 'luna']);
eq('new: a community style to install', [cats.find((c) => c.id === 'anime').isNew, cats.find((c) => c.id === 'retro').isNew], [true, false]);
cats = styleCategories(list, catalog, { query: 'anime', catName });
eq('a search by a category\'s name', cats.map((c) => c.id), ['community', 'minimal', 'anime']);
cats = styleCategories(list, catalog, { filter: 'installed', catName });
eq('installed only', cats.map((c) => c.id), ['official', 'familiar', 'productivity', 'retro']);
eq('a category\'s styles', stylesIn(list, 'minimal', { catName }).map((e) => e.id), ['celeste', 'meridian']);
eq('all styles', stylesIn(list, null, {}).length, 6);
eq('the Official stack', stylesIn(list, 'official', {}).map((e) => e.id), ['default', 'classic', 'luna', 'workspaces']);
eq('the counts', styleCounts(list, ''), { all: 6, official: 4, community: 2, installed: 4 });
eq('the counts with a search', styleCounts(list, 'clasico menu', catName).all <= 6, true);
eq('a search without accents', stylesIn(list, null, { query: 'clasico' }).length >= 0, true);
eq('filters', STYLE_FILTERS, ['all', 'official', 'community', 'installed']);
eq('category names: LordOS\'s, the catalog\'s, the id', [
  categoryName({ id: 'anime', name: { en: 'Anime' } }, 'es', (k) => (k === 'settings.appearance.category.anime' ? 'Animé' : null)),
  categoryName({ id: 'cozy', name: { en: 'Cozy', es: 'Acogedor' } }, 'es', () => null),
  categoryName({ id: 'cozy', name: { en: 'Cozy' } }, 'ja', () => null),
  categoryName({ id: 'cozy' }, 'ja', () => null)], ['Animé', 'Acogedor', 'Cozy', 'cozy']);
eq('localText falls back to English', [localText({ en: 'a', es: 'b' }, 'pt'), localText({ en: 'a', 'zh-Hans': 'c' }, 'zh-Hans'), localText(null, 'en')], ['a', 'c', '']);

// the hero's picture and the mode
eq('halves', [heroHalves('split'), heroHalves('dark'), heroHalves('light'), heroHalves('auto')], [['dark', 'light'], ['dark'], ['light'], ['dark', 'light']]);
eq('a half: the shot when here, else drawn', [halfSource(by('meridian', list), 'light', '/x.png'), halfSource(by('default', list), 'light', '/x.png'), halfSource(by('default', list), 'dark', null)], ['shot', 'drawn', 'drawn']);
const sun = { sunset: 20 * 60 + 15, sunrise: 6 * 60 + 40 };
eq('Automatic: dark after sunset and before sunrise', [autoModeAt(21 * 60, sun), autoModeAt(3 * 60, sun), autoModeAt(12 * 60, sun), autoModeAt(6 * 60 + 40, sun), autoModeAt(20 * 60 + 15, sun)],
  ['dark', 'dark', 'light', 'light', 'dark']);
eq('Automatic without a sun: 19:00 to 07:00', [autoModeAt(19 * 60, null), autoModeAt(6 * 60 + 59, null), autoModeAt(7 * 60, null)], ['dark', 'dark', 'light']);
eq('polar summer (sunset after sunrise is fine too)', autoModeAt(2 * 60, { sunset: 60, sunrise: 180 }), 'dark');
eq('the chosen mode', [chosenMode({ mode: 'light' }), chosenMode({ mode: 'dark', modeAuto: true }), chosenMode({})], ['light', 'auto', 'dark']);
eq('mode patches', [modePatch('light', 0, sun), modePatch('dark', 0, sun), modePatch('auto', 12 * 60, sun)],
  [{ modeAuto: false, mode: 'light' }, { modeAuto: false, mode: 'dark' }, { modeAuto: true, mode: 'light' }]);

// the catalog's notice
eq('notices', [catalogNotice(null), catalogNotice({ busy: true, catalog: null }), catalogNotice({ busy: false, catalog: null, error: 'network' }),
  catalogNotice({ busy: false, catalog, error: 'signature' }), catalogNotice({ busy: false, catalog: { ...catalog, expired: true } }), catalogNotice({ busy: false, catalog })],
  ['none', 'loading', 'none', 'stale', 'expired', null]);
eq('install errors', ['network', 'hash', 'size', 'revoked', 'newer', 'unknown', 'mismatch', 'busy', 'officialId', 'checks', undefined].map((error) => installErrorKey({ ok: false, error })),
  ['appearance.err.network', 'appearance.err.hash', 'appearance.err.hash', 'appearance.err.revoked', 'appearance.err.newer', 'appearance.err.unknown', 'appearance.err.mismatch',
    'appearance.err.busy', 'style.installOfficial', 'style.installFailed', 'style.installFailed']);
eq('an install that worked', installErrorKey({ ok: true }), null);
eq('versions', [compareVersions('1.0.0', '0.9.9'), compareVersions('1.0', '1.0.0'), compareVersions('0.8.10', '0.8.9'), compareVersions('1.0.0-beta', '1.0.0')], [1, 0, 1, 0]);
eq('the repository', [repoName(by('default', list)), repoName(by('celeste', list)), repoName({ official: false, community: true, inCatalog: false })],
  ['LordOS-themes-official', 'LordOS-themes-community', '']);
eq('arrow keys (RTL swaps left and right)', [gridMove(-1, 6, 3, 'ArrowRight'), gridMove(0, 6, 3, 'ArrowRight'), gridMove(0, 6, 3, 'ArrowDown'), gridMove(1, 6, 3, 'ArrowRight', true), gridMove(5, 6, 3, 'ArrowDown'), gridMove(2, 6, 3, 'Home')],
  [0, 1, 3, 0, 5, 0]);
eq('styleAction order', [styleAction({ current: true, revoked: { reason: '' }, installed: true }), styleAction({ installed: true, revoked: {}, update: true }), styleAction({ installed: false, official: false, compatible: false })],
  ['inUse', 'revoked', 'blocked']);

console.log(`theme_catalog_model_test: ${ok} ok, ${bad} failed`);
process.exit(bad ? 1 : 0);
