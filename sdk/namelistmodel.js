// namelistmodel.js — a list of names in a sentence, as each language writes it (its format.json "list"), because QuickJS has no Intl. Pure
// (tests: server/tests/name_list_test.mjs, against Intl's own).

// rule: { two, middle, end }: what goes between two, between the first ones, and before the last. lang: the one of the text
export function joinList(items, rule, lang = '') {
  const l = (items || []).filter(Boolean).map(String), { two = ', ', middle = ', ', end = ', ' } = rule || {};
  if (l.length < 2) return l[0] || '';
  const last = l[l.length - 1], before = l.length === 2 ? two : end;
  // Spanish: "e" and not "y" before the same sound
  const link = /^es\b/.test(lang) && /^(i|hi(?![ae]))/i.test(last) ? before.replace('y', 'e') : before;
  return l.slice(0, -1).join(middle) + link + last;
}

// a common noun that begins a label, in the middle of a sentence. German keeps its capitals; one of several capitals (PIN) stays
export function midSentence(s, lang = '') {
  const x = String(s ?? ''), [a = '', b = ''] = x, base = lang.split('-')[0];
  if (base === 'de' || (b && b !== b.toLowerCase())) return x;
  const low = ['tr', 'az'].includes(base) && (a === 'I' || a === 'İ') ? (a === 'I' ? 'ı' : 'i') : a.toLowerCase();
  return low + x.slice(a.length);
}
