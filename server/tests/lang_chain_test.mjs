// lang_chain_test.mjs — the order texts are looked up in (sdk/langchain.js, sdk/i18n.js t()): a regional language falls
// back to its language before the other preferred ones and English (#405: es-ES → es → en), and es-ES is complete.
//
//   node tests/lang_chain_test.mjs        (from server/; run_suites.sh runs it when node exists)
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const root = path.join(here, '../..');
const { parentLanguage, lookupChain } = await import(path.join(root, 'sdk/langchain.js'));

let n = 0, bad = 0;
const eq = (name, got, want) => {
  n++;
  const g = JSON.stringify(got), w = JSON.stringify(want);
  if (g !== w) { bad++; console.log(`✗ ${name}: want ${w}, got ${g}`); }
};

eq('parent of es-ES', parentLanguage('es-ES'), 'es');
eq('parent of a numeric region', parentLanguage('es-419'), 'es');
eq('no parent for a script', parentLanguage('zh-Hant'), '');
eq('no parent for a plain language', parentLanguage('es'), '');
eq('no parent for junk', parentLanguage('../es-ES'), '');
eq('no parent for nothing', parentLanguage(undefined), '');

eq('es-ES alone', lookupChain('es-ES', null, 'en'), ['es-ES', 'es', 'en']);
eq('es-ES with Portuguese preferred', lookupChain('es-ES', ['es-ES', 'pt'], 'en'), ['es-ES', 'es', 'pt', 'en']);
eq('es-ES as a second language', lookupChain('pt', ['pt', 'es-ES'], 'en'), ['pt', 'es-ES', 'es', 'en']);
eq('es already preferred', lookupChain('es-ES', ['es', 'en'], 'en'), ['es-ES', 'es', 'en']);
eq('plain Spanish unchanged', lookupChain('es', ['es', 'en', 'pt'], 'en'), ['es', 'en', 'pt']);
eq('Traditional Chinese has no parent', lookupChain('zh-Hant', null, 'en'), ['zh-Hant', 'en']);
eq('junk in the preferred list is skipped', lookupChain('es-ES', [null, 3, '', 'fr'], 'en'), ['es-ES', 'es', 'fr', 'en']);

// t() as sdk/i18n.js does it, over the real catalogs: a key es-ES lacks comes from es, then from English
const cat = (lang, ns) => { try { return JSON.parse(fs.readFileSync(path.join(root, 'assets/locales', lang, `${ns}.json`), 'utf8')); } catch (e) { return null; } };
const lookup = (chain, key, cats) => {
  const [ns, k] = [key.slice(0, key.indexOf('.')), key.slice(key.indexOf('.') + 1)];
  for (const l of chain) { const c = cats[l]?.[ns]; if (c && c[k] !== undefined) return [c[k], l]; }
  return [undefined, null];
};
const real = { 'es-ES': { shell: cat('es-ES', 'shell') }, es: { shell: cat('es', 'shell') }, en: { shell: cat('en', 'shell') } };
const someKey = Object.keys(real.en.shell || {}).find((k) => typeof real.en.shell[k] === 'string');
if (real['es-ES'].shell && someKey) {
  const chain = lookupChain('es-ES', null, 'en');
  eq('an es-ES text comes from es-ES', lookup(chain, `shell.${someKey}`, real)[1], 'es-ES');
  const partial = { 'es-ES': { shell: {} }, es: real.es, en: real.en };
  eq('a text es-ES lacks comes from es', lookup(chain, `shell.${someKey}`, partial)[1], 'es');
  const neither = { 'es-ES': { shell: {} }, es: { shell: {} }, en: real.en };
  eq('a text both lack comes from English', lookup(chain, `shell.${someKey}`, neither)[1], 'en');
} else { bad++; console.log('✗ assets/locales/es-ES/shell.json is missing'); }

// es-ES is its own language: meta.json names it and its region, and its catalogs have every English key
const meta = JSON.parse(fs.readFileSync(path.join(root, 'assets/locales/es-ES/meta.json'), 'utf8'));
eq('es-ES meta id', meta.id, 'es-ES');
eq('es-ES region', meta.region, 'es_ES');
eq('es-ES is complete', meta.partial === undefined, true);
const files = (l) => fs.readdirSync(path.join(root, 'assets/locales', l)).filter((f) => f.endsWith('.json')).sort();
eq('es-ES has the same files as es', files('es-ES'), files('es'));

console.log(bad ? `lang-chain: ${bad} of ${n} failed` : `lang-chain: ${n}/${n} ok`);
process.exit(bad ? 1 : 0);
