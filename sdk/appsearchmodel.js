// appsearchmodel.js — how a typed search matches an app, the same in every search box that lists apps: the system search
// (sdk/spotlight.js), Flow's Launchpad, Cube's launcher. Pure logic (tests/app_search_test.mjs).
//
// An app is found by its name in the person's language, its English name (manifest.json), its id, a Linux entry's
// GenericName/Keywords/Comment, and the words the catalogs give it: shell.spotlight.keywords.<id> in the person's
// language and in English (QA round 14 SR-1: "correo" found nothing in Spanish; every native app has them, in every
// language). The words live in the catalogs, never in the code.
//
//   foldText(s)                       lower case, accents removed ("Configuración" → "configuracion")
//   launcherKeywords(a, local, en)    the words a theme's launcher filter reads (an entry's `keywords`)
//   scoreText(text, q, fuzzy)         0..100: whole 100, prefix 80, a word's start 60, inside 40, letters in order 15
//   appSearchScore(q, fields, opts)   the best score over an app's texts; q already folded. fields: { name, enName,
//                                     genericName, keywords, localKeywords, englishKeywords, id, comment }.
//                                     opts.fuzzy (default true): the name may match by letters in order

// Lower case and compatibility-decomposed (NFKD: full-width letters, ligatures), then the marks a person often leaves
// out are dropped: Latin, Greek and Cyrillic accents (U+0300-036F: "Máquinas" → "maquinas", "Ελληνικά" → "ελληνικα"),
// Arabic vowel marks (harakat) and Hebrew points. Turkish dotless ı and German ß fold to i and ss. Marks that are
// letters in their script (Devanagari, Bengali and Thai vowel signs) stay.
const MARKS = /[\u0300-\u036f\u064b-\u065f\u0670\u0591-\u05bd\u05bf\u05c1\u05c2\u05c4\u05c5\u05c7]/g;
export const foldText = (s) => String(s ?? '').toLowerCase().normalize('NFKD').replace(MARKS, '').replace(/ı/g, 'i').replace(/ß/g, 'ss');

// The text a theme's own launcher filter reads besides the name (a launcher entry's `keywords`; Flow's Launchpad and
// Cube's launcher compare it lower-cased, as written): the entry's own Keywords, the catalogs' words in the person's
// language and in English, and the folded form of the name and of those words where it differs (so "maquinas" finds
// "Máquinas" in a filter that only lower-cases). '' when there is nothing to add.
export function launcherKeywords(a, localKeywords, englishKeywords) {
  const own = Array.isArray(a && a.keywords) ? a.keywords.join(' ') : String((a && a.keywords) || '');
  const parts = [own, localKeywords || '', englishKeywords || ''].map((x) => x.trim()).filter(Boolean);
  const out = new Set(parts);
  for (const x of [String((a && a.name) || ''), ...parts]) {
    const f = foldText(x);
    if (f && f !== x.toLowerCase()) out.add(f);
  }
  return [...out].join(' ');
}

const escape = (q) => q.replace(/[.*+?^${}()|[\]\\]/g, '\\$&');

export function scoreText(text, q, fuzzy = true) {
  const a = foldText(Array.isArray(text) ? text.join(' ') : text);
  if (!a || !q) return 0;
  if (a === q) return 100;
  if (a.startsWith(q)) return 80;
  if (new RegExp(`(^|[\\s._\\-/(,;])${escape(q)}`).test(a)) return 60;
  if (a.includes(q)) return 40;
  if (!fuzzy) return 0;
  let i = 0;
  for (const ch of a) if (ch === q[i]) i++;
  return i === q.length && q.length >= 2 ? 15 : 0;
}

// The first text is the name (fuzzy matching also counts when asked); the others only count if the text really
// appears (word or substring), and they weigh less.
export const bestScore = (q, texts, fuzzy = true) =>
  Math.max(0, ...texts.map((x, i) => (i === 0 ? scoreText(x, q, fuzzy) : scoreText(x, q, false) * 0.7)));

export function appSearchScore(q, f, { fuzzy = true } = {}) {
  if (!q || !f) return 0;
  return bestScore(q, [f.name, f.enName, f.localKeywords, f.englishKeywords, f.genericName, f.keywords, f.id, f.comment], fuzzy);
}
