// langchain.js — the languages a text is looked up in, in order (sdk/i18n.js t()). Pure; tested by
// server/tests/lang_chain_test.mjs.
//
//   parentLanguage('es-ES') → 'es'      a regional language falls back to its language first (#405): Spanish (Spain)
//   parentLanguage('zh-Hant') → ''      a script is another writing, not a region: Traditional Chinese has no parent
//   lookupChain('es-ES', ['pt'], 'en') → ['es-ES', 'es', 'pt', 'en']
//
// The interface language, its parent, each other preferred language (Settings → Language & Region) followed by its
// own parent, and last the fallback (English), each once.

export function parentLanguage(id) {
  const m = /^([a-z]{2,3})-(?:[A-Z]{2}|\d{3})$/.exec(String(id || ''));
  return m ? m[1] : '';
}

export function lookupChain(lang, preferred, fallback) {
  const out = [];
  const add = (x) => {
    if (typeof x !== 'string' || !x || out.includes(x)) return;
    out.push(x);
    const p = parentLanguage(x);
    if (p && !out.includes(p)) out.push(p);
  };
  add(lang);
  if (Array.isArray(preferred)) for (const x of preferred) add(x);
  add(fallback);
  return out;
}
