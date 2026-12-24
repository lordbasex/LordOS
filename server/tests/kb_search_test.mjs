// kb_search_test.mjs — Settings → Keyboard → Add finds a layout by its language or country in the interface's language,
// with or without its accents (apps/settings/kbsearchmodel.js). xkb-data's names are English only: "espanol" and
// "español" found nothing in a Spanish session (QA 0.8.10.3).
//
//   node tests/kb_search_test.mjs        (from server/; run_suites.sh runs it when node exists)
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.join(path.dirname(fileURLToPath(import.meta.url)), '../..');
const { layoutWords, rowMatches } = await import(path.join(root, 'apps/settings/kbsearchmodel.js'));
const { foldSearch } = await import(path.join(root, 'apps/settings/searchmodel.js'));
const cat = (lang, ns) => JSON.parse(fs.readFileSync(path.join(root, 'assets/locales', lang, `${ns}.json`), 'utf8'));
let n = 0, bad = 0;
const eq = (name, got, want) => { n++; if (got !== want) { bad++; console.log(`✗ ${name}: want ${want}, got ${got}`); } };

const words = layoutWords(cat('en', 'languages'));
const LAYOUTS = [['us', 'English (US)'], ['latam', 'Spanish (Latin American)'], ['es', 'Spanish'], ['es', 'Catalan (Spain, with middle-dot L)'], ['br', 'Portuguese (Brazil)'], ['de', 'German'],
  ['ca', 'French (Canada)'], ['jp', 'Japanese'], ['ara', 'Arabic'], ['custom', 'A user-defined custom Layout']];
const found = (lang, q) => {
  const L = { languages: cat(lang, 'languages'), countries: cat(lang, 'countries') };
  const name = (key) => { const [ns, k] = key.split('.'); return L[ns][k] || null; };
  return LAYOUTS.filter(([id, x]) => rowMatches([id, x, words(id, x, name)], q, foldSearch)).map(([, x]) => x).join(', ');
};
const spanish = 'Spanish (Latin American), Spanish';
for (const lang of ['es', 'es-ES']) {
  for (const q of ['español', 'espanol', 'ESPAÑOL', '  espanol ', 'spanish']) eq(`${lang}: "${q}"`, found(lang, q), spanish);
  eq(`${lang}: aleman`, found(lang, 'aleman'), 'German');
  eq(`${lang}: the country`, found(lang, 'espana'), 'Spanish, Catalan (Spain, with middle-dot L)');
  eq(`${lang}: brasil`, found(lang, 'brasil'), 'Portuguese (Brazil)');
}
eq('de: spanisch', found('de', 'spanisch'), spanish);
eq('ja: スペイン語', found('ja', 'スペイン語'), spanish);
eq('en: spanish', found('en', 'spanish'), spanish);
eq('its id still finds it', found('es', 'latam'), 'Spanish (Latin American)');
eq('nothing', found('es', 'klingon'), '');
eq('no catalogs: xkb\'s name', rowMatches(['es', 'Spanish', layoutWords(null)('es', 'Spanish', () => null)], 'spanish', foldSearch), true);

console.log(bad ? `kb-search: ${bad} of ${n} failed` : `kb-search: ${n}/${n} ok`);
process.exit(bad ? 1 : 0);
