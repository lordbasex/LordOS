// themecatalog.js — Settings → Appearance's gallery as plain data (0.8.9.6.3; docs/design/THEMES-CATALOG.md): the styles
// installed here merged with the verified desktop styles catalog (lord.themes.catalog(): checked in C, a cleaned copy
// without any URL), the categories as stacks, the search and filters, what each style's card and hero offer (Apply,
// In use, Install, Update, Remove, withdrawn), the hero's Preview (Dark / Light: only the pictures) and the Automatic
// mode's choice. Pure:
// tested by server/tests/theme_catalog_model_test.mjs.
import { compareNames } from './collate.js';
import { lordosAtLeast } from './thememeta.js';

export const STYLE_FILTERS = ['all', 'official', 'community', 'installed'];
// (0.8.9.6.3) the hero's Preview control: which picture the hero and the cards show. Only the pictures: the system's
// mode is chosen in a style's settings, General tab (the Mode cards, modePatch).
export const PREVIEW_VIEWS = ['dark', 'light'];
export const FICHA_TABS = ['general', 'windows', 'own', 'about'];
// the categories LordOS names in every language (assets/locales/*/settings.json appearance.category.<id>); any other
// catalog category is named by the catalog (the person's language, else English)
export const KNOWN_CATEGORIES = ['familiar', 'productivity', 'minimal', 'retro', 'anime'];
export const REVOKE_REASONS = ['security', 'broken', 'license', 'author-request'];

// A catalog text ({ en, es, pt, … }) in the language, else in its own one (es-ES → es), else English, else ''. The same
// for a list (a style's points: they were in English in Spanish (Spain), which the catalog doesn't have).
export function localText(v, lang) {
  if (!v || typeof v !== 'object') return '';
  const s = v[lang] ?? v[String(lang || '').split('-')[0]] ?? v.en;
  return typeof s === 'string' ? s : '';
}
export function localList(v, lang) {
  if (!v || typeof v !== 'object') return [];
  const l = [v[lang], v[String(lang || '').split('-')[0]], v.en].find(Array.isArray) || [];
  return l.filter((x) => typeof x === 'string');
}

// Dotted versions ("0.2", "1.10.3"; anything after '-' or '+' ignored): <0, 0, >0.
export function compareVersions(a, b) {
  const p = (v) => String(v || '').split(/[-+]/)[0].split('.').map((x) => parseInt(x, 10) || 0);
  const x = p(a), y = p(b);
  for (let i = 0; i < Math.max(x.length, y.length); i++) {
    const d = (x[i] || 0) - (y[i] || 0);
    if (d) return d < 0 ? -1 : 1;
  }
  return 0;
}

const SHA = /^[0-9a-f]{64}$/;
const rank = (e) => (e.community ? 3 : e.id === 'default' ? 0 : e.id === 'classic' ? 1 : 2);
export function sortStyles(list) {
  return [...list].sort((a, b) => rank(a) - rank(b) || compareNames(a.name, b.name) || (a.id < b.id ? -1 : a.id > b.id ? 1 : 0));
}

// The revoked entry that matches an installed copy (its archive's SHA-256; by id when LordOS didn't record one).
export function revokedEntry(catalog, id, zipSha) {
  const list = catalog && Array.isArray(catalog.revoked) ? catalog.revoked : [];
  return list.find((r) => r && r.id === id && (!zipSha || !SHA.test(zipSha) || r.sha256 === zipSha)) || null;
}

// What a style's card and the hero offer, in this order of precedence:
//   'inUse'      the style on screen
//   'revoked'    an installed copy LordOS withdrew: turned off, Remove offered (lord-server refuses to start it)
//   'blocked'    a catalog style that is revoked or needs a newer LordOS: no Install
//   'update'     installed from a file or the catalog, and the catalog lists a newer version
//   'apply'      installed
//   'install'    a community style of the catalog not installed here
//   'unavailable' an official style this LordOS doesn't have (it comes with a newer release)
export function styleAction(e) {
  if (e.current) return 'inUse';
  if (e.installed && e.revoked) return 'revoked';
  if (e.installed && e.update) return 'update';
  if (e.installed) return 'apply';
  if (e.official) return 'unavailable';
  if (e.revoked || e.needsLordOS || e.compatible === false) return 'blocked';
  return 'install';
}

