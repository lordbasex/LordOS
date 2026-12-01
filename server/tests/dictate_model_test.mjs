// dictate_model_test.mjs — sdk/dictatemodel.js: the language asked of Whisper, the button's state, the timer, where the
// heard words go in the draft, and the error messages.
import { dictateLang, dictateView, dictateClock, insertDictation, dictateErrorKey, DICTATE_MAX_SECONDS, DICTATE_ERRORS } from '../../sdk/dictatemodel.js';
import { readFileSync } from 'node:fs';

let pass = 0, fail = 0;
const eq = (name, got, want) => {
  const g = JSON.stringify(got), w = JSON.stringify(want);
  if (g === w) pass++; else { fail++; console.log(`FAIL ${name}: got ${g}, want ${w}`); }
};

// the language: the same rule as sttproto.c stt_locale_lang
eq('es', dictateLang('es'), 'es');
eq('pt-BR', dictateLang('pt-BR'), 'pt');
eq('zh-Hant', dictateLang('zh-Hant'), 'zh');
eq('fil is tl', dictateLang('fil'), 'tl');
eq('es_AR.UTF-8', dictateLang('es_AR.UTF-8'), 'es');
eq('empty', dictateLang(''), 'auto');
eq('junk', dictateLang('X1'), 'auto');

// the button's state
eq('idle by default', dictateView(null).phase, 'idle');
eq('unavailable', dictateView({ state: 'listening' }, false).phase, 'unavailable');
eq('listening', dictateView({ state: 'listening', seconds: 3.4, max: 120, level: 57.6 }), { phase: 'listening', seconds: 3.4, level: 58, left: 117, error: '', ready: false, working: false });
// pieces: one is written down while listening goes on (working), one waits to be taken (ready)
eq('a piece being written', dictateView({ state: 'listening', seconds: 9, max: 120, working: true }).working, true);
eq('a piece ready', dictateView({ state: 'listening', seconds: 9, max: 120, ready: true }).ready, true);
eq('only true counts', [dictateView({ state: 'listening', ready: 1 }).ready, dictateView({ state: 'listening', working: 'yes' }).working], [false, false]);
eq('idle never works', dictateView({ state: 'idle', working: true }).working, false);
eq('the limit is two minutes', DICTATE_MAX_SECONDS, 120);
// pieces arrive one after another at the caret: spaced, and capitalised only where a sentence starts
{
  let text = '';
  for (const piece of ['Hola Diana.', 'te escribo por el presupuesto', 'Mañana lo mando.']) text = insertDictation(text, '', piece).text;
  eq('three pieces', text, 'Hola Diana. Te escribo por el presupuesto Mañana lo mando.');
  const mid = insertDictation('Antes ', ' después', 'en el medio');
  eq('a piece in the middle of a line', mid.text, 'Antes en el medio después');
}
eq('an unknown state is idle', dictateView({ state: 'hacked' }).phase, 'idle');
eq('level clamped', [dictateView({ state: 'listening', level: 900 }).level, dictateView({ state: 'listening', level: -4 }).level], [100, 0]);
eq('error carries its code', dictateView({ state: 'error', error: 'timeout' }).error, 'timeout');
eq('busy', dictateView({ state: 'busy' }).phase, 'busy');
eq('no max: the limit', dictateView({ state: 'listening', seconds: 0 }).left, DICTATE_MAX_SECONDS);

// the timer
eq('0:00', dictateClock(0), '0:00');
eq('1:05', dictateClock(65.9), '1:05');
eq('2:00', dictateClock(120), '2:00');
eq('junk', dictateClock('x'), '0:00');

// inserting what was heard
eq('an empty draft: capitalised', insertDictation('', '', 'hola qué tal'), { text: 'Hola qué tal', caret: 12 });
eq('after a word: a space before', insertDictation('Hola', '', 'qué tal'), { text: 'Hola qué tal', caret: 12 });
eq('after a sentence: capitalised', insertDictation('Hola.', '', 'nos vemos'), { text: 'Hola. Nos vemos', caret: 15 });
eq('after a space: no extra space', insertDictation('Hola ', '', 'mundo'), { text: 'Hola mundo', caret: 10 });
eq('mid-text: a space after too', insertDictation('Hola ', 'mundo', 'querido'), { text: 'Hola querido mundo', caret: 12 });
eq('before punctuation: no space after', insertDictation('Hola ', '.', 'mundo'), { text: 'Hola mundo.', caret: 10 });
eq('after a new line: capitalised', insertDictation('Hola,\n', '', 'te escribo'), { text: 'Hola,\nTe escribo', caret: 16 });
eq('after a comma: lower case', insertDictation('Hola,', '', 'te escribo'), { text: 'Hola, te escribo', caret: 16 });
eq('after ¿: no space', insertDictation('¿', '?', 'cómo estás'), { text: '¿Cómo estás?', caret: 11 });
eq('blanks inside made one', insertDictation('', '', '  uno   dos  '), { text: 'Uno dos', caret: 7 });
eq('nothing heard: nothing changes', insertDictation('Hola', ' mundo', '   '), { text: 'Hola mundo', caret: 4 });

// errors
eq('permission', dictateErrorKey('media.denied.microphone'), 'shell.voice.dictate.noPermission');
eq('agent', dictateErrorKey('hands.refused'), 'shell.voice.dictate.hands');
eq('unknown', dictateErrorKey('weird'), 'shell.voice.dictate.failed');
eq('nothing', dictateErrorKey(undefined), 'shell.voice.dictate.failed');
// every key the model can give exists in every language's shell.json
const langs = ['en', 'es', 'pt', 'ar', 'zh-Hant'];
for (const L of langs) {
  const shell = JSON.parse(readFileSync(new URL(`../../assets/locales/${L}/shell.json`, import.meta.url), 'utf8'));
  for (const k of new Set([...Object.values(DICTATE_ERRORS), 'shell.voice.dictate.failed'])) eq(`${L} has ${k}`, typeof shell[k.replace(/^shell\./, '')], 'string');
}

console.log(`dictate-model-test: ${pass} passed, ${fail} failed`);
process.exit(fail ? 1 : 0);
