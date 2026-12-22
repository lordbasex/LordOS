// themes/greeter/language.js: which language the login and lock screen shows (GitHub #341).
// It follows the computer's language (/etc/default/locale, in every hello of lord-sessiond) unless someone picked
// another one in the screen's own menu. Before, the first language it worked out was saved like a pick and the
// computer's was never looked at again: a screen first shown in English stayed in English on a Portuguese system.
// Run: node server/tests/greeter_language_test.mjs
import { loginLanguage, menuPick } from '../../themes/greeter/language.js';

let n = 0, fails = 0;
const eq = (got, want, what) => {
  n++;
  if (JSON.stringify(got) !== JSON.stringify(want)) { fails++; console.error(`FAIL ${what}: got ${JSON.stringify(got)}, want ${JSON.stringify(want)}`); }
};

const shipped = ['ar', 'de', 'en', 'es', 'fr', 'lt', 'pt', 'zh-Hans', 'zh-Hant'];
const all = () => true;
const show = (pick, locale, has = all, list = shipped) => loginLanguage({ pick, locale, shipped: list, hasTexts: has });

// the computer's language, nothing picked
eq(show(null, 'pt_BR.UTF-8'), { lang: 'pt', system: 'pt', pick: null }, 'pt_BR: Portuguese');
eq(show(undefined, 'pt_PT.UTF-8'), { lang: 'pt', system: 'pt', pick: null }, 'pt_PT: Portuguese, a settings file without the key');
eq(show(null, 'es_AR.UTF-8'), { lang: 'es', system: 'es', pick: null }, 'es_AR');
eq(show(null, 'zh_TW.UTF-8'), { lang: 'zh-Hant', system: 'zh-Hant', pick: null }, 'zh_TW: Traditional Chinese');
eq(show(null, 'zh_CN.UTF-8'), { lang: 'zh-Hans', system: 'zh-Hans', pick: null }, 'zh_CN: Simplified Chinese');
eq(show(null, 'ar_EG.UTF-8'), { lang: 'ar', system: 'ar', pick: null }, 'a right-to-left language');
eq(show(null, 'en_US.UTF-8'), { lang: 'en', system: 'en', pick: null }, 'en_US');
// English when the computer's language can't be shown
eq(show(null, ''), { lang: 'en', system: 'en', pick: null }, 'no /etc/default/locale');
eq(show(null, undefined), { lang: 'en', system: 'en', pick: null }, 'a hello without the field');
eq(show(null, 'C.UTF-8'), { lang: 'en', system: 'en', pick: null }, 'C.UTF-8');
eq(show(null, 'POSIX'), { lang: 'en', system: 'en', pick: null }, 'POSIX');
eq(show(null, 'ja_JP.UTF-8'), { lang: 'en', system: 'en', pick: null }, 'a language LordOS has not');
eq(show(null, 'lt_LT.UTF-8', (id) => id !== 'lt'), { lang: 'en', system: 'en', pick: null }, 'a partial language without this screen\'s texts');
eq(show(null, '../../etc'), { lang: 'en', system: 'en', pick: null }, 'not a locale');
eq(show(null, 'pt_BR.UTF-8', all, []), { lang: 'en', system: 'en', pick: null }, 'no catalogs at all');

// a pick from the screen's menu wins, whatever the computer's language is or becomes
eq(show('fr', 'pt_BR.UTF-8'), { lang: 'fr', system: 'pt', pick: 'fr' }, 'picked French on a Portuguese computer');
eq(show('fr', 'de_DE.UTF-8'), { lang: 'fr', system: 'de', pick: 'fr' }, 'the computer\'s language changes: the pick stays');
eq(show('en', 'pt_BR.UTF-8'), { lang: 'en', system: 'pt', pick: 'en' }, 'English picked on purpose stays English');
eq(show('lt', 'pt_BR.UTF-8', (id) => id !== 'lt'), { lang: 'lt', system: 'pt', pick: 'lt' }, 'a picked partial language is shown (its missing texts fall back)');
// a pick that can't be honoured is dropped, not kept for later
eq(show('xx', 'pt_BR.UTF-8'), { lang: 'pt', system: 'pt', pick: null }, 'a picked language LordOS no longer has');
eq(show(7, 'pt_BR.UTF-8'), { lang: 'pt', system: 'pt', pick: null }, 'a pick that is not text');
eq(show('', 'pt_BR.UTF-8'), { lang: 'pt', system: 'pt', pick: null }, 'an empty pick');
eq(show({ id: 'fr' }, 'es_ES.UTF-8'), { lang: 'es', system: 'es', pick: null }, 'a pick that is an object');