// One entry per style: the installed one (sdk/themegallery.js galleryEntry fields, and from lord.themes.list: user,
// source, zipSha256, installedVersion, revoked) with the catalog's listing over it (categories, description, points,
// shots, repo, zip, wallpaper), and every catalog style not installed. lang: the interface language.
export function mergeStyles(installed, catalog, { lang = 'en', lordosVersion = '' } = {}) {
  const out = new Map();
  const listed = catalog && Array.isArray(catalog.themes) ? catalog.themes : [];
  for (const e of installed || []) {
    out.set(e.id, { ...e, installed: true, categories: [], points: [], shots: { dark: false, light: false }, inCatalog: false,
      catalogVersion: '', zip: null, repo: '', revoked: e.revoked ? { reason: '' } : null, update: false });
  }
  for (const c of listed) {
    if (!c || typeof c.id !== 'string') continue;
    const have = out.get(c.id);
    const desc = localText(c.description, lang);
    const base = {
      categories: Array.isArray(c.categories) ? c.categories.filter((x) => typeof x === 'string') : [],
      points: localList(c.points, lang), shots: { dark: !!c.shots?.dark, light: !!c.shots?.light }, inCatalog: true,
      catalogVersion: String(c.version || ''), zip: c.zip && SHA.test(c.zip.sha256) ? { size: c.zip.size | 0, sha256: c.zip.sha256 } : null,
      repo: typeof c.repo === 'string' ? c.repo : '', catalogWallpaper: typeof c.wallpaper === 'string' ? c.wallpaper : '',
      compatible: c.compatible !== false,
    };
    if (have) {
      // an installed copy: the catalog only adds its listing; the name, author and version stay the installed ones
      const rev = have.user ? revokedEntry(catalog, c.id, have.zipSha256) : null;
      const newer = have.user && !!base.zip && compareVersions(base.catalogVersion, have.installedVersion || have.version) > 0;
      out.set(c.id, { ...have, ...base, description: have.description || desc, revoked: have.revoked || rev ? { reason: (rev && rev.reason) || '' } : null,
        update: newer && !(have.revoked || rev) });
    } else {
      const needs = c.minLordOS && lordosVersion && !lordosAtLeast(lordosVersion, c.minLordOS) ? c.minLordOS : '';
      const rev = revokedEntry(catalog, c.id, c.zip?.sha256);
      out.set(c.id, {
        id: c.id, name: String(c.name || c.id), description: desc, current: false, installed: false,
        official: c.official === true, community: c.official !== true, author: String(c.author || ''), organization: String(c.organization || ''),
        email: '', license: String(c.license || ''), version: String(c.version || ''), minLordOS: String(c.minLordOS || ''), needsLordOS: needs,
        failed: false, failedWhy: '', options: [], sketch: sketchOf(c.sketch), user: false, trusted: true, caps: [], supports: null,
        wallpaperId: typeof c.wallpaper === 'string' ? c.wallpaper : '', ...base, revoked: rev ? { reason: rev.reason } : null, update: false,
      });
    }
  }
  return sortStyles([...out.values()].map((e) => ({ ...e, action: styleAction(e) })));
}

// theme.json-style sketch flags from the catalog's list
function sketchOf(list) {
  if (!Array.isArray(list) || !list.length) return null;
  return Object.fromEntries(list.filter((x) => typeof x === 'string').map((x) => [x, true]));
}

// Lowercase without accents, so "estilo clasico" finds "Clásico".
export const fold = (s) => String(s || '').normalize('NFD').replace(/[̀-ͯ]/g, '').toLowerCase();

// Every word of the query is in the name, the description, its points, the author, the id or a category's name.
// catName(id) → the category's name in the interface language.
export function styleMatches(e, query, catName = (id) => id) {
  const words = fold(query).split(/\s+/).filter(Boolean);
  if (!words.length) return true;
  const hay = fold([e.name, e.description, ...(e.points || []), e.author, e.organization, e.id, ...(e.categories || []).map(catName)].join(' '));
  return words.every((w) => hay.includes(w));
}

