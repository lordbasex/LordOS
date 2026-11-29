// richmodel.js — Mail's rich text compose (server/tests/mail_rich_model_test.mjs): the formatting of each character of
// the markdown body, so the editor draws it in place (bold bold, a link in the link color, code in the code font) in one
// proportional-font area, with the marks themselves faint. The body stays markdown (sent as HTML and plain text, md.js).
//
//   richStyles(text) → Uint8Array, one flag set per UTF-16 unit:
//     B bold, I italic, S strike, C code, M a mark (**, *, ~~, `, [, ](…), # , > ), L link text, H heading line, Q quote line
//   richWeight(f)    → the measuring weight: 1400 (the monospace face) for code, 700 bold or heading, 400 else

export const B = 1, I = 2, S = 4, C = 8, M = 16, L = 32, H = 64, Q = 128;

// [re, flag, open length, close length]: matched on one line, the marks get M, what is between gets flag
const INLINE = [
  [/\*\*(?=\S)([^\n]*?\S)\*\*/g, B, 2, 2],
  [/(^|[^\w])__(?=\S)([^\n]*?\S)__(?![\w])/g, B, 2, 2],
  [/~~(?=\S)([^\n]*?\S)~~/g, S, 2, 2],
  [/(^|[^*\w])\*(?=[^\s*])([^\n*]*?[^\s*])\*(?![*\w])/g, I, 1, 1],
  [/(^|[^\w])_(?=[^\s_])([^\n_]*?[^\s_])_(?![\w])/g, I, 1, 1],
];

export function richStyles(text) {
  const s = String(text || '');
  const f = new Uint8Array(s.length);
  let off = 0, fence = false;
  for (const ln of s.split('\n')) {
    const end = off + ln.length;
    const isFence = /^(`{3,}|~{3,})/.test(ln);
    if (fence || isFence) {
      for (let i = off; i < end; i++) f[i] = C | (isFence ? M : 0);
      if (isFence) fence = !fence;
      off = end + 1;
      continue;
    }
    const h = /^(#{1,6})\s+/.exec(ln);
    if (h) { for (let i = off; i < end; i++) f[i] |= H; for (let i = off; i < off + h[0].length; i++) f[i] |= M; }
    const q = /^\s*>\s?/.exec(ln);
    if (q) { for (let i = off; i < end; i++) f[i] |= Q; for (let i = off; i < off + q[0].length; i++) f[i] |= M; }
    // code spans first: nothing inside them is formatting
    const code = new Uint8Array(ln.length);
    for (const m of ln.matchAll(/`([^`\n]+)`/g)) {
      const a = m.index, b = a + m[0].length;
      for (let i = a; i < b; i++) { code[i] = 1; f[off + i] |= C | (i === a || i === b - 1 ? M : 0); }
    }
    // links: [text](address) — the text in the link color, the rest a mark
    for (const m of ln.matchAll(/\[([^\]\n]+)\]\(([^)\s]+)\)/g)) {
      const a = m.index, t0 = a + 1, t1 = t0 + m[1].length, b = a + m[0].length;
      if (code[a]) continue;
      for (let i = a; i < b; i++) f[off + i] |= i >= t0 && i < t1 ? L : M;
    }
    for (const [re, flag, ol, cl] of INLINE) {
      for (const m of ln.matchAll(re)) {
        const lead = m.length > 2 ? m[1].length : 0;
        const a = m.index + lead, b = m.index + m[0].length;
        if (code[a] || code[b - 1]) continue;
        for (let i = a; i < b; i++) f[off + i] |= i < a + ol || i >= b - cl ? M : flag;
      }
    }
    off = end + 1;
  }
  return f;
}

export const richWeight = (f) => ((f & C) ? 1400 : (f & (B | H)) ? 700 : 400);
