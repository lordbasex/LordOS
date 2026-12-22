// voseo-check.mjs — keeps Spanish (Spain), es-ES, in tú (#405): no vos form or Rioplatense word in its texts.
//
//   node tools/voseo-check.mjs           (also run by tools/i18n-check.mjs)
//
// Scans assets/locales/es-ES/*.json (not the CLDR data: country, language and emoji names) and assets/help/es-ES/*.md.
// A word fails when it is one of tools/es-es/words.mjs's vos forms or Rioplatense words, or when it ends like a vos
// form (an accented -á, -ás, -és or -ís) and is neither a future ("podrá", "verás": a verb's infinitive + the ending)
// nor in the STANDARD list there (está, más, inglés…). Exits with code 1 on any; tools/es-es/convert.mjs makes the tú
// form. ALLOW: [file pattern, word, why] for a word that is right in Spain where it stands.
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { VOSEO, STANDARD } from './es-es/words.mjs';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const SKIP = new Set(['countries.json', 'languages.json', 'emoji.json', 'emojikw.json', 'format.json', 'meta.json']);
// Rioplatense words that are also right in Spain where they are used: only the vos forms and these always fail
const ALWAYS = new Set([...Object.keys(VOSEO), 'acá', 'computadora', 'computadoras', 'celular', 'notebook', 'mouse', 'mouses', 'parlante', 'parlantes']);
const ALLOW = [];
// irregular future stems: podrá, tendrá, saldrá, hará, dirá, sabrá, habrá, querrá, pondrá, vendrá, valdrá, cabrá
const FUTURE_STEM = /(?:ar|er|ir|podr|tendr|saldr|har|dir|sabr|habr|querr|pondr|vendr|valdr|cabr)$/;
const future = (lw) => /[áé]s?$/.test(lw) && FUTURE_STEM.test(lw.replace(/[áé]s?$/, ''));

export function voseoWord(word) {
  const lw = word.toLowerCase();
  if (ALWAYS.has(lw)) return true;
  if (STANDARD.has(lw) || !/(á|ás|és|ís)$/.test(lw)) return false;
  return !future(lw);
}

const strings = (v, out) => {
  if (typeof v === 'string') out.push(v);
  else if (v && typeof v === 'object') for (const x of Object.values(v)) strings(x, out);
  return out;
};

export function checkVoseo({ quiet = false } = {}) {
  const problems = [];
  const scan = (file, texts) => {
    for (const t of texts) for (const m of t.matchAll(/[\p{L}]+/gu)) {
      if (!voseoWord(m[0]) || ALLOW.some(([f, word]) => f.test(file) && word === m[0])) continue;
      problems.push({ file, word: m[0], text: t.length > 90 ? `${t.slice(0, 90)}…` : t });
    }
  };
  const loc = path.join(root, 'assets/locales/es-ES');
  if (fs.existsSync(loc)) {
    for (const f of fs.readdirSync(loc).sort()) {
      if (!f.endsWith('.json') || SKIP.has(f)) continue;
      scan(`assets/locales/es-ES/${f}`, strings(JSON.parse(fs.readFileSync(path.join(loc, f), 'utf8')), []));
    }
  }
  const help = path.join(root, 'assets/help/es-ES');
  if (fs.existsSync(help)) {
    for (const f of fs.readdirSync(help).sort()) {
      if (!f.endsWith('.md')) continue;
      // a link's target and code are not text
      const text = fs.readFileSync(path.join(help, f), 'utf8').replace(/`[^`]*`|\]\([^)]*\)|<[^>]+>/g, ' ');
      scan(`assets/help/es-ES/${f}`, text.split('\n'));
    }
  }
  if (!quiet) {
    for (const p of problems.slice(0, 50)) console.log(`✗ vos form or Rioplatense word "${p.word}" in ${p.file}: ${p.text}`);
    console.log(`voseo (es-ES): ${problems.length ? `${problems.length} problem(s)` : 'ok'}`);
  }
  return { problems };
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  process.exit(checkVoseo().problems.length ? 1 : 0);
}
