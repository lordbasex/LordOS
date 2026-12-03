// themes/greeter/greeterlang.js: the login screen speaks the system's language unless the person picked another in
// its menu. Before, the system's language found the first time was saved like a choice, so a login screen first
// shown while the computer was still in English stayed in English after it was installed in Portuguese.
// Run: node server/tests/greeter_lang_test.mjs
import { systemLanguage, greeterLanguage, pickedLanguage } from '../../themes/greeter/greeterlang.js';

let fails = 0;
const eq = (a, b, what) => {
  if (JSON.stringify(a) !== JSON.stringify(b)) { fails++; console.error(`FAIL ${what}: ${JSON.stringify(a)} != ${JSON.stringify(b)}`); }
};

const shipped = ['en', 'es', 'pt', 'fr', 'it', 'zh-Hant', 'lt'];
// a stand-in for sdk/localename.js languageOfLocale: the language part, zh_TW → zh-Hant
const toId = (loc, list) => {
  const l = String(loc).split(/[._@]/)[0];
  const id = /^zh_(TW|HK|MO)/.test(loc) ? 'zh-Hant' : l;
  return list.includes(id) ? id : null;
};
const all = () => true;

// the system's language, as the screen can show it
eq(systemLanguage('pt_BR.UTF-8', shipped, toId, all), 'pt', 'pt_BR → pt');
eq(systemLanguage('zh_TW.UTF-8', shipped, toId, all), 'zh-Hant', 'zh_TW → zh-Hant');
eq(systemLanguage('', shipped, toId, all), 'en', 'no locale → English');
eq(systemLanguage('ja_JP.UTF-8', shipped, toId, all), 'en', 'a language LordOS does not ship → English');
eq(systemLanguage('lt_LT.UTF-8', shipped, toId, (id) => id !== 'lt'), 'en', 'no login screen texts yet → English');

// the bug: English saved the first time (no "chosen" mark, as every saved language before), the system now in pt
eq(greeterLanguage({ saved: 'en', chosen: undefined, automatic: 'pt', shipped }), { language: 'pt', chosen: false },
  'an old saved language follows the system again');
// nothing saved yet
eq(greeterLanguage({ saved: null, chosen: false, automatic: 'pt', shipped }), { language: 'pt', chosen: false }, 'first time: the system');
// the system's language changes later (Settings → Language & Region → System): the screen follows
eq(greeterLanguage({ saved: 'pt', chosen: false, automatic: 'es', shipped }), { language: 'es', chosen: false }, 'follows a new system language');
// picked in the menu: stays whatever the system says
eq(greeterLanguage({ saved: 'fr', chosen: true, automatic: 'pt', shipped }), { language: 'fr', chosen: true }, 'a choice from the menu stays');
// a picked language LordOS no longer ships: back to the system's
eq(greeterLanguage({ saved: 'xx', chosen: true, automatic: 'pt', shipped }), { language: 'pt', chosen: false }, 'a choice no longer shipped');

// the menu
eq(pickedLanguage('fr', 'pt'), { language: 'fr', chosen: true }, 'picking another language: a choice');
eq(pickedLanguage('pt', 'pt'), { language: 'pt', chosen: false }, "picking the system's own: follows the system again");
eq(pickedLanguage('pt', null), { language: 'pt', chosen: true }, 'picked before the first hello: a choice');

// a whole round: pick French, the system changes, pick Portuguese (the system's) and the system changes again
{
  let st = { language: 'en', languageChosen: false };
  const hello = (auto) => { const g = greeterLanguage({ saved: st.language, chosen: st.languageChosen, automatic: auto, shipped }); st = { language: g.language, languageChosen: g.chosen }; };
  const pick = (id, auto) => { const p = pickedLanguage(id, auto); st = { language: p.language, languageChosen: p.chosen }; };
  hello('pt'); eq(st.language, 'pt', 'round: the system');
  pick('fr', 'pt'); hello('es'); eq(st.language, 'fr', 'round: the choice stays');
  pick('es', 'es'); hello('it'); eq(st.language, 'it', "round: after picking the system's own, it follows again");
}

if (fails) { console.error(`greeter_lang_test: ${fails} failed`); process.exit(1); }
console.log('greeter_lang_test: ok');