// the menu: a language other than the computer's is a pick; the computer's own means "follow the computer" again
eq(menuPick('fr', 'pt'), 'fr', 'menu: another language');
eq(menuPick('pt', 'pt'), null, 'menu: the computer\'s own language: no pick');
eq(menuPick('pt', null), 'pt', 'menu: before lord-sessiond answered, a pick');
eq(menuPick('en', 'en'), null, 'menu: English on an English computer');

// #341 as reported: settings saved by an older version ({ language: 'en' }, no pick key) on a Portuguese computer.
// What the screen saves is { language (what it shows; the next start begins with it), loginLanguage (the pick) }.
{
  let st = { language: 'en' };
  const hello = (locale) => { const w = show(st.loginLanguage, locale); st = { ...st, language: w.lang, loginLanguage: w.pick }; return st.language; };
  const pick = (id, system) => { st = { ...st, language: id, loginLanguage: menuPick(id, system) }; };
  eq(hello('pt_BR.UTF-8'), 'pt', '#341: English saved by an older version, Portuguese computer: Portuguese');
  eq(hello('pt_BR.UTF-8'), 'pt', '#341: and it stays');
  eq(hello('es_AR.UTF-8'), 'es', 'the language changed in Settings → Language & Region: followed');
  pick('fr', 'es'); eq(hello('es_AR.UTF-8'), 'fr', 'picked in the menu: kept at the next hello');
  eq(hello('pt_BR.UTF-8'), 'fr', 'and when the computer\'s language changes');
  pick('pt', 'pt'); eq([st.loginLanguage, hello('pt_BR.UTF-8')], [null, 'pt'], 'picking the computer\'s own language');
  eq(hello('de_DE.UTF-8'), 'de', 'after that the computer is followed again');
  // the Raspberry Pi image and install.sh over an English Debian: first shown in English, the language set later
  st = {};
  eq([hello('en_US.UTF-8'), hello('pt_BR.UTF-8')], ['en', 'pt'], 'first shown on an English system, Portuguese later');
  // an ISO installed in Portuguese: the first hello already says pt_BR
  st = {};
  eq(hello('pt_BR.UTF-8'), 'pt', 'installed in Portuguese');
}

// #405: es_ES.UTF-8 became Spanish (Spain). A screen that showed Spanish before the update (settings migration 13 gave
// it loginCarryEs) keeps Spanish on an es_ES computer, as a pick; elsewhere the carry does nothing.
{
  const es = [...shipped, 'es-ES'];
  const carry = (pick, locale, carryEs) => loginLanguage({ pick, locale, shipped: es, hasTexts: all, carryEs });
  eq(carry(null, 'es_ES.UTF-8'), { lang: 'es-ES', system: 'es-ES', pick: null }, '#405: es_ES, no carry: Spanish (Spain)');
  eq(carry(null, 'es_ES.UTF-8', true), { lang: 'es', system: 'es-ES', pick: 'es' }, '#405: es_ES with the carry: Spanish, kept as a pick');
  eq(carry(null, 'es_AR.UTF-8', true), { lang: 'es', system: 'es', pick: null }, '#405: es_AR with the carry: follows the computer');
  eq(carry(null, 'pt_BR.UTF-8', true), { lang: 'pt', system: 'pt', pick: null }, '#405: another language with the carry: follows the computer');
  eq(carry('fr', 'es_ES.UTF-8', true), { lang: 'fr', system: 'es-ES', pick: 'fr' }, '#405: a real pick wins over the carry');
  eq(carry(null, 'es_ES.UTF-8', 'yes'), { lang: 'es-ES', system: 'es-ES', pick: null }, '#405: only a true carry counts');
  eq(loginLanguage({ pick: null, locale: 'es_ES.UTF-8', shipped: ['en', 'es-ES'], hasTexts: all, carryEs: true }),
    { lang: 'es-ES', system: 'es-ES', pick: null }, '#405: no plain Spanish to keep');
}

if (fails) { console.error(`greeter-language: ${n} checks, ${fails} failed`); process.exit(1); }
console.log(`greeter-language: ${n} checks, ok`);
