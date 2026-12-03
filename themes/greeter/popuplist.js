// The login screen's popup lists (language, keyboard) above the buttons at the bottom right, without React (tested in
// server/tests/greeter_popup_test.mjs).
//
// The language list has every language LordOS ships (35 in 0.8.9.6.3), 30 px each: about 1,070 px. It was a plain
// box anchored 58 px above the bottom and growing upward, with no height limit and no scrolling, so on a 1366×768
// laptop the top dozen languages (English, Español and Português first) were above the display and couldn't be
// chosen; on 1080p English was still cut. Now the list is at most as tall as the display above the buttons and
// scrolls, and it opens at the language that is marked.

export const ITEM_H = 30;      // a row
export const SEP_H = 9;        // a separator: 1 px and 4 px above and below
export const PAD = 6;          // the box's padding on each side
export const BORDER = 1;       // its border
export const BOTTOM = 58;      // from the bottom of the main display to the box
export const TOP_GAP = 16;     // the room left above it

// items: [[id, label, marked]] with ['-'] for a separator. displayHeight: the main display's height.
// box: the popup's outer height. view: the scrolled list's height (box minus padding and border). content: the list's
// whole height. offset: where the list opens, so the marked row is in sight with a row above it when there is room.
export function popupLayout(items, displayHeight) {
  let content = 0, marked = -1;
  for (const it of items) {
    if (it[0] === '-') { content += SEP_H; continue; }
    if (it[2] && marked < 0) marked = content;
    content += ITEM_H;
  }
  const chrome = 2 * (PAD + BORDER);
  const room = Math.max(ITEM_H * 3, Math.floor(displayHeight) - BOTTOM - TOP_GAP - chrome);   // never under 3 rows
  const view = Math.min(content, room);
  const max = Math.max(0, content - view);
  const offset = marked < 0 ? 0 : Math.max(0, Math.min(max, marked - ITEM_H));
  return { content, view, box: view + chrome, offset, scrolls: max > 0 };
}
