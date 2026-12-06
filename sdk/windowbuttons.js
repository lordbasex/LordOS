// windowbuttons.js — which side of a title bar the close, minimize and maximize buttons go on, no screen (issue #58).
// Settings → Desktop & Dock → Title bars: 'auto' (each theme's own place: Flow's circles at the start, Classic's
// buttons at the end), 'left' or 'right'. Left and right are the screen's sides in every language; 'auto' follows the
// reading direction, as the themes always did (in Arabic Flow's circles are on the right).
// node server/tests/windowbuttons_test.mjs

export const WINDOW_BUTTON_SIDES = ['auto', 'left', 'right'];

// The saved choice (settings.windowButtons), 'auto' for anything else.
export const windowButtonsPref = (s) => (WINDOW_BUTTON_SIDES.includes(s && s.windowButtons) ? s.windowButtons : 'auto');

// Whether the buttons go first in the title bar's row (the engine mirrors a row right to left). themeStart: the
// theme's own place for 'auto' (Flow: true, Classic: false).
export function buttonsAtStart(pref, themeStart, rtl = false) {
  if (pref === 'left') return !rtl;
  if (pref === 'right') return !!rtl;
  return !!themeStart;
}

// The buttons in the row's order, close always the one nearest the corner: at the start close, minimize, maximize;
// at the end minimize, maximize, close (the orders each side's users know).
export const buttonOrder = (atStart) => (atStart ? ['close', 'minimize', 'maximize'] : ['minimize', 'maximize', 'close']);

// ---- (0.8.9.6.3) The side per desktop style: Settings → Appearance → Style settings → Windows ----
// "Window buttons: Left / Right", remembered for each style (settings.windowButtonsByTheme[<theme id>], a new key, no
// migration) like the mode. A style the person never chose a side for keeps the old choice of every style
// (settings.windowButtons, 0.8.8.7's Title bars: 'left' or 'right'), else its own place ('auto': theme.json
// "windowButtonsDefault", else the side its code asks for). Left and right are the screen's sides in every language; a
// style's own place follows the reading direction (Flow's circles go right in Arabic), as before. A style that doesn't
// declare "windowButtonSide" in theme.json "supports" keeps its own place whatever was chosen (windowButtonsFor's
// `follows`), and Settings offers it no choice.
export const WINDOW_BUTTON_SCREEN_SIDES = ['left', 'right'];
const screenSide = (v) => (v === 'left' || v === 'right' ? v : '');
const byTheme = (s) => (s && s.windowButtonsByTheme && typeof s.windowButtonsByTheme === 'object' && !Array.isArray(s.windowButtonsByTheme) ? s.windowButtonsByTheme : {});
// The pref for that style: 'left', 'right' or 'auto' (its own place).
export function windowButtonsFor(s, themeId, follows = true) {
  if (!follows) return 'auto';
  const own = Object.prototype.hasOwnProperty.call(byTheme(s), themeId) ? screenSide(byTheme(s)[themeId]) : '';
  return own || screenSide(s && s.windowButtons) || 'auto';
}
// The side the buttons are on now, as Settings shows it: 'left' or 'right' of the screen. themeLeft: the style's own
// place is the start (theme.json "windowButtonsDefault": "left"; in a right-to-left language that start is the right).
export function windowButtonsShown(pref, themeLeft, rtl = false) {
  const atStart = buttonsAtStart(pref, themeLeft, rtl);
  return atStart !== !!rtl ? 'left' : 'right';
}
// The settings patch for a choice in Settings (that style only; the others keep theirs).
export function windowButtonsSidePatch(s, themeId, side) {
  return { windowButtonsByTheme: { ...byTheme(s), [themeId]: screenSide(side) || 'left' } };
}

// The order Linux apps that draw their own title bar are given (org.gnome.desktop.wm.preferences button-layout,
// served by lord-server's settings portal): the same side as the theme's frames. themeLayout: the theme's own.
export function gtkButtonLayout(pref, themeLayout) {
  if (pref === 'left') return 'close,minimize,maximize:';
  if (pref === 'right') return ':minimize,maximize,close';
  return themeLayout || 'close,minimize,maximize:';
}

// The look of the buttons those apps draw (lord-server's portal picks the GTK theme by it, server/src/ui/gtktheme.h):
// 'round' (LordOS / LordOS-dark: Flow's traffic lights; Luna's rounded squares are nearer to them than to flat glyphs)
// or 'flat' (Flat / Flat-dark: plain glyphs on the bar, a tint on hover, close red, as Classic's and
// Workspaces' frames draw theirs). A theme declares it with the gtkButtonStyle token, a community one too; anything
// else is 'round'. It goes with the side (gtkButtonLayout): either look works on either side.
export const GTK_BUTTON_STYLES = ['round', 'flat'];
export const gtkButtonStyle = (themeStyle) => (GTK_BUTTON_STYLES.includes(themeStyle) ? themeStyle : 'round');

