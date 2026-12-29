// i18n.js — LordOS language and region for themes and apps.
//
//   t('terminal.menu.newTab')                 → "New Tab"
//   t('files.items', { count: 3 })            → "3 items" (plural according to the language)
//   t('about.version', { v: '0.5.0' })        → "Version 0.5.0"
//   formatDate(d, 'short') / formatTime(d) / formatNumber(1234.5)
//   direction() → 'rtl' | 'ltr'      textDirection('مرحبا') → 'rtl'
//
// Strings live in JSON catalogs that the server reads at runtime:
//   assets/locales/<language>/<namespace>.json            (bundled with LordOS)
//   ~/.local/share/lordos/locales/<language>/<namespace>.json   (the user's language packs)
// The namespace is the first part of the key ('terminal', 'files', 'shell'…). A new
// language is a folder with those files and a meta.json; no code changes are needed.
// If a key is missing, the language it belongs to is tried (es-ES → es), then the user's other preferred
// languages in order (settings.languages), then English and, if it isn't there either, the key itself.
//
// There is no Intl in QuickJS: plurals and date/number formats come from our own rules
// and data (each language's format.json).
import { createStore, useStore } from './store.js';
import { settings } from './settings.js';
import { joinList, midSentence } from './namelistmodel.js';
import { fromGlibc, regionFromEnv } from './regionformat.js';
import { compareNames } from './collate.js';
import { PLURALS } from './plurals.js';
import { languageOfLocale } from './localename.js';
import { lookupChain } from './langchain.js';
import { protectLabel } from './protectmodel.js';

export const FALLBACK = 'en';
// The three languages LordOS lists first everywhere (Settings, the login screen, the Imager); the
// others are added with + (docs/LANGUAGES.md).
export const CORE_LANGUAGES = ['en', 'es', 'pt'];

const cache = new Map();          // 'es/terminal' → flat object
const metas = new Map();          // 'es' → meta.json

function catalog(lang, ns) {
  const k = `${lang}/${ns}`;
  if (cache.has(k)) return cache.get(k);
  let obj = null;
  try {
    const txt = lord.locale.catalog(lang, ns);
    obj = txt ? JSON.parse(txt) : null;
  } catch (e) { console.warn(`i18n: invalid catalog ${k}:`, e.message); }
  cache.set(k, obj);
  return obj;
}

// Available languages: [{ id, name (in its own language), english, plural, user, partial }]. A partial
// language (meta.json "partial": true) translates only part of LordOS; the rest is shown in the next
// preferred language or English (docs/LANGUAGES.md).
export function languages() {
  const out = [];
  for (const l of lord.locale.languages()) {
    let m = {};
    try { m = JSON.parse(l.meta); } catch (e) { continue; }
    metas.set(l.id, m);
    if (!out.some((x) => x.id === l.id)) out.push({ id: l.id, name: m.name || l.id, english: m.english || '', plural: m.plural, region: m.region, user: l.user, partial: m.partial === true });
  }
  return out.sort((a, b) => compareNames(a.name, b.name));
}

function meta(lang) {
  if (!metas.has(lang)) { languages(); if (!metas.has(lang)) metas.set(lang, {}); }    // a language with no meta.json: asked once
  return metas.get(lang);
}

// Initial language: the one chosen in Settings, or the one from the user's region (LANG=pt_BR.UTF-8 → pt),
// or English (FALLBACK). A saved choice always wins.
function initial() {
  const s = settings.get().language;
  if (s) return s;
  try {
    const l = lord.locale.get();
    // zh_TW → zh-Hant, zh_CN → zh-Hans (sdk/localename.js); a language without its desktop texts yet isn't picked
    const lang = languageOfLocale(l.user.LANG || l.system.LANG || '', languages().map((x) => x.id));
    if (lang && lord.locale.catalog(lang, 'shell')) return lang;
  } catch (e) { /* no region */ }
  return FALLBACK;
}

