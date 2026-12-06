// langmodel.js — the rules of Settings → Language & Region → Preferred languages (index.jsx PreferredLanguages).
// Pure; tested by server/tests/lang_model_test.mjs.
//
//   shippedCount(langs)          how many languages LordOS itself is in: the bundled ones translated in full, counted from
//                                the list sdk/i18n.js languages() gives (never a number written here). A pack the person
//                                installed and a partly translated language are in the list, not in the count: the same
//                                number as lordos.org/language.
//   positionOf(i)                what the row at place i says: 'primary', 'second', 'third', or '' from the fourth on
//                                (the SDK has no ordinal numbers, and a made-up "4th" would be wrong in most languages).
//   canRemove(list, sel)         the selected language can leave the list: it is in it and it is not the only one.
//   canPromote(list, sel)        "Use as primary": it is in the list and not the first already.
//   canMove(list, sel, d)        ↑ (d = -1) and ↓ (d = 1).
//   promoted / moved / removed   the list after each of them (the same list when the rule says no); removed also says
//                                which row is selected next: { list, sel }.
//   added(list, id)              a language added from the pop-up becomes the first.
//   LANGUAGE_REQUEST_URL         where "Ask for a language" goes: the site's language page, at the part that explains how
//                                a language is chosen and holds the request form's button.

export const LANGUAGE_REQUEST_URL = 'https://lordos.org/language/#lg-r';

export const shippedCount = (langs) => (Array.isArray(langs) ? langs.filter((l) => l && l.id && !l.user && !l.partial).length : 0);

export const positionOf = (i) => (i === 0 ? 'primary' : i === 1 ? 'second' : i === 2 ? 'third' : '');

const at = (list, sel) => (Array.isArray(list) ? list.indexOf(sel) : -1);

export const canRemove = (list, sel) => at(list, sel) >= 0 && list.length > 1;
export const canPromote = (list, sel) => at(list, sel) > 0;
export const canMove = (list, sel, d) => { const i = at(list, sel), j = i + d; return i >= 0 && (d === 1 || d === -1) && j >= 0 && j < list.length; };

export const promoted = (list, sel) => (canPromote(list, sel) ? [sel, ...list.filter((x) => x !== sel)] : list);

export function moved(list, sel, d) {
  if (!canMove(list, sel, d)) return list;
  const i = list.indexOf(sel), next = [...list];
  [next[i], next[i + d]] = [next[i + d], next[i]];
  return next;
}

export function removed(list, sel) {
  if (!canRemove(list, sel)) return { list, sel };
  const i = list.indexOf(sel), next = list.filter((x) => x !== sel);
  return { list: next, sel: next[Math.max(0, i - 1)] };
}

export const added = (list, id) => [id, ...(Array.isArray(list) ? list : []).filter((x) => x !== id)];
