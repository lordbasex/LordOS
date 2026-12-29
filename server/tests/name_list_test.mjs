// name_list_test.mjs — names in a sentence (sdk/namelistmodel.js) with each language's own data (format.json "list"), against Intl's
import { readdirSync, readFileSync } from 'node:fs';
import { joinList, midSentence } from '../../sdk/namelistmodel.js';

let n = 0, bad = 0;
const eq = (name, a, b) => { n++; if (a !== b) { bad++; console.log(`FAIL ${name}: ${JSON.stringify(a)} != ${JSON.stringify(b)}`); } };
const plain = (s) => s.replace(/[\u200e\u200f]/g, '');
const dir = new URL('../../assets/locales/', import.meta.url), langs = readdirSync(dir), names = ['Iris', 'YubiKey 5C NFC', 'Hielo', 'Hilo'];
for (const l of langs) {
  const rule = JSON.parse(readFileSync(new URL(`${l}/format.json`, dir), 'utf8')).list;
  if (!rule) { n++; bad++; console.log(`FAIL ${l}: no "list"`); continue; }
  const f = Intl.ListFormat.supportedLocalesOf(l).length ? new Intl.ListFormat(l, { type: 'conjunction' }) : null;
  eq(`${l}: none and one`, `${joinList([], rule, l)}|${joinList(['A'], rule, l)}`, '|A');
  if (f) for (const x of [['A', 'B'], ['A', 'B', 'C'], ['A', 'B', 'C', 'D'], ...names.map((y) => ['A', y]), ...names.map((y) => ['A', 'B', y])]) eq(`${l}: ${x}`, joinList(x, rule, l), plain(f.format(x)));
}
eq('no rule', joinList(['A', 'B', 'C'], null), 'A, B, C');
for (const [l, a, b] of [['es', 'Clave de recuperación', 'clave de recuperación'], ['de', 'Passwort', 'Passwort'], ['en', 'PIN', 'PIN'], ['tr', 'İki', 'iki'], ['tr', 'Isı', 'ısı'], ['ja', 'リカバリーキー', 'リカバリーキー'], ['en', '', '']]) eq(`${l}: ${a}`, midSentence(a, l), b);
console.log(`name-list-test: ${n - bad} passed, ${bad} failed`);
process.exit(bad ? 1 : 0);