// The region when none was chosen in Settings: the session's LANG (the user's, else the computer's when it
// is of the interface's language), so a computer set up for lt_LT shows its 24-hour clock without a visit
// to Settings, and so does the login screen, which only has the computer's (#45). Debian's usual
// en_US.UTF-8 doesn't turn a Spanish desktop's clock to AM/PM.
let envLocale = null;
function envRegion(lang) {
  try { envLocale = envLocale || lord.locale.get(); return regionFromEnv(envLocale, lang); } catch (e) { return ''; }
}

const LANG0 = initial();
export const locale = createStore({ lang: LANG0, region: settings.get().region || envRegion(LANG0) });

// The server picks the CJK font according to the language (the same ideograph is drawn differently in
// Chinese, Japanese and Korean) and, if the language is right-to-left (meta.json "direction": "rtl"),
// mirrors the interface: rows, start alignment, menus.
function applyNative(l) {
  try {
    lord.text.setLanguage(l.lang);
    lord.text.setDirection(dirOf(l) === 'rtl');
  } catch (e) { /* server without lord.text */ }
}
applyNative(locale.get());
locale.subscribe(() => applyNative(locale.get()));

// Direction of the interface ('rtl' in Arabic, Hebrew, Persian…) and of a standalone text (that of its
// first strong character: an Arabic file name inside an English interface).
// An isolated app (runtime/app-host.js) also gets the direction from lord-server with the language
// (`dir`), so it mirrors like the desktop even if it cannot read that language's meta.json.
function dirOf(l) { return l.dir === 'rtl' || l.dir === 'ltr' ? l.dir : meta(l.lang).direction === 'rtl' ? 'rtl' : 'ltr'; }
export const direction = () => dirOf(locale.get());
export const textDirection = (s) => { try { return lord.text.direction(String(s ?? '')); } catch (e) { return 'ltr'; } };

settings.subscribe(() => {
  const s = settings.get();
  const cur = locale.get();
  const lang = s.language || cur.lang, region = s.region || envRegion(lang);
  if (lang !== cur.lang || region !== cur.region) locale.set({ lang, region });
});

function lookup(lang, key) {
  const dot = key.indexOf('.');
  if (dot < 0) return undefined;
  const c = catalog(lang, key.slice(0, dot));
  return c ? c[key.slice(dot + 1)] : undefined;
}

const fill = (str, vars) => String(str).replace(/\{(\w+)\}/g, (m, k) => (vars && vars[k] != null ? String(vars[k]) : m));

// The languages to look a text up in: the interface language and its parent (es-ES → es, #405), the other preferred
// ones, English (sdk/langchain.js)
const chain = (lang) => lookupChain(lang, settings.get().languages, FALLBACK);

function find(key) {
  for (const l of chain(locale.get().lang)) {
    const v = lookup(l, key);
    if (v !== undefined) return [v, l];
  }
  return [undefined, null];
}

export function t(key, vars) {
  let [v, from] = find(key);
  if (v === undefined) return fill(key, vars);
  if (v && typeof v === 'object') {
    // vars.plural: the number that picks the plural form when {count} is given already formatted
    // (t('files.items', { count: formatNumber(n), plural: n }) → "50.000 elementos")
    const n = Math.abs(Number(vars?.plural ?? vars?.count ?? 0));
    const rule = PLURALS[meta(from).plural] || PLURALS['one-other'];
    v = v[rule(n)] ?? v.other ?? Object.values(v)[0];
  }
  return fill(v, vars);
}

// The English text of a key, whatever the interface language (a line that must also be read by people who don't share
// it, e.g. Mail's legend outside an encrypted message)
export function tEnglish(key, vars) {
  const v = lookup(FALLBACK, key);
  return fill(v === undefined || typeof v === 'object' ? key : v, vars);
}

// Translation if it exists, or null (for strings with their own fallback, e.g. theme.json).
export function tOptional(key, vars) {
  return find(key)[0] === undefined ? null : t(key, vars);
}

// Name of an app: apps.<id> in the catalog (the user's language, then English), else manifest.json's
// name (English).
export const appName = (app) => (app ? (find(`apps.${app.id}`)[0] ?? app.name) : '');

