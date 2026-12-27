// imemodel.js — what the words chosen before do in a field (ime.js; server/src/imelearn.h). No imports: tested with node
// (server/tests/ime_model_test.mjs).
//
// words: what the field asked for in ime.attach: 'keep' an ordinary one, 'use' one that holds something private (a password
// shown, a program asking for one in the Terminal), anything else nothing. on: the person's switch (settings.imeWords).
// lord-server looks again at each word (js_sys.c ime_words_limit): a safe opened or a password asked for since counts too.
export const imeWords = ({ words, on }) => (on && (words === 'keep' || words === 'use') ? words : '');
