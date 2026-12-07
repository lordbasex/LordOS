// autocorrect.js — the pure part of spelling in Mail's compose (Mail roadmap stage 2; server/tests/mail_autocorrect_test.mjs):
// the word just typed, the person's replacements ("teh" → "the"), a capital at a sentence's start, the one close
// suggestion the spell checker's list allows to apply by itself, and each paragraph's language.
//
// The spell checker itself is LordOS's (lord-spell, sdk/spell.js); nothing here is AI and nothing leaves the computer.

export const REPL_MAX = 500;
const LETTER = /[\p{L}\p{N}'’-]/u;

// the word that ends right before end (end is the index of the space or punctuation just typed): { a, b, word } | null
export function wordBefore(text, end) {
  let a = end;
  while (a > 0 && LETTER.test(text[a - 1])) a--;
  // apostrophes and hyphens only inside a word
  let b = end;
  while (b > a && /['’-]/.test(text[b - 1])) b--;
  while (a < b && /['’-]/.test(text[a])) a++;
  if (b - a < 1) return null;
  return { a, b, word: text.slice(a, b) };
}

// [{ from, to }]: from is one word (no spaces, at most 40 characters), to at most 200; the same from once
export function normalizeReplacements(list) {
  const seen = new Set();
  const out = [];
  for (const r of Array.isArray(list) ? list : []) {
    if (!r || typeof r.from !== 'string' || typeof r.to !== 'string') continue;
    const from = r.from.trim(), to = r.to.replace(/[\r\n]/g, ' ').trim();
    if (!from || !to || from.length > 40 || to.length > 200 || /\s/.test(from) || from === to) continue;
    const k = from.toLowerCase();
    if (seen.has(k)) continue;
    seen.add(k);
    out.push({ from, to });
    if (out.length >= REPL_MAX) break;
  }
  return out;
}

const isUpper = (s) => s === s.toUpperCase() && s !== s.toLowerCase();
const isCapitalized = (s) => s.length > 0 && isUpper(s[0]) && s.slice(1) === s.slice(1).toLowerCase();
// "teh" → "the", "Teh" → "The", "TEH" → "THE"
export function matchCase(original, rep) {
  if (original.length > 1 && isUpper(original)) return rep.toUpperCase();
  if (isCapitalized(original)) return rep[0].toUpperCase() + rep.slice(1);
  return rep;
}

// does a sentence start at a? (the text's start, a new line, or after . ! ? and a space)
export function sentenceStart(text, a) {
  const before = text.slice(Math.max(0, a - 6), a);
  if (a === 0 || /\n\s*$/.test(before) || /^\s*$/.test(text.slice(0, a))) return true;
  return /[.!?¡¿]\s+$/.test(before) && !/\b[A-Za-z]\.\s+$/.test(before);
}

// The replacement of a word just typed, or null: the person's own replacements first, then a capital at a sentence's
// start (capitalize: on). Only letters are capitalized; a word with digits or in the middle of an address is left alone.
export function replaceWord(word, { replacements = [], capitalize = false, text = '', at = 0 } = {}) {
  if (!word) return null;
  const k = word.toLowerCase();
  const r = replacements.find((x) => x.from.toLowerCase() === k);
  let out = r ? matchCase(word, r.to) : word;
  const prev = text[at - 1] || '';
  if (capitalize && /^\p{Ll}[\p{L}'’-]*$/u.test(out) && !/[@/.:_]/.test(prev) && sentenceStart(text, at)) out = out[0].toUpperCase() + out.slice(1);
  return out !== word ? out : null;
}

// Damerau–Levenshtein distance, stopping above max
export function editDistance(a, b, max = 3) {
  a = a.toLowerCase(); b = b.toLowerCase();
  if (Math.abs(a.length - b.length) > max) return max + 1;
  const d = [];
  for (let i = 0; i <= a.length; i++) { d[i] = [i]; }
  for (let j = 0; j <= b.length; j++) d[0][j] = j;
  for (let i = 1; i <= a.length; i++) {
    let rowMin = Infinity;
    for (let j = 1; j <= b.length; j++) {
      const c = a[i - 1] === b[j - 1] ? 0 : 1;
      let v = Math.min(d[i - 1][j] + 1, d[i][j - 1] + 1, d[i - 1][j - 1] + c);
      if (i > 1 && j > 1 && a[i - 1] === b[j - 2] && a[i - 2] === b[j - 1]) v = Math.min(v, d[i - 2][j - 2] + 1);
      d[i][j] = v;
      rowMin = Math.min(rowMin, v);
    }
    if (rowMin > max) return max + 1;
  }
  return d[a.length][b.length];
}

const stripMarks = (s) => s.normalize('NFD').replace(/\p{M}/gu, '');
// The suggestion autocorrect may apply by itself: only the spell checker's first one, only when it is one edit away (two
// for words of 8 letters or more, or when only accents differ: "cancion" → "canción"), never a word of one or two
// letters, never a change of the first letter.
export function closeSuggestion(word, suggestions) {
  if (!word || word.length < 3 || !Array.isArray(suggestions) || !suggestions.length) return null;
  const s = suggestions[0];
  if (typeof s !== 'string' || !s || /\s/.test(s)) return null;
  if (stripMarks(s).toLowerCase() === stripMarks(word).toLowerCase()) return matchCase(word, s);
  if (stripMarks(s[0]).toLowerCase() !== stripMarks(word[0]).toLowerCase()) return null;
  const max = word.length >= 8 ? 2 : 1;
  return editDistance(word, s, max) <= max ? matchCase(word, s) : null;
}

// ---- languages ----

// The most frequent short words of each language a dictionary is installed for (data, not interface text): a
// paragraph's language is the one whose words it uses most, with at least two of them.
const COMMON = {
  en: 'the and to of a in is that for it you with on are this be as at have not we your will can our from',
  es: 'el la de que y en los las un una por con para es del se no al lo como más pero sus le ya muy está gracias hola',
  pt: 'o a de que e do da em um uma para com não os as é no na por mais se dos das ao obrigado você está',
  fr: 'le la les de des et un une est en que qui pour pas vous dans sur avec ce il nous merci bonjour',
  de: 'der die das und ist nicht ein eine zu den mit von sie es ich auf für dem wir sind danke bitte',
  it: 'il di che e la un una per non sono è in del della con gli le grazie ciao anche questo',
  nl: 'de het een en van is dat niet op te zijn met voor je ik we aan dank hallo',
  pl: 'i w nie na się to że z do jest jak ale dla czy tak dziękuję',
  tr: 've bir bu için da de ile çok ama ne var mı teşekkürler merhaba',
};
const WORDS = Object.fromEntries(Object.entries(COMMON).map(([k, v]) => [k, new Set(v.split(' '))]));
const SCRIPT_LANG = [[/\p{Script=Cyrillic}/u, ['ru', 'uk', 'bg']], [/\p{Script=Greek}/u, ['el']], [/\p{Script=Arabic}/u, ['ar', 'fa']], [/\p{Script=Hebrew}/u, ['he']]];

// candidates: the dictionaries in use ('es_AR', 'en_US'…). → one of them, or '' when the paragraph doesn't say
export function detectLang(text, candidates) {
  const langs = (candidates || []).map((c) => [c, String(c).split(/[_-]/)[0].toLowerCase()]);
  if (!langs.length) return '';
  const s = String(text || '').toLowerCase();
  for (const [re, codes] of SCRIPT_LANG) {
    if (re.test(s)) { const hit = langs.find(([, l]) => codes.includes(l)); if (hit) return hit[0]; }
  }
  const words = s.match(/[\p{L}']+/gu) || [];
  if (!words.length) return '';
  let best = '', bestN = 1;
  for (const [tag, l] of langs) {
    const set = WORDS[l];
    if (!set) continue;
    let n = 0;
    for (const w of words) if (set.has(w)) n++;
    if (n > bestN) { best = tag; bestN = n; }
  }
  return best;
}

// each paragraph's language: [[start, end, tag]] for the paragraphs with text; a paragraph that doesn't say takes the
// one before it (or the first candidate)
export function paragraphLanguages(text, candidates) {
  const out = [];
  let prev = (candidates || [])[0] || '';
  let s = 0;
  const t = String(text || '');
  for (let i = 0; i <= t.length; i++) {
    if (i < t.length && t[i] !== '\n') continue;
    if (i > s && t.slice(s, i).trim()) {
      const l = detectLang(t.slice(s, i), candidates) || prev;
      out.push([s, i, l]);
      prev = l;
    }
    s = i + 1;
  }
  return out;
}

// the language of the paragraph holding offset off
export function languageAt(paras, off) {
  const p = (paras || []).find(([a, b]) => off >= a && off <= b);
  return p ? p[2] : (paras && paras.length ? paras[paras.length - 1][2] : '');
}