// ---- formats (date, time, numbers) ----

const clock24 = () => settings.get().clock?.hour24 || 'auto';

// glibc's formats for a region (sdk/regionformat.js), for a region whose language has no format.json.
// An isolated app can't read them: lord-server publishes them with the language (`rf`, sdk/privacy.js).
const glibcCache = new Map();
export function regionData(region) {
  const l = locale.get();
  if (l.rf !== undefined) return l.rf;
  if (!region) return null;
  if (!glibcCache.has(region)) {
    let g = null;
    try { g = typeof lord.locale.formats === 'function' ? fromGlibc(lord.locale.formats(region)) : null; } catch (e) { /* not generated */ }
    glibcCache.set(region, g);
  }
  return glibcCache.get(region);
}

// Day and month names in the interface language; date order,
// separators and 12/24 h clock according to the region (es_AR, pt_BR, en_US…).
function formats() {
  const { lang, region } = locale.get();
  const names = catalog(lang, 'format') || catalog(FALLBACK, 'format') || {};
  const rlang = region ? region.split('_')[0] : lang.split('-')[0];
  // the region is of the interface language (zh_TW for zh-Hant or zh-Hans, pt_PT for pt): that language's
  // own format.json with the region's variant
  const own = rlang === lang.split('-')[0];
  // a region in a language LordOS isn't translated into (lt_LT with English names): glibc's clock,
  // date order and separators for it, over the interface language's
  const rbase = (own ? catalog(lang, 'format') : catalog(rlang, 'format')) || { ...names, ...(regionData(region) || {}) };
  const r = { ...rbase, ...(rbase.regions?.[region] || {}) };
  // native digits and their separators ("native": { "digits": "۰۱۲۳۴۵۶۷۸۹", "decimal": "٫", "group": "٬" }
  // in fa, ar, bn): only with a region of the language itself, so English with region fa_IR keeps 0–9
  // and "1,234.5", and Arabic with ar_MA ("native": null) writes them as Morocco does
  const nat = own && r.native && typeof r.native.digits === 'string' && [...r.native.digits].length === 10 ? r.native : null;
  return {
    ...names,
    date: { ...(names.date || {}), numeric: r.date?.numeric || names.date?.numeric, ...(own ? r.date : {}) },
    // Settings → Date & Time can force a 24-hour or 12-hour clock over the region's
    decimal: (nat && nat.decimal) || r.decimal, group: (nat && nat.group) || r.group,
    hour12: clock24() === '24' ? false : clock24() === '12' ? true : r.hour12,
    am: own ? r.am : names.am || r.am, pm: own ? r.pm : names.pm || r.pm,
    digits: nat ? [...nat.digits] : null,
  };
}

// 0–9 → the language's own digits, when its format.json has them ("native")
const nativeDigits = (s, f) => (f.digits ? String(s).replace(/[0-9]/g, (d) => f.digits[d]) : String(s));

const pad = (n) => String(n).padStart(2, '0');

// style: 'short' (Thu Oct 15), 'long' (Thursday, October 15, 2026), 'numeric' (10/15/2026)
export function formatDate(d, style = 'short') {
  const f = formats();
  const day = d.getDate(), month = d.getMonth(), year = d.getFullYear(), wd = d.getDay();
  const pattern = f.date?.[style] || '{dd}/{mm}/{yyyy}';
  return nativeDigits(fill(pattern, {
    weekday: f.weekdays?.[wd] ?? wd, wd: f.weekdaysShort?.[wd] ?? wd, day, dd: pad(day),
    month: f.months?.[month] ?? month + 1, mon: f.monthsShort?.[month] ?? month + 1, mm: pad(month + 1), yyyy: year,
  }), f);
}

// Month name (0 = January) in the interface language: monthName(9) → "October", monthName(9, true) → "Oct".
export function monthName(m, short = false) {
  const f = formats();
  return (short ? f.monthsShort : f.months)?.[m] ?? String(m + 1);
}

