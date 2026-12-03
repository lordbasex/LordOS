// themes/greeter/popuplist.js: the login screen's language list fits the display and scrolls.
// The list of every shipped language was a box growing upward with no height limit or scrolling: on a 1366×768 laptop
// its top (English, Español, Português) was above the display and couldn't be chosen.
// Run: node server/tests/greeter_popup_test.mjs
import { popupLayout, ITEM_H, SEP_H, PAD, BORDER, BOTTOM, TOP_GAP } from '../../themes/greeter/popuplist.js';

let fails = 0;
const ok = (c, what) => { if (!c) { fails++; console.error(`FAIL ${what}`); } };
const eq = (a, b, what) => ok(JSON.stringify(a) === JSON.stringify(b), `${what}: ${JSON.stringify(a)} != ${JSON.stringify(b)}`);

// the greeter's language menu: 3 core languages, a separator, then the others (35 in all)
const langs = (n, marked) => {
  const out = [];
  for (let i = 0; i < n; i++) {
    if (i === 3) out.push(['-']);
    out.push([`l${i}`, `Language ${i}`, i === marked]);
  }
  return out;
};
const chrome = 2 * (PAD + BORDER);

// 1366×768: the list scrolls and the box stays on the display
{
  const L = popupLayout(langs(35, 0), 768);
  eq(L.content, 35 * ITEM_H + SEP_H, '768: whole list height');
  ok(L.scrolls, '768: scrolls');
  ok(L.box + BOTTOM + TOP_GAP <= 768, `768: box (${L.box}) fits above the buttons`);
  eq(L.view, L.box - chrome, '768: view is the box without padding and border');
  eq(L.offset, 0, '768: English marked, opens at the top');
}

// 1080p: before, English was cut; now it scrolls too
{
  const L = popupLayout(langs(35, 2), 1080);
  ok(L.scrolls && L.box + BOTTOM + TOP_GAP <= 1080, '1080: fits and scrolls');
  eq(L.offset, 2 * ITEM_H - ITEM_H, '1080: Português marked, one row above it in sight');
}

// a language far down the list: opened there, within the scroll range
{
  const L = popupLayout(langs(35, 30), 768);
  const markedTop = 30 * ITEM_H + SEP_H;
  ok(L.offset > 0 && L.offset <= L.content - L.view, '768: offset within range');
  ok(markedTop >= L.offset && markedTop + ITEM_H <= L.offset + L.view, '768: the marked row is in sight');
}

// the last language marked: the offset stops at the end
{
  const L = popupLayout(langs(35, 34), 768);
  eq(L.offset, L.content - L.view, '768: last language, scrolled to the end');
}

// a short list (the keyboard menu) on a big display: as before, no scrolling, as tall as its rows
{
  const L = popupLayout([['0', 'US', true], ['1', 'Português (Brasil)', false]], 1080);
  eq([L.view, L.scrolls, L.offset], [2 * ITEM_H, false, 0], 'short list unchanged');
}

// a tiny display: never less than three rows
{
  const L = popupLayout(langs(35, 0), 100);
  eq(L.view, 3 * ITEM_H, 'tiny display: three rows at least');
}

if (fails) { console.error(`greeter_popup_test: ${fails} failed`); process.exit(1); }
console.log('greeter_popup_test: ok');
