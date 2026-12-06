// csdlights.js — (0.8.10) where a style may draw its own traffic lights over a libadwaita window's, as plain data
// (tested by server/tests/csd_lights_test.mjs).
//
// GTK 4 and libadwaita apps (GNOME Web, Calculator, Files…) draw their own title bar and window buttons: LordOS can't
// put its frame around them (libadwaita always draws its own). LordOS's GTK 4 sheet
// (assets/gtk/LordOS/gtk-4.0/windowcontrols.css, which the GTK 4 user style sheet imports, server/src/ui/gtktheme.h)
// already turns those buttons into traffic lights at a fixed place: 13 px circles 8 px apart, 14 px from the window's
// edge, centered in libadwaita's 47 px header bar. A style that draws the same lights (Flow) puts its own there, on top:
// they are then the style's real buttons, with everything a native window's have (close, minimize, maximize, the glyphs,
// and the green one's tiling menu on hover, long press and right click, sdk/maximizemenu.jsx), and the app's own under
// them are never reached. What it covers:
//   - a libadwaita window (args.toolkit 'adw': lord-server reads which GTK the client's process loaded, a drawing hint
//     only) that draws its own bar (args.csd);
//   - whose GTK 4 loads LordOS's round sheet (args.gtkSheet 'round': lord-server reads ~/.config/gtk-4.0/gtk.css when
//     the window maps). Not when that file is the person's own, nor for a Flatpak app, which reads its own config
//     folder: its buttons are Adwaita's, bigger and elsewhere, and lights drawn over them would sit off;
//   - its main window: not a dialog (a window with a parent, or a modal one), not a fixed-size one (GTK shows no
//     maximize there), not full screen (no header bar);
//   - the buttons at the start of a left-to-right bar (Flow's default; the side the session publishes to GTK).
// Anything else keeps the app's own buttons, which the same sheet already draws as traffic lights (and a right click
// on its bar opens the window menu, with the same tiling choices).
//
//   csdLightsPlace(win, { atStart, rtl })   { left, top } of the lights' row inside the window, or null

export const CSD_LIGHT = 13;      // the circles (windowcontrols.css)
export const CSD_GAP = 8;         // between them
export const CSD_INSET = 14;      // from the window's edge: libadwaita's 6 px header bar padding + the sheet's 8 px
export const CSD_BAR = 47;        // libadwaita's header bar

export function csdLightsPlace(win, { atStart = true, rtl = false } = {}) {
  const a = win && win.args;
  if (!a || !a.csd || a.toolkit !== 'adw' || a.gtkSheet !== 'round') return null;
  // a dialog is one with a parent or a modal one (lord-server: GTK 4 gives every toplevel an xdg-dialog object, to set
  // it modal later, so that object alone doesn't make its main window a dialog)
  if (a.dialog || a.parent || a.modal || a.fixedLinux || a.notice || win.fullscreen || win.pip) return null;
  if (!atStart || rtl) return null;
  return { left: CSD_INSET, top: (CSD_BAR - CSD_LIGHT) / 2 };
}
