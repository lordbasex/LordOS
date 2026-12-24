// kbsearchmodel.js — what a keyboard layout is found by in Settings → Keyboard → Add. xkb-data names its layouts in
// English only ("Spanish (Latin American)"), so with the screen in Spanish "español" found nothing (QA 0.8.10.3). Each
// name's language and the layout's country are looked up in LordOS's own catalogs too. Pure, node-tested by
// server/tests/kb_search_test.mjs.
//
// englishLanguages: the English languages catalog ({ es: 'Spanish', … }); name(key): a key's text in the interface
// language, or null (Settings passes tOptional).
export function layoutWords(englishLanguages) {
  const byName = new Map();
  for (const [code, n] of Object.entries(englishLanguages || {})) if (typeof n === 'string' && /^[a-z]{2,3}$/.test(code)) byName.set(n.toLowerCase(), code);
  return (layout, xkbName, name) => {
    const out = [];
    const add = (key) => { const v = name(key); if (typeof v === 'string' && v && !out.includes(v)) out.push(v); };
    // "Spanish (Latin American)", "English (UK)": the language comes first; a country's own layout is "French (Canada)"
    const first = String(xkbName || '').split('(')[0].trim().toLowerCase();
    const code = byName.get(first) || byName.get(first.split(/\s+/)[0]);
    if (code) add(`languages.${code}`);
    if (/^[a-z]{2}$/.test(layout)) add(`countries.${layout.toUpperCase()}`);
    return out.join(' ');
  };
}

// Does a list's row answer the search? Accents and case don't count, on either side ("espanol" finds "Español").
export const rowMatches = (texts, query, fold) => fold(texts.filter(Boolean).join(' ')).includes(fold(query).trim());