// ---- The size of the title bar and its buttons (Settings → Appearance → Window options, GitHub #151 and #219) ----
// 'small' (0.8.9.6.4), 'normal', 'large' or 'extra large', apart from the display's scale: every theme draws its bar, its
// buttons, their glyphs and their hit areas this much smaller or bigger, and tells the window manager its new frame
// (configureWindows' chrome). An older LordOS that reads 'small' from settings.json takes it for 'normal'
// (windowButtonSizePref), so the new member needs no migration.
export const WINDOW_BUTTON_SIZES = ['small', 'normal', 'large', 'xlarge'];
const SIZE_SCALE = { small: 0.85, normal: 1, large: 1.25, xlarge: 1.5 };

// The saved choice (settings.windowButtonSize), 'normal' for anything else.
export const windowButtonSizePref = (s) => (WINDOW_BUTTON_SIZES.includes(s && s.windowButtonSize) ? s.windowButtonSize : 'normal');
export const buttonSizeScale = (pref) => SIZE_SCALE[pref] || 1;
// A length of the theme's title bar (a button, a glyph, a gap) at that size: in whole pixels when it changes,
// exactly as the theme wrote it at the normal size (a glyph's 1.5 px stroke stays 1.5). The bar's own height is
// titleBarHeight below: Small makes the bar slimmer than its buttons shrink.
export const scaledBar = (px, pref) => { const k = buttonSizeScale(pref); return k === 1 ? px : Math.round(px * k); };

// ---- The title bar's height (0.8.9.6.4: Small, and Settings → Appearance → Style settings → Windows → Title bar
// height) ----
// The button size picks the buttons and the bar's default height: the theme's own height scaled, and at Small a slim
// bar of SMALL_BAR px (never taller than the theme's own), the buttons almost touching its edges. "Title bar height"
// then sets the height alone, in pixels, for one style (settings.titleBarHeightByTheme[<theme id>], a new key, no
// migration); nothing saved is "Default". The range follows the button size and what is saved is held to it when read,
// so changing the button size never leaves a bar its buttons don't fit in:
//   minimum  BAR_MIN px at Small and Normal (a 12 px title's line and a pointer target as tall as the bar), scaled with
//            the larger sizes (25, 30): the buttons' boxes are held to the bar by each theme
//   maximum  twice the theme's own bar (never under the default)
export const SMALL_BAR = 24;
export const BAR_MIN = 20;
// `own`: the theme's bar at the normal size (Flow 40, Classic 34, Workspaces 36, Luna 30).
export function titleBarDefault(own, size) {
  if (size === 'small') return Math.min(own, SMALL_BAR);
  return scaledBar(own, size);
}
export function titleBarRange(own, size) {
  const def = titleBarDefault(own, size);
  const min = Math.min(def, Math.round(BAR_MIN * Math.max(1, buttonSizeScale(size))));
  return { min, max: Math.max(def, own * 2), def };
}
const heights = (s) => (s && s.titleBarHeightByTheme && typeof s.titleBarHeightByTheme === 'object' && !Array.isArray(s.titleBarHeightByTheme) ? s.titleBarHeightByTheme : {});
// What the person saved for that style: whole pixels, or null (Default). Not yet held to the range.
export function titleBarHeightPref(s, themeId) {
  const v = Object.prototype.hasOwnProperty.call(heights(s), themeId) ? heights(s)[themeId] : null;
  return typeof v === 'number' && Number.isFinite(v) && v > 0 && v < 1000 ? Math.round(v) : null;
}
// The bar's height now: the saved one held to the size's range, else the size's default.
export function titleBarHeight(own, size, saved = null) {
  const r = titleBarRange(own, size);
  return saved == null ? r.def : Math.max(r.min, Math.min(r.max, Math.round(saved)));
}
// The settings patch for a height chosen in Settings (that style only); null or nothing: back to Default.
export function titleBarHeightPatch(s, themeId, px) {
  const next = { ...heights(s) };
  if (typeof px === 'number' && Number.isFinite(px)) next[themeId] = Math.round(px);
  else delete next[themeId];
  return { titleBarHeightByTheme: next };
}
// The title's font at that size: one notch down at Small, so it stays readable in the slim bar.
export const titleFontSize = (px, size) => (size === 'small' ? px - 1 : px);
// A button's box (its hover fill, its hit area) held inside a bar: never taller than the bar less `inset` px.
export const fitInBar = (px, bar, inset = 2) => Math.max(1, Math.min(px, bar - inset));

// ---- The Window menu's tiling layouts (Settings → Appearance → Window options, GitHub #151) ----
// On unless the person turned them off: Move & Resize (halves, quarters, thirds, arrangements, previous size) in the
// Window menu, and each theme's own snap items in its title bar's menu. Dragging to the edges is a separate switch.
export const windowMenuTiling = (s) => !(s && s.windowMenuTiling === false);
// (0.8.9.6.4) The tiling menu on the maximize button (resting the pointer on it, a long press, a right click:
// sdk/maximizemenu.jsx), on unless the person turned it off (settings.windowMaximizeMenu; new key, no migration).
export const maximizeMenuOn = (s) => !(s && s.windowMaximizeMenu === false);
