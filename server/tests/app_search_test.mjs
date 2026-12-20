// app_search_test.mjs — (QA round 14 SR-1) how a typed search matches an app (sdk/appsearchmodel.js), and the catalogs'
// words for every native app: each app a launcher lists has shell.spotlight.keywords.<id> in English, and every language
// has exactly the same keys, none empty ("correo" found nothing in Spanish: only Mail had words, and the launchers' grids
// never read them). The scene over whole themes is tests/app_search_scene.mjs.
import assert from 'node:assert';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { foldText, scoreText, appSearchScore, launcherKeywords } from '../../sdk/appsearchmodel.js';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..', '..');

// (a) folding and the score's order: whole > prefix > a word's start > inside > letters in order
assert.equal(foldText('Configuración'), 'configuracion');
assert.equal(foldText('Ç É Ñ'), 'c e n');
// (Round 15 LS-1) accents and case, every script that has them
assert.equal(foldText('Máquinas'), 'maquinas');
assert.equal(foldText('MÁQUINAS'), 'maquinas');
assert.equal(foldText('Câmera Informações'), 'camera informacoes');
assert.equal(foldText('Réglages Éditeur'), 'reglages editeur');
assert.equal(foldText('Passwörter Straße'), 'passworter strasse');
assert.equal(foldText('Ayarlar İnternet ılık'), 'ayarlar internet ilik');     // Turkish dotted İ and dotless ı
assert.equal(foldText('Ελληνικά Ρυθμίσεις'), 'ελληνικα ρυθμισεις');
assert.equal(foldText('Настройки Йод'), 'настроики иод');                  // й folds like the others (й ≈ и when typed)
assert.equal(foldText('الإعدادات'), foldText('الإعدادات'.replace(/[\u064b-\u065f]/g, '')));
assert.equal(foldText('ملفّات'), 'ملفات');                                  // Arabic shadda
assert.equal(foldText('ＭＡＩＬ'), 'mail');                                   // full-width
assert.equal(foldText('設定'), '設定');
assert.equal(foldText('सेटिंग्स'), 'सेटिंग्स'.normalize('NFKD'));               // Devanagari vowel signs stay
// a theme's launcher filter only lower-cases: the entry's keywords carry the folded forms
assert.match(launcherKeywords({ name: 'Máquinas' }, 'máquina virtual vm', 'virtual machine'), /(^| )maquinas( |$)/);
assert.match(launcherKeywords({ name: 'Máquinas' }, 'máquina virtual vm', null), /maquina virtual vm/);
assert.equal(launcherKeywords({ name: 'Mail', keywords: '' }, null, null), '');
assert.equal(launcherKeywords({ name: 'Files', keywords: ['a', 'b'] }, null, null), 'a b');
assert.equal(scoreText('mail', 'mail'), 100);
assert.equal(scoreText('Mail', 'ma'), 80);
assert.equal(scoreText('correo email', 'email'), 60);
assert.equal(scoreText('e-mail', 'mail'), 60);
assert.equal(scoreText('a;b;webcam', 'webcam'), 60);            // a Linux entry's Keywords list
assert.equal(scoreText('notepad', 'pad'), 40);
assert.equal(scoreText('calculator', 'clc'), 15);
assert.equal(scoreText('calculator', 'clc', false), 0);
assert.equal(scoreText(['photo', 'camera'], 'camera'), 60);

// (b) an app's texts: its localized name wins, the words count less, and only as written
const mail = { name: 'Mail', enName: null, localKeywords: 'correo email e-mail', englishKeywords: 'email e-mail inbox', id: 'mail' };
const settings = { name: 'Ajustes', enName: 'Settings', localKeywords: 'configuración preferencias', englishKeywords: 'preferences', id: 'settings' };
assert.ok(appSearchScore('correo', mail) > 0);
assert.ok(appSearchScore('inbox', mail) > 0);                    // the English words in any language
assert.equal(appSearchScore('correo', settings), 0);
assert.ok(appSearchScore('configuracion', settings) > 0);       // accents optional
assert.ok(appSearchScore('settings', settings) > 0);            // the English name
assert.ok(appSearchScore('ajustes', settings) > appSearchScore('configuracion', settings));
assert.equal(appSearchScore('ajs', settings, { fuzzy: false }), 0);
assert.ok(appSearchScore('ajs', settings) > 0);
assert.equal(appSearchScore('', mail), 0);
assert.equal(appSearchScore('mail', null), 0);
assert.equal(appSearchScore('shell', { name: 'X', localKeywords: null, englishKeywords: null, id: 'x' }), 0);

// (c) the catalogs: every native app a launcher lists has words in English, every language the same keys, none empty
const PREFIX = 'spotlight.keywords.';
const locales = path.join(root, 'assets', 'locales');
const keysOf = (lang) => {
  const cat = JSON.parse(fs.readFileSync(path.join(locales, lang, 'shell.json'), 'utf8'));
  return Object.fromEntries(Object.entries(cat).filter(([k]) => k.startsWith(PREFIX)));
};
const en = keysOf('en');
const apps = fs.readdirSync(path.join(root, 'apps')).filter((d) => fs.existsSync(path.join(root, 'apps', d, 'manifest.json')))
  .map((d) => JSON.parse(fs.readFileSync(path.join(root, 'apps', d, 'manifest.json'), 'utf8')))
  .filter((m) => !m.hidden && m.launcher !== false && !m.live);
assert.ok(apps.length > 20, 'the native apps');
for (const m of apps) assert.ok(String(en[PREFIX + m.id] || '').trim(), `en: ${PREFIX}${m.id} (the words that find ${m.name})`);
const want = Object.keys(en).sort();
for (const lang of fs.readdirSync(locales)) {
  if (!fs.existsSync(path.join(locales, lang, 'shell.json'))) continue;
  const kw = keysOf(lang);
  assert.deepEqual(Object.keys(kw).sort(), want, `${lang}: the same ${PREFIX}* keys as English`);
  for (const [k, v] of Object.entries(kw)) {
    assert.ok(typeof v === 'string' && v.trim(), `${lang}: ${k} empty`);
    assert.ok(!v.includes(PREFIX), `${lang}: ${k} holds a key`);
  }
}

// (d) Spanish and Portuguese: the words QA asked for
const es = keysOf('es'), pt = keysOf('pt');
assert.match(es[`${PREFIX}mail`], /\bcorreo\b/);
assert.match(es[`${PREFIX}settings`], /configuración/);
assert.match(pt[`${PREFIX}mail`], /\bcorreio\b/);
assert.match(pt[`${PREFIX}mail`], /e-mail/);
assert.match(pt[`${PREFIX}settings`], /configurações/);
console.log('app_search_test: ok');
