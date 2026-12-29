// i18n-check.mjs — checks the LordOS language catalogs.
//
//   node tools/i18n-check.mjs            every language in assets/locales
//   node tools/i18n-check.mjs pt         just one (or a pack: path to lordos-lang-xx.json)
//
// Reports: keys used in the code (t('namespace.key')) that are not in the reference
// catalog (en), keys each language is missing or has in excess compared to en, and
// {x} variables that do not match. Exits with code 1 if something is missing. A partial language
// (meta.json "partial": true, docs/LANGUAGES.md) may miss keys: those fall back to English, and the
// check prints its coverage instead of failing (and of the core set, tools/i18n-core.json); its variables
// must still match, and each plural object must have exactly the forms of the language's plural rule
// (sdk/plurals.js).
// With every language it also runs tools/err-check.mjs: error/status codes used by the server
// without an English string, and prose (or Spanish) in ERR lines and JS exceptions, tools/native-err-check.mjs: the one-word
// reasons of lord-vault and the safes, each with its text, and
// tools/brand-check.mjs: third-party brand names in the catalogs, Help, README and CHANGELOG, and (0.8.9.6)
// tools/desc-check.mjs: an app or LordOS program without an English description, and tools/gen-open-desktop.mjs: the
// names of LordOS's file-handler entries for Linux apps (packaging/desktop/open/) against the catalogs, and (#405)
// tools/voseo-check.mjs: a vos form or Rioplatense word in Spanish (Spain), es-ES.
// (0.8.10.3) It also fails on a key put together in the code (tr(`ns.part.${x}`)) that no English key can match, on an
// item of the menu bar with no name (sdk/menubarmodel.js barItemKey), which showed a raw key in Settings, and on a text of
// es-ES that is no longer es's converted (tools/es-es/convert.mjs).
// (0.8.10.6) And on a key that t() doesn't get where it is written (a condition, a table), when English has others beside it.
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { checkErrors } from './err-check.mjs';
import { checkNative } from './native-err-check.mjs';
import { checkBrands } from './brand-check.mjs';
import { checkOpenDesktop } from './gen-open-desktop.mjs';
import { checkDescriptions } from './desc-check.mjs';
import { checkVoseo } from './voseo-check.mjs';
import { staleTexts } from './es-es/convert.mjs';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const { PLURALS, pluralCategories } = await import(path.join(root, 'sdk/plurals.js'));   // the rules sdk/i18n.js uses
const dir = path.join(root, 'assets/locales');
const REF = 'en';

function loadLang(id) {
  if (id.endsWith('.json') && fs.existsSync(id)) {
    const pack = JSON.parse(fs.readFileSync(id, 'utf8'));
    const { format, ...cats } = pack.catalogs;      // format.json is not texts
    return { id: pack.meta.id, cats, partial: pack.meta.partial === true, plural: pack.meta.plural };
  }
  const cats = {};
  for (const f of fs.readdirSync(path.join(dir, id))) {
    if (f.endsWith('.json') && f !== 'meta.json' && f !== 'format.json') cats[f.slice(0, -5)] = JSON.parse(fs.readFileSync(path.join(dir, id, f), 'utf8'));
  }
  let meta = {};
  try { meta = JSON.parse(fs.readFileSync(path.join(dir, id, 'meta.json'), 'utf8')); } catch (e) { /* en */ }
  return { id, cats, partial: meta.partial === true, plural: meta.plural || 'one-other' };
}

const flat = (cats) => Object.fromEntries(Object.entries(cats).flatMap(([ns, o]) => Object.entries(o).map(([k, v]) => [`${ns}.${k}`, v])));
const vars = (v) => [...new Set((typeof v === 'object' ? Object.values(v).join(' ') : String(v)).match(/\{\w+\}/g) || [])].sort().join(',');

