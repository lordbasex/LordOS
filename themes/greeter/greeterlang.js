// The login screen's language, without React (tested in server/tests/greeter_lang_test.mjs).
//
// By default the login screen speaks the computer's language (/etc/default/locale, which the installer and
// Settings → Language & Region → System write) and follows it when it changes. Only a language picked in the
// screen's own language menu stays, whatever the system says.
//
// Before, the system's language the screen found the first time was saved like a choice from the menu, and from
// then on it never looked at the system again: a login screen first shown while the computer was still in English
// stayed in English after it was installed in Portuguese, and so did one whose system language changed later.
// A saved language without the "chosen" mark (every one saved before this) is the automatic one: it follows the
// system again.

// automatic: the system's language, as this screen can show it. locale: /etc/default/locale's LANG ('pt_BR.UTF-8').
// shipped: the ids of the languages LordOS ships. toId: languageOfLocale (zh_TW → zh-Hant). hasCatalog(id): this
// screen has its texts in that language (a partial language may not yet): else English.
export function systemLanguage(locale, shipped, toId, hasCatalog) {
  const id = toId(String(locale || ''), shipped);
  return id && shipped.includes(id) && hasCatalog(id) ? id : 'en';
}

// What the screen shows now: the person's choice from the menu while LordOS still ships it, else the system's.
// saved: settings.language. chosen: settings.languageChosen.
export function greeterLanguage({ saved, chosen, automatic, shipped }) {
  if (chosen && shipped.includes(saved)) return { language: saved, chosen: true };
  return { language: automatic, chosen: false };
}

// A language picked in the menu: a choice that stays, unless it is the system's own (picking the system's language
// goes back to following the system). automatic: null before the first answer from lord-sessiond, so a pick then
// stays.
export function pickedLanguage(id, automatic) {
  return { language: id, chosen: !automatic || id !== automatic };
}
