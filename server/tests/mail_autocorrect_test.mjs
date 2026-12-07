// Mail's autocorrect and paragraph languages (apps/mail/autocorrect.js, Mail roadmap stage 2), from server/:
// node tests/mail_autocorrect_test.mjs
import assert from 'node:assert/strict';
import { wordBefore, normalizeReplacements, matchCase, sentenceStart, replaceWord, editDistance, closeSuggestion, detectLang, paragraphLanguages, languageAt } from '../../apps/mail/autocorrect.js';

let n = 0;
const eq = (a, b, m) => { assert.deepEqual(a, b, m); n++; };

eq(wordBefore('hello teh ', 9), { a: 6, b: 9, word: 'teh' });
eq(wordBefore("it's ", 4), { a: 0, b: 4, word: "it's" });
eq(wordBefore('--x- ', 4), { a: 2, b: 3, word: 'x' }, 'hyphens only inside a word');
eq(wordBefore('a  ', 2), null);
eq(normalizeReplacements([{ from: 'teh', to: 'the' }, { from: 'Teh', to: 'x' }, { from: 'a b', to: 'x' }, { from: 'x', to: 'x' }, null, { from: 'y', to: 'line\nbreak' }]),
  [{ from: 'teh', to: 'the' }, { from: 'y', to: 'line break' }]);
eq(normalizeReplacements(Array.from({ length: 600 }, (_, i) => ({ from: `w${i}`, to: 'x' }))).length, 500, 'at most 500');
eq(matchCase('Teh', 'the'), 'The'); eq(matchCase('TEH', 'the'), 'THE'); eq(matchCase('teh', 'the'), 'the');
eq(sentenceStart('', 0), true); eq(sentenceStart('Done. ', 6), true); eq(sentenceStart('a\n', 2), true); eq(sentenceStart('one two ', 4), false);
eq(sentenceStart('e.g. ', 5), false, 'one letter before the dot is an abbreviation');
const repl = [{ from: 'teh', to: 'the' }, { from: 'brb', to: 'be right back' }];
eq(replaceWord('teh', { replacements: repl, text: 'x teh', at: 2 }), 'the');
eq(replaceWord('Brb', { replacements: repl, text: 'Brb', at: 0 }), 'Be right back');
eq(replaceWord('hello', { capitalize: true, text: 'hello', at: 0 }), 'Hello', 'a capital at the start');
eq(replaceWord('hello', { capitalize: true, text: 'Hi. hello', at: 4 }), 'Hello');
eq(replaceWord('hello', { capitalize: true, text: 'say hello', at: 4 }), null, 'not inside a sentence');
eq(replaceWord('teh', { replacements: repl, capitalize: true, text: 'teh', at: 0 }), 'The', 'both');
eq(replaceWord('x2', { capitalize: true, text: 'x2', at: 0 }), null, 'never a word with digits');
eq(replaceWord('lordos', { capitalize: true, text: 'site lordos.org', at: 5 }), null);
eq(editDistance('teh', 'the'), 1, 'a swap is one edit'); eq(editDistance('kitten', 'sitting'), 3); eq(editDistance('a', 'abcdefgh', 2), 3);
eq(closeSuggestion('recieve', ['receive', 'relieve']), 'receive');
eq(closeSuggestion('cancion', ['canción']), 'canción', 'only an accent');
eq(closeSuggestion('dog', ['fog']), null, 'not the first letter');
eq(closeSuggestion('ab', ['an']), null, 'too short');
eq(closeSuggestion('housse', ['house', 'mouse']), 'house');
eq(closeSuggestion('xyzzyq', ['xylophone']), null, 'too far');
eq(closeSuggestion('word', []), null);
const langs = ['es_AR', 'en_US', 'pt_BR'];
eq(detectLang('Hola, gracias por la propuesta. Mañana está bien para la llamada', langs), 'es_AR');
eq(detectLang('Thanks for the proposal, we will see you at the meeting', langs), 'en_US');
eq(detectLang('Obrigado, você está convidado para a reunião', langs), 'pt_BR');
eq(detectLang('OK', langs), '', 'one word says nothing');
eq(detectLang('Привет, как дела', ['en_US', 'ru_RU']), 'ru_RU', 'by script');
const paras = paragraphLanguages('Hola, gracias por la propuesta y el plan\n\nThanks for the plan and the time you have\nOK', langs);
eq(paras.map((p) => p[2]), ['es_AR', 'en_US', 'en_US'], 'a paragraph that says nothing takes the one before');
eq(languageAt(paras, 3), 'es_AR');
eq(languageAt(paras, paras[1][0] + 2), 'en_US');
console.log(`mail_autocorrect_test: ${n} checks passed`);
