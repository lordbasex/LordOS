// localename.js — glibc region names, between what /usr/share/i18n/SUPPORTED lists and what LANG takes.
//
// SUPPORTED names most UTF-8 regions with the codeset ("en_GB.UTF-8") and some without it ("en_IN",
// "ca_ES@valencia"). A region is shown and stored without it ("en_IN", "ca_ES@valencia"); LANG, the
// admin actions locale-gen and system-locale, and the installer always get it, before the modifier as
// glibc writes it ("ca_ES.UTF-8@valencia"). The root side accepts both spellings (server/src/localename.h).
// Pure functions: tests in server/tests/localename_test.mjs.

// "en_GB.UTF-8" → "en_GB", "ca_ES.UTF-8@valencia" → "ca_ES@valencia", "en_IN" → "en_IN"
export const regionOf = (name) => String(name || '').replace(/\.utf-?8(?=@|$)/i, '');

// "en_GB" → "en_GB.UTF-8", "ca_ES@valencia" → "ca_ES.UTF-8@valencia"
export function localeOf(region) {
  const r = regionOf(region);
  const at = r.indexOf('@');
  return at < 0 ? `${r}.UTF-8` : `${r.slice(0, at)}.UTF-8${r.slice(at)}`;
}

// The country of a region ("en_AU" → "AU", "ca_ES@valencia" → "ES"), '' when it has none.
export const regionCountry = (region) => (/^[a-z]{2,3}_([A-Z]{2})(?=[.@]|$)/.exec(String(region || '')) || [])[1] || '';

// The interface language for a glibc locale, among the languages LordOS has (ids): the id of that language
// for that very country when LordOS has one ("es_ES.UTF-8" → "es-ES", #405), else its language part
// ("pt_BR.UTF-8" → "pt", "es_AR" → "es"), or for Chinese the script the country writes ("zh_TW", "zh_HK",
// "zh_MO" → "zh-Hant"; "zh_CN", "zh_SG" → "zh-Hans"), or the only id of that language with a script or
// variant ("xx" → "xx-Yyyy"). '' when LordOS has none: the caller uses English.
const TRADITIONAL = ['TW', 'HK', 'MO'];
export function languageOfLocale(name, ids) {
  const r = regionOf(name);
  const ll = (/^([a-z]{2,3})(?=[_.@]|$)/.exec(r) || [])[1];
  if (!ll || !Array.isArray(ids)) return '';
  const cc = regionCountry(r);
  if (cc && ids.includes(`${ll}-${cc}`)) return `${ll}-${cc}`;
  if (ids.includes(ll)) return ll;
  if (ll === 'zh') {
    const want = TRADITIONAL.includes(regionCountry(r)) ? 'zh-Hant' : 'zh-Hans';
    if (ids.includes(want)) return want;
  }
  const variants = ids.filter((id) => typeof id === 'string' && id.startsWith(`${ll}-`));
  return variants.length ? variants[0] : '';
}

// The region in use when it means this very interface language, '' when it doesn't: es_AR isn't Spanish (Spain)'s, nor
// es_ES the Argentine one's. The installer keeps the live system's region with it, or a computer installed in Spanish
// (Spain) from a system started in Spanish was es_AR, whose login screen and new accounts speak `es`.
export const regionOfLanguage = (region, lang, ids) => (region && languageOfLocale(region, ids) === lang ? region : '');

// The glibc language part of an interface language: "zh-Hant" → "zh", "es-ES" → "es", "pt" → "pt" (regions
// are named with it: zh_TW, es_ES, pt_BR).
export const localeLanguage = (id) => String(id || '').split('-')[0];

// An interface language's name in the language being shown, for the lists where the person picks LordOS's language (the
// login screen, the installer, Settings). `es` is the Spanish written in Argentina, next to `es-ES`, so here it is
// "Spanish (Argentina)" (`languages.es-AR`); `languages.es` stays plain Spanish, for a dictionary, a voice, a
// translation's language or a region's row (regionLabel), which aren't one country's. `name(key)` as in regionLabel;
// '' when there is no name.
const UI_LANGUAGE_TAGS = { es: 'es-AR' };
export function uiLanguageName(id, name) {
  const code = String(id || '');
  const look = (c) => { try { return (c && typeof name === 'function' && name(`languages.${c}`)) || ''; } catch (e) { return ''; } };
  return look(Object.prototype.hasOwnProperty.call(UI_LANGUAGE_TAGS, code) ? UI_LANGUAGE_TAGS[code] : '') || look(code) || look(localeLanguage(code));
}

// The glibc language of a region ("eu_FR" → "eu", "ast_ES" → "ast", "ca_ES@valencia" → "ca"), '' when it has none.
export const regionLanguageCode = (region) => (/^([a-z]{2,3})(?=[_.@]|$)/.exec(regionOf(region)) || [])[1] || '';

// A region's row in a list (#239): its language, its country and its name — "Basque · France (eu_FR)" — so the five
// French-country regions (br, ca, eu, fr, oc) don't all read "France". `name(key)` looks a name up in the interface
// language (Settings passes tOptional) and returns null when it has none: `languages.<code>` (generated from CLDR by
// tools/gen-language-names.mjs) and `countries.<CC>`. Without either name the row is the bare region.
export function regionLabel(region, name) {
  const r = regionOf(region);
  const ll = regionLanguageCode(r), cc = regionCountry(r);
  const look = (key) => { try { return (typeof name === 'function' && name(key)) || ''; } catch (e) { return ''; } };
  const words = [ll ? look(`languages.${ll}`) : '', cc ? look(`countries.${cc}`) : ''].filter(Boolean).join(' · ');
  return words ? `${words} (${r})` : r;
}
