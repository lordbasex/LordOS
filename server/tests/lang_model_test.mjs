// lang_model_test.mjs — the rules of Settings → Language & Region → Preferred languages (apps/settings/langmodel.js):
// how many languages LordOS is in, what each row says, when Remove, Use as primary and the arrows are on and what each
// does to the list; and the new texts in every language (every plural form there, the count in each).
//
//   node tests/lang_model_test.mjs        (from server/; run_suites.sh runs it when node exists)
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const root = path.join(here, '../..');
const M = await import(path.join(root, 'apps/settings/langmodel.js'));
const { pluralCategories } = await import(path.join(root, 'sdk/plurals.js'));

let n = 0, bad = 0;
const eq = (name, got, want) => {
  n++;
  const g = JSON.stringify(got), w = JSON.stringify(want);
  if (g !== w) { bad++; console.log(`✗ ${name}: want ${w}, got ${g}`); }
};
const ok = (name, cond, extra = '') => { n++; if (!cond) { bad++; console.log(`✗ ${name}${extra ? `: ${extra}` : ''}`); } };

// ---- the count ----
const langs = [{ id: 'en' }, { id: 'es' }, { id: 'fr' }, { id: 'xx', user: true }, { id: 'yy', partial: true }];
eq('bundled languages translated in full are counted; a pack and a partial one are not', M.shippedCount(langs), 3);
eq('no list, no count', [M.shippedCount(null), M.shippedCount([]), M.shippedCount([null, {}])], [0, 0, 0]);
// the real list: one folder per language in assets/locales, as lord.locale.languages() gives them
const dir = path.join(root, 'assets/locales');
const real = fs.readdirSync(dir).filter((id) => fs.existsSync(path.join(dir, id, 'shell.json'))).map((id) => {
  let m = {};
  try { m = JSON.parse(fs.readFileSync(path.join(dir, id, 'meta.json'), 'utf8')); } catch (e) { /* en */ }
  return { id, partial: m.partial === true, plural: m.plural || 'one-other' };
});
eq('the count of the shipped catalogs is the number of their folders translated in full', M.shippedCount(real), real.filter((l) => !l.partial).length);
ok('and LordOS ships more than thirty', M.shippedCount(real) > 30, String(M.shippedCount(real)));

// ---- what a row says ----
eq('Primary, Second, Third, then nothing', [0, 1, 2, 3, 4, 10].map(M.positionOf), ['primary', 'second', 'third', '', '', '']);
eq('no place, no word', [M.positionOf(-1), M.positionOf(undefined)], ['', '']);

// ---- the buttons ----
const L = ['es', 'en', 'pt', 'fr'];
eq('Remove: on for any language of a list of several', L.map((x) => M.canRemove(L, x)), [true, true, true, true]);
eq('Remove: off for the only language, for one not in the list, for nothing selected', [M.canRemove(['es'], 'es'), M.canRemove(L, 'de'), M.canRemove(L, null), M.canRemove(null, 'es')], [false, false, false, false]);
eq('Use as primary: off for the first, on for the others', L.map((x) => M.canPromote(L, x)), [false, true, true, true]);
eq('Use as primary: off for one not in the list or nothing selected', [M.canPromote(L, 'de'), M.canPromote(L, undefined), M.canPromote(undefined, 'es')], [false, false, false]);
eq('Move up: off for the first', L.map((x) => M.canMove(L, x, -1)), [false, true, true, true]);
eq('Move down: off for the last', L.map((x) => M.canMove(L, x, 1)), [true, true, true, false]);
eq('a move of nothing, of one not there, or by two is refused', [M.canMove(L, 'de', 1), M.canMove(L, 'en', 0), M.canMove(L, 'en', 2)], [false, false, false]);

// ---- what they do ----
eq('Use as primary puts it first and keeps the others in order', M.promoted(L, 'pt'), ['pt', 'es', 'en', 'fr']);
ok('Use as primary on the first changes nothing (the same list)', M.promoted(L, 'es') === L);
eq('Move up', M.moved(L, 'pt', -1), ['es', 'pt', 'en', 'fr']);
eq('Move down', M.moved(L, 'es', 1), ['en', 'es', 'pt', 'fr']);
ok('a refused move gives the same list', M.moved(L, 'es', -1) === L && M.moved(L, 'fr', 1) === L);
eq('Remove takes it out and selects the one before it', M.removed(L, 'pt'), { list: ['es', 'en', 'fr'], sel: 'en' });
eq('Remove of the first selects the new first', M.removed(L, 'es'), { list: ['en', 'pt', 'fr'], sel: 'en' });
eq('Remove of the only language changes nothing', M.removed(['es'], 'es'), { list: ['es'], sel: 'es' });
eq('a language added becomes the first', M.added(L, 'de'), ['de', 'es', 'en', 'pt', 'fr']);
eq('one already in the list moves to the front, once', M.added(L, 'pt'), ['pt', 'es', 'en', 'fr']);
eq('added to nothing', M.added(null, 'de'), ['de']);
ok('none of them changes the list given', JSON.stringify(L) === JSON.stringify(['es', 'en', 'pt', 'fr']));

