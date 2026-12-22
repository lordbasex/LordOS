// The login and lock screen's language, without React (tested in server/tests/greeter_language_test.mjs).
//
// The screen speaks the computer's language: LANG of /etc/default/locale, which the installer, the Raspberry Pi's
// first start and Settings → Language & Region → System write, and which lord-sessiond sends in every hello. Only a
// language picked in the screen's own menu wins over it, and that pick is kept in a key of its own
// (settings.loginLanguage), apart from the language shown (settings.language, which the next start begins with).
//
// Before (GitHub #341) the first language the screen worked out was saved in settings.language exactly like a pick
// from the menu, and the computer's language was never looked at again: a screen first shown on an English system (the
// Raspberry Pi image, install.sh over an English Debian, a language changed later in Settings) stayed in English.
// A settings file from then has no loginLanguage, so its language counts as worked out, not picked, and the screen
// follows the computer again; a language someone really picked there before is followed-over once, since nothing
// told the two apart.
import { languageOfLocale } from '../../sdk/localename.js';

const FALLBACK = 'en';

// pick: settings.loginLanguage. locale: the hello's `lang` ('pt_BR.UTF-8'; '' without the file). shipped: the ids of
// the languages LordOS ships. hasTexts(id): this screen has its texts in that language (a partial language may not).
// → { lang: what to show, system: the computer's language as this screen can show it (English when it can't),
//     pick: the pick to keep (null when there is none or LordOS no longer has that language) }
// carryEs: settings.loginCarryEs (settings migration 13, #405): this screen showed Spanish before es_ES meant Spanish
// (Spain); on an es_ES computer, with no pick, Spanish becomes the pick, so the update changes nothing on screen.
export function loginLanguage({ pick, locale, shipped, hasTexts, carryEs }) {
  const ids = Array.isArray(shipped) ? shipped : [];
  const sys = languageOfLocale(typeof locale === 'string' ? locale : '', ids);
  let ok = false;
  try { ok = !!sys && !!hasTexts(sys); } catch (e) { ok = false; }
  const system = ok ? sys : FALLBACK;
  let kept = typeof pick === 'string' && pick && ids.includes(pick) ? pick : null;
  if (!kept && carryEs === true && system === 'es-ES' && ids.includes('es')) kept = 'es';
  return { lang: kept || system, system, pick: kept };
}

// A language chosen in the screen's menu → the pick to save. The computer's own language is no pick: choosing it
// means "as the computer" again, so the screen follows a later change (and no menu entry or text is needed for
// that). system: loginLanguage().system, null before lord-sessiond's first answer (then any choice is a pick).
export function menuPick(id, system) {
  return system && id === system ? null : id;
}
