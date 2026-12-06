// maximizemenumodel.js — (0.8.9.6.4) the tiling menu on a title bar's maximize button, as plain data (tested by
// server/tests/maximize_menu_model_test.mjs; sdk/maximizemenu.jsx draws it, the same in every theme).
//
// Resting the pointer on the maximize button for HOVER_MS, holding it down for PRESS_MS or a right click opens a small
// panel under the button with the tiling choices the Window menu already has (sdk/windowmenu.js moveResizeItems: the
// same zones for wm.snap and layouts for wm.arrange, nothing new):
//   Move & Resize    the halves, the four corners, the thirds
//   Fill & Arrange   Fill (the whole work area), and the arrangements of two or four windows
//   Full Screen      a LordOS app's window (a Linux app goes full screen by itself: the shell can't ask it to)
//   Return to Previous Size   while the window is maximized or snapped
// A plain click on the button is the theme's own, unchanged: the panel never takes it.
//
//   maximizeMenuModel(state)             the panel's entries, or null when it must not open
//   maximizeMenuEntries(model)           the entries in keyboard order
//   maximizeMenuStep(entries, i, key)    the next entry for an arrow key, Home or End
//   maximizeMenuPlace(button, size, bounds)  where the panel goes: under the button, on its side of the screen
//   canOpenByHover(state)                may resting the pointer open it now

export const HOVER_MS = 500;      // the pointer resting on the button
export const PRESS_MS = 500;      // the button held down
export const LEAVE_MS = 300;      // the pointer out of the button and the panel

export const MOVE_ZONES = [
  ['left', 'right', 'top', 'bottom'],
  ['top-left', 'top-right', 'bottom-left', 'bottom-right'],
  ['left-third', 'center-third', 'right-third', 'left-two-thirds', 'right-two-thirds'],
];
// [layout (wm.arrange), the windows it needs besides this one]
export const ARRANGE_LAYOUTS = [['left-right', 1], ['right-left', 1], ['top-bottom', 1], ['bottom-top', 1], ['quarters', 2]];

// state:
//   has         the window exists
//   maximized, snapped (a zone or null), fullscreen, pip, locked
//   others      the other visible windows of its desktop (count)
//   canFullscreen  the shell can put this window full screen (a LordOS app's)
// Returns { move: [[entry]], fill: [entry], more: [entry] }; an entry is { key, kind, disabled, current } with kind
// 'zone' (key: the zone for wm.snap), 'arrange' (key: the layout), 'fullscreen' or 'restore'.
export function maximizeMenuModel(state) {
  const s = state && typeof state === 'object' ? state : {};
  if (s.has === false || s.locked || s.pip || s.fullscreen) return null;
  const at = s.maximized ? 'max' : (typeof s.snapped === 'string' ? s.snapped : null);
  const zone = (key) => ({ key, kind: 'zone', disabled: false, current: at === key });
  const others = Math.max(0, s.others | 0);
  const move = MOVE_ZONES.map((row) => row.map(zone));
  const fill = [zone('max'), ...ARRANGE_LAYOUTS.map(([key, need]) => ({ key, kind: 'arrange', disabled: others < need, current: false }))];
  const more = [];
  if (s.canFullscreen) more.push({ key: 'fullscreen', kind: 'fullscreen', disabled: false, current: false });
  if (s.maximized || s.snapped) more.push({ key: 'restore', kind: 'restore', disabled: false, current: false });
  return { move, fill, more };
}

export const maximizeMenuEntries = (m) => (m ? [...m.move.flat(), ...m.fill, ...m.more] : []);

// The keyboard: → and ↓ the next entry that can be chosen, ← and ↑ the one before (around the ends), Home and End.
// i < 0: nothing highlighted yet. Returns the new index (i itself for any other key, -1 with nothing to choose).
export function maximizeMenuStep(entries, i, key) {
  const ok = entries.map((e, n) => (e.disabled ? -1 : n)).filter((n) => n >= 0);
  if (!ok.length) return -1;
  if (key === 'Home') return ok[0];
  if (key === 'End') return ok[ok.length - 1];
  const dir = key === 'ArrowRight' || key === 'ArrowDown' ? 1 : key === 'ArrowLeft' || key === 'ArrowUp' ? -1 : 0;
  if (!dir) return i;
  if (i < 0) return dir > 0 ? ok[0] : ok[ok.length - 1];
  const at = ok.indexOf(i);
  if (at < 0) return dir > 0 ? (ok.find((n) => n > i) ?? ok[0]) : ([...ok].reverse().find((n) => n < i) ?? ok[ok.length - 1]);
  return ok[(at + dir + ok.length) % ok.length];
}

// Where the panel goes. button: the maximize button's box on the screen { x, y, w, h }; size: the panel's { w, h };
// bounds: the display's box { x, y, w, h }. Under the button with a GAP; its edge on the button's side of the display
// lines up with the button (buttons on the left: the panel starts at the button; on the right, or in a right-to-left
// language where Flow's are there, it ends at it), so it follows the buttons' side by itself. Above the button when
// there is no room under it. Always inside the display.
export const MENU_GAP = 6, MENU_EDGE = 6;
export function maximizeMenuPlace(button, size, bounds) {
  const b = button || { x: 0, y: 0, w: 0, h: 0 }, d = bounds || { x: 0, y: 0, w: 4000, h: 4000 };
  const onLeft = b.x + b.w / 2 < d.x + d.w / 2;
  let left = onLeft ? b.x - 8 : b.x + b.w + 8 - size.w;
  left = Math.max(d.x + MENU_EDGE, Math.min(left, d.x + d.w - size.w - MENU_EDGE));
  let top = b.y + b.h + MENU_GAP;
  if (top + size.h > d.y + d.h - MENU_EDGE && b.y - MENU_GAP - size.h >= d.y + MENU_EDGE) top = b.y - MENU_GAP - size.h;
  top = Math.max(d.y + MENU_EDGE, Math.min(top, d.y + d.h - size.h - MENU_EDGE));
  return { left: Math.round(left), top: Math.round(top), side: onLeft ? 'left' : 'right' };
}

// Resting the pointer opens the panel only when: the switch is on, no window is being moved or resized, no mouse
// button is held (a drag of any kind passing over the button), and the window can be tiled at all.
export function canOpenByHover(state) {
  const s = state || {};
  return !!s.enabled && !s.dragging && !s.buttonHeld && !s.locked && !s.pip && !s.fullscreen;
}
