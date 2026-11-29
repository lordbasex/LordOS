// Mail's rich text compose (apps/mail/richmodel.js), from server/: node tests/mail_rich_model_test.mjs
import assert from 'node:assert/strict';
import { richStyles, richWeight, B, I, S, C, M, L, H, Q } from '../../apps/mail/richmodel.js';

const at = (text, sub, k = 0) => { const f = richStyles(text); return f[text.indexOf(sub) + k]; };
const t1 = 'a **bold** b';
assert.equal(at(t1, '**'), M); assert.equal(at(t1, 'bold'), B); assert.equal(at(t1, '** b'), M); assert.equal(at(t1, ' b', 1), 0);
assert.equal(richWeight(at(t1, 'bold')), 700); assert.equal(richWeight(at(t1, 'a')), 400);
assert.equal(at('x *it* y', 'it'), I); assert.equal(at('x *it* y', '*'), M);
assert.equal(at('x _it_ y', 'it'), I);
assert.equal(at('snake_case_name', 'case'), 0, 'no italic inside a word');
assert.equal(at('2 * 3 * 4', '3'), 0, 'a lone star is no italic');
assert.equal(at('~~gone~~', 'gone'), S);
assert.ok(at('***both***', 'both') & B, 'bold and italic at once: at least bold');
const code = 'run `**x**` now';
assert.equal(at(code, '**x') & (C | B), C, 'nothing inside code is formatting');
assert.equal(richWeight(at(code, 'x')), 1400);
const link = 'see [the site](https://example.com) ok';
assert.equal(at(link, 'the site'), L); assert.equal(at(link, '['), M); assert.equal(at(link, 'https'), M); assert.equal(at(link, ' ok', 1), 0);
const head = '# Title **x**\nbody';
assert.equal(at(head, '# '), H | M); assert.equal(at(head, 'Title'), H); assert.equal(at(head, 'x') & (H | B), H | B); assert.equal(at(head, 'body'), 0);
assert.equal(richWeight(at(head, 'Title')), 700);
assert.equal(at('> quoted', '>'), Q | M); assert.equal(at('> quoted', 'quoted'), Q);
const fence = 'a\n```\n**no**\n```\nb';
assert.equal(at(fence, '**no') & (C | B), C); assert.equal(at(fence, '```'), C | M); assert.equal(at(fence, 'b'), 0);
assert.equal(richStyles('').length, 0);
assert.equal(richStyles('ä **ü** 😀').length, 'ä **ü** 😀'.length);
console.log('mail-rich-model-test: ok');
