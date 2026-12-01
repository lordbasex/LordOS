// emojimodel.js — the emoji picker's search (emojidata.js has the list): words typed in any order, matched without
// accents against the name in the interface's language first, then in English.
import { EMOJI } from './emojidata.js';

export const fold = (s) => String(s || '').normalize('NFD').replace(/[̀-ͯ]/g, '').toLowerCase();
export const nameLang = (lang) => { const b = String(lang || 'en').toLowerCase().split(/[-_]/)[0]; return b === 'es' || b === 'pt' ? b : 'en'; };
export const emojiName = (it, lang) => it[nameLang(lang)] || it.en;

const INDEX = EMOJI.flatMap((c) => c.list.map((it) => ({ it, cat: c.id, en: fold(it.en), es: fold(it.es), pt: fold(it.pt) })));
export const EMOJI_COUNT = INDEX.length;

// the emoji whose name holds every word of q: those that match in the interface's language first; at most max
export function searchEmoji(q, lang, max = 80) {
  const words = fold(q).split(/\s+/).filter(Boolean);
  if (!words.length) return [];
  const l = nameLang(lang);
  const has = (name) => words.every((w) => name.includes(w));
  const starts = (name) => name.split(' ').some((p) => p.startsWith(words[0]));
  const own = [], rest = [];
  for (const x of INDEX) {
    if (has(x[l])) own.push(x);
    else if (l !== 'en' && has(x.en)) rest.push(x);
  }
  own.sort((a, b) => Number(starts(b[l])) - Number(starts(a[l])));
  return [...own, ...rest].slice(0, max).map((x) => x.it);
}
export const emojiOf = (cat) => (EMOJI.find((c) => c.id === cat) || EMOJI[0]).list;
// the known entry of an emoji (for a recent one's name), or null
export const emojiInfo = (e) => { const x = INDEX.find((k) => k.it.e === e); return x ? x.it : null; };
