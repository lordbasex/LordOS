// themestackmodel.js — the windows' front-to-back order across a live theme switch (QA Round 9 TS-1), pure logic
// (tests: server/tests/theme_stack_model_test.mjs; the glue is sdk/themestack.js).
//
// A theme switch discards the JS context: the LordOS app windows are opened again by the new one (themeReopen) and the
// Linux and Android windows that stay connected are announced again by lord-server (wl_remap_all), each new one on top.
// The last one announced took the front and the keyboard, so after every switch an Android window had the focus instead
// of the window the person was using. The order is kept by key before the switch and put back after it.
//
//   stackKey(w)                 a window's key that survives the switch: "s:<surface>" for a Linux/Android window (lord-server
//                               keeps its surface id), "w:<id>" for a LordOS app window (themeReopen opens it with its id)
//   stackOf(windows)            the keys, back to front (at most STACK_MAX, the front ones), for settings.themeStack
//   cleanStack(v)               a stored list checked again (settings.json is read back): only well-formed keys, no repeats
//   restack(windows, saved, front)  the windows in the saved order, back to front; a window the list doesn't name keeps
//                               its own order and stays in front of them (it opened after the switch, or an app brought
//                               it back as it started: the Terminal's sessions). front: the saved front window (the last
//                               one shown that is still there) goes back on top of those too, so the window the person
//                               was using keeps the keyboard. The same array when nothing moves.
//   holdsFront(saved, key)      whether a window announced again is one the saved order places (then it is put back)
//   minimizedOf(windows)        (QA 0.8.10.2 RC1-06) the keys of the minimized Linux, Android and isolated app windows, for
//                               settings.themeMinimized: lord-server announces them again as ordinary windows, and they all
//                               came back shown (the LordOS app windows' minimized state goes in themeReopen)
//   raiseDropped(saved, key, android)  (QA Round 10 TS-1) an app's 'activate' that is dropped while the order is held: an
//                               Android window the saved order places. Android's composer asks to raise the task Android
//                               focuses, and Android moves its focus when a window is given the keyboard or configured
//                               again, which every switch does: the window it raised took the front back after the order
//                               was put back (12 switches of 12)

export const STACK_MAX = 64;
const KEY_RE = /^(s:[1-9][0-9]{0,9}|w:[^\u0000-\u001f\u007f]{1,200})$/;

export function stackKey(w) {
  if (!w || typeof w !== 'object') return null;
  const s = w.args && w.args.surface;
  if (Number.isInteger(s) && s > 0) return `s:${s}`;
  const k = typeof w.id === 'string' ? `w:${w.id}` : null;
  return k && KEY_RE.test(k) ? k : null;
}

export function cleanStack(v) {
  if (!Array.isArray(v)) return [];
  const out = [], seen = new Set();
  for (const k of v) {
    if (typeof k !== 'string' || !KEY_RE.test(k) || seen.has(k)) continue;
    seen.add(k);
    out.push(k);
  }
  return out.slice(-STACK_MAX);
}

export function stackOf(windows) {
  const keys = [];
  for (const w of Array.isArray(windows) ? windows : []) {
    const k = stackKey(w);
    if (k) keys.push(k);
  }
  return cleanStack(keys);
}

export function restack(windows, saved, front = false) {
  const list = Array.isArray(windows) ? windows : [];
  const order = new Map(cleanStack(saved).map((k, i) => [k, i]));
  if (!order.size) return list;
  const placed = [], rest = [];
  for (const w of list) {
    const k = stackKey(w);
    if (k && order.has(k)) placed.push(w); else rest.push(w);
  }
  placed.sort((a, b) => order.get(stackKey(a)) - order.get(stackKey(b)));
  let next = [...placed, ...rest];
  if (front && rest.length) {
    const top = [...placed].reverse().find((w) => !w.minimized && !w.pip);
    if (top) next = [...next.filter((w) => w !== top), top];
  }
  return next.every((w, i) => w === list[i]) ? list : next;
}

export const holdsFront = (saved, key) => typeof key === 'string' && cleanStack(saved).includes(key);

export const raiseDropped = (saved, key, android) => android === true && holdsFront(saved, key);

export function minimizedOf(windows) {
  const keys = [];
  for (const w of Array.isArray(windows) ? windows : []) {
    const k = w && w.minimized ? stackKey(w) : null;
    if (k && k.startsWith('s:')) keys.push(k);
  }
  return cleanStack(keys);
}
