// convert.mjs — Spanish (Spain), es-ES, from the Rioplatense Spanish LordOS is written in (es, voseo), #405.
//
//   node tools/es-es/convert.mjs          adds to assets/locales/es-ES only what it lacks: a key, plural form or
//                                         namespace new in es, converted; every text already in es-ES stays as it is
//   node tools/es-es/convert.mjs --all    converts every text again from es (reviewed corrections in es-ES are lost,
//                                         except the ones kept in tools/es-es/fixes.json)
//   node tools/es-es/convert.mjs --help   the same for the Help articles (assets/help/es → assets/help/es-ES)
//
// The conversion: vos → tú ("Mantené" → "Mantén", "podés" → "puedes", "apagala" → "apágala"), and the words Spain says
// differently (computadora → ordenador with its gender, acá → aquí, mouse → ratón, placa de video → tarjeta
// gráfica, agregar → añadir, video → vídeo…): tools/es-es/words.mjs, then the per-key corrections of fixes.json. It is a
// first draft for a person to read: every key it adds is listed. tools/voseo-check.mjs (run by tools/i18n-check.mjs)
// fails on any vos form left in es-ES.
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { WORDS } from './words.mjs';

const here = path.dirname(fileURLToPath(import.meta.url));
const root = path.dirname(path.dirname(here));
const FIX = JSON.parse(fs.readFileSync(path.join(here, 'fixes.json'), 'utf8'));
// data from Unicode CLDR, whose "es" is Spain's Spanish already: copied as they are
const VERBATIM = new Set(['countries.json', 'languages.json', 'emoji.json', 'emojikw.json', 'format.json']);

const L = '[\\p{L}]';
const w = (s) => new RegExp(`(?<!${L})${s}(?!${L})`, 'gu');
const cap = (s) => s.charAt(0).toUpperCase() + s.slice(1);
const FEM = { la: 'el', una: 'un', esta: 'este', esa: 'ese', otra: 'otro', nueva: 'nuevo', misma: 'mismo', toda: 'todo', aquella: 'aquel',
  ninguna: 'ningún', alguna: 'algún', vieja: 'viejo', propia: 'propio', primera: 'primer', segunda: 'segundo', única: 'único' };
const FEM_PL = { las: 'los', unas: 'unos', estas: 'estos', esas: 'esos', otras: 'otros', nuevas: 'nuevos', mismas: 'mismos', todas: 'todos',
  algunas: 'algunos', varias: 'varios', muchas: 'muchos', pocas: 'pocos' };

// phrases, before the word map
const PHRASES = [
  // vos as a pronoun
  [w('por vos'), 'por ti'], [w('para vos'), 'para ti'], [w('sobre vos'), 'sobre ti'], [w('con vos'), 'contigo'],
  [w('de vos'), 'de ti'], [w('a vos'), 'a ti'], [w('entre vos y'), 'entre tú y'], [w('vos'), 'tú'], [w('Vos'), 'Tú'],
  // computadora → ordenador: the words before it change gender
  [w('a la computadora'), 'al computadora'], [w('de la computadora'), 'del computadora'],
  [w('A la computadora'), 'Al computadora'], [w('De la computadora'), 'Del computadora'],
  ...Object.entries(FEM).flatMap(([f, m]) => [[w(`${f} computadora`), `${m} computadora`], [w(`${cap(f)} computadora`), `${cap(m)} computadora`]]),
  ...Object.entries(FEM_PL).flatMap(([f, m]) => [[w(`${f} computadoras`), `${m} computadoras`], [w(`${cap(f)} computadoras`), `${cap(m)} computadoras`]]),
  [w('la notebook'), 'el portátil'], [w('La notebook'), 'El portátil'], [w('una notebook'), 'un portátil'], [w('esta notebook'), 'este portátil'],
  // cards: a "placa" is a board in Spain, a card is a "tarjeta"
  [w('placas de video'), 'tarjetas gráficas'], [w('placa de video'), 'tarjeta gráfica'], [w('Placas de video'), 'Tarjetas gráficas'],
  [w('Placa de video'), 'Tarjeta gráfica'], [w('placa de red'), 'tarjeta de red'], [w('placas de red'), 'tarjetas de red'],
  [w('Placa de red'), 'Tarjeta de red'], [w('placa de sonido'), 'tarjeta de sonido'], [w('Placa de sonido'), 'Tarjeta de sonido'],
  [w('placas de sonido'), 'tarjetas de sonido'], [w('placa madre'), 'placa base'], [w('Placa madre'), 'Placa base'],
  // logging in
  [w('pantalla de ingreso'), 'pantalla de inicio de sesión'], [w('página de ingreso'), 'página de inicio de sesión'],
  [w('contraseña de ingreso'), 'contraseña de inicio de sesión'], [w('ingresos fallidos'), 'inicios de sesión fallidos'],
  // downloading
  [w('vuelve a bajar'), 'vuelve a descargar'], [w('terminar de bajar'), 'terminar de descargar'], [w('se bajó'), 'se descargó'],
  [w('nunca baja nada'), 'nunca descarga nada'],
  // anyway, one by one, at a time, just now
  [w('Igual'), 'Aun así'], [/(?<![\p{L}])igual(?=[.?!,:;)…»]|$)/gu, 'de todos modos'],
  [/(?<![\p{L}])igual(?! (?:a|al|que|de|en|sin|para)(?![\p{L}]))(?=\s)/gu, 'aun así'],
  [w('de a uno'), 'de uno en uno'], [w('de a una'), 'de una en una'], [w('por vez'), 'a la vez'],
  [w('y recién entonces'), 'y solo entonces'], [w('recién al'), 'solo al'], [w('si recién le pediste'), 'si acabas de pedirle'],
  [w('coincidió recién'), 'coincidió hace un momento'], [/^recién$/u, 'ahora mismo'],
  [/(?<!más )(?<![\p{L}])allá(?![\p{L}])/gu, 'allí'],
  // a few more words of the Help articles
  [w('de costado'), 'hacia los lados'], [w('a los costados'), 'hacia los lados'], [w('Sigue andando'), 'Sigue en marcha'],
  [w('llenar'), 'rellenar'], [w('se llenan'), 'se rellenan'], [w('del tacho'), 'de la papelera'],
];
// after the word map: what ordenador (masculine) leaves, and a PC is masculine in Spain
const POST = [
  [w('de la otro ordenador'), 'del otro ordenador'], [w('la otro ordenador'), 'el otro ordenador'],
  [w('a el'), 'al'], [w('de el'), 'del'], [w('todas los ordenadores'), 'todos los ordenadores'], [w('Todas los ordenadores'), 'Todos los ordenadores'],
  [w('una PC'), 'un PC'], [w('Una PC'), 'Un PC'], [w('a la PC'), 'al PC'], [w('de la PC'), 'del PC'], [w('la PC'), 'el PC'],
  [w('La PC'), 'El PC'], [w('esta PC'), 'este PC'], [w('Esta PC'), 'Este PC'],
  [w('apenas'), 'en cuanto'], [w('Apenas'), 'En cuanto'],
];

