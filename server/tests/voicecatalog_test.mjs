// voicecatalog_test.mjs — the voices LordOS offers and their package names (sdk/voicecatalog.js).
//
//   node tests/voicecatalog_test.mjs        (from server/; run_suites.sh runs it when node exists)
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const C = await import(path.join(here, '../../sdk/voicecatalog.js'));
const { VOICE_LANGS, VOICES, SOURCE_LICENSES, modelPackage, voicePackage, voiceLabel, hasVoice } = C;

let n = 0, bad = 0;
const eq = (name, got, want) => {
  n++;
  const g = JSON.stringify(got), w = JSON.stringify(want);
  if (g !== w) { bad++; console.log(`✗ ${name}: want ${w}, got ${g}`); }
};
const ok = (name, v) => eq(name, !!v, true);

eq('23 voices', VOICES.length, 23);
eq('no repeated voice', new Set(VOICES.map((v) => v.id)).size, VOICES.length);
ok('left out: jean (non-commercial), cosette, javert, marius', !VOICES.some((v) => ['jean', 'cosette', 'javert', 'marius'].includes(v.id)));
ok('every voice has a license that allows redistribution', VOICES.every((v) => SOURCE_LICENSES[v.source]));
ok('every gender is f or m', VOICES.every((v) => v.gender === 'f' || v.gender === 'm'));
ok('voice ids are plain names (say.c, speak.c)', VOICES.every((v) => /^[a-z0-9_]{1,60}$/.test(v.id)));
ok('each language\'s own voice is in the list', VOICE_LANGS.every((l) => VOICES.some((v) => v.id === l.own)));
eq('languages', VOICE_LANGS.map((l) => l.id), ['es', 'en', 'pt', 'fr', 'de', 'it', 'nl']);
eq('own voices', VOICE_LANGS.map((l) => l.own), ['lola', 'alba', 'rafael', 'estelle', 'juergen', 'giovanni', 'daan']);
eq('HD names as lord-tts accepts them', VOICE_LANGS.map((l) => l.hd), ['spanish_24l', 'english_2026-09_24l', 'portuguese_24l', 'french_24l', 'german_24l', 'italian_24l', 'dutch_24l']);
eq('standard names (audio.cpp GGUF, or Kyutai\'s folder for Dutch)', VOICE_LANGS.map((l) => l.standard + (l.standardDir ? '/' : '')), ['spanish', 'english', 'portuguese', 'french', 'german', 'italian', 'dutch/']);
ok('every language has a sample and sizes', VOICE_LANGS.every((l) => l.sample.length > 40 && l.mb.standard > 0 && l.mb.hd > 0 && l.mb.voice > 0 && l.mb.voiceHd > 0));
ok('every language\'s own voice is in both qualities', VOICE_LANGS.every((l) => hasVoice(l.own, true, l.id) && hasVoice(l.own, false, l.id)));

eq('model', modelPackage('es', false), 'lordos-voice-es');
eq('model HD', modelPackage('pt', true), 'lordos-voice-pt-hd');
eq('voice', voicePackage('es', 'lola', false), 'lordos-voice-es-lola');
eq('voice HD, underscore', voicePackage('en', 'bill_boerst', true), 'lordos-voice-en-bill-boerst-hd');
eq('unknown language', modelPackage('ru', true), null);
eq('French HD model', modelPackage('fr', true), 'lordos-voice-fr-hd');
eq('Dutch standard model', modelPackage('nl', false), 'lordos-voice-nl');
eq('unknown voice', voicePackage('es', 'jean', true), null);
eq('a name can\'t sneak in', voicePackage('es', 'lola lordos-x', false), null);
eq('daan only in HD', [hasVoice('daan', true), hasVoice('daan', false), voicePackage('es', 'daan', false)], [true, false, null]);
eq('daan in French and Dutch standard too', [voicePackage('fr', 'daan', false), voicePackage('nl', 'daan', false), voicePackage('de', 'daan', false)], ['lordos-voice-fr-daan', 'lordos-voice-nl-daan', null]);
eq('22 standard voices', VOICES.filter((v) => hasVoice(v.id, false)).length, 22);
const all = VOICE_LANGS.flatMap((l) => [false, true].flatMap((hd) => [modelPackage(l.id, hd), ...VOICES.filter((v) => hasVoice(v.id, hd, l.id)).map((v) => voicePackage(l.id, v.id, hd))]));
ok('every voice the catalog offers has a package', all.every(Boolean));
eq('packages', all.length, 7 * 2 + 7 * 23 + 5 * 22 + 2 * 23);
ok('every package name is a valid Debian name', all.every((p) => /^[a-z0-9][a-z0-9+.-]+$/.test(p)));
eq('no two packages share a name', new Set(all).size, all.length);
eq('label', voiceLabel('peter_yearsley'), 'Peter Yearsley');

// what the packages are built from (GitHub #635): every file pinned by revision and SHA-256, none left over
const files = C.voiceFiles();
eq('files: 7 HD folders of 25, 5 standard languages of 23, French\'s 24 and Dutch\'s 25', files.length, 7 * 25 + 5 * 23 + 24 + 25);
ok('every file has a SHA-256', files.every((f) => /^[0-9a-f]{64}$/.test(f.sha256 || '')));
ok('every file is taken at a fixed revision', files.every((f) => /^[0-9a-f]{40}$/.test(f.revision)));
eq('no hash without a file', Object.values(C.VOICE_SHA256).reduce((k, d) => k + Object.keys(d).length, 0), files.length);
eq('no file twice', new Set(files.map((f) => f.file)).size, files.length);
eq('Spanish\'s standard model', files.find((f) => f.file === 'es/standard.gguf')?.path, 'PocketTTS-GGUF/spanish/pocket-tts-spanish-q8_0.gguf');
eq('Dutch\'s is Kyutai\'s folder', files.find((f) => f.file === 'nl/standard/embeddings/daan.safetensors')?.path, 'languages/dutch/embeddings/daan.safetensors');

console.log(`voicecatalog_test: ${n - bad}/${n}`);
process.exit(bad ? 1 : 0);
