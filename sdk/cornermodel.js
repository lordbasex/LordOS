// cornermodel.js — the radius a window's frame is drawn with (<WindowShell>, sdk/windowshell.jsx). Pure logic, tested by
// server/tests/window_corners_test.mjs.
//
// A theme gives its frame's radius in the shell's style (borderRadius). The rule (maintainer, 2026-11-29: "redondear
// según el tema"): a window keeps the running style's corners in every state but fullscreen.
//   - A Linux app that draws its own frame (args.csd: Chrome with its tabs in the title bar, GTK) gets only its content,
//     and a theme that sets no radius there left it square beside the theme's round frames. With no borderRadius of its
//     own it gets the theme's window radius: the one the theme's own frames were last drawn with (`themeRadius`), 12
//     before any was seen. A theme that wants it square passes borderRadius: 0.
//   - A maximized or snapped (tiled) window keeps the style's radius too, flush with the screen's edges or not: the
//     corners clip against what is behind (the wallpaper), with no inset. A theme that still sends 0 there (written for
//     the old square rule, community ones included) gets the radius the window had while it was neither (`remembered`)
//     or the theme's; a style that is square everywhere stays square.
// Fullscreen is always square, edge to edge. Everything else is the theme's own value, unchanged.
export const DEFAULT_WINDOW_RADIUS = 12;

// Whether the frame f ({ x, y, w, h }) leaves a gap to every edge of the display d (its rect); 1 px of slack for rounding.
export function floatsInDisplay(f, d) {
  if (!f || !d) return false;
  return f.x > d.x + 1 && f.y > d.y + 1 && f.x + f.w < d.x + d.w - 1 && f.y + f.h < d.y + d.h - 1;
}

// { given: the style's borderRadius (a number, or undefined), csd, maximized, snapped, fullscreen,
//   remembered: this window's radius while it was neither maximized nor snapped (undefined if never seen),
//   themeRadius: the radius of the theme's own frames (undefined if none was drawn yet) } → the radius to draw.
// (frame and display are still accepted, and no longer change anything: floatsInDisplay stays for callers that ask.)
export function frameRadius({ given, csd, maximized, snapped, fullscreen, remembered, themeRadius }) {
  if (fullscreen) return 0;
  const has = typeof given === 'number' && Number.isFinite(given);
  const flat = !!(maximized || snapped);
  const theme = typeof themeRadius === 'number' && Number.isFinite(themeRadius) ? themeRadius : undefined;
  if (!has && csd) return flat && typeof remembered === 'number' ? remembered : (theme ?? DEFAULT_WINDOW_RADIUS);
  if (!has) return 0;
  if (given === 0 && flat) return typeof remembered === 'number' ? remembered : (theme ?? 0);
  return given;
}
