// cornermodel.js — the radius a window's frame is drawn with (<WindowShell>, sdk/windowshell.jsx). Pure logic, tested by
// server/tests/window_corners_test.mjs.
//
// A theme gives its frame's radius in the shell's style (borderRadius), and most give 0 while the window is maximized or
// snapped. Two cases were left square where they should be round (0.8.9.6.3 QA):
//   - A Linux app that draws its own frame (args.csd: Chrome with its tabs in the title bar, GTK) gets only its content,
//     and a theme that sets no radius there left it square beside the theme's round frames. With no borderRadius of its
//     own it now gets the theme's window radius: the one the theme's own frames were last drawn with (`themeRadius`),
//     12 before any was seen. A theme that wants it square passes borderRadius: 0.
//   - A maximized or snapped window square in a theme that leaves a gap all around it (Celeste's frame): square corners
//     belong where a window meets an edge of the screen. With a gap on all four sides it keeps its own radius (the
//     one it had while it was neither, `remembered`) or the theme's.
// Fullscreen is always square. Everything else is the theme's own value, unchanged.
export const DEFAULT_WINDOW_RADIUS = 12;

// Whether the frame f ({ x, y, w, h }) leaves a gap to every edge of the display d (its rect); 1 px of slack for rounding.
export function floatsInDisplay(f, d) {
  if (!f || !d) return false;
  return f.x > d.x + 1 && f.y > d.y + 1 && f.x + f.w < d.x + d.w - 1 && f.y + f.h < d.y + d.h - 1;
}

// { given: the style's borderRadius (a number, or undefined), csd, maximized, snapped, fullscreen, frame, display,
//   remembered: this window's radius while it was neither maximized nor snapped (undefined if never seen),
//   themeRadius: the radius of the theme's own frames (undefined if none was drawn yet) } → the radius to draw.
export function frameRadius({ given, csd, maximized, snapped, fullscreen, frame, display, remembered, themeRadius }) {
  const has = typeof given === 'number' && Number.isFinite(given);
  if (fullscreen) return has ? given : 0;
  const flat = !!(maximized || snapped);
  const theme = typeof themeRadius === 'number' ? themeRadius : DEFAULT_WINDOW_RADIUS;
  if (!has && csd) return flat && !floatsInDisplay(frame, display) ? 0 : theme;
  if (!has) return 0;
  if (given === 0 && flat && floatsInDisplay(frame, display)) return typeof remembered === 'number' ? remembered : (typeof themeRadius === 'number' ? themeRadius : 0);
  return given;
}