// keys used in the code
// (tOptional has a fallback of its own, so it never shows a key.) templates: the ones put together, as the text between the ${…}: "settings.dock.menubar.${id}" → ['settings.dock.menubar.', '']
// barItems: the ids registered with registerStatusItem('id', …)
// loose: every other '…' that looks like a key ({ ok: 'shell.x.done' }, a ? 'shell.x.a' : 'shell.x.b'), which t() gets later
const templates = new Map(), barItems = new Map(), loose = new Map();
function usedKeys() {
  const out = new Map();
  const walk = (d) => {
    for (const e of fs.readdirSync(d, { withFileTypes: true })) {
      const p = path.join(d, e.name);
      if (e.isDirectory()) { if (!['node_modules', 'assets'].includes(e.name)) walk(p); continue; }
      if (!/\.(jsx?|mjs)$/.test(e.name) || e.name.endsWith('.bundle.js')) continue;
      const src = fs.readFileSync(p, 'utf8').replace(/^\s*\/\/.*$/gm, '');
      for (const m of src.matchAll(/\b(?:t|T|tr)\(\s*'([a-z][\w-]*\.[\w.-]+)'/g)) out.set(m[1], path.relative(root, p));
      for (const m of src.matchAll(/\b(?:t|T|tr)\(\s*`([a-z][\w-]*\.(?:[^`$]|\$\{(?:[^{}`]|\{[^{}]*\})*\})*)`/g)) {
        if (m[1].includes('${')) templates.set(m[1], path.relative(root, p));
      }
      for (const m of src.matchAll(/(['"`])([a-z][\w-]*(?:\.[\w-]+)+)\1/g)) loose.set(m[2], path.relative(root, p));
      for (const m of src.matchAll(/\bregisterStatusItem\(\s*'([\w-]+)'/g)) barItems.set(m[1], path.relative(root, p));
    }
  };
  for (const d of ['apps', 'themes', 'sdk']) walk(path.join(root, d));
  return out;
}

const ref = flat(loadLang(REF).cats);
let bad = 0;
for (const [k, file] of usedKeys()) if (!(k in ref)) { console.log(`✗ ${k} (used in ${file}) is not in ${REF}`); bad++; }
const refKeys = Object.keys(ref);
// a key in a condition or a table: reported when English has others beside it (the same words up to
// the last dot), so that a file's name or an error's code isn't taken for one. The beginning of others is no key either
const beside = new Set(refKeys.map((k) => k.slice(0, k.lastIndexOf('.') + 1)).filter((k) => k.split('.').length > 2));
for (const [k, file] of loose) if (!(k in ref) && beside.has(k.slice(0, k.lastIndexOf('.') + 1)) && !refKeys.some((r) => r.startsWith(`${k}.`))) { console.log(`✗ '${k}' (in ${file}) is not in ${REF}`); bad++; }
for (const [tpl, file] of templates) {
  const re = new RegExp(`^${tpl.split(/\$\{(?:[^{}]|\{[^{}]*\})*\}/).map((x) => x.replace(/[.*+?^()|[\]\\{}$]/g, '\\$&')).join('.+')}$`);
  if (!refKeys.some((k) => re.test(k))) { console.log(`✗ \`${tpl}\` (used in ${file}) matches no key of ${REF}`); bad++; }
}
// The bar's items that can be moved are named in Settings → Desktop & Dock → Order of the items, the style's own included
const { barItemKey } = await import(path.join(root, 'sdk/menubarmodel.js'));
for (const id of ['keyboard', 'search', 'bell']) if (!barItems.has(id)) barItems.set(id, 'apps/settings/Dock.jsx');
for (const [id, file] of barItems) {
  const key = barItemKey(id);
  if (!key || !(key in ref)) { console.log(`✗ the menu bar's item '${id}' (${file}) has no name: sdk/menubarmodel.js BAR_ITEM_KEYS${key ? `, ${key} is not in ${REF}` : ''}`); bad++; }
}

// (0.8.9.6.2) The labels a theme's theme.json shows in Settings (its options' label, hint and choices) are English keys
// too: shell.* or the theme's own namespace theme-<id> (sdk/thememeta.js; lordos-theme-kit copies a community theme's
// locales/<lang>.json to assets/locales/<lang>/theme-<id>.json, so every language is checked below like LordOS's own).
// An option sdk/thememeta.js would drop (another theme's namespace, a bad key) is reported as well.
const { cleanThemeMeta } = await import(path.join(root, 'sdk/thememeta.js'));
for (const id of fs.readdirSync(path.join(root, 'themes'))) {
  const f = path.join(root, 'themes', id, 'theme.json');
  if (!fs.existsSync(f)) continue;
  let meta;
  try { meta = JSON.parse(fs.readFileSync(f, 'utf8')); } catch (e) { console.log(`✗ themes/${id}/theme.json: ${e.message}`); bad++; continue; }
  const raw = Array.isArray(meta.options) ? meta.options.slice(0, 8) : [];
  const opts = cleanThemeMeta(meta, id).options;
  if (opts.length !== raw.length) { console.log(`✗ themes/${id}/theme.json: ${raw.length - opts.length} option(s) dropped by sdk/thememeta.js`); bad++; }
  for (const o of opts) {
    for (const k of [o.label, o.hint, ...(o.choices || []).map((c) => c[1])].filter(Boolean)) {
      if (!(k in ref)) { console.log(`✗ ${k} (themes/${id}/theme.json) is not in ${REF}`); bad++; }
    }
  }
}

// The core set (tools/i18n-core.json): the English keys a new language translates first.
const CORE = JSON.parse(fs.readFileSync(path.join(root, 'tools/i18n-core.json'), 'utf8')).namespaces;
const inCore = (k) => {
  const dot = k.indexOf('.'), sel = CORE[k.slice(0, dot)], rest = k.slice(dot + 1);
  return sel === '*' || (Array.isArray(sel) && sel.some((p) => (p.endsWith('.') ? rest.startsWith(p) : rest === p)));
};
const coreKeys = Object.keys(ref).filter(inCore);
for (const [ns, sel] of Object.entries(CORE)) {
  const sels = sel === '*' ? [''] : sel;
  for (const p of sels) if (!coreKeys.some((k) => k.startsWith(`${ns}.${p}`))) { console.log(`✗ tools/i18n-core.json: ${ns} ${p || '*'} matches no English key`); bad++; }
}

const langs = process.argv[2] ? [process.argv[2]] : fs.readdirSync(dir).filter((d) => d !== REF && fs.existsSync(path.join(dir, d, 'meta.json')));
for (const id of langs) {
  const l = loadLang(id);
  const cur = flat(l.cats);
  const missing = Object.keys(ref).filter((k) => !(k in cur));
  const extra = Object.keys(cur).filter((k) => !(k in ref));
  const varDiff = Object.keys(ref).filter((k) => k in cur && vars(ref[k]) !== vars(cur[k]));
  const have = Object.keys(ref).length - missing.length;
  // plurals: the language's rule must exist, and each translated plural object has exactly its forms
  // ("few" and "many" in Russian, the six Arabic ones, only "other" in Japanese)
  const forms = pluralCategories(l.plural || 'one-other');
  if (!forms) { console.log(`✗ ${l.id}: unknown plural rule "${l.plural}" (one of: ${Object.keys(PLURALS).join(', ')})`); bad++; }
  const pluralBad = forms ? Object.entries(cur).filter(([, v]) => v && typeof v === 'object').map(([k, v]) => {
    const has = Object.keys(v), lack = forms.filter((c) => !has.includes(c)), more = has.filter((c) => c !== 'other' && !forms.includes(c));   // "other" is always allowed (CLDR's form for fractions)
    return lack.length || more.length ? `  plural  ${k}: ${lack.length ? `needs ${lack.join(', ')}` : ''}${lack.length && more.length ? '; ' : ''}${more.length ? `${l.plural} has no ${more.join(', ')}` : ''}` : null;
  }).filter(Boolean) : [];
  console.log(`${l.id}: ${Object.keys(cur).length}/${Object.keys(ref).length} keys` +
    `${l.partial ? ` (partial: ${(100 * have / Object.keys(ref).length).toFixed(1)}%, the rest in English)` : ''}` +
    `${missing.length && !l.partial ? `, ${missing.length} missing` : ''}${extra.length ? `, ${extra.length} extra` : ''}${varDiff.length ? `, different variables in ${varDiff.length}` : ''}`);
  if (l.partial) {
    // per namespace: complete ones by name, the started ones with their share
    const byNs = {};
    for (const k of Object.keys(ref)) { const ns = k.slice(0, k.indexOf('.')); (byNs[ns] ||= [0, 0])[1]++; if (k in cur) byNs[ns][0]++; }
    const done = Object.keys(byNs).filter((ns) => byNs[ns][0] === byNs[ns][1]);
    const started = Object.keys(byNs).filter((ns) => byNs[ns][0] && byNs[ns][0] < byNs[ns][1]);
    const coreHave = coreKeys.filter((k) => k in cur).length;
    console.log(`  core set (tools/i18n-core.json): ${coreHave}/${coreKeys.length}`);
    console.log(`  complete: ${done.join(', ') || '—'}`);
    if (started.length) console.log(`  started: ${started.map((ns) => `${ns} ${byNs[ns][0]}/${byNs[ns][1]}`).join(', ')}`);
  } else for (const k of missing) console.log(`  missing ${k}`);
  for (const k of extra) console.log(`  extra   ${k}`);
  for (const k of varDiff) console.log(`  vars    ${k}: ${vars(ref[k])} ≠ ${vars(cur[k])}`);
  for (const line of pluralBad) console.log(line);
  bad += (l.partial ? 0 : missing.length) + varDiff.length + pluralBad.length;
}
if (!process.argv[2]) {
  const od = checkOpenDesktop().problems;
  for (const m of od) console.log(`open-desktop: ${m}`);
  bad += checkErrors().problems.length + checkNative().problems.length + checkBrands().problems.length + od.length;
  // (#405) Spanish (Spain) stays in tú: no vos form or Rioplatense word in es-ES (tools/voseo-check.mjs)
  bad += checkVoseo().problems.length;
  // (0.8.10.3) and says what es says now
  const old = staleTexts();
  for (const k of old) console.log(`✗ es-ES ${k}: out of date with es (run node tools/es-es/convert.mjs; a correction goes in tools/es-es/fixes.json)`);
  console.log(`es-ES against es: ${old.length ? `${old.length} problem(s)` : 'ok'}`);
  bad += old.length;
  // (0.8.9.6) every LordOS app and program says what it is, in English at least (tools/desc-check.mjs)
  const d = checkDescriptions();
  for (const p of d.problems) console.log(`✗ ${p}`);
  bad += d.problems.length;
}
process.exit(bad ? 1 : 0);
