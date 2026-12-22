// files_scrollmemo_test.mjs — GitHub #407 point 2 (apps/files/scrollmemo.js): each tab of Files keeps where its list was
// scrolled to, per place; the split view's panes take theirs along when they swap.
import assert from 'node:assert';
import { placeKey, scrollFor, noteScroll, swapScroll, copyScroll, forgetScroll, MEMO_MAX, OTHER } from '../../apps/files/scrollmemo.js';

const docs = placeKey({ type: 'dir', path: '/home/u/Documents' });
const pics = placeKey({ type: 'dir', path: '/home/u/Pictures' });
assert.notEqual(docs, pics);
assert.equal(placeKey({ type: 'dir', path: '/a' }), placeKey({ type: 'dir', path: '/a' }));
assert.notEqual(placeKey({ type: 'tag', color: 'red' }), placeKey({ type: 'tag', color: 'blue' }));
assert.notEqual(placeKey({ type: 'search', query: 'a' }), placeKey({ type: 'search', query: 'b' }));
assert.equal(placeKey(null), '');

// two tabs, each scrolled: going back to one finds its own offset
const m = new Map();
assert.equal(scrollFor(m, 1, docs), 0);                                         // nothing kept: the top
noteScroll(m, 1, docs, 840);
noteScroll(m, 2, pics, 120.6);
assert.equal(scrollFor(m, 1, docs), 840);
assert.equal(scrollFor(m, 2, pics), 121);
// the same tab at another place opens at the top; back to the first place after scrolling the new one: the top too
assert.equal(scrollFor(m, 1, pics), 0);
noteScroll(m, 1, pics, 0);
assert.equal(scrollFor(m, 1, docs), 0);
// nonsense offsets are the top
noteScroll(m, 3, docs, -5); assert.equal(scrollFor(m, 3, docs), 0);
noteScroll(m, 3, docs, NaN); assert.equal(scrollFor(m, 3, docs), 0);
noteScroll(m, 3, docs, Infinity); assert.equal(scrollFor(m, 3, docs), 0);
noteScroll(null, 3, docs, 10); assert.equal(scrollFor(null, 3, docs), 0);   // no memo: no crash

// the split view: swapping the panes carries each pane's offset with it
{
  const s = new Map();
  noteScroll(s, 7, docs, 300);
  noteScroll(s, OTHER, pics, 900);
  swapScroll(s, 7);
  assert.equal(scrollFor(s, 7, pics), 900);
  assert.equal(scrollFor(s, OTHER, docs), 300);
  swapScroll(s, 7);
  assert.equal(scrollFor(s, 7, docs), 300);
  assert.equal(scrollFor(s, OTHER, pics), 900);
  // a pane with nothing kept swaps too (and leaves nothing behind)
  forgetScroll(s, OTHER);
  swapScroll(s, 7);
  assert.equal(scrollFor(s, 7, docs), 0);
  assert.equal(scrollFor(s, OTHER, docs), 300);
  // split on: the other pane opens where the active one is; a copy, not the same record
  const c = new Map();
  noteScroll(c, 4, docs, 500);
  copyScroll(c, 4, OTHER);
  assert.equal(scrollFor(c, OTHER, docs), 500);
  noteScroll(c, OTHER, docs, 10);
  assert.equal(scrollFor(c, 4, docs), 500);
  copyScroll(c, 99, OTHER);                                                     // nothing to copy: the top
  assert.equal(scrollFor(c, OTHER, docs), 0);
}

// a tab closed forgets its record; the memo never grows past MEMO_MAX, the oldest go first
forgetScroll(m, 1);
assert.equal(m.has(1), false);
const big = new Map();
for (let i = 0; i < MEMO_MAX + 10; i++) noteScroll(big, i, docs, i + 1);
assert.equal(big.size, MEMO_MAX);
assert.equal(scrollFor(big, 0, docs), 0);
assert.equal(scrollFor(big, MEMO_MAX + 9, docs), MEMO_MAX + 10);
// noting a slot again makes it the newest
noteScroll(big, 10, docs, 77);
for (let i = 0; i < MEMO_MAX - 1; i++) noteScroll(big, 1000 + i, docs, 1);
assert.equal(scrollFor(big, 10, docs), 77);
console.log('files-scrollmemo-test: ok');
