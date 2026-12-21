// collate.js — the order of names shown to people. QuickJS has no Intl, and its localeCompare compares code points and
// ignores the options (sensitivity, numeric), so "go-link Desk" sorted after every name starting with a capital (#64).
// compareNames: case and accents aside ("éte" with "Ete"), numbers by value ("Drive 2" before "Drive 10"). Text pieces
// still go through localeCompare, so an engine with a language's order uses it.
const ascii = /^[\x00-\x7f]*$/;
// (an ASCII name has no accents to take away: normalize and the replace are skipped, the same result)
const nameKey = (s) => { const t = String(s == null ? '' : s); return ascii.test(t) ? t.toLowerCase() : t.normalize('NFD').replace(/[̀-ͯ]/g, '').toLowerCase(); };
const isDigits = (s) => s.charCodeAt(0) >= 48 && s.charCodeAt(0) <= 57;
// A name cut into its pieces (case and accents aside): what compareNames compares. Making them is most of its cost
// (normalize and two regular expressions), so a list sorts by them made once per item (sortByName), not twice per
// comparison: the Store's Debian page sorted ~1600 names in ~150 ms, now in a few.
// The pieces of the last names asked for are kept (PARTS_MAX of them), so the many sorts that call compareNames
// directly get most of that too.
const PARTS_MAX = 8192;
let partsOf = new Map();
export function nameParts(s) {
  const k = String(s == null ? '' : s);
  let p = partsOf.get(k);
  if (p === undefined) {
    p = nameKey(k).match(/\d+|\D+/g) || [];
    if (partsOf.size >= PARTS_MAX) partsOf = new Map();
    partsOf.set(k, p);
  }
  return p;
}
// the leading zeros of a run of digits, never its last digit ("007" → 2, "0" → 0)
const zeros = (s) => { let i = 0; while (i < s.length - 1 && s.charCodeAt(i) === 48) i++; return i; };
// Equal pieces are skipped and numbers compared in place (no regular expression, no new string): a sort of 100 000 names
// in Files made 1.7 million comparisons, 8 s on QuickJS with a replace() per number.
export function compareParts(x, y) {
  for (let i = 0; i < Math.min(x.length, y.length); i++) {
    const p = x[i], q = y[i];
    if (p === q) continue;
    let d;
    if (isDigits(p) && isDigits(q)) {
      // by value: fewer digits (leading zeros aside) first, then digit by digit; the same value, fewer zeros first
      const zp = zeros(p), zq = zeros(q);
      d = (p.length - zp) - (q.length - zq);
      for (let k = 0; !d && k < p.length - zp; k++) d = p.charCodeAt(zp + k) - q.charCodeAt(zq + k);
      d = d || p.length - q.length;
    } else d = p.localeCompare(q);
    if (d) return d < 0 ? -1 : 1;
  }
  return Math.sign(x.length - y.length);
}
export function compareNames(a, b) {
  return compareParts(nameParts(a), nameParts(b));
}
// QuickJS's localeCompare compares the NFC forms by code point; an engine with a language's order (Intl, node) doesn't,
// and there nameSortKey gives null: its callers compare with compareParts instead.
const plainLocale = 'a'.localeCompare('B') > 0 && 'b'.localeCompare('a') > 0;
const wide = /[\ud800-\udfff\uffff]/;
const wideRun = /\uffff|[\ud800-\udbff][\udc00-\udfff]|[\ud800-\udfff]/g;
const lenChar = (n) => String.fromCharCode(0x100 + n);
// A string whose plain order (<, or an Array sort without a function: compared in C, no call per comparison) is
// compareNames' order, so a big list sorts in a blink (Files on a folder of 100 000 files: 1.7 million calls of a
// comparison function took seconds on QuickJS). Pieces are joined by "\0" (lower than any character of a name, so a name
// that is the start of another sorts first, as compareParts does); a number is "0", its length without leading zeros,
// its digits without them and its whole length (by value, then fewer zeros first; "0" sorts against a text piece as any
// digit does, since a text piece holds none); a character past U+FFFF is moved after U+E000..U+FFFF, where UTF-16's
// order and the code points' differ. null when the engine's localeCompare isn't plain (compare with compareParts then).
export function nameSortKey(s) {
  if (!plainLocale) return null;
  const parts = nameParts(s);
  let k = '';
  for (let i = 0; i < parts.length; i++) {
    const p = parts[i];
    if (i) k += '\0';
    if (isDigits(p)) {
      const z = zeros(p);
      k += `0${lenChar(p.length - z)}${z ? p.slice(z) : p}${lenChar(p.length)}`;
    } else {
      let n = ascii.test(p) ? p : p.normalize('NFC');
      if (wide.test(n)) {
        // past U+FFFF a character is two UTF-16 units from 0xD800, which sort before U+E000..U+FFFF though its code
        // point is above them: it gets U+FFFF in front (U+FFFF itself becomes U+FFFF U+0001); a lone half: no key
        let lone = false;
        n = n.replace(wideRun, (m) => (m === '\uffff' ? '\uffff\u0001' : m.length === 2 ? `\uffff${m}` : ((lone = true), m)));
        if (lone) return null;
      }
      k += n;
    }
  }
  return k;
}
// A new array of the items in compareNames order of nameOf(item); equal names keep their order (a stable sort).
export function sortByName(list, nameOf = (x) => x) {
  const keyed = list.map((item) => [nameParts(nameOf(item)), item]);
  keyed.sort((p, q) => compareParts(p[0], q[0]));
  return keyed.map((p) => p[1]);
}