export function styleInFilter(e, filter) {
  if (filter === 'official') return e.official;
  if (filter === 'community') return e.community;
  if (filter === 'installed') return e.installed;
  return true;
}

// The categories, as the stacked cards: Official and Community first (the `official` flag, not catalog categories),
// then the catalog's in its order, each with the styles in it after the search and filter; a style can be in several.
// A catalog category nobody's style is in is left out. isNew: it holds a community style not installed here yet.
export function styleCategories(list, catalog, { query = '', filter = 'all', catName } = {}) {
  const shown = list.filter((e) => styleInFilter(e, filter) && styleMatches(e, query, catName));
  const cats = [
    { id: 'official', kind: 'flag', entries: shown.filter((e) => e.official) },
    { id: 'community', kind: 'flag', entries: shown.filter((e) => e.community) },
  ];
  const listed = catalog && Array.isArray(catalog.categories) ? catalog.categories : [];
  for (const c of listed) {
    if (!c || typeof c.id !== 'string' || c.id === 'official' || c.id === 'community') continue;
    cats.push({ id: c.id, kind: 'catalog', name: c.name, entries: shown.filter((e) => (e.categories || []).includes(c.id)) });
  }
  return cats.filter((c) => c.entries.length).map((c) => ({ ...c, count: c.entries.length,
    previews: c.entries.slice(0, 3).map((e) => e.id), isNew: c.entries.some((e) => e.community && !e.installed && e.action === 'install') }));
}

// The styles of one category (or all, `category` null) after the search and filter, in the gallery's order.
export function stylesIn(list, category, { query = '', filter = 'all', catName } = {}) {
  return sortStyles(list.filter((e) => styleInFilter(e, filter) && styleMatches(e, query, catName) &&
    (!category || (category === 'official' ? e.official : category === 'community' ? e.community : (e.categories || []).includes(category)))));
}

// The counts beside the filters, with the query applied.
export function styleCounts(list, query = '', catName) {
  const shown = list.filter((e) => styleMatches(e, query, catName));
  return Object.fromEntries(STYLE_FILTERS.map((f) => [f, shown.filter((e) => styleInFilter(e, f)).length]));
}

// The category's name: LordOS's translation for the known ones (tOptional), else the catalog's in the language, else
// English, else the id.
export function categoryName(cat, lang, tOptional) {
  const id = cat && cat.id;
  const own = id && tOptional ? tOptional(`settings.appearance.category.${id}`) : null;
  return own || localText(cat && cat.name, lang) || String(id || '');
}

// A style's picture: which halves to draw, left to right (the interface's direction doesn't change it: the picture is
// a picture). 'dark' and 'light' (the Preview, previewMode) show one; 'split' and 'auto' (the Mode cards) both.
export function heroHalves(mode) {
  return mode === 'dark' ? ['dark'] : mode === 'light' ? ['light'] : ['dark', 'light'];
}

// The Preview a page opens with for style e: the mode it would show in once applied, as themeModePatch (sdk/thememeta.js)
// decides it. The style in use, or Automatic: the system's mode now (settings.mode; Automatic has already set it to the
// one for now). Another style: the mode it was left in (settings.themeModes[id]), else its theme.json "mode"
// (defaultMode: Luna is light), else the mode now (ws186 QA: Luna's preview opened dark).
export function previewView(s, e) {
  const now = s && s.mode === 'light' ? 'light' : 'dark';
  if (!e || typeof e !== 'object' || e.current || (s && s.modeAuto)) return now;
  const memo = s && s.themeModes && typeof s.themeModes === 'object' && !Array.isArray(s.themeModes) ? s.themeModes : {};
  const kept = typeof e.id === 'string' && Object.prototype.hasOwnProperty.call(memo, e.id) ? memo[e.id] : '';
  if (kept === 'light' || kept === 'dark') return kept;
  return e.defaultMode === 'light' || e.defaultMode === 'dark' ? e.defaultMode : now;
}
// A Preview choice as the picture's mode (heroHalves): 'dark' or 'light', never the split or Automatic.
export const previewMode = (v) => (v === 'light' ? 'light' : 'dark');