// ---- the address ----
ok('Ask for a language goes to the site\'s language page', /^https:\/\/lordos\.org\/language\/(#[a-z-]+)?$/.test(M.LANGUAGE_REQUEST_URL), M.LANGUAGE_REQUEST_URL);
// lord.apps.launchUri takes letters, digits and :/.-_@[]?=&%#+~,; (server/src/apps.c apps_launch_uri)
ok('with only the characters the launcher takes', /^[A-Za-z0-9:/.\-_@[\]?=&%#+~,;]+$/.test(M.LANGUAGE_REQUEST_URL));
ok('and the site has that part of the page', fs.readFileSync(path.join(root, 'web/src/language.html'), 'utf8').includes(`id="${M.LANGUAGE_REQUEST_URL.split('#')[1]}"`));

// ---- the texts, in every language ----
const KEYS = ['lang.count', 'lang.second', 'lang.third', 'lang.addButton', 'lang.removeButton', 'lang.makePrimary', 'lang.inList', 'lang.missing.title', 'lang.missing.text', 'lang.missing.all',
  'lang.missing.ask', 'lang.missing.noBrowser'];
for (const l of real) {
  const cat = JSON.parse(fs.readFileSync(path.join(dir, l.id, 'settings.json'), 'utf8'));
  ok(`${l.id}: every new text is there`, KEYS.every((k) => cat[k]), KEYS.filter((k) => !cat[k]).join(' '));
  for (const k of ['lang.count', 'lang.missing.all']) {
    const v = cat[k] || {};
    eq(`${l.id}: ${k} has the forms of its plural rule`, Object.keys(v), pluralCategories(l.plural));
    // the form used for the real count says the count
    ok(`${l.id}: ${k} says the number in the forms a count of thirty or more uses`, ['few', 'many', 'other'].filter((c) => v[c]).every((c) => v[c].includes('{count}')));
  }
  ok(`${l.id}: Add language… ends with an ellipsis (it opens a pop-up)`, String(cat['lang.addButton']).endsWith('…'));
  ok(`${l.id}: Second and Third are two words`, cat['lang.second'] !== cat['lang.third'] && cat['lang.second'] !== cat['lang.primary']);
  ok(`${l.id}: the old icon button's tooltip is gone`, !('lang.remove' in cat));
}

// ---- Settings' search finds the page by the new texts ("add language") ----
const { SECTION_KEYS } = await import(path.join(root, 'apps/settings/searchkeys.js'));
const { sectionWords, foldSearch } = await import(path.join(root, 'apps/settings/searchmodel.js'));
ok('the search index has the page\'s new texts', ['settings.lang.addButton', 'settings.lang.removeButton', 'settings.lang.makePrimary', 'settings.lang.missing.ask', 'settings.lang.missing.title']
  .every((k) => (SECTION_KEYS.language || []).includes(k)), JSON.stringify((SECTION_KEYS.language || []).filter((k) => k.includes('lang.'))));
for (const l of real) {
  const cats = {};
  for (const f of fs.readdirSync(path.join(dir, l.id))) if (f.endsWith('.json')) cats[f.slice(0, -5)] = JSON.parse(fs.readFileSync(path.join(dir, l.id, f), 'utf8'));
  const tr = (k) => { const i = k.indexOf('.'); const v = (cats[k.slice(0, i)] || {})[k.slice(i + 1)]; return typeof v === 'string' ? v : ''; };
  const words = foldSearch(sectionWords('language', tr));
  for (const k of ['lang.addButton', 'lang.makePrimary', 'lang.missing.ask']) {
    const q = foldSearch(cats.settings[k].replace(/…$/, ''));
    ok(`${l.id}: a search for "${cats.settings[k]}" finds Language & Region`, words.includes(q));
  }
}
ok('"add language" finds the page in English', foldSearch(sectionWords('language', (k) => JSON.parse(fs.readFileSync(path.join(dir, 'en/settings.json'), 'utf8'))[k.replace(/^settings\./, '')] || '')).includes('add language'));

console.log(`lang-model-test: ${n - bad}/${n} checks passed`);
process.exit(bad ? 1 : 0);