// Weekday name (0 = Sunday) in the interface language: weekdayName(1) → "Mon".
export function weekdayName(wd, short = true) {
  const f = formats();
  return (short ? f.weekdaysShort : f.weekdays)?.[wd] ?? String(wd);
}

// names in a sentence: "A, B and C", by the language of the interface (namelistmodel.js)
export const formatList = (items) => { const { lang } = locale.get(); return joinList(items, (catalog(lang, 'format') || {}).list || (catalog(lang.split('-')[0], 'format') || {}).list, lang); };
// a label that begins with a common noun, inside a sentence
export const inSentence = (s) => midSentence(s, locale.get().lang);

export function formatTime(d, { seconds = false } = {}) {
  const f = formats();
  let h = d.getHours();
  const m = pad(d.getMinutes()), s = seconds ? `:${pad(d.getSeconds())}` : '';
  if (f.hour12) {
    const ap = h < 12 ? f.am || 'AM' : f.pm || 'PM';
    h = h % 12 || 12;
    return nativeDigits(`${h}:${m}${s} ${ap}`, f);
  }
  return nativeDigits(`${pad(h)}:${m}${s}`, f);
}

export function formatNumber(n, digits = null) {
  const f = formats();
  const dec = f.decimal || '.', group = f.group ?? ',';
  const fixed = digits == null ? String(n) : Number(n).toFixed(digits);
  const [i, frac] = fixed.split('.');
  const neg = i.startsWith('-');
  const int = (neg ? i.slice(1) : i).replace(/\B(?=(\d{3})+(?!\d))/g, group);
  return nativeDigits(`${neg ? '-' : ''}${int}${frac ? dec + frac : ''}`, f);
}

// Hook: re-renders when the language or region changes.
export function useLocale() {
  const l = useStore(locale);
  return { ...l, dir: direction(), t, formatDate, formatTime, formatNumber };
}

// Interface language: also moves it to the front of the preferred list when there is one.
export function setLanguage(lang) {
  const p = settings.get().languages;
  settings.set(Array.isArray(p) ? { language: lang, languages: [lang, ...p.filter((x) => x !== lang)] } : { language: lang });
}

// Preferred languages in order (Settings → Language & Region): the first is the interface language;
// when a text isn't translated the next ones are used. Without a saved list: the current language
// and then en, es, pt.
export function preferredLanguages() {
  const cur = locale.get().lang;
  const p = settings.get().languages;
  const list = Array.isArray(p) && p.length ? p.filter((x) => typeof x === 'string' && x) : CORE_LANGUAGES;
  return [cur, ...list.filter((x) => x !== cur)];
}

export function setPreferredLanguages(list) {
  const clean = [...new Set(list)].filter((x) => typeof x === 'string' && x);
  if (clean.length) settings.set({ languages: clean, language: clean[0] });
}

// After Settings moves the person's LANG (~/.config/locale.conf): read it again, so a region the person never chose
// shows the one LANG now says (the session's LANG is otherwise read once).
export function refreshRegion() {
  envLocale = null;
  const s = settings.get();
  const region = s.region || envRegion(locale.get().lang);
  if (region !== locale.get().region) locale.set((l) => ({ ...l, region }));
}

// After installing or editing a language pack.
export function reloadCatalogs() {
  cache.clear();
  glibcCache.clear();
  metas.clear();
  locale.set((l) => ({ ...l }));
}

// The words under the lock where a protected window is in a capture (lord-server draws them: paint_protected_fill), in
// the person's language, set again when it changes. Only the desktop's own process has lord.media.setProtectedLabel (an
// isolated app's has not, and node tests have no lord at all).
function applyProtectedLabel() {
  if (typeof lord === 'undefined' || typeof lord.media?.setProtectedLabel !== 'function') return;
  try { lord.media.setProtectedLabel(protectLabel(t('privacy.protectedCapture'))); } catch (e) { /* not this process's */ }
}
applyProtectedLabel();
locale.subscribe(applyProtectedLabel);