// The picture of one half: the style's real screenshot when the catalog has one and it is here ('shot'), else a
// picture drawn from its wallpaper and chrome ('drawn').
export function halfSource(e, half, shotPath) {
  return e && e.shots && e.shots[half] && shotPath ? 'shot' : 'drawn';
}

// Automatic mode: dark from sunset to sunrise (local minutes; sun from the time zone, sdk/hardware.jsx sunTimes),
// 19:00 to 07:00 without one.
export function autoModeAt(minutes, sun) {
  const from = sun && Number.isFinite(sun.sunset) ? sun.sunset : 19 * 60, to = sun && Number.isFinite(sun.sunrise) ? sun.sunrise : 7 * 60;
  const m = ((minutes % 1440) + 1440) % 1440;
  const dark = from > to ? m >= from || m < to : m >= from && m < to;
  return dark ? 'dark' : 'light';
}

// The Mode the person chose: 'dark', 'light' or 'auto' (settings.modeAuto, 0.8.9.6.3).
export const chosenMode = (s) => (s && s.modeAuto ? 'auto' : s && s.mode === 'light' ? 'light' : 'dark');
// The settings patch for a Mode card (Automatic picks the mode for now at once).
export function modePatch(choice, minutes, sun) {
  if (choice === 'auto') return { modeAuto: true, mode: autoModeAt(minutes, sun) };
  return { modeAuto: false, mode: choice === 'light' ? 'light' : 'dark' };
}

// The line over the catalog part: 'loading' (checking, nothing yet), 'stale' (a check failed, the last good list is
// shown), 'none' (no list at all), 'expired' (past its date: still used), or null.
export function catalogNotice(state) {
  if (!state) return 'none';
  if (state.catalog) {
    if (state.error && !state.busy) return 'stale';
    return state.catalog.expired ? 'expired' : null;
  }
  return state.busy ? 'loading' : 'none';
}

// The locale key (settings.) for an install's answer; null when it worked.
const INSTALL_ERRORS = { network: 'appearance.err.network', hash: 'appearance.err.hash', size: 'appearance.err.hash', revoked: 'appearance.err.revoked',
  newer: 'appearance.err.newer', unknown: 'appearance.err.unknown', official: 'appearance.err.unknown', mismatch: 'appearance.err.mismatch',
  busy: 'appearance.err.busy', officialId: 'style.installOfficial' };
export function installErrorKey(r) {
  if (r && r.ok) return null;
  return INSTALL_ERRORS[r && r.error] || 'style.installFailed';
}

// The repository's short name for About ("LordOS-themes-official"), from the catalog's address or the flag.
export function repoName(e) {
  const m = /^https:\/\/github\.com\/lordbasex\/(LordOS-themes-(?:official|community))\//.exec(String(e?.repo || ''));
  return m ? m[1] : e?.official ? 'LordOS-themes-official' : e?.community && e?.inCatalog ? 'LordOS-themes-community' : '';
}

// Arrow keys over a grid of `count` cards, `cols` a row (right to left swaps left and right).
export function gridMove(i, count, cols, key, rtl = false) {
  if (count <= 0) return -1;
  const c = Math.max(1, cols | 0), cur = i < 0 ? 0 : Math.min(i, count - 1);
  const k = rtl && key === 'ArrowLeft' ? 'ArrowRight' : rtl && key === 'ArrowRight' ? 'ArrowLeft' : key;
  const next = k === 'ArrowRight' ? cur + 1 : k === 'ArrowLeft' ? cur - 1 : k === 'ArrowDown' ? cur + c : k === 'ArrowUp' ? cur - c
    : k === 'Home' ? 0 : k === 'End' ? count - 1 : cur;
  return i < 0 ? 0 : Math.max(0, Math.min(count - 1, next));
}