function word(x) {
  const lower = x.toLowerCase();
  const r = WORDS[lower];
  if (r === undefined) return x;
  if (x === lower) return r;
  if (x.length > 1 && x === x.toUpperCase()) return r.toUpperCase();
  return x[0] !== lower[0] ? cap(r) : x;
}

// one text; key: "namespace.key[.form]", for fixes.json
export function convert(s, key = '') {
  for (const [re, to] of PHRASES) s = s.replace(re, to);
  s = s.replace(/[\p{L}]+/gu, word);
  for (const [re, to] of POST) s = s.replace(re, to);
  for (const [from, to] of FIX[key] || []) {
    if (!s.includes(from)) throw new Error(`tools/es-es/fixes.json: ${key} no longer has «${from}»`);
    s = s.split(from).join(to);
  }
  return s;
}

// es's value over es-ES's: the texts es-ES has are kept unless all
function merge(es, own, key, all, added) {
  if (typeof es === 'string') {
    if (!all && typeof own === 'string') return own;
    added.push(key);
    return convert(es, key);
  }
  if (es && typeof es === 'object') {
    const o = own && typeof own === 'object' && !Array.isArray(own) ? own : {};
    return Object.fromEntries(Object.entries(es).map(([k, v]) => [k, merge(v, o[k], `${key}.${k}`, all, added)]));
  }
  return es;
}

function catalogs(all) {
  const src = path.join(root, 'assets/locales/es'), dst = path.join(root, 'assets/locales/es-ES');
  fs.mkdirSync(dst, { recursive: true });
  const added = [];
  for (const f of fs.readdirSync(src).sort()) {
    if (!f.endsWith('.json') || f === 'meta.json') continue;
    const text = fs.readFileSync(path.join(src, f), 'utf8'), out = path.join(dst, f);
    if (VERBATIM.has(f)) { if (all || !fs.existsSync(out)) fs.writeFileSync(out, text); continue; }
    const ns = f.slice(0, -5);
    const own = fs.existsSync(out) ? JSON.parse(fs.readFileSync(out, 'utf8')) : {};
    const es = JSON.parse(text);
    // the keys in es's order; a key es no longer has is dropped (i18n-check would call it extra)
    const res = Object.fromEntries(Object.entries(es).map(([k, v]) => [k, merge(v, own[k], `${ns}.${k}`, all, added)]));
    fs.writeFileSync(out, `${JSON.stringify(res, null, 2)}\n`);
  }
  return added;
}

// a Help article: the text only, never a link's target, a code span or the front matter's keys
function article(md, id) {
  return md.split('\n').map((line, i) => {
    const front = /^(title|keywords): (.*)$/.exec(line);
    if (front) return `${front[1]}: ${convert(front[2], `help:${id}.${i}`)}`;
    if (/^(app|section|order): /.test(line) || /^(---|```)/.test(line)) return line;
    const keep = [];
    const masked = line.replace(/`[^`]*`|\]\([^)]*\)|<[^>]+>/g, (m) => { keep.push(m); return `\u0000${keep.length - 1}\u0000`; });
    return convert(masked, `help:${id}.${i}`).replace(/\u0000(\d+)\u0000/g, (m, n) => keep[Number(n)]);
  }).join('\n');
}

function help(all) {
  const src = path.join(root, 'assets/help/es'), dst = path.join(root, 'assets/help/es-ES');
  fs.mkdirSync(dst, { recursive: true });
  const added = [];
  for (const f of fs.readdirSync(src).sort()) {
    if (!f.endsWith('.md')) continue;
    const out = path.join(dst, f);
    if (!all && fs.existsSync(out)) continue;
    fs.writeFileSync(out, article(fs.readFileSync(path.join(src, f), 'utf8'), f.slice(0, -3)));
    added.push(f);
  }
  return added;
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const all = process.argv.includes('--all');
  const added = process.argv.includes('--help') ? help(all) : catalogs(all);
  for (const k of added.slice(0, 200)) console.log(`  ${k}`);
  console.log(`es-es: ${added.length} converted${added.length > 200 ? ' (first 200 listed)' : ''}; read them before committing`);
}
