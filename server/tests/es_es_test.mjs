// es_es_test.mjs — Spanish (Spain), es-ES (#405): tools/es-es/convert.mjs turns Rioplatense Spanish (vos) into
// peninsular Spanish (tú), and tools/voseo-check.mjs catches a vos form left in es-ES (i18n-check runs it).
//
//   node tests/es_es_test.mjs        (from server/; run_suites.sh runs it when node exists)
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.join(path.dirname(fileURLToPath(import.meta.url)), '../..');
const { convert, staleTexts } = await import(path.join(root, 'tools/es-es/convert.mjs'));
const { voseoWord, checkVoseo } = await import(path.join(root, 'tools/voseo-check.mjs'));

let n = 0, bad = 0;
const eq = (name, got, want) => {
  n++;
  if (JSON.stringify(got) !== JSON.stringify(want)) { bad++; console.log(`✗ ${name}: want ${JSON.stringify(want)}, got ${JSON.stringify(got)}`); }
};

// the issue's examples (settings.json): «Mantené», «arrastrá»
eq('Mantené', convert('Mantené pulsada la tecla y arrastrá la ventana.'), 'Mantén pulsada la tecla y arrastra la ventana.');
eq('present tense', convert('Si tenés una cuenta, podés elegirla.'), 'Si tienes una cuenta, puedes elegirla.');
eq('stem changes', convert('Volvé a intentarlo o probá de nuevo.'), 'Vuelve a intentarlo o prueba de nuevo.');
eq('irregular imperatives', convert('Hacé clic, poné un nombre y decí la frase.'), 'Haz clic, pon un nombre y di la frase.');
eq('clitics get their accent', convert('Apagala, fijate y asegurate.'), 'Apágala, fíjate y asegúrate.');
eq('vos as a pronoun', convert('Solo vos podés hacerlo; es para vos.'), 'Solo tú puedes hacerlo; es para ti.');
eq('the computer changes gender', convert('Reiniciá la computadora: esta computadora arranca.'), 'Reinicia el ordenador: este ordenador arranca.');
eq('of the computer', convert('el disco de la computadora'), 'el disco del ordenador');
eq('words of Spain', convert('Pasá el mouse acá y agregá un video.'), 'Pasa el ratón aquí y añade un vídeo.');
eq('a graphics card', convert('La placa de video no responde.'), 'La tarjeta gráfica no responde.');
eq('standard words stay', convert('Ya está: más tarde podrá verlo así.'), 'Ya está: más tarde podrá verlo así.');
eq('placeholders stay', convert('Elegí {name} ({count})'), 'Elige {name} ({count})');
eq('case is kept', convert('ELEGÍ'), 'ELIGE');

eq('voseo: Mantené', voseoWord('Mantené'), true);
eq('voseo: arrastrá (not a future)', voseoWord('arrastrá'), true);
eq('voseo: tenés', voseoWord('tenés'), true);
eq('voseo: an unknown vos form', voseoWord('reconfigurá'), true);
eq('voseo: computadora', voseoWord('computadora'), true);
eq('not voseo: mantén', voseoWord('mantén'), false);
eq('not voseo: a future', voseoWord('podrá'), false);
eq('not voseo: a tú future', voseoWord('verás'), false);
eq('not voseo: está', voseoWord('está'), false);
eq('not voseo: inglés', voseoWord('inglés'), false);
eq('es-ES has no vos form', checkVoseo({ quiet: true }).problems.length, 0);

// QA 0.8.10.3 R7: a text changed in es after es-ES had it is out of date (Settings → Android kept "unos 2 GB")
eq('es-ES says what es says', staleTexts(), []);
{
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'lord-es-es-')), made = [];
  const put = (f, text) => { const p = path.join(dir, f); fs.mkdirSync(path.dirname(p), { recursive: true }); fs.writeFileSync(p, text); made.push(p); };
  const both = (es, own) => { put('assets/locales/es/a.json', JSON.stringify(es)); put('assets/locales/es-ES/a.json', JSON.stringify(own)); };
  fs.mkdirSync(path.join(dir, 'assets/help/es'), { recursive: true });
  both({ k: 'Activá Android.', p: { one: 'uno', other: 'otros' } }, { k: 'Activa Android.', p: { one: 'uno', other: 'otros' } });
  eq('the same text: nothing', staleTexts(dir), []);
  both({ k: 'Activá Android, que ocupa unos GB.', p: { one: 'uno', other: 'varios' } }, { k: 'Activa Android.', p: { one: 'uno', other: 'otros' } });
  eq('es changed: both keys', staleTexts(dir), ['a.k', 'a.p.other']);
  both({ k: 'Hola', nuevo: 'Elegí' }, { k: 'Hola' });
  eq('a new key', staleTexts(dir), ['a.nuevo']);
  both({ k: 'Hola' }, { k: 'Hola' });
  put('assets/help/es/x.md', 'Elegí uno.\n'); put('assets/help/es-ES/x.md', 'Escoge uno.\n');
  eq('a Help article', staleTexts(dir), ['assets/help/es-ES/x.md']);
  for (const f of new Set(made)) fs.unlinkSync(f);
  for (const d of ['assets/locales/es', 'assets/locales/es-ES', 'assets/locales', 'assets/help/es', 'assets/help/es-ES', 'assets/help', 'assets', '.']) fs.rmdirSync(path.join(dir, d));
}

console.log(bad ? `es-es: ${bad} of ${n} failed` : `es-es: ${n}/${n} ok`);
process.exit(bad ? 1 : 0);
